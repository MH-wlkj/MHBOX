#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "models.h"
#include "ui_theme.h"

namespace mhbox {

namespace UiDialogs {

// 同步全部模态弹窗与浮层菜单的深浅色主题
void setDarkMode(bool dark);

struct PopupSelectItem {
    std::wstring title;
    std::wstring subtitle;
    std::wstring badgeText;
    COLORREF badgeColor = RGB(0, 122, 255);
    VecIcon icon = VecIcon::Route;
    bool hasIcon = false;
    COLORREF iconColor = RGB(0, 122, 255);
    bool selected = false;
};

/**
 * 纯 GDI+ 圆角阴影自定义下拉选择浮层。
 * 返回选中的 0-based 索引；用户取消/点击外部/按 Esc 返回 -1。
 */
int showPopupSelect(
    HWND owner,
    const RECT& anchorScreenRect,
    int preferredWidthDip,
    const std::wstring& headerTitle,
    const std::vector<PopupSelectItem>& items,
    bool alignRight = false
);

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

struct DetourCandidate {
    std::string id;
    std::wstring name;
    std::wstring serverPort;
    ProxyProtocol protocol = ProxyProtocol::Vless;
};

bool showAddSocks5Node(
    HWND owner,
    const std::vector<DetourCandidate>& detourCandidates,
    const std::function<std::wstring(const std::string&)>& formatChainPreview,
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
    Delete,
    Save
};

NodeDetailAction showNodeDetail(
    HWND owner,
    const ProxyNode& node,
    const std::vector<DetourCandidate>& detourCandidates,
    const std::function<std::wstring(const std::string&)>& formatChainPreview,
    std::string& inOutName,
    std::string& inOutDetourId
);

} // namespace UiDialogs

} // namespace mhbox
