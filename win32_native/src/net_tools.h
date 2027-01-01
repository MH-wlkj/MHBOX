#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "models.h"

namespace mhbox {

constexpr const char* kAppVersion = "1.2.3";
constexpr const char* kGithubReleaseApi =
    "https://api.github.com/repos/MH-wlkj/MHBOX/releases/latest";

struct UpdateReleaseInfo {
    std::string tagName;
    std::string version;
    std::string notes;
    std::string downloadUrl;
    int64_t assetSize = 0;
};

namespace NetTools {

bool isNewerVersion(const std::string& remoteTag, const std::string& currentVersion);

bool checkLatestWindowsRelease(
    const std::string& currentVersion,
    int proxyPort,
    UpdateReleaseInfo& outInfo,
    bool& outHasUpdate,
    std::string& outErr
);

bool httpDownloadToFile(
    const std::string& url,
    int proxyPort,
    const std::wstring& destPath,
    std::function<void(int64_t downloaded, int64_t total)> onProgress,
    std::string& outErr
);

int tcpPing(const std::string& host, int port, int timeoutMs = 3000);

int testRealProxyDelay(int mixedPort, const std::string& testUrl, int timeoutMs = 5000);

bool httpGet(
    const std::string& url,
    int proxyPort, // <= 0 表示直连；> 0 优先走本地代理失败自动回退直连
    int timeoutMs,
    std::string& outBody,
    std::string& outErr
);

bool downloadRuleSets(
    const std::wstring& dataDir,
    int proxyPort,
    RuleSetPaths& outPaths,
    std::string& outErr
);

std::wstring formatBytes(int64_t bytes);

} // namespace NetTools

/**
 * 通过 Winsock2 直连 sing-box Clash API WebSocket (ws://127.0.0.1:<port>/traffic)
 * 获取实时上传/下载速率与累计流量。零第三方依赖，隐藏托盘时立即 stop() 释放连接与线程。
 */
class TrafficMonitor {
public:
    using Callback = std::function<void(const TrafficSnapshot&)>;

    TrafficMonitor() = default;
    ~TrafficMonitor();

    void start(int clashApiPort, Callback cb);
    void stop();
    bool isRunning() const { return active_.load(); }

private:
    void runLoop(int port, uint64_t gen);

    std::atomic<bool> active_{false};
    std::atomic<uint64_t> generation_{0};
    std::thread thread_;
    Callback callback_;
};

} // namespace mhbox
