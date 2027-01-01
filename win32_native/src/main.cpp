#include <windows.h>
#include <winsock2.h>
#include <commctrl.h>
#include <objbase.h>
#include <objidl.h>
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>

#include <cstring>

#include "ui_main.h"

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR lpCmdLine, int) {
    // 单实例互斥锁：重复启动时唤醒已有主窗口并退出
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Global\\MHBOX_Native_SingleInstance");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(mhbox::kMainWindowClass, nullptr);
        if (existing) {
            PostMessageW(existing, mhbox::WM_APP_WAKEUP, 0, 0);
            SetForegroundWindow(existing);
        }
        CloseHandle(hMutex);
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Gdiplus::GdiplusStartupInput gdipInput{};
    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartup(&gdipToken, &gdipInput, nullptr);

    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);

    bool autoConnect = false;
    bool startMinimized = false;
    if (lpCmdLine) {
        if (wcsstr(lpCmdLine, L"--auto-connect")) autoConnect = true;
        if (wcsstr(lpCmdLine, L"--minimized")) startMinimized = true;
    }

    {
        mhbox::MainWindow win(autoConnect, startMinimized);
        if (!win.create(hInstance)) {
            WSACleanup();
            CoUninitialize();
            if (hMutex) CloseHandle(hMutex);
            return 1;
        }

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_KEYDOWN || msg.message == WM_CHAR) {
                // 允许内嵌搜索框接收键盘输入，同时保留 Ctrl+F/Esc/Ctrl+V 快捷键
                if (msg.message == WM_KEYDOWN &&
                    (msg.wParam == VK_ESCAPE ||
                     ((GetKeyState(VK_CONTROL) & 0x8000) && (msg.wParam == 'F' || msg.wParam == 'V')))) {
                    HWND focus = GetFocus();
                    if (!(msg.wParam == 'V' && focus && focus != win.hwnd())) {
                        SendMessageW(win.hwnd(), WM_KEYDOWN, msg.wParam, msg.lParam);
                        continue;
                    }
                }
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        win.shutdown();
    }

    WSACleanup();
    Gdiplus::GdiplusShutdown(gdipToken);
    CoUninitialize();
    if (hMutex) CloseHandle(hMutex);
    return 0;
}
