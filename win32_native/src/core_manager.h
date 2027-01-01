#pragma once

#include <windows.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "models.h"

namespace mhbox {

/**
 * 检测本地回环端口是否可用；被占用时从 fallbackStart 开始自动寻找可用端口。
 */
int findAvailablePort(int preferredPort, int fallbackStart = 17780, int excludePort = -1);

/**
 * sing-box 内核生命周期管理器：
 * - Win32 Job Object 防孤儿进程
 * - 原生 log.output 文件日志增量读取
 * - 自动清理残留 sing-box.exe
 * - 启动/停止时联动系统代理
 */
class CoreManager {
public:
    using LogCallback = std::function<void(const std::string& line)>;
    using UnexpectedExitCallback = std::function<void(const std::string& reason)>;

    CoreManager();
    ~CoreManager();

    void setCallbacks(LogCallback onLog, UnexpectedExitCallback onExit);

    bool isRunning() const { return running_.load(); }
    bool hasResidualOrphan() const { return hasResidualOrphan_.load(); }
    std::wstring corePath() const;
    bool hasWintunDriver() const;
    std::wstring logFilePath() const;

    std::string getCoreVersion();
    std::string checkConfig(const std::string& configJson);
    bool cleanupOrphans();

    /**
     * 校验前置条件（内核/驱动/管理员权限）。
     * 若需要管理员提权，outNeedAdmin 置为 true。
     */
    bool validateStartPrerequisites(const AppSettings& settings, std::string& outErr, bool& outNeedAdmin);

    bool start(const std::string& configJson, const AppSettings& settings, std::string& outErr, bool& outNeedAdmin);
    void stop(const std::set<int>& managedPorts = {});

private:
    void stopUnlocked(const std::set<int>& managedPorts);
    bool runHiddenCapture(const std::wstring& args, std::string& outText, DWORD& outExitCode, DWORD timeoutMs = 8000);
    void emitLog(const std::string& line);
    void readNewLogLines();
    std::string extractFatalReason();
    void monitorLoop(DWORD pid, uint64_t gen);
    void writePidFile(DWORD pid);
    DWORD readPidFile();
    void deletePidFile();
    std::vector<wchar_t> buildChildEnvBlock();

    HANDLE jobHandle_ = nullptr;
    HANDLE procHandle_ = nullptr;
    DWORD procId_ = 0;

    std::atomic<bool> running_{false};
    std::atomic<bool> stopping_{false};
    std::atomic<bool> sysProxyApplied_{false};
    std::atomic<bool> hasResidualOrphan_{false};
    std::atomic<uint64_t> monitorGen_{0};
    uint64_t logReadOffset_ = 0;

    std::thread monitorThread_;
    std::mutex lifecycleMutex_;
    mutable std::mutex mutex_;
    std::vector<std::string> recentLines_;
    LogCallback onLog_;
    UnexpectedExitCallback onExit_;
};

} // namespace mhbox
