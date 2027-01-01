#include "config_builder.h"

#include <set>

namespace mhbox {

namespace {

JsonValue splitCsvArray(const std::string& raw) {
    JsonValue arr = JsonValue::makeArray();
    size_t start = 0;
    while (start < raw.size()) {
        size_t comma = raw.find(',', start);
        std::string item = trimAscii(comma == std::string::npos ? raw.substr(start) : raw.substr(start, comma - start));
        if (!item.empty()) arr.push_back(item);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return arr;
}

JsonValue buildTls(const ProxyNode& node, bool forceEnable) {
    const JsonValue& p = node.params;
    std::string security = toLowerAscii(p.at("security").asString());
    bool isReality = (security == "reality");
    if (!forceEnable && !isReality) return JsonValue(nullptr);

    std::string sni = p.at("sni").asString();
    std::string rawTransport = (node.protocol == ProxyProtocol::Vmess)
        ? p.at("net").asString("tcp")
        : p.at("type").asString("tcp");
    std::string transportType = toLowerAscii(rawTransport);
    std::string wsHost = p.at("host").asString();

    std::string effectiveSni = sni;
    if (effectiveSni.empty()) {
        if ((transportType == "ws" || transportType == "grpc" || transportType == "httpupgrade") && !wsHost.empty()) {
            effectiveSni = wsHost;
        } else {
            effectiveSni = node.server;
        }
    }

    JsonValue tls = JsonValue::makeObject();
    tls["enabled"] = true;
    tls["server_name"] = effectiveSni;

    if (p.at("allowInsecure").asBool(false)) {
        tls["insecure"] = true;
    }

    if (transportType == "ws" || transportType == "httpupgrade") {
        // WebSocket/HTTPUpgrade 必须使用 HTTP/1.1，防止 h2 协商导致服务端 EOF
        JsonValue arr = JsonValue::makeArray();
        arr.push_back("http/1.1");
        tls["alpn"] = std::move(arr);
    } else if (transportType == "grpc") {
        // gRPC 必须使用 HTTP/2
        JsonValue arr = JsonValue::makeArray();
        arr.push_back("h2");
        tls["alpn"] = std::move(arr);
    } else {
        std::string alpn = p.at("alpn").asString();
        if (!alpn.empty()) {
            JsonValue arr = splitCsvArray(alpn);
            if (!arr.asArray().empty()) tls["alpn"] = std::move(arr);
        }
    }

    std::string fp = trimAscii(p.at("fp").asString());
    if (!fp.empty()) {
        JsonValue utls = JsonValue::makeObject();
        utls["enabled"] = true;
        utls["fingerprint"] = fp;
        tls["utls"] = std::move(utls);
    } else if (isReality) {
        // sing-box 要求 Reality 必须启用 uTLS
        JsonValue utls = JsonValue::makeObject();
        utls["enabled"] = true;
        utls["fingerprint"] = "chrome";
        tls["utls"] = std::move(utls);
    }

    if (isReality) {
        std::string pbk = p.at("pbk").asString();
        std::string sid = p.at("sid").asString();
        if (!pbk.empty()) {
            JsonValue reality = JsonValue::makeObject();
            reality["enabled"] = true;
            reality["public_key"] = pbk;
            if (!sid.empty()) reality["short_id"] = sid;
            tls["reality"] = std::move(reality);
        }
    }
    return tls;
}

JsonValue buildTransport(const JsonValue& p, const std::string& typeOverride = "") {
    std::string type = toLowerAscii(typeOverride.empty() ? p.at("type").asString("tcp") : typeOverride);
    std::string path = p.at("path").asString();
    std::string host = p.at("host").asString();

    if (type == "ws") {
        JsonValue ws = JsonValue::makeObject();
        ws["type"] = "ws";
        ws["path"] = path.empty() ? "/" : path;
        if (!host.empty()) {
            JsonValue headers = JsonValue::makeObject();
            headers["Host"] = host;
            ws["headers"] = std::move(headers);
        }
        return ws;
    }
    if (type == "grpc") {
        std::string serviceName = p.at("serviceName").asString();
        if (serviceName.empty()) serviceName = path;
        JsonValue grpc = JsonValue::makeObject();
        grpc["type"] = "grpc";
        grpc["service_name"] = serviceName;
        return grpc;
    }
    if (type == "httpupgrade") {
        JsonValue hu = JsonValue::makeObject();
        hu["type"] = "httpupgrade";
        hu["path"] = path.empty() ? "/" : path;
        if (!host.empty()) hu["host"] = host;
        return hu;
    }
    return JsonValue(nullptr);
}

JsonValue buildProxyOutbound(
    const ProxyNode& node,
    const std::string& tag = "proxy",
    const std::string& detourTag = ""
) {
    const JsonValue& p = node.params;
    JsonValue out = JsonValue::makeObject();
    out["tag"] = tag;
    out["server"] = node.server;
    out["server_port"] = node.port;
    if (!detourTag.empty()) {
        out["detour"] = detourTag;
    }

    switch (node.protocol) {
    case ProxyProtocol::Vless: {
        out["type"] = "vless";
        out["uuid"] = p.at("uuid").asString();
        std::string flow = trimAscii(p.at("flow").asString());
        const std::string suffix = "-udp443";
        if (flow.size() > suffix.size() && flow.compare(flow.size() - suffix.size(), suffix.size(), suffix) == 0) {
            flow.resize(flow.size() - suffix.size());
        }
        if (!flow.empty()) out["flow"] = flow;
        std::string sec = toLowerAscii(p.at("security").asString());
        JsonValue tls = buildTls(node, sec == "tls" || sec == "reality");
        if (!tls.isNull()) out["tls"] = std::move(tls);
        JsonValue tr = buildTransport(p);
        if (!tr.isNull()) out["transport"] = std::move(tr);
        break;
    }
    case ProxyProtocol::Vmess: {
        out["type"] = "vmess";
        out["uuid"] = p.at("uuid").asString();
        std::string scy = p.at("security").asString();
        out["security"] = scy.empty() ? "auto" : scy;
        out["alter_id"] = p.at("alterId").asInt(0);
        JsonValue tls = buildTls(node, toLowerAscii(p.at("tls").asString()) == "tls");
        if (!tls.isNull()) out["tls"] = std::move(tls);
        std::string net = p.at("net").asString("tcp");
        JsonValue tr = buildTransport(p, net);
        if (!tr.isNull()) out["transport"] = std::move(tr);
        break;
    }
    case ProxyProtocol::Trojan: {
        out["type"] = "trojan";
        out["password"] = p.at("password").asString();
        JsonValue tls = buildTls(node, true);
        if (!tls.isNull()) out["tls"] = std::move(tls);
        JsonValue tr = buildTransport(p);
        if (!tr.isNull()) out["transport"] = std::move(tr);
        break;
    }
    case ProxyProtocol::Shadowsocks: {
        out["type"] = "shadowsocks";
        std::string method = p.at("method").asString();
        out["method"] = method.empty() ? "aes-256-gcm" : method;
        out["password"] = p.at("password").asString();
        break;
    }
    case ProxyProtocol::Hysteria2: {
        out["type"] = "hysteria2";
        out["password"] = p.at("password").asString();
        JsonValue tls = JsonValue::makeObject();
        tls["enabled"] = true;
        std::string sni = p.at("sni").asString();
        tls["server_name"] = sni.empty() ? node.server : sni;
        if (p.at("insecure").asBool(false)) tls["insecure"] = true;
        std::string alpn = p.at("alpn").asString();
        if (!alpn.empty()) {
            JsonValue arr = splitCsvArray(alpn);
            if (!arr.asArray().empty()) tls["alpn"] = std::move(arr);
        }
        out["tls"] = std::move(tls);

        std::string obfs = p.at("obfs").asString();
        std::string obfsPwd = p.at("obfs-password").asString();
        if (!obfs.empty() && !obfsPwd.empty()) {
            JsonValue ob = JsonValue::makeObject();
            ob["type"] = obfs;
            ob["password"] = obfsPwd;
            out["obfs"] = std::move(ob);
        }
        break;
    }
    case ProxyProtocol::Socks5: {
        out["type"] = "socks";
        out["version"] = "5";
        std::string user = p.at("username").asString();
        std::string pass = p.at("password").asString();
        if (!user.empty()) out["username"] = user;
        if (!pass.empty()) out["password"] = pass;
        break;
    }
    }
    return out;
}

void appendUserDnsRules(JsonValue& dnsRules, const std::vector<RoutingRule>& rules) {
    for (const auto& rule : rules) {
        if (!rule.enabled || rule.type == RuleType::IpCidr) continue;
        std::string val = normalizeRuleValue(rule.type, rule.value);
        if (val.empty()) continue;
        if (rule.policy == RulePolicy::Direct || rule.policy == RulePolicy::Proxy) {
            JsonValue entry = JsonValue::makeObject();
            JsonValue vals = JsonValue::makeArray();
            vals.push_back(val);
            entry[ruleTypeSingBoxField(rule.type)] = std::move(vals);
            entry["server"] = (rule.policy == RulePolicy::Direct) ? "dns_local" : "dns_remote";
            dnsRules.push_back(std::move(entry));
        }
    }
}

void appendUserRouteRules(JsonValue& routeRules, const std::vector<RoutingRule>& rules, bool hasProxy) {
    for (const auto& rule : rules) {
        if (!rule.enabled) continue;
        std::string val = normalizeRuleValue(rule.type, rule.value);
        if (val.empty()) continue;
        if (rule.policy == RulePolicy::Proxy && !hasProxy) continue;
        JsonValue entry = JsonValue::makeObject();
        JsonValue vals = JsonValue::makeArray();
        vals.push_back(val);
        entry[ruleTypeSingBoxField(rule.type)] = std::move(vals);
        switch (rule.policy) {
        case RulePolicy::Reject: entry["action"] = "reject"; break;
        case RulePolicy::Direct: entry["outbound"] = "direct"; break;
        case RulePolicy::Proxy: entry["outbound"] = "proxy"; break;
        }
        routeRules.push_back(std::move(entry));
    }
}

std::vector<const ProxyNode*> resolveDetourChain(
    const ProxyNode& selected,
    const std::vector<ProxyNode>* allNodes
) {
    std::vector<const ProxyNode*> chain;
    chain.push_back(&selected);
    if (!allNodes || allNodes->empty()) return chain;

    std::set<std::string> visited;
    visited.insert(selected.id);
    std::string curDetour = trimAscii(selected.detourNodeId);
    while (!curDetour.empty() && chain.size() < 5) {
        if (visited.count(curDetour)) break;
        const ProxyNode* prev = nullptr;
        for (const auto& n : *allNodes) {
            if (n.id == curDetour) {
                prev = &n;
                break;
            }
        }
        if (!prev) break;
        visited.insert(prev->id);
        chain.insert(chain.begin(), prev);
        curDetour = trimAscii(prev->detourNodeId);
    }
    return chain;
}

} // namespace

JsonValue SingBoxConfigBuilder::build(
    const ProxyNode* selectedNode,
    const AppSettings& settings,
    const std::vector<RoutingRule>& rules,
    const RuleSetPaths* ruleSetPaths,
    const std::string& logFilePath,
    const std::vector<ProxyNode>* allNodes
) {
    bool isTun = settings.tunMode;
    bool enableRuleRouting = (settings.routingMode == GlobalRoutingMode::Config);
    bool useProxyOutbound = (selectedNode != nullptr) && (settings.routingMode != GlobalRoutingMode::Direct);
    bool useCnRuleSets = enableRuleRouting && settings.bypassCn && useProxyOutbound &&
                         ruleSetPaths != nullptr && ruleSetPaths->isReady();

    JsonValue dnsServers = JsonValue::makeArray();
    {
        JsonValue localDns = JsonValue::makeObject();
        localDns["tag"] = "dns_local";
        localDns["type"] = "udp";
        localDns["server"] = "223.5.5.5";
        dnsServers.push_back(std::move(localDns));
    }
    if (useProxyOutbound) {
        JsonValue remoteDns = JsonValue::makeObject();
        remoteDns["tag"] = "dns_remote";
        remoteDns["type"] = "https";
        remoteDns["server"] = "1.1.1.1";
        remoteDns["detour"] = "proxy";
        dnsServers.push_back(std::move(remoteDns));
    }

    JsonValue dnsRules = JsonValue::makeArray();
    if (enableRuleRouting && useProxyOutbound) {
        appendUserDnsRules(dnsRules, rules);
        if (useCnRuleSets) {
            JsonValue cnDns = JsonValue::makeObject();
            JsonValue rs = JsonValue::makeArray();
            rs.push_back("geosite-private");
            rs.push_back("geosite-cn");
            cnDns["rule_set"] = std::move(rs);
            cnDns["server"] = "dns_local";
            dnsRules.push_back(std::move(cnDns));
        }
    }

    JsonValue inbounds = JsonValue::makeArray();
    {
        JsonValue mixed = JsonValue::makeObject();
        mixed["type"] = "mixed";
        mixed["tag"] = "mixed-in";
        mixed["listen"] = "127.0.0.1";
        mixed["listen_port"] = settings.mixedPort;
        inbounds.push_back(std::move(mixed));
    }
    if (isTun) {
        JsonValue tun = JsonValue::makeObject();
        tun["type"] = "tun";
        tun["tag"] = "tun-in";
        tun["interface_name"] = "MHBOX-tun";
        JsonValue addr = JsonValue::makeArray();
        addr.push_back("172.19.0.1/30");
        tun["address"] = std::move(addr);
        tun["mtu"] = settings.tunMtu;
        tun["auto_route"] = true;
        tun["strict_route"] = settings.tunStrictRoute;
        tun["stack"] = tunStackToName(settings.tunStack);
        JsonValue excl = JsonValue::makeArray();
        excl.push_back("127.0.0.0/8");
        excl.push_back("10.0.0.0/8");
        excl.push_back("172.16.0.0/12");
        excl.push_back("192.168.0.0/16");
        tun["route_exclude_address"] = std::move(excl);
        inbounds.push_back(std::move(tun));
    }

    JsonValue outbounds = JsonValue::makeArray();
    if (useProxyOutbound) {
        auto chain = resolveDetourChain(*selectedNode, allNodes);
        for (size_t i = 0; i + 1 < chain.size(); ++i) {
            std::string prevTag = (i > 0) ? ("chain_" + std::to_string(i - 1)) : "";
            outbounds.push_back(buildProxyOutbound(*chain[i], "chain_" + std::to_string(i), prevTag));
        }
        std::string lastDetour = (chain.size() > 1) ? ("chain_" + std::to_string(chain.size() - 2)) : "";
        outbounds.push_back(buildProxyOutbound(*selectedNode, "proxy", lastDetour));
    }
    {
        JsonValue direct = JsonValue::makeObject();
        direct["type"] = "direct";
        direct["tag"] = "direct";
        outbounds.push_back(std::move(direct));
    }

    JsonValue routeRules = JsonValue::makeArray();
    {
        JsonValue sniff = JsonValue::makeObject();
        sniff["action"] = "sniff";
        routeRules.push_back(std::move(sniff));
    }
    if (isTun) {
        JsonValue hijack = JsonValue::makeObject();
        hijack["protocol"] = "dns";
        hijack["action"] = "hijack-dns";
        routeRules.push_back(std::move(hijack));
    }
    if (enableRuleRouting) {
        appendUserRouteRules(routeRules, rules, useProxyOutbound);
    }
    {
        JsonValue priv = JsonValue::makeObject();
        priv["ip_is_private"] = true;
        priv["outbound"] = "direct";
        routeRules.push_back(std::move(priv));
    }

    JsonValue routeRuleSets = JsonValue::makeArray();
    if (useCnRuleSets) {
        auto addRs = [&](const std::string& tag, const std::string& path) {
            JsonValue item = JsonValue::makeObject();
            item["tag"] = tag;
            item["type"] = "local";
            item["format"] = "binary";
            item["path"] = replaceChar(path, '\\', '/');
            routeRuleSets.push_back(std::move(item));
        };
        addRs("geosite-private", ruleSetPaths->geositePrivate);
        addRs("geosite-cn", ruleSetPaths->geositeCn);
        addRs("geoip-cn", ruleSetPaths->geoipCn);

        JsonValue cnRule = JsonValue::makeObject();
        JsonValue rsTags = JsonValue::makeArray();
        rsTags.push_back("geosite-private");
        rsTags.push_back("geosite-cn");
        rsTags.push_back("geoip-cn");
        cnRule["rule_set"] = std::move(rsTags);
        cnRule["outbound"] = "direct";
        routeRules.push_back(std::move(cnRule));
    }

    JsonValue route = JsonValue::makeObject();
    if (isTun) route["auto_detect_interface"] = true;
    route["default_domain_resolver"] = "dns_local";
    if (!routeRuleSets.asArray().empty()) route["rule_set"] = std::move(routeRuleSets);
    route["rules"] = std::move(routeRules);
    route["final"] = useProxyOutbound ? "proxy" : "direct";

    JsonValue dns = JsonValue::makeObject();
    dns["servers"] = std::move(dnsServers);
    if (!dnsRules.asArray().empty()) dns["rules"] = std::move(dnsRules);
    dns["final"] = useProxyOutbound ? "dns_remote" : "dns_local";

    JsonValue log = JsonValue::makeObject();
    log["level"] = settings.verboseLog ? "info" : "warn";
    if (!trimAscii(logFilePath).empty()) {
        log["output"] = replaceChar(logFilePath, '\\', '/');
    }
    log["timestamp"] = true;

    JsonValue clashApi = JsonValue::makeObject();
    clashApi["external_controller"] = "127.0.0.1:" + std::to_string(settings.clashApiPort);
    JsonValue exp = JsonValue::makeObject();
    exp["clash_api"] = std::move(clashApi);

    JsonValue root = JsonValue::makeObject();
    root["log"] = std::move(log);
    root["dns"] = std::move(dns);
    root["inbounds"] = std::move(inbounds);
    root["outbounds"] = std::move(outbounds);
    root["route"] = std::move(route);
    root["experimental"] = std::move(exp);
    return root;
}

std::string SingBoxConfigBuilder::buildJson(
    const ProxyNode* selectedNode,
    const AppSettings& settings,
    const std::vector<RoutingRule>& rules,
    const RuleSetPaths* ruleSetPaths,
    const std::string& logFilePath,
    const std::vector<ProxyNode>* allNodes
) {
    return build(selectedNode, settings, rules, ruleSetPaths, logFilePath, allNodes).dump(2);
}

} // namespace mhbox
