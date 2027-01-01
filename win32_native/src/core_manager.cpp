#include "core_manager.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <tlhelp32.h>

#include <chrono>
#include <sstream>

#include "win_sys.h"

namespace mhbox {

namespace {

constexpr uint64_t kMaxLogBytes = 1024ULL * 1024ULL;

bool isPortFree(int port, int excludePort) {
    if (port < 1024 || port > 65535 || port == excludePort) return false;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port));
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    int rc = bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    closesocket(s);
    return rc == 0;
}

bool isSameOrMhboxCorePath(const std::wstring& path, const std::wstring& target) {
    if (path.empty()) return false;
    if (!target.empty() && _wcsicmp(path.c_str(), target.c_str()) == 0) return true;
    std::wstring lower = path;
    for (wchar_t& c : lower) c = towlower(c);
    return lower.find(L"mhbox") != std::wstring::npos ||
           lower.find(L"778proxy") != std::wstring::npos;
}

std::wstring queryProcessImagePath(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return L"";
    wchar_t buf[MAX_PATH * 2]{};
    DWORD len = MAX_PATH * 2;
    std::wstring out;
    if (QueryFullProcessImageNameW(h, 0, buf, &len)) {
        out.assign(buf, len);
    }
    CloseHandle(h);
    return out;
}

bool isSingBoxPidAlive(DWORD pid) {
    if (pid == 0) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!h) return false;
    DWORD wait = WaitForSingleObject(h, 0);
    CloseHandle(h);
    return wait == WAIT_TIMEOUT;
}

} // namespace

int findAvailablePort(int preferredPort, int fallbackStart, int excludePort) {
    if (isPortFree(preferredPort, excludePort)) return preferredPort;
    for (int i = 0; i < 100; ++i) {
        int cand = fallbackStart + i;
        if (isPortFree(cand, excludePort)) return cand;
    }
    return preferredPort;
}

CoreManager::CoreManager() {
    jobHandle_ = CreateJobObjectW(nullptr, nullptr);
    if (jobHandle_) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(jobHandle_, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }
}

CoreManager::~CoreManager() {
    stop();
    if (jobHandle_) {
        CloseHandle(jobHandle_);
        jobHandle_ = nullptr;
    }
}

void CoreManager::setCallbacks(LogCallback onLog, UnexpectedExitCallback onExit) {
    std::lock_guard<std::mutex> lk(mutex_);
    onLog_ = std::move(onLog);
    onExit_ = std::move(onExit);
}

std::wstring CoreManager::corePath() const {
    return WinSys::resolveCorePath();
}

bool CoreManager::hasWintunDriver() const {
    return WinSys::hasWintunDriver();
}

std::wstring CoreManager::logFilePath() const {
    return WinSys::getDataDir() + L"\\sing-box.log";
}

void CoreManager::emitLog(const std::string& line) {
    LogCallback cb;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        recentLines_.push_back(line);
        if (recentLines_.size() > 40) {
            recentLines_.erase(recentLines_.begin());
        }
        cb = onLog_;
    }
    if (cb) cb(line);
}

std::string CoreManager::extractFatalReason() {
    std::lock_guard<std::mutex> lk(mutex_);
    for (auto it = recentLines_.rbegin(); it != recentLines_.rend(); ++it) {
        if (it->find("FATAL") != std::string::npos || it->find("ERROR") != std::string::npos) {
            return trimAscii(*it);
        }
    }
    return recentLines_.empty() ? "进程异常退出" : trimAscii(recentLines_.back());
}

bool CoreManager::runHiddenCapture(const std::wstring& args, std::string& outText, DWORD& outExitCode, DWORD timeoutMs) {
    outText.clear();
    outExitCode = static_cast<DWORD>(-1);
    std::wstring core = corePath();
    if (core.empty()) {
        outText = "未找到 sing-box.exe 内核文件";
        return false;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hRead = nullptr, hWrite = nullptr;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        outText = "创建管道失败";
        return false;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;

    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + core + L"\" " + args;
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    BOOL ok = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(hWrite);
    if (!ok) {
        CloseHandle(hRead);
        outText = "启动 sing-box.exe 失败";
        return false;
    }

    char buf[4096];
    DWORD startTick = GetTickCount();
    for (;;) {
        DWORD avail = 0;
        if (PeekNamedPipe(hRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            DWORD got = 0;
            if (ReadFile(hRead, buf, sizeof(buf), &got, nullptr) && got > 0) {
                outText.append(buf, got);
            }
        } else {
            DWORD wait = WaitForSingleObject(pi.hProcess, 50);
            if (wait == WAIT_OBJECT_0) {
                // 排空剩余输出
                while (PeekNamedPipe(hRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                    DWORD got = 0;
                    if (!ReadFile(hRead, buf, sizeof(buf), &got, nullptr) || got == 0) break;
                    outText.append(buf, got);
                }
                break;
            }
            if (GetTickCount() - startTick > timeoutMs) {
                TerminateProcess(pi.hProcess, 1);
                break;
            }
        }
    }

    GetExitCodeProcess(pi.hProcess, &outExitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(hRead);
    return true;
}

std::string CoreManager::getCoreVersion() {
    std::string out;
    DWORD code = 1;
    if (!runHiddenCapture(L"version", out, code) || code != 0) {
        return out.empty() ? "获取版本失败" : trimAscii(out);
    }
    size_t nl = out.find_first_of("\r\n");
    return trimAscii(nl == std::string::npos ? out : out.substr(0, nl));
}

std::string CoreManager::checkConfig(const std::string& configJson) {
    if (corePath().empty()) {
        return "未找到 sing-box.exe，请确认内核已放置在 core 目录。";
    }
    std::wstring checkFile = WinSys::getDataDir() + L"\\check_config.json";
    if (!writeUtf8File(checkFile, configJson)) {
        return "写入临时校验配置失败";
    }
    std::string out;
    DWORD code = 1;
    runHiddenCapture(L"check -c \"" + checkFile + L"\"", out, code, 10000);
    DeleteFileW(checkFile.c_str());
    if (code != 0) {
        std::string msg = trimAscii(out);
        return msg.empty() ? "配置校验失败" : msg;
    }
    return "";
}

void CoreManager::writePidFile(DWORD pid) {
    std::wstring f = WinSys::getDataDir() + L"\\sing-box.pid";
    writeUtf8File(f, std::to_string(pid));
}

DWORD CoreManager::readPidFile() {
    std::wstring f = WinSys::getDataDir() + L"\\sing-box.pid";
    std::string raw;
    if (!readUtf8File(f, raw)) return 0;
    return static_cast<DWORD>(std::strtoul(trimAscii(raw).c_str(), nullptr, 10));
}

void CoreManager::deletePidFile() {
    std::wstring f = WinSys::getDataDir() + L"\\sing-box.pid";
    DeleteFileW(f.c_str());
}

bool CoreManager::cleanupOrphans() {
    bool hasResidual = false;
    std::wstring target = corePath();

    // 1. 优先结束 PID 文件记录的旧进程
    DWORD savedPid = readPidFile();
    if (savedPid > 0 && isSingBoxPidAlive(savedPid)) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, savedPid);
        if (h) {
            TerminateProcess(h, 0);
            WaitForSingleObject(h, 1000);
            CloseHandle(h);
        }
        if (isSingBoxPidAlive(savedPid)) {
            hasResidual = true;
        }
    }
    if (!hasResidual) {
        deletePidFile();
    }

    // 2. 枚举进程快照，清理路径匹配 MHBOX/778proxy 的残留 sing-box.exe
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, L"sing-box.exe") == 0) {
                    if (pe.th32ProcessID == procId_ && running_.load()) continue;
                    std::wstring img = queryProcessImagePath(pe.th32ProcessID);
                    if (isSameOrMhboxCorePath(img, target)) {
                        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                        if (h) {
                            TerminateProcess(h, 0);
                            WaitForSingleObject(h, 800);
                            CloseHandle(h);
                        } else {
                            hasResidual = true;
                        }
                    } else if (img.empty() && pe.th32ProcessID == savedPid) {
                        hasResidual = true;
                    }
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }

    hasResidualOrphan_.store(hasResidual);
    if (hasResidual) {
        emitLog("[MHBOX] 警告：检测到残留的高权限 sing-box.exe 无法终止");
    }
    return !hasResidual;
}

bool CoreManager::validateStartPrerequisites(
    const AppSettings& settings,
    std::string& outErr,
    bool& outNeedAdmin
) {
    outNeedAdmin = false;
    if (corePath().empty()) {
        outErr = "启动失败：未找到 sing-box.exe 内核文件";
        emitLog("[MHBOX] " + outErr);
        return false;
    }
    if (settings.tunMode) {
        if (!hasWintunDriver()) {
            outErr = "缺少 wintun.dll 驱动文件，无法开启虚拟网卡模式";
            emitLog("[MHBOX] " + outErr);
            return false;
        }
        if (!WinSys::isAdministrator()) {
            outErr = "虚拟网卡模式需要管理员权限创建 WinTUN 网卡";
            outNeedAdmin = true;
            emitLog("[MHBOX] " + outErr);
            return false;
        }
    }
    return true;
}

std::vector<wchar_t> CoreManager::buildChildEnvBlock() {
    std::vector<wchar_t> block;
    LPWCH raw = GetEnvironmentStringsW();
    if (raw) {
        const wchar_t* p = raw;
        while (*p) {
            std::wstring entry(p);
            std::wstring lower = entry;
            for (wchar_t& c : lower) c = towlower(c);
            if (lower.rfind(L"gomemlimit=", 0) != 0 && lower.rfind(L"gogc=", 0) != 0) {
                block.insert(block.end(), entry.begin(), entry.end());
                block.push_back(L'\0');
            }
            p += entry.size() + 1;
        }
        FreeEnvironmentStringsW(raw);
    }
    const wchar_t* extra1 = L"GOMEMLIMIT=32MiB";
    const wchar_t* extra2 = L"GOGC=30";
    block.insert(block.end(), extra1, extra1 + wcslen(extra1) + 1);
    block.insert(block.end(), extra2, extra2 + wcslen(extra2) + 1);
    block.push_back(L'\0');
    return block;
}

void CoreManager::readNewLogLines() {
    std::wstring path = logFilePath();
    uint64_t len = WinSys::getFileSizeBytes(path);
    if (len < logReadOffset_) logReadOffset_ = 0;
    if (len == logReadOffset_) return;

    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;

    LARGE_INTEGER pos{};
    pos.QuadPart = static_cast<LONGLONG>(logReadOffset_);
    if (!SetFilePointerEx(h, pos, nullptr, FILE_BEGIN)) {
        CloseHandle(h);
        return;
    }

    uint64_t toRead = len - logReadOffset_;
    if (toRead > 256 * 1024) {
        // 避免单次读取过大阻塞界面
        pos.QuadPart = static_cast<LONGLONG>(len - 64 * 1024);
        SetFilePointerEx(h, pos, nullptr, FILE_BEGIN);
        logReadOffset_ = len - 64 * 1024;
        toRead = 64 * 1024;
    }
    std::string buf(static_cast<size_t>(toRead), '\0');
    DWORD got = 0;
    if (ReadFile(h, buf.data(), static_cast<DWORD>(toRead), &got, nullptr) && got > 0) {
        buf.resize(got);
        logReadOffset_ += got;
        size_t start = 0;
        while (start < buf.size()) {
            size_t nl = buf.find_first_of("\r\n", start);
            std::string line = trimAscii(nl == std::string::npos ? buf.substr(start) : buf.substr(start, nl - start));
            if (!line.empty()) emitLog(line);
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
    }
    CloseHandle(h);
}

void CoreManager::monitorLoop(DWORD pid, uint64_t gen) {
    while (running_.load() && !stopping_.load() && monitorGen_.load() == gen) {
        for (int i = 0; i < 12; ++i) {
            if (!running_.load() || stopping_.load() || monitorGen_.load() != gen) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        readNewLogLines();
        if (!isSingBoxPidAlive(pid)) {
            if (stopping_.load() || monitorGen_.load() != gen) return;
            running_.store(false);
            deletePidFile();
            if (sysProxyApplied_.exchange(false)) {
                WinSys::disableSystemProxy();
            }
            emitLog("[MHBOX] sing-box 进程已退出 (pid=" + std::to_string(pid) + ")");
            std::string reason = "内核意外退出：" + extractFatalReason();
            UnexpectedExitCallback exitCb;
            {
                std::lock_guard<std::mutex> lk(mutex_);
                exitCb = onExit_;
            }
            if (exitCb) exitCb(reason);
            return;
        }
    }
}

bool CoreManager::start(
    const std::string& configJson,
    const AppSettings& settings,
    std::string& outErr,
    bool& outNeedAdmin
) {
    std::lock_guard<std::mutex> lifeLk(lifecycleMutex_);
    if (!validateStartPrerequisites(settings, outErr, outNeedAdmin)) {
        return false;
    }
    if (running_.load()) {
        stopUnlocked({settings.mixedPort});
    }
    cleanupOrphans();

    if (settings.tunMode) {
        WinSys::disableSystemProxy();
        sysProxyApplied_.store(false);
    }

    std::string checkErr = checkConfig(configJson);
    if (!checkErr.empty()) {
        outErr = "配置校验失败：" + checkErr;
        emitLog("[MHBOX] " + outErr);
        return false;
    }

    std::wstring dataDir = WinSys::getDataDir();
    std::wstring configFile = dataDir + L"\\config.json";
    if (!writeUtf8File(configFile, configJson)) {
        outErr = "写入运行配置文件失败";
        return false;
    }

    std::wstring logPath = logFilePath();
    if (WinSys::getFileSizeBytes(logPath) > kMaxLogBytes) {
        writeUtf8File(logPath, "");
    }
    logReadOffset_ = WinSys::getFileSizeBytes(logPath);

    {
        std::lock_guard<std::mutex> lk(mutex_);
        recentLines_.clear();
    }
    stopping_.store(false);
    emitLog("[MHBOX] 正在启动 sing-box 内核...");

    std::wstring core = corePath();
    size_t sepPos = core.find_last_of(L"\\/");
    std::wstring coreDir = sepPos == std::wstring::npos ? L"." : core.substr(0, sepPos);

    std::wstring cmd = L"\"" + core + L"\" run -c \"" + configFile + L"\"";
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');
    std::vector<wchar_t> envBlock = buildChildEnvBlock();

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
                             CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                             envBlock.data(), coreDir.c_str(), &si, &pi);
    if (!ok) {
        outErr = "无法启动 sing-box.exe (error=" + std::to_string(GetLastError()) + ")";
        emitLog("[MHBOX] " + outErr);
        return false;
    }

    if (jobHandle_) {
        AssignProcessToJobObject(jobHandle_, pi.hProcess);
    }
    CloseHandle(pi.hThread);

    procHandle_ = pi.hProcess;
    procId_ = pi.dwProcessId;
    writePidFile(procId_);
    running_.store(true);

    // 等待 600ms 确认内核未因端口/权限问题秒退
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    readNewLogLines();
    if (!isSingBoxPidAlive(procId_)) {
        outErr = "内核启动失败：" + extractFatalReason();
        CloseHandle(procHandle_);
        procHandle_ = nullptr;
        procId_ = 0;
        running_.store(false);
        deletePidFile();
        return false;
    }

    uint64_t gen = ++monitorGen_;
    if (monitorThread_.joinable()) monitorThread_.join();
    monitorThread_ = std::thread(&CoreManager::monitorLoop, this, procId_, gen);

    if (settings.tunMode) {
        emitLog("[MHBOX] 已开启虚拟网卡模式 (WinTUN / stack=" + tunStackToName(settings.tunStack) +
                " / 路由=" + wideToUtf8(routingModeLabel(settings.routingMode)) + ")");
    } else if (settings.autoSystemProxy) {
        WinSys::enableSystemProxy("127.0.0.1", settings.mixedPort);
        sysProxyApplied_.store(true);
        emitLog("[MHBOX] 已开启 Windows 系统代理: 127.0.0.1:" + std::to_string(settings.mixedPort));
    } else {
        emitLog("[MHBOX] 已启动本地混合代理端口: 127.0.0.1:" + std::to_string(settings.mixedPort));
    }
    return true;
}

void CoreManager::stop(const std::set<int>& managedPorts) {
    std::lock_guard<std::mutex> lifeLk(lifecycleMutex_);
    stopUnlocked(managedPorts);
}

void CoreManager::stopUnlocked(const std::set<int>& managedPorts) {
    stopping_.store(true);
    ++monitorGen_;
    if (monitorThread_.joinable()) {
        monitorThread_.join();
    }

    if (sysProxyApplied_.exchange(false)) {
        WinSys::disableSystemProxy();
        emitLog("[MHBOX] 已关闭 Windows 系统代理");
    } else if (!managedPorts.empty()) {
        WinSys::disableSystemProxyIfManaged(managedPorts);
    }

    DWORD pid = procId_;
    procId_ = 0;
    running_.store(false);

    if (procHandle_) {
        TerminateProcess(procHandle_, 0);
        WaitForSingleObject(procHandle_, 1200);
        CloseHandle(procHandle_);
        procHandle_ = nullptr;
        emitLog("[MHBOX] 已停止 sing-box 内核");
    } else if (pid == 0) {
        pid = readPidFile();
    }

    if (pid > 0 && isSingBoxPidAlive(pid)) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (h) {
            TerminateProcess(h, 0);
            WaitForSingleObject(h, 1000);
            CloseHandle(h);
        }
    }
    deletePidFile();
    stopping_.store(false);
}

} // namespace mhbox
