#pragma once

#include <string>
#include <vector>

#include "models.h"

namespace mhbox {

struct Socks5Parsed {
    std::string host;
    int port = 0;
    std::string username;
    std::string password;
    std::string remark;
};

/**
 * 节点分享链接与 Base64 订阅文本解析器。
 * 支持 VLESS、VMess、Trojan、Shadowsocks (SIP002 & Legacy)、Hysteria2 / hy2、SOCKS5。
 */
class UriParser {
public:
    static std::vector<ProxyNode> parseMany(
        const std::string& rawText,
        const std::string& group = "本地节点"
    );

    static std::optional<ProxyNode> parseSingle(
        const std::string& rawUri,
        const std::string& group = "本地节点"
    );

    // 解析 IP:端口:用户名:密码、IP:端口 或 socks5://... 格式
    static bool parseSocks5Spec(const std::string& raw, Socks5Parsed& out);

    static std::optional<ProxyNode> parseSocks5Line(
        const std::string& rawLine,
        const std::string& group = "本地节点"
    );

    static std::string nextNodeId();
};

} // namespace mhbox
