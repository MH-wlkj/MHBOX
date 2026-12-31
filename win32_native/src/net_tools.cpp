#include "net_tools.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "win_sys.h"

namespace mhbox {

namespace {

bool parseHttpUrl(const std::string& url, bool& isHttps, std::wstring& host, int& port, std::wstring& pathAndQuery) {
    isHttps = false;
    std::string rest;
    if (toLowerAscii(url.substr(0, 8)) == "https://") {
        isHttps = true;
        port = 443;
        rest = url.substr(8);
    } else if (toLowerAscii(url.substr(0, 7)) == "http://") {
        isHttps = false;
        port = 80;
        rest = url.substr(7);
    } else {
        return false;
    }

    size_t slash = rest.find('/');
    std::string authority = (slash == std::string::npos) ? rest : rest.substr(0, slash);
    std::string pq = (slash == std::string::npos) ? "/" : rest.substr(slash);

    if (authority.empty()) return false;
    if (authority.front() == '[') {
        size_t close = authority.find(']');
        if (close == std::string::npos) return false;
        host = utf8ToWide(authority.substr(1, close - 1));
        if (close + 1 < authority.size() && authority[close + 1] == ':') {
            int p = std::atoi(authority.substr(close + 2).c_str());
            if (p > 0 && p <= 65535) port = p;
        }
    } else {
        size_t colon = authority.rfind(':');
        if (colon != std::string::npos) {
            int p = std::atoi(authority.substr(colon + 1).c_str());
            if (p > 0 && p <= 65535) {
                port = p;
                authority = authority.substr(0, colon);
            }
        }
        host = utf8ToWide(authority);
    }
    pathAndQuery = utf8ToWide(pq);
    return !host.empty();
}

bool winHttpGetOnce(
    const std::string& url,
    int proxyPort,
    int timeoutMs,
    std::string& outBody,
    int& outStatus,
    std::string& outErr
) {
    outBody.clear();
    outStatus = 0;
    outErr.clear();

    bool isHttps = false;
    std::wstring host, path;
    int port = 80;
    if (!parseHttpUrl(url, isHttps, host, port, path)) {
        outErr = "无效的 URL 地址";
        return false;
    }

    HINTERNET hSession = nullptr;
    if (proxyPort > 0) {
        std::wstring proxy = L"127.0.0.1:" + std::to_wstring(proxyPort);
        hSession = WinHttpOpen(L"MHBOX/1.0", WINHTTP_ACCESS_TYPE_NAMED_PROXY, proxy.c_str(), L"<local>", 0);
    } else {
        hSession = WinHttpOpen(L"MHBOX/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSession) {
        outErr = "初始化 WinHTTP 失败";
        return false;
    }
    WinHttpSetTimeouts(hSession, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    bool ok = false;
    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), static_cast<INTERNET_PORT>(port), 0);
    if (!hConnect) {
        outErr = "无法连接服务器";
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) {
        outErr = "创建 HTTP 请求失败";
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    const wchar_t* extraHeaders =
        (url.find("api.github.com") != std::string::npos)
            ? L"Accept: application/vnd.github+json\r\n"
            : WINHTTP_NO_ADDITIONAL_HEADERS;
    DWORD headerLen = extraHeaders ? static_cast<DWORD>(-1) : 0;
    if (WinHttpSendRequest(hReq, extraHeaders, headerLen, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
            outStatus = static_cast<int>(statusCode);
            char buf[8192];
            DWORD read = 0;
            bool readOk = true;
            while (WinHttpQueryDataAvailable(hReq, &read) && read > 0) {
                DWORD toRead = read > sizeof(buf) ? static_cast<DWORD>(sizeof(buf)) : read;
                DWORD got = 0;
                if (!WinHttpReadData(hReq, buf, toRead, &got)) {
                    readOk = false;
                    break;
                }
                if (got == 0) break;
                outBody.append(buf, got);
                if (outBody.size() > 16 * 1024 * 1024) break;
            }
            if (readOk && outStatus >= 200 && outStatus < 400) {
                ok = true;
            } else {
                outErr = "HTTP 状态码 " + std::to_string(outStatus);
            }
        } else {
            outErr = "读取 HTTP 状态码失败";
        }
    } else {
        outErr = "请求超时或网络错误 (" + std::to_string(GetLastError()) + ")";
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

bool recvExact(SOCKET s, void* buf, size_t len) {
    char* p = static_cast<char*>(buf);
    size_t got = 0;
    while (got < len) {
        int n = recv(s, p + got, static_cast<int>(len - got), 0);
        if (n <= 0) return false;
        got += static_cast<size_t>(n);
    }
    return true;
}

std::vector<int> parseVersionParts(const std::string& raw) {
    std::string s = trimAscii(raw);
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) {
        s = s.substr(1);
    }
    size_t cut = s.find_first_of("-+");
    if (cut != std::string::npos) s = s.substr(0, cut);
    std::vector<int> parts;
    size_t start = 0;
    while (start < s.size()) {
        size_t dot = s.find('.', start);
        std::string seg = (dot == std::string::npos) ? s.substr(start) : s.substr(start, dot - start);
        parts.push_back(std::atoi(seg.c_str()));
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    while (parts.size() < 3) parts.push_back(0);
    return parts;
}

bool winHttpDownloadOnce(
    const std::string& url,
    int proxyPort,
    const std::wstring& tmpPath,
    const std::function<void(int64_t, int64_t)>& onProgress,
    std::string& outErr
) {
    outErr.clear();
    bool isHttps = false;
    std::wstring host, path;
    int port = 80;
    if (!parseHttpUrl(url, isHttps, host, port, path)) {
        outErr = "无效的下载地址";
        return false;
    }

    HINTERNET hSession = nullptr;
    if (proxyPort > 0) {
        std::wstring proxy = L"127.0.0.1:" + std::to_wstring(proxyPort);
        hSession = WinHttpOpen(L"MHBOX/1.1", WINHTTP_ACCESS_TYPE_NAMED_PROXY, proxy.c_str(), L"<local>", 0);
    } else {
        hSession = WinHttpOpen(L"MHBOX/1.1", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!hSession) {
        outErr = "初始化 WinHTTP 失败";
        return false;
    }
    WinHttpSetTimeouts(hSession, 15000, 15000, 30000, 60000);

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), static_cast<INTERNET_PORT>(port), 0);
    if (!hConnect) {
        outErr = "无法连接更新服务器";
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr,
                                        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) {
        outErr = "创建下载请求失败";
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    bool ok = false;
    if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, nullptr)) {
        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
        if (statusCode >= 200 && statusCode < 300) {
            int64_t totalBytes = 0;
            wchar_t lenBuf[64]{};
            DWORD lenSize = sizeof(lenBuf);
            if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH,
                                    WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenSize, WINHTTP_NO_HEADER_INDEX)) {
                totalBytes = _wtoi64(lenBuf);
            }

            HANDLE hFile = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr,
                                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hFile == INVALID_HANDLE_VALUE) {
                outErr = "无法创建更新临时文件";
            } else {
                std::vector<char> buf(32 * 1024);
                int64_t downloaded = 0;
                int64_t lastReportBytes = 0;
                int lastReportPct = -1;
                bool writeOk = true;
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                    DWORD toRead = avail > buf.size() ? static_cast<DWORD>(buf.size()) : avail;
                    DWORD got = 0;
                    if (!WinHttpReadData(hReq, buf.data(), toRead, &got)) {
                        writeOk = false;
                        outErr = "下载数据中断";
                        break;
                    }
                    if (got == 0) break;
                    DWORD wrote = 0;
                    if (!WriteFile(hFile, buf.data(), got, &wrote, nullptr) || wrote != got) {
                        writeOk = false;
                        outErr = "写入更新文件失败";
                        break;
                    }
                    downloaded += got;
                    if (onProgress) {
                        int pct = (totalBytes > 0) ? static_cast<int>(downloaded * 100 / totalBytes) : -1;
                        if (pct != lastReportPct || downloaded - lastReportBytes >= 128 * 1024) {
                            lastReportPct = pct;
                            lastReportBytes = downloaded;
                            onProgress(downloaded, totalBytes);
                        }
                    }
                }
                CloseHandle(hFile);
                if (writeOk && downloaded > 0) {
                    if (onProgress) onProgress(downloaded, totalBytes > 0 ? totalBytes : downloaded);
                    ok = true;
                } else {
                    DeleteFileW(tmpPath.c_str());
                    if (outErr.empty()) outErr = "下载文件为空";
                }
            }
        } else {
            outErr = "下载返回异常状态码 HTTP " + std::to_string(statusCode);
        }
    } else {
        outErr = "连接更新服务器超时 (" + std::to_string(GetLastError()) + ")";
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

} // namespace

namespace NetTools {

bool isNewerVersion(const std::string& remoteTag, const std::string& currentVersion) {
    auto r = parseVersionParts(remoteTag);
    auto c = parseVersionParts(currentVersion);
    size_t n = std::max(r.size(), c.size());
    for (size_t i = 0; i < n; ++i) {
        int rv = i < r.size() ? r[i] : 0;
        int cv = i < c.size() ? c[i] : 0;
        if (rv != cv) return rv > cv;
    }
    return false;
}

bool checkLatestWindowsRelease(
    const std::string& currentVersion,
    int proxyPort,
    UpdateReleaseInfo& outInfo,
    bool& outHasUpdate,
    std::string& outErr
) {
    outHasUpdate = false;
    outInfo = UpdateReleaseInfo{};
    std::string body;
    if (!httpGet(kGithubReleaseApi, proxyPort, 12000, body, outErr)) {
        return false;
    }
    JsonValue j;
    std::string parseErr;
    if (!JsonValue::parse(body, j, &parseErr) || !j.isObject()) {
        outErr = "解析更新信息失败";
        return false;
    }

    std::string tag = j.at("tag_name").asString();
    if (tag.empty()) {
        outErr = "未获取到最新版本号";
        return false;
    }
    std::string ver = tag;
    if (!ver.empty() && (ver[0] == 'v' || ver[0] == 'V')) ver = ver.substr(1);

    std::string bestUrl;
    int64_t bestSize = 0;
    std::string fallbackUrl;
    int64_t fallbackSize = 0;

    if (j.at("assets").isArray()) {
        for (const auto& a : j.at("assets").asArray()) {
            if (!a.isObject()) continue;
            std::string name = toLowerAscii(a.at("name").asString());
            std::string url = a.at("browser_download_url").asString();
            int64_t sz = a.at("size").asInt64(0);
            if (url.empty() || name.size() < 4) continue;
            if (name.compare(name.size() - 4, 4, ".exe") == 0) {
                if (name.find("setup") != std::string::npos) {
                    bestUrl = url;
                    bestSize = sz;
                    break;
                }
                if (fallbackUrl.empty()) {
                    fallbackUrl = url;
                    fallbackSize = sz;
                }
            }
        }
    }
    if (bestUrl.empty()) {
        bestUrl = fallbackUrl;
        bestSize = fallbackSize;
    }

    outInfo.tagName = tag;
    outInfo.version = ver;
    outInfo.notes = j.at("body").asString();
    outInfo.downloadUrl = bestUrl;
    outInfo.assetSize = bestSize;
    outHasUpdate = isNewerVersion(tag, currentVersion) && !bestUrl.empty();
    return true;
}

bool httpDownloadToFile(
    const std::string& url,
    int proxyPort,
    const std::wstring& destPath,
    std::function<void(int64_t downloaded, int64_t total)> onProgress,
    std::string& outErr
) {
    std::wstring tmpPath = destPath + L".tmp";
    bool ok = false;
    if (proxyPort > 0) {
        ok = winHttpDownloadOnce(url, proxyPort, tmpPath, onProgress, outErr);
    }
    if (!ok) {
        ok = winHttpDownloadOnce(url, 0, tmpPath, onProgress, outErr);
    }
    if (!ok) return false;
    if (!MoveFileExW(tmpPath.c_str(), destPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmpPath.c_str());
        outErr = "保存安装包失败";
        return false;
    }
    return true;
}

int tcpPing(const std::string& host, int port, int timeoutMs) {
    if (host.empty() || port <= 0 || port > 65535) return -1;

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* result = nullptr;
    std::string portStr = std::to_string(port);
    if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &result) != 0 || !result) {
        return -1;
    }

    auto t0 = std::chrono::steady_clock::now();
    int latency = -1;

    for (addrinfo* ptr = result; ptr != nullptr; ptr = ptr->ai_next) {
        SOCKET sock = socket(ptr->ai_family, ptr->ai_socktype, ptr->ai_protocol);
        if (sock == INVALID_SOCKET) continue;

        u_long nonBlocking = 1;
        ioctlsocket(sock, FIONBIO, &nonBlocking);

        int rc = connect(sock, ptr->ai_addr, static_cast<int>(ptr->ai_addrlen));
        bool connected = (rc == 0);
        if (!connected && WSAGetLastError() == WSAEWOULDBLOCK) {
            fd_set wfds, efds;
            FD_ZERO(&wfds);
            FD_ZERO(&efds);
            FD_SET(sock, &wfds);
            FD_SET(sock, &efds);
            timeval tv{};
            tv.tv_sec = timeoutMs / 1000;
            tv.tv_usec = (timeoutMs % 1000) * 1000;
            int sel = select(0, nullptr, &wfds, &efds, &tv);
            if (sel > 0 && FD_ISSET(sock, &wfds) && !FD_ISSET(sock, &efds)) {
                int soErr = 0;
                int optLen = sizeof(soErr);
                if (getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &optLen) == 0 && soErr == 0) {
                    connected = true;
                }
            }
        }
        closesocket(sock);
        if (connected) {
            auto t1 = std::chrono::steady_clock::now();
            latency = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
            if (latency < 1) latency = 1;
            break;
        }
    }

    freeaddrinfo(result);
    return latency;
}

int testRealProxyDelay(int mixedPort, const std::string& testUrl, int timeoutMs) {
    if (mixedPort <= 0) return -1;
    auto t0 = std::chrono::steady_clock::now();
    std::string body, err;
    int status = 0;
    bool ok = winHttpGetOnce(testUrl, mixedPort, timeoutMs, body, status, err);
    if (!ok || status < 200 || status >= 400) return -1;
    auto t1 = std::chrono::steady_clock::now();
    int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
    return ms < 1 ? 1 : ms;
}

bool httpGet(
    const std::string& url,
    int proxyPort,
    int timeoutMs,
    std::string& outBody,
    std::string& outErr
) {
    int status = 0;
    if (proxyPort > 0) {
        if (winHttpGetOnce(url, proxyPort, timeoutMs, outBody, status, outErr)) {
            return true;
        }
    }
    return winHttpGetOnce(url, 0, timeoutMs, outBody, status, outErr);
}

bool downloadRuleSets(
    const std::wstring& dataDir,
    int proxyPort,
    RuleSetPaths& outPaths,
    std::string& outErr
) {
    struct Entry {
        const wchar_t* fileName;
        const char* url;
    };
    const Entry items[] = {
        {L"geosite-private.srs", "https://raw.githubusercontent.com/SagerNet/sing-geosite/rule-set/geosite-private.srs"},
        {L"geosite-cn.srs", "https://raw.githubusercontent.com/SagerNet/sing-geosite/rule-set/geosite-cn.srs"},
        {L"geoip-cn.srs", "https://raw.githubusercontent.com/SagerNet/sing-geoip/rule-set/geoip-cn.srs"},
    };

    std::wstring rulesDir = dataDir + L"\\rules";
    CreateDirectoryW(rulesDir.c_str(), nullptr);

    std::string saved[3];
    for (int i = 0; i < 3; ++i) {
        std::string body, err;
        if (!httpGet(items[i].url, proxyPort, 20000, body, err)) {
            outErr = "下载 " + wideToUtf8(items[i].fileName) + " 失败: " + err;
            return false;
        }
        if (body.size() <= 100) {
            outErr = "下载的 " + wideToUtf8(items[i].fileName) + " 文件异常（过小）";
            return false;
        }
        std::wstring tmpPath = rulesDir + L"\\" + items[i].fileName + L".tmp";
        std::wstring dstPath = rulesDir + L"\\" + items[i].fileName;
        if (!writeUtf8File(tmpPath, body)) {
            outErr = "写入规则集临时文件失败";
            return false;
        }
        if (!MoveFileExW(tmpPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(tmpPath.c_str());
            outErr = "替换规则集文件失败";
            return false;
        }
        saved[i] = wideToUtf8(dstPath);
    }

    outPaths.geositePrivate = saved[0];
    outPaths.geositeCn = saved[1];
    outPaths.geoipCn = saved[2];
    return true;
}

std::wstring formatBytes(int64_t bytes) {
    if (bytes < 0) bytes = 0;
    wchar_t buf[64];
    if (bytes < 1024) {
        std::swprintf(buf, 64, L"%lld B", static_cast<long long>(bytes));
    } else if (bytes < 1024 * 1024) {
        std::swprintf(buf, 64, L"%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else if (bytes < 1024LL * 1024 * 1024) {
        std::swprintf(buf, 64, L"%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else {
        std::swprintf(buf, 64, L"%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

} // namespace NetTools

TrafficMonitor::~TrafficMonitor() {
    stop();
}

void TrafficMonitor::start(int clashApiPort, Callback cb) {
    stop();
    callback_ = std::move(cb);
    uint64_t gen = ++generation_;
    active_.store(true);
    thread_ = std::thread(&TrafficMonitor::runLoop, this, clashApiPort, gen);
}

void TrafficMonitor::stop() {
    active_.store(false);
    ++generation_;
    if (thread_.joinable()) {
        thread_.join();
    }
    if (callback_) {
        callback_(TrafficSnapshot{});
    }
}

void TrafficMonitor::runLoop(int port, uint64_t gen) {
    int64_t totalUp = 0;
    int64_t totalDown = 0;
    int retry = 0;

    while (active_.load() && generation_.load() == gen) {
        SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            continue;
        }

        DWORD rcvTimeout = 2500;
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcvTimeout), sizeof(rcvTimeout));
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&rcvTimeout), sizeof(rcvTimeout));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<u_short>(port));
        inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

        if (connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
            std::string req =
                "GET /traffic HTTP/1.1\r\n"
                "Host: 127.0.0.1:" + std::to_string(port) + "\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                "Sec-WebSocket-Version: 13\r\n\r\n";
            if (send(sock, req.c_str(), static_cast<int>(req.size()), 0) > 0) {
                std::string header;
                char ch = 0;
                while (header.size() < 4096 && recv(sock, &ch, 1, 0) == 1) {
                    header.push_back(ch);
                    if (header.size() >= 4 && header.compare(header.size() - 4, 4, "\r\n\r\n") == 0) {
                        break;
                    }
                }
                if (header.find("101") != std::string::npos) {
                    retry = 0;
                    while (active_.load() && generation_.load() == gen) {
                        uint8_t h2[2];
                        if (!recvExact(sock, h2, 2)) break;
                        uint8_t opcode = h2[0] & 0x0F;
                        bool masked = (h2[1] & 0x80) != 0;
                        uint64_t payloadLen = h2[1] & 0x7F;
                        if (payloadLen == 126) {
                            uint8_t ext[2];
                            if (!recvExact(sock, ext, 2)) break;
                            payloadLen = (static_cast<uint64_t>(ext[0]) << 8) | ext[1];
                        } else if (payloadLen == 127) {
                            uint8_t ext[8];
                            if (!recvExact(sock, ext, 8)) break;
                            payloadLen = 0;
                            for (int i = 0; i < 8; ++i) payloadLen = (payloadLen << 8) | ext[i];
                        }
                        if (payloadLen > 1024 * 1024) break;
                        uint8_t maskKey[4]{};
                        if (masked && !recvExact(sock, maskKey, 4)) break;
                        std::string payload(static_cast<size_t>(payloadLen), '\0');
                        if (payloadLen > 0 && !recvExact(sock, payload.data(), static_cast<size_t>(payloadLen))) break;
                        if (masked) {
                            for (size_t i = 0; i < payload.size(); ++i) payload[i] ^= maskKey[i % 4];
                        }
                        if (opcode == 0x8) break; // Close
                        if (opcode == 0x9) {      // Ping -> Pong
                            uint8_t pong[2] = {0x8A, 0x00};
                            send(sock, reinterpret_cast<const char*>(pong), 2, 0);
                            continue;
                        }
                        if (opcode == 0x1 || opcode == 0x0) {
                            JsonValue j;
                            if (JsonValue::parse(payload, j) && j.isObject()) {
                                int64_t up = j.at("up").asInt64(0);
                                int64_t down = j.at("down").asInt64(0);
                                totalUp += up;
                                totalDown += down;
                                if (callback_ && active_.load() && generation_.load() == gen) {
                                    TrafficSnapshot snap;
                                    snap.upBytesPerSec = up;
                                    snap.downBytesPerSec = down;
                                    snap.totalUpBytes = totalUp;
                                    snap.totalDownBytes = totalDown;
                                    callback_(snap);
                                }
                            }
                        }
                    }
                }
            }
        }
        closesocket(sock);
        if (!active_.load() || generation_.load() != gen) break;
        int waitMs = (retry++ == 0) ? 400 : 1500;
        for (int elapsed = 0; elapsed < waitMs && active_.load() && generation_.load() == gen; elapsed += 100) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

} // namespace mhbox
