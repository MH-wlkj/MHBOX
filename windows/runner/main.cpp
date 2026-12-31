#include <flutter/dart_project.h>
#include <flutter/flutter_view_controller.h>
#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "flutter_window.h"
#include "utils.h"

namespace {

bool HasArg(const std::vector<std::string>& args, const char* target) {
  return std::find(args.begin(), args.end(), target) != args.end();
}

}  // namespace

int APIENTRY wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE prev,
                      _In_ wchar_t* command_line, _In_ int show_command) {
  std::vector<std::string> command_line_arguments = GetCommandLineArguments();
  const bool start_minimized = HasArg(command_line_arguments, "--minimized");
  const bool auto_connect = HasArg(command_line_arguments, "--auto-connect");

  // Single-instance mutex guard. When relaunching with --auto-connect (UAC),
  // wait briefly for the previous process to finish exiting.
  HANDLE mutex = ::CreateMutexW(nullptr, TRUE, L"Local\\MHBOX_SingleInstance_Mutex");
  if (mutex != nullptr && ::GetLastError() == ERROR_ALREADY_EXISTS) {
    bool acquired = false;
    if (auto_connect) {
      for (int i = 0; i < 15; ++i) {
        ::Sleep(100);
        DWORD wait = ::WaitForSingleObject(mutex, 0);
        if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) {
          acquired = true;
          break;
        }
      }
    }
    if (!acquired) {
      HWND existing =
          ::FindWindowW(L"FLUTTER_RUNNER_WIN32_WINDOW", L"MHBOX");
      if (existing != nullptr) {
        ::PostMessageW(existing, FlutterWindow::kMsgShowWindow, 0, 0);
      }
      ::CloseHandle(mutex);
      return EXIT_SUCCESS;
    }
  }

  // Attach to console when present (e.g., 'flutter run') or create a
  // new console when running with a debugger.
  if (!::AttachConsole(ATTACH_PARENT_PROCESS) && ::IsDebuggerPresent()) {
    CreateAndAttachConsole();
  }

  ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

  // Attach a Win32 Job Object so child processes (sing-box.exe) are killed when this app exits.
  HANDLE job = ::CreateJobObjectW(nullptr, nullptr);
  if (job != nullptr) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli = {};
    jeli.BasicLimitInformation.LimitFlags =
        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
    if (::SetInformationJobObject(
            job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli))) {
      ::AssignProcessToJobObject(job, ::GetCurrentProcess());
    } else {
      ::CloseHandle(job);
      job = nullptr;
    }
  }

  flutter::DartProject project(L"data");
  project.set_dart_entrypoint_arguments(std::move(command_line_arguments));

  // Center the initial window inside the primary monitor work area.
  const unsigned int logical_width = 410;
  const unsigned int logical_height = 760;
  RECT work_area = {0, 0, 1920, 1080};
  ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_area, 0);
  POINT zero = {work_area.left, work_area.top};
  HMONITOR monitor = ::MonitorFromPoint(zero, MONITOR_DEFAULTTONEAREST);
  UINT dpi = ::FlutterDesktopGetDpiForMonitor(monitor);
  double scale = dpi > 0 ? (dpi / 96.0) : 1.0;
  int work_w = static_cast<int>((work_area.right - work_area.left) / scale);
  int work_h = static_cast<int>((work_area.bottom - work_area.top) / scale);
  unsigned int origin_x = static_cast<unsigned int>(
      (std::max)(0, static_cast<int>(work_area.left / scale) +
                        (work_w - static_cast<int>(logical_width)) / 2));
  unsigned int origin_y = static_cast<unsigned int>(
      (std::max)(0, static_cast<int>(work_area.top / scale) +
                        (work_h - static_cast<int>(logical_height)) / 2));

  FlutterWindow window(project, start_minimized);
  Win32Window::Point origin(origin_x, origin_y);
  Win32Window::Size size(logical_width, logical_height);
  if (!window.Create(L"MHBOX", origin, size)) {
    if (job != nullptr) ::CloseHandle(job);
    if (mutex != nullptr) ::CloseHandle(mutex);
    ::CoUninitialize();
    return EXIT_FAILURE;
  }
  window.SetQuitOnClose(true);

  ::MSG msg;
  while (::GetMessage(&msg, nullptr, 0, 0)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
  }

  if (job != nullptr) {
    ::CloseHandle(job);
  }
  if (mutex != nullptr) {
    ::ReleaseMutex(mutex);
    ::CloseHandle(mutex);
  }
  ::CoUninitialize();
  return EXIT_SUCCESS;
}
