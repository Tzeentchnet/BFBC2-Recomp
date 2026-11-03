#include "bfbc2_launcher_config.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <commctrl.h>
#include <shobjidl.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kWindowClassName[] = L"Bfbc2RecompLauncherWindow";
constexpr wchar_t kWindowTitle[] =
    L"Battlefield: Bad Company 2 Recomp Launcher";

enum ControlId {
  kGamePathEdit = 100,
  kBrowseButton,
  kBackendCombo,
  kResolutionCombo,
  kRenderScaleCombo,
  kFullscreenCheck,
  kMonitorCombo,
  kVsyncCheck,
  kInputBackendCombo,
  kMnkCheck,
  kCaptureMouseCheck,
  kAudioBufferCombo,
  kSaveButton,
  kLaunchButton,
  kStatusLabel,
};

struct Choice {
  const wchar_t *label;
  const char *value;
};

constexpr std::array<Choice, 3> kBackendChoices = {{
    {L"Auto (prefer Direct3D 12)", "auto"},
    {L"Direct3D 12", "d3d12"},
    {L"Vulkan", "vulkan"},
}};
constexpr std::array<Choice, 4> kResolutionChoices = {{
    {L"1280 x 720", "720p"},
    {L"1920 x 1080", "1080p"},
    {L"2560 x 1440", "1440p"},
    {L"3840 x 2160", "4k"},
}};
constexpr std::array<const wchar_t *, 3> kRenderScaleLabels = {
    L"1x (native 720p base)", L"2x (default)", L"3x"};
constexpr std::array<const wchar_t *, 5> kMonitorLabels = {
    L"Auto / current monitor", L"Monitor 1", L"Monitor 2", L"Monitor 3",
    L"Monitor 4"};
constexpr std::array<Choice, 2> kInputBackendChoices = {{
    {L"XInput", "xinput"},
    {L"SDL", "sdl"},
}};
constexpr std::array<const wchar_t *, 4> kAudioBufferLabels = {
    L"Auto", L"512 frames (low latency)", L"1024 frames",
    L"2048 frames (most stable)"};
constexpr std::array<int, 4> kAudioBufferValues = {0, 512, 1024, 2048};

constexpr wchar_t kGamePathTooltip[] =
    L"Folder containing the extracted Xbox 360 game files. The launcher "
    L"requires Default.xex in this folder.";
constexpr wchar_t kGraphicsApiTooltip[] =
    L"Selects the host graphics backend used to emulate the Xbox 360 GPU. "
    L"Auto prefers Direct3D 12. Changing this requires restarting the game.";
constexpr wchar_t kBaseResolutionTooltip[] =
    L"Sets the guest video mode and the initial game window/presentation "
    L"size.\n\nThis is independent of Internal render scale: it controls the "
    L"output size, not the supersampling multiplier used for emulated draw "
    L"targets.";
constexpr wchar_t kRenderScaleTooltip[] =
    L"Multiplies emulated Xbox draw targets in both dimensions before "
    L"presentation. For a 1280 x 720 guest target, 1x is 1280 x 720, 2x is "
    L"nominally 2560 x 1440, and 3x is nominally 3840 x 2160.\n\n2x uses up "
    L"to four times as many pixels and 3x up to nine times as many. Higher "
    L"values may improve image quality but use more GPU time and memory. Some "
    L"rendering or presentation paths may remain unscaled.";
constexpr wchar_t kMonitorTooltip[] =
    L"Selects the display used when the game starts. Auto uses the current "
    L"or default monitor. Changing this requires restarting the game.";
constexpr wchar_t kFullscreenTooltip[] =
    L"Starts the game in fullscreen mode on the selected display. Changing "
    L"this requires restarting the game.";
constexpr wchar_t kVsyncTooltip[] =
    L"Synchronizes presentation to the display refresh rate to reduce "
    L"tearing. This may add latency. It can also be changed from the in-game "
    L"Escape menu.";
constexpr wchar_t kInputBackendTooltip[] =
    L"Selects the host controller API. XInput is the normal Windows choice; "
    L"SDL may help with controllers not exposed through XInput. Changing "
    L"this requires restarting the game.";
constexpr wchar_t kAudioBufferTooltip[] =
    L"Controls how many audio frames are buffered. Smaller buffers can reduce "
    L"latency but are more likely to crackle or underrun; larger buffers are "
    L"more stable but add latency. Auto lets the audio driver choose. "
    L"Changing this requires restarting the game.";
constexpr wchar_t kMnkTooltip[] =
    L"Maps keyboard and mouse input to a virtual Xbox 360 controller. This "
    L"port does not use the original PC game's input backend. It can also be "
    L"changed from the in-game Escape menu.";
constexpr wchar_t kCaptureMouseTooltip[] =
    L"Uses relative mouse input for camera control and keeps the pointer in "
    L"the game while playing. Capture releases when the game loses focus or "
    L"the in-game menu opens.";
constexpr wchar_t kSaveTooltip[] =
    L"Saves the selected values to bfbc2_recomp.toml without starting the "
    L"game.";
constexpr wchar_t kLaunchTooltip[] =
    L"Saves the selected values, starts bfbc2_recomp.exe, and closes this "
    L"launcher.";

std::wstring Utf8ToWide(std::string_view value) {
  if (value.empty()) {
    return {};
  }
  const int count =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                          static_cast<int>(value.size()), nullptr, 0);
  if (count <= 0) {
    return {};
  }
  std::wstring result(static_cast<size_t>(count), L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                      static_cast<int>(value.size()), result.data(), count);
  return result;
}

std::string WideToUtf8(std::wstring_view value) {
  if (value.empty()) {
    return {};
  }
  const int count = WideCharToMultiByte(
      CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
      static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
  if (count <= 0) {
    return {};
  }
  std::string result(static_cast<size_t>(count), '\0');
  WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                      static_cast<int>(value.size()), result.data(), count,
                      nullptr, nullptr);
  return result;
}

std::wstring WindowText(HWND control) {
  const int length = GetWindowTextLengthW(control);
  std::wstring value(static_cast<size_t>(length), L'\0');
  if (length > 0) {
    GetWindowTextW(control, value.data(), length + 1);
  }
  return value;
}

template <size_t Size>
int ChoiceIndex(const std::array<Choice, Size> &choices,
                std::string_view value) {
  for (size_t i = 0; i < choices.size(); ++i) {
    if (std::string_view(choices[i].value) == value) {
      return static_cast<int>(i);
    }
  }
  return 0;
}

class LauncherWindow {
public:
  LauncherWindow(HINSTANCE instance, std::filesystem::path executable_directory,
                 std::filesystem::path config_path,
                 bfbc2::LauncherSettings settings)
      : instance_(instance),
        executable_directory_(std::move(executable_directory)),
        config_path_(std::move(config_path)), settings_(std::move(settings)) {}

  ~LauncherWindow() {
    if (font_) {
      DeleteObject(font_);
    }
  }

  bool Create(int show_command) {
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = &LauncherWindow::WindowProcThunk;
    window_class.hInstance = instance_;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = LoadIconW(instance_, L"MAINICON");
    window_class.hIconSm = window_class.hIcon;
    window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    window_class.lpszClassName = kWindowClassName;
    if (!RegisterClassExW(&window_class) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
      return false;
    }

    RECT window_rect{0, 0, 820, 650};
    AdjustWindowRectEx(&window_rect,
                       WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                       FALSE, WS_EX_APPWINDOW);
    window_ = CreateWindowExW(
        WS_EX_APPWINDOW, kWindowClassName, kWindowTitle,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, CW_USEDEFAULT,
        CW_USEDEFAULT, window_rect.right - window_rect.left,
        window_rect.bottom - window_rect.top, nullptr, nullptr, instance_,
        this);
    if (!window_) {
      return false;
    }

    ShowWindow(window_, show_command);
    UpdateWindow(window_);
    return true;
  }

private:
  static LRESULT CALLBACK WindowProcThunk(HWND window, UINT message,
                                          WPARAM wparam, LPARAM lparam) {
    LauncherWindow *self = reinterpret_cast<LauncherWindow *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      auto *create = reinterpret_cast<CREATESTRUCTW *>(lparam);
      self = static_cast<LauncherWindow *>(create->lpCreateParams);
      self->window_ = window;
      SetWindowLongPtrW(window, GWLP_USERDATA,
                        reinterpret_cast<LONG_PTR>(self));
    }
    return self ? self->WindowProc(message, wparam, lparam)
                : DefWindowProcW(window, message, wparam, lparam);
  }

  HWND AddControl(const wchar_t *class_name, const wchar_t *text, DWORD style,
                  DWORD extended_style, int x, int y, int width, int height,
                  int id = 0) {
    HWND control = CreateWindowExW(
        extended_style, class_name, text, WS_CHILD | WS_VISIBLE | style, x, y,
        width, height, window_,
        id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
        instance_, nullptr);
    if (control && font_) {
      SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }
    return control;
  }

  HWND AddLabel(const wchar_t *text, int x, int y, int width, int height) {
    return AddControl(L"STATIC", text, SS_LEFT, 0, x, y, width, height);
  }

  HWND AddCombo(int id, int x, int y, int width) {
    return AddControl(WC_COMBOBOXW, L"",
                      CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                      WS_EX_CLIENTEDGE, x, y, width, 240, id);
  }

  void CreateTooltipControl() {
    tooltip_ = CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, window_, nullptr, instance_, nullptr);
    if (!tooltip_) {
      ReportTooltipFailure();
      return;
    }

    SetWindowPos(tooltip_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, 520);
    SendMessageW(tooltip_, TTM_SETDELAYTIME, TTDT_AUTOPOP, 20000);
  }

  void AddTooltip(HWND control, const wchar_t *text) {
    if (!tooltip_ || !control) {
      return;
    }

    TOOLINFOW tool_info{};
    tool_info.cbSize = TTTOOLINFOW_V1_SIZE;
    tool_info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    tool_info.hwnd = window_;
    tool_info.uId = reinterpret_cast<UINT_PTR>(control);
    tool_info.lpszText = const_cast<LPWSTR>(text);
    if (!SendMessageW(tooltip_, TTM_ADDTOOLW, 0,
                      reinterpret_cast<LPARAM>(&tool_info))) {
      ReportTooltipFailure();
    }
  }

  void AddSettingTooltip(HWND label, HWND control, const wchar_t *text) {
    AddTooltip(label, text);
    AddTooltip(control, text);
  }

  void ReportTooltipFailure() {
    if (tooltip_failure_reported_) {
      return;
    }
    tooltip_failure_reported_ = true;
    MessageBoxW(window_,
                L"Windows could not create one or more launcher tooltips.",
                L"Launcher tooltip error", MB_OK | MB_ICONWARNING);
  }

  template <size_t Size>
  void FillChoiceCombo(HWND combo, const std::array<Choice, Size> &choices,
                       std::string_view selected) {
    for (const Choice &choice : choices) {
      SendMessageW(combo, CB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(choice.label));
    }
    SendMessageW(combo, CB_SETCURSEL, ChoiceIndex(choices, selected), 0);
  }

  void FillLabelCombo(HWND combo, const wchar_t *const *labels, size_t count,
                      int selected) {
    for (size_t i = 0; i < count; ++i) {
      SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(labels[i]));
    }
    SendMessageW(combo, CB_SETCURSEL,
                 static_cast<WPARAM>(
                     std::clamp(selected, 0, static_cast<int>(count) - 1)),
                 0);
  }

  void CreateControls() {
    font_ = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    CreateTooltipControl();

    AddLabel(L"Battlefield: Bad Company 2 Recomp", 24, 18, 760, 30);
    AddLabel(
        L"Configure startup and restart-required options here. Press Escape "
        L"in-game for settings that are safe to change while running.",
        24, 48, 760, 44);

    AddControl(L"BUTTON", L"Game files", BS_GROUPBOX, 0, 18, 92, 784, 86);
    HWND game_path_label = AddLabel(L"Extracted game folder", 34, 120, 160, 24);
    game_path_edit_ = AddControl(L"EDIT", settings_.game_data_root.c_str(),
                                 ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                                 194, 116, 476, 28, kGamePathEdit);
    HWND browse_button =
        AddControl(L"BUTTON", L"Browse...", BS_PUSHBUTTON | WS_TABSTOP, 0, 680,
                   115, 104, 30, kBrowseButton);
    AddSettingTooltip(game_path_label, game_path_edit_, kGamePathTooltip);
    AddTooltip(browse_button, kGamePathTooltip);

    AddControl(L"BUTTON", L"Graphics and display", BS_GROUPBOX, 0, 18, 188, 784,
               214);
    HWND backend_label = AddLabel(L"Graphics API", 34, 218, 180, 24);
    backend_combo_ = AddCombo(kBackendCombo, 224, 214, 300);
    FillChoiceCombo(backend_combo_, kBackendChoices, settings_.gpu_backend);
    AddSettingTooltip(backend_label, backend_combo_, kGraphicsApiTooltip);

    HWND resolution_label = AddLabel(L"Base resolution", 34, 258, 180, 24);
    resolution_combo_ = AddCombo(kResolutionCombo, 224, 254, 300);
    FillChoiceCombo(resolution_combo_, kResolutionChoices,
                    settings_.resolution);
    AddSettingTooltip(resolution_label, resolution_combo_,
                      kBaseResolutionTooltip);

    HWND render_scale_label =
        AddLabel(L"Internal render scale", 34, 298, 180, 24);
    render_scale_combo_ = AddCombo(kRenderScaleCombo, 224, 294, 300);
    FillLabelCombo(render_scale_combo_, kRenderScaleLabels.data(),
                   kRenderScaleLabels.size(), settings_.resolution_scale - 1);
    AddSettingTooltip(render_scale_label, render_scale_combo_,
                      kRenderScaleTooltip);

    HWND monitor_label = AddLabel(L"Display monitor", 34, 338, 180, 24);
    monitor_combo_ = AddCombo(kMonitorCombo, 224, 334, 300);
    FillLabelCombo(monitor_combo_, kMonitorLabels.data(), kMonitorLabels.size(),
                   settings_.monitor);
    AddSettingTooltip(monitor_label, monitor_combo_, kMonitorTooltip);

    fullscreen_check_ =
        AddControl(L"BUTTON", L"Fullscreen", BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                   560, 218, 210, 26, kFullscreenCheck);
    SendMessageW(fullscreen_check_, BM_SETCHECK,
                 settings_.fullscreen ? BST_CHECKED : BST_UNCHECKED, 0);
    AddTooltip(fullscreen_check_, kFullscreenTooltip);
    vsync_check_ =
        AddControl(L"BUTTON", L"Vertical sync", BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                   560, 258, 210, 26, kVsyncCheck);
    SendMessageW(vsync_check_, BM_SETCHECK,
                 settings_.vsync ? BST_CHECKED : BST_UNCHECKED, 0);
    AddTooltip(vsync_check_, kVsyncTooltip);

    AddControl(L"BUTTON", L"Input and audio", BS_GROUPBOX, 0, 18, 414, 784,
               136);
    HWND input_backend_label =
        AddLabel(L"Controller backend", 34, 444, 180, 24);
    input_backend_combo_ = AddCombo(kInputBackendCombo, 224, 440, 300);
    FillChoiceCombo(input_backend_combo_, kInputBackendChoices,
                    settings_.input_backend);
    AddSettingTooltip(input_backend_label, input_backend_combo_,
                      kInputBackendTooltip);

    HWND audio_buffer_label = AddLabel(L"Audio buffer", 34, 486, 180, 24);
    audio_buffer_combo_ = AddCombo(kAudioBufferCombo, 224, 482, 300);
    int audio_index = 0;
    for (size_t i = 0; i < kAudioBufferValues.size(); ++i) {
      if (kAudioBufferValues[i] == settings_.audio_device_sample_frames) {
        audio_index = static_cast<int>(i);
        break;
      }
    }
    FillLabelCombo(audio_buffer_combo_, kAudioBufferLabels.data(),
                   kAudioBufferLabels.size(), audio_index);
    AddSettingTooltip(audio_buffer_label, audio_buffer_combo_,
                      kAudioBufferTooltip);

    mnk_check_ = AddControl(L"BUTTON", L"Enable mouse and keyboard",
                            BS_AUTOCHECKBOX | WS_TABSTOP, 0, 535, 444, 260, 26,
                            kMnkCheck);
    SendMessageW(mnk_check_, BM_SETCHECK,
                 settings_.mnk_mode ? BST_CHECKED : BST_UNCHECKED, 0);
    AddTooltip(mnk_check_, kMnkTooltip);
    capture_mouse_check_ = AddControl(L"BUTTON", L"Capture mouse while playing",
                                      BS_AUTOCHECKBOX | WS_TABSTOP, 0, 535, 486,
                                      260, 26, kCaptureMouseCheck);
    SendMessageW(capture_mouse_check_, BM_SETCHECK,
                 settings_.mnk_capture_mouse ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(capture_mouse_check_, settings_.mnk_mode);
    AddTooltip(capture_mouse_check_, kCaptureMouseTooltip);

    status_label_ = AddLabel(L"Settings are loaded from bfbc2_recomp.toml.", 24,
                             566, 540, 28);
    SetWindowLongPtrW(status_label_, GWLP_ID, kStatusLabel);
    HWND save_button =
        AddControl(L"BUTTON", L"Save Settings", BS_PUSHBUTTON | WS_TABSTOP, 0,
                   570, 558, 110, 38, kSaveButton);
    HWND launch_button =
        AddControl(L"BUTTON", L"Launch Game", BS_DEFPUSHBUTTON | WS_TABSTOP, 0,
                   690, 558, 110, 38, kLaunchButton);
    AddTooltip(save_button, kSaveTooltip);
    AddTooltip(launch_button, kLaunchTooltip);
  }

  bool ReadControls(bfbc2::LauncherSettings &settings, std::string &error) {
    settings = settings_;
    settings.game_data_root =
        std::filesystem::path(WindowText(game_path_edit_));

    const int backend =
        static_cast<int>(SendMessageW(backend_combo_, CB_GETCURSEL, 0, 0));
    const int resolution =
        static_cast<int>(SendMessageW(resolution_combo_, CB_GETCURSEL, 0, 0));
    const int render_scale =
        static_cast<int>(SendMessageW(render_scale_combo_, CB_GETCURSEL, 0, 0));
    const int monitor =
        static_cast<int>(SendMessageW(monitor_combo_, CB_GETCURSEL, 0, 0));
    const int input_backend = static_cast<int>(
        SendMessageW(input_backend_combo_, CB_GETCURSEL, 0, 0));
    const int audio =
        static_cast<int>(SendMessageW(audio_buffer_combo_, CB_GETCURSEL, 0, 0));
    if (backend < 0 || resolution < 0 || render_scale < 0 || monitor < 0 ||
        input_backend < 0 || audio < 0) {
      error = "One or more launcher selections are invalid.";
      return false;
    }

    settings.gpu_backend = kBackendChoices[backend].value;
    settings.resolution = kResolutionChoices[resolution].value;
    settings.resolution_scale = render_scale + 1;
    settings.monitor = monitor;
    settings.fullscreen =
        SendMessageW(fullscreen_check_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    settings.vsync =
        SendMessageW(vsync_check_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    settings.input_backend = kInputBackendChoices[input_backend].value;
    settings.audio_device_sample_frames = kAudioBufferValues[audio];
    settings.mnk_mode =
        SendMessageW(mnk_check_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    settings.mnk_capture_mouse =
        SendMessageW(capture_mouse_check_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    return bfbc2::ValidateLauncherSettings(settings, true, error);
  }

  bool SaveSettings() {
    bfbc2::LauncherSettings settings;
    std::string error;
    if (!ReadControls(settings, error) ||
        !bfbc2::SaveLauncherSettings(config_path_, settings, error)) {
      SetStatus(Utf8ToWide(error));
      MessageBoxW(window_, Utf8ToWide(error).c_str(), L"Cannot save settings",
                  MB_OK | MB_ICONERROR);
      return false;
    }
    settings_ = std::move(settings);
    SetStatus(L"Settings saved.");
    return true;
  }

  void LaunchGame() {
    if (!SaveSettings()) {
      return;
    }

    const std::filesystem::path game_executable =
        executable_directory_ / "bfbc2_recomp.exe";
    std::error_code error;
    if (!std::filesystem::is_regular_file(game_executable, error)) {
      const std::wstring message =
          L"bfbc2_recomp.exe was not found next to the launcher.";
      SetStatus(message);
      MessageBoxW(window_, message.c_str(), L"Cannot launch game",
                  MB_OK | MB_ICONERROR);
      return;
    }

    std::wstring command_line =
        bfbc2::BuildGameLaunchCommandLine(game_executable);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(game_executable.c_str(), command_line.data(), nullptr,
                        nullptr, FALSE, 0, nullptr,
                        executable_directory_.c_str(), &startup, &process)) {
      const std::wstring message =
          L"Could not start bfbc2_recomp.exe (Windows error " +
          std::to_wstring(GetLastError()) + L").";
      SetStatus(message);
      MessageBoxW(window_, message.c_str(), L"Cannot launch game",
                  MB_OK | MB_ICONERROR);
      return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    DestroyWindow(window_);
  }

  void BrowseForGameData() {
    IFileOpenDialog *dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
      MessageBoxW(window_, L"Windows could not open the folder picker.",
                  L"Browse failed", MB_OK | MB_ICONERROR);
      return;
    }

    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dialog->SetTitle(L"Select the extracted BFBC2 game folder");

    const std::wstring current_path = WindowText(game_path_edit_);
    IShellItem *initial_folder = nullptr;
    if (!current_path.empty() &&
        SUCCEEDED(SHCreateItemFromParsingName(current_path.c_str(), nullptr,
                                              IID_PPV_ARGS(&initial_folder)))) {
      dialog->SetFolder(initial_folder);
      initial_folder->Release();
    }

    if (SUCCEEDED(dialog->Show(window_))) {
      IShellItem *selection = nullptr;
      if (SUCCEEDED(dialog->GetResult(&selection))) {
        PWSTR path = nullptr;
        if (SUCCEEDED(selection->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
          SetWindowTextW(game_path_edit_, path);
          CoTaskMemFree(path);
        }
        selection->Release();
      }
    }
    dialog->Release();
  }

  void SetStatus(std::wstring_view status) {
    SetWindowTextW(status_label_, std::wstring(status).c_str());
  }

  LRESULT WindowProc(UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CREATE:
      CreateControls();
      return 0;
    case WM_COMMAND: {
      const int id = LOWORD(wparam);
      const int notification = HIWORD(wparam);
      if (id == kBrowseButton && notification == BN_CLICKED) {
        BrowseForGameData();
        return 0;
      }
      if (id == kMnkCheck && notification == BN_CLICKED) {
        const bool enabled =
            SendMessageW(mnk_check_, BM_GETCHECK, 0, 0) == BST_CHECKED;
        EnableWindow(capture_mouse_check_, enabled);
        if (!enabled) {
          SendMessageW(capture_mouse_check_, BM_SETCHECK, BST_UNCHECKED, 0);
        }
        return 0;
      }
      if (id == kSaveButton && notification == BN_CLICKED) {
        SaveSettings();
        return 0;
      }
      if (id == kLaunchButton && notification == BN_CLICKED) {
        LaunchGame();
        return 0;
      }
      break;
    }
    case WM_CLOSE:
      DestroyWindow(window_);
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    default:
      break;
    }
    return DefWindowProcW(window_, message, wparam, lparam);
  }

  HINSTANCE instance_ = nullptr;
  HWND window_ = nullptr;
  HWND tooltip_ = nullptr;
  HFONT font_ = nullptr;
  bool tooltip_failure_reported_ = false;
  std::filesystem::path executable_directory_;
  std::filesystem::path config_path_;
  bfbc2::LauncherSettings settings_;

  HWND game_path_edit_ = nullptr;
  HWND backend_combo_ = nullptr;
  HWND resolution_combo_ = nullptr;
  HWND render_scale_combo_ = nullptr;
  HWND fullscreen_check_ = nullptr;
  HWND monitor_combo_ = nullptr;
  HWND vsync_check_ = nullptr;
  HWND input_backend_combo_ = nullptr;
  HWND mnk_check_ = nullptr;
  HWND capture_mouse_check_ = nullptr;
  HWND audio_buffer_combo_ = nullptr;
  HWND status_label_ = nullptr;
};

std::filesystem::path ExecutableDirectory() {
  std::vector<wchar_t> path(32768);
  const DWORD length =
      GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (length == 0 || length >= path.size()) {
    return std::filesystem::current_path();
  }
  return std::filesystem::path(std::wstring_view(path.data(), length))
      .parent_path();
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  INITCOMMONCONTROLSEX common_controls{
      sizeof(common_controls), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES};
  InitCommonControlsEx(&common_controls);
  const HRESULT com_result = CoInitializeEx(
      nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

  const std::filesystem::path executable_directory = ExecutableDirectory();
  const std::filesystem::path config_path =
      executable_directory / "bfbc2_recomp.toml";
  const auto defaults = bfbc2::DefaultLauncherSettings(executable_directory);
  bfbc2::LauncherSettings settings;
  std::string error;
  if (!bfbc2::LoadLauncherSettings(config_path, defaults, settings, error)) {
    MessageBoxW(nullptr, Utf8ToWide(error).c_str(),
                L"Cannot load BFBC2 settings", MB_OK | MB_ICONERROR);
    if (SUCCEEDED(com_result)) {
      CoUninitialize();
    }
    return 1;
  }

  LauncherWindow launcher(instance, executable_directory, config_path,
                          std::move(settings));
  if (!launcher.Create(show_command)) {
    MessageBoxW(nullptr, L"Could not create the BFBC2 launcher window.",
                L"Launcher error", MB_OK | MB_ICONERROR);
    if (SUCCEEDED(com_result)) {
      CoUninitialize();
    }
    return 1;
  }

  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
  if (SUCCEEDED(com_result)) {
    CoUninitialize();
  }
  return static_cast<int>(message.wParam);
}
