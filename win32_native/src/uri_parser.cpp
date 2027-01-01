#include "uri_parser.h"

#include <atomic>
#include <cstdlib>
#include <map>
#include <sstream>

namespace mhbox {

namespace {

std::atomic<int64_t> g_idCounter{0};

std::string urlDecode(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + c - 'a';
        if (c >= 'A' && c <= 'F') return 10 + c - 'A';
        return -1;
    };
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            int hi = hexVal(in[i + 1]);
            int lo = hexVal(in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(in[i]);
    }
    return out;
}

std::string base64DecodeTry(const std::string& input, bool& ok) {
    ok = false;
    std::string clean;
    clean.reserve(input.size());
    for (char c : input) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
        clean.push_back(c);
    }
    if (clean.empty()) return "";
    while (clean.size() % 4 != 0) clean.push_back('=');

    auto dec = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return 26 + c - 'a';
        if (c >= '0' && c <= '9') return 52 + c - '0';
        if (c == '+') return 62;
        if (c == '/') return 63;
        if (c == '=') return -2;
        return -1;
    };

    std::string out;
    out.reserve(clean.size() * 3 / 4);
    for (size_t i = 0; i + 3 < clean.size(); i += 4) {
        int a = dec(static_cast<unsigned char>(clean[i]));
        int b = dec(static_cast<unsigned char>(clean[i + 1]));
        int c = dec(static_cast<unsigned char>(clean[i + 2]));
        int d = dec(static_cast<unsigned char>(clean[i + 3]));
        if (a < 0 || b < 0 || c == -1 || d == -1) return "";
        out.push_back(static_cast<char>((a << 2) | (b >> 4)));
        if (c >= 0) {
            out.push_back(static_cast<char>(((b & 0x0F) << 4) | (c >> 2)));
            if (d >= 0) {
                out.push_back(static_cast<char>(((c & 0x03) << 6) | d));
            }
        }
    }
    ok = true;
    return out;
}

bool isTruthy(const std::string& raw) {
    std::string v = toLowerAscii(trimAscii(raw));
    return v == "1" || v == "true";
}

std::string normalizeVlessFlow(const std::string& raw) {
    std::string t = trimAscii(raw);
    const std::string suffix = "-udp443";
    if (t.size() > suffix.size() && t.compare(t.size() - suffix.size(), suffix.size(), suffix) == 0) {
        t.resize(t.size() - suffix.size());
    }
    return t;
}

std::string cleanHost(const std::string& host) {
    std::string t = trimAscii(host);
    if (t.size() > 2 && t.front() == '[' && t.back() == ']') {
        return t.substr(1, t.size() - 2);
    }
    return t;
}

std::string decodeFragment(const std::string& frag, const std::string& fallback) {
    if (frag.empty()) return fallback;
    std::string d = trimAscii(urlDecode(frag));
    return d.empty() ? fallback : d;
}

struct ParsedUrl {
    std::string scheme;
    std::string userInfo;
    std::string host;
    int port = 0;
    std::map<std::string, std::string> query;
    std::string fragment;
};

bool parseHostPort(const std::string& hostPort, std::string& outHost, int& outPort, int defaultPort) {
    outPort = defaultPort;
    std::string t = trimAscii(hostPort);
    if (t.empty()) return false;
    if (t.front() == '[') {
        size_t close = t.find(']');
        if (close == std::string::npos) return false;
        outHost = t.substr(1, close - 1);
        if (close + 1 < t.size() && t[close + 1] == ':') {
            int p = std::atoi(t.substr(close + 2).c_str());
            if (p > 0 && p <= 65535) outPort = p;
        }
        return !outHost.empty();
    }
    size_t colon = t.rfind(':');
    if (colon != std::string::npos) {
        std::string pStr = t.substr(colon + 1);
        int p = std::atoi(pStr.c_str());
        if (p > 0 && p <= 65535) {
            outHost = t.substr(0, colon);
            outPort = p;
            return !outHost.empty();
        }
    }
    outHost = cleanHost(t);
    return !outHost.empty();
}

bool parseGenericUrl(const std::string& raw, int defaultPort, ParsedUrl& out) {
    size_t schemeEnd = raw.find("://");
    if (schemeEnd == std::string::npos) return false;
    out.scheme = toLowerAscii(raw.substr(0, schemeEnd));
    std::string rest = raw.substr(schemeEnd + 3);

    size_t hash = rest.find('#');
    if (hash != std::string::npos) {
        out.fragment = rest.substr(hash + 1);
        rest = rest.substr(0, hash);
    }
    size_t qPos = rest.find('?');
    std::string queryStr;
    if (qPos != std::string::npos) {
        queryStr = rest.substr(qPos + 1);
        rest = rest.substr(0, qPos);
    }
    // 去掉可能存在的路径部分
    size_t slash = rest.find('/');
    if (slash != std::string::npos) {
        rest = rest.substr(0, slash);
    }
    size_t at = rest.rfind('@');
    std::string hostPort = rest;
    if (at != std::string::npos) {
        out.userInfo = rest.substr(0, at);
        hostPort = rest.substr(at + 1);
    }
    if (!parseHostPort(hostPort, out.host, out.port, defaultPort)) {
        return false;
    }

    size_t start = 0;
    while (start < queryStr.size()) {
        size_t amp = queryStr.find('&', start);
        std::string pair = (amp == std::string::npos) ? queryStr.substr(start) : queryStr.substr(start, amp - start);
        size_t eq = pair.find('=');
        if (eq != std::string::npos) {
            std::string k = urlDecode(pair.substr(0, eq));
            std::string v = urlDecode(pair.substr(eq + 1));
            out.query[k] = v;
        } else if (!pair.empty()) {
            out.query[urlDecode(pair)] = "";
        }
        if (amp == std::string::npos) break;
        start = amp + 1;
    }
    return true;
}

std::string getQuery(const std::map<std::string, std::string>& q, const std::string& k) {
    auto it = q.find(k);
    return it == q.end() ? "" : it->second;
}

std::optional<ProxyNode> parseVless(const std::string& rawUri, const std::string& group) {
    ParsedUrl u;
    if (!parseGenericUrl(rawUri, 443, u)) return std::nullopt;
    std::string uuid = urlDecode(u.userInfo);
    if (u.host.empty() || uuid.empty()) return std::nullopt;

    std::string sni = getQuery(u.query, "sni");
    if (sni.empty()) sni = getQuery(u.query, "peer");

    JsonValue p = JsonValue::makeObject();
    p["uuid"] = uuid;
    p["security"] = toLowerAscii(getQuery(u.query, "security"));
    p["sni"] = sni;
    p["fp"] = getQuery(u.query, "fp");
    p["pbk"] = getQuery(u.query, "pbk");
    p["sid"] = getQuery(u.query, "sid");
    p["flow"] = normalizeVlessFlow(getQuery(u.query, "flow"));
    std::string t = toLowerAscii(getQuery(u.query, "type"));
    p["type"] = t.empty() ? "tcp" : t;
    p["path"] = getQuery(u.query, "path");
    p["host"] = getQuery(u.query, "host");
    p["serviceName"] = getQuery(u.query, "serviceName");
    p["alpn"] = getQuery(u.query, "alpn");
    p["allowInsecure"] = isTruthy(getQuery(u.query, "allowInsecure")) ||
                         isTruthy(getQuery(u.query, "insecure"));

    ProxyNode node;
    node.id = UriParser::nextNodeId();
    node.name = decodeFragment(u.fragment, u.host + ":" + std::to_string(u.port));
    node.protocol = ProxyProtocol::Vless;
    node.server = u.host;
    node.port = u.port;
    node.group = group;
    node.rawUri = rawUri;
    node.params = std::move(p);
    node.createdAt = nowIso8601();
    return node;
}

std::optional<ProxyNode> parseVmess(const std::string& rawUri, const std::string& group) {
    std::string body = trimAscii(rawUri.substr(8)); // "vmess://"
    bool ok = false;
    std::string decoded = base64DecodeTry(body, ok);
    if (!ok) return std::nullopt;
    JsonValue j;
    if (!JsonValue::parse(decoded, j) || !j.isObject()) return std::nullopt;

    std::string server = cleanHost(j.at("add").asString());
    int port = j.at("port").asInt(443);
    if (port <= 0 || port > 65535) port = 443;
    std::string uuid = trimAscii(j.at("id").asString());
    if (server.empty() || uuid.empty()) return std::nullopt;

    std::string ps = trimAscii(j.at("ps").asString());
    std::string rawTls = toLowerAscii(trimAscii(j.at("tls").asString()));
    std::string normTls = (rawTls == "tls" || rawTls == "1" || rawTls == "true") ? "tls" : "";

    JsonValue insecureRaw = j.has("allowInsecure") ? j.at("allowInsecure") : j.at("skip-cert-verify");
    bool allowInsecure = false;
    if (insecureRaw.isBool()) allowInsecure = insecureRaw.asBool();
    else allowInsecure = isTruthy(insecureRaw.asString());

    JsonValue p = JsonValue::makeObject();
    p["uuid"] = uuid;
    p["alterId"] = j.at("aid").asInt(0);
    std::string scy = j.at("scy").asString();
    p["security"] = scy.empty() ? "auto" : scy;
    std::string net = toLowerAscii(j.at("net").asString());
    p["net"] = net.empty() ? "tcp" : net;
    std::string type = j.at("type").asString();
    p["type"] = type.empty() ? "none" : type;
    p["host"] = j.at("host").asString();
    p["path"] = j.at("path").asString();
    p["tls"] = normTls;
    p["sni"] = j.at("sni").asString();
    p["alpn"] = j.at("alpn").asString();
    p["fp"] = j.at("fp").asString();
    p["allowInsecure"] = allowInsecure;

    ProxyNode node;
    node.id = UriParser::nextNodeId();
    node.name = ps.empty() ? (server + ":" + std::to_string(port)) : ps;
    node.protocol = ProxyProtocol::Vmess;
    node.server = server;
    node.port = port;
    node.group = group;
    node.rawUri = rawUri;
    node.params = std::move(p);
    node.createdAt = nowIso8601();
    return node;
}

std::optional<ProxyNode> parseTrojan(const std::string& rawUri, const std::string& group) {
    ParsedUrl u;
    if (!parseGenericUrl(rawUri, 443, u)) return std::nullopt;
    std::string password = urlDecode(u.userInfo);
    if (u.host.empty() || password.empty()) return std::nullopt;

    std::string sni = getQuery(u.query, "sni");
    if (sni.empty()) sni = getQuery(u.query, "peer");
    std::string sec = toLowerAscii(getQuery(u.query, "security"));
    std::string tp = toLowerAscii(getQuery(u.query, "type"));

    JsonValue p = JsonValue::makeObject();
    p["password"] = password;
    p["security"] = sec.empty() ? "tls" : sec;
    p["sni"] = sni;
    p["alpn"] = getQuery(u.query, "alpn");
    p["fp"] = getQuery(u.query, "fp");
    p["type"] = tp.empty() ? "tcp" : tp;
    p["path"] = getQuery(u.query, "path");
    p["host"] = getQuery(u.query, "host");
    p["serviceName"] = getQuery(u.query, "serviceName");
    p["allowInsecure"] = isTruthy(getQuery(u.query, "allowInsecure")) ||
                         isTruthy(getQuery(u.query, "insecure"));

    ProxyNode node;
    node.id = UriParser::nextNodeId();
    node.name = decodeFragment(u.fragment, u.host + ":" + std::to_string(u.port));
    node.protocol = ProxyProtocol::Trojan;
    node.server = u.host;
    node.port = u.port;
    node.group = group;
    node.rawUri = rawUri;
    node.params = std::move(p);
    node.createdAt = nowIso8601();
    return node;
}

std::optional<ProxyNode> parseShadowsocks(const std::string& rawUri, const std::string& group) {
    std::string rest = rawUri.substr(5); // "ss://"
    std::string fragment;
    size_t hash = rest.find('#');
    if (hash != std::string::npos) {
        fragment = rest.substr(hash + 1);
        rest = rest.substr(0, hash);
    }
    size_t qPos = rest.find('?');
    if (qPos != std::string::npos) {
        rest = rest.substr(0, qPos);
    }

    std::string method, password, server;
    int port = 8388;

    size_t at = rest.rfind('@');
    if (at != std::string::npos) {
        std::string userPart = urlDecode(rest.substr(0, at));
        std::string hostPart = rest.substr(at + 1);
        bool ok = false;
        std::string decUser = base64DecodeTry(userPart, ok);
        std::string cred = ok ? decUser : userPart;
        size_t colon = cred.find(':');
        if (colon == std::string::npos) return std::nullopt;
        method = cred.substr(0, colon);
        password = cred.substr(colon + 1);
        if (!parseHostPort(hostPart, server, port, 8388)) return std::nullopt;
    } else {
        bool ok = false;
        std::string decoded = base64DecodeTry(rest, ok);
        if (!ok) return std::nullopt;
        size_t dat = decoded.rfind('@');
        if (dat == std::string::npos) return std::nullopt;
        std::string cred = decoded.substr(0, dat);
        std::string hostPart = decoded.substr(dat + 1);
        size_t colon = cred.find(':');
        if (colon == std::string::npos) return std::nullopt;
        method = cred.substr(0, colon);
        password = cred.substr(colon + 1);
        if (!parseHostPort(hostPart, server, port, 8388)) return std::nullopt;
    }

    if (server.empty() || method.empty()) return std::nullopt;

    JsonValue p = JsonValue::makeObject();
    p["method"] = method;
    p["password"] = password;

    ProxyNode node;
    node.id = UriParser::nextNodeId();
    node.name = decodeFragment(fragment, server + ":" + std::to_string(port));
    node.protocol = ProxyProtocol::Shadowsocks;
    node.server = server;
    node.port = port;
    node.group = group;
    node.rawUri = rawUri;
    node.params = std::move(p);
    node.createdAt = nowIso8601();
    return node;
}

std::optional<ProxyNode> parseHysteria2(const std::string& rawUri, const std::string& group) {
    std::string norm = rawUri;
    if (toLowerAscii(rawUri.substr(0, 6)) == "hy2://") {
        norm = "hysteria2://" + rawUri.substr(6);
    }
    ParsedUrl u;
    if (!parseGenericUrl(norm, 443, u)) return std::nullopt;
    std::string password = u.userInfo.empty() ? getQuery(u.query, "auth") : urlDecode(u.userInfo);
    if (u.host.empty() || password.empty()) return std::nullopt;

    std::string sni = getQuery(u.query, "sni");
    if (sni.empty()) sni = getQuery(u.query, "peer");

    JsonValue p = JsonValue::makeObject();
    p["password"] = password;
    p["sni"] = sni;
    p["insecure"] = isTruthy(getQuery(u.query, "insecure")) ||
                    isTruthy(getQuery(u.query, "allowInsecure"));
    p["obfs"] = getQuery(u.query, "obfs");
    p["obfs-password"] = getQuery(u.query, "obfs-password");
    p["alpn"] = getQuery(u.query, "alpn");

    ProxyNode node;
    node.id = UriParser::nextNodeId();
    node.name = decodeFragment(u.fragment, u.host + ":" + std::to_string(u.port));
    node.protocol = ProxyProtocol::Hysteria2;
    node.server = u.host;
    node.port = u.port;
    node.group = group;
    node.rawUri = rawUri;
    node.params = std::move(p);
    node.createdAt = nowIso8601();
    return node;
}

bool isAllDigits(const std::string& s) {
    if (s.empty()) return false;
    for (unsigned char c : s) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

} // namespace

bool UriParser::parseSocks5Spec(const std::string& raw, Socks5Parsed& out) {
    out = Socks5Parsed{};
    std::string t = trimAscii(raw);
    if (t.empty()) return false;

    std::string lower = toLowerAscii(t);
    if (lower.rfind("socks5://", 0) == 0 || lower.rfind("socks://", 0) == 0) {
        ParsedUrl u;
        if (!parseGenericUrl(t, 1080, u)) return false;
        out.host = cleanHost(u.host);
        out.port = u.port;
        out.remark = decodeFragment(u.fragment, "");
        if (!u.userInfo.empty()) {
            std::string cred = urlDecode(u.userInfo);
            size_t colon = cred.find(':');
            if (colon == std::string::npos) {
                bool ok = false;
                std::string dec = base64DecodeTry(cred, ok);
                if (ok && dec.find(':') != std::string::npos) {
                    cred = dec;
                    colon = cred.find(':');
                }
            }
            if (colon != std::string::npos) {
                out.username = cred.substr(0, colon);
                out.password = cred.substr(colon + 1);
            } else {
                out.username = cred;
            }
        }
        return !out.host.empty() && out.port >= 1 && out.port <= 65535;
    }

    // 禁止混入其他协议前缀或空白字符
    if (t.find("://") != std::string::npos) return false;

    std::string host;
    std::string rest;
    if (t.front() == '[') {
        size_t close = t.find(']');
        if (close == std::string::npos || close + 1 >= t.size() || t[close + 1] != ':') {
            return false;
        }
        host = trimAscii(t.substr(1, close - 1));
        rest = t.substr(close + 2);
    } else {
        size_t firstColon = t.find(':');
        if (firstColon == std::string::npos) return false;
        host = trimAscii(t.substr(0, firstColon));
        rest = t.substr(firstColon + 1);
    }
    if (host.empty() || host.find_first_of(" \t\r\n") != std::string::npos) {
        return false;
    }

    size_t secondColon = rest.find(':');
    std::string portStr = trimAscii(secondColon == std::string::npos ? rest : rest.substr(0, secondColon));
    if (!isAllDigits(portStr)) return false;
    int port = std::atoi(portStr.c_str());
    if (port < 1 || port > 65535) return false;

    out.host = host;
    out.port = port;
    if (secondColon != std::string::npos) {
        std::string auth = rest.substr(secondColon + 1);
        size_t thirdColon = auth.find(':');
        if (thirdColon != std::string::npos) {
            out.username = auth.substr(0, thirdColon);
            out.password = auth.substr(thirdColon + 1);
        } else {
            out.username = trimAscii(auth);
        }
    }
    return true;
}

std::optional<ProxyNode> UriParser::parseSocks5Line(
    const std::string& rawLine,
    const std::string& group
) {
    Socks5Parsed sp;
    if (!parseSocks5Spec(rawLine, sp)) return std::nullopt;

    JsonValue p = JsonValue::makeObject();
    p["username"] = sp.username;
    p["password"] = sp.password;

    std::string formattedHost = (sp.host.find(':') != std::string::npos)
        ? ("[" + sp.host + "]")
        : sp.host;
    std::string canonical = formattedHost + ":" + std::to_string(sp.port);
    if (!sp.username.empty() || !sp.password.empty()) {
        canonical += ":" + sp.username + ":" + sp.password;
    }

    ProxyNode node;
    node.id = UriParser::nextNodeId();
    node.name = sp.remark.empty()
        ? ("SOCKS5 · " + sp.host + ":" + std::to_string(sp.port))
        : sp.remark;
    node.protocol = ProxyProtocol::Socks5;
    node.server = sp.host;
    node.port = sp.port;
    node.group = group;
    node.rawUri = canonical;
    node.params = std::move(p);
    node.createdAt = nowIso8601();
    return node;
}

std::string UriParser::nextNodeId() {
    int64_t seq = ++g_idCounter;
    return "node_" + std::to_string(nowMicros()) + "_" + std::to_string(seq);
}

std::optional<ProxyNode> UriParser::parseSingle(
    const std::string& rawUri,
    const std::string& group
) {
    std::string uri = trimAscii(rawUri);
    std::string lower = toLowerAscii(uri);
    if (lower.rfind("vless://", 0) == 0) return parseVless(uri, group);
    if (lower.rfind("vmess://", 0) == 0) return parseVmess(uri, group);
    if (lower.rfind("trojan://", 0) == 0) return parseTrojan(uri, group);
    if (lower.rfind("ss://", 0) == 0) return parseShadowsocks(uri, group);
    if (lower.rfind("hysteria2://", 0) == 0 || lower.rfind("hy2://", 0) == 0) {
        return parseHysteria2(uri, group);
    }
    if (lower.rfind("socks5://", 0) == 0 || lower.rfind("socks://", 0) == 0) {
        return parseSocks5Line(uri, group);
    }
    return parseSocks5Line(uri, group);
}

std::vector<ProxyNode> UriParser::parseMany(
    const std::string& rawText,
    const std::string& group
) {
    std::string trimmed = trimAscii(rawText);
    if (trimmed.empty()) return {};

    std::string content = trimmed;
    if (content.find("://") == std::string::npos) {
        bool ok = false;
        std::string decoded = base64DecodeTry(content, ok);
        if (ok && decoded.find("://") != std::string::npos) {
            content = decoded;
        }
    }

    std::vector<ProxyNode> out;
    size_t start = 0;
    while (start < content.size()) {
        size_t nl = content.find_first_of("\r\n", start);
        std::string line = trimAscii(nl == std::string::npos ? content.substr(start) : content.substr(start, nl - start));
        if (!line.empty()) {
            auto node = parseSingle(line, group);
            if (node.has_value()) out.push_back(std::move(*node));
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return out;
}

} // namespace mhbox
