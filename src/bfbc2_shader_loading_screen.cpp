// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_shader_loading_screen.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/graphics/flags.h>
#include <rex/graphics/pipeline/texture/cache.h>
#include <rex/graphics/shader_storage_progress.h>
#include <rex/logging.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/ui/imgui_drawer.h>
#if REX_HAS_D3D12
#include <rex/graphics/d3d12/graphics_system.h>
#include <rex/ui/d3d12/d3d12_provider.h>
#endif

REXCVAR_DEFINE_BOOL(bfbc2_precompile_shaders, true, "BFBC2",
                    "Build the pipelines in bfbc2_pipeline_list.bin before the game starts "
                    "(Direct3D 12)");

namespace bfbc2 {
namespace {

// Long enough that a start with nothing to build does not flash a window.
constexpr std::chrono::milliseconds kAppearDelay{600};

// The list describes pipelines of the render target view path. ReXGlue uses
// rasterizer-ordered views on Intel graphics unless the setting says otherwise.
bool UsesRenderTargetViews(rex::system::IGraphicsSystem* graphics_system) {
  const std::string path = REXCVAR_GET(render_target_path_d3d12);
  if (path == "rtv" || path == "rov") {
    return path == "rtv";
  }
#if REX_HAS_D3D12
  const auto* provider =
      static_cast<const rex::ui::d3d12::D3D12Provider*>(graphics_system->provider());
  return provider && provider->GetAdapterVendorID() !=
                         rex::ui::GraphicsProvider::GpuVendorID::kIntel;
#else
  (void)graphics_system;
  return false;
#endif
}

void LogResult(const ShaderPrepareResult& result, double seconds) {
  for (const std::string& warning : result.warnings) {
    REXLOG_WARN("[Report] Shader preparation: {}", warning);
  }
  switch (result.status) {
    case ShaderPrepareStatus::kPrepared:
      REXLOG_INFO(
          "[Report] Shader preparation: {} pipelines listed, added {} pipelines and {} shaders "
          "from the game files in {:.1f} s ({} not available)",
          result.listed_pipelines, result.added_pipelines, result.added_shaders, seconds,
          result.missing_pipelines);
      break;
    case ShaderPrepareStatus::kAlreadyPrepared:
      REXLOG_INFO("[Report] Shader preparation: already done for these {} pipelines",
                  result.listed_pipelines);
      break;
    case ShaderPrepareStatus::kNoList:
      REXLOG_INFO("[Report] Shader preparation: no {} beside the executable",
                  kPipelineListFileName);
      break;
    case ShaderPrepareStatus::kVersionMismatch:
      REXLOG_WARN(
          "[Report] Shader preparation: the shader storage is from another version than the "
          "pipeline list, not changed");
      break;
    case ShaderPrepareStatus::kStopped:
      REXLOG_INFO("[Report] Shader preparation: stopped after {:.1f} s", seconds);
      break;
    case ShaderPrepareStatus::kFailed:
      REXLOG_WARN("[Report] Shader preparation failed: {}", result.error);
      break;
  }
}

void CenteredText(const char* text) {
  const float width = ImGui::CalcTextSize(text).x;
  ImGui::SetCursorPosX(std::max(0.0f, (ImGui::GetWindowWidth() - width) * 0.5f));
  ImGui::TextUnformatted(text);
}

}  // namespace

ShaderLoadingScreen::ShaderLoadingScreen(rex::ui::ImGuiDrawer* drawer, PollGamepad poll_gamepad)
    : ImGuiDialog(drawer), poll_gamepad_(std::move(poll_gamepad)) {
  progress_.host_stop = &rex::graphics::GetShaderStorageProgress().stop_requested;
}

ShaderLoadingScreen::~ShaderLoadingScreen() = default;

bool ShaderLoadingScreen::Supports(rex::system::IGraphicsSystem* graphics_system) {
#if REX_HAS_D3D12
  return REXCVAR_GET(bfbc2_precompile_shaders) && rex::cvar::Query<bool>("store_shaders") &&
         dynamic_cast<rex::graphics::d3d12::D3D12GraphicsSystem*>(graphics_system) != nullptr;
#else
  (void)graphics_system;
  return false;
#endif
}

void ShaderLoadingScreen::Prepare(rex::system::IGraphicsSystem* graphics_system,
                                  const std::filesystem::path& game_data_root,
                                  const std::filesystem::path& cache_root, uint32_t title_id) {
  bool prepared = false;
  if (UsesRenderTargetViews(graphics_system)) {
    ShaderPrepareOptions options;
    options.list_path = rex::filesystem::GetAppRootFolder() / kPipelineListFileName;
    options.game_data_root = game_data_root;
    options.cache_root = cache_root;
    options.title_id = title_id;
    rex::graphics::TextureCache::GetConfigDrawResolutionScale(options.scale_x, options.scale_y);
    const Clock::time_point start = Clock::now();
    const ShaderPrepareResult result = PrepareShaderStorage(options, progress_);
    LogResult(result, std::chrono::duration<double>(Clock::now() - start).count());
    prepared = result.status == ShaderPrepareStatus::kPrepared;
  } else {
    REXLOG_INFO(
        "[Report] Shader preparation: not used, the pipeline list is for render target views");
  }
  preparing_.store(false);
  if (prepared && skipped_.load()) {
    // The skip came too late to stop the preparation, and Skip may still have
    // seen it running.
    rex::graphics::GetShaderStorageProgress().stop_requested.store(true);
  }
}

void ShaderLoadingScreen::Skip() {
  if (skipped_.exchange(true)) {
    return;
  }
  REXLOG_INFO("[Report] Shader preparation: skipped by the player");
  progress_.stop_requested.store(true);
  if (!preparing_.load()) {
    rex::graphics::GetShaderStorageProgress().stop_requested.store(true);
  }
}

void ShaderLoadingScreen::OnDraw(ImGuiIO& io) {
  if (Clock::now() - created_ < kAppearDelay) {
    return;
  }
  rex::input::X_INPUT_GAMEPAD gamepad{};
  const bool has_gamepad = poll_gamepad_(&gamepad);
  gamepad_buttons_.Update(MenuButtons(gamepad));
  if (gamepad_buttons_.Pressed(rex::input::X_INPUT_GAMEPAD_B)) {
    Skip();
  }
  // The game's other overlays are drawn over a picture, but this text is all
  // there is to see, so it also grows with a large screen.
  const float dpi_scale = ImGui::GetStyle().FontScaleDpi;
  ImGui::PushFont(imgui_drawer()->ui_font(),
                  std::max(16.0f, io.DisplaySize.y / 50.0f / dpi_scale));
  const float unit = ImGui::GetFontSize();
  const float width = std::min(io.DisplaySize.x * 0.9f, unit * 34.0f);
  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                          ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(unit * 1.5f, unit * 1.2f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(unit * 0.5f, unit * 0.7f));
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_AlwaysAutoResize;
  if (ImGui::Begin("##shader-loading", nullptr, flags)) {
    const rex::graphics::ShaderStorageProgress& storage =
        rex::graphics::GetShaderStorageProgress();
    uint32_t done;
    uint32_t total;
    char status[96];
    if (preparing_.load(std::memory_order_acquire)) {
      done = progress_.packages_done.load(std::memory_order_relaxed);
      total = progress_.packages_total.load(std::memory_order_relaxed);
      std::snprintf(status, sizeof(status), "Reading shaders from your game files");
    } else {
      done = storage.pipelines_created.load(std::memory_order_relaxed);
      total = storage.pipelines_total.load(std::memory_order_relaxed);
      std::snprintf(status, sizeof(status), "Building shaders: %u of %u", done, total);
    }
    CenteredText("Preparing shaders");
    ImGui::ProgressBar(total ? float(done) / float(total) : 0.0f, ImVec2(-1.0f, 0.0f), "");
    CenteredText(skipped_.load() ? "Starting the game" : status);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(
        "This makes the game stutter less. It only takes long the first time, or after you change "
        "the render scale or update your graphics driver.");
    ImGui::PopTextWrapPos();
    const char* const skip_label = has_gamepad ? "Skip (Esc or B)" : "Skip (Esc)";
    const float button_width = ImGui::CalcTextSize(skip_label).x + unit * 2.0f;
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - button_width) * 0.5f);
    ImGui::BeginDisabled(skipped_.load());
    if (ImGui::Button(skip_label, ImVec2(button_width, 0.0f))) {
      Skip();
    }
    ImGui::EndDisabled();
  }
  ImGui::End();
  ImGui::PopStyleVar(2);
  ImGui::PopFont();
}

}  // namespace bfbc2
