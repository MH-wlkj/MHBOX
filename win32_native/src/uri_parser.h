#pragma once

#include <string>
#include <vector>

#include "models.h"

namespace mhbox {

/**
 * 节点分享链接与 Base64 订阅文本解析器。
 * 支持 VLESS、VMess、Trojan、Shadowsocks (SIP002 & Legacy)、Hysteria2 / hy2。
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

    static std::string nextNodeId();
};

} // namespace mhbox
