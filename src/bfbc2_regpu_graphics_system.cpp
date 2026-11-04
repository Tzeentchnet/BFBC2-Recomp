#include "bfbc2_regpu_graphics_system.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#include <regpu/driver.h>
#include <regpu/regpu.h>

#include <rex/cvar.h>
#include <rex/kernel/xboxkrnl/video.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/function_dispatcher.h>
#include <rex/system/kernel_state.h>
#include <rex/system/thread_state.h>
#include <rex/system/xmemory.h>
#include <rex/system/xthread.h>
#include <rex/system/xvideo.h>
#include <rex/ui/window.h>

#include "bfbc2_host_diagnostics.h"

REXCVAR_DEFINE_INT32(bfbc2_regpu_force_terminate_after_swaps, 0, "BFBC2/Debug",
                     "ReGPU only: call std::terminate after this many presented frames "
                     "to test the abort report (0 = off)");
REXCVAR_DEFINE_DOUBLE(
    bfbc2_regpu_guest_vblank_hz, 0.0, "BFBC2/Debug",
    "ReGPU guest vblank rate override in Hz (0 = use the guest video mode)")
    .range(0.0, 1000.0);

namespace bfbc2 {
namespace {

// Battlefield: Bad Company 2. Default.xex, Splash.xex, and Game.xex share it.
// ReGPU's cache directory is fixed at regpu::Start, before the module loads,
// so InitializeShaderStorage checks the real title against this one.
constexpr uint32_t kTitleId = 0x454108A8;

constexpr uint32_t kGpuRegisterBase = 0x7FC80000;
constexpr uint32_t kPhysicalPageSize = 64 * 1024;
constexpr uint32_t kCpRbRptr = 0x01C4;
constexpr uint32_t kCpRbWptr = 0x01C5;

// State used by ReGPU's callbacks. File-scope rather than members: ReGPU's
// threads cannot be stopped and may call in after the adapter is destroyed.
rex::memory::Memory* g_memory = nullptr;
rex::runtime::FunctionDispatcher* g_dispatcher = nullptr;
rex::system::KernelState* g_kernel_state = nullptr;
std::atomic<bool> g_shutting_down{false};
std::atomic<bool> g_instance_exists{false};
std::atomic<uint64_t> g_swaps{0};

// Ring lifecycle, for the R4 check that a module's new ring replaces the old
// one without stale packets. The generation counts VdInitializeRingBuffer
// calls; the first swap after each one checks that the command processor
// reads the new ring. Guarded by g_ring_mutex, except the pending flag that
// the command processor's swap callback polls.
std::mutex g_ring_mutex;
uint32_t g_ring_generation = 0;
uint32_t g_ring_physical = 0;
uint32_t g_ring_dwords = 0;
uint32_t g_rptr_writeback_physical = 0;
uint32_t g_interrupt_callback = 0;
uint32_t g_interrupt_data = 0;
std::atomic<bool> g_ring_check_pending{false};

// Guest interrupt dispatches by source (0 vblank, 1 command processor), for
// the R4 vblank-pacing check: the rate is logged every 600 swaps.
std::atomic<uint64_t> g_vblank_interrupts{0};
std::atomic<uint64_t> g_cp_interrupts{0};

std::mutex g_threads_mutex;
// Host-created guest threads. Their objects are never released: the threads
// run until the process exits, because ReGPU has no stop-and-join API.
std::vector<rex::system::object_ref<rex::system::XHostThread>>* g_threads = nullptr;

// Never signaled: parks a ReGPU thread for good once shutdown begins, so it
// cannot touch guest memory while the runtime tears it down.
HANDLE ParkEvent() {
  static HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  return event;
}

[[noreturn]] void Park(const char* where) {
  REXLOG_INFO("ReGPU: {} after shutdown began; parking thread {} until process exit", where,
              GetCurrentThreadId());
  for (;;) {
    WaitForSingleObject(ParkEvent(), INFINITE);
  }
}

// Big-endian guest dword at a physical address; 0 when the address is 0.
uint32_t ReadPhysicalDword(uint32_t physical) {
  return physical ? _byteswap_ulong(*g_memory->TranslatePhysical<const uint32_t*>(physical)) : 0;
}

// MMIO ----------------------------------------------------------------------

uint32_t ReadRegisterThunk(void*, void*, uint32_t address) {
  return regpu::driver::ReadRegister((address & 0xFFFF) / 4);
}

void WriteRegisterThunk(void*, void*, uint32_t address, uint32_t value) {
  regpu::driver::WriteRegister((address & 0xFFFF) / 4, value);
}

// regpu::Host callbacks ------------------------------------------------------

uint32_t HostAlloc(bool physical, uint32_t size, uint32_t align) {
  const char* address_class = physical ? "physical" : "virtual";
  if (g_shutting_down.load(std::memory_order_acquire)) {
    REXLOG_WARN("ReGPU: {} allocation of {} bytes (align {}) refused: shutdown began",
                address_class, size, align);
    return 0;
  }
  uint32_t address = 0;
  if (physical) {
    auto* heap = g_memory->LookupHeapByType(true, kPhysicalPageSize);
    if (!heap ||
        !heap->Alloc(size, std::max(align, kPhysicalPageSize),
                     rex::memory::kMemoryAllocationReserve | rex::memory::kMemoryAllocationCommit,
                     rex::memory::kMemoryProtectRead | rex::memory::kMemoryProtectWrite, false,
                     &address)) {
      address = 0;
    }
  } else {
    address = g_memory->SystemHeapAlloc(size, std::max(align, 16u),
                                        rex::memory::kSystemHeapVirtual);
  }
  if (!address) {
    REXLOG_ERROR("ReGPU: {} allocation of {} bytes (align {}) failed", address_class, size,
                 align);
  }
  return address;
}

void HostCreateThread(const char* name, void (*body)(PPCContext&)) {
  if (g_shutting_down.load(std::memory_order_acquire)) {
    REXLOG_WARN("ReGPU: thread '{}' not created: shutdown began", name);
    return;
  }
  auto thread = rex::system::object_ref<rex::system::XHostThread>(
      new rex::system::XHostThread(g_kernel_state, 128 * 1024, 0, [body]() {
        body(*rex::runtime::ThreadState::Get()->context());
        return 0;
      }));
  thread->set_name(name);
  const X_STATUS status = thread->Create();
  if (XFAILED(status)) {
    REXLOG_ERROR("ReGPU: cannot create guest thread '{}' ({:08X})", name, status);
    REX_FATAL("ReGPU cannot create its guest thread '{}'", name);
    return;
  }
  REXLOG_INFO("ReGPU: started guest thread '{}'", name);
  std::lock_guard lock(g_threads_mutex);
  g_threads->push_back(std::move(thread));
}

uint32_t HostCurrentPcr() {
  // ReGPU writes the CPU number into the PCR before each interrupt: the first
  // guest-memory access of a dispatch, so the gate stops it here.
  if (g_shutting_down.load(std::memory_order_acquire)) {
    Park("interrupt dispatch");
  }
  return rex::system::XThread::GetCurrentThread()->pcr_ptr();
}

void HostGuestCall(PPCContext& ctx, uint32_t address) {
  if (g_shutting_down.load(std::memory_order_acquire)) {
    REXLOG_INFO("ReGPU: guest call to {:08X} skipped: shutdown began", address);
    return;
  }
  auto* thread_state = rex::runtime::ThreadState::Get();
  if (!thread_state || thread_state->context() != &ctx) {
    REXLOG_ERROR("ReGPU: guest call to {:08X} on a thread that does not own its context; "
                 "skipped",
                 address);
    return;
  }
  (ctx.r3.u32 == 0 ? g_vblank_interrupts : g_cp_interrupts).fetch_add(1,
                                                                      std::memory_order_relaxed);
  uint64_t args[] = {ctx.r3.u64, ctx.r4.u64};
  g_dispatcher->ExecuteInterrupt(thread_state, address, args, std::size(args));
}

// ExecuteInterrupt holds the global critical region, so no lock is taken
// here; only the active CPU is set, as ReXGlue's own dispatch does.
void HostInterruptLockAcquire(int cpu) {
  rex::system::XThread::GetCurrentThread()->SetActiveCpu(uint8_t(cpu));
}

void HostInterruptLockRelease() {}

std::string HostCpuUsage(double wall_seconds) {
  return ThreadCpuUsageText(wall_seconds);
}

// ReGPU's hang watchdog (no swap for 10 s, a renderer wait over 20 s) calls
// this; with LogState it reports the ring, last packet, wait, and callback.
void HostLogThreadStacks(const char* why) {
  {
    std::lock_guard lock(g_ring_mutex);
    REXLOG_WARN("ReGPU: hang report ({}): ring #{} {:08X} ({} dwords), rptr {} wptr {} "
                "writeback {}, callback {:08X} data {:08X}, {} swaps",
                why ? why : "", g_ring_generation, g_ring_physical, g_ring_dwords,
                regpu::driver::ReadRegister(kCpRbRptr), regpu::driver::ReadRegister(kCpRbWptr),
                ReadPhysicalDword(g_rptr_writeback_physical), g_interrupt_callback,
                g_interrupt_data, g_swaps.load());
  }
  REXLOG_WARN("ReGPU: thread stacks ({}):\n{}", why ? why : "", AllThreadStacksText(24));
  regpu::LogState();
}

std::string HostCurrentStack(int max_frames) {
  return CurrentStackText(max_frames);
}

void HostSlowFrame(double ms) {
  static std::atomic<uint64_t> count{0};
  const uint64_t n = ++count;
  if (n <= 20 || n % 100 == 0) {
    REXLOG_WARN("ReGPU: slow frame {:.1f} ms (#{})", ms, n);
  }
}

void TerminateHandler() {
  std::string detail = "ReGPU active (revision " + std::string(ReGpuRevision()) +
                       ")\nReGPU currentStack:\n" + CurrentStackText(24);
  WriteAbortReport("std::terminate", detail.c_str());
  regpu::LogCrashContext();
  std::abort();
}

// ReGPU installs its own terminate logger lazily from the command processor
// (on its first draw-worker query), so the handler is put back whenever it
// has been replaced.
void EnsureTerminateHandler() {
  if (std::get_terminate() == &TerminateHandler) {
    return;
  }
  static std::atomic<bool> installed{false};
  std::set_terminate(&TerminateHandler);
  REXLOG_INFO("ReGPU: {} the BFBC2 std::terminate handler",
              installed.exchange(true) ? "reinstalled" : "installed");
}

// On the first swap after a VdInitializeRingBuffer: the command processor
// must be reading the new ring, so both pointers lie inside it. ReGPU's state
// dump in regpu.log adds the last packet's address.
void CheckNewRing(uint64_t swaps) {
  if (!g_ring_check_pending.exchange(false, std::memory_order_acq_rel)) {
    return;
  }
  std::lock_guard lock(g_ring_mutex);
  const uint32_t rptr = regpu::driver::ReadRegister(kCpRbRptr);
  const uint32_t wptr = regpu::driver::ReadRegister(kCpRbWptr);
  const uint32_t writeback = ReadPhysicalDword(g_rptr_writeback_physical);
  const bool inside = rptr < g_ring_dwords && wptr < g_ring_dwords;
  const auto message = fmt::format(
      "ReGPU: ring #{} first swap (#{} overall): ring {:08X} ({} dwords), rptr {} wptr {} "
      "writeback {}, callback {:08X} data {:08X}",
      g_ring_generation, swaps, g_ring_physical, g_ring_dwords, rptr, wptr,
      writeback, g_interrupt_callback, g_interrupt_data);
  if (inside) {
    REXLOG_INFO("{}", message);
  } else {
    REXLOG_ERROR("{}; a pointer is outside the ring", message);
  }
  regpu::LogState();
}

void HostOnSwap(uint64_t frame) {
  const uint64_t n = g_swaps.fetch_add(1) + 1;
  // Swaps come from the command processor alone, so these need no lock.
  static auto last_time = std::chrono::steady_clock::now();
  static uint64_t last_vblanks = 0, last_cp = 0;
  CheckNewRing(n);
  if (n == 1) {
    REXLOG_INFO("ReGPU: first frame presented (frame {})", frame);
  } else if (n % 600 == 0) {
    const auto now = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(now - last_time).count();
    const uint64_t vblanks = g_vblank_interrupts.load(std::memory_order_relaxed);
    const uint64_t cp = g_cp_interrupts.load(std::memory_order_relaxed);
    REXLOG_INFO("ReGPU: {} frames presented; last {:.1f} s: {:.1f} fps, vblank interrupts "
                "{:.1f} Hz, command-processor interrupts {:.1f} Hz",
                n, seconds, 600 / seconds, (vblanks - last_vblanks) / seconds,
                (cp - last_cp) / seconds);
    last_time = now;
    last_vblanks = vblanks;
    last_cp = cp;
  }
  EnsureTerminateHandler();
  const int32_t terminate_after = REXCVAR_GET(bfbc2_regpu_force_terminate_after_swaps);
  if (terminate_after > 0 && n == uint64_t(terminate_after)) {
    REXLOG_WARN("ReGPU: forcing std::terminate after {} frames "
                "(bfbc2_regpu_force_terminate_after_swaps)",
                n);
    std::terminate();
  }
}

// Logging ------------------------------------------------------------------

std::string ReGpuSwitchesInEffect() {
  std::string out;
  wchar_t* block = GetEnvironmentStringsW();
  if (!block) {
    return out;
  }
  for (const wchar_t* entry = block; *entry; entry += wcslen(entry) + 1) {
    if (_wcsnicmp(entry, L"REGPU_", 6) != 0) {
      continue;
    }
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, entry, -1, nullptr, 0, nullptr, nullptr);
    std::string text(size_t(std::max(bytes - 1, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, entry, -1, text.data(), bytes, nullptr, nullptr);
    out += out.empty() ? text : " " + text;
  }
  FreeEnvironmentStringsW(block);
  return out.empty() ? "none" : out;
}

// ReGPU creates its device on the default adapter (D3D12CreateDevice with no
// adapter), which is DXGI adapter 0.
void DefaultAdapter(std::string& name, std::string& driver) {
  name = "unknown";
  driver = "unknown";
  Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
  Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
      FAILED(factory->EnumAdapters1(0, &adapter))) {
    return;
  }
  DXGI_ADAPTER_DESC1 desc{};
  if (SUCCEEDED(adapter->GetDesc1(&desc))) {
    char text[128] = {};
    WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, text, sizeof(text), nullptr, nullptr);
    name = text;
  }
  LARGE_INTEGER version{};
  if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version))) {
    const uint64_t v = uint64_t(version.QuadPart);
    driver = std::to_string(v >> 48) + "." + std::to_string((v >> 32) & 0xFFFF) + "." +
             std::to_string((v >> 16) & 0xFFFF) + "." + std::to_string(v & 0xFFFF);
  }
}

}  // namespace

const char* ReGpuRevision() {
  return BFBC2_REGPU_REVISION;
}

ReGpuGraphicsSystem::ReGpuGraphicsSystem() {
  if (g_instance_exists.exchange(true)) {
    REX_FATAL("Only one ReGPU graphics system may exist");
  }
}

ReGpuGraphicsSystem::~ReGpuGraphicsSystem() {
  BeginShutdown();
  g_instance_exists.store(false);
}

X_STATUS ReGpuGraphicsSystem::SetupPresentation(rex::ui::WindowedAppContext*) {
  presentation_ready_ = true;
  return X_STATUS_SUCCESS;
}

X_STATUS ReGpuGraphicsSystem::SetupGuestGpu(rex::runtime::FunctionDispatcher* function_dispatcher,
                                            rex::system::KernelState* kernel_state) {
  if (started_) {
    return X_STATUS_SUCCESS;
  }
  auto* runtime = rex::Runtime::instance();
  auto* window = runtime ? runtime->display_window() : nullptr;
  void* hwnd = window ? window->GetNativeWindowHandle() : nullptr;
  if (!hwnd) {
    REXLOG_ERROR("ReGPU needs the host window, but none exists (headless launch?)");
    return X_STATUS_UNSUCCESSFUL;
  }

  g_memory = function_dispatcher->memory();
  g_dispatcher = function_dispatcher;
  g_kernel_state = kernel_state;
  g_threads = new std::vector<rex::system::object_ref<rex::system::XHostThread>>();

  if (!g_memory->AddVirtualMappedRange(kGpuRegisterBase, 0xFFFF0000, 0x0000FFFF, nullptr,
                                       &ReadRegisterThunk, &WriteRegisterThunk)) {
    REXLOG_ERROR("ReGPU: cannot register the GPU MMIO range {:08X}", kGpuRegisterBase);
    return X_STATUS_UNSUCCESSFUL;
  }

  rex::system::X_VIDEO_MODE video_mode{};
  rex::kernel::xboxkrnl::VdQueryVideoMode(&video_mode);
  const uint32_t width = video_mode.display_width;
  const uint32_t height = video_mode.display_height;
  const double refresh_hz = float(video_mode.refresh_rate);
  const double configured_guest_vblank_hz =
      rex::cvar::Query<double>("bfbc2_regpu_guest_vblank_hz");
  const double guest_vblank_hz =
      configured_guest_vblank_hz > 0.0 ? configured_guest_vblank_hz : refresh_hz;

  const std::filesystem::path user_dir = runtime->cache_root() / "regpu" / ReGpuRevision() /
                                         fmt::format("{:08X}", kTitleId);
  std::error_code error;
  std::filesystem::create_directories(user_dir, error);
  if (error) {
    REXLOG_ERROR("ReGPU: cannot create cache directory '{}': {}", user_dir.string(),
                 error.message());
    return X_STATUS_UNSUCCESSFUL;
  }

  regpu::Config& config = regpu::GetConfig();
  config.width = width;
  config.height = height;
  config.aspectW = 0;
  config.aspectH = 0;
  config.fullscreen = false;  // the host window owns fullscreen
  config.vsync = rex::cvar::Query<bool>("vsync");
  // ReXGlue's present limiter is the frame cap; without it, ReGPU's cap is
  // effectively off (it never goes under 30 fps).
  config.maxFps = rex::cvar::Query<bool>("d3d12_present_frame_limiter")
                      ? uint32_t(std::lround(std::clamp(
                            rex::cvar::Query<double>("d3d12_present_frame_limiter_fps"), 30.0,
                            1000.0)))
                      : 1000;
  config.enhance = false;
  config.msaa = 1;
  config.upscaler = regpu::Config::Upscaler::Off;
  config.uploadRingMB = 0;
  config.userDir = user_dir;
  config.windowTitle = L"Battlefield: Bad Company 2";
  config.hostWindow = hwnd;

  regpu::Host& host = regpu::GetHost();
  host.base = g_memory->virtual_membase();
  host.physicalSection = nullptr;  // the safe copy path
  host.alloc = &HostAlloc;
  host.createThread = &HostCreateThread;
  host.currentPcr = &HostCurrentPcr;
  host.guestCall = &HostGuestCall;
  host.interruptLockAcquire = &HostInterruptLockAcquire;
  host.interruptLockRelease = &HostInterruptLockRelease;
  // Diagnostics only: none of these change guest rendering.
  host.cpuUsage = &HostCpuUsage;
  host.onSwap = &HostOnSwap;
  host.logThreadStacks = &HostLogThreadStacks;
  host.currentStack = &HostCurrentStack;
  host.slowFrame = &HostSlowFrame;
  // Left unset until BFBC2 evidence asks for them: resolveWriteback,
  // rewriteShader, onDraw, clearBeforeDraw, staticShaders, pipelineSeed,
  // bootScreen.

  std::string adapter, driver;
  DefaultAdapter(adapter, driver);
  REXLOG_INFO(
      "Graphics system: ReGPU {} (experimental, D3D12); adapter '{}', driver {}; output "
      "{}x{}, vsync {}, frame cap {}, video refresh {:.2f} Hz, guest vblank {:.2f} Hz; cache "
      "'{}'; REGPU_* switches: {}",
      ReGpuRevision(), adapter, driver, width, height, config.vsync ? "on" : "off",
      config.maxFps, refresh_hz, guest_vblank_hz, user_dir.string(), ReGpuSwitchesInEffect());
  if (width != 1280 || height != 720) {
    REXLOG_WARN("ReGPU assumes the title draws at 1280x720; the guest video mode is {}x{}",
                width, height);
  }

  regpu::Start();
  regpu::driver::SetRefreshRate(guest_vblank_hz);
  EnsureTerminateHandler();
  started_ = true;
  REXLOG_INFO("ReGPU started on the host window; it has no stop-and-join API, so its threads "
              "run until the process exits");
  return X_STATUS_SUCCESS;
}

void ReGpuGraphicsSystem::InitializeRingBuffer(uint32_t ptr, uint32_t size_log2) {
  std::lock_guard lock(g_ring_mutex);
  REXLOG_INFO("ReGPU: VdInitializeRingBuffer({:08X}, {}) = {} bytes", ptr, size_log2,
              1u << (size_log2 + 3));
  if (g_ring_generation) {
    REXLOG_INFO("ReGPU: ring #{} ({:08X}, {} dwords) replaced after {} swaps: rptr {} wptr {} "
                "writeback {}",
                g_ring_generation, g_ring_physical, g_ring_dwords, g_swaps.load(),
                regpu::driver::ReadRegister(kCpRbRptr), regpu::driver::ReadRegister(kCpRbWptr),
                ReadPhysicalDword(g_rptr_writeback_physical));
    regpu::LogState();
  }
  regpu::driver::InitializeRingBuffer(ptr, size_log2);
  ++g_ring_generation;
  g_ring_physical = ptr;
  g_ring_dwords = (1u << (size_log2 + 3)) / 4;
  const uint32_t rptr = regpu::driver::ReadRegister(kCpRbRptr);
  const uint32_t wptr = regpu::driver::ReadRegister(kCpRbWptr);
  if (rptr || wptr) {
    REXLOG_ERROR("ReGPU: ring #{} starts with rptr {} wptr {}, not 0", g_ring_generation, rptr,
                 wptr);
  }
  g_ring_check_pending.store(true, std::memory_order_release);
}

void ReGpuGraphicsSystem::EnableReadPointerWriteBack(uint32_t ptr, uint32_t block_size_log2) {
  std::lock_guard lock(g_ring_mutex);
  REXLOG_INFO("ReGPU: VdEnableRingBufferRPtrWriteBack({:08X}, {}) for ring #{}, was {:08X}", ptr,
              block_size_log2, g_ring_generation, g_rptr_writeback_physical);
  regpu::driver::EnableReadPointerWriteBack(ptr, block_size_log2);
  g_rptr_writeback_physical = ptr & 0x1FFFFFFF;
}

void ReGpuGraphicsSystem::SetInterruptCallback(uint32_t callback, uint32_t user_data) {
  std::lock_guard lock(g_ring_mutex);
  REXLOG_INFO("ReGPU: VdSetGraphicsInterruptCallback({:08X}, {:08X}), was ({:08X}, {:08X})",
              callback, user_data, g_interrupt_callback, g_interrupt_data);
  regpu::driver::SetInterruptCallback(callback, user_data);
  g_interrupt_callback = callback;
  g_interrupt_data = user_data;
}

void ReGpuGraphicsSystem::InitializeShaderStorage(const std::filesystem::path&, uint32_t title_id,
                                                  bool) {
  if (title_id != kTitleId) {
    REXLOG_ERROR("ReGPU: title {:08X} is not BFBC2 ({:08X}); its caches are under the BFBC2 "
                 "directory",
                 title_id, kTitleId);
    return;
  }
  REXLOG_INFO("ReGPU: title {:08X} matches its cache directory", title_id);
}

void ReGpuGraphicsSystem::BeginShutdown() {
  if (!started_ || g_shutting_down.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  REXLOG_INFO("ReGPU: shutdown began after {} presented frames; guest calls and new guest "
              "threads are now no-ops",
              g_swaps.load());
  regpu::SaveCaches();
  REXLOG_INFO("ReGPU: caches saved");
}

void ReGpuGraphicsSystem::Shutdown() {
  BeginShutdown();
  if (started_) {
    std::lock_guard lock(g_threads_mutex);
    REXLOG_INFO("ReGPU: {} guest threads left parked (no stop-and-join API)",
                g_threads ? g_threads->size() : 0);
  }
}

}  // namespace bfbc2
