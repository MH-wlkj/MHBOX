#include <windows.h>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "config_builder.h"
#include "models.h"
#include "uri_parser.h"

using namespace mhbox;

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* name, const std::string& detail = "") {
    if (cond) {
        ++g_passed;
        std::cout << "[PASS] " << name << "\n";
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << name;
        if (!detail.empty()) std::cerr << " -> " << detail;
        std::cerr << "\n";
    }
}

std::string base64Encode(const std::string& in) {
    static const char* kTable = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, valb = -6;
    for (unsigned char c : in) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(kTable[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(kTable[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

bool verifyWithSingBox(const std::string& json, const std::string& caseName) {
    const std::wstring coreExe = L"D:\\dev\\projects\\778proxy\\core\\windows\\sing-box.exe";
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    std::wstring cfgPath = std::wstring(tmpDir) + L"mhbox_native_test_" + std::to_wstring(nowMicros()) + L".json";
    if (!writeUtf8File(cfgPath, json)) {
        check(false, caseName.c_str(), "write temp config failed");
        return false;
    }

    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE hRead = nullptr, hWrite = nullptr;
    CreatePipe(&hRead, &hWrite, &sa, 0);
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;

    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + coreExe + L"\" check -c \"" + cfgPath + L"\"";
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    BOOL ok = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(hWrite);
    if (!ok) {
        CloseHandle(hRead);
        DeleteFileW(cfgPath.c_str());
        check(false, caseName.c_str(), "CreateProcessW sing-box.exe failed");
        return false;
    }

    std::string out;
    char buf[2048];
    DWORD got = 0;
    while (ReadFile(hRead, buf, sizeof(buf), &got, nullptr) && got > 0) {
        out.append(buf, got);
    }
    WaitForSingleObject(pi.hProcess, 10000);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(hRead);
    DeleteFileW(cfgPath.c_str());

    std::string upper = out;
    for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    bool noWarn = (upper.find("WARN") == std::string::npos);
    bool pass = (exitCode == 0 && noWarn);
    check(pass, caseName.c_str(), pass ? "" : ("exit=" + std::to_string(exitCode) + " out=" + out));
    return pass;
}

} // namespace

int main() {
    SetConsoleOutputCP(CP_UTF8);

    const std::string vlessUri =
        "vless://11111111-1111-1111-1111-111111111111@vless.example.com:443"
        "?encryption=none&flow=xtls-rprx-vision-udp443&security=reality"
        "&sni=www.microsoft.com&pbk=AbCdEfGhIjKlMnOpQrStUvWxYz0123456789abcdef0"
        "&sid=01234567&insecure=1#HK-Reality";

    JsonValue vmessObj = JsonValue::makeObject();
    vmessObj["v"] = "2";
    vmessObj["ps"] = "JP-VMess";
    vmessObj["add"] = "vmess.example.com";
    vmessObj["port"] = "443";
    vmessObj["id"] = "22222222-2222-2222-2222-222222222222";
    vmessObj["aid"] = "0";
    vmessObj["scy"] = "auto";
    vmessObj["net"] = "ws";
    vmessObj["host"] = "cdn.example.com";
    vmessObj["path"] = "/ray";
    vmessObj["tls"] = "tls";
    const std::string vmessUri = "vmess://" + base64Encode(vmessObj.dump(0));

    const std::string trojanUri = "trojan://secret@trojan.example.com:443?sni=trojan.example.com#SG-Trojan";
    const std::string ssSip002 = "ss://" + base64Encode("aes-256-gcm:ss-pass") + "@ss.example.com:8388#US-SS";
    const std::string ssLegacy = "ss://" + base64Encode("chacha20-ietf-poly1305:leg-pass@ss2.example.com:9000") + "#Legacy-SS";
    const std::string hy2Uri = "hy2://hy2-pass@hy2.example.com:8443?peer=alt.example.com&obfs=salamander&obfs-password=op#KR-HY2";

    auto nVless = UriParser::parseSingle(vlessUri);
    check(nVless.has_value() && nVless->protocol == ProxyProtocol::Vless &&
              nVless->params.at("flow").asString() == "xtls-rprx-vision" &&
              nVless->params.at("allowInsecure").asBool() == true,
          "UriParser VLESS Reality flow normalization & insecure=1");

    auto nVmess = UriParser::parseSingle(vmessUri);
    check(nVmess.has_value() && nVmess->protocol == ProxyProtocol::Vmess && nVmess->name == "JP-VMess",
          "UriParser VMess WS+TLS");

    auto nTrojan = UriParser::parseSingle(trojanUri);
    check(nTrojan.has_value() && nTrojan->protocol == ProxyProtocol::Trojan, "UriParser Trojan");

    auto nSs1 = UriParser::parseSingle(ssSip002);
    auto nSs2 = UriParser::parseSingle(ssLegacy);
    check(nSs1.has_value() && nSs2.has_value() && nSs2->port == 9000, "UriParser Shadowsocks SIP002 & Legacy");

    auto nHy2 = UriParser::parseSingle(hy2Uri);
    check(nHy2.has_value() && nHy2->params.at("sni").asString() == "alt.example.com", "UriParser Hysteria2 peer -> sni");

    auto nV6 = UriParser::parseSingle("vless://11111111-1111-1111-1111-111111111111@[2001:db8::1]:443?security=tls#IPv6");
    check(nV6.has_value() && nV6->server == "2001:db8::1", "UriParser IPv6 bracket strip");

    std::string subPlain = vlessUri + "\n" + vmessUri + "\n" + trojanUri + "\n" + ssSip002 + "\n" + hy2Uri;
    auto subNodes = UriParser::parseMany(base64Encode(subPlain), "测试订阅");
    check(subNodes.size() == 5, "UriParser Base64 multi-line subscription");

    // 状态序列化往返 & 旧版 tun 迁移
    JsonValue legacy = JsonValue::makeObject();
    legacy["routingMode"] = "tun";
    auto mig = AppSettings::fromJson(legacy);
    check(mig.routingMode == GlobalRoutingMode::Config && mig.tunMode == true, "AppSettings legacy tun migration");

    AppState st;
    st.nodes.push_back(*nVless);
    st.selectedNodeId = nVless->id;
    st.rules.push_back(RoutingRule{"r1", RuleType::IpCidr, "1.2.3.4", RulePolicy::Direct, true});
    JsonValue roundJson;
    bool parsedOk = JsonValue::parse(st.toJson().dump(2), roundJson);
    auto st2 = AppState::fromJson(roundJson);
    check(parsedOk && st2.nodes.size() == 1 && st2.selectedNodeId == st.selectedNodeId && st2.rules.size() == 2,
          "AppState JSON round-trip");

    // 真实调用 sing-box.exe check 校验全部协议、路由模式、TUN 协议栈与 CN 规则集
    RuleSetPaths rs;
    rs.geositePrivate = "D:/dev/projects/778proxy/core/windows/rules/geosite-private.srs";
    rs.geositeCn = "D:/dev/projects/778proxy/core/windows/rules/geosite-cn.srs";
    rs.geoipCn = "D:/dev/projects/778proxy/core/windows/rules/geoip-cn.srs";

    std::vector<ProxyNode> allNodes = {*nVless, *nVmess, *nTrojan, *nSs1, *nHy2};
    auto rules = RoutingRule::defaultPreset();
    rules.push_back(RoutingRule{"u_ip", RuleType::IpCidr, "1.2.3.4", RulePolicy::Direct, true});

    for (const auto& node : allNodes) {
        for (auto mode : {GlobalRoutingMode::Config, GlobalRoutingMode::Proxy, GlobalRoutingMode::Direct}) {
            AppSettings s;
            s.routingMode = mode;
            std::string json = SingBoxConfigBuilder::buildJson(&node, s, rules, &rs);
            verifyWithSingBox(json, "Check " + protocolToName(node.protocol) + " mode=" + routingModeToName(mode));
        }
    }

    for (auto stack : {TunStack::Mixed, TunStack::System, TunStack::Gvisor}) {
        AppSettings s;
        s.routingMode = GlobalRoutingMode::Config;
        s.tunMode = true;
        s.tunStack = stack;
        std::string json = SingBoxConfigBuilder::buildJson(&(*nVless), s, rules, &rs);
        verifyWithSingBox(json, "Check TUN stack=" + tunStackToName(stack));
    }

    // 验证 Reality 缺省 fp 自动补全 chrome uTLS
    auto cfg = SingBoxConfigBuilder::build(&(*nVless), AppSettings{}, rules, &rs);
    const auto& out0 = cfg.at("outbounds").asArray().at(0);
    check(out0.at("tls").at("utls").at("fingerprint").asString() == "chrome",
          "Reality default uTLS fingerprint chrome");

    // 验证 WS 强制 ALPN 为 http/1.1（即使链接带 h2,http/1.1）与 gRPC 强制 h2
    auto nWsH2 = UriParser::parseSingle(
        "vless://11111111-1111-1111-1111-111111111111@ws.example.com:443"
        "?alpn=h2%2Chttp%2F1.1&encryption=none&fp=chrome&host=&path=%2F&security=tls&sni=&type=ws#WS-H2");
    check(nWsH2.has_value(), "Parse VLESS WS with h2 alpn");
    if (nWsH2.has_value()) {
        auto wsCfg = SingBoxConfigBuilder::build(&(*nWsH2), AppSettings{}, rules, &rs);
        const auto& wsAlpn = wsCfg.at("outbounds").asArray().at(0).at("tls").at("alpn").asArray();
        check(wsAlpn.size() == 1 && wsAlpn[0].asString() == "http/1.1", "WS forces ALPN http/1.1");
        verifyWithSingBox(wsCfg.dump(2), "Check VLESS WS ALPN http/1.1");
    }

    auto nGrpc = UriParser::parseSingle(
        "vless://11111111-1111-1111-1111-111111111111@grpc.example.com:443"
        "?alpn=http%2F1.1&encryption=none&fp=chrome&security=tls&serviceName=gun&type=grpc#GRPC");
    check(nGrpc.has_value(), "Parse VLESS gRPC");
    if (nGrpc.has_value()) {
        auto grpcCfg = SingBoxConfigBuilder::build(&(*nGrpc), AppSettings{}, rules, &rs);
        const auto& gAlpn = grpcCfg.at("outbounds").asArray().at(0).at("tls").at("alpn").asArray();
        check(gAlpn.size() == 1 && gAlpn[0].asString() == "h2", "gRPC forces ALPN h2");
        verifyWithSingBox(grpcCfg.dump(2), "Check VLESS gRPC ALPN h2");
    }

    // 验证两跳链式代理与环路保护
    if (nVless.has_value() && nTrojan.has_value() && nHy2.has_value()) {
        ProxyNode h0 = *nVless; h0.id = "hop0"; h0.detourNodeId = "";
        ProxyNode h1 = *nTrojan; h1.id = "hop1"; h1.detourNodeId = "hop0";
        ProxyNode h2 = *nHy2; h2.id = "hop2"; h2.detourNodeId = "hop1";
        std::vector<ProxyNode> chainNodes = {h0, h1, h2};
        AppSettings ps; ps.routingMode = GlobalRoutingMode::Proxy;
        auto chainCfg = SingBoxConfigBuilder::build(&h2, ps, rules, nullptr, "", &chainNodes);
        const auto& obs = chainCfg.at("outbounds").asArray();
        check(obs.size() == 4 && obs[0].at("tag").asString() == "chain_0" &&
              obs[1].at("detour").asString() == "chain_0" &&
              obs[2].at("detour").asString() == "chain_1",
              "Chain 2-hop outbound detour order");
        verifyWithSingBox(chainCfg.dump(2), "Check Chain 2-hop");
    }

    // 验证窗口尺寸持久化字段与旧版 JSON 兼容性
    {
        AppSettings defS;
        check(defS.windowWidth == 0 && defS.windowHeight == 0, "Default window size is 0");
        defS.windowWidth = 520;
        defS.windowHeight = 780;
        AppSettings roundTrip = AppSettings::fromJson(defS.toJson());
        check(roundTrip.windowWidth == 520 && roundTrip.windowHeight == 780, "Window size round-trip");
        JsonValue legacyJson;
        JsonValue::parse("{\"mixedPort\":17780}", legacyJson);
        AppSettings legacy = AppSettings::fromJson(legacyJson);
        check(legacy.windowWidth == 0 && legacy.windowHeight == 0, "Legacy JSON defaults window size to 0");
        check(legacy.windowLayoutVer == 0 && defS.windowLayoutVer == 2, "Window layout version defaults & legacy migration");
    }

    // 验证 SOCKS5 IP:端口:用户名:密码、socks5:// 解析及 VLESS -> SOCKS5 链式配置
    {
        auto s5a = UriParser::parseSocks5Line("1.2.3.4:1080:user01:pass:with:colon");
        check(s5a.has_value() && s5a->protocol == ProxyProtocol::Socks5 &&
              s5a->server == "1.2.3.4" && s5a->port == 1080 &&
              s5a->params.at("username").asString() == "user01" &&
              s5a->params.at("password").asString() == "pass:with:colon",
              "Parse SOCKS5 IP:port:user:pass (colon in password)");

        auto s5b = UriParser::parseSingle("socks5://u:p@5.6.7.8:1080#US-S5");
        check(s5b.has_value() && s5b->protocol == ProxyProtocol::Socks5 &&
              s5b->name == "US-S5" && s5b->server == "5.6.7.8" &&
              s5b->port == 1080 &&
              s5b->params.at("username").asString() == "u" &&
              s5b->params.at("password").asString() == "p",
              "Parse socks5:// URI");

        auto s5List = UriParser::parseMany("1.2.3.4:1080:u1:p1\n9.9.9.9:1088");
        check(s5List.size() == 2 && s5List[0].protocol == ProxyProtocol::Socks5 &&
              s5List[1].port == 1088,
              "Parse multi-line bare SOCKS5 list");

        if (s5a.has_value() && nVless.has_value()) {
            AppSettings ps;
            ps.routingMode = GlobalRoutingMode::Proxy;
            auto directS5Cfg = SingBoxConfigBuilder::build(&(*s5a), ps, rules, nullptr);
            verifyWithSingBox(directS5Cfg.dump(2), "Check direct SOCKS5");

            ProxyNode front = *nVless;
            front.id = "front_vless";
            front.detourNodeId = "";
            ProxyNode landing = *s5a;
            landing.id = "land_s5";
            landing.detourNodeId = "front_vless";
            std::vector<ProxyNode> all = {front, landing};
            auto chainS5Cfg = SingBoxConfigBuilder::build(&landing, ps, rules, nullptr, "", &all);
            const auto& obs = chainS5Cfg.at("outbounds").asArray();
            check(obs.size() == 3 && obs[0].at("tag").asString() == "chain_0" &&
                  obs[1].at("type").asString() == "socks" &&
                  obs[1].at("detour").asString() == "chain_0",
                  "VLESS -> SOCKS5 chain outbound order");
            verifyWithSingBox(chainS5Cfg.dump(2), "Check VLESS -> SOCKS5 chain");
        }
    }

    std::cout << "\nSummary: " << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
