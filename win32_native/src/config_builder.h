#pragma once

#include <string>
#include <vector>

#include "models.h"

namespace mhbox {

/**
 * sing-box v1.14+ 配置文件生成器（模块化 DNS server + route action + 本地 .srs 规则集）。
 */
class SingBoxConfigBuilder {
public:
    static JsonValue build(
        const ProxyNode* selectedNode,
        const AppSettings& settings,
        const std::vector<RoutingRule>& rules,
        const RuleSetPaths* ruleSetPaths = nullptr,
        const std::string& logFilePath = "",
        const std::vector<ProxyNode>* allNodes = nullptr
    );

    static std::string buildJson(
        const ProxyNode* selectedNode,
        const AppSettings& settings,
        const std::vector<RoutingRule>& rules,
        const RuleSetPaths* ruleSetPaths = nullptr,
        const std::string& logFilePath = "",
        const std::vector<ProxyNode>* allNodes = nullptr
    );
};

} // namespace mhbox
