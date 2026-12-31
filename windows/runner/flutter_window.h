#ifndef RUNNER_FLUTTER_WINDOW_H_
#define RUNNER_FLUTTER_WINDOW_H_

#include <flutter/dart_project.h>
#include <flutter/encodable_value.h>
#include <flutter/flutter_view_controller.h>
#include <flutter/method_channel.h>

#include <memory>
#include <string>

#include "win32_window.h"

// A window that hosts the Flutter view and supports true lightweight tray mode:
// destroying the Flutter engine and GPU context while hidden to the tray, and
// recreating/reattaching it cleanly when reopened.
class FlutterWindow : public Win32Window {
 public:
  static constexpr UINT kMsgTrayIcon = WM_APP + 100;
  static constexpr UINT kMsgShowWindow = WM_APP + 101;
  static constexpr UINT_PTR kExitFallbackTimerId = 1001;
  static constexpr UINT_PTR kTrimMemoryTimerId = 1002;
  static constexpr UINT_PTR kEnterLightweightTimerId = 1003;

  explicit FlutterWindow(const flutter::DartProject& project,
                         bool start_minimized = false);
  virtual ~FlutterWindow();

 protected:
  // Win32Window:
  bool OnCreate() override;
  void OnDestroy() override;
  LRESULT MessageHandler(HWND window, UINT const message, WPARAM const wparam,
                         LPARAM const lparam) noexcept override;

 private:
  bool EnsureFlutterAttached(bool is_reattach, bool background_only = false);
  void DestroyFlutterEngine();
  void ScheduleLightweightMode(UINT delay_ms = 300);
  void SetupDesktopChannel();
  void CreateTrayIcon();
  void RemoveTrayIcon();
  void UpdateTrayTooltip();
  void ShowTrayMenu();
  void ShowAndActivate();
  void HideToTray();
  void TrimWorkingSet();
  void SetTitleBarDark(bool dark);
  void DisableManagedSysProxyNative();
  void RequestGracefulExit();
  void NotifyVisibility(bool visible);
  void NotifyTrayAction(const std::string& action,
                        const std::string& value = "");
  static std::wstring Utf8ToWide(const std::string& utf8);

  flutter::DartProject project_;
  std::unique_ptr<flutter::FlutterViewController> flutter_controller_;
  std::unique_ptr<flutter::MethodChannel<flutter::EncodableValue>>
      desktop_channel_;

  bool start_minimized_ = false;
  bool minimize_to_tray_ = true;
  bool lightweight_mode_ = true;
  bool background_reattach_ = false;
  bool dark_title_bar_ = false;
  bool allow_close_ = false;
  bool tray_created_ = false;
  bool tray_tip_shown_ = false;
  bool is_connected_ = false;
  bool tun_mode_ = false;
  int mixed_port_ = 17780;
  std::string routing_mode_ = "config";
  std::string pending_tray_action_;
  std::string pending_tray_value_;
  std::wstring tray_tooltip_ = L"MHBOX";
  UINT taskbar_created_msg_ = 0;
};

#endif  // RUNNER_FLUTTER_WINDOW_H_
