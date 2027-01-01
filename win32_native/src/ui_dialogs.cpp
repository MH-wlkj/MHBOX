#include "ui_dialogs.h"

#include <commctrl.h>

#include <functional>
#include <vector>

#include "ui_theme.h"
#include "uri_parser.h"
#include "win_sys.h"

namespace mhbox {
namespace UiDialogs {

namespace {

constexpr const wchar_t* kDialogClass = L"MHBOX_Modal_Dialog";
constexpr int ID_OK = 1;
constexpr int ID_CANCEL = 2;
constexpr int ID_COPY = 100;
constexpr int ID_RENAME = 101;
constexpr int ID_DELETE = 102;
constexpr int ID_SAVE_DETOUR = 103;

void ensureDialogClass() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kDialogClass;
    RegisterClassExW(&wc);
    registered = true;
}

std::wstring getControlText(HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len) + 1, L'\0');
    int got = GetWindowTextW(h, out.data(), len + 1);
    out.resize(got > 0 ? static_cast<size_t>(got) : 0);
    return out;
}

struct ModalCtx {
    bool done = false;
    int result = 0;
    std::function<void(int cmdId)> onCommand;
};

LRESULT CALLBACK ModalWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<ModalCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (ctx && ctx->onCommand) {
            ctx->onCommand(id);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        if (ctx) {
            ctx->result = 0;
            ctx->done = true;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND createModalWindow(HWND owner, const std::wstring& title, int clientW, int clientH, ModalCtx* ctx) {
    ensureDialogClass();
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    if (dpi == 0) dpi = 96;

    int w = dpiScale(clientW, dpi);
    int h = dpiScale(clientH, dpi);
    RECT rc{0, 0, w, h};
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectExForDpi(&rc, style, FALSE, WS_EX_DLGMODALFRAME, dpi);
    int ww = rc.right - rc.left;
    int wh = rc.bottom - rc.top;

    RECT parentRc{};
    if (owner && GetWindowRect(owner, &parentRc)) {
        int x = parentRc.left + ((parentRc.right - parentRc.left) - ww) / 2;
        int y = parentRc.top + ((parentRc.bottom - parentRc.top) - wh) / 2;
        rc.left = x;
        rc.top = y;
    } else {
        rc.left = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2;
        rc.top = (GetSystemMetrics(SM_CYSCREEN) - wh) / 2;
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kDialogClass,
        title.c_str(),
        style,
        rc.left, rc.top, ww, wh,
        owner, nullptr, GetModuleHandleW(nullptr), nullptr
    );
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ModalWndProc));
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
    WinSys::applyTitleBarTheme(hwnd, false);
    return hwnd;
}

HFONT makeUiFont(HWND owner, int pt = 13, bool mono = false) {
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    if (dpi == 0) dpi = 96;
    return CreateFontW(-dpiScale(pt, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                       mono ? L"Consolas" : L"Microsoft YaHei UI");
}

void setFont(HWND h, HFONT f) {
    SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
}

int runModalLoop(HWND owner, HWND dlg, ModalCtx& ctx) {
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG msg{};
    while (!ctx.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            ctx.result = 0;
            ctx.done = true;
            break;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            HWND focus = GetFocus();
            LONG_PTR style = focus ? GetWindowLongPtrW(focus, GWL_STYLE) : 0;
            bool isMulti = (style & ES_MULTILINE) != 0;
            if (!isMulti || (GetKeyState(VK_CONTROL) & 0x8000)) {
                if (ctx.onCommand) ctx.onCommand(ID_OK);
                continue;
            }
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    DestroyWindow(dlg);
    return ctx.result;
}

HWND makeLabel(HWND parent, HFONT font, const std::wstring& text, int x, int y, int w, int h, UINT dpi) {
    HWND ctrl = CreateWindowExW(0, L"STATIC", text.c_str(),
                                WS_CHILD | WS_VISIBLE,
                                dpiScale(x, dpi), dpiScale(y, dpi), dpiScale(w, dpi), dpiScale(h, dpi),
                                parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    setFont(ctrl, font);
    return ctrl;
}

HWND makeEdit(HWND parent, HFONT font, const std::wstring& text, int x, int y, int w, int h, UINT dpi, DWORD extraStyle = 0) {
    HWND ctrl = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text.c_str(),
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | extraStyle,
                                dpiScale(x, dpi), dpiScale(y, dpi), dpiScale(w, dpi), dpiScale(h, dpi),
                                parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    setFont(ctrl, font);
    return ctrl;
}

HWND makeButton(HWND parent, HFONT font, const std::wstring& text, int id, int x, int y, int w, int h, UINT dpi, DWORD extraStyle = 0) {
    HWND ctrl = CreateWindowExW(0, L"BUTTON", text.c_str(),
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | extraStyle,
                                dpiScale(x, dpi), dpiScale(y, dpi), dpiScale(w, dpi), dpiScale(h, dpi),
                                parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                GetModuleHandleW(nullptr), nullptr);
    setFont(ctrl, font);
    return ctrl;
}

HWND makeCombo(HWND parent, HFONT font, const std::vector<std::wstring>& items, int sel, int x, int y, int w, int h, UINT dpi) {
    HWND ctrl = CreateWindowExW(0, L"COMBOBOX", L"",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                dpiScale(x, dpi), dpiScale(y, dpi), dpiScale(w, dpi), dpiScale(h, dpi),
                                parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    setFont(ctrl, font);
    for (const auto& item : items) {
        SendMessageW(ctrl, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    }
    SendMessageW(ctrl, CB_SETCURSEL, sel, 0);
    return ctrl;
}

} // namespace

bool showSingleInput(
    HWND owner,
    const std::wstring& title,
    const std::wstring& label,
    const std::wstring& initialValue,
    std::wstring& outValue
) {
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    if (dpi == 0) dpi = 96;
    ModalCtx ctx;
    HWND dlg = createModalWindow(owner, title, 360, 140, &ctx);
    HFONT font = makeUiFont(owner);

    makeLabel(dlg, font, label, 16, 16, 328, 22, dpi);
    HWND edit = makeEdit(dlg, font, initialValue, 16, 44, 328, 28, dpi);
    makeButton(dlg, font, L"取消", ID_CANCEL, 174, 92, 80, 30, dpi);
    makeButton(dlg, font, L"确定", ID_OK, 264, 92, 80, 30, dpi, BS_DEFPUSHBUTTON);

    ctx.onCommand = [&](int id) {
        if (id == ID_OK) {
            outValue = getControlText(edit);
            ctx.result = 1;
            ctx.done = true;
        } else if (id == ID_CANCEL) {
            ctx.result = 0;
            ctx.done = true;
        }
    };
    SetFocus(edit);
    SendMessageW(edit, EM_SETSEL, 0, -1);
    int r = runModalLoop(owner, dlg, ctx);
    DeleteObject(font);
    return r == 1;
}

bool showMultilineInput(
    HWND owner,
    const std::wstring& title,
    const std::wstring& hint,
    std::wstring& outValue
) {
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    if (dpi == 0) dpi = 96;
    ModalCtx ctx;
    HWND dlg = createModalWindow(owner, title, 420, 260, &ctx);
    HFONT font = makeUiFont(owner);

    makeLabel(dlg, font, hint, 16, 14, 388, 22, dpi);
    HWND edit = makeEdit(dlg, font, L"", 16, 40, 388, 160, dpi,
                         ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL);
    makeButton(dlg, font, L"取消", ID_CANCEL, 234, 214, 80, 30, dpi);
    makeButton(dlg, font, L"导入", ID_OK, 324, 214, 80, 30, dpi, BS_DEFPUSHBUTTON);

    ctx.onCommand = [&](int id) {
        if (id == ID_OK) {
            outValue = getControlText(edit);
            ctx.result = 1;
            ctx.done = true;
        } else if (id == ID_CANCEL) {
            ctx.result = 0;
            ctx.done = true;
        }
    };
    SetFocus(edit);
    int r = runModalLoop(owner, dlg, ctx);
    DeleteObject(font);
    return r == 1;
}

bool showTwoFieldInput(
    HWND owner,
    const std::wstring& title,
    const std::wstring& label1,
    const std::wstring& initial1,
    const std::wstring& label2,
    const std::wstring& initial2,
    std::wstring& out1,
    std::wstring& out2
) {
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    if (dpi == 0) dpi = 96;
    ModalCtx ctx;
    HWND dlg = createModalWindow(owner, title, 400, 198, &ctx);
    HFONT font = makeUiFont(owner);

    makeLabel(dlg, font, label1, 16, 14, 368, 20, dpi);
    HWND e1 = makeEdit(dlg, font, initial1, 16, 36, 368, 28, dpi);
    makeLabel(dlg, font, label2, 16, 76, 368, 20, dpi);
    HWND e2 = makeEdit(dlg, font, initial2, 16, 98, 368, 28, dpi);
    makeButton(dlg, font, L"取消", ID_CANCEL, 214, 150, 80, 30, dpi);
    makeButton(dlg, font, L"保存", ID_OK, 304, 150, 80, 30, dpi, BS_DEFPUSHBUTTON);

    ctx.onCommand = [&](int id) {
        if (id == ID_OK) {
            out1 = getControlText(e1);
            out2 = getControlText(e2);
            ctx.result = 1;
            ctx.done = true;
        } else if (id == ID_CANCEL) {
            ctx.result = 0;
            ctx.done = true;
        }
    };
    SetFocus(e2);
    int r = runModalLoop(owner, dlg, ctx);
    DeleteObject(font);
    return r == 1;
}

bool showManualNode(HWND owner, ProxyNode& outNode) {
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    if (dpi == 0) dpi = 96;
    ModalCtx ctx;
    HWND dlg = createModalWindow(owner, L"手动创建节点", 400, 370, &ctx);
    HFONT font = makeUiFont(owner);

    makeLabel(dlg, font, L"协议", 16, 14, 80, 22, dpi);
    HWND cbProto = makeCombo(dlg, font, {L"VLESS", L"VMESS", L"TROJAN", L"Shadowsocks", L"Hysteria2"}, 0, 100, 12, 284, 180, dpi);

    makeLabel(dlg, font, L"备注名称", 16, 52, 80, 22, dpi);
    HWND eName = makeEdit(dlg, font, L"", 100, 48, 284, 28, dpi);

    makeLabel(dlg, font, L"服务器地址", 16, 92, 80, 22, dpi);
    HWND eHost = makeEdit(dlg, font, L"", 100, 88, 284, 28, dpi);

    makeLabel(dlg, font, L"端口", 16, 132, 80, 22, dpi);
    HWND ePort = makeEdit(dlg, font, L"443", 100, 128, 284, 28, dpi);

    makeLabel(dlg, font, L"UUID / 密码", 16, 172, 80, 22, dpi);
    HWND eSecret = makeEdit(dlg, font, L"", 100, 168, 284, 28, dpi);

    makeLabel(dlg, font, L"加密方式(SS)", 16, 212, 80, 22, dpi);
    HWND eMethod = makeEdit(dlg, font, L"aes-256-gcm", 100, 208, 284, 28, dpi);

    makeLabel(dlg, font, L"SNI (可选)", 16, 252, 80, 22, dpi);
    HWND eSni = makeEdit(dlg, font, L"", 100, 248, 284, 28, dpi);

    HWND chkTls = CreateWindowExW(0, L"BUTTON", L"启用 TLS",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                  dpiScale(100, dpi), dpiScale(286, dpi), dpiScale(160, dpi), dpiScale(24, dpi),
                                  dlg, nullptr, GetModuleHandleW(nullptr), nullptr);
    setFont(chkTls, font);
    SendMessageW(chkTls, BM_SETCHECK, BST_CHECKED, 0);

    makeButton(dlg, font, L"取消", ID_CANCEL, 214, 322, 80, 30, dpi);
    makeButton(dlg, font, L"创建", ID_OK, 304, 322, 80, 30, dpi, BS_DEFPUSHBUTTON);

    ctx.onCommand = [&](int id) {
        if (id == ID_OK) {
            std::string host = trimAscii(wideToUtf8(getControlText(eHost)));
            std::string secret = trimAscii(wideToUtf8(getControlText(eSecret)));
            int port = std::atoi(trimAscii(wideToUtf8(getControlText(ePort))).c_str());
            if (host.empty() || secret.empty() || port <= 0 || port > 65535) {
                MessageBoxW(dlg, L"请填写有效的服务器地址、端口和 UUID/密码", L"提示", MB_ICONINFORMATION);
                return;
            }
            int pIdx = static_cast<int>(SendMessageW(cbProto, CB_GETCURSEL, 0, 0));
            ProxyProtocol proto = ProxyProtocol::Vless;
            if (pIdx == 1) proto = ProxyProtocol::Vmess;
            else if (pIdx == 2) proto = ProxyProtocol::Trojan;
            else if (pIdx == 3) proto = ProxyProtocol::Shadowsocks;
            else if (pIdx == 4) proto = ProxyProtocol::Hysteria2;

            bool useTls = (SendMessageW(chkTls, BM_GETCHECK, 0, 0) == BST_CHECKED);
            std::string name = trimAscii(wideToUtf8(getControlText(eName)));
            if (name.empty()) name = host + ":" + std::to_string(port);
            std::string sni = trimAscii(wideToUtf8(getControlText(eSni)));
            std::string method = trimAscii(wideToUtf8(getControlText(eMethod)));
            if (method.empty()) method = "aes-256-gcm";

            JsonValue params = JsonValue::makeObject();
            if (proto == ProxyProtocol::Vless) {
                params["uuid"] = secret;
                params["security"] = useTls ? "tls" : "";
                params["sni"] = sni;
                params["type"] = "tcp";
            } else if (proto == ProxyProtocol::Vmess) {
                params["uuid"] = secret;
                params["alterId"] = 0;
                params["security"] = "auto";
                params["net"] = "tcp";
                params["tls"] = useTls ? "tls" : "";
                params["sni"] = sni;
            } else if (proto == ProxyProtocol::Trojan) {
                params["password"] = secret;
                params["security"] = "tls";
                params["sni"] = sni;
                params["type"] = "tcp";
            } else if (proto == ProxyProtocol::Shadowsocks) {
                params["method"] = method;
                params["password"] = secret;
            } else if (proto == ProxyProtocol::Hysteria2) {
                params["password"] = secret;
                params["sni"] = sni;
            }

            outNode = ProxyNode{};
            outNode.id = UriParser::nextNodeId();
            outNode.name = name;
            outNode.protocol = proto;
            outNode.server = host;
            outNode.port = port;
            outNode.group = "本地节点";
            outNode.params = std::move(params);
            outNode.createdAt = nowIso8601();

            ctx.result = 1;
            ctx.done = true;
        } else if (id == ID_CANCEL) {
            ctx.result = 0;
            ctx.done = true;
        }
    };
    SetFocus(eHost);
    int r = runModalLoop(owner, dlg, ctx);
    DeleteObject(font);
    return r == 1;
}

bool showAddRule(HWND owner, RoutingRule& outRule) {
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    if (dpi == 0) dpi = 96;
    ModalCtx ctx;
    HWND dlg = createModalWindow(owner, L"添加分流规则", 380, 215, &ctx);
    HFONT font = makeUiFont(owner);

    makeLabel(dlg, font, L"匹配类型", 16, 16, 80, 22, dpi);
    HWND cbType = makeCombo(dlg, font, {L"DOMAIN-SUFFIX", L"DOMAIN", L"DOMAIN-KEYWORD", L"IP-CIDR"}, 0, 100, 14, 264, 140, dpi);

    makeLabel(dlg, font, L"匹配值", 16, 58, 80, 22, dpi);
    HWND eVal = makeEdit(dlg, font, L"", 100, 54, 264, 28, dpi);

    makeLabel(dlg, font, L"命中策略", 16, 100, 80, 22, dpi);
    HWND cbPolicy = makeCombo(dlg, font, {L"直连", L"代理", L"拒绝"}, 0, 100, 98, 264, 120, dpi);

    makeButton(dlg, font, L"取消", ID_CANCEL, 194, 166, 80, 30, dpi);
    makeButton(dlg, font, L"添加", ID_OK, 284, 166, 80, 30, dpi, BS_DEFPUSHBUTTON);

    ctx.onCommand = [&](int id) {
        if (id == ID_OK) {
            int tIdx = static_cast<int>(SendMessageW(cbType, CB_GETCURSEL, 0, 0));
            RuleType rt = RuleType::DomainSuffix;
            if (tIdx == 1) rt = RuleType::Domain;
            else if (tIdx == 2) rt = RuleType::DomainKeyword;
            else if (tIdx == 3) rt = RuleType::IpCidr;

            std::string val = normalizeRuleValue(rt, wideToUtf8(getControlText(eVal)));
            if (val.empty()) {
                MessageBoxW(dlg, L"请输入匹配值（如 google.com 或 1.2.3.4）", L"提示", MB_ICONINFORMATION);
                return;
            }
            int pIdx = static_cast<int>(SendMessageW(cbPolicy, CB_GETCURSEL, 0, 0));
            RulePolicy rp = RulePolicy::Direct;
            if (pIdx == 1) rp = RulePolicy::Proxy;
            else if (pIdx == 2) rp = RulePolicy::Reject;

            outRule = RoutingRule{"rule_" + std::to_string(nowMicros()), rt, val, rp, true};
            ctx.result = 1;
            ctx.done = true;
        } else if (id == ID_CANCEL) {
            ctx.result = 0;
            ctx.done = true;
        }
    };
    SetFocus(eVal);
    int r = runModalLoop(owner, dlg, ctx);
    DeleteObject(font);
    return r == 1;
}

void showTextPreview(HWND owner, const std::wstring& title, const std::wstring& text) {
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    if (dpi == 0) dpi = 96;
    ModalCtx ctx;
    HWND dlg = createModalWindow(owner, title, 560, 460, &ctx);
    HFONT uiFont = makeUiFont(owner);
    HFONT monoFont = makeUiFont(owner, 11, true);

    // 将 \n 转为 \r\n 供 Win32 Edit 控件正确换行
    std::wstring crlf;
    crlf.reserve(text.size() + 64);
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r')) crlf += L"\r\n";
        else crlf.push_back(text[i]);
    }

    HWND edit = makeEdit(dlg, monoFont, crlf, 12, 12, 536, 396, dpi,
                         ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_READONLY | WS_VSCROLL | WS_HSCROLL);
    makeButton(dlg, uiFont, L"复制全部", ID_COPY, 368, 418, 86, 30, dpi);
    makeButton(dlg, uiFont, L"关闭", ID_CANCEL, 462, 418, 86, 30, dpi, BS_DEFPUSHBUTTON);

    ctx.onCommand = [&](int id) {
        if (id == ID_COPY) {
            WinSys::copyTextToClipboard(dlg, text);
            MessageBoxW(dlg, L"已复制到剪贴板", L"MHBOX", MB_ICONINFORMATION);
        } else {
            ctx.done = true;
        }
    };
    SetFocus(edit);
    runModalLoop(owner, dlg, ctx);
    DeleteObject(monoFont);
    DeleteObject(uiFont);
}

NodeDetailAction showNodeDetail(
    HWND owner,
    const ProxyNode& node,
    const std::vector<std::pair<std::string, std::wstring>>& detourCandidates,
    std::string& inOutDetourId
) {
    UINT dpi = owner ? GetDpiForWindow(owner) : 96;
    if (dpi == 0) dpi = 96;
    ModalCtx ctx;
    HWND dlg = createModalWindow(owner, L"节点详情与链式代理", 430, 326, &ctx);
    HFONT font = makeUiFont(owner);
    HFONT mono = makeUiFont(owner, 11, true);

    std::wstring info = L"名称: " + utf8ToWide(node.name) + L"\r\n"
                        L"协议: " + protocolShortLabel(node.protocol) + L"\r\n"
                        L"地址: " + utf8ToWide(node.server) + L":" + std::to_wstring(node.port) + L"\r\n"
                        L"分组: " + utf8ToWide(node.group) + L"\r\n";
    if (node.latencyMs.has_value()) {
        info += L"延迟: " + (*node.latencyMs < 0 ? L"超时" : (std::to_wstring(*node.latencyMs) + L" ms")) + L"\r\n";
    }
    if (!node.rawUri.empty()) {
        info += L"\r\n链接:\r\n" + utf8ToWide(node.rawUri);
    }

    makeEdit(dlg, mono, info, 16, 14, 398, 178, dpi,
             ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL);

    // 链式代理前置节点下拉选择
    makeLabel(dlg, font, L"代理通过（链式前置）:", 16, 206, 150, 22, dpi);
    std::vector<std::wstring> cbItems;
    cbItems.push_back(L"无（直连连接）");
    int selectedIdx = 0;
    for (size_t i = 0; i < detourCandidates.size(); ++i) {
        cbItems.push_back(detourCandidates[i].second);
        if (!inOutDetourId.empty() && detourCandidates[i].first == inOutDetourId) {
            selectedIdx = static_cast<int>(i) + 1;
        }
    }
    HWND cbDetour = makeCombo(dlg, font, cbItems, selectedIdx, 168, 202, 246, 220, dpi);
    makeLabel(dlg, font, L"选择前置节点后流量将按 本机 → 前置 → 当前节点 依次中转", 16, 234, 398, 20, dpi);

    makeButton(dlg, font, L"复制链接", ID_COPY, 16, 270, 74, 32, dpi);
    makeButton(dlg, font, L"重命名", ID_RENAME, 96, 270, 68, 32, dpi);
    makeButton(dlg, font, L"删除", ID_DELETE, 170, 270, 64, 32, dpi);
    makeButton(dlg, font, L"取消", ID_CANCEL, 248, 270, 74, 32, dpi);
    makeButton(dlg, font, L"保存链路", ID_SAVE_DETOUR, 330, 270, 84, 32, dpi, BS_DEFPUSHBUTTON);

    ctx.onCommand = [&](int id) {
        if (id == ID_COPY) ctx.result = static_cast<int>(NodeDetailAction::CopyUri);
        else if (id == ID_RENAME) ctx.result = static_cast<int>(NodeDetailAction::Rename);
        else if (id == ID_DELETE) ctx.result = static_cast<int>(NodeDetailAction::Delete);
        else if (id == ID_SAVE_DETOUR || id == ID_OK) {
            int cur = static_cast<int>(SendMessageW(cbDetour, CB_GETCURSEL, 0, 0));
            if (cur <= 0 || cur > static_cast<int>(detourCandidates.size())) {
                inOutDetourId.clear();
            } else {
                inOutDetourId = detourCandidates[static_cast<size_t>(cur - 1)].first;
            }
            ctx.result = static_cast<int>(NodeDetailAction::SaveDetour);
        } else {
            ctx.result = static_cast<int>(NodeDetailAction::Cancel);
        }
        ctx.done = true;
    };
    int r = runModalLoop(owner, dlg, ctx);
    DeleteObject(mono);
    DeleteObject(font);
    return static_cast<NodeDetailAction>(r);
}

} // namespace UiDialogs
} // namespace mhbox
