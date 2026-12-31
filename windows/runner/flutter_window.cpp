#include "flutter_window.h"

#include <dwmapi.h>
#include <flutter/standard_method_codec.h>
#include <flutter_windows.h>
#include <shellapi.h>
#include <wininet.h>

#include <optional>
#include <string>
#include <vector>

#include "flutter/generated_plugin_registrant.h"
#include "resource.h"

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

namespace {

constexpr UINT kTrayIconId = 1;

constexpr UINT kCmdToggleWindow = 1001;
constexpr UINT kCmdToggleConnect = 1002;
constexpr UINT kCmdRouteConfig = 1003;
constexpr UINT kCmdRouteProxy = 1004;
constexpr UINT kCmdRouteDirect = 1005;
constexpr UINT kCmdToggleTun = 1006;
constexpr UINT kCmdQuit = 1099;

constexpr int kMinLogicalWidth = 360;
constexpr int kMinLogicalHeight = 580;

constexpr wchar_t kInternetSettingsKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings";

}  // namespace

FlutterWindow::FlutterWindow(const flutter::DartProject& project,
                             bool start_minimized)
    : project_(project), start_minimized_(start_minimized) {}

FlutterWindow::~FlutterWindow() {}

bool FlutterWindow::OnCreate() {
  if (!Win32Window::OnCreate()) {
    return false;
  }

  taskbar_created_msg_ = ::RegisterWindowMessageW(L"TaskbarCreated");
  CreateTrayIcon();

  if (!EnsureFlutterAttached(false, start_minimized_)) {
    return false;
  }

  return true;
}

void FlutterWindow::OnDestroy() {
  HWND hwnd = GetHandle();
  if (hwnd != nullptr) {
    ::KillTimer(hwnd, kExitFallbackTimerId);
    ::KillTimer(hwnd, kTrimMemoryTimerId);
    ::KillTimer(hwnd, kEnterLightweightTimerId);
  }
  RemoveTrayIcon();
  DestroyFlutterEngine();
  Win32Window::OnDestroy();
}

bool FlutterWindow::EnsureFlutterAttached(bool is_reattach,
                                          bool background_only) {
  if (flutter_controller_) {
    return true;
  }

  background_reattach_ = background_only;
  RECT frame = GetClientArea();
  int width = frame.right - frame.left;
  int height = frame.bottom - frame.top;
  if (width <= 0) width = 410;
  if (height <= 0) height = 760;

  if (is_reattach) {
    flutter::DartProject reattach_project(L"data");
    std::vector<std::string> args = {"--reattach"};
    if (background_only) {
      args.push_back("--background-only");
    }
    reattach_project.set_dart_entrypoint_arguments(std::move(args));
    flutter_controller_ = std::make_unique<flutter::FlutterViewController>(
        width, height, reattach_project);
  } else {
    flutter_controller_ =
        std::make_unique<flutter::FlutterViewController>(width, height, project_);
  }

  if (!flutter_controller_->engine() || !flutter_controller_->view()) {
    flutter_controller_.reset();
    return false;
  }

  RegisterPlugins(flutter_controller_->engine());
  SetChildContent(flutter_controller_->view()->GetNativeWindow());
  SetupDesktopChannel();

  const bool should_show = !start_minimized_ && !background_only;
  flutter_controller_->engine()->SetNextFrameCallback([this, should_show]() {
    if (!flutter_controller_) {
      return;
    }
    if (should_show) {
      this->Show();
      SetTitleBarDark(dark_title_bar_);
      NotifyVisibility(true);
    } else {
      ::ShowWindow(GetHandle(), SW_HIDE);
      NotifyVisibility(false);
    }
  });

  flutter_controller_->ForceRedraw();
  return true;
}

void FlutterWindow::DestroyFlutterEngine() {
  if (!flutter_controller_) {
    TrimWorkingSet();
    return;
  }
  if (desktop_channel_) {
    desktop_channel_->SetMethodCallHandler(nullptr);
    desktop_channel_.reset();
  }
  ClearChildContent();
  flutter_controller_.reset();

  TrimWorkingSet();
  HWND hwnd = GetHandle();
  if (hwnd != nullptr) {
    ::SetTimer(hwnd, kTrimMemoryTimerId, 500, nullptr);
  }
}

void FlutterWindow::ScheduleLightweightMode(UINT delay_ms) {
  HWND hwnd = GetHandle();
  if (hwnd == nullptr) {
    return;
  }
  ::KillTimer(hwnd, kEnterLightweightTimerId);
  ::SetTimer(hwnd, kEnterLightweightTimerId, delay_ms, nullptr);
}

void FlutterWindow::SetupDesktopChannel() {
  desktop_channel_ =
      std::make_unique<flutter::MethodChannel<flutter::EncodableValue>>(
          flutter_controller_->engine()->messenger(), "mhbox/desktop",
          &flutter::StandardMethodCodec::GetInstance());

  desktop_channel_->SetMethodCallHandler(
      [this](const flutter::MethodCall<flutter::EncodableValue>& call,
             std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>
                 result) {
        const auto& method = call.method_name();

        if (method == "updateTrayState") {
          const auto* args =
              std::get_if<flutter::EncodableMap>(call.arguments());
          if (args != nullptr) {
            auto get_bool = [&](const char* key, bool fallback) {
              auto it = args->find(flutter::EncodableValue(key));
              if (it != args->end()) {
                if (const auto* b = std::get_if<bool>(&it->second)) {
                  return *b;
                }
              }
              return fallback;
            };
            auto get_int = [&](const char* key, int fallback) {
              auto it = args->find(flutter::EncodableValue(key));
              if (it != args->end()) {
                if (const auto* i = std::get_if<int32_t>(&it->second)) {
                  return static_cast<int>(*i);
                }
                if (const auto* l = std::get_if<int64_t>(&it->second)) {
                  return static_cast<int>(*l);
                }
              }
              return fallback;
            };
            auto get_string = [&](const char* key, const std::string& fallback) {
              auto it = args->find(flutter::EncodableValue(key));
              if (it != args->end()) {
                if (const auto* s = std::get_if<std::string>(&it->second)) {
                  return *s;
                }
              }
              return fallback;
            };

            is_connected_ = get_bool("isConnected", is_connected_);
            tun_mode_ = get_bool("tunMode", tun_mode_);
            minimize_to_tray_ = get_bool("minimizeToTray", minimize_to_tray_);
            lightweight_mode_ = get_bool("lightweightMode", lightweight_mode_);
            mixed_port_ = get_int("mixedPort", mixed_port_);
            routing_mode_ = get_string("routingMode", routing_mode_);
            std::string tip = get_string("tooltip", "");
            if (!tip.empty()) {
              tray_tooltip_ = Utf8ToWide(tip);
            }
            UpdateTrayTooltip();
          }
          result->Success();
          return;
        }

        if (method == "notifyReady") {
          result->Success();
          if (!pending_tray_action_.empty()) {
            std::string action = std::move(pending_tray_action_);
            std::string value = std::move(pending_tray_value_);
            pending_tray_action_.clear();
            pending_tray_value_.clear();
            NotifyTrayAction(action, value);
          } else if (start_minimized_) {
            start_minimized_ = false;
            HWND hwnd = GetHandle();
            if (hwnd != nullptr && !::IsWindowVisible(hwnd) &&
                lightweight_mode_) {
              ScheduleLightweightMode(300);
            }
          }
          return;
        }

        if (method == "finishBackgroundAction") {
          result->Success();
          HWND hwnd = GetHandle();
          if (background_reattach_ && hwnd != nullptr &&
              !::IsWindowVisible(hwnd) && lightweight_mode_) {
            ScheduleLightweightMode(300);
          }
          return;
        }

        if (method == "setTitleBarDark") {
          if (const auto* args =
                  std::get_if<flutter::EncodableMap>(call.arguments())) {
            auto it = args->find(flutter::EncodableValue("isDark"));
            if (it != args->end()) {
              if (const auto* b = std::get_if<bool>(&it->second)) {
                dark_title_bar_ = *b;
                SetTitleBarDark(*b);
              }
            }
          }
          result->Success();
          return;
        }

        if (method == "trimMemory") {
          TrimWorkingSet();
          result->Success();
          return;
        }

        if (method == "showWindow") {
          ShowAndActivate();
          result->Success();
          return;
        }

        if (method == "hideToTray") {
          HideToTray();
          result->Success();
          return;
        }

        if (method == "confirmExit") {
          allow_close_ = true;
          HWND hwnd = GetHandle();
          if (hwnd != nullptr) {
            ::KillTimer(hwnd, kExitFallbackTimerId);
            ::DestroyWindow(hwnd);
          }
          result->Success();
          return;
        }

        result->NotImplemented();
      });
}

void FlutterWindow::CreateTrayIcon() {
  HWND hwnd = GetHandle();
  if (hwnd == nullptr || tray_created_) {
    return;
  }
  NOTIFYICONDATAW nid = {};
  nid.cbSize = sizeof(nid);
  nid.hWnd = hwnd;
  nid.uID = kTrayIconId;
  nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  nid.uCallbackMessage = kMsgTrayIcon;
  nid.hIcon = ::LoadIconW(::GetModuleHandleW(nullptr),
                          MAKEINTRESOURCEW(IDI_APP_ICON));
  wcsncpy_s(nid.szTip, tray_tooltip_.c_str(), _TRUNCATE);
  tray_created_ = ::Shell_NotifyIconW(NIM_ADD, &nid) == TRUE;
}

void FlutterWindow::RemoveTrayIcon() {
  if (!tray_created_) {
    return;
  }
  NOTIFYICONDATAW nid = {};
  nid.cbSize = sizeof(nid);
  nid.hWnd = GetHandle();
  nid.uID = kTrayIconId;
  ::Shell_NotifyIconW(NIM_DELETE, &nid);
  tray_created_ = false;
}

void FlutterWindow::UpdateTrayTooltip() {
  if (!tray_created_) {
    return;
  }
  NOTIFYICONDATAW nid = {};
  nid.cbSize = sizeof(nid);
  nid.hWnd = GetHandle();
  nid.uID = kTrayIconId;
  nid.uFlags = NIF_TIP;
  wcsncpy_s(nid.szTip, tray_tooltip_.c_str(), _TRUNCATE);
  ::Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void FlutterWindow::ShowTrayMenu() {
  HWND hwnd = GetHandle();
  if (hwnd == nullptr) {
    return;
  }
  HMENU menu = ::CreatePopupMenu();
  if (menu == nullptr) {
    return;
  }

  BOOL visible = ::IsWindowVisible(hwnd);
  ::AppendMenuW(menu, MF_STRING, kCmdToggleWindow,
                visible ? L"\u9690\u85cf\u4e3b\u7a97\u53e3"
                        : L"\u663e\u793a\u4e3b\u7a97\u53e3");
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

  ::AppendMenuW(menu, MF_STRING | (is_connected_ ? MF_CHECKED : 0),
                kCmdToggleConnect,
                is_connected_ ? L"\u65ad\u5f00\u8fde\u63a5"
                              : L"\u8fde\u63a5\u4ee3\u7406");

  HMENU route_menu = ::CreatePopupMenu();
  if (route_menu != nullptr) {
    ::AppendMenuW(
        route_menu,
        MF_STRING | (routing_mode_ == "config" ? MF_CHECKED : 0),
        kCmdRouteConfig, L"\u914d\u7f6e");
    ::AppendMenuW(
        route_menu,
        MF_STRING | (routing_mode_ == "proxy" ? MF_CHECKED : 0),
        kCmdRouteProxy, L"\u4ee3\u7406");
    ::AppendMenuW(
        route_menu,
        MF_STRING | (routing_mode_ == "direct" ? MF_CHECKED : 0),
        kCmdRouteDirect, L"\u76f4\u8fde");
    ::AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(route_menu),
                  L"\u5168\u5c40\u8def\u7531");
  }

  ::AppendMenuW(menu, MF_STRING | (tun_mode_ ? MF_CHECKED : 0), kCmdToggleTun,
                L"\u865a\u62df\u7f51\u5361 (TUN)");
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  ::AppendMenuW(menu, MF_STRING, kCmdQuit, L"\u9000\u51fa MHBOX");

  POINT pt = {};
  ::GetCursorPos(&pt);
  ::SetForegroundWindow(hwnd);
  UINT cmd = ::TrackPopupMenu(
      menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd,
      nullptr);
  ::PostMessageW(hwnd, WM_NULL, 0, 0);
  ::DestroyMenu(menu);

  auto dispatch_action = [&](const std::string& action,
                             const std::string& value = "") {
    if (flutter_controller_) {
      NotifyTrayAction(action, value);
    } else {
      pending_tray_action_ = action;
      pending_tray_value_ = value;
      EnsureFlutterAttached(true, true);
    }
  };

  switch (cmd) {
    case kCmdToggleWindow:
      if (visible) {
        HideToTray();
      } else {
        ShowAndActivate();
      }
      break;
    case kCmdToggleConnect:
      dispatch_action("toggleConnect");
      break;
    case kCmdRouteConfig:
      dispatch_action("setRoutingMode", "config");
      break;
    case kCmdRouteProxy:
      dispatch_action("setRoutingMode", "proxy");
      break;
    case kCmdRouteDirect:
      dispatch_action("setRoutingMode", "direct");
      break;
    case kCmdToggleTun:
      dispatch_action("toggleTun");
      break;
    case kCmdQuit:
      RequestGracefulExit();
      break;
    default:
      break;
  }
}

void FlutterWindow::ShowAndActivate() {
  HWND hwnd = GetHandle();
  if (hwnd == nullptr) {
    return;
  }
  ::KillTimer(hwnd, kEnterLightweightTimerId);
  start_minimized_ = false;
  background_reattach_ = false;

  if (!flutter_controller_) {
    EnsureFlutterAttached(true, false);
  }

  if (::IsIconic(hwnd)) {
    ::ShowWindow(hwnd, SW_RESTORE);
  } else {
    ::ShowWindow(hwnd, SW_SHOWNORMAL);
  }
  SetTitleBarDark(dark_title_bar_);
  ::SetForegroundWindow(hwnd);
  NotifyVisibility(true);
}

void FlutterWindow::HideToTray() {
  HWND hwnd = GetHandle();
  if (hwnd == nullptr) {
    return;
  }
  ::ShowWindow(hwnd, SW_HIDE);
  NotifyVisibility(false);

  if (lightweight_mode_) {
    ScheduleLightweightMode(300);
  } else {
    TrimWorkingSet();
    ::SetTimer(hwnd, kTrimMemoryTimerId, 500, nullptr);
  }

  if (tray_created_ && !tray_tip_shown_) {
    tray_tip_shown_ = true;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_INFO;
    wcsncpy_s(nid.szInfoTitle, L"MHBOX", _TRUNCATE);
    wcsncpy_s(
        nid.szInfo,
        lightweight_mode_
            ? L"MHBOX \u5df2\u8fdb\u5165\u8f7b\u91cf\u6258\u76d8\u6a21\u5f0f\uff0cUI \u5f15\u64ce\u5df2\u91ca\u653e\u3002"
            : L"MHBOX \u5df2\u6700\u5c0f\u5316\u5230\u7cfb\u7edf\u6258\u76d8\u3002",
        _TRUNCATE);
    nid.dwInfoFlags = NIIF_INFO;
    ::Shell_NotifyIconW(NIM_MODIFY, &nid);
  }
}

void FlutterWindow::TrimWorkingSet() {
  ::SetProcessWorkingSetSize(::GetCurrentProcess(), static_cast<SIZE_T>(-1),
                             static_cast<SIZE_T>(-1));
}

void FlutterWindow::SetTitleBarDark(bool dark) {
  HWND hwnd = GetHandle();
  if (hwnd == nullptr) {
    return;
  }
  BOOL value = dark ? TRUE : FALSE;
  ::DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &value,
                          sizeof(value));
}

void FlutterWindow::DisableManagedSysProxyNative() {
  HKEY key = nullptr;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, kInternetSettingsKey, 0,
                      KEY_READ | KEY_WRITE, &key) != ERROR_SUCCESS) {
    return;
  }
  DWORD enabled = 0;
  DWORD enabled_size = sizeof(enabled);
  DWORD type = 0;
  bool should_disable = false;
  if (::RegQueryValueExW(key, L"ProxyEnable", nullptr, &type,
                         reinterpret_cast<LPBYTE>(&enabled),
                         &enabled_size) == ERROR_SUCCESS &&
      enabled == 1) {
    wchar_t server[256] = {};
    DWORD server_size = sizeof(server);
    if (::RegQueryValueExW(key, L"ProxyServer", nullptr, &type,
                           reinterpret_cast<LPBYTE>(server),
                           &server_size) == ERROR_SUCCESS) {
      std::wstring s(server);
      const std::wstring prefix = L"127.0.0.1:";
      if (s.rfind(prefix, 0) == 0) {
        int port = _wtoi(s.substr(prefix.size()).c_str());
        if (port == mixed_port_ || (port >= 17780 && port <= 17799)) {
          should_disable = true;
        }
      }
    }
  }
  if (should_disable) {
    DWORD zero = 0;
    ::RegSetValueExW(key, L"ProxyEnable", 0, REG_DWORD,
                     reinterpret_cast<const BYTE*>(&zero), sizeof(zero));
    ::InternetSetOptionW(nullptr, INTERNET_OPTION_SETTINGS_CHANGED, nullptr, 0);
    ::InternetSetOptionW(nullptr, INTERNET_OPTION_REFRESH, nullptr, 0);
  }
  ::RegCloseKey(key);
}

void FlutterWindow::RequestGracefulExit() {
  HWND hwnd = GetHandle();
  if (hwnd == nullptr) {
    return;
  }
  ::KillTimer(hwnd, kEnterLightweightTimerId);
  if (!flutter_controller_ || !desktop_channel_) {
    DisableManagedSysProxyNative();
    allow_close_ = true;
    ::DestroyWindow(hwnd);
    return;
  }
  ::SetTimer(hwnd, kExitFallbackTimerId, 1500, nullptr);
  NotifyTrayAction("quit");
}

void FlutterWindow::NotifyVisibility(bool visible) {
  if (!desktop_channel_) {
    return;
  }
  desktop_channel_->InvokeMethod(
      "onWindowVisibilityChanged",
      std::make_unique<flutter::EncodableValue>(visible));
}

void FlutterWindow::NotifyTrayAction(const std::string& action,
                                     const std::string& value) {
  if (!desktop_channel_) {
    return;
  }
  flutter::EncodableMap payload;
  payload[flutter::EncodableValue("action")] = flutter::EncodableValue(action);
  if (!value.empty()) {
    payload[flutter::EncodableValue("value")] = flutter::EncodableValue(value);
  }
  desktop_channel_->InvokeMethod(
      "onTrayAction", std::make_unique<flutter::EncodableValue>(payload));
}

std::wstring FlutterWindow::Utf8ToWide(const std::string& utf8) {
  if (utf8.empty()) {
    return L"";
  }
  int len = ::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(),
                                  static_cast<int>(utf8.size()), nullptr, 0);
  if (len <= 0) {
    return L"";
  }
  std::wstring wide(len, L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()),
                        wide.data(), len);
  return wide;
}

LRESULT FlutterWindow::MessageHandler(HWND hwnd, UINT const message,
                                      WPARAM const wparam,
                                      LPARAM const lparam) noexcept {
  if (flutter_controller_) {
    std::optional<LRESULT> result =
        flutter_controller_->HandleTopLevelWindowProc(hwnd, message, wparam,
                                                      lparam);
    if (result) {
      return *result;
    }
  }

  if (taskbar_created_msg_ != 0 && message == taskbar_created_msg_) {
    tray_created_ = false;
    CreateTrayIcon();
    return 0;
  }

  switch (message) {
    case WM_FONTCHANGE:
      if (flutter_controller_) {
        flutter_controller_->engine()->ReloadSystemFonts();
      }
      break;

    case WM_GETMINMAXINFO: {
      auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam);
      UINT dpi = ::FlutterDesktopGetDpiForMonitor(
          ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST));
      double scale = dpi > 0 ? (dpi / 96.0) : 1.0;
      mmi->ptMinTrackSize.x = static_cast<LONG>(kMinLogicalWidth * scale);
      mmi->ptMinTrackSize.y = static_cast<LONG>(kMinLogicalHeight * scale);
      return 0;
    }

    case WM_CLOSE:
      if (!allow_close_) {
        if (minimize_to_tray_) {
          HideToTray();
        } else {
          RequestGracefulExit();
        }
        return 0;
      }
      break;

    case WM_TIMER:
      if (wparam == kExitFallbackTimerId) {
        ::KillTimer(hwnd, kExitFallbackTimerId);
        DisableManagedSysProxyNative();
        allow_close_ = true;
        ::DestroyWindow(hwnd);
        return 0;
      }
      if (wparam == kTrimMemoryTimerId) {
        ::KillTimer(hwnd, kTrimMemoryTimerId);
        TrimWorkingSet();
        return 0;
      }
      if (wparam == kEnterLightweightTimerId) {
        ::KillTimer(hwnd, kEnterLightweightTimerId);
        if (!::IsWindowVisible(hwnd) && lightweight_mode_) {
          DestroyFlutterEngine();
        }
        return 0;
      }
      break;

    case kMsgShowWindow:
      ShowAndActivate();
      return 0;

    case kMsgTrayIcon:
      if (lparam == WM_LBUTTONUP || lparam == WM_LBUTTONDBLCLK) {
        if (::IsWindowVisible(hwnd) && !::IsIconic(hwnd)) {
          HideToTray();
        } else {
          ShowAndActivate();
        }
        return 0;
      }
      if (lparam == WM_RBUTTONUP || lparam == WM_CONTEXTMENU) {
        ShowTrayMenu();
        return 0;
      }
      break;
  }

  return Win32Window::MessageHandler(hwnd, message, wparam, lparam);
}
