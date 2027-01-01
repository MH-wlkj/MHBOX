#pragma once

#include <windows.h>

#include <string>
#include <utility>
#include <vector>

#include "models.h"

namespace mhbox {

namespace UiDialogs {

bool showSingleInput(
    HWND owner,
    const std::wstring& title,
    const std::wstring& label,
    const std::wstring& initialValue,
    std::wstring& outValue
);

bool showMultilineInput(
    HWND owner,
    const std::wstring& title,
    const std::wstring& hint,
    std::wstring& outValue
);

bool showTwoFieldInput(
    HWND owner,
    const std::wstring& title,
    const std::wstring& label1,
    const std::wstring& initial1,
    const std::wstring& label2,
    const std::wstring& initial2,
    std::wstring& out1,
    std::wstring& out2
);

bool showManualNode(
    HWND owner,
    ProxyNode& outNode
);

bool showAddRule(
    HWND owner,
    RoutingRule& outRule
);

void showTextPreview(
    HWND owner,
    const std::wstring& title,
    const std::wstring& text
);

enum class NodeDetailAction {
    Cancel,
    CopyUri,
    Rename,
    Delete,
    SaveDetour
};

NodeDetailAction showNodeDetail(
    HWND owner,
    const ProxyNode& node,
    const std::vector<std::pair<std::string, std::wstring>>& detourCandidates,
    std::string& inOutDetourId
);

} // namespace UiDialogs

} // namespace mhbox
