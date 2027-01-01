#pragma once

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include "json_lite.h"

namespace mhbox {

inline std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

inline std::string wideToUtf8(const std::wstring& s) {
    if (s.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len, nullptr, nullptr);
    return out;
}

inline std::string trimAscii(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

inline std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

inline std::string replaceChar(std::string s, char from, char to) {
    for (char& c : s) {
        if (c == from) c = to;
    }
    return s;
}

inline std::string nowIso8601() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d.%03d",
                  st.wYear, st.wMonth, st.wDay,
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    return buf;
}

inline int64_t nowMicros() {
    using namespace std::chrono;
    return duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
}

inline bool readUtf8File(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 64LL * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    if (sz.QuadPart > 0) {
        DWORD total = 0;
        while (total < static_cast<DWORD>(sz.QuadPart)) {
            DWORD got = 0;
            if (!ReadFile(h, out.data() + total, static_cast<DWORD>(sz.QuadPart) - total, &got, nullptr) || got == 0) {
                break;
            }
            total += got;
        }
        out.resize(total);
    }
    CloseHandle(h);
    return true;
}

inline bool writeUtf8File(const std::wstring& path, const std::string& content) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                           nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD total = 0;
    bool ok = true;
    while (total < static_cast<DWORD>(content.size())) {
        DWORD wrote = 0;
        if (!WriteFile(h, content.data() + total, static_cast<DWORD>(content.size()) - total, &wrote, nullptr) || wrote == 0) {
            ok = false;
            break;
        }
        total += wrote;
    }
    CloseHandle(h);
    return ok;
}

enum class ProxyProtocol {
    Vless,
    Vmess,
    Trojan,
    Shadowsocks,
    Hysteria2,
    Socks5
};

inline std::string protocolToName(ProxyProtocol p) {
    switch (p) {
    case ProxyProtocol::Vless: return "vless";
    case ProxyProtocol::Vmess: return "vmess";
    case ProxyProtocol::Trojan: return "trojan";
    case ProxyProtocol::Shadowsocks: return "shadowsocks";
    case ProxyProtocol::Hysteria2: return "hysteria2";
    case ProxyProtocol::Socks5: return "socks5";
    }
    return "vless";
}

inline ProxyProtocol protocolFromName(const std::string& raw) {
    std::string l = toLowerAscii(raw);
    if (l == "vmess") return ProxyProtocol::Vmess;
    if (l == "trojan") return ProxyProtocol::Trojan;
    if (l == "shadowsocks" || l == "ss") return ProxyProtocol::Shadowsocks;
    if (l == "hysteria2" || l == "hy2") return ProxyProtocol::Hysteria2;
    if (l == "socks5" || l == "socks") return ProxyProtocol::Socks5;
    return ProxyProtocol::Vless;
}

inline std::wstring protocolShortLabel(ProxyProtocol p) {
    switch (p) {
    case ProxyProtocol::Vless: return L"VLESS";
    case ProxyProtocol::Vmess: return L"VMESS";
    case ProxyProtocol::Trojan: return L"TROJAN";
    case ProxyProtocol::Shadowsocks: return L"SS";
    case ProxyProtocol::Hysteria2: return L"HY2";
    case ProxyProtocol::Socks5: return L"SOCKS5";
    }
    return L"VLESS";
}

inline COLORREF protocolBadgeColor(ProxyProtocol p) {
    switch (p) {
    case ProxyProtocol::Vless: return RGB(0, 122, 255);
    case ProxyProtocol::Vmess: return RGB(88, 86, 214);
    case ProxyProtocol::Trojan: return RGB(52, 199, 89);
    case ProxyProtocol::Shadowsocks: return RGB(255, 149, 0);
    case ProxyProtocol::Hysteria2: return RGB(255, 45, 85);
    case ProxyProtocol::Socks5: return RGB(0, 168, 150);
    }
    return RGB(0, 122, 255);
}

enum class GlobalRoutingMode {
    Config,
    Proxy,
    Direct
};

inline std::string routingModeToName(GlobalRoutingMode m) {
    switch (m) {
    case GlobalRoutingMode::Config: return "config";
    case GlobalRoutingMode::Proxy: return "proxy";
    case GlobalRoutingMode::Direct: return "direct";
    }
    return "config";
}

inline GlobalRoutingMode routingModeFromName(const std::string& raw) {
    std::string l = toLowerAscii(raw);
    if (l == "proxy") return GlobalRoutingMode::Proxy;
    if (l == "direct") return GlobalRoutingMode::Direct;
    return GlobalRoutingMode::Config;
}

inline std::wstring routingModeLabel(GlobalRoutingMode m) {
    switch (m) {
    case GlobalRoutingMode::Config: return L"配置";
    case GlobalRoutingMode::Proxy: return L"代理";
    case GlobalRoutingMode::Direct: return L"直连";
    }
    return L"配置";
}

inline std::wstring routingModeDesc(GlobalRoutingMode m) {
    switch (m) {
    case GlobalRoutingMode::Config: return L"根据规则与国内分流自动判断";
    case GlobalRoutingMode::Proxy: return L"全部流量走选中节点（含国内）";
    case GlobalRoutingMode::Direct: return L"全部流量本地直连";
    }
    return L"";
}

enum class TunStack {
    Mixed,
    System,
    Gvisor
};

inline std::string tunStackToName(TunStack s) {
    switch (s) {
    case TunStack::Mixed: return "mixed";
    case TunStack::System: return "system";
    case TunStack::Gvisor: return "gvisor";
    }
    return "mixed";
}

inline TunStack tunStackFromName(const std::string& raw) {
    std::string l = toLowerAscii(raw);
    if (l == "system") return TunStack::System;
    if (l == "gvisor") return TunStack::Gvisor;
    return TunStack::Mixed;
}

inline std::wstring tunStackLabel(TunStack s) {
    switch (s) {
    case TunStack::Mixed: return L"混合 (Mixed)";
    case TunStack::System: return L"系统 (System)";
    case TunStack::Gvisor: return L"gVisor";
    }
    return L"混合 (Mixed)";
}

enum class AppThemeMode {
    System,
    Light,
    Dark
};

inline std::string themeModeToName(AppThemeMode t) {
    switch (t) {
    case AppThemeMode::System: return "system";
    case AppThemeMode::Light: return "light";
    case AppThemeMode::Dark: return "dark";
    }
    return "system";
}

inline AppThemeMode themeModeFromName(const std::string& raw) {
    std::string l = toLowerAscii(raw);
    if (l == "light") return AppThemeMode::Light;
    if (l == "dark") return AppThemeMode::Dark;
    return AppThemeMode::System;
}

inline std::wstring themeModeLabel(AppThemeMode t) {
    switch (t) {
    case AppThemeMode::System: return L"跟随系统";
    case AppThemeMode::Light: return L"浅色";
    case AppThemeMode::Dark: return L"深色";
    }
    return L"跟随系统";
}

enum class RuleType {
    Domain,
    DomainSuffix,
    DomainKeyword,
    IpCidr
};

inline std::string ruleTypeToName(RuleType t) {
    switch (t) {
    case RuleType::Domain: return "domain";
    case RuleType::DomainSuffix: return "domainSuffix";
    case RuleType::DomainKeyword: return "domainKeyword";
    case RuleType::IpCidr: return "ipCidr";
    }
    return "domainSuffix";
}

inline std::string ruleTypeLabel(RuleType t) {
    switch (t) {
    case RuleType::Domain: return "DOMAIN";
    case RuleType::DomainSuffix: return "DOMAIN-SUFFIX";
    case RuleType::DomainKeyword: return "DOMAIN-KEYWORD";
    case RuleType::IpCidr: return "IP-CIDR";
    }
    return "DOMAIN-SUFFIX";
}

inline std::string ruleTypeSingBoxField(RuleType t) {
    switch (t) {
    case RuleType::Domain: return "domain";
    case RuleType::DomainSuffix: return "domain_suffix";
    case RuleType::DomainKeyword: return "domain_keyword";
    case RuleType::IpCidr: return "ip_cidr";
    }
    return "domain_suffix";
}

inline RuleType ruleTypeFromName(const std::string& raw) {
    if (raw == "domain" || raw == "DOMAIN") return RuleType::Domain;
    if (raw == "domainKeyword" || raw == "DOMAIN-KEYWORD") return RuleType::DomainKeyword;
    if (raw == "ipCidr" || raw == "IP-CIDR") return RuleType::IpCidr;
    return RuleType::DomainSuffix;
}

inline std::string normalizeRuleValue(RuleType type, const std::string& raw) {
    std::string trimmed = trimAscii(raw);
    if (trimmed.empty()) return "";
    if (type == RuleType::IpCidr) {
        if (trimmed.find('/') != std::string::npos) return trimmed;
        return (trimmed.find(':') != std::string::npos) ? (trimmed + "/128") : (trimmed + "/32");
    }
    return toLowerAscii(trimmed);
}

enum class RulePolicy {
    Proxy,
    Direct,
    Reject
};

inline std::string rulePolicyToName(RulePolicy p) {
    switch (p) {
    case RulePolicy::Proxy: return "proxy";
    case RulePolicy::Direct: return "direct";
    case RulePolicy::Reject: return "reject";
    }
    return "direct";
}

inline RulePolicy rulePolicyFromName(const std::string& raw) {
    std::string l = toLowerAscii(raw);
    if (l == "proxy") return RulePolicy::Proxy;
    if (l == "reject") return RulePolicy::Reject;
    return RulePolicy::Direct;
}

inline std::wstring rulePolicyLabel(RulePolicy p) {
    switch (p) {
    case RulePolicy::Proxy: return L"代理";
    case RulePolicy::Direct: return L"直连";
    case RulePolicy::Reject: return L"拒绝";
    }
    return L"直连";
}

struct ProxyNode {
    std::string id;
    std::string name;
    ProxyProtocol protocol = ProxyProtocol::Vless;
    std::string server;
    int port = 443;
    std::string group = "本地节点";
    std::string rawUri;
    JsonValue params = JsonValue::makeObject();
    std::optional<int> latencyMs;
    std::string detourNodeId;
    std::string createdAt;

    JsonValue toJson() const {
        JsonValue j = JsonValue::makeObject();
        j["id"] = id;
        j["name"] = name;
        j["protocol"] = protocolToName(protocol);
        j["server"] = server;
        j["port"] = port;
        j["group"] = group;
        j["rawUri"] = rawUri;
        j["params"] = params.isObject() ? params : JsonValue::makeObject();
        if (latencyMs.has_value()) {
            j["latencyMs"] = *latencyMs;
        } else {
            j["latencyMs"] = nullptr;
        }
        if (detourNodeId.empty()) {
            j["detourNodeId"] = nullptr;
        } else {
            j["detourNodeId"] = detourNodeId;
        }
        j["createdAt"] = createdAt.empty() ? nowIso8601() : createdAt;
        return j;
    }

    static ProxyNode fromJson(const JsonValue& j) {
        ProxyNode n;
        n.id = j.at("id").asString();
        n.name = j.at("name").asString("未命名节点");
        n.protocol = protocolFromName(j.at("protocol").asString("vless"));
        n.server = j.at("server").asString();
        n.port = j.at("port").asInt(443);
        n.group = j.at("group").asString("本地节点");
        n.rawUri = j.at("rawUri").asString();
        if (j.at("params").isObject()) {
            n.params = j.at("params");
        }
        if (j.at("latencyMs").isNumber()) {
            n.latencyMs = j.at("latencyMs").asInt();
        }
        if (j.at("detourNodeId").isString()) {
            n.detourNodeId = trimAscii(j.at("detourNodeId").asString());
        }
        n.createdAt = j.at("createdAt").asString(nowIso8601());
        return n;
    }
};

struct Subscription {
    std::string id;
    std::string name;
    std::string url;
    std::string updatedAt;
    int nodeCount = 0;

    JsonValue toJson() const {
        JsonValue j = JsonValue::makeObject();
        j["id"] = id;
        j["name"] = name;
        j["url"] = url;
        if (updatedAt.empty()) j["updatedAt"] = nullptr;
        else j["updatedAt"] = updatedAt;
        j["nodeCount"] = nodeCount;
        return j;
    }

    static Subscription fromJson(const JsonValue& j) {
        Subscription s;
        s.id = j.at("id").asString();
        s.name = j.at("name").asString("未命名订阅");
        s.url = j.at("url").asString();
        if (j.at("updatedAt").isString()) s.updatedAt = j.at("updatedAt").asString();
        s.nodeCount = j.at("nodeCount").asInt(0);
        return s;
    }
};

struct RoutingRule {
    std::string id;
    RuleType type = RuleType::DomainSuffix;
    std::string value;
    RulePolicy policy = RulePolicy::Direct;
    bool enabled = true;

    JsonValue toJson() const {
        JsonValue j = JsonValue::makeObject();
        j["id"] = id;
        j["type"] = ruleTypeToName(type);
        j["value"] = value;
        j["policy"] = rulePolicyToName(policy);
        j["enabled"] = enabled;
        return j;
    }

    static RoutingRule fromJson(const JsonValue& j) {
        RoutingRule r;
        r.id = j.at("id").asString();
        r.type = ruleTypeFromName(j.at("type").asString("domainSuffix"));
        r.value = j.at("value").asString();
        r.policy = rulePolicyFromName(j.at("policy").asString("direct"));
        r.enabled = j.has("enabled") ? j.at("enabled").asBool(true) : true;
        return r;
    }

    static std::vector<RoutingRule> defaultPreset() {
        return {
            RoutingRule{"preset_ad_sample", RuleType::DomainSuffix, "doubleclick.net", RulePolicy::Reject, true}
        };
    }
};

struct AppSettings {
    GlobalRoutingMode routingMode = GlobalRoutingMode::Config;
    bool tunMode = false;
    int mixedPort = 17780;
    int clashApiPort = 17781;
    bool autoSystemProxy = true;
    bool bypassCn = true;
    bool verboseLog = false;
    bool minimizeToTray = true;
    bool lightweightMode = true;
    bool autoConnectOnStartup = false;
    bool launchAtStartup = false;
    std::string testUrl = "http://cp.cloudflare.com/generate_204";
    AppThemeMode themeMode = AppThemeMode::Light;
    TunStack tunStack = TunStack::Mixed;
    bool tunStrictRoute = true;
    int tunMtu = 9000;
    // 记住用户上次调整的 96-DPI 逻辑客户区宽高（0 表示使用屏幕自适应默认值）
    int windowWidth = 0;
    int windowHeight = 0;
    // 窗口默认尺寸代次（2 = v1.2.2 宽屏 720x760，用于平滑升级老用户旧尺寸）
    int windowLayoutVer = 2;

    JsonValue toJson() const {
        JsonValue j = JsonValue::makeObject();
        j["routingMode"] = routingModeToName(routingMode);
        j["tunMode"] = tunMode;
        j["mixedPort"] = mixedPort;
        j["clashApiPort"] = clashApiPort;
        j["autoSystemProxy"] = autoSystemProxy;
        j["bypassCn"] = bypassCn;
        j["verboseLog"] = verboseLog;
        j["minimizeToTray"] = minimizeToTray;
        j["lightweightMode"] = lightweightMode;
        j["autoConnectOnStartup"] = autoConnectOnStartup;
        j["launchAtStartup"] = launchAtStartup;
        j["testUrl"] = testUrl;
        j["themeMode"] = themeModeToName(themeMode);
        j["tunStack"] = tunStackToName(tunStack);
        j["tunStrictRoute"] = tunStrictRoute;
        j["tunMtu"] = tunMtu;
        j["windowWidth"] = windowWidth;
        j["windowHeight"] = windowHeight;
        j["windowLayoutVer"] = windowLayoutVer;
        return j;
    }

    static AppSettings fromJson(const JsonValue& j) {
        AppSettings s;
        std::string rawMode = j.at("routingMode").asString("config");
        // 向后兼容旧版 state.json：routingMode='tun' 迁移为 config + tunMode=true
        bool isLegacyTun = (toLowerAscii(rawMode) == "tun");
        s.routingMode = isLegacyTun ? GlobalRoutingMode::Config : routingModeFromName(rawMode);
        s.tunMode = isLegacyTun ? true : (j.has("tunMode") ? j.at("tunMode").asBool(false) : false);
        s.mixedPort = j.at("mixedPort").asInt(17780);
        s.clashApiPort = j.at("clashApiPort").asInt(17781);
        s.autoSystemProxy = j.has("autoSystemProxy") ? j.at("autoSystemProxy").asBool(true) : true;
        s.bypassCn = j.has("bypassCn") ? j.at("bypassCn").asBool(true) : true;
        s.verboseLog = j.has("verboseLog") ? j.at("verboseLog").asBool(false) : false;
        s.minimizeToTray = j.has("minimizeToTray") ? j.at("minimizeToTray").asBool(true) : true;
        s.lightweightMode = j.has("lightweightMode") ? j.at("lightweightMode").asBool(true) : true;
        s.autoConnectOnStartup = j.has("autoConnectOnStartup") ? j.at("autoConnectOnStartup").asBool(false) : false;
        s.launchAtStartup = j.has("launchAtStartup") ? j.at("launchAtStartup").asBool(false) : false;
        s.testUrl = j.at("testUrl").asString("http://cp.cloudflare.com/generate_204");
        s.themeMode = themeModeFromName(j.at("themeMode").asString("light"));
        s.tunStack = tunStackFromName(j.at("tunStack").asString("mixed"));
        s.tunStrictRoute = j.has("tunStrictRoute") ? j.at("tunStrictRoute").asBool(true) : true;
        s.tunMtu = j.at("tunMtu").asInt(9000);
        s.windowWidth = j.at("windowWidth").asInt(0);
        s.windowHeight = j.at("windowHeight").asInt(0);
        s.windowLayoutVer = j.at("windowLayoutVer").asInt(0);
        return s;
    }
};

struct RuleSetPaths {
    std::string geositePrivate;
    std::string geositeCn;
    std::string geoipCn;

    bool isReady() const {
        return !geositePrivate.empty() && !geositeCn.empty() && !geoipCn.empty();
    }
};

struct TrafficSnapshot {
    int64_t upBytesPerSec = 0;
    int64_t downBytesPerSec = 0;
    int64_t totalUpBytes = 0;
    int64_t totalDownBytes = 0;
};

struct AppState {
    std::string selectedNodeId;
    AppSettings settings;
    std::vector<ProxyNode> nodes;
    std::vector<Subscription> subscriptions;
    std::vector<RoutingRule> rules = RoutingRule::defaultPreset();

    JsonValue toJson() const {
        JsonValue j = JsonValue::makeObject();
        if (selectedNodeId.empty()) j["selectedNodeId"] = nullptr;
        else j["selectedNodeId"] = selectedNodeId;
        j["settings"] = settings.toJson();

        JsonValue arrNodes = JsonValue::makeArray();
        for (const auto& n : nodes) arrNodes.push_back(n.toJson());
        j["nodes"] = std::move(arrNodes);

        JsonValue arrSubs = JsonValue::makeArray();
        for (const auto& s : subscriptions) arrSubs.push_back(s.toJson());
        j["subscriptions"] = std::move(arrSubs);

        JsonValue arrRules = JsonValue::makeArray();
        for (const auto& r : rules) arrRules.push_back(r.toJson());
        j["rules"] = std::move(arrRules);
        return j;
    }

    static AppState fromJson(const JsonValue& j) {
        AppState st;
        if (j.at("selectedNodeId").isString()) {
            st.selectedNodeId = j.at("selectedNodeId").asString();
        }
        if (j.at("settings").isObject()) {
            st.settings = AppSettings::fromJson(j.at("settings"));
        }
        if (j.at("nodes").isArray()) {
            for (const auto& item : j.at("nodes").asArray()) {
                if (item.isObject()) st.nodes.push_back(ProxyNode::fromJson(item));
            }
        }
        if (j.at("subscriptions").isArray()) {
            for (const auto& item : j.at("subscriptions").asArray()) {
                if (item.isObject()) st.subscriptions.push_back(Subscription::fromJson(item));
            }
        }
        if (j.has("rules") && j.at("rules").isArray()) {
            st.rules.clear();
            for (const auto& item : j.at("rules").asArray()) {
                if (item.isObject()) st.rules.push_back(RoutingRule::fromJson(item));
            }
        } else {
            st.rules = RoutingRule::defaultPreset();
        }
        return st;
    }
};

inline AppState loadStateFromFile(const std::wstring& path) {
    std::string raw;
    if (!readUtf8File(path, raw)) return AppState{};
    JsonValue j;
    if (!JsonValue::parse(raw, j) || !j.isObject()) return AppState{};
    return AppState::fromJson(j);
}

inline bool saveStateToFile(const std::wstring& path, const AppState& state) {
    return writeUtf8File(path, state.toJson().dump(2));
}

} // namespace mhbox
