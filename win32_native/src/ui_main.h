#pragma once

#include <windows.h>
#include <shellapi.h>

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "core_manager.h"
#include "models.h"
#include "net_tools.h"
#include "ui_dialogs.h"
#include "ui_theme.h"

namespace mhbox {

constexpr const wchar_t* kMainWindowClass = L"MHBOX_Native_MainWindow";
constexpr UINT WM_APP_WAKEUP = WM_APP + 1;
constexpr UINT WM_APP_TRAY = WM_APP + 2;
constexpr UINT WM_APP_LOG = WM_APP + 3;
constexpr UINT WM_APP_TRAFFIC = WM_APP + 4;
constexpr UINT WM_APP_CORE_EXIT = WM_APP + 5;
constexpr UINT WM_APP_PING_ITEM = WM_APP + 6;
constexpr UINT WM_APP_PING_DONE = WM_APP + 7;
constexpr UINT WM_APP_REAL_DELAY = WM_APP + 8;
constexpr UINT WM_APP_SUB_DONE = WM_APP + 9;
constexpr UINT WM_APP_RULES_DONE = WM_APP + 10;
constexpr UINT WM_APP_CONNECT_DONE = WM_APP + 11;
constexpr UINT WM_APP_UPDATE_CHECKED = WM_APP + 12;
constexpr UINT WM_APP_UPDATE_PROGRESS = WM_APP + 13;
constexpr UINT WM_APP_UPDATE_DOWNLOADED = WM_APP + 14;
constexpr UINT WM_APP_SINGLE_PING_DONE = WM_APP + 15;

struct HitRegion {
    RECT rect{};
    int action = 0;
    std::string payload;
};

class MainWindow {
public:
    MainWindow(bool autoConnect, bool startMinimized);
    ~MainWindow();

    bool create(HINSTANCE hInst);
    HWND hwnd() const { return hwnd_; }
    void shutdown();

private:
    static LRESULT CALLBACK WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT wndProc(UINT msg, WPARAM wp, LPARAM lp);

    void onCreate();
    void onPaint();
    void onLButtonDown(int x, int y);
    void onLButtonDblClk(int x, int y);
    void onRButtonUp(int x, int y);
    void onMouseMove(int x, int y);
    void onMouseWheel(int delta);
    void onSize(int w, int h);
    void onKeyDown(WPARAM vk);
    void onCommand(WPARAM wp, LPARAM lp);
    void onTrayEvent(LPARAM lp);

    void initTray();
    void updateTrayTooltip();
    void removeTray();
    void showMainWindow();
    void hideToTray();
    void showTrayContextMenu();

    void refreshTheme();
    void persistState();
    const ProxyNode* selectedNode() const;
    const ProxyNode* findNodeById(const std::string& id) const;
    bool wouldCreateDetourCycle(const std::string& nodeId, const std::string& candidateDetourId) const;
    bool isNodeInSelectedChain(const std::string& nodeId) const;
    void clearDanglingDetours(const std::set<std::string>& removedIds);
    std::wstring formatNodeChainLabel(const ProxyNode& node) const;
    std::vector<UiDialogs::DetourCandidate> collectDetourCandidates(const std::string& excludeNodeId) const;
    std::wstring buildChainPreviewText(const std::string& nodeId, const std::string& selfName, const std::string& detourId) const;
    void showNodeContextMenu(const std::string& nodeId, int x, int y);
    std::string buildCurrentConfigJson() const;

    void showToast(const std::wstring& msg);
    void appendLog(const std::string& line);
    void setError(const std::string& err);

    // 业务动作
    void toggleConnection();
    void startConnectAsync();
    void disconnectSync();
    void restartIfConnected();
    void selectNode(const std::string& nodeId);
    void setRoutingMode(GlobalRoutingMode mode);
    void setTunMode(bool enabled);
    void promptAdminRelaunch(bool enableTun, bool cleanupOnly = false);
    void testAllNodesAsync();
    void testSingleNodeAsync(const std::string& nodeId);
    void sortNodesByLatency();
    void testRealDelayAsync();
    void importClipboard();
    void importSmartText(const std::string& raw);
    void addSampleNodes();
    void showAddUriDialog();
    void showAddSubDialog();
    void showManualNodeDialog();
    void refreshSubscriptionAsync(const std::string& subId);
    void refreshGroupAsync(const std::string& groupName);
    void deleteSubscription(const std::string& groupName);
    void openNodeDetail(const std::string& nodeId);
    void updateRuleSetsAsync();
    void checkForUpdatesAsync(bool silent);
    void promptAndInstallUpdate();
    void startDownloadUpdate();
    void showAddRuleDialog();
    void showRoutingMenu(const RECT& anchorClientRect);
    void showAddMenu(const RECT& anchorClientRect);
    void showTunStackMenu(const RECT& anchorClientRect);
    void showThemeMenu(const RECT& anchorClientRect);
    void showConfigJsonPreview();

    void calcContentBounds(int totalW, int maxDipW, int& outLeft, int& outWidth) const;
    void openSearch();
    void closeSearch();
    void updateSearchLayout();

    // 绘制函数
    void paintTopBar(HDC hdc, int w, int topH);
    void paintBottomNav(HDC hdc, int w, int h, int navH);
    int paintHomeTab(HDC hdc, int w, int yStart, const RECT& clipArea);
    int paintConfigTab(HDC hdc, int w, int yStart, const RECT& clipArea);
    int paintDataTab(HDC hdc, int w, int yStart, int contentH);
    int paintSettingsTab(HDC hdc, int w, int yStart, const RECT& clipArea);
    void addHit(const RECT& r, int action, const std::string& payload = "");
    void addScrollHit(const RECT& r, const RECT& clip, int action, const std::string& payload = "");

    HWND hwnd_ = nullptr;
    HWND searchEdit_ = nullptr;
    UINT dpi_ = 96;
    int clientW_ = 720;
    int clientH_ = 760;
    bool windowSizeDirty_ = false;
    int currentTab_ = 0; // 0:首页 1:配置 2:数据 3:设置
    int scrollY_[4] = {0, 0, 0, 0};
    int maxScroll_[4] = {0, 0, 0, 0};
    int logScroll_ = 0;
    RECT logTermRect_{};

    bool autoConnectArg_ = false;
    bool startMinimizedArg_ = false;
    bool isDark_ = false;
    bool searchOpen_ = false;
    std::wstring searchQuery_;
    bool isConnected_ = false;
    bool isBusy_ = false;
    bool isTestingAll_ = false;
    bool isTestingRealDelay_ = false;
    bool isUpdatingRules_ = false;
    bool hasUpdate_ = false;
    bool isCheckingUpdate_ = false;
    bool isDownloadingUpdate_ = false;
    int updateProgressPct_ = 0;
    UpdateReleaseInfo updateInfo_;
    bool isAdmin_ = false;
    bool hasRealDelay_ = false;
    int realDelayMs_ = 0;
    bool needsAdminPrompt_ = false;
    std::atomic<bool> shuttingDown_{false};
    bool trayAdded_ = false;
    bool windowVisible_ = true;

    std::wstring toastText_;
    DWORD toastUntil_ = 0;
    std::string lastError_;
    std::string coreVersion_ = "检测中...";
    std::string ruleSetDate_;
    RuleSetPaths ruleSetPaths_;
    TrafficSnapshot traffic_;

    AppState state_;
    std::set<std::string> collapsedGroups_;
    std::set<std::string> refreshingGroups_;
    std::set<std::string> testingNodeIds_;
    std::deque<std::string> logs_;
    std::vector<HitRegion> hits_;

    CoreManager core_;
    TrafficMonitor trafficMon_;
    NOTIFYICONDATAW nid_{};
    UiColors colors_ = UiColors::light();
    UiFonts fonts_;
};

} // namespace mhbox
