#include "ui_main.h"

#include <commctrl.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <thread>

#include "config_builder.h"
#include "ui_dialogs.h"
#include "uri_parser.h"
#include "win_sys.h"

namespace mhbox {

namespace {

constexpr int ID_SEARCH_EDIT = 5001;
constexpr UINT_PTR TIMER_TOAST = 1;
constexpr UINT_PTR TIMER_AUTO_UPDATE = 2;

constexpr int kTopBarPx = 50;
constexpr int kNavBarPx = 58;
constexpr int kPadPx = 14;
constexpr int kCardRadiusPx = 13;
constexpr int kMaxLogs = 300;

enum ActionId {
    ACT_NONE = 0,
    ACT_TAB = 1,
    ACT_TOP_SEARCH,
    ACT_TOP_SEARCH_CLOSE,
    ACT_TOP_CLIPBOARD,
    ACT_TOP_ADD,
    ACT_TOP_JSON,
    ACT_TOP_RESET_RULES,
    ACT_TOP_ADD_RULE,
    ACT_TOP_COPY_LOGS,
    ACT_TOP_CLEAR_LOGS,

    ACT_TOGGLE_CONNECT,
    ACT_PICK_ROUTING,
    ACT_TOGGLE_TUN,
    ACT_TEST_ALL,
    ACT_SORT_LATENCY,
    ACT_TEST_REAL_DELAY,
    ACT_COPY_PS_CMD,
    ACT_DISMISS_ERROR,
    ACT_CLEANUP_ADMIN,

    ACT_GROUP_TOGGLE,
    ACT_GROUP_REFRESH,
    ACT_GROUP_DELETE,
    ACT_NODE_SELECT,
    ACT_NODE_PING_SINGLE,
    ACT_NODE_DETAIL,
    ACT_ADD_SAMPLES,

    ACT_TOGGLE_BYPASS_CN,
    ACT_UPDATE_RULESETS,
    ACT_RULE_TOGGLE,
    ACT_RULE_DELETE,

    ACT_SET_MIXED_PORT,
    ACT_SET_API_PORT,
    ACT_SET_AUTO_SYSPROXY,
    ACT_SET_TUN_STACK,
    ACT_SET_TUN_STRICT,
    ACT_SET_ADMIN_RELAUNCH,
    ACT_SET_MINIMIZE_TRAY,
    ACT_SET_LAUNCH_STARTUP,
    ACT_SET_AUTO_CONNECT,
    ACT_SET_CREATE_SHORTCUT,
    ACT_SET_TEST_URL,
    ACT_SET_THEME,
    ACT_SET_VERBOSE_LOG,
    ACT_CHECK_UPDATE,
    ACT_PROMPT_UPDATE,
    ACT_BUY_NODES,
};

enum MenuId {
    M_ROUTE_CONFIG = 2001,
    M_ROUTE_PROXY = 2002,
    M_ROUTE_DIRECT = 2003,
    M_ADD_URI = 2010,
    M_ADD_SUB = 2011,
    M_ADD_MANUAL = 2012,
    M_STACK_MIXED = 2020,
    M_STACK_SYSTEM = 2021,
    M_STACK_GVISOR = 2022,
    M_THEME_SYS = 2030,
    M_THEME_LIGHT = 2031,
    M_THEME_DARK = 2032,
    M_TRAY_SHOW = 2100,
    M_TRAY_TOGGLE_CONN = 2101,
    M_TRAY_TUN = 2102,
    M_TRAY_COPY_CMD = 2103,
    M_TRAY_QUIT = 2104,
};

struct ConnectResult {
    bool ok = false;
    bool needAdmin = false;
    std::string err;
    int newMixedPort = 0;
    int newApiPort = 0;
};

struct PingItem {
    std::string nodeId;
    int latencyMs = -1;
};

struct SubResult {
    std::string subId;
    std::string subName;
    int status = -1; // >=0 节点数；-1 失败
    std::string err;
    std::vector<ProxyNode> nodes;
};

struct RulesResult {
    bool ok = false;
    RuleSetPaths paths;
    std::string err;
};

struct UpdateCheckResult {
    bool ok = false;
    bool silent = false;
    bool hasUpdate = false;
    UpdateReleaseInfo info;
    std::string err;
};

struct UpdateDownloadResult {
    bool ok = false;
    std::wstring filePath;
    std::string err;
};

template <typename T>
void postOwned(HWND h, UINT msg, T* ptr) {
    if (!h || !PostMessageW(h, msg, 0, reinterpret_cast<LPARAM>(ptr))) {
        delete ptr;
    }
}

COLORREF latencyColor(int ms, const UiColors& c) {
    if (ms < 0) return c.red;
    if (ms < 150) return c.green;
    if (ms < 400) return c.orange;
    return c.red;
}

std::wstring guessSubName(const std::string& url) {
    size_t p = url.find("://");
    if (p == std::string::npos) return L"未命名订阅";
    std::string rest = url.substr(p + 3);
    size_t slash = rest.find('/');
    if (slash != std::string::npos) rest = rest.substr(0, slash);
    size_t colon = rest.find(':');
    if (colon != std::string::npos) rest = rest.substr(0, colon);
    return rest.empty() ? L"未命名订阅" : utf8ToWide(rest);
}

std::wstring getWindowTextStr(HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return L"";
    std::wstring s(static_cast<size_t>(len) + 1, L'\0');
    int got = GetWindowTextW(h, s.data(), len + 1);
    s.resize(got > 0 ? static_cast<size_t>(got) : 0);
    return s;
}

void drawCardChevron(HDC hdc, int cx, int cy, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ old = SelectObject(hdc, pen);
    MoveToEx(hdc, cx - 3, cy - 5, nullptr);
    LineTo(hdc, cx + 2, cy);
    LineTo(hdc, cx - 3, cy + 5);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

} // namespace

MainWindow::MainWindow(bool autoConnect, bool startMinimized)
    : autoConnectArg_(autoConnect), startMinimizedArg_(startMinimized) {}

MainWindow::~MainWindow() {
    shutdown();
}

bool MainWindow::create(HINSTANCE hInst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = MainWindow::WndProcStatic;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr; // 完全双缓冲绘制，消除背景闪烁
    wc.lpszClassName = kMainWindowClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // 结合屏幕真实工作区（排除任务栏）与已记忆尺寸，智能计算桌面窗口大小并居中
    UINT sysDpi = GetDpiForSystem();
    if (sysDpi == 0) sysDpi = 96;
    dpi_ = sysDpi;

    AppState preload = loadStateFromFile(WinSys::getDataDir() + L"\\state.json");
    int logicalW = 720;
    int logicalH = 760;
    if (preload.settings.windowLayoutVer >= 2) {
        if (preload.settings.windowWidth >= 420 && preload.settings.windowWidth <= 1440) {
            logicalW = preload.settings.windowWidth;
        }
        if (preload.settings.windowHeight >= 520 && preload.settings.windowHeight <= 1100) {
            logicalH = preload.settings.windowHeight;
        }
    }

    RECT work{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
        work = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }
    int workW = work.right - work.left;
    int workH = work.bottom - work.top;

    int cw = dpiScale(logicalW, dpi_);
    int ch = dpiScale(logicalH, dpi_);
    RECT rc{0, 0, cw, ch};
    DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi_);
    int ww = rc.right - rc.left;
    int wh = rc.bottom - rc.top;
    ww = std::min(ww, std::max(dpiScale(420, dpi_), workW - dpiScale(32, dpi_)));
    wh = std::min(wh, std::max(dpiScale(520, dpi_), workH - dpiScale(40, dpi_)));
    int x = work.left + (workW - ww) / 2;
    int y = work.top + (workH - wh) / 2;

    hwnd_ = CreateWindowExW(
        0, kMainWindowClass, L"MHBOX", style,
        x, y, ww, wh,
        nullptr, nullptr, hInst, this
    );
    if (!hwnd_) return false;

    if (!startMinimizedArg_) {
        ShowWindow(hwnd_, SW_SHOW);
        UpdateWindow(hwnd_);
    } else {
        windowVisible_ = false;
        WinSys::trimProcessMemory();
    }
    return true;
}

void MainWindow::shutdown() {
    if (shuttingDown_.exchange(true)) return;
    shuttingDown_ = true;
    if (windowSizeDirty_) {
        persistState();
        windowSizeDirty_ = false;
    }
    trafficMon_.stop();
    core_.stop({state_.settings.mixedPort});
    removeTray();
}

LRESULT CALLBACK MainWindow::WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->wndProc(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT MainWindow::wndProc(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        onCreate();
        return 0;

    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        RECT work{};
        int maxW = 0, maxH = 0;
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
            maxW = work.right - work.left;
            maxH = work.bottom - work.top;
        }
        int minX = dpiScale(420, dpi_);
        int minY = dpiScale(520, dpi_);
        mmi->ptMinTrackSize.x = (maxW > 0) ? std::min(minX, maxW) : minX;
        mmi->ptMinTrackSize.y = (maxH > 0) ? std::min(minY, maxH) : minY;
        return 0;
    }

    case WM_DPICHANGED: {
        dpi_ = HIWORD(wp);
        if (dpi_ == 0) dpi_ = 96;
        auto* suggested = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        fonts_.ensure(dpi_);
        updateSearchLayout();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case WM_SIZE:
        onSize(LOWORD(lp), HIWORD(lp));
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        onPaint();
        return 0;

    case WM_LBUTTONDOWN:
        onLButtonDown(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
        return 0;

    case WM_LBUTTONDBLCLK:
        onLButtonDblClk(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
        return 0;

    case WM_RBUTTONUP:
        onRButtonUp(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
        return 0;

    case WM_MOUSEMOVE:
        onMouseMove(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
        return 0;

    case WM_MOUSEWHEEL:
        onMouseWheel(GET_WHEEL_DELTA_WPARAM(wp));
        return 0;

    case WM_KEYDOWN:
        onKeyDown(wp);
        return 0;

    case WM_COMMAND:
        onCommand(wp, lp);
        return 0;

    case WM_SETTINGCHANGE:
        if (state_.settings.themeMode == AppThemeMode::System) {
            refreshTheme();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;

    case WM_TIMER:
        if (wp == TIMER_TOAST) {
            KillTimer(hwnd_, TIMER_TOAST);
            toastText_.clear();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (wp == TIMER_AUTO_UPDATE) {
            KillTimer(hwnd_, TIMER_AUTO_UPDATE);
            checkForUpdatesAsync(true);
        }
        return 0;

    case WM_CLOSE:
        if (state_.settings.minimizeToTray && !shuttingDown_) {
            hideToTray();
            return 0;
        }
        shutdown();
        DestroyWindow(hwnd_);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_APP_WAKEUP:
        showMainWindow();
        return 0;

    case WM_APP_TRAY:
        onTrayEvent(lp);
        return 0;

    case WM_APP_LOG: {
        std::unique_ptr<std::string> line(reinterpret_cast<std::string*>(lp));
        if (line) appendLog(*line);
        return 0;
    }

    case WM_APP_TRAFFIC: {
        std::unique_ptr<TrafficSnapshot> snap(reinterpret_cast<TrafficSnapshot*>(lp));
        if (snap) {
            traffic_ = *snap;
            if (windowVisible_ && (currentTab_ == 0 || currentTab_ == 2)) {
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        return 0;
    }

    case WM_APP_CORE_EXIT: {
        std::unique_ptr<std::string> reason(reinterpret_cast<std::string*>(lp));
        isConnected_ = false;
        isBusy_ = false;
        hasRealDelay_ = false;
        trafficMon_.stop();
        traffic_ = TrafficSnapshot{};
        if (reason && !reason->empty()) {
            lastError_ = *reason;
            appendLog("[MHBOX] " + *reason);
        }
        updateTrayTooltip();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case WM_APP_CONNECT_DONE: {
        std::unique_ptr<ConnectResult> res(reinterpret_cast<ConnectResult*>(lp));
        isBusy_ = false;
        if (res) {
            if (res->newMixedPort > 0 && res->newMixedPort != state_.settings.mixedPort) {
                state_.settings.mixedPort = res->newMixedPort;
                persistState();
            }
            if (res->newApiPort > 0 && res->newApiPort != state_.settings.clashApiPort) {
                state_.settings.clashApiPort = res->newApiPort;
                persistState();
            }
            if (res->ok) {
                isConnected_ = true;
                lastError_.clear();
                if (windowVisible_) {
                    int apiPort = state_.settings.clashApiPort;
                    HWND h = hwnd_;
                    trafficMon_.start(apiPort, [h](const TrafficSnapshot& s) {
                        postOwned(h, WM_APP_TRAFFIC, new TrafficSnapshot(s));
                    });
                }
            } else {
                lastError_ = res->err;
                if (res->needAdmin) {
                    needsAdminPrompt_ = true;
                    isConnected_ = core_.isRunning();
                    if (!isConnected_) trafficMon_.stop();
                    promptAdminRelaunch(true, false);
                } else {
                    isConnected_ = false;
                    trafficMon_.stop();
                }
            }
        }
        updateTrayTooltip();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case WM_APP_PING_ITEM: {
        std::unique_ptr<PingItem> item(reinterpret_cast<PingItem*>(lp));
        if (item) {
            for (auto& n : state_.nodes) {
                if (n.id == item->nodeId) {
                    n.latencyMs = item->latencyMs;
                    break;
                }
            }
            if (windowVisible_ && currentTab_ == 0) {
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        return 0;
    }

    case WM_APP_PING_DONE:
        isTestingAll_ = false;
        persistState();
        showToast(L"节点延迟测试完成");
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;

    case WM_APP_SINGLE_PING_DONE: {
        std::unique_ptr<PingItem> item(reinterpret_cast<PingItem*>(lp));
        if (item) {
            testingNodeIds_.erase(item->nodeId);
            for (auto& n : state_.nodes) {
                if (n.id == item->nodeId) {
                    n.latencyMs = item->latencyMs;
                    break;
                }
            }
            persistState();
            if (windowVisible_ && currentTab_ == 0) {
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        return 0;
    }

    case WM_APP_REAL_DELAY:
        isTestingRealDelay_ = false;
        hasRealDelay_ = true;
        realDelayMs_ = static_cast<int>(wp);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;

    case WM_APP_SUB_DONE: {
        std::unique_ptr<SubResult> res(reinterpret_cast<SubResult*>(lp));
        if (res) {
            refreshingGroups_.erase(res->subName);
            if (res->status >= 0) {
                const ProxyNode* sel = selectedNode();
                bool affected = (sel && sel->group == res->subName);

                std::vector<ProxyNode> kept;
                for (auto& n : state_.nodes) {
                    if (n.group != res->subName) kept.push_back(std::move(n));
                }
                for (auto& n : res->nodes) kept.push_back(std::move(n));
                state_.nodes = std::move(kept);

                for (auto& s : state_.subscriptions) {
                    if (s.id == res->subId) {
                        s.updatedAt = nowIso8601();
                        s.nodeCount = res->status;
                        break;
                    }
                }
                bool selExists = false;
                for (const auto& n : state_.nodes) {
                    if (n.id == state_.selectedNodeId) {
                        selExists = true;
                        break;
                    }
                }
                if (!selExists) {
                    state_.selectedNodeId = state_.nodes.empty() ? "" : state_.nodes.front().id;
                }
                persistState();
                appendLog("[MHBOX] 订阅 " + res->subName + " 更新成功，共 " + std::to_string(res->status) + " 个节点");
                showToast(L"已更新 " + std::to_wstring(res->status) + L" 个节点");
                if (affected && isConnected_) {
                    if (state_.selectedNodeId.empty() && state_.settings.routingMode != GlobalRoutingMode::Direct) {
                        disconnectSync();
                    } else {
                        startConnectAsync();
                    }
                }
            } else {
                lastError_ = "订阅拉取失败: " + res->err;
                appendLog("[MHBOX] " + lastError_);
                showToast(L"订阅更新失败");
            }
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case WM_APP_RULES_DONE: {
        std::unique_ptr<RulesResult> res(reinterpret_cast<RulesResult*>(lp));
        isUpdatingRules_ = false;
        if (res && res->ok) {
            ruleSetPaths_ = res->paths;
            ruleSetDate_ = WinSys::getRuleSetUpdatedDate();
            appendLog("[MHBOX] 规则集更新成功");
            showToast(L"规则集更新成功");
            if (isConnected_ && state_.settings.routingMode == GlobalRoutingMode::Config) {
                startConnectAsync();
            }
        } else {
            std::string err = res ? res->err : "未知错误";
            appendLog("[MHBOX] 规则集更新失败: " + err);
            showToast(L"规则集更新失败");
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case WM_APP_UPDATE_CHECKED: {
        std::unique_ptr<UpdateCheckResult> res(reinterpret_cast<UpdateCheckResult*>(lp));
        isCheckingUpdate_ = false;
        if (res) {
            if (res->ok) {
                if (res->hasUpdate) {
                    hasUpdate_ = true;
                    updateInfo_ = res->info;
                    if (!res->silent) {
                        promptAndInstallUpdate();
                    }
                } else {
                    hasUpdate_ = false;
                    if (!res->silent) {
                        showToast(L"当前已是最新版本 v" + utf8ToWide(kAppVersion));
                    }
                }
            } else if (!res->silent) {
                showToast(L"检查更新失败");
                appendLog("[MHBOX] 检查更新失败: " + res->err);
            }
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case WM_APP_UPDATE_PROGRESS:
        updateProgressPct_ = static_cast<int>(wp);
        if (windowVisible_) InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;

    case WM_APP_UPDATE_DOWNLOADED: {
        std::unique_ptr<UpdateDownloadResult> res(reinterpret_cast<UpdateDownloadResult*>(lp));
        isDownloadingUpdate_ = false;
        if (res && res->ok && WinSys::getFileSizeBytes(res->filePath) > 1024 * 1024) {
            appendLog("[MHBOX] 更新包下载完成，正在启动静默升级...");
            std::wstring installer = res->filePath;
            shutdown();
            ShellExecuteW(
                nullptr,
                L"open",
                installer.c_str(),
                L"/SILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS /FORCECLOSEAPPLICATIONS",
                nullptr,
                SW_SHOWNORMAL
            );
            DestroyWindow(hwnd_);
            return 0;
        }
        std::string err = res ? res->err : "下载文件校验失败";
        appendLog("[MHBOX] 更新下载失败: " + err);
        showToast(L"下载更新失败，请重试");
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

void MainWindow::onCreate() {
    dpi_ = GetDpiForWindow(hwnd_);
    if (dpi_ == 0) dpi_ = 96;
    fonts_.ensure(dpi_);

    // 加载持久化状态并与注册表开机自启状态同步
    std::wstring statePath = WinSys::getDataDir() + L"\\state.json";
    state_ = loadStateFromFile(statePath);
    if (state_.settings.windowLayoutVer < 2) {
        state_.settings.windowLayoutVer = 2;
        state_.settings.windowWidth = 720;
        state_.settings.windowHeight = 760;
        windowSizeDirty_ = true;
    }
    if (state_.selectedNodeId.empty() && !state_.nodes.empty()) {
        state_.selectedNodeId = state_.nodes.front().id;
    }
    bool startupEnabled = WinSys::isLaunchAtStartupEnabled();
    if (startupEnabled != state_.settings.launchAtStartup) {
        state_.settings.launchAtStartup = startupEnabled;
    }

    isAdmin_ = WinSys::isAdministrator();
    refreshTheme();

    // 绑定内核回调（安全通过 PostMessageW 投递回 UI 线程）
    HWND h = hwnd_;
    core_.setCallbacks(
        [h](const std::string& line) {
            postOwned(h, WM_APP_LOG, new std::string(line));
        },
        [h](const std::string& reason) {
            postOwned(h, WM_APP_CORE_EXIT, new std::string(reason));
        }
    );

    // 清理上次遗留进程与系统代理
    bool clean = core_.cleanupOrphans();
    WinSys::disableSystemProxyIfManaged({state_.settings.mixedPort});
    if (!clean) {
        lastError_ = "检测到上次遗留的管理员权限 sing-box 进程仍在运行，请以管理员身份运行 MHBOX 自动清理";
    }

    ruleSetPaths_ = WinSys::resolveRuleSetPaths();
    ruleSetDate_ = WinSys::getRuleSetUpdatedDate();
    coreVersion_ = core_.getCoreVersion();

    appendLog("[MHBOX] 内核状态: " + coreVersion_);
    appendLog(std::string("[MHBOX] 运行权限: ") + (isAdmin_ ? "管理员" : "普通用户") +
              " | WinTUN: " + (core_.hasWintunDriver() ? "就绪" : "缺失") +
              " | CN规则集: " + (ruleSetPaths_.isReady() ? "就绪" : "缺失"));

    // 内嵌搜索框（默认隐藏）
    searchEdit_ = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | ES_AUTOHSCROLL,
        0, 0, 100, 28,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SEARCH_EDIT)),
        GetModuleHandleW(nullptr), nullptr
    );
    SendMessageW(searchEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(fonts_.body), TRUE);
    SendMessageW(searchEdit_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"搜索节点名称 / 地址 / 协议"));

    initTray();

    bool shouldAuto = (autoConnectArg_ && isAdmin_) ||
                      (state_.settings.autoConnectOnStartup && (!state_.settings.tunMode || isAdmin_));
    if (shouldAuto) {
        startConnectAsync();
    }

    // 启动 2.5 秒后静默检查一次 GitHub 新版本
    SetTimer(hwnd_, TIMER_AUTO_UPDATE, 2500, nullptr);
}

void MainWindow::onSize(int w, int h) {
    clientW_ = w;
    clientH_ = h;
    if (hwnd_ && w > 0 && h > 0 && !IsIconic(hwnd_) && !IsZoomed(hwnd_) && dpi_ > 0) {
        int lw = MulDiv(w, 96, static_cast<int>(dpi_));
        int lh = MulDiv(h, 96, static_cast<int>(dpi_));
        if (lw >= 380 && lh >= 520 &&
            (lw != state_.settings.windowWidth || lh != state_.settings.windowHeight)) {
            state_.settings.windowWidth = lw;
            state_.settings.windowHeight = lh;
            windowSizeDirty_ = true;
        }
    }
    updateSearchLayout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::refreshTheme() {
    auto mode = state_.settings.themeMode;
    isDark_ = (mode == AppThemeMode::Dark) ||
              (mode == AppThemeMode::System && WinSys::isSystemDarkTheme());
    colors_ = isDark_ ? UiColors::dark() : UiColors::light();
    UiDialogs::setDarkMode(isDark_);
    if (hwnd_) WinSys::applyTitleBarTheme(hwnd_, isDark_);
}

void MainWindow::persistState() {
    saveStateToFile(WinSys::getDataDir() + L"\\state.json", state_);
}

const ProxyNode* MainWindow::selectedNode() const {
    if (state_.nodes.empty()) return nullptr;
    for (const auto& n : state_.nodes) {
        if (n.id == state_.selectedNodeId) return &n;
    }
    return &state_.nodes.front();
}

const ProxyNode* MainWindow::findNodeById(const std::string& id) const {
    if (id.empty()) return nullptr;
    for (const auto& n : state_.nodes) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

bool MainWindow::wouldCreateDetourCycle(const std::string& nodeId, const std::string& candidateDetourId) const {
    if (candidateDetourId.empty()) return false;
    if (candidateDetourId == nodeId) return true;
    std::set<std::string> visited;
    visited.insert(nodeId);
    std::string cur = candidateDetourId;
    int hops = 0;
    while (!cur.empty()) {
        if (visited.count(cur)) return true;
        if (++hops > 4) return true;
        visited.insert(cur);
        const ProxyNode* p = findNodeById(cur);
        cur = p ? p->detourNodeId : "";
    }
    return false;
}

bool MainWindow::isNodeInSelectedChain(const std::string& nodeId) const {
    const ProxyNode* cur = selectedNode();
    std::set<std::string> visited;
    while (cur && !visited.count(cur->id)) {
        if (cur->id == nodeId) return true;
        visited.insert(cur->id);
        cur = findNodeById(cur->detourNodeId);
    }
    return false;
}

void MainWindow::clearDanglingDetours(const std::set<std::string>& removedIds) {
    if (removedIds.empty()) return;
    for (auto& n : state_.nodes) {
        if (!n.detourNodeId.empty() && removedIds.count(n.detourNodeId)) {
            n.detourNodeId.clear();
        }
    }
}

std::wstring MainWindow::formatNodeChainLabel(const ProxyNode& node) const {
    std::vector<std::wstring> parts;
    parts.push_back(utf8ToWide(node.name));
    std::set<std::string> visited;
    visited.insert(node.id);
    std::string cur = node.detourNodeId;
    while (!cur.empty() && parts.size() < 5) {
        if (visited.count(cur)) break;
        const ProxyNode* prev = findNodeById(cur);
        if (!prev) break;
        visited.insert(prev->id);
        parts.insert(parts.begin(), utf8ToWide(prev->name));
        cur = prev->detourNodeId;
    }
    std::wstring out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += L" → ";
        out += parts[i];
    }
    return out;
}

std::string MainWindow::buildCurrentConfigJson() const {
    return SingBoxConfigBuilder::buildJson(
        selectedNode(),
        state_.settings,
        state_.rules,
        ruleSetPaths_.isReady() ? &ruleSetPaths_ : nullptr,
        wideToUtf8(core_.logFilePath()),
        &state_.nodes
    );
}

void MainWindow::showToast(const std::wstring& msg) {
    toastText_ = msg;
    toastUntil_ = GetTickCount() + 2200;
    SetTimer(hwnd_, TIMER_TOAST, 2200, nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::appendLog(const std::string& line) {
    logs_.push_back(line);
    while (logs_.size() > kMaxLogs) logs_.pop_front();
    if (windowVisible_ && currentTab_ == 2) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::setError(const std::string& err) {
    lastError_ = err;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::initTray() {
    if (trayAdded_) return;
    nid_ = {};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = hwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = WM_APP_TRAY;
    nid_.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101));
    wcscpy_s(nid_.szTip, L"MHBOX - 未连接");
    Shell_NotifyIconW(NIM_ADD, &nid_);
    trayAdded_ = true;
    updateTrayTooltip();
}

void MainWindow::updateTrayTooltip() {
    if (!trayAdded_) return;
    std::wstring status = isConnected_ ? L"已连接" : L"未连接";
    const ProxyNode* sel = selectedNode();
    std::wstring nodeName = (state_.settings.routingMode == GlobalRoutingMode::Direct)
        ? L"直连"
        : (sel ? utf8ToWide(sel->name) : L"无节点");
    std::wstring tunTag = state_.settings.tunMode ? L" [TUN]" : L"";
    std::wstring tip = L"MHBOX - " + status + tunTag + L" (" + nodeName + L")";
    wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
    nid_.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void MainWindow::removeTray() {
    if (!trayAdded_) return;
    Shell_NotifyIconW(NIM_DELETE, &nid_);
    trayAdded_ = false;
}

void MainWindow::showMainWindow() {
    windowVisible_ = true;
    ShowWindow(hwnd_, SW_RESTORE);
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    if (isConnected_ && !trafficMon_.isRunning()) {
        HWND h = hwnd_;
        trafficMon_.start(state_.settings.clashApiPort, [h](const TrafficSnapshot& s) {
            postOwned(h, WM_APP_TRAFFIC, new TrafficSnapshot(s));
        });
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::hideToTray() {
    windowVisible_ = false;
    trafficMon_.stop();
    ShowWindow(hwnd_, SW_HIDE);
    WinSys::trimProcessMemory();
}

void MainWindow::onTrayEvent(LPARAM lp) {
    if (lp == WM_LBUTTONUP) {
        if (windowVisible_ && !IsIconic(hwnd_) && GetForegroundWindow() == hwnd_) {
            hideToTray();
        } else {
            showMainWindow();
        }
    } else if (lp == WM_LBUTTONDBLCLK) {
        showMainWindow();
    } else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
        showTrayContextMenu();
    }
}

void MainWindow::showTrayContextMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, M_TRAY_SHOW, L"显示 MHBOX");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, M_TRAY_TOGGLE_CONN, isConnected_ ? L"断开代理" : L"连接代理");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    auto m = state_.settings.routingMode;
    AppendMenuW(menu, MF_STRING | (m == GlobalRoutingMode::Config ? MF_CHECKED : 0), M_ROUTE_CONFIG, L"路由：配置");
    AppendMenuW(menu, MF_STRING | (m == GlobalRoutingMode::Proxy ? MF_CHECKED : 0), M_ROUTE_PROXY, L"路由：代理");
    AppendMenuW(menu, MF_STRING | (m == GlobalRoutingMode::Direct ? MF_CHECKED : 0), M_ROUTE_DIRECT, L"路由：直连");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (state_.settings.tunMode ? MF_CHECKED : 0), M_TRAY_TUN, L"虚拟网卡 (TUN)");
    AppendMenuW(menu, MF_STRING, M_TRAY_COPY_CMD, L"复制终端代理命令");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, M_TRAY_QUIT, L"退出");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

void MainWindow::onKeyDown(WPARAM vk) {
    if (vk == VK_ESCAPE && searchOpen_) {
        closeSearch();
    } else if ((GetKeyState(VK_CONTROL) & 0x8000) && vk == 'F') {
        currentTab_ = 0;
        openSearch();
    } else if ((GetKeyState(VK_CONTROL) & 0x8000) && vk == 'V' && currentTab_ == 0 && !searchOpen_) {
        importClipboard();
    }
}

void MainWindow::onCommand(WPARAM wp, LPARAM) {
    int id = LOWORD(wp);
    int code = HIWORD(wp);

    if (id == ID_SEARCH_EDIT && code == EN_CHANGE) {
        searchQuery_ = getWindowTextStr(searchEdit_);
        scrollY_[0] = 0;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    switch (id) {
    case M_ROUTE_CONFIG: setRoutingMode(GlobalRoutingMode::Config); break;
    case M_ROUTE_PROXY: setRoutingMode(GlobalRoutingMode::Proxy); break;
    case M_ROUTE_DIRECT: setRoutingMode(GlobalRoutingMode::Direct); break;
    case M_ADD_URI: showAddUriDialog(); break;
    case M_ADD_SUB: showAddSubDialog(); break;
    case M_ADD_MANUAL: showManualNodeDialog(); break;
    case M_STACK_MIXED:
        state_.settings.tunStack = TunStack::Mixed;
        persistState();
        restartIfConnected();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case M_STACK_SYSTEM:
        state_.settings.tunStack = TunStack::System;
        persistState();
        restartIfConnected();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case M_STACK_GVISOR:
        state_.settings.tunStack = TunStack::Gvisor;
        persistState();
        restartIfConnected();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case M_THEME_SYS:
        state_.settings.themeMode = AppThemeMode::System;
        persistState();
        refreshTheme();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case M_THEME_LIGHT:
        state_.settings.themeMode = AppThemeMode::Light;
        persistState();
        refreshTheme();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case M_THEME_DARK:
        state_.settings.themeMode = AppThemeMode::Dark;
        persistState();
        refreshTheme();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case M_TRAY_SHOW: showMainWindow(); break;
    case M_TRAY_TOGGLE_CONN: toggleConnection(); break;
    case M_TRAY_TUN: setTunMode(!state_.settings.tunMode); break;
    case M_TRAY_COPY_CMD:
        WinSys::copyTextToClipboard(hwnd_, WinSys::buildPowerShellProxyCommand(state_.settings.mixedPort));
        showToast(L"已复制 PowerShell 代理命令");
        break;
    case M_TRAY_QUIT:
        shutdown();
        DestroyWindow(hwnd_);
        break;
    }
}

void MainWindow::openSearch() {
    searchOpen_ = true;
    ShowWindow(searchEdit_, SW_SHOW);
    updateSearchLayout();
    SetFocus(searchEdit_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::closeSearch() {
    searchOpen_ = false;
    searchQuery_.clear();
    SetWindowTextW(searchEdit_, L"");
    ShowWindow(searchEdit_, SW_HIDE);
    SetFocus(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::calcContentBounds(int totalW, int maxDipW, int& outLeft, int& outWidth) const {
    int pad = dpiScale(kPadPx, dpi_);
    int avail = std::max(dpiScale(260, dpi_), totalW - pad * 2);
    int maxW = dpiScale(maxDipW, dpi_);
    outWidth = std::min(avail, maxW);
    outLeft = (totalW - outWidth) / 2;
}

void MainWindow::updateSearchLayout() {
    if (!searchEdit_ || !searchOpen_) return;
    int topH = dpiScale(kTopBarPx, dpi_);
    int left = 0, cw = 0;
    calcContentBounds(clientW_, 780, left, cw);
    int x = left + dpiScale(10, dpi_);
    int w = std::max(100, cw - dpiScale(52, dpi_));
    int eh = dpiScale(26, dpi_);
    int y = (topH - eh) / 2;
    SetWindowPos(searchEdit_, nullptr, x, y, w, eh, SWP_NOZORDER);
}

void MainWindow::toggleConnection() {
    if (isBusy_) return;
    if (isConnected_) {
        disconnectSync();
    } else {
        startConnectAsync();
    }
}

void MainWindow::startConnectAsync() {
    if (isBusy_) return;
    if (state_.settings.routingMode != GlobalRoutingMode::Direct && !selectedNode()) {
        setError("请先添加并选择一个节点，或将全局路由切换为「直连」");
        return;
    }
    isBusy_ = true;
    lastError_.clear();
    hasRealDelay_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);

    HWND h = hwnd_;
    AppSettings settingsCopy = state_.settings;
    std::vector<RoutingRule> rulesCopy = state_.rules;
    std::vector<ProxyNode> allNodesCopy = state_.nodes;
    std::optional<ProxyNode> nodeCopy;
    if (const ProxyNode* sn = selectedNode()) nodeCopy = *sn;
    bool wasRunning = isConnected_ || core_.isRunning();
    RuleSetPaths rsCopy = ruleSetPaths_;
    std::wstring logPathW = core_.logFilePath();

    std::thread([this, h, settingsCopy, rulesCopy, allNodesCopy, nodeCopy, wasRunning, rsCopy, logPathW]() mutable {
        if (shuttingDown_.load() || !IsWindow(h)) return;
        auto* res = new ConnectResult();
        std::string preErr;
        bool needAdmin = false;
        if (!core_.validateStartPrerequisites(settingsCopy, preErr, needAdmin)) {
            res->ok = false;
            res->needAdmin = needAdmin;
            res->err = preErr;
            postOwned(h, WM_APP_CONNECT_DONE, res);
            return;
        }
        if (wasRunning) {
            trafficMon_.stop();
            core_.stop({settingsCopy.mixedPort});
        }
        if (shuttingDown_.load() || !IsWindow(h)) {
            delete res;
            return;
        }
        int newMixed = findAvailablePort(settingsCopy.mixedPort, 17780);
        int newApi = findAvailablePort(settingsCopy.clashApiPort, 17781, newMixed);
        if (newMixed != settingsCopy.mixedPort || newApi != settingsCopy.clashApiPort) {
            res->newMixedPort = newMixed;
            res->newApiPort = newApi;
            settingsCopy.mixedPort = newMixed;
            settingsCopy.clashApiPort = newApi;
        }
        if (!rsCopy.isReady()) {
            rsCopy = WinSys::resolveRuleSetPaths();
        }
        std::string json = SingBoxConfigBuilder::buildJson(
            nodeCopy ? &(*nodeCopy) : nullptr,
            settingsCopy,
            rulesCopy,
            rsCopy.isReady() ? &rsCopy : nullptr,
            wideToUtf8(logPathW),
            &allNodesCopy
        );
        res->ok = core_.start(json, settingsCopy, res->err, res->needAdmin);
        postOwned(h, WM_APP_CONNECT_DONE, res);
    }).detach();
}

void MainWindow::disconnectSync() {
    isBusy_ = true;
    hasRealDelay_ = false;
    trafficMon_.stop();
    traffic_ = TrafficSnapshot{};
    core_.stop({state_.settings.mixedPort});
    bool clean = core_.cleanupOrphans();
    isConnected_ = false;
    isBusy_ = false;
    if (!clean) {
        lastError_ = "检测到后台仍残留高权限 sing-box.exe 进程未能关闭，请以管理员身份重新打开或结束该进程";
    } else {
        lastError_.clear();
    }
    updateTrayTooltip();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::restartIfConnected() {
    if (isConnected_) startConnectAsync();
}

void MainWindow::selectNode(const std::string& nodeId) {
    if (state_.selectedNodeId == nodeId) return;
    state_.selectedNodeId = nodeId;
    hasRealDelay_ = false;
    persistState();
    updateTrayTooltip();
    InvalidateRect(hwnd_, nullptr, FALSE);
    restartIfConnected();
}

void MainWindow::setRoutingMode(GlobalRoutingMode mode) {
    if (state_.settings.routingMode == mode) return;
    state_.settings.routingMode = mode;
    persistState();
    updateTrayTooltip();
    InvalidateRect(hwnd_, nullptr, FALSE);
    restartIfConnected();
}

void MainWindow::setTunMode(bool enabled) {
    if (state_.settings.tunMode == enabled) return;
    if (enabled && !isAdmin_) {
        lastError_ = "虚拟网卡模式需要管理员权限创建 WinTUN 网卡";
        needsAdminPrompt_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        promptAdminRelaunch(true, false);
        return;
    }
    state_.settings.tunMode = enabled;
    lastError_.clear();
    persistState();
    updateTrayTooltip();
    InvalidateRect(hwnd_, nullptr, FALSE);
    restartIfConnected();
}

void MainWindow::promptAdminRelaunch(bool enableTun, bool cleanupOnly) {
    std::wstring msg = cleanupOnly
        ? L"检测到上次遗留的高权限 sing-box.exe 进程仍在运行。\n是否以管理员身份重启 MHBOX 自动清理？"
        : L"虚拟网卡（TUN）模式需要管理员权限创建 WinTUN 网卡。\n是否立即以管理员身份重启并自动开启？";
    if (MessageBoxW(hwnd_, msg.c_str(), L"需要管理员权限", MB_OKCANCEL | MB_ICONINFORMATION) == IDOK) {
        if (enableTun && !state_.settings.tunMode) {
            state_.settings.tunMode = true;
        }
        persistState();
        shutdown();
        if (WinSys::relaunchAsAdmin(!cleanupOnly)) {
            DestroyWindow(hwnd_);
        }
    }
}

void MainWindow::testAllNodesAsync() {
    if (isTestingAll_ || state_.nodes.empty()) return;
    isTestingAll_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);

    auto nodes = state_.nodes;
    HWND h = hwnd_;
    std::thread([nodes, h]() {
        std::atomic<size_t> idx{0};
        int workerCount = static_cast<int>(std::min<size_t>(8, nodes.size()));
        std::vector<std::thread> workers;
        for (int i = 0; i < workerCount; ++i) {
            workers.emplace_back([&]() {
                for (;;) {
                    size_t k = idx.fetch_add(1);
                    if (k >= nodes.size()) break;
                    int ms = NetTools::tcpPing(nodes[k].server, nodes[k].port, 3000);
                    postOwned(h, WM_APP_PING_ITEM, new PingItem{nodes[k].id, ms});
                }
            });
        }
        for (auto& t : workers) t.join();
        PostMessageW(h, WM_APP_PING_DONE, 0, 0);
    }).detach();
}

void MainWindow::testSingleNodeAsync(const std::string& nodeId) {
    if (testingNodeIds_.count(nodeId)) return;
    const ProxyNode* node = findNodeById(nodeId);
    if (!node) return;
    testingNodeIds_.insert(nodeId);
    InvalidateRect(hwnd_, nullptr, FALSE);

    std::string host = node->server;
    int port = node->port;
    HWND h = hwnd_;
    std::thread([nodeId, host, port, h]() {
        int ms = NetTools::tcpPing(host, port, 3000);
        postOwned(h, WM_APP_SINGLE_PING_DONE, new PingItem{nodeId, ms});
    }).detach();
}

void MainWindow::sortNodesByLatency() {
    if (state_.nodes.size() <= 1) return;
    auto score = [](const ProxyNode& n) -> int {
        if (!n.latencyMs.has_value()) return 999998;
        if (*n.latencyMs < 0) return 999999;
        return *n.latencyMs;
    };
    std::vector<std::string> groupOrder;
    std::map<std::string, std::vector<ProxyNode>> grouped;
    for (const auto& n : state_.nodes) {
        if (grouped.find(n.group) == grouped.end()) groupOrder.push_back(n.group);
        grouped[n.group].push_back(n);
    }
    state_.nodes.clear();
    for (const auto& g : groupOrder) {
        auto& list = grouped[g];
        std::stable_sort(list.begin(), list.end(), [&](const ProxyNode& a, const ProxyNode& b) {
            return score(a) < score(b);
        });
        for (auto& n : list) state_.nodes.push_back(std::move(n));
    }
    persistState();
    showToast(L"已按延迟从低到高排序");
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::testRealDelayAsync() {
    if (!isConnected_ || isTestingRealDelay_) return;
    isTestingRealDelay_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
    int port = state_.settings.mixedPort;
    std::string url = state_.settings.testUrl;
    HWND h = hwnd_;
    std::thread([port, url, h]() {
        int ms = NetTools::testRealProxyDelay(port, url, 5000);
        PostMessageW(h, WM_APP_REAL_DELAY, static_cast<WPARAM>(ms), 0);
    }).detach();
}

void MainWindow::importSmartText(const std::string& raw) {
    std::string t = trimAscii(raw);
    if (t.empty()) {
        showToast(L"内容为空");
        return;
    }
    std::string low = toLowerAscii(t);
    if (low.rfind("http://", 0) == 0 || low.rfind("https://", 0) == 0) {
        std::string baseName = wideToUtf8(guessSubName(t));
        std::string uniqueName = baseName;
        int suffix = 2;
        auto nameExists = [&](const std::string& nm) {
            for (const auto& s : state_.subscriptions) {
                if (s.name == nm) return true;
            }
            return false;
        };
        while (nameExists(uniqueName)) {
            uniqueName = baseName + " (" + std::to_string(suffix++) + ")";
        }
        Subscription sub{"sub_" + std::to_string(nowMicros()), uniqueName, t, "", 0};
        std::string id = sub.id;
        state_.subscriptions.push_back(std::move(sub));
        persistState();
        refreshSubscriptionAsync(id);
        return;
    }

    auto parsed = UriParser::parseMany(t, "本地节点");
    if (parsed.empty()) {
        showToast(L"未识别到有效的节点链接");
        return;
    }
    if (state_.selectedNodeId.empty()) {
        state_.selectedNodeId = parsed.front().id;
    }
    int count = static_cast<int>(parsed.size());
    for (auto& n : parsed) state_.nodes.push_back(std::move(n));
    persistState();
    showToast(L"成功导入 " + std::to_wstring(count) + L" 个节点");
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::importClipboard() {
    std::wstring txt = WinSys::readTextFromClipboard(hwnd_);
    if (txt.empty()) {
        showToast(L"剪贴板为空");
        return;
    }
    importSmartText(wideToUtf8(txt));
}

void MainWindow::addSampleNodes() {
    const std::string samples =
        "vless://11111111-1111-1111-1111-111111111111@demo-hk.example.com:443?encryption=none&security=tls&sni=demo-hk.example.com&type=ws&path=%2Fws#香港-演示节点-01\n"
        "trojan://demo-pass@demo-jp.example.com:443?sni=demo-jp.example.com#日本-演示节点-02\n"
        "hysteria2://demo-pass@demo-sg.example.com:443?sni=demo-sg.example.com#新加坡-演示节点-03\n";
    auto parsed = UriParser::parseMany(samples, "示例分组");
    if (!parsed.empty()) {
        if (state_.selectedNodeId.empty()) state_.selectedNodeId = parsed.front().id;
        for (auto& n : parsed) state_.nodes.push_back(std::move(n));
        persistState();
        showToast(L"已添加 3 个示例演示节点");
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::showAddUriDialog() {
    std::wstring val;
    if (UiDialogs::showMultilineInput(hwnd_, L"粘贴节点链接", L"支持多行 URI、Base64 订阅内容或订阅 URL：", val)) {
        importSmartText(wideToUtf8(val));
    }
}

void MainWindow::showAddSubDialog() {
    std::wstring name, url;
    if (UiDialogs::showTwoFieldInput(hwnd_, L"添加订阅链接", L"订阅名称（可选）：", L"", L"订阅 URL：", L"", name, url)) {
        std::string u = trimAscii(wideToUtf8(url));
        if (u.empty()) return;
        std::string baseName = trimAscii(wideToUtf8(name));
        if (baseName.empty()) baseName = wideToUtf8(guessSubName(u));
        std::string uniqueName = baseName;
        int suffix = 2;
        auto nameExists = [&](const std::string& nm) {
            for (const auto& s : state_.subscriptions) {
                if (s.name == nm) return true;
            }
            return false;
        };
        while (nameExists(uniqueName)) uniqueName = baseName + " (" + std::to_string(suffix++) + ")";
        Subscription sub{"sub_" + std::to_string(nowMicros()), uniqueName, u, "", 0};
        std::string id = sub.id;
        state_.subscriptions.push_back(std::move(sub));
        persistState();
        refreshSubscriptionAsync(id);
    }
}

void MainWindow::showManualNodeDialog() {
    auto candidates = collectDetourCandidates("");
    auto formatPreview = [&](const std::string& detourId) -> std::wstring {
        return buildChainPreviewText("", "SOCKS5 落地", detourId);
    };
    ProxyNode node;
    if (UiDialogs::showAddSocks5Node(hwnd_, candidates, formatPreview, node)) {
        if (state_.selectedNodeId.empty()) state_.selectedNodeId = node.id;
        state_.nodes.push_back(std::move(node));
        persistState();
        showToast(L"已添加落地 SOCKS5 节点");
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::refreshSubscriptionAsync(const std::string& subId) {
    const Subscription* found = nullptr;
    for (const auto& s : state_.subscriptions) {
        if (s.id == subId) {
            found = &s;
            break;
        }
    }
    if (!found) return;
    std::string subName = found->name;
    std::string subUrl = found->url;
    refreshingGroups_.insert(subName);
    InvalidateRect(hwnd_, nullptr, FALSE);
    appendLog("[MHBOX] 正在拉取订阅: " + subName);

    int proxyPort = isConnected_ ? state_.settings.mixedPort : 0;
    HWND h = hwnd_;
    std::thread([subId, subName, subUrl, proxyPort, h]() {
        auto* res = new SubResult();
        res->subId = subId;
        res->subName = subName;
        std::string body, err;
        if (NetTools::httpGet(subUrl, proxyPort, 15000, body, err)) {
            res->nodes = UriParser::parseMany(body, subName);
            res->status = static_cast<int>(res->nodes.size());
        } else {
            res->status = -1;
            res->err = err;
        }
        postOwned(h, WM_APP_SUB_DONE, res);
    }).detach();
}

void MainWindow::refreshGroupAsync(const std::string& groupName) {
    for (const auto& s : state_.subscriptions) {
        if (s.name == groupName) {
            refreshSubscriptionAsync(s.id);
            return;
        }
    }
}

void MainWindow::deleteSubscription(const std::string& groupName) {
    std::wstring msg = L"确定删除订阅「" + utf8ToWide(groupName) + L"」及其所有节点吗？";
    if (MessageBoxW(hwnd_, msg.c_str(), L"删除订阅", MB_OKCANCEL | MB_ICONWARNING) != IDOK) return;

    std::set<std::string> removedIds;
    bool affected = false;
    for (const auto& n : state_.nodes) {
        if (n.group == groupName) {
            removedIds.insert(n.id);
            if (isNodeInSelectedChain(n.id)) affected = true;
        }
    }

    state_.subscriptions.erase(
        std::remove_if(state_.subscriptions.begin(), state_.subscriptions.end(),
                       [&](const Subscription& s) { return s.name == groupName; }),
        state_.subscriptions.end()
    );
    state_.nodes.erase(
        std::remove_if(state_.nodes.begin(), state_.nodes.end(),
                       [&](const ProxyNode& n) { return n.group == groupName; }),
        state_.nodes.end()
    );
    clearDanglingDetours(removedIds);
    bool selExists = false;
    for (const auto& n : state_.nodes) {
        if (n.id == state_.selectedNodeId) {
            selExists = true;
            break;
        }
    }
    if (!selExists) state_.selectedNodeId = state_.nodes.empty() ? "" : state_.nodes.front().id;
    persistState();
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (affected && isConnected_) {
        if (state_.selectedNodeId.empty() && state_.settings.routingMode != GlobalRoutingMode::Direct) {
            disconnectSync();
        } else {
            startConnectAsync();
        }
    }
}

std::vector<UiDialogs::DetourCandidate> MainWindow::collectDetourCandidates(const std::string& excludeNodeId) const {
    std::vector<UiDialogs::DetourCandidate> candidates;
    for (const auto& cand : state_.nodes) {
        if (!excludeNodeId.empty() && cand.id == excludeNodeId) continue;
        if (excludeNodeId.empty() || !wouldCreateDetourCycle(excludeNodeId, cand.id)) {
            UiDialogs::DetourCandidate dc;
            dc.id = cand.id;
            dc.name = utf8ToWide(cand.name);
            dc.serverPort = utf8ToWide(cand.server + ":" + std::to_string(cand.port));
            dc.protocol = cand.protocol;
            candidates.push_back(std::move(dc));
        }
    }
    return candidates;
}

std::wstring MainWindow::buildChainPreviewText(
    const std::string& nodeId,
    const std::string& selfName,
    const std::string& detourId
) const {
    std::wstring wSelf = utf8ToWide(selfName);
    if (detourId.empty()) {
        return L"本机 → " + wSelf + L"（直连出站）";
    }
    std::vector<std::wstring> chain;
    std::set<std::string> visited;
    if (!nodeId.empty()) visited.insert(nodeId);
    std::string cur = detourId;
    int depth = 0;
    while (!cur.empty() && depth < 3 && visited.insert(cur).second) {
        const ProxyNode* n = findNodeById(cur);
        if (!n) break;
        chain.push_back(utf8ToWide(n->name));
        cur = n->detourNodeId;
        ++depth;
    }
    std::wstring out = L"本机";
    for (auto rit = chain.rbegin(); rit != chain.rend(); ++rit) {
        out += L" → " + *rit;
    }
    out += L" → " + wSelf;
    return out;
}

void MainWindow::openNodeDetail(const std::string& nodeId) {
    auto it = std::find_if(state_.nodes.begin(), state_.nodes.end(),
                           [&](const ProxyNode& n) { return n.id == nodeId; });
    if (it == state_.nodes.end()) return;

    // 收集不会形成环路的可选前置代理节点
    auto candidates = collectDetourCandidates(nodeId);
    std::string selfName = it->name;
    auto formatPreview = [&](const std::string& detourId) -> std::wstring {
        return buildChainPreviewText(nodeId, selfName, detourId);
    };

    std::string nextName = it->name;
    std::string nextDetour = it->detourNodeId;
    auto act = UiDialogs::showNodeDetail(hwnd_, *it, candidates, formatPreview, nextName, nextDetour);
    if (act == UiDialogs::NodeDetailAction::Save) {
        bool changed = false;
        bool detourChanged = false;
        std::string trimmedName = trimAscii(nextName);
        if (!trimmedName.empty() && trimmedName != it->name) {
            it->name = trimmedName;
            changed = true;
        }
        if (nextDetour != it->detourNodeId && !wouldCreateDetourCycle(nodeId, nextDetour)) {
            it->detourNodeId = nextDetour;
            changed = true;
            detourChanged = true;
        }
        if (changed) {
            persistState();
            updateTrayTooltip();
            showToast(detourChanged
                ? (nextDetour.empty() ? L"已保存并取消链式前置代理" : L"已保存节点与链式代理")
                : L"已保存节点备注");
            InvalidateRect(hwnd_, nullptr, FALSE);
            if (detourChanged && isConnected_ && isNodeInSelectedChain(nodeId)) {
                startConnectAsync();
            }
        }
    } else if (act == UiDialogs::NodeDetailAction::Delete) {
        bool wasSelected = (state_.selectedNodeId == nodeId);
        bool affectedChain = isNodeInSelectedChain(nodeId);
        state_.nodes.erase(it);
        clearDanglingDetours({nodeId});
        if (wasSelected) state_.selectedNodeId = state_.nodes.empty() ? "" : state_.nodes.front().id;
        persistState();
        updateTrayTooltip();
        InvalidateRect(hwnd_, nullptr, FALSE);
        if ((wasSelected || affectedChain) && isConnected_) {
            if (state_.selectedNodeId.empty() && state_.settings.routingMode != GlobalRoutingMode::Direct) {
                disconnectSync();
            } else {
                startConnectAsync();
            }
        }
    }
}

void MainWindow::updateRuleSetsAsync() {
    if (isUpdatingRules_) return;
    isUpdatingRules_ = true;
    InvalidateRect(hwnd_, nullptr, FALSE);
    appendLog("[MHBOX] 正在更新中国大陆规则集 (.srs)...");

    std::wstring dataDir = WinSys::getDataDir();
    int proxyPort = isConnected_ ? state_.settings.mixedPort : 0;
    HWND h = hwnd_;
    std::thread([dataDir, proxyPort, h]() {
        auto* res = new RulesResult();
        res->ok = NetTools::downloadRuleSets(dataDir, proxyPort, res->paths, res->err);
        postOwned(h, WM_APP_RULES_DONE, res);
    }).detach();
}

void MainWindow::checkForUpdatesAsync(bool silent) {
    if (isCheckingUpdate_ || isDownloadingUpdate_) return;
    isCheckingUpdate_ = true;
    if (!silent) InvalidateRect(hwnd_, nullptr, FALSE);

    int proxyPort = isConnected_ ? state_.settings.mixedPort : 0;
    HWND h = hwnd_;
    std::thread([silent, proxyPort, h]() {
        auto* res = new UpdateCheckResult();
        res->silent = silent;
        res->ok = NetTools::checkLatestWindowsRelease(
            kAppVersion,
            proxyPort,
            res->info,
            res->hasUpdate,
            res->err
        );
        postOwned(h, WM_APP_UPDATE_CHECKED, res);
    }).detach();
}

void MainWindow::promptAndInstallUpdate() {
    if (!hasUpdate_ || isDownloadingUpdate_) return;
    std::wstring sizeStr = updateInfo_.assetSize > 0
        ? (L"（" + NetTools::formatBytes(updateInfo_.assetSize) + L"）")
        : L"";
    std::wstring preview = utf8ToWide(updateInfo_.notes);
    if (preview.size() > 320) {
        preview = preview.substr(0, 320) + L"...";
    }
    std::wstring msg = L"发现新版本 v" + utf8ToWide(updateInfo_.version) + sizeStr +
                       L"\n当前版本：v" + utf8ToWide(kAppVersion) +
                       (preview.empty() ? L"" : (L"\n\n更新内容：\n" + preview)) +
                       L"\n\n是否立即在软件内下载并自动升级？";
    if (MessageBoxW(hwnd_, msg.c_str(), L"MHBOX 软件更新", MB_OKCANCEL | MB_ICONINFORMATION) == IDOK) {
        startDownloadUpdate();
    }
}

void MainWindow::startDownloadUpdate() {
    if (isDownloadingUpdate_ || updateInfo_.downloadUrl.empty()) return;
    isDownloadingUpdate_ = true;
    updateProgressPct_ = 0;
    appendLog("[MHBOX] 正在下载新版本 v" + updateInfo_.version + "...");
    InvalidateRect(hwnd_, nullptr, FALSE);

    wchar_t tmpDir[MAX_PATH]{};
    DWORD n = GetTempPathW(MAX_PATH, tmpDir);
    std::wstring baseDir = (n > 0) ? std::wstring(tmpDir, n) : WinSys::getDataDir() + L"\\";
    std::wstring dest = baseDir + L"MHBOX-Update-v" + utf8ToWide(updateInfo_.version) + L".exe";
    std::string url = updateInfo_.downloadUrl;
    int proxyPort = isConnected_ ? state_.settings.mixedPort : 0;
    HWND h = hwnd_;

    std::thread([url, proxyPort, dest, h]() {
        auto* res = new UpdateDownloadResult();
        res->filePath = dest;
        res->ok = NetTools::httpDownloadToFile(
            url,
            proxyPort,
            dest,
            [h](int64_t got, int64_t total) {
                if (total > 0) {
                    int pct = static_cast<int>(got * 100 / total);
                    PostMessageW(h, WM_APP_UPDATE_PROGRESS, static_cast<WPARAM>(pct), 0);
                }
            },
            res->err
        );
        postOwned(h, WM_APP_UPDATE_DOWNLOADED, res);
    }).detach();
}

void MainWindow::showAddRuleDialog() {
    RoutingRule r;
    if (UiDialogs::showAddRule(hwnd_, r)) {
        state_.rules.push_back(std::move(r));
        persistState();
        showToast(L"已添加规则");
        InvalidateRect(hwnd_, nullptr, FALSE);
        restartIfConnected();
    }
}

void MainWindow::showConfigJsonPreview() {
    UiDialogs::showTextPreview(hwnd_, L"sing-box 配置预览", utf8ToWide(buildCurrentConfigJson()));
}

void MainWindow::showRoutingMenu(const RECT& anchorClientRect) {
    RECT screen = anchorClientRect;
    MapWindowPoints(hwnd_, nullptr, reinterpret_cast<LPPOINT>(&screen), 2);
    auto m = state_.settings.routingMode;
    std::vector<UiDialogs::PopupSelectItem> items = {
        {L"配置", L"根据规则与国内分流自动判断", L"", RGB(0, 122, 255), VecIcon::Route, true, colors_.primary, m == GlobalRoutingMode::Config},
        {L"代理", L"全部流量走选中节点（含国内）", L"", RGB(0, 122, 255), VecIcon::Globe, true, colors_.purple, m == GlobalRoutingMode::Proxy},
        {L"直连", L"全部流量本地直连，不经节点", L"", RGB(0, 122, 255), VecIcon::Shield, true, colors_.green, m == GlobalRoutingMode::Direct},
    };
    int picked = UiDialogs::showPopupSelect(hwnd_, screen, 310, L"全局路由模式", items, true);
    if (picked == 0) setRoutingMode(GlobalRoutingMode::Config);
    else if (picked == 1) setRoutingMode(GlobalRoutingMode::Proxy);
    else if (picked == 2) setRoutingMode(GlobalRoutingMode::Direct);
}

void MainWindow::showAddMenu(const RECT& anchorClientRect) {
    RECT screen = anchorClientRect;
    MapWindowPoints(hwnd_, nullptr, reinterpret_cast<LPPOINT>(&screen), 2);
    std::vector<UiDialogs::PopupSelectItem> items = {
        {L"粘贴节点链接", L"支持 VLESS / VMess / Trojan / SS / Hy2", L"", colors_.primary, VecIcon::Clipboard, true, colors_.primary, false},
        {L"添加订阅链接", L"自动拉取并按分组管理节点", L"", colors_.green, VecIcon::CloudDown, true, colors_.green, false},
        {L"添加落地 SOCKS5", L"粘贴 IP:端口:用户名:密码，可直选前置", L"", RGB(0, 168, 150), VecIcon::Chain, true, RGB(0, 168, 150), false},
    };
    int picked = UiDialogs::showPopupSelect(hwnd_, screen, 290, L"添加节点或订阅", items, true);
    if (picked == 0) showAddUriDialog();
    else if (picked == 1) showAddSubDialog();
    else if (picked == 2) showManualNodeDialog();
}

void MainWindow::showTunStackMenu(const RECT& anchorClientRect) {
    RECT screen = anchorClientRect;
    MapWindowPoints(hwnd_, nullptr, reinterpret_cast<LPPOINT>(&screen), 2);
    auto s = state_.settings.tunStack;
    std::vector<UiDialogs::PopupSelectItem> items = {
        {L"混合 (Mixed)", L"推荐，兼顾性能与兼容性", L"", colors_.purple, VecIcon::Route, false, colors_.purple, s == TunStack::Mixed},
        {L"系统 (System)", L"使用操作系统原生协议栈，吞吐高", L"", colors_.primary, VecIcon::Route, false, colors_.primary, s == TunStack::System},
        {L"gVisor", L"用户态隔离协议栈，兼容性最稳", L"", colors_.green, VecIcon::Route, false, colors_.green, s == TunStack::Gvisor},
    };
    int picked = UiDialogs::showPopupSelect(hwnd_, screen, 260, L"TUN 协议栈", items, true);
    if (picked == 0) state_.settings.tunStack = TunStack::Mixed;
    else if (picked == 1) state_.settings.tunStack = TunStack::System;
    else if (picked == 2) state_.settings.tunStack = TunStack::Gvisor;
    else return;
    persistState();
    restartIfConnected();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::showThemeMenu(const RECT& anchorClientRect) {
    RECT screen = anchorClientRect;
    MapWindowPoints(hwnd_, nullptr, reinterpret_cast<LPPOINT>(&screen), 2);
    auto t = state_.settings.themeMode;
    std::vector<UiDialogs::PopupSelectItem> items = {
        {L"跟随系统", L"自动匹配 Windows 深浅色设置", L"", colors_.primary, VecIcon::Palette, true, colors_.purple, t == AppThemeMode::System},
        {L"浅色", L"Shadowrocket 经典蓝白风格", L"", colors_.primary, VecIcon::Globe, true, colors_.primary, t == AppThemeMode::Light},
        {L"深色", L"夜间护眼纯黑卡片风格", L"", colors_.primary, VecIcon::Laptop, true, RGB(60, 66, 78), t == AppThemeMode::Dark},
    };
    int picked = UiDialogs::showPopupSelect(hwnd_, screen, 250, L"外观主题", items, true);
    if (picked == 0) state_.settings.themeMode = AppThemeMode::System;
    else if (picked == 1) state_.settings.themeMode = AppThemeMode::Light;
    else if (picked == 2) state_.settings.themeMode = AppThemeMode::Dark;
    else return;
    persistState();
    refreshTheme();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::addHit(const RECT& r, int action, const std::string& payload) {
    hits_.push_back(HitRegion{r, action, payload});
}

void MainWindow::addScrollHit(const RECT& r, const RECT& clip, int action, const std::string& payload) {
    RECT inter{};
    if (IntersectRect(&inter, &r, &clip)) {
        hits_.push_back(HitRegion{inter, action, payload});
    }
}

void MainWindow::onMouseMove(int x, int y) {
    POINT pt{x, y};
    bool overClickable = false;
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (PtInRect(&it->rect, pt)) {
            overClickable = true;
            break;
        }
    }
    SetCursor(LoadCursorW(nullptr, overClickable ? IDC_HAND : IDC_ARROW));
}

void MainWindow::onMouseWheel(int delta) {
    int step = dpiScale(44, dpi_);
    if (currentTab_ == 2) {
        int maxLs = std::max(0, static_cast<int>(logs_.size()) - 10);
        if (delta > 0) logScroll_ = std::min(maxLs, logScroll_ + 3);
        else logScroll_ = std::max(0, logScroll_ - 3);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    int& sy = scrollY_[currentTab_];
    int ms = maxScroll_[currentTab_];
    if (ms <= 0) return;
    sy = std::clamp(sy - (delta > 0 ? step : -step), 0, ms);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::showNodeContextMenu(const std::string& nodeId, int x, int y) {
    const ProxyNode* node = findNodeById(nodeId);
    if (!node) return;
    POINT pt{x, y};
    ClientToScreen(hwnd_, &pt);
    RECT anchor{pt.x, pt.y, pt.x, pt.y};
    std::vector<UiDialogs::PopupSelectItem> items = {
        {L"节点详情与链式代理", L"编辑备注、设置前置代理或查看配置", L"", colors_.primary, VecIcon::Info, true, colors_.primary, false},
        {L"刷新节点延迟", L"单独测试该节点 TCP 连接耗时", L"", colors_.green, VecIcon::Speed, true, colors_.green, false},
        {L"复制节点配置", node->rawUri.empty() ? L"手动节点无原始链接" : L"复制到剪贴板", L"", colors_.purple, VecIcon::Copy, true, colors_.purple, false},
        {L"删除节点", L"移除该节点并清理相关链式引用", L"", colors_.red, VecIcon::Trash, true, colors_.red, false},
    };
    int picked = UiDialogs::showPopupSelect(hwnd_, anchor, 260, utf8ToWide(node->name), items, false);
    if (picked == 0) {
        openNodeDetail(nodeId);
    } else if (picked == 1) {
        testSingleNodeAsync(nodeId);
    } else if (picked == 2) {
        if (!node->rawUri.empty()) {
            WinSys::copyTextToClipboard(hwnd_, utf8ToWide(node->rawUri));
            showToast(L"已复制节点配置");
        } else {
            showToast(L"该节点无原始链接");
        }
    } else if (picked == 3) {
        std::wstring msg = L"确定要删除节点「" + utf8ToWide(node->name) + L"」吗？";
        if (MessageBoxW(hwnd_, msg.c_str(), L"删除节点", MB_YESNO | MB_ICONWARNING) == IDYES) {
            auto it = std::find_if(state_.nodes.begin(), state_.nodes.end(),
                                   [&](const ProxyNode& n) { return n.id == nodeId; });
            if (it != state_.nodes.end()) {
                bool wasSelected = (state_.selectedNodeId == nodeId);
                bool affectedChain = isNodeInSelectedChain(nodeId);
                state_.nodes.erase(it);
                clearDanglingDetours({nodeId});
                if (wasSelected) state_.selectedNodeId = state_.nodes.empty() ? "" : state_.nodes.front().id;
                persistState();
                updateTrayTooltip();
                InvalidateRect(hwnd_, nullptr, FALSE);
                if ((wasSelected || affectedChain) && isConnected_) {
                    if (state_.selectedNodeId.empty() && state_.settings.routingMode != GlobalRoutingMode::Direct) {
                        disconnectSync();
                    } else {
                        startConnectAsync();
                    }
                }
            }
        }
    }
}

void MainWindow::onLButtonDblClk(int x, int y) {
    POINT pt{x, y};
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (PtInRect(&it->rect, pt)) {
            if (it->action == ACT_NODE_SELECT || it->action == ACT_NODE_DETAIL) {
                openNodeDetail(it->payload);
            }
            return;
        }
    }
}

void MainWindow::onRButtonUp(int x, int y) {
    POINT pt{x, y};
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (PtInRect(&it->rect, pt)) {
            if (it->action == ACT_NODE_SELECT || it->action == ACT_NODE_PING_SINGLE || it->action == ACT_NODE_DETAIL) {
                showNodeContextMenu(it->payload, x, y);
            }
            return;
        }
    }
}

void MainWindow::onLButtonDown(int x, int y) {
    POINT pt{x, y};
    HitRegion hit{};
    bool found = false;
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (PtInRect(&it->rect, pt)) {
            hit = *it;
            found = true;
            break;
        }
    }
    if (!found) return;

    switch (hit.action) {
    case ACT_TAB: {
        int next = std::atoi(hit.payload.c_str());
        if (next != currentTab_) {
            if (searchOpen_ && next != 0) closeSearch();
            currentTab_ = next;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        break;
    }
    case ACT_TOP_SEARCH: openSearch(); break;
    case ACT_TOP_SEARCH_CLOSE: closeSearch(); break;
    case ACT_TOP_CLIPBOARD: importClipboard(); break;
    case ACT_TOP_ADD: showAddMenu(hit.rect); break;
    case ACT_TOP_JSON: showConfigJsonPreview(); break;
    case ACT_TOP_RESET_RULES:
        state_.rules = RoutingRule::defaultPreset();
        persistState();
        showToast(L"已恢复默认分流预设");
        InvalidateRect(hwnd_, nullptr, FALSE);
        restartIfConnected();
        break;
    case ACT_TOP_ADD_RULE: showAddRuleDialog(); break;
    case ACT_TOP_COPY_LOGS: {
        if (!logs_.empty()) {
            std::string all;
            for (const auto& l : logs_) { all += l; all += "\r\n"; }
            WinSys::copyTextToClipboard(hwnd_, utf8ToWide(all));
            showToast(L"已复制全部日志");
        }
        break;
    }
    case ACT_TOP_CLEAR_LOGS:
        logs_.clear();
        logScroll_ = 0;
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;

    case ACT_TOGGLE_CONNECT: toggleConnection(); break;
    case ACT_PICK_ROUTING: showRoutingMenu(hit.rect); break;
    case ACT_TOGGLE_TUN: setTunMode(!state_.settings.tunMode); break;
    case ACT_TEST_ALL: testAllNodesAsync(); break;
    case ACT_SORT_LATENCY: sortNodesByLatency(); break;
    case ACT_TEST_REAL_DELAY: testRealDelayAsync(); break;
    case ACT_COPY_PS_CMD:
        WinSys::copyTextToClipboard(hwnd_, WinSys::buildPowerShellProxyCommand(state_.settings.mixedPort));
        showToast(L"已复制 PowerShell 代理命令");
        break;
    case ACT_DISMISS_ERROR:
        lastError_.clear();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case ACT_CLEANUP_ADMIN: promptAdminRelaunch(false, true); break;

    case ACT_GROUP_TOGGLE:
        if (collapsedGroups_.count(hit.payload)) collapsedGroups_.erase(hit.payload);
        else collapsedGroups_.insert(hit.payload);
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case ACT_GROUP_REFRESH: refreshGroupAsync(hit.payload); break;
    case ACT_GROUP_DELETE: deleteSubscription(hit.payload); break;
    case ACT_NODE_SELECT: selectNode(hit.payload); break;
    case ACT_NODE_PING_SINGLE: testSingleNodeAsync(hit.payload); break;
    case ACT_NODE_DETAIL: openNodeDetail(hit.payload); break;
    case ACT_ADD_SAMPLES: addSampleNodes(); break;

    case ACT_TOGGLE_BYPASS_CN:
        state_.settings.bypassCn = !state_.settings.bypassCn;
        persistState();
        InvalidateRect(hwnd_, nullptr, FALSE);
        if (state_.settings.routingMode == GlobalRoutingMode::Config) restartIfConnected();
        break;
    case ACT_UPDATE_RULESETS: updateRuleSetsAsync(); break;
    case ACT_RULE_TOGGLE:
        for (auto& r : state_.rules) {
            if (r.id == hit.payload) { r.enabled = !r.enabled; break; }
        }
        persistState();
        InvalidateRect(hwnd_, nullptr, FALSE);
        restartIfConnected();
        break;
    case ACT_RULE_DELETE:
        state_.rules.erase(
            std::remove_if(state_.rules.begin(), state_.rules.end(),
                           [&](const RoutingRule& r) { return r.id == hit.payload; }),
            state_.rules.end()
        );
        persistState();
        InvalidateRect(hwnd_, nullptr, FALSE);
        restartIfConnected();
        break;

    case ACT_SET_MIXED_PORT: {
        std::wstring out;
        if (UiDialogs::showSingleInput(hwnd_, L"本地混合代理端口", L"请输入端口（1024 - 65535）：",
                                       std::to_wstring(state_.settings.mixedPort), out)) {
            int p = std::atoi(wideToUtf8(out).c_str());
            if (p < 1024 || p > 65535) {
                showToast(L"端口范围必须在 1024-65535");
            } else if (p == state_.settings.clashApiPort) {
                showToast(L"不能与 Clash API 端口相同");
            } else {
                state_.settings.mixedPort = p;
                persistState();
                InvalidateRect(hwnd_, nullptr, FALSE);
                restartIfConnected();
            }
        }
        break;
    }
    case ACT_SET_API_PORT: {
        std::wstring out;
        if (UiDialogs::showSingleInput(hwnd_, L"Clash API 端口", L"请输入端口（1024 - 65535）：",
                                       std::to_wstring(state_.settings.clashApiPort), out)) {
            int p = std::atoi(wideToUtf8(out).c_str());
            if (p < 1024 || p > 65535) {
                showToast(L"端口范围必须在 1024-65535");
            } else if (p == state_.settings.mixedPort) {
                showToast(L"不能与混合代理端口相同");
            } else {
                state_.settings.clashApiPort = p;
                persistState();
                InvalidateRect(hwnd_, nullptr, FALSE);
                restartIfConnected();
            }
        }
        break;
    }
    case ACT_SET_AUTO_SYSPROXY:
        state_.settings.autoSystemProxy = !state_.settings.autoSystemProxy;
        persistState();
        InvalidateRect(hwnd_, nullptr, FALSE);
        restartIfConnected();
        break;
    case ACT_SET_TUN_STACK: showTunStackMenu(hit.rect); break;
    case ACT_SET_TUN_STRICT:
        state_.settings.tunStrictRoute = !state_.settings.tunStrictRoute;
        persistState();
        InvalidateRect(hwnd_, nullptr, FALSE);
        if (state_.settings.tunMode) restartIfConnected();
        break;
    case ACT_SET_ADMIN_RELAUNCH: promptAdminRelaunch(true, false); break;
    case ACT_SET_MINIMIZE_TRAY:
        state_.settings.minimizeToTray = !state_.settings.minimizeToTray;
        persistState();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case ACT_SET_LAUNCH_STARTUP: {
        bool next = !state_.settings.launchAtStartup;
        if (WinSys::setLaunchAtStartup(next)) {
            state_.settings.launchAtStartup = next;
            persistState();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            showToast(L"更新开机自启失败");
        }
        break;
    }
    case ACT_SET_AUTO_CONNECT:
        state_.settings.autoConnectOnStartup = !state_.settings.autoConnectOnStartup;
        persistState();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case ACT_SET_CREATE_SHORTCUT: {
        std::wstring path, err;
        if (WinSys::createDesktopShortcut(path, err)) showToast(L"已创建桌面快捷方式 MHBOX.lnk");
        else showToast(err);
        break;
    }
    case ACT_SET_TEST_URL: {
        std::wstring out;
        if (UiDialogs::showSingleInput(hwnd_, L"真连接测试 URL", L"请输入 HTTP/HTTPS 测试地址：",
                                       utf8ToWide(state_.settings.testUrl), out)) {
            std::string u = trimAscii(wideToUtf8(out));
            if (!u.empty()) {
                state_.settings.testUrl = u;
                persistState();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        break;
    }
    case ACT_SET_THEME: showThemeMenu(hit.rect); break;
    case ACT_SET_VERBOSE_LOG:
        state_.settings.verboseLog = !state_.settings.verboseLog;
        persistState();
        InvalidateRect(hwnd_, nullptr, FALSE);
        restartIfConnected();
        break;
    case ACT_CHECK_UPDATE:
        if (hasUpdate_) promptAndInstallUpdate();
        else checkForUpdatesAsync(false);
        break;
    case ACT_PROMPT_UPDATE:
        promptAndInstallUpdate();
        break;
    case ACT_BUY_NODES: {
        INT_PTR rc = reinterpret_cast<INT_PTR>(ShellExecuteW(
            hwnd_, L"open", L"https://www.778proxy.com", nullptr, nullptr, SW_SHOWNORMAL
        ));
        if (rc <= 32) {
            showToast(L"无法打开浏览器，请访问 www.778proxy.com");
        }
        break;
    }
    }
}

void MainWindow::onPaint() {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd_, &ps);
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        EndPaint(hwnd_, &ps);
        return;
    }

    // 双缓冲离屏绘制，杜绝一切闪烁
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    HBRUSH bgBr = CreateSolidBrush(colors_.bg);
    FillRect(mem, &rc, bgBr);
    DeleteObject(bgBr);

    hits_.clear();
    fonts_.ensure(dpi_);

    int topH = dpiScale(kTopBarPx, dpi_);
    int navH = dpiScale(kNavBarPx, dpi_);
    int contentH = std::max(0, h - topH - navH);
    RECT clipArea{0, topH, w, h - navH};

    if (currentTab_ == 2) {
        paintDataTab(mem, w, topH, contentH);
    } else {
        SaveDC(mem);
        IntersectClipRect(mem, clipArea.left, clipArea.top, clipArea.right, clipArea.bottom);
        int totalH = 0;
        if (currentTab_ == 0) totalH = paintHomeTab(mem, w, topH - scrollY_[0], clipArea);
        else if (currentTab_ == 1) totalH = paintConfigTab(mem, w, topH - scrollY_[1], clipArea);
        else if (currentTab_ == 3) totalH = paintSettingsTab(mem, w, topH - scrollY_[3], clipArea);
        RestoreDC(mem, -1);

        int ms = std::max(0, totalH - contentH);
        maxScroll_[currentTab_] = ms;
        if (scrollY_[currentTab_] > ms) scrollY_[currentTab_] = ms;

        // 极细滚动条
        if (ms > 0 && contentH > 40) {
            int barW = dpiScale(3, dpi_);
            int trackH = contentH - dpiScale(8, dpi_);
            int thumbH = std::max(dpiScale(28, dpi_), static_cast<int>(static_cast<double>(trackH) * contentH / totalH));
            int thumbY = topH + dpiScale(4, dpi_) + static_cast<int>((trackH - thumbH) * (static_cast<double>(scrollY_[currentTab_]) / ms));
            RECT thumb{w - barW - dpiScale(2, dpi_), thumbY, w - dpiScale(2, dpi_), thumbY + thumbH};
            fillRoundRect(mem, thumb, 2, blendColor(colors_.bg, colors_.textMuted, 110));
        }
    }

    paintTopBar(mem, w, topH);
    paintBottomNav(mem, w, h, navH);

    // 底部浮动轻提示 Toast
    if (!toastText_.empty() && GetTickCount() < toastUntil_) {
        int tw = std::min(w - dpiScale(48, dpi_), dpiScale(260, dpi_));
        int th = dpiScale(34, dpi_);
        RECT tr{(w - tw) / 2, h - navH - th - dpiScale(12, dpi_), (w + tw) / 2, h - navH - dpiScale(12, dpi_)};
        fillRoundRect(mem, tr, th / 2, isDark_ ? RGB(58, 58, 62) : RGB(44, 44, 46));
        drawTextRect(mem, toastText_, tr, RGB(255, 255, 255), fonts_.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd_, &ps);
}

void MainWindow::paintTopBar(HDC hdc, int w, int topH) {
    RECT bg{0, 0, w, topH};
    HBRUSH br = CreateSolidBrush(colors_.topNavBg);
    FillRect(hdc, &bg, br);
    DeleteObject(br);
    drawHLine(hdc, 0, w, topH - 1, colors_.divider);

    int left = 0, cw = 0;
    calcContentBounds(w, currentTab_ == 2 ? 960 : 780, left, cw);

    auto drawVecBtn = [&](int rightX, VecIcon icon, COLORREF color, int action) -> int {
        int bw = dpiScale(32, dpi_);
        int bh = dpiScale(32, dpi_);
        RECT r{rightX - bw, (topH - bh) / 2, rightX, (topH + bh) / 2};
        int ip = dpiScale(6, dpi_);
        drawVectorIcon(hdc, {r.left + ip, r.top + ip, r.right - ip, r.bottom - ip}, icon, color, 1.85f);
        addHit(r, action);
        return r.left - dpiScale(4, dpi_);
    };

    int rx = left + cw;
    if (currentTab_ == 0) {
        if (searchOpen_) {
            RECT box{left, dpiScale(9, dpi_), left + cw - dpiScale(40, dpi_), topH - dpiScale(9, dpi_)};
            fillRoundRect(hdc, box, dpiScale(10, dpi_), colors_.cardSub, colors_.divider);
            rx = drawVecBtn(rx, VecIcon::Close, colors_.primary, ACT_TOP_SEARCH_CLOSE);
        } else {
            int logoSz = dpiScale(26, dpi_);
            RECT logo{left + dpiScale(2, dpi_), (topH - logoSz) / 2, left + dpiScale(2, dpi_) + logoSz, (topH + logoSz) / 2};
            drawIconBadge(hdc, logo, colors_.primary, VecIcon::Rocket);
            drawTextRect(hdc, L"MHBOX", {logo.right + dpiScale(8, dpi_), 0, left + cw / 2, topH}, colors_.text, fonts_.title);
            rx = drawVecBtn(rx, VecIcon::PlusCircle, colors_.primary, ACT_TOP_ADD);
            rx = drawVecBtn(rx, VecIcon::Clipboard, colors_.primary, ACT_TOP_CLIPBOARD);
            if (!state_.nodes.empty()) {
                rx = drawVecBtn(rx, VecIcon::Search, colors_.primary, ACT_TOP_SEARCH);
            }
            // 顶部「购买节点」胶囊按钮
            {
                int bw = dpiScale(78, dpi_);
                int bh = dpiScale(28, dpi_);
                RECT buyRc{rx - bw - dpiScale(2, dpi_), (topH - bh) / 2, rx - dpiScale(2, dpi_), (topH + bh) / 2};
                fillRoundRect(hdc, buyRc, bh / 2, colors_.primarySoft, blendColor(colors_.primarySoft, colors_.primary, 90));
                drawTextRect(hdc, L"购买节点", buyRc, colors_.primary, fonts_.smallFont,
                             DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                addHit(buyRc, ACT_BUY_NODES);
            }
        }
    } else if (currentTab_ == 1) {
        drawTextRect(hdc, L"配置", {left + dpiScale(2, dpi_), 0, left + cw / 2, topH}, colors_.text, fonts_.title);
        rx = drawVecBtn(rx, VecIcon::PlusCircle, colors_.primary, ACT_TOP_ADD_RULE);
        rx = drawVecBtn(rx, VecIcon::Refresh, colors_.primary, ACT_TOP_RESET_RULES);
        rx = drawVecBtn(rx, VecIcon::Code, colors_.primary, ACT_TOP_JSON);
    } else if (currentTab_ == 2) {
        drawTextRect(hdc, L"数据", {left + dpiScale(2, dpi_), 0, left + cw / 2, topH}, colors_.text, fonts_.title);
        rx = drawVecBtn(rx, VecIcon::Trash, colors_.red, ACT_TOP_CLEAR_LOGS);
        rx = drawVecBtn(rx, VecIcon::Copy, colors_.primary, ACT_TOP_COPY_LOGS);
    } else {
        drawTextRect(hdc, L"设置", {left + dpiScale(2, dpi_), 0, left + cw / 2, topH}, colors_.text, fonts_.title);
    }
}

void MainWindow::paintBottomNav(HDC hdc, int w, int h, int navH) {
    int y0 = h - navH;
    RECT bg{0, y0, w, h};
    HBRUSH br = CreateSolidBrush(colors_.navBg);
    FillRect(hdc, &bg, br);
    DeleteObject(br);
    drawHLine(hdc, 0, w, y0, colors_.divider);

    int navLeft = 0, navW = w;
    calcContentBounds(w, 780, navLeft, navW);
    const wchar_t* labels[4] = {L"首页", L"配置", L"数据", L"设置"};
    const VecIcon icons[4] = {VecIcon::Home, VecIcon::Doc, VecIcon::Chart, VecIcon::Gear};
    int colW = navW / 4;
    for (int i = 0; i < 4; ++i) {
        bool active = (currentTab_ == i);
        RECT cell{navLeft + i * colW, y0, (i == 3 ? navLeft + navW : navLeft + (i + 1) * colW), h};
        int cx = (cell.left + cell.right) / 2;
        if (active) {
            int pw = std::min(colW - dpiScale(18, dpi_), dpiScale(52, dpi_));
            int ph = dpiScale(26, dpi_);
            RECT pill{cx - pw / 2, y0 + dpiScale(6, dpi_), cx + pw / 2, y0 + dpiScale(6, dpi_) + ph};
            fillRoundRect(hdc, pill, ph / 2, colors_.primarySoft);
        }
        int isz = dpiScale(20, dpi_);
        RECT ir{cx - isz / 2, y0 + dpiScale(9, dpi_), cx + isz / 2, y0 + dpiScale(9, dpi_) + isz};
        drawVectorIcon(hdc, ir, icons[i], active ? colors_.primary : colors_.textMuted, active ? 1.95f : 1.6f);
        RECT lr{cell.left, y0 + dpiScale(34, dpi_), cell.right, h - dpiScale(4, dpi_)};
        drawTextRect(hdc, labels[i], lr, active ? colors_.primary : colors_.textMuted, fonts_.nav, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        addHit(cell, ACT_TAB, std::to_string(i));
    }
}

int MainWindow::paintHomeTab(HDC hdc, int w, int yStart, const RECT& clip) {
    int pad = 0, cw = 0;
    calcContentBounds(w, 780, pad, cw);
    int r = dpiScale(kCardRadiusPx, dpi_);
    int y = yStart + dpiScale(10, dpi_);

    // 0. 发现新版本更新提示条
    if (hasUpdate_) {
        int uh = dpiScale(40, dpi_);
        RECT ur{pad, y, pad + cw, y + uh};
        fillRoundRect(hdc, ur, dpiScale(11, dpi_), colors_.primarySoft, colors_.primary);
        int isz = dpiScale(18, dpi_);
        drawVectorIcon(hdc, {pad + dpiScale(12, dpi_), y + (uh - isz) / 2, pad + dpiScale(12, dpi_) + isz, y + (uh + isz) / 2},
                       VecIcon::Update, colors_.primary, 1.85f);
        std::wstring uText = isDownloadingUpdate_
            ? (L"正在下载更新 v" + utf8ToWide(updateInfo_.version) + L" (" + std::to_wstring(updateProgressPct_) + L"%)...")
            : (L"发现新版本 v" + utf8ToWide(updateInfo_.version) + L" · 点击立即更新");
        drawTextRect(hdc, uText, {pad + dpiScale(36, dpi_), y, pad + cw - dpiScale(12, dpi_), y + uh},
                     colors_.primary, fonts_.bodyBold, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (!isDownloadingUpdate_) addScrollHit(ur, clip, ACT_PROMPT_UPDATE);
        y += uh + dpiScale(10, dpi_);
    }

    // 1. 顶部控制卡片（Shadowrocket 风格圆角彩色图标块）
    int connRowH = dpiScale(64, dpi_);
    int rateStripH = isConnected_ ? dpiScale(40, dpi_) : 0;
    int routeRowH = dpiScale(48, dpi_);
    int tunRowH = dpiScale(56, dpi_);
    int pingRowH = dpiScale(48, dpi_);
    int ctrlH = connRowH + rateStripH + routeRowH + tunRowH + pingRowH;
    RECT ctrlCard{pad, y, pad + cw, y + ctrlH};
    fillRoundRect(hdc, ctrlCard, r, colors_.card);

    int badgeSz = dpiScale(28, dpi_);
    int badgeX = pad + dpiScale(14, dpi_);
    int textX = badgeX + badgeSz + dpiScale(12, dpi_);

    // 连接状态行
    const ProxyNode* sel = selectedNode();
    RECT connIcon{badgeX, y + (connRowH - dpiScale(34, dpi_)) / 2, badgeX + dpiScale(34, dpi_), y + (connRowH + dpiScale(34, dpi_)) / 2};
    drawIconBadge(hdc, connIcon, isConnected_ ? colors_.green : colors_.primary, VecIcon::Rocket);
    int cTextX = connIcon.right + dpiScale(12, dpi_);

    std::wstring statusTxt = isBusy_ ? (isConnected_ ? L"正在断开..." : L"正在连接...")
                                     : (isConnected_ ? L"已连接" : L"未连接");
    RECT stRc{cTextX, y + dpiScale(12, dpi_), pad + cw - dpiScale(72, dpi_), y + dpiScale(34, dpi_)};
    drawTextRect(hdc, statusTxt, stRc, colors_.text, fonts_.bodyBold);

    if (isConnected_ && state_.settings.tunMode) {
        RECT tbadge{cTextX + dpiScale(54, dpi_), y + dpiScale(15, dpi_), cTextX + dpiScale(88, dpi_), y + dpiScale(31, dpi_)};
        fillRoundRect(hdc, tbadge, dpiScale(4, dpi_), blendColor(colors_.card, colors_.purple, 38));
        drawTextRect(hdc, L"TUN", tbadge, colors_.purple, fonts_.badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    std::wstring subTxt = (state_.settings.routingMode == GlobalRoutingMode::Direct)
        ? L"直连模式（不经过节点）"
        : (sel ? formatNodeChainLabel(*sel) : L"尚未选择节点");
    RECT subRc{cTextX, y + dpiScale(34, dpi_), pad + cw - dpiScale(72, dpi_), y + dpiScale(52, dpi_)};
    drawTextRect(hdc, subTxt, subRc, colors_.textMuted, fonts_.smallFont);

    RECT swConn{pad + cw - dpiScale(60, dpi_), y + (connRowH - dpiScale(26, dpi_)) / 2,
                pad + cw - dpiScale(12, dpi_), y + (connRowH + dpiScale(26, dpi_)) / 2};
    drawIosSwitch(hdc, swConn, isConnected_, colors_.green, colors_.switchOff);
    addScrollHit(swConn, clip, ACT_TOGGLE_CONNECT);
    y += connRowH;

    // 连接后实时速率与真连接测试条
    if (isConnected_) {
        RECT strip{pad + dpiScale(12, dpi_), y, pad + cw - dpiScale(12, dpi_), y + dpiScale(32, dpi_)};
        fillRoundRect(hdc, strip, dpiScale(9, dpi_), colors_.cardSub);
        std::wstring rateStr = L"↑ " + NetTools::formatBytes(traffic_.upBytesPerSec) + L"/s    ↓ " +
                               NetTools::formatBytes(traffic_.downBytesPerSec) + L"/s";
        RECT rr{strip.left + dpiScale(10, dpi_), strip.top, strip.right - dpiScale(116, dpi_), strip.bottom};
        drawTextRect(hdc, rateStr, rr, colors_.text, fonts_.smallFont);

        RECT cmdRc{strip.right - dpiScale(112, dpi_), strip.top + dpiScale(5, dpi_), strip.right - dpiScale(88, dpi_), strip.bottom - dpiScale(5, dpi_)};
        drawVectorIcon(hdc, cmdRc, VecIcon::Terminal, colors_.primary, 1.75f);
        addScrollHit({strip.right - dpiScale(114, dpi_), strip.top, strip.right - dpiScale(84, dpi_), strip.bottom}, clip, ACT_COPY_PS_CMD);

        std::wstring delayTxt = isTestingRealDelay_ ? L"测速中..."
            : (!hasRealDelay_ ? L"真连接测试" : (realDelayMs_ < 0 ? L"超时" : (std::to_wstring(realDelayMs_) + L" ms")));
        COLORREF dc = (!hasRealDelay_ || isTestingRealDelay_) ? colors_.primary : latencyColor(realDelayMs_, colors_);
        RECT dr{strip.right - dpiScale(84, dpi_), strip.top, strip.right - dpiScale(10, dpi_), strip.bottom};
        drawTextRect(hdc, delayTxt, dr, dc, fonts_.smallFont, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        addScrollHit(dr, clip, ACT_TEST_REAL_DELAY);
        y += rateStripH;
    }

    // 全局路由行（仅点击右侧圆角下拉胶囊触发）
    drawHLine(hdc, textX, pad + cw, y, colors_.divider);
    drawIconBadge(hdc, {badgeX, y + (routeRowH - badgeSz) / 2, badgeX + badgeSz, y + (routeRowH + badgeSz) / 2},
                  colors_.primary, VecIcon::Route);
    drawTextRect(hdc, L"全局路由", {textX, y, pad + cw / 2 + dpiScale(20, dpi_), y + routeRowH}, colors_.text, fonts_.body);
    std::wstring rLabel = routingModeLabel(state_.settings.routingMode);
    int rpH = dpiScale(28, dpi_);
    int rpW = dpiScale(84, dpi_);
    RECT routePill{pad + cw - dpiScale(14, dpi_) - rpW, y + (routeRowH - rpH) / 2,
                   pad + cw - dpiScale(14, dpi_), y + (routeRowH + rpH) / 2};
    fillRoundRect(hdc, routePill, dpiScale(8, dpi_), colors_.cardSub, colors_.divider);
    drawTextRect(hdc, rLabel, {routePill.left + dpiScale(12, dpi_), routePill.top, routePill.right - dpiScale(24, dpi_), routePill.bottom},
                 colors_.primary, fonts_.smallFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawVectorIcon(hdc, {routePill.right - dpiScale(20, dpi_), routePill.top + dpiScale(7, dpi_),
                         routePill.right - dpiScale(6, dpi_), routePill.bottom - dpiScale(7, dpi_)},
                   VecIcon::ChevronDown, colors_.textMuted, 1.9f);
    addScrollHit(routePill, clip, ACT_PICK_ROUTING);
    y += routeRowH;

    // 虚拟网卡 (TUN) 行
    drawHLine(hdc, textX, pad + cw, y, colors_.divider);
    drawIconBadge(hdc, {badgeX, y + (tunRowH - badgeSz) / 2, badgeX + badgeSz, y + (tunRowH + badgeSz) / 2},
                  colors_.purple, VecIcon::Shield);
    drawTextRect(hdc, L"虚拟网卡 (TUN)", {textX, y + dpiScale(8, dpi_), pad + cw - dpiScale(66, dpi_), y + dpiScale(30, dpi_)}, colors_.text, fonts_.body);
    std::wstring tunSub = state_.settings.tunMode
        ? (L"已启用 · 按「" + routingModeLabel(state_.settings.routingMode) + L"」接管全局")
        : (isAdmin_ ? L"接管全部应用流量，搭配全局路由" : L"开启需要管理员权限");
    drawTextRect(hdc, tunSub, {textX, y + dpiScale(30, dpi_), pad + cw - dpiScale(66, dpi_), y + dpiScale(48, dpi_)}, colors_.textMuted, fonts_.smallFont);
    RECT swTun{pad + cw - dpiScale(56, dpi_), y + (tunRowH - dpiScale(24, dpi_)) / 2,
               pad + cw - dpiScale(12, dpi_), y + (tunRowH + dpiScale(24, dpi_)) / 2};
    drawIosSwitch(hdc, swTun, state_.settings.tunMode, colors_.purple, colors_.switchOff);
    addScrollHit(swTun, clip, ACT_TOGGLE_TUN);
    y += tunRowH;

    // 连通性测试行
    drawHLine(hdc, textX, pad + cw, y, colors_.divider);
    drawIconBadge(hdc, {badgeX, y + (pingRowH - badgeSz) / 2, badgeX + badgeSz, y + (pingRowH + badgeSz) / 2},
                  colors_.green, VecIcon::Speed);
    RECT pingRc{pad, y, pad + cw - dpiScale(52, dpi_), y + pingRowH};
    drawTextRect(hdc, isTestingAll_ ? L"连通性测试（测速中...）" : L"连通性测试",
                 {textX, y, pad + cw - dpiScale(56, dpi_), y + pingRowH}, colors_.text, fonts_.body);
    addScrollHit(pingRc, clip, ACT_TEST_ALL);
    if (state_.nodes.size() > 1) {
        RECT sortRc{pad + cw - dpiScale(50, dpi_), y + (pingRowH - dpiScale(20, dpi_)) / 2,
                    pad + cw - dpiScale(30, dpi_), y + (pingRowH + dpiScale(20, dpi_)) / 2};
        drawVectorIcon(hdc, sortRc, VecIcon::Sort, colors_.primary, 1.8f);
        addScrollHit({pad + cw - dpiScale(54, dpi_), y, pad + cw - dpiScale(26, dpi_), y + pingRowH}, clip, ACT_SORT_LATENCY);
    }
    drawVectorIcon(hdc, {pad + cw - dpiScale(26, dpi_), y + (pingRowH - dpiScale(14, dpi_)) / 2,
                         pad + cw - dpiScale(12, dpi_), y + (pingRowH + dpiScale(14, dpi_)) / 2},
                   VecIcon::ChevronRight, colors_.textMuted, 1.8f);
    y += pingRowH + dpiScale(12, dpi_);

    // 2. 错误横幅
    if (!lastError_.empty()) {
        int eh = core_.hasResidualOrphan() ? dpiScale(68, dpi_) : dpiScale(48, dpi_);
        RECT errRc{pad, y, pad + cw, y + eh};
        fillRoundRect(hdc, errRc, dpiScale(11, dpi_), colors_.redBg, colors_.redBorder);
        drawVectorIcon(hdc, {pad + dpiScale(10, dpi_), y + dpiScale(12, dpi_), pad + dpiScale(26, dpi_), y + dpiScale(28, dpi_)},
                       VecIcon::Warning, colors_.red, 1.8f);
        drawTextRect(hdc, utf8ToWide(lastError_),
                     {pad + dpiScale(32, dpi_), y + dpiScale(8, dpi_), pad + cw - dpiScale(34, dpi_), y + dpiScale(44, dpi_)},
                     colors_.red, fonts_.smallFont, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL);
        RECT closeRc{pad + cw - dpiScale(28, dpi_), y + dpiScale(10, dpi_), pad + cw - dpiScale(12, dpi_), y + dpiScale(26, dpi_)};
        drawVectorIcon(hdc, closeRc, VecIcon::Close, colors_.red, 1.7f);
        addScrollHit({pad + cw - dpiScale(32, dpi_), y + dpiScale(4, dpi_), pad + cw - dpiScale(4, dpi_), y + dpiScale(32, dpi_)}, clip, ACT_DISMISS_ERROR);
        if (core_.hasResidualOrphan()) {
            RECT admRc{pad + dpiScale(32, dpi_), y + dpiScale(44, dpi_), pad + cw - dpiScale(16, dpi_), y + eh - dpiScale(4, dpi_)};
            drawTextRect(hdc, L"以管理员身份重启并清理残留 →", admRc, colors_.primary, fonts_.smallFont);
            addScrollHit(admRc, clip, ACT_CLEANUP_ADMIN);
        }
        y += eh + dpiScale(12, dpi_);
    }

    // 3. 节点列表（按分组 + 搜索过滤 + 单节点点击测速 + 链式徽章）
    std::wstring qLower = searchQuery_;
    for (wchar_t& c : qLower) c = towlower(c);

    std::vector<std::string> groupOrder;
    std::map<std::string, std::vector<const ProxyNode*>> grouped;
    for (const auto& n : state_.nodes) {
        if (!qLower.empty()) {
            std::wstring hay = utf8ToWide(n.name + " " + n.server + " " + protocolToName(n.protocol));
            for (wchar_t& c : hay) c = towlower(c);
            if (hay.find(qLower) == std::wstring::npos) continue;
        }
        if (grouped.find(n.group) == grouped.end()) groupOrder.push_back(n.group);
        grouped[n.group].push_back(&n);
    }

    if (state_.nodes.empty()) {
        int empH = dpiScale(184, dpi_);
        RECT emp{pad, y, pad + cw, y + empH};
        fillRoundRect(hdc, emp, r, colors_.card);
        int midX = pad + cw / 2;
        drawIconBadge(hdc, {midX - dpiScale(22, dpi_), y + dpiScale(20, dpi_), midX + dpiScale(22, dpi_), y + dpiScale(64, dpi_)},
                      colors_.primarySoft, VecIcon::Rocket, colors_.primary);
        drawTextRect(hdc, L"还没有可用节点", {pad, y + dpiScale(72, dpi_), pad + cw, y + dpiScale(96, dpi_)},
                     colors_.text, fonts_.bodyBold, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        drawTextRect(hdc, L"支持 VLESS / VMess / Trojan / SS / Hysteria2 链接及订阅",
                     {pad + dpiScale(16, dpi_), y + dpiScale(98, dpi_), pad + cw - dpiScale(16, dpi_), y + dpiScale(118, dpi_)},
                     colors_.textMuted, fonts_.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        int bw = dpiScale(116, dpi_);
        int bh = dpiScale(34, dpi_);
        RECT b1{midX - bw - dpiScale(6, dpi_), y + dpiScale(130, dpi_), midX - dpiScale(6, dpi_), y + dpiScale(130, dpi_) + bh};
        fillRoundRect(hdc, b1, bh / 2, colors_.primary);
        drawTextRect(hdc, L"剪贴板导入", b1, RGB(255, 255, 255), fonts_.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        addScrollHit(b1, clip, ACT_TOP_CLIPBOARD);

        RECT b2{midX + dpiScale(6, dpi_), y + dpiScale(130, dpi_), midX + dpiScale(6, dpi_) + bw, y + dpiScale(130, dpi_) + bh};
        fillRoundRect(hdc, b2, bh / 2, colors_.card, colors_.primary);
        drawTextRect(hdc, L"添加示例节点", b2, colors_.primary, fonts_.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        addScrollHit(b2, clip, ACT_ADD_SAMPLES);
        y += empH + dpiScale(14, dpi_);
    } else if (groupOrder.empty()) {
        RECT emp{pad, y, pad + cw, y + dpiScale(64, dpi_)};
        fillRoundRect(hdc, emp, r, colors_.card);
        drawTextRect(hdc, L"没有匹配的节点", emp, colors_.textMuted, fonts_.body, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        y += dpiScale(78, dpi_);
    } else {
        std::set<std::string> subNames;
        for (const auto& s : state_.subscriptions) subNames.insert(s.name);
        const ProxyNode* activeSel = selectedNode();

        for (const auto& gName : groupOrder) {
            const auto& list = grouped[gName];
            bool collapsed = collapsedGroups_.count(gName) > 0;
            bool isSub = subNames.count(gName) > 0;
            bool refreshing = refreshingGroups_.count(gName) > 0;

            int gh = dpiScale(26, dpi_);
            drawVectorIcon(hdc, {pad + dpiScale(2, dpi_), y + dpiScale(6, dpi_), pad + dpiScale(16, dpi_), y + dpiScale(20, dpi_)},
                           collapsed ? VecIcon::ChevronRight : VecIcon::ChevronDown, colors_.textMuted, 1.8f);
            std::wstring gTitle = utf8ToWide(gName) + L" (" + std::to_wstring(list.size()) + L")";
            RECT gRc{pad + dpiScale(18, dpi_), y, pad + cw - dpiScale(68, dpi_), y + gh};
            drawTextRect(hdc, gTitle, gRc, colors_.textMuted, fonts_.section);
            addScrollHit({pad, y, pad + cw - dpiScale(68, dpi_), y + gh}, clip, ACT_GROUP_TOGGLE, gName);

            if (isSub) {
                RECT rfRc{pad + cw - dpiScale(52, dpi_), y + dpiScale(5, dpi_), pad + cw - dpiScale(36, dpi_), y + dpiScale(21, dpi_)};
                drawVectorIcon(hdc, rfRc, VecIcon::Refresh, refreshing ? colors_.textMuted : colors_.primary, 1.8f);
                if (!refreshing) addScrollHit({pad + cw - dpiScale(58, dpi_), y, pad + cw - dpiScale(30, dpi_), y + gh}, clip, ACT_GROUP_REFRESH, gName);
                RECT dlRc{pad + cw - dpiScale(24, dpi_), y + dpiScale(5, dpi_), pad + cw - dpiScale(8, dpi_), y + dpiScale(21, dpi_)};
                drawVectorIcon(hdc, dlRc, VecIcon::Trash, colors_.red, 1.75f);
                addScrollHit({pad + cw - dpiScale(28, dpi_), y, pad + cw, y + gh}, clip, ACT_GROUP_DELETE, gName);
            }
            y += gh + dpiScale(4, dpi_);

            if (!collapsed) {
                int totalCardH = 0;
                for (const auto* n : list) {
                    const ProxyNode* detourNode = findNodeById(n->detourNodeId);
                    totalCardH += dpiScale(detourNode ? 70 : 56, dpi_);
                }
                fillRoundRect(hdc, {pad, y, pad + cw, y + totalCardH}, r, colors_.card);

                int curY = y;
                for (size_t i = 0; i < list.size(); ++i) {
                    const ProxyNode* node = list[i];
                    const ProxyNode* detourNode = findNodeById(node->detourNodeId);
                    int rowH = dpiScale(detourNode ? 70 : 56, dpi_);
                    bool isSel = (activeSel && activeSel->id == node->id);
                    bool isPinging = testingNodeIds_.count(node->id) > 0;
                    if (i > 0) drawHLine(hdc, pad + dpiScale(34, dpi_), pad + cw, curY, colors_.divider);

                    if (isSel) {
                        fillCircle(hdc, pad + dpiScale(16, dpi_), curY + rowH / 2, dpiScale(4, dpi_), colors_.primary);
                    }

                    // 右侧预留：info 按钮 34px + 可点击延迟热区 58px
                    int infoW = dpiScale(34, dpi_);
                    int latW = dpiScale(56, dpi_);
                    int textRight = pad + cw - infoW - latW - dpiScale(4, dpi_);

                    RECT nameRc{pad + dpiScale(30, dpi_), curY + dpiScale(9, dpi_), textRight, curY + dpiScale(29, dpi_)};
                    drawTextRect(hdc, utf8ToWide(node->name), nameRc, colors_.text, isSel ? fonts_.bodyBold : fonts_.body);

                    COLORREF bc = protocolBadgeColor(node->protocol);
                    std::wstring bl = protocolShortLabel(node->protocol);
                    int bw = dpiScale(static_cast<int>(bl.size()) * 7 + 10, dpi_);
                    RECT badgeRc{pad + dpiScale(30, dpi_), curY + dpiScale(31, dpi_),
                                 pad + dpiScale(30, dpi_) + bw, curY + dpiScale(46, dpi_)};
                    fillRoundRect(hdc, badgeRc, dpiScale(4, dpi_), blendColor(colors_.card, bc, 36));
                    drawTextRect(hdc, bl, badgeRc, bc, fonts_.badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                    RECT hostRc{badgeRc.right + dpiScale(6, dpi_), curY + dpiScale(30, dpi_), textRight, curY + dpiScale(46, dpi_)};
                    drawTextRect(hdc, utf8ToWide(node->server + ":" + std::to_string(node->port)),
                                 hostRc, colors_.textMuted, fonts_.smallFont);

                    if (detourNode) {
                        RECT chainRc{pad + dpiScale(30, dpi_), curY + dpiScale(49, dpi_), textRight, curY + dpiScale(64, dpi_)};
                        std::wstring cText = L"经由: " + utf8ToWide(detourNode->name);
                        int estW = std::min(static_cast<int>(textRight - chainRc.left),
                                            dpiScale(static_cast<int>(cText.size()) * 9 + 24, dpi_));
                        RECT pill{chainRc.left, chainRc.top, chainRc.left + estW, chainRc.bottom};
                        fillRoundRect(hdc, pill, dpiScale(4, dpi_), blendColor(colors_.card, colors_.purple, 32));
                        drawVectorIcon(hdc, {pill.left + dpiScale(4, dpi_), pill.top + dpiScale(2, dpi_),
                                             pill.left + dpiScale(15, dpi_), pill.bottom - dpiScale(2, dpi_)},
                                       VecIcon::Chain, colors_.purple, 1.5f);
                        drawTextRect(hdc, cText, {pill.left + dpiScale(17, dpi_), pill.top, pill.right - dpiScale(4, dpi_), pill.bottom},
                                     colors_.purple, fonts_.badge);
                    }

                    // 节点主体点击热区（选中节点）
                    RECT selHit{pad, curY, textRight, curY + rowH};
                    addScrollHit(selHit, clip, ACT_NODE_SELECT, node->id);

                    // 独立可点击延迟热区（点击单节点刷新延迟，不切换节点）
                    RECT latHit{textRight, curY + dpiScale(10, dpi_), pad + cw - infoW, curY + rowH - dpiScale(10, dpi_)};
                    if (isPinging) {
                        drawTextRect(hdc, L"测速中", latHit, colors_.primary, fonts_.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    } else if (node->latencyMs.has_value()) {
                        int ms = *node->latencyMs;
                        std::wstring lt = (ms < 0) ? L"超时" : (std::to_wstring(ms) + L"ms");
                        drawTextRect(hdc, lt, latHit, latencyColor(ms, colors_), fonts_.smallFont, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                    } else {
                        drawTextRect(hdc, L"测速", latHit, colors_.textMuted, fonts_.smallFont, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                    }
                    if (!isPinging) addScrollHit(latHit, clip, ACT_NODE_PING_SINGLE, node->id);

                    // 右侧经典蓝色空心圆 ⓘ 按钮
                    int isz = dpiScale(19, dpi_);
                    RECT infoIcon{pad + cw - infoW + (infoW - isz) / 2 - dpiScale(2, dpi_), curY + (rowH - isz) / 2,
                                  pad + cw - infoW + (infoW + isz) / 2 - dpiScale(2, dpi_), curY + (rowH + isz) / 2};
                    drawVectorIcon(hdc, infoIcon, VecIcon::Info, colors_.primary, 1.75f);
                    addScrollHit({pad + cw - infoW, curY, pad + cw, curY + rowH}, clip, ACT_NODE_DETAIL, node->id);

                    curY += rowH;
                }
                y += totalCardH;
            }
            y += dpiScale(12, dpi_);
        }
    }

    return y - yStart + dpiScale(12, dpi_);
}

int MainWindow::paintConfigTab(HDC hdc, int w, int yStart, const RECT& clip) {
    int pad = 0, cw = 0;
    calcContentBounds(w, 780, pad, cw);
    int r = dpiScale(kCardRadiusPx, dpi_);
    int y = yStart + dpiScale(4, dpi_);

    // 国内分流卡片
    int cardH = dpiScale(116, dpi_);
    fillRoundRect(hdc, {pad, y, pad + cw, y + cardH}, r, colors_.card);
    drawIconBadge(hdc, {pad + dpiScale(14, dpi_), y + dpiScale(16, dpi_), pad + dpiScale(44, dpi_), y + dpiScale(46, dpi_)},
                  colors_.green, VecIcon::Globe);
    drawTextRect(hdc, L"绕过局域网及中国大陆",
                 {pad + dpiScale(56, dpi_), y + dpiScale(10, dpi_), pad + cw - dpiScale(66, dpi_), y + dpiScale(32, dpi_)},
                 colors_.text, fonts_.bodyBold);
    drawTextRect(hdc, L"在「配置」模式下直连国内网站和 IP，并使用阿里 DNS",
                 {pad + dpiScale(56, dpi_), y + dpiScale(32, dpi_), pad + cw - dpiScale(66, dpi_), y + dpiScale(52, dpi_)},
                 colors_.textMuted, fonts_.smallFont);
    RECT swBypass{pad + cw - dpiScale(56, dpi_), y + dpiScale(18, dpi_), pad + cw - dpiScale(12, dpi_), y + dpiScale(42, dpi_)};
    drawIosSwitch(hdc, swBypass, state_.settings.bypassCn, colors_.green, colors_.switchOff);
    addScrollHit(swBypass, clip, ACT_TOGGLE_BYPASS_CN);

    drawHLine(hdc, pad + dpiScale(16, dpi_), pad + cw, y + dpiScale(62, dpi_), colors_.divider);
    std::wstring dateStr = ruleSetDate_.empty() ? L"内置版本" : utf8ToWide(ruleSetDate_);
    std::wstring rsTitle = ruleSetPaths_.isReady()
        ? L"● 中国大陆规则集就绪"
        : L"● 规则集缺失，请点击右侧更新";
    std::wstring rsSub = L"geosite-cn · geoip-cn · " + dateStr;
    drawTextRect(hdc, rsTitle,
                 {pad + dpiScale(16, dpi_), y + dpiScale(69, dpi_), pad + cw - dpiScale(96, dpi_), y + dpiScale(89, dpi_)},
                 ruleSetPaths_.isReady() ? colors_.green : colors_.orange, fonts_.body);
    drawTextRect(hdc, rsSub,
                 {pad + dpiScale(16, dpi_), y + dpiScale(89, dpi_), pad + cw - dpiScale(96, dpi_), y + dpiScale(108, dpi_)},
                 colors_.textMuted, fonts_.smallFont);
    RECT updRc{pad + cw - dpiScale(92, dpi_), y + dpiScale(74, dpi_), pad + cw - dpiScale(10, dpi_), y + dpiScale(102, dpi_)};
    fillRoundRect(hdc, updRc, dpiScale(8, dpi_), blendColor(colors_.card, colors_.primary, 28));
    drawTextRect(hdc, isUpdatingRules_ ? L"更新中..." : L"更新规则集", updRc, colors_.primary, fonts_.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (!isUpdatingRules_) addScrollHit(updRc, clip, ACT_UPDATE_RULESETS);
    y += cardH + dpiScale(16, dpi_);

    drawTextRect(hdc, L"自定义规则（优先级高于内置国内分流）",
                 {pad + dpiScale(4, dpi_), y, pad + cw, y + dpiScale(22, dpi_)}, colors_.textMuted, fonts_.section);
    y += dpiScale(26, dpi_);

    if (state_.rules.empty()) {
        RECT emp{pad, y, pad + cw, y + dpiScale(68, dpi_)};
        fillRoundRect(hdc, emp, r, colors_.card);
        drawTextRect(hdc, L"暂无规则，点击右上角 ＋ 添加", emp, colors_.textMuted, fonts_.body, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        y += dpiScale(82, dpi_);
    } else {
        int rowH = dpiScale(52, dpi_);
        RECT card{pad, y, pad + cw, y + static_cast<int>(state_.rules.size()) * rowH};
        fillRoundRect(hdc, card, r, colors_.card);
        for (size_t i = 0; i < state_.rules.size(); ++i) {
            const auto& rule = state_.rules[i];
            int ry = y + static_cast<int>(i) * rowH;
            if (i > 0) drawHLine(hdc, pad + dpiScale(14, dpi_), pad + cw, ry, colors_.divider);

            COLORREF pc = rule.policy == RulePolicy::Proxy ? colors_.primary
                        : (rule.policy == RulePolicy::Direct ? colors_.green : colors_.red);
            RECT tagRc{pad + dpiScale(12, dpi_), ry + dpiScale(15, dpi_), pad + dpiScale(50, dpi_), ry + dpiScale(37, dpi_)};
            fillRoundRect(hdc, tagRc, dpiScale(6, dpi_), blendColor(colors_.card, pc, 36));
            drawTextRect(hdc, rulePolicyLabel(rule.policy), tagRc, pc, fonts_.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            drawTextRect(hdc, utf8ToWide(rule.value),
                         {pad + dpiScale(58, dpi_), ry + dpiScale(8, dpi_), pad + cw - dpiScale(92, dpi_), ry + dpiScale(28, dpi_)},
                         rule.enabled ? colors_.text : colors_.textMuted, fonts_.body);
            drawTextRect(hdc, utf8ToWide(ruleTypeLabel(rule.type)),
                         {pad + dpiScale(58, dpi_), ry + dpiScale(29, dpi_), pad + cw - dpiScale(92, dpi_), ry + dpiScale(45, dpi_)},
                         colors_.textMuted, fonts_.badge);

            RECT swR{pad + cw - dpiScale(82, dpi_), ry + dpiScale(14, dpi_), pad + cw - dpiScale(42, dpi_), ry + dpiScale(38, dpi_)};
            drawIosSwitch(hdc, swR, rule.enabled, colors_.primary, colors_.switchOff);
            addScrollHit(swR, clip, ACT_RULE_TOGGLE, rule.id);

            RECT delIcon{pad + cw - dpiScale(29, dpi_), ry + (rowH - dpiScale(16, dpi_)) / 2,
                         pad + cw - dpiScale(13, dpi_), ry + (rowH + dpiScale(16, dpi_)) / 2};
            drawVectorIcon(hdc, delIcon, VecIcon::Trash, colors_.red, 1.75f);
            addScrollHit({pad + cw - dpiScale(36, dpi_), ry, pad + cw - dpiScale(6, dpi_), ry + rowH}, clip, ACT_RULE_DELETE, rule.id);
        }
        y += static_cast<int>(state_.rules.size()) * rowH + dpiScale(14, dpi_);
    }

    // 内置生效规则链展示卡片（与 Android 端保持一致）
    drawTextRect(hdc, L"内置生效规则（按匹配顺序执行，无需手动添加）",
                 {pad + dpiScale(4, dpi_), y, pad + cw, y + dpiScale(22, dpi_)}, colors_.textMuted, fonts_.section);
    y += dpiScale(26, dpi_);

    int enabledCustomCount = 0;
    for (const auto& rule : state_.rules) {
        if (rule.enabled) ++enabledCustomCount;
    }
    bool cnActive = state_.settings.bypassCn && ruleSetPaths_.isReady();
    bool isDirectMode = (state_.settings.routingMode == GlobalRoutingMode::Direct);

    int bRowH = dpiScale(52, dpi_);
    fillRoundRect(hdc, {pad, y, pad + cw, y + bRowH * 5}, r, colors_.card);
    auto drawBuiltinRow = [&](int idx, const wchar_t* tag, COLORREF tagColor,
                              const std::wstring& title, const std::wstring& sub, bool dimmed = false) {
        int ry = y + idx * bRowH;
        if (idx > 0) drawHLine(hdc, pad + dpiScale(14, dpi_), pad + cw, ry, colors_.divider);
        RECT tagRc{pad + dpiScale(12, dpi_), ry + dpiScale(15, dpi_), pad + dpiScale(50, dpi_), ry + dpiScale(37, dpi_)};
        fillRoundRect(hdc, tagRc, dpiScale(6, dpi_), blendColor(colors_.card, tagColor, dimmed ? 18 : 36));
        drawTextRect(hdc, tag, tagRc, dimmed ? colors_.textMuted : tagColor, fonts_.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        drawTextRect(hdc, title,
                     {pad + dpiScale(58, dpi_), ry + dpiScale(8, dpi_), pad + cw - dpiScale(14, dpi_), ry + dpiScale(28, dpi_)},
                     dimmed ? colors_.textMuted : colors_.text, fonts_.body);
        drawTextRect(hdc, sub,
                     {pad + dpiScale(58, dpi_), ry + dpiScale(29, dpi_), pad + cw - dpiScale(14, dpi_), ry + dpiScale(46, dpi_)},
                     colors_.textMuted, fonts_.smallFont);
    };

    drawBuiltinRow(
        0, L"1", colors_.purple,
        L"自定义规则（已启用 " + std::to_wstring(enabledCustomCount) + L" 条）",
        L"最高优先级，命中后直接执行对应策略"
    );
    drawBuiltinRow(
        1, L"直连", colors_.green,
        L"IP-PRIVATE · 局域网与私有地址",
        L"127.0.0.0/8、10.0.0.0/8、192.168.0.0/16 等"
    );
    drawBuiltinRow(
        2, L"直连", colors_.green,
        L"geosite-cn / geosite-private",
        cnActive
            ? L"中国大陆网站域名直连 + 阿里 DNS (223.5.5.5)"
            : (state_.settings.bypassCn ? L"规则集缺失，请先点击上方「更新规则集」" : L"已关闭（上方开关关闭）"),
        !cnActive
    );
    drawBuiltinRow(
        3, L"直连", colors_.green,
        L"geoip-cn · 中国大陆 IP 段",
        cnActive ? L"命中国内 IP 段直接连接" : L"当前未启用",
        !cnActive
    );
    drawBuiltinRow(
        4, isDirectMode ? L"直连" : L"代理",
        isDirectMode ? colors_.green : colors_.primary,
        L"FINAL · 其余未匹配流量兜底",
        isDirectMode ? L"当前全局路由为「直连」" : L"默认走当前选中节点（海外流量）"
    );
    y += bRowH * 5 + dpiScale(16, dpi_);

    return y - yStart + dpiScale(12, dpi_);
}

int MainWindow::paintDataTab(HDC hdc, int w, int yStart, int contentH) {
    int pad = 0, cw = 0;
    calcContentBounds(w, 960, pad, cw);
    int gap = dpiScale(10, dpi_);
    int cardH = dpiScale(72, dpi_);
    int r = dpiScale(kCardRadiusPx, dpi_);
    int y = yStart + dpiScale(10, dpi_);

    auto drawStat = [&](int x, int sy, int sw, VecIcon icon, const wchar_t* title, const std::wstring& val, COLORREF accent) {
        RECT rc{x, sy, x + sw, sy + cardH};
        fillRoundRect(hdc, rc, r, colors_.card);
        int isz = dpiScale(24, dpi_);
        RECT ib{x + dpiScale(12, dpi_), sy + dpiScale(11, dpi_), x + dpiScale(12, dpi_) + isz, sy + dpiScale(11, dpi_) + isz};
        drawIconBadge(hdc, ib, blendColor(colors_.card, accent, isDark_ ? 65 : 32), icon, accent);
        drawTextRect(hdc, title, {ib.right + dpiScale(8, dpi_), sy + dpiScale(11, dpi_), x + sw - dpiScale(10, dpi_), sy + dpiScale(35, dpi_)},
                     colors_.textMuted, fonts_.smallFont);
        drawTextRect(hdc, val, {x + dpiScale(12, dpi_), sy + dpiScale(40, dpi_), x + sw - dpiScale(10, dpi_), sy + dpiScale(64, dpi_)},
                     colors_.text, fonts_.statNum);
    };

    if (cw >= dpiScale(620, dpi_)) {
        int cardW = (cw - gap * 3) / 4;
        drawStat(pad, y, cardW, VecIcon::ArrowDown, L"下载速率", NetTools::formatBytes(traffic_.downBytesPerSec) + L"/s", colors_.primary);
        drawStat(pad + (cardW + gap), y, cardW, VecIcon::ArrowUp, L"上传速率", NetTools::formatBytes(traffic_.upBytesPerSec) + L"/s", colors_.green);
        drawStat(pad + (cardW + gap) * 2, y, cardW, VecIcon::CloudDown, L"累计下载", NetTools::formatBytes(traffic_.totalDownBytes), colors_.purple);
        drawStat(pad + (cardW + gap) * 3, y, cw - (cardW + gap) * 3, VecIcon::CloudUp, L"累计上传", NetTools::formatBytes(traffic_.totalUpBytes), colors_.orange);
        y += cardH + dpiScale(14, dpi_);
    } else {
        int cardW = (cw - gap) / 2;
        drawStat(pad, y, cardW, VecIcon::ArrowDown, L"下载速率", NetTools::formatBytes(traffic_.downBytesPerSec) + L"/s", colors_.primary);
        drawStat(pad + cardW + gap, y, cw - cardW - gap, VecIcon::ArrowUp, L"上传速率", NetTools::formatBytes(traffic_.upBytesPerSec) + L"/s", colors_.green);
        y += cardH + gap;
        drawStat(pad, y, cardW, VecIcon::CloudDown, L"累计下载", NetTools::formatBytes(traffic_.totalDownBytes), colors_.purple);
        drawStat(pad + cardW + gap, y, cw - cardW - gap, VecIcon::CloudUp, L"累计上传", NetTools::formatBytes(traffic_.totalUpBytes), colors_.orange);
        y += cardH + dpiScale(14, dpi_);
    }

    std::wstring logTitle = L"内核日志 (" + std::to_wstring(logs_.size()) + L")";
    drawTextRect(hdc, logTitle, {pad + dpiScale(4, dpi_), y, pad + cw, y + dpiScale(20, dpi_)}, colors_.textMuted, fonts_.section);
    y += dpiScale(24, dpi_);

    int termBottom = yStart + contentH - dpiScale(12, dpi_);
    if (termBottom > y + dpiScale(60, dpi_)) {
        logTermRect_ = {pad, y, pad + cw, termBottom};
        fillRoundRect(hdc, logTermRect_, r, colors_.termBg);
        if (logs_.empty()) {
            drawTextRect(hdc, L"暂无日志输出", logTermRect_, colors_.textMuted, fonts_.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            SaveDC(hdc);
            IntersectClipRect(hdc, logTermRect_.left + 8, logTermRect_.top + 8, logTermRect_.right - 8, logTermRect_.bottom - 8);
            int lineH = dpiScale(16, dpi_);
            int ly = logTermRect_.bottom - dpiScale(10, dpi_) - lineH;
            int total = static_cast<int>(logs_.size());
            int startIdx = std::max(0, total - 1 - logScroll_);
            for (int i = startIdx; i >= 0 && ly + lineH > logTermRect_.top; --i) {
                const std::string& line = logs_[static_cast<size_t>(i)];
                bool isErr = (line.find("ERROR") != std::string::npos || line.find("error") != std::string::npos ||
                              line.find("FATAL") != std::string::npos || line.find("失败") != std::string::npos);
                RECT lr{logTermRect_.left + dpiScale(10, dpi_), ly, logTermRect_.right - dpiScale(10, dpi_), ly + lineH};
                drawTextRect(hdc, utf8ToWide(line), lr, isErr ? RGB(255, 105, 97) : colors_.termText, fonts_.mono);
                ly -= lineH;
            }
            RestoreDC(hdc, -1);
        }
    }
    return contentH;
}

int MainWindow::paintSettingsTab(HDC hdc, int w, int yStart, const RECT& clip) {
    int pad = 0, cw = 0;
    calcContentBounds(w, 780, pad, cw);
    int r = dpiScale(kCardRadiusPx, dpi_);
    int rowH = dpiScale(46, dpi_);
    int badgeSz = dpiScale(26, dpi_);
    int badgeX = pad + dpiScale(13, dpi_);
    int textX = badgeX + badgeSz + dpiScale(12, dpi_);
    int y = yStart + dpiScale(10, dpi_);

    auto section = [&](const wchar_t* title) {
        drawTextRect(hdc, title, {pad + dpiScale(6, dpi_), y, pad + cw, y + dpiScale(22, dpi_)}, colors_.textMuted, fonts_.section);
        y += dpiScale(24, dpi_);
    };
    auto beginCard = [&](int count) -> int {
        fillRoundRect(hdc, {pad, y, pad + cw, y + count * rowH}, r, colors_.card);
        return y;
    };
    auto rowValue = [&](int ry, bool sep, VecIcon icon, COLORREF iconBg, const wchar_t* label, const std::wstring& val, int action, COLORREF valColor = CLR_INVALID) {
        if (sep) drawHLine(hdc, textX, pad + cw, ry, colors_.divider);
        drawIconBadge(hdc, {badgeX, ry + (rowH - badgeSz) / 2, badgeX + badgeSz, ry + (rowH + badgeSz) / 2}, iconBg, icon);
        drawTextRect(hdc, label, {textX, ry, pad + cw / 2 + dpiScale(26, dpi_), ry + rowH}, colors_.text, fonts_.body);
        bool isDropdown = (action == ACT_SET_TUN_STACK || action == ACT_SET_THEME);
        if (isDropdown) {
            int ph = dpiScale(28, dpi_);
            int pw = std::clamp(dpiScale(static_cast<int>(val.size()) * 11 + 38, dpi_), dpiScale(88, dpi_), dpiScale(148, dpi_));
            RECT pill{pad + cw - dpiScale(14, dpi_) - pw, ry + (rowH - ph) / 2,
                      pad + cw - dpiScale(14, dpi_), ry + (rowH + ph) / 2};
            fillRoundRect(hdc, pill, dpiScale(8, dpi_), colors_.cardSub, colors_.divider);
            drawTextRect(hdc, val, {pill.left + dpiScale(10, dpi_), pill.top, pill.right - dpiScale(24, dpi_), pill.bottom},
                         valColor == CLR_INVALID ? colors_.primary : valColor, fonts_.smallFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            drawVectorIcon(hdc, {pill.right - dpiScale(20, dpi_), pill.top + dpiScale(7, dpi_),
                                 pill.right - dpiScale(6, dpi_), pill.bottom - dpiScale(7, dpi_)},
                           VecIcon::ChevronDown, colors_.textMuted, 1.9f);
            addScrollHit(pill, clip, action);
        } else {
            drawTextRect(hdc, val, {pad + cw / 2, ry, pad + cw - dpiScale(action != 0 ? 30 : 14, dpi_), ry + rowH},
                         valColor == CLR_INVALID ? colors_.textMuted : valColor, fonts_.smallFont, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (action != 0) {
                drawVectorIcon(hdc, {pad + cw - dpiScale(26, dpi_), ry + (rowH - dpiScale(14, dpi_)) / 2,
                                     pad + cw - dpiScale(12, dpi_), ry + (rowH + dpiScale(14, dpi_)) / 2},
                               VecIcon::ChevronRight, colors_.textMuted, 1.8f);
                addScrollHit({pad, ry, pad + cw, ry + rowH}, clip, action);
            }
        }
    };
    auto rowSwitch = [&](int ry, bool sep, VecIcon icon, COLORREF iconBg, const wchar_t* label, bool on, int action, COLORREF activeColor = CLR_INVALID) {
        if (sep) drawHLine(hdc, textX, pad + cw, ry, colors_.divider);
        drawIconBadge(hdc, {badgeX, ry + (rowH - badgeSz) / 2, badgeX + badgeSz, ry + (rowH + badgeSz) / 2}, iconBg, icon);
        drawTextRect(hdc, label, {textX, ry, pad + cw - dpiScale(64, dpi_), ry + rowH}, colors_.text, fonts_.body);
        RECT sw{pad + cw - dpiScale(56, dpi_), ry + (rowH - dpiScale(24, dpi_)) / 2, pad + cw - dpiScale(12, dpi_), ry + (rowH + dpiScale(24, dpi_)) / 2};
        drawIosSwitch(hdc, sw, on, activeColor == CLR_INVALID ? colors_.primary : activeColor, colors_.switchOff);
        addScrollHit(sw, clip, action);
    };

    const auto& s = state_.settings;

    section(L"代理与端口");
    int cy = beginCard(3);
    rowValue(cy, false, VecIcon::Port, colors_.primary, L"本地混合代理端口", std::to_wstring(s.mixedPort), ACT_SET_MIXED_PORT);
    rowValue(cy + rowH, true, VecIcon::Code, RGB(50, 173, 230), L"Clash API 端口", std::to_wstring(s.clashApiPort), ACT_SET_API_PORT);
    rowSwitch(cy + rowH * 2, true, VecIcon::Globe, colors_.green, L"自动设置 Windows 系统代理", s.autoSystemProxy, ACT_SET_AUTO_SYSPROXY);
    y += 3 * rowH + dpiScale(14, dpi_);

    section(L"虚拟网卡 (TUN)");
    cy = beginCard(4);
    rowValue(cy, false, VecIcon::Route, colors_.purple, L"TUN 协议栈", tunStackLabel(s.tunStack), ACT_SET_TUN_STACK);
    rowSwitch(cy + rowH, true, VecIcon::Shield, colors_.purple, L"严格路由 (Strict Route)", s.tunStrictRoute, ACT_SET_TUN_STRICT, colors_.purple);
    rowValue(cy + rowH * 2, true, VecIcon::Bolt, isAdmin_ ? colors_.green : colors_.orange, L"管理员权限状态",
             isAdmin_ ? L"已具备管理员权限" : L"普通权限（点击提权）",
             isAdmin_ ? 0 : ACT_SET_ADMIN_RELAUNCH,
             isAdmin_ ? colors_.green : colors_.orange);
    rowValue(cy + rowH * 3, true, VecIcon::Laptop, core_.hasWintunDriver() ? colors_.green : colors_.red, L"WinTUN 驱动状态",
             core_.hasWintunDriver() ? L"已就绪 (wintun.dll)" : L"缺失",
             0,
             core_.hasWintunDriver() ? colors_.green : colors_.red);
    y += 4 * rowH + dpiScale(14, dpi_);

    section(L"Windows 桌面集成");
    cy = beginCard(5);
    rowSwitch(cy, false, VecIcon::Laptop, colors_.primary, L"关闭窗口最小化到托盘", s.minimizeToTray, ACT_SET_MINIMIZE_TRAY);
    rowSwitch(cy + rowH, true, VecIcon::Bolt, colors_.green, L"开机自动启动（静默托盘）", s.launchAtStartup, ACT_SET_LAUNCH_STARTUP);
    rowSwitch(cy + rowH * 2, true, VecIcon::Rocket, colors_.orange, L"启动时自动连接", s.autoConnectOnStartup, ACT_SET_AUTO_CONNECT);
    rowValue(cy + rowH * 3, true, VecIcon::Terminal, RGB(60, 66, 78), L"复制终端代理命令", L"PowerShell", ACT_COPY_PS_CMD, colors_.primary);
    rowValue(cy + rowH * 4, true, VecIcon::Copy, colors_.primary, L"创建桌面快捷方式", L"MHBOX.lnk", ACT_SET_CREATE_SHORTCUT, colors_.primary);
    y += 5 * rowH + dpiScale(14, dpi_);

    section(L"测试与外观");
    cy = beginCard(2);
    rowValue(cy, false, VecIcon::Speed, colors_.green, L"真连接测试 URL", utf8ToWide(s.testUrl), ACT_SET_TEST_URL);
    rowValue(cy + rowH, true, VecIcon::Palette, colors_.purple, L"外观主题", themeModeLabel(s.themeMode), ACT_SET_THEME);
    y += 2 * rowH + dpiScale(14, dpi_);

    section(L"内核与更新");
    cy = beginCard(5);
    rowValue(cy, false, VecIcon::Gear, RGB(142, 142, 147), L"sing-box 版本", utf8ToWide(coreVersion_), 0);
    rowValue(cy + rowH, true, VecIcon::Globe, ruleSetPaths_.isReady() ? colors_.green : colors_.orange, L"中国大陆规则集",
             ruleSetPaths_.isReady() ? L"已就绪" : L"缺失", 0,
             ruleSetPaths_.isReady() ? colors_.green : colors_.orange);
    rowSwitch(cy + rowH * 2, true, VecIcon::Doc, colors_.orange, L"详细内核日志 (Info)", s.verboseLog, ACT_SET_VERBOSE_LOG);
    std::wstring updStatus = isDownloadingUpdate_
        ? (L"下载中 " + std::to_wstring(updateProgressPct_) + L"%")
        : (isCheckingUpdate_ ? L"检查中..."
        : (hasUpdate_ ? (L"新版本 v" + utf8ToWide(updateInfo_.version))
                      : (L"当前 v" + utf8ToWide(kAppVersion))));
    rowValue(cy + rowH * 3, true, VecIcon::Update, colors_.primary, L"检查更新", updStatus,
             isDownloadingUpdate_ ? 0 : ACT_CHECK_UPDATE,
             hasUpdate_ ? colors_.primary : CLR_INVALID);
    rowValue(cy + rowH * 4, true, VecIcon::Rocket, colors_.primary, L"关于 MHBOX", L"Win32 C++ v" + utf8ToWide(kAppVersion), 0);
    y += 5 * rowH + dpiScale(18, dpi_);

    return y - yStart + dpiScale(12, dpi_);
}

} // namespace mhbox
