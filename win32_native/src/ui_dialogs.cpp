#include "ui_dialogs.h"

#include <commctrl.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <functional>
#include <vector>

#include "uri_parser.h"
#include "win_sys.h"

namespace mhbox {
namespace UiDialogs {

namespace {

constexpr const wchar_t* kDialogClass = L"MHBOX_Modal_Dialog";
constexpr const wchar_t* kPopupClass = L"MHBOX_Popup_Select";
constexpr const wchar_t* kNodeDetailClass = L"MHBOX_Node_Detail_Dialog";
constexpr const wchar_t* kAddSocks5Class = L"MHBOX_Add_Socks5_Dialog";

constexpr int ID_OK = 1;
constexpr int ID_CANCEL = 2;
constexpr int ID_COPY = 100;
constexpr int ID_ND_NAME_EDIT = 301;
constexpr int ID_ND_URI_EDIT = 302;
constexpr int ID_S5_QUICK_EDIT = 401;
constexpr int ID_S5_NAME_EDIT = 402;
constexpr int ID_S5_HOST_EDIT = 403;
constexpr int ID_S5_PORT_EDIT = 404;
constexpr int ID_S5_USER_EDIT = 405;
constexpr int ID_S5_PASS_EDIT = 406;
constexpr UINT_PTR TIMER_COPY_RESET = 1;
constexpr UINT_PTR TIMER_S5_PASTE_RESET = 2;

bool gDarkMode = false;
DWORD gLastPopupCloseTick = 0;
RECT gLastPopupAnchor{};
std::atomic<int> gNextCtrlId{2000};

int nextCtrlId() {
    return gNextCtrlId.fetch_add(1);
}

UiColors activeColors() {
    return gDarkMode ? UiColors::dark() : UiColors::light();
}

COLORREF latencyBadgeColor(int ms, const UiColors& c) {
    if (ms < 0) return c.red;
    if (ms < 150) return c.green;
    if (ms < 400) return c.orange;
    return c.red;
}

RECT getWorkAreaForWindow(HWND owner) {
    HMONITOR mon = MonitorFromWindow(owner, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        return mi.rcWork;
    }
    RECT rc{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &rc, 0)) {
        rc = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }
    return rc;
}

RECT getWorkAreaForRect(const RECT& r) {
    HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        return mi.rcWork;
    }
    return getWorkAreaForWindow(nullptr);
}

void ensureDialogClass() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kDialogClass;
    RegisterClassExW(&wc);
    registered = true;
}

void ensurePopupClass() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kPopupClass;
    RegisterClassExW(&wc);
    registered = true;
}

void ensureNodeDetailClass() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kNodeDetailClass;
    RegisterClassExW(&wc);
    registered = true;
}

void ensureAddSocks5Class() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kAddSocks5Class;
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

std::wstring toCrlf(const std::wstring& text) {
    std::wstring crlf;
    crlf.reserve(text.size() + 32);
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r')) crlf += L"\r\n";
        else crlf.push_back(text[i]);
    }
    return crlf;
}

struct ModalCtx {
    bool done = false;
    int result = 0;
    HBRUSH bgBrush = nullptr;
    COLORREF bgColor = RGB(242, 242, 247);
    COLORREF textColor = RGB(20, 22, 28);
    COLORREF editBgColor = RGB(255, 255, 255);
    HBRUSH editBrush = nullptr;
    std::function<void(int cmdId)> onCommand;

    void initTheme() {
        UiColors c = activeColors();
        bgColor = c.bg;
        textColor = c.text;
        editBgColor = c.card;
        bgBrush = CreateSolidBrush(bgColor);
        editBrush = CreateSolidBrush(editBgColor);
    }

    void cleanupTheme() {
        if (bgBrush) { DeleteObject(bgBrush); bgBrush = nullptr; }
        if (editBrush) { DeleteObject(editBrush); editBrush = nullptr; }
    }
};

LRESULT CALLBACK ModalWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<ModalCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_ERASEBKGND:
        if (ctx && ctx->bgBrush) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(reinterpret_cast<HDC>(wp), &rc, ctx->bgBrush);
            return 1;
        }
        break;
    case WM_CTLCOLORDLG:
        if (ctx && ctx->bgBrush) return reinterpret_cast<LRESULT>(ctx->bgBrush);
        break;
    case WM_CTLCOLORSTATIC:
        if (ctx && ctx->bgBrush) {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, ctx->textColor);
            SetBkColor(hdc, ctx->bgColor);
            return reinterpret_cast<LRESULT>(ctx->bgBrush);
        }
        break;
    case WM_CTLCOLOREDIT:
        if (ctx && ctx->editBrush) {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, ctx->textColor);
            SetBkColor(hdc, ctx->editBgColor);
            return reinterpret_cast<LRESULT>(ctx->editBrush);
        }
        break;
    case WM_COMMAND: {
        // 严格过滤通知码：仅响应明确的按钮点击或无控件句柄的快捷键命令
        int code = HIWORD(wp);
        int id = LOWORD(wp);
        if (id != 0 && (code == BN_CLICKED || lp == 0)) {
            if (ctx && ctx->onCommand) {
                ctx->onCommand(id);
                return 0;
            }
        }
        return 0;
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
    ctx->initTheme();

    UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    if (dpi == 0) dpi = 96;

    int w = dpiScale(clientW, dpi);
    int h = dpiScale(clientH, dpi);
    RECT rc{0, 0, w, h};
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectExForDpi(&rc, style, FALSE, WS_EX_DLGMODALFRAME, dpi);
    int ww = rc.right - rc.left;
    int wh = rc.bottom - rc.top;

    RECT work = getWorkAreaForWindow(owner);
    int x = work.left + ((work.right - work.left) - ww) / 2;
    int y = work.top + ((work.bottom - work.top) - wh) / 2;
    RECT parentRc{};
    if (owner && GetWindowRect(owner, &parentRc)) {
        x = parentRc.left + ((parentRc.right - parentRc.left) - ww) / 2;
        y = parentRc.top + ((parentRc.bottom - parentRc.top) - wh) / 2;
    }
    x = std::clamp(x, static_cast<int>(work.left + 8), std::max(static_cast<int>(work.left + 8), static_cast<int>(work.right - ww - 8)));
    y = std::clamp(y, static_cast<int>(work.top + 8), std::max(static_cast<int>(work.top + 8), static_cast<int>(work.bottom - wh - 8)));

    HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kDialogClass,
        title.c_str(),
        style,
        x, y, ww, wh,
        owner, nullptr, GetModuleHandleW(nullptr), nullptr
    );
    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ModalWndProc));
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
    WinSys::applyTitleBarTheme(hwnd, gDarkMode);
    return hwnd;
}

HFONT makeUiFont(HWND owner, int pt = 13, bool mono = false) {
    UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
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
    ctx.cleanupTheme();
    return ctx.result;
}

HWND makeLabel(HWND parent, HFONT font, const std::wstring& text, int x, int y, int w, int h, UINT dpi) {
    HWND ctrl = CreateWindowExW(0, L"STATIC", text.c_str(),
                                WS_CHILD | WS_VISIBLE,
                                dpiScale(x, dpi), dpiScale(y, dpi), dpiScale(w, dpi), dpiScale(h, dpi),
                                parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(nextCtrlId())),
                                GetModuleHandleW(nullptr), nullptr);
    setFont(ctrl, font);
    return ctrl;
}

HWND makeEdit(HWND parent, HFONT font, const std::wstring& text, int x, int y, int w, int h, UINT dpi, DWORD extraStyle = 0) {
    HWND ctrl = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text.c_str(),
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | extraStyle,
                                dpiScale(x, dpi), dpiScale(y, dpi), dpiScale(w, dpi), dpiScale(h, dpi),
                                parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(nextCtrlId())),
                                GetModuleHandleW(nullptr), nullptr);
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
                                parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(nextCtrlId())),
                                GetModuleHandleW(nullptr), nullptr);
    setFont(ctrl, font);
    for (const auto& item : items) {
        SendMessageW(ctrl, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    }
    SendMessageW(ctrl, CB_SETCURSEL, sel, 0);
    return ctrl;
}

// ---------- 纯 GDI+ 圆角阴影自定义下拉浮层 ----------

struct PopupCtx {
    const std::vector<PopupSelectItem>* items = nullptr;
    std::wstring headerTitle;
    UiColors colors = UiColors::light();
    UiFonts fonts;
    UINT dpi = 96;
    int headerH = 0;
    int padY = 6;
    int totalContentH = 0;
    int scrollY = 0;
    int maxScroll = 0;
    int hoverIdx = -1;
    int pressedIdx = -1;
    int selectedIdx = -1;
    bool done = false;
    bool trackingLeave = false;
    std::vector<int> itemTops;
    std::vector<int> itemHeights;

    int hitTest(int x, int y, int w, int h) const {
        if (!items) return -1;
        if (x < 0 || x >= w || y < headerH + padY || y >= h - padY) return -1;
        int cy = y - headerH - padY + scrollY;
        for (size_t i = 0; i < itemTops.size(); ++i) {
            if (cy >= itemTops[i] && cy < itemTops[i] + itemHeights[i]) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void ensureVisible(int idx, int viewH) {
        if (idx < 0 || idx >= static_cast<int>(itemTops.size())) return;
        int top = itemTops[static_cast<size_t>(idx)];
        int bot = top + itemHeights[static_cast<size_t>(idx)];
        if (top < scrollY) scrollY = top;
        else if (bot > scrollY + viewH) scrollY = bot - viewH;
        scrollY = std::clamp(scrollY, 0, maxScroll);
    }
};

LRESULT CALLBACK PopupWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<PopupCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (ctx && w > 0 && h > 0) {
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(mem, bmp);

            const auto& c = ctx->colors;
            UINT dpi = ctx->dpi;
            COLORREF borderCol = gDarkMode ? RGB(60, 62, 70) : RGB(214, 222, 234);
            COLORREF hoverCol = gDarkMode ? RGB(28, 48, 74) : RGB(234, 243, 255);
            COLORREF selBgCol = gDarkMode ? RGB(22, 42, 68) : RGB(238, 245, 255);

            HBRUSH bgBr = CreateSolidBrush(c.card);
            FillRect(mem, &rc, bgBr);
            DeleteObject(bgBr);

            int padX = dpiScale(6, dpi);
            int yTop = 0;

            if (!ctx->headerTitle.empty()) {
                RECT hr{dpiScale(14, dpi), 0, w - dpiScale(14, dpi), ctx->headerH};
                drawTextRect(mem, ctx->headerTitle, hr, c.textMuted, ctx->fonts.section);
                drawHLine(mem, dpiScale(10, dpi), w - dpiScale(10, dpi), ctx->headerH - 1, c.divider);
                yTop = ctx->headerH;
            }

            int clipTop = yTop + ctx->padY;
            int clipBot = h - ctx->padY;
            int viewH = std::max(0, clipBot - clipTop);

            if (ctx->items) {
                SaveDC(mem);
                IntersectClipRect(mem, 0, clipTop, w, clipBot);

                for (size_t i = 0; i < ctx->items->size(); ++i) {
                    const auto& item = (*ctx->items)[i];
                    int iy = clipTop + ctx->itemTops[i] - ctx->scrollY;
                    int ih = ctx->itemHeights[i];
                    if (iy + ih < clipTop || iy > clipBot) continue;

                    RECT rowRc{padX, iy + dpiScale(1, dpi), w - padX, iy + ih - dpiScale(1, dpi)};
                    bool isPressed = (static_cast<int>(i) == ctx->pressedIdx);
                    bool isHover = (static_cast<int>(i) == ctx->hoverIdx);
                    if (isPressed) {
                        fillRoundRect(mem, rowRc, dpiScale(8, dpi),
                                      gDarkMode ? RGB(36, 66, 104) : RGB(214, 232, 255));
                    } else if (isHover) {
                        fillRoundRect(mem, rowRc, dpiScale(8, dpi), hoverCol);
                    } else if (item.selected) {
                        fillRoundRect(mem, rowRc, dpiScale(8, dpi), selBgCol);
                    }

                    int textX = rowRc.left + dpiScale(10, dpi);
                    int textRight = rowRc.right - dpiScale(item.selected ? 32 : 10, dpi);

                    if (item.hasIcon) {
                        int bsz = dpiScale(26, dpi);
                        RECT ib{rowRc.left + dpiScale(9, dpi), rowRc.top + (rowRc.bottom - rowRc.top - bsz) / 2,
                                rowRc.left + dpiScale(9, dpi) + bsz, rowRc.top + (rowRc.bottom - rowRc.top + bsz) / 2};
                        drawIconBadge(mem, ib, item.iconColor, item.icon);
                        textX = ib.right + dpiScale(10, dpi);
                    } else if (!item.badgeText.empty()) {
                        int bw = dpiScale(static_cast<int>(item.badgeText.size()) * 7 + 12, dpi);
                        int bh = dpiScale(18, dpi);
                        RECT br{rowRc.left + dpiScale(9, dpi), rowRc.top + (rowRc.bottom - rowRc.top - bh) / 2,
                                rowRc.left + dpiScale(9, dpi) + bw, rowRc.top + (rowRc.bottom - rowRc.top + bh) / 2};
                        fillRoundRect(mem, br, dpiScale(5, dpi), blendColor(c.card, item.badgeColor, gDarkMode ? 72 : 34));
                        drawTextRect(mem, item.badgeText, br, item.badgeColor, ctx->fonts.badge,
                                     DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                        textX = br.right + dpiScale(9, dpi);
                    }

                    if (!item.subtitle.empty()) {
                        RECT tr{textX, rowRc.top + dpiScale(6, dpi), textRight, rowRc.top + dpiScale(26, dpi)};
                        drawTextRect(mem, item.title, tr, item.selected ? c.primary : c.text,
                                     item.selected ? ctx->fonts.bodyBold : ctx->fonts.body);
                        RECT sr{textX, rowRc.top + dpiScale(26, dpi), textRight, rowRc.bottom - dpiScale(5, dpi)};
                        drawTextRect(mem, item.subtitle, sr, c.textMuted, ctx->fonts.smallFont);
                    } else {
                        RECT tr{textX, rowRc.top, textRight, rowRc.bottom};
                        drawTextRect(mem, item.title, tr, item.selected ? c.primary : c.text,
                                     item.selected ? ctx->fonts.bodyBold : ctx->fonts.body);
                    }

                    if (item.selected) {
                        int csz = dpiScale(16, dpi);
                        int cx = rowRc.right - dpiScale(18, dpi);
                        int cy = (rowRc.top + rowRc.bottom) / 2;
                        drawVectorIcon(mem, {cx - csz / 2, cy - csz / 2, cx + csz / 2, cy + csz / 2},
                                       VecIcon::Check, c.primary, 2.3f);
                    }
                }
                RestoreDC(mem, -1);

                if (ctx->maxScroll > 0 && viewH > 20) {
                    int barW = dpiScale(3, dpi);
                    int trackH = viewH - dpiScale(6, dpi);
                    int thumbH = std::max(dpiScale(24, dpi),
                                          static_cast<int>(static_cast<double>(trackH) * viewH / ctx->totalContentH));
                    int thumbY = clipTop + dpiScale(3, dpi) +
                                 static_cast<int>((trackH - thumbH) * (static_cast<double>(ctx->scrollY) / ctx->maxScroll));
                    RECT thumb{w - barW - dpiScale(3, dpi), thumbY, w - dpiScale(3, dpi), thumbY + thumbH};
                    fillRoundRect(mem, thumb, 2, blendColor(c.card, c.textMuted, 120));
                }
            }

            // 外边框柔和描边（与 Win11 圆角匹配）
            {
                Gdiplus::Graphics g(mem);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                Gdiplus::GraphicsPath borderPath;
                addRoundRectPath(borderPath, 0.5f, 0.5f, static_cast<Gdiplus::REAL>(w - 1),
                                 static_cast<Gdiplus::REAL>(h - 1), static_cast<Gdiplus::REAL>(dpiScale(12, dpi)));
                Gdiplus::Pen pen(toGdip(borderCol), 1.0f);
                g.DrawPath(&pen, &borderPath);
            }

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, oldBmp);
            DeleteObject(bmp);
            DeleteDC(mem);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (ctx) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int idx = ctx->hitTest(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)),
                                   rc.right - rc.left, rc.bottom - rc.top);
            if (idx != ctx->hoverIdx) {
                ctx->hoverIdx = idx;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, idx >= 0 ? IDC_HAND : IDC_ARROW));
            if (!ctx->trackingLeave) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                ctx->trackingLeave = true;
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (ctx) {
            ctx->trackingLeave = false;
            if (ctx->hoverIdx != -1) {
                ctx->hoverIdx = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (ctx) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            ctx->pressedIdx = ctx->hitTest(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)),
                                           rc.right - rc.left, rc.bottom - rc.top);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (ctx) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int idx = ctx->hitTest(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)),
                                   rc.right - rc.left, rc.bottom - rc.top);
            int wasPressed = ctx->pressedIdx;
            ctx->pressedIdx = -1;
            if (idx >= 0 && idx == wasPressed) {
                ctx->selectedIdx = idx;
                ctx->done = true;
            } else {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (ctx && ctx->maxScroll > 0) {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            int step = dpiScale(42, ctx->dpi);
            ctx->scrollY = std::clamp(ctx->scrollY - (delta > 0 ? step : -step), 0, ctx->maxScroll);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
        if (ctx) {
            if (wp == VK_ESCAPE) {
                ctx->selectedIdx = -1;
                ctx->done = true;
            } else if (wp == VK_RETURN && ctx->hoverIdx >= 0) {
                ctx->selectedIdx = ctx->hoverIdx;
                ctx->done = true;
            } else if ((wp == VK_DOWN || wp == VK_UP) && ctx->items && !ctx->items->empty()) {
                int count = static_cast<int>(ctx->items->size());
                if (ctx->hoverIdx < 0) {
                    ctx->hoverIdx = (wp == VK_DOWN) ? 0 : count - 1;
                } else {
                    ctx->hoverIdx = (ctx->hoverIdx + (wp == VK_DOWN ? 1 : -1) + count) % count;
                }
                RECT rc{};
                GetClientRect(hwnd, &rc);
                int viewH = std::max(0, static_cast<int>(rc.bottom - rc.top) - ctx->headerH - ctx->padY * 2);
                ctx->ensureVisible(ctx->hoverIdx, viewH);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    case WM_ACTIVATE:
        if (ctx && LOWORD(wp) == WA_INACTIVE) {
            ctx->done = true;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------- 纯 GDI+ 蓝白分组卡片式「节点详情与链式代理」弹窗 ----------

struct NodeDetailCtx {
    const ProxyNode* node = nullptr;
    const std::vector<DetourCandidate>* candidates = nullptr;
    std::function<std::wstring(const std::string&)> formatChainPreview;
    std::string detourId;
    UiColors colors = UiColors::light();
    UiFonts fonts;
    UINT dpi = 96;
    HWND nameEdit = nullptr;
    HWND uriEdit = nullptr;
    HBRUSH editBrush = nullptr;
    HBRUSH bgBrush = nullptr;

    RECT detourRowRc{};
    RECT copyBtnRc{};
    RECT deleteBtnRc{};
    RECT cancelBtnRc{};
    RECT saveBtnRc{};

    int hoverId = 0; // 1=detour 2=copy 3=delete 4=cancel 5=save
    bool trackingLeave = false;
    bool copiedFeedback = false;
    bool done = false;
    NodeDetailAction result = NodeDetailAction::Cancel;
    std::string outName;

    std::wstring currentDetourLabel() const {
        if (detourId.empty() || !candidates) return L"无（直连）";
        for (const auto& c : *candidates) {
            if (c.id == detourId) return c.name;
        }
        return L"无（直连）";
    }

    int hitTest(int x, int y) const {
        POINT pt{x, y};
        if (PtInRect(&detourRowRc, pt)) return 1;
        if (PtInRect(&copyBtnRc, pt)) return 2;
        if (PtInRect(&deleteBtnRc, pt)) return 3;
        if (PtInRect(&cancelBtnRc, pt)) return 4;
        if (PtInRect(&saveBtnRc, pt)) return 5;
        return 0;
    }

    void layoutRects(int w, int h) {
        int pad = dpiScale(16, dpi);
        int cw = w - pad * 2;
        int y = dpiScale(14, dpi);

        // 顶部概览卡
        y += dpiScale(72, dpi) + dpiScale(12, dpi);

        // 备注名卡
        y += dpiScale(76, dpi) + dpiScale(12, dpi);

        // 链式代理卡
        int detourCardY = y;
        detourRowRc = {pad, detourCardY, pad + cw, detourCardY + dpiScale(52, dpi)};
        y += dpiScale(106, dpi) + dpiScale(12, dpi);

        // 原始链接卡
        int uriCardY = y;
        copyBtnRc = {pad + cw - dpiScale(94, dpi), uriCardY + dpiScale(10, dpi),
                     pad + cw - dpiScale(14, dpi), uriCardY + dpiScale(34, dpi)};
        y += dpiScale(126, dpi) + dpiScale(14, dpi);

        // 底部按钮栏
        int btnH = dpiScale(38, dpi);
        int btnY = std::min(h - pad - btnH, y);
        deleteBtnRc = {pad, btnY, pad + dpiScale(96, dpi), btnY + btnH};
        saveBtnRc = {pad + cw - dpiScale(96, dpi), btnY, pad + cw, btnY + btnH};
        cancelBtnRc = {saveBtnRc.left - dpiScale(10, dpi) - dpiScale(84, dpi), btnY,
                       saveBtnRc.left - dpiScale(10, dpi), btnY + btnH};

        if (nameEdit) {
            int ex = pad + dpiScale(22, dpi);
            int ew = cw - dpiScale(44, dpi);
            int ey = dpiScale(14 + 72 + 12 + 37, dpi);
            SetWindowPos(nameEdit, nullptr, ex, ey, ew, dpiScale(22, dpi), SWP_NOZORDER);
        }
        if (uriEdit) {
            int ex = pad + dpiScale(22, dpi);
            int ew = cw - dpiScale(44, dpi);
            int ey = uriCardY + dpiScale(46, dpi);
            SetWindowPos(uriEdit, nullptr, ex, ey, ew, dpiScale(64, dpi), SWP_NOZORDER);
        }
    }
};

void openDetourPopup(HWND dlg, NodeDetailCtx& ctx) {
    if (!ctx.candidates) return;
    std::vector<PopupSelectItem> items;
    PopupSelectItem noneItem;
    noneItem.title = L"无（直连连接）";
    noneItem.subtitle = L"当前节点直接出站，不经前置中转";
    noneItem.hasIcon = true;
    noneItem.icon = VecIcon::Globe;
    noneItem.iconColor = ctx.colors.textMuted;
    noneItem.selected = ctx.detourId.empty();
    items.push_back(std::move(noneItem));

    for (const auto& cand : *ctx.candidates) {
        PopupSelectItem item;
        item.title = cand.name;
        item.subtitle = cand.serverPort;
        item.badgeText = protocolShortLabel(cand.protocol);
        item.badgeColor = protocolBadgeColor(cand.protocol);
        item.selected = (!ctx.detourId.empty() && cand.id == ctx.detourId);
        items.push_back(std::move(item));
    }

    RECT anchorScreen = ctx.detourRowRc;
    MapWindowPoints(dlg, nullptr, reinterpret_cast<LPPOINT>(&anchorScreen), 2);
    int widthDip = MulDiv(ctx.detourRowRc.right - ctx.detourRowRc.left, 96, static_cast<int>(ctx.dpi));
    int picked = showPopupSelect(dlg, anchorScreen, std::max(320, widthDip), L"选择链式前置节点", items, false);
    if (picked == 0) {
        ctx.detourId.clear();
        InvalidateRect(dlg, nullptr, FALSE);
    } else if (picked > 0 && static_cast<size_t>(picked - 1) < ctx.candidates->size()) {
        ctx.detourId = (*ctx.candidates)[static_cast<size_t>(picked - 1)].id;
        InvalidateRect(dlg, nullptr, FALSE);
    }
}

void triggerNodeDetailAction(HWND dlg, NodeDetailCtx& ctx, int hitId) {
    if (hitId == 1) {
        openDetourPopup(dlg, ctx);
    } else if (hitId == 2) {
        if (!ctx.node || ctx.node->rawUri.empty()) {
            MessageBoxW(dlg, L"该节点为手动创建，无原始链接", L"MHBOX", MB_ICONINFORMATION);
            return;
        }
        WinSys::copyTextToClipboard(dlg, utf8ToWide(ctx.node->rawUri));
        ctx.copiedFeedback = true;
        SetTimer(dlg, TIMER_COPY_RESET, 1800, nullptr);
        InvalidateRect(dlg, &ctx.copyBtnRc, FALSE);
    } else if (hitId == 3) {
        std::wstring msg = L"确定要删除节点「" + utf8ToWide(ctx.node ? ctx.node->name : "") + L"」吗？";
        if (MessageBoxW(dlg, msg.c_str(), L"删除节点", MB_YESNO | MB_ICONWARNING) == IDYES) {
            ctx.result = NodeDetailAction::Delete;
            ctx.done = true;
        }
    } else if (hitId == 4) {
        ctx.result = NodeDetailAction::Cancel;
        ctx.done = true;
    } else if (hitId == 5) {
        std::string trimmed = trimAscii(wideToUtf8(getControlText(ctx.nameEdit)));
        ctx.outName = trimmed.empty() && ctx.node ? ctx.node->name : trimmed;
        ctx.result = NodeDetailAction::Save;
        ctx.done = true;
    }
}

LRESULT CALLBACK NodeDetailWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<NodeDetailCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
        if (ctx && ctx->editBrush) {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, ctx->colors.text);
            SetBkColor(hdc, ctx->colors.cardSub);
            return reinterpret_cast<LRESULT>(ctx->editBrush);
        }
        break;
    case WM_TIMER:
        if (ctx && wp == TIMER_COPY_RESET) {
            KillTimer(hwnd, TIMER_COPY_RESET);
            ctx->copiedFeedback = false;
            InvalidateRect(hwnd, &ctx->copyBtnRc, FALSE);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (ctx && ctx->node && w > 0 && h > 0) {
            ctx->layoutRects(w, h);
            const auto& c = ctx->colors;
            const auto& node = *ctx->node;
            UINT dpi = ctx->dpi;
            int pad = dpiScale(16, dpi);
            int cw = w - pad * 2;
            int cardR = dpiScale(13, dpi);

            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(mem, bmp);

            HBRUSH bgBr = CreateSolidBrush(c.bg);
            FillRect(mem, &rc, bgBr);
            DeleteObject(bgBr);

            int y = dpiScale(14, dpi);

            // 1. 顶部节点概览卡片
            int topH = dpiScale(72, dpi);
            RECT topCard{pad, y, pad + cw, y + topH};
            fillRoundRect(mem, topCard, cardR, c.card);

            COLORREF protoCol = protocolBadgeColor(node.protocol);
            std::wstring protoText = protocolShortLabel(node.protocol);
            int pbw = dpiScale(static_cast<int>(protoText.size()) * 7 + 16, dpi);
            int pbh = dpiScale(24, dpi);
            RECT protoRc{pad + dpiScale(14, dpi), y + (topH - pbh) / 2,
                         pad + dpiScale(14, dpi) + pbw, y + (topH + pbh) / 2};
            fillRoundRect(mem, protoRc, dpiScale(7, dpi), blendColor(c.card, protoCol, gDarkMode ? 72 : 34));
            drawTextRect(mem, protoText, protoRc, protoCol, ctx->fonts.badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            // 右侧延迟胶囊
            int rightReserve = dpiScale(16, dpi);
            std::wstring latStr = L"未测速";
            COLORREF latCol = c.textMuted;
            if (node.latencyMs.has_value()) {
                int ms = *node.latencyMs;
                latStr = (ms < 0) ? L"超时" : (std::to_wstring(ms) + L" ms");
                latCol = latencyBadgeColor(ms, c);
            }
            int lbw = dpiScale(64, dpi);
            int lbh = dpiScale(24, dpi);
            RECT latRc{pad + cw - dpiScale(14, dpi) - lbw, y + (topH - lbh) / 2,
                       pad + cw - dpiScale(14, dpi), y + (topH + lbh) / 2};
            fillRoundRect(mem, latRc, lbh / 2, blendColor(c.card, latCol, gDarkMode ? 65 : 28));
            drawTextRect(mem, latStr, latRc, latCol, ctx->fonts.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            rightReserve = lbw + dpiScale(24, dpi);

            int infoX = protoRc.right + dpiScale(12, dpi);
            int infoRight = pad + cw - rightReserve;
            drawTextRect(mem, utf8ToWide(node.name), {infoX, y + dpiScale(13, dpi), infoRight, y + dpiScale(35, dpi)},
                         c.text, ctx->fonts.bodyBold);
            std::wstring meta = utf8ToWide(node.server) + L":" + std::to_wstring(node.port) +
                                L"  ·  " + utf8ToWide(node.group);
            drawTextRect(mem, meta, {infoX, y + dpiScale(37, dpi), infoRight, y + dpiScale(57, dpi)},
                         c.textMuted, ctx->fonts.smallFont);
            y += topH + dpiScale(12, dpi);

            // 2. 备注名称卡片
            int nameCardH = dpiScale(76, dpi);
            RECT nameCard{pad, y, pad + cw, y + nameCardH};
            fillRoundRect(mem, nameCard, cardR, c.card);
            drawTextRect(mem, L"备注名称", {pad + dpiScale(14, dpi), y + dpiScale(9, dpi), pad + cw - dpiScale(14, dpi), y + dpiScale(27, dpi)},
                         c.textMuted, ctx->fonts.section);
            RECT nameBox{pad + dpiScale(14, dpi), y + dpiScale(31, dpi), pad + cw - dpiScale(14, dpi), y + dpiScale(65, dpi)};
            fillRoundRect(mem, nameBox, dpiScale(8, dpi), c.cardSub, c.divider);
            y += nameCardH + dpiScale(12, dpi);

            // 3. 链式代理卡片（「代理通过」）
            int detourCardH = dpiScale(106, dpi);
            RECT detourCard{pad, y, pad + cw, y + detourCardH};
            fillRoundRect(mem, detourCard, cardR, c.card);

            if (ctx->hoverId == 1) {
                RECT hoverRc{pad + dpiScale(4, dpi), y + dpiScale(4, dpi),
                             pad + cw - dpiScale(4, dpi), y + dpiScale(49, dpi)};
                fillRoundRect(mem, hoverRc, dpiScale(9, dpi),
                              gDarkMode ? RGB(34, 42, 56) : RGB(238, 245, 255));
            }
            int bsz = dpiScale(28, dpi);
            RECT cIcon{pad + dpiScale(14, dpi), y + (dpiScale(52, dpi) - bsz) / 2,
                       pad + dpiScale(14, dpi) + bsz, y + (dpiScale(52, dpi) + bsz) / 2};
            drawIconBadge(mem, cIcon, c.purple, VecIcon::Chain);
            drawTextRect(mem, L"代理通过（链式前置）",
                         {cIcon.right + dpiScale(10, dpi), y, pad + cw / 2 + dpiScale(12, dpi), y + dpiScale(52, dpi)},
                         c.text, ctx->fonts.bodyBold);
            std::wstring detourLabel = ctx->currentDetourLabel();
            int pillH = dpiScale(30, dpi);
            int pillMaxW = std::min(dpiScale(220, dpi), cw / 2 - dpiScale(24, dpi));
            int estPillW = std::clamp(dpiScale(static_cast<int>(detourLabel.size()) * 13 + 38, dpi),
                                      dpiScale(118, dpi), pillMaxW);
            RECT pillRc{pad + cw - dpiScale(14, dpi) - estPillW, y + (dpiScale(52, dpi) - pillH) / 2,
                        pad + cw - dpiScale(14, dpi), y + (dpiScale(52, dpi) + pillH) / 2};
            COLORREF pillBg = (ctx->hoverId == 1)
                ? blendColor(c.cardSub, c.primary, gDarkMode ? 45 : 22)
                : c.cardSub;
            COLORREF pillBorder = (ctx->hoverId == 1) ? c.primary : c.divider;
            fillRoundRect(mem, pillRc, dpiScale(8, dpi), pillBg, pillBorder);
            drawTextRect(mem, detourLabel,
                         {pillRc.left + dpiScale(10, dpi), pillRc.top, pillRc.right - dpiScale(26, dpi), pillRc.bottom},
                         ctx->detourId.empty() ? c.text : c.purple,
                         ctx->fonts.smallFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            drawVectorIcon(mem, {pillRc.right - dpiScale(21, dpi), pillRc.top + dpiScale(8, dpi),
                                 pillRc.right - dpiScale(7, dpi), pillRc.bottom - dpiScale(8, dpi)},
                           VecIcon::ChevronDown, ctx->detourId.empty() ? c.textMuted : c.purple, 1.9f);

            // 链路预览条
            RECT previewRc{pad + dpiScale(14, dpi), y + dpiScale(56, dpi),
                           pad + cw - dpiScale(14, dpi), y + dpiScale(92, dpi)};
            fillRoundRect(mem, previewRc, dpiScale(8, dpi),
                          ctx->detourId.empty() ? c.cardSub : blendColor(c.card, c.purple, gDarkMode ? 52 : 24));
            drawVectorIcon(mem, {previewRc.left + dpiScale(10, dpi), previewRc.top + dpiScale(10, dpi),
                                 previewRc.left + dpiScale(26, dpi), previewRc.bottom - dpiScale(10, dpi)},
                           VecIcon::Route, ctx->detourId.empty() ? c.textMuted : c.purple, 1.7f);
            std::wstring previewTxt = ctx->formatChainPreview
                ? (L"链路预览：" + ctx->formatChainPreview(ctx->detourId))
                : (L"链路预览：本机 → " + utf8ToWide(node.name));
            drawTextRect(mem, previewTxt,
                         {previewRc.left + dpiScale(32, dpi), previewRc.top,
                          previewRc.right - dpiScale(10, dpi), previewRc.bottom},
                         ctx->detourId.empty() ? c.textMuted : c.purple, ctx->fonts.smallFont);
            y += detourCardH + dpiScale(12, dpi);

            // 4. 原始链接卡片
            int uriCardH = dpiScale(126, dpi);
            RECT uriCard{pad, y, pad + cw, y + uriCardH};
            fillRoundRect(mem, uriCard, cardR, c.card);
            std::wstring uriTitle = (node.protocol == ProxyProtocol::Socks5)
                ? L"SOCKS5 配置（IP:端口:用户名:密码）"
                : L"原始链接";
            drawTextRect(mem, uriTitle,
                         {pad + dpiScale(14, dpi), y + dpiScale(10, dpi), ctx->copyBtnRc.left - dpiScale(8, dpi), y + dpiScale(34, dpi)},
                         c.textMuted, ctx->fonts.section);

            COLORREF copyBg = ctx->copiedFeedback
                ? blendColor(c.card, c.green, gDarkMode ? 65 : 32)
                : blendColor(c.card, c.primary, ctx->hoverId == 2 ? (gDarkMode ? 88 : 50) : (gDarkMode ? 65 : 28));
            fillRoundRect(mem, ctx->copyBtnRc, dpiScale(7, dpi), copyBg);
            drawTextRect(mem, ctx->copiedFeedback ? L"✓ 已复制" : L"复制链接", ctx->copyBtnRc,
                         ctx->copiedFeedback ? c.green : c.primary,
                         ctx->fonts.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            RECT uriBox{pad + dpiScale(14, dpi), y + dpiScale(40, dpi), pad + cw - dpiScale(14, dpi), y + dpiScale(116, dpi)};
            fillRoundRect(mem, uriBox, dpiScale(8, dpi), c.cardSub, c.divider);

            // 5. 底部圆角按钮栏
            COLORREF delBg = (ctx->hoverId == 3)
                ? blendColor(c.redBg, c.red, gDarkMode ? 55 : 28)
                : c.redBg;
            fillRoundRect(mem, ctx->deleteBtnRc, dpiScale(10, dpi), delBg, c.redBorder);
            drawTextRect(mem, L"删除节点", ctx->deleteBtnRc, c.red, ctx->fonts.bodyBold,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            COLORREF canBg = (ctx->hoverId == 4)
                ? blendColor(c.card, c.textMuted, gDarkMode ? 50 : 28)
                : c.card;
            fillRoundRect(mem, ctx->cancelBtnRc, dpiScale(10, dpi), canBg, c.divider);
            drawTextRect(mem, L"取消", ctx->cancelBtnRc, c.text, ctx->fonts.bodyBold,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            COLORREF saveBg = (ctx->hoverId == 5)
                ? blendColor(c.primary, RGB(255, 255, 255), gDarkMode ? 32 : 20)
                : c.primary;
            fillRoundRect(mem, ctx->saveBtnRc, dpiScale(10, dpi), saveBg);
            drawTextRect(mem, L"保存", ctx->saveBtnRc, RGB(255, 255, 255), ctx->fonts.bodyBold,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, oldBmp);
            DeleteObject(bmp);
            DeleteDC(mem);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (ctx) {
            int hid = ctx->hitTest(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
            if (hid != ctx->hoverId) {
                ctx->hoverId = hid;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hid != 0 ? IDC_HAND : IDC_ARROW));
            if (!ctx->trackingLeave) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                ctx->trackingLeave = true;
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (ctx) {
            ctx->trackingLeave = false;
            if (ctx->hoverId != 0) {
                ctx->hoverId = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (ctx) {
            int hid = ctx->hitTest(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
            if (hid != 0) triggerNodeDetailAction(hwnd, *ctx, hid);
        }
        return 0;
    case WM_COMMAND:
        // 忽略 EDIT 控件的所有 EN_* 通知，防止任何误关闭
        return 0;
    case WM_CLOSE:
        if (ctx) {
            ctx->result = NodeDetailAction::Cancel;
            ctx->done = true;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

void setDarkMode(bool dark) {
    gDarkMode = dark;
}

int showPopupSelect(
    HWND owner,
    const RECT& anchorScreenRect,
    int preferredWidthDip,
    const std::wstring& headerTitle,
    const std::vector<PopupSelectItem>& items,
    bool alignRight
) {
    if (items.empty()) return -1;
    // 防抖：若刚在同一触发区域失活关闭，避免再次点击反复弹开
    if (GetTickCount() - gLastPopupCloseTick < 220 && EqualRect(&anchorScreenRect, &gLastPopupAnchor)) {
        gLastPopupCloseTick = 0;
        return -1;
    }
    ensurePopupClass();

    UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    if (dpi == 0) dpi = 96;

    PopupCtx ctx;
    ctx.items = &items;
    ctx.headerTitle = headerTitle;
    ctx.colors = activeColors();
    ctx.fonts.ensure(dpi);
    ctx.dpi = dpi;
    ctx.headerH = headerTitle.empty() ? 0 : dpiScale(32, dpi);
    ctx.padY = dpiScale(6, dpi);

    int yCur = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        int ih = dpiScale(items[i].subtitle.empty() ? 40 : 50, dpi);
        ctx.itemTops.push_back(yCur);
        ctx.itemHeights.push_back(ih);
        yCur += ih;
    }
    ctx.totalContentH = yCur;

    int maxListH = dpiScale(350, dpi);
    int listViewH = std::min(ctx.totalContentH, maxListH);
    ctx.maxScroll = std::max(0, ctx.totalContentH - listViewH);

    // 若当前已有选中项，自动滚动到可见区域
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].selected) {
            ctx.ensureVisible(static_cast<int>(i), listViewH);
            break;
        }
    }

    RECT work = getWorkAreaForRect(anchorScreenRect);
    int popW = dpiScale(preferredWidthDip, dpi);
    int maxPopW = std::max(dpiScale(180, dpi), static_cast<int>(work.right - work.left - 16));
    popW = std::min(popW, maxPopW);
    int popH = ctx.headerH + ctx.padY * 2 + listViewH;

    int gap = dpiScale(4, dpi);
    int x = alignRight ? (anchorScreenRect.right - popW) : anchorScreenRect.left;
    int y = anchorScreenRect.bottom + gap;
    if (y + popH > work.bottom - 8) {
        int aboveY = anchorScreenRect.top - popH - gap;
        if (aboveY >= work.top + 8) {
            y = aboveY;
        } else {
            y = std::max(static_cast<int>(work.top + 8), static_cast<int>(work.bottom - popH - 8));
        }
    }
    x = std::clamp(x, static_cast<int>(work.left + 8), std::max(static_cast<int>(work.left + 8), static_cast<int>(work.right - popW - 8)));

    HWND popup = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        kPopupClass,
        L"",
        WS_POPUP | WS_CLIPCHILDREN,
        x, y, popW, popH,
        owner, nullptr, GetModuleHandleW(nullptr), nullptr
    );
    if (!popup) return -1;

    SetWindowLongPtrW(popup, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(PopupWndProc));
    SetWindowLongPtrW(popup, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&ctx));
    WinSys::applyTitleBarTheme(popup, gDarkMode);

    ShowWindow(popup, SW_SHOW);
    SetForegroundWindow(popup);
    SetFocus(popup);
    UpdateWindow(popup);

    // 轻量浮层消息循环：不禁用 owner，避免嵌套在模态窗口内时焦点混乱
    MSG msg{};
    while (!ctx.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    DestroyWindow(popup);
    gLastPopupCloseTick = GetTickCount();
    gLastPopupAnchor = anchorScreenRect;
    if (owner && IsWindow(owner)) {
        SetActiveWindow(owner);
        SetForegroundWindow(owner);
    }
    return ctx.selectedIdx;
}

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

namespace {

// ---------- 纯 GDI+ 蓝白卡片式「添加落地 SOCKS5」弹窗 ----------

struct AddSocks5Ctx {
    const std::vector<DetourCandidate>* candidates = nullptr;
    std::function<std::wstring(const std::string&)> formatChainPreview;
    std::string detourId;
    UiColors colors = UiColors::light();
    UiFonts fonts;
    UINT dpi = 96;
    HBRUSH editBrush = nullptr;

    HWND quickEdit = nullptr;
    HWND nameEdit = nullptr;
    HWND hostEdit = nullptr;
    HWND portEdit = nullptr;
    HWND userEdit = nullptr;
    HWND passEdit = nullptr;

    RECT pasteBtnRc{};
    RECT detourRowRc{};
    RECT cancelBtnRc{};
    RECT saveBtnRc{};

    RECT quickBoxRc{};
    RECT nameBoxRc{};
    RECT hostBoxRc{};
    RECT portBoxRc{};
    RECT userBoxRc{};
    RECT passBoxRc{};

    int hoverId = 0; // 1=paste 2=detour 3=cancel 4=save
    bool trackingLeave = false;
    bool updatingFields = false;
    bool pastedFeedback = false;
    std::wstring parseHint;
    bool parseError = false;
    bool done = false;
    bool accepted = false;
    ProxyNode outNode;

    std::wstring currentDetourLabel() const {
        if (detourId.empty() || !candidates) return L"无（直连）";
        for (const auto& c : *candidates) {
            if (c.id == detourId) return c.name;
        }
        return L"无（直连）";
    }

    int hitTest(int x, int y) const {
        POINT pt{x, y};
        if (PtInRect(&pasteBtnRc, pt)) return 1;
        if (PtInRect(&detourRowRc, pt)) return 2;
        if (PtInRect(&cancelBtnRc, pt)) return 3;
        if (PtInRect(&saveBtnRc, pt)) return 4;
        return 0;
    }

    void layoutRects(int w, int h) {
        int pad = dpiScale(16, dpi);
        int cw = w - pad * 2;
        int innerPad = dpiScale(14, dpi);
        int y = dpiScale(14, dpi);

        // 卡片 1：快捷粘贴自动识别
        int c1Y = y;
        pasteBtnRc = {pad + cw - dpiScale(116, dpi), c1Y + dpiScale(10, dpi),
                      pad + cw - innerPad, c1Y + dpiScale(34, dpi)};
        quickBoxRc = {pad + innerPad, c1Y + dpiScale(40, dpi),
                      pad + cw - innerPad, c1Y + dpiScale(74, dpi)};
        y += dpiScale(102, dpi) + dpiScale(12, dpi);

        // 卡片 2：SOCKS5 连接信息
        int c2Y = y;
        nameBoxRc = {pad + innerPad, c2Y + dpiScale(32, dpi),
                     pad + cw - innerPad, c2Y + dpiScale(64, dpi)};
        int colGap = dpiScale(10, dpi);
        int innerW = cw - innerPad * 2;
        int hostW = static_cast<int>(innerW * 0.68);
        hostBoxRc = {pad + innerPad, c2Y + dpiScale(94, dpi),
                     pad + innerPad + hostW, c2Y + dpiScale(126, dpi)};
        portBoxRc = {hostBoxRc.right + colGap, c2Y + dpiScale(94, dpi),
                     pad + cw - innerPad, c2Y + dpiScale(126, dpi)};
        int halfW = (innerW - colGap) / 2;
        userBoxRc = {pad + innerPad, c2Y + dpiScale(156, dpi),
                     pad + innerPad + halfW, c2Y + dpiScale(188, dpi)};
        passBoxRc = {userBoxRc.right + colGap, c2Y + dpiScale(156, dpi),
                     pad + cw - innerPad, c2Y + dpiScale(188, dpi)};
        y += dpiScale(204, dpi) + dpiScale(12, dpi);

        // 卡片 3：前置代理（链式转发）
        int c3Y = y;
        detourRowRc = {pad, c3Y, pad + cw, c3Y + dpiScale(52, dpi)};
        y += dpiScale(104, dpi) + dpiScale(16, dpi);

        // 底部按钮栏
        int btnH = dpiScale(38, dpi);
        int btnY = std::min(h - pad - btnH, y);
        saveBtnRc = {pad + cw - dpiScale(124, dpi), btnY, pad + cw, btnY + btnH};
        cancelBtnRc = {saveBtnRc.left - dpiScale(10, dpi) - dpiScale(84, dpi), btnY,
                       saveBtnRc.left - dpiScale(10, dpi), btnY + btnH};

        auto placeEdit = [&](HWND e, const RECT& box) {
            if (!e) return;
            int padX = dpiScale(8, dpi);
            int eh = dpiScale(20, dpi);
            int ey = box.top + ((box.bottom - box.top) - eh) / 2;
            SetWindowPos(e, nullptr, box.left + padX, ey,
                         std::max(30, static_cast<int>((box.right - box.left) - padX * 2)), eh,
                         SWP_NOZORDER);
        };
        placeEdit(quickEdit, quickBoxRc);
        placeEdit(nameEdit, nameBoxRc);
        placeEdit(hostEdit, hostBoxRc);
        placeEdit(portEdit, portBoxRc);
        placeEdit(userEdit, userBoxRc);
        placeEdit(passEdit, passBoxRc);
    }

    bool applyParsedText(const std::string& raw, bool silentIfEmpty) {
        std::string trimmed = trimAscii(raw);
        if (trimmed.empty()) {
            if (!silentIfEmpty) {
                parseHint = L"请输入或粘贴 IP:端口:用户名:密码";
                parseError = true;
            } else {
                parseHint.clear();
                parseError = false;
            }
            return false;
        }
        Socks5Parsed sp;
        if (!UriParser::parseSocks5Spec(trimmed, sp)) {
            parseHint = L"未识别格式，示例：1.2.3.4:1080:user:pass";
            parseError = true;
            return false;
        }
        updatingFields = true;
        SetWindowTextW(hostEdit, utf8ToWide(sp.host).c_str());
        SetWindowTextW(portEdit, std::to_wstring(sp.port).c_str());
        SetWindowTextW(userEdit, utf8ToWide(sp.username).c_str());
        SetWindowTextW(passEdit, utf8ToWide(sp.password).c_str());
        std::string curName = trimAscii(wideToUtf8(getControlText(nameEdit)));
        if (curName.empty()) {
            std::string suggested = sp.remark.empty()
                ? ("SOCKS5 · " + sp.host + ":" + std::to_string(sp.port))
                : sp.remark;
            SetWindowTextW(nameEdit, utf8ToWide(suggested).c_str());
        }
        updatingFields = false;
        parseHint = sp.username.empty()
            ? (L"已自动识别：" + utf8ToWide(sp.host) + L":" + std::to_wstring(sp.port) + L"（无鉴权）")
            : (L"已自动识别：" + utf8ToWide(sp.host) + L":" + std::to_wstring(sp.port) + L" · 含账号密码");
        parseError = false;
        return true;
    }
};

void openAddSocks5DetourPopup(HWND dlg, AddSocks5Ctx& ctx) {
    if (!ctx.candidates) return;
    std::vector<PopupSelectItem> items;
    PopupSelectItem noneItem;
    noneItem.title = L"无（直连连接）";
    noneItem.subtitle = L"直接连接 SOCKS5 服务器，创建后也可修改";
    noneItem.hasIcon = true;
    noneItem.icon = VecIcon::Globe;
    noneItem.iconColor = ctx.colors.textMuted;
    noneItem.selected = ctx.detourId.empty();
    items.push_back(std::move(noneItem));

    for (const auto& cand : *ctx.candidates) {
        PopupSelectItem item;
        item.title = cand.name;
        item.subtitle = cand.serverPort;
        item.badgeText = protocolShortLabel(cand.protocol);
        item.badgeColor = protocolBadgeColor(cand.protocol);
        item.selected = (!ctx.detourId.empty() && cand.id == ctx.detourId);
        items.push_back(std::move(item));
    }

    RECT anchorScreen = ctx.detourRowRc;
    MapWindowPoints(dlg, nullptr, reinterpret_cast<LPPOINT>(&anchorScreen), 2);
    int widthDip = MulDiv(ctx.detourRowRc.right - ctx.detourRowRc.left, 96, static_cast<int>(ctx.dpi));
    int picked = showPopupSelect(dlg, anchorScreen, std::max(340, widthDip), L"选择前置代理节点", items, false);
    if (picked == 0) {
        ctx.detourId.clear();
        InvalidateRect(dlg, nullptr, FALSE);
    } else if (picked > 0 && static_cast<size_t>(picked - 1) < ctx.candidates->size()) {
        ctx.detourId = (*ctx.candidates)[static_cast<size_t>(picked - 1)].id;
        InvalidateRect(dlg, nullptr, FALSE);
    }
}

void triggerAddSocks5Action(HWND dlg, AddSocks5Ctx& ctx, int hitId) {
    if (hitId == 1) {
        std::wstring clip = WinSys::readTextFromClipboard(dlg);
        std::string firstLine = trimAscii(wideToUtf8(clip));
        size_t nl = firstLine.find_first_of("\r\n");
        if (nl != std::string::npos) firstLine = trimAscii(firstLine.substr(0, nl));
        if (!firstLine.empty()) {
            ctx.updatingFields = true;
            SetWindowTextW(ctx.quickEdit, utf8ToWide(firstLine).c_str());
            ctx.updatingFields = false;
        }
        if (ctx.applyParsedText(firstLine, false)) {
            ctx.pastedFeedback = true;
            SetTimer(dlg, TIMER_S5_PASTE_RESET, 1800, nullptr);
        }
        InvalidateRect(dlg, nullptr, FALSE);
    } else if (hitId == 2) {
        openAddSocks5DetourPopup(dlg, ctx);
    } else if (hitId == 3) {
        ctx.accepted = false;
        ctx.done = true;
    } else if (hitId == 4) {
        std::string host = trimAscii(wideToUtf8(getControlText(ctx.hostEdit)));
        int port = std::atoi(trimAscii(wideToUtf8(getControlText(ctx.portEdit))).c_str());
        if (host.empty() || port < 1 || port > 65535) {
            std::string quick = trimAscii(wideToUtf8(getControlText(ctx.quickEdit)));
            if (!quick.empty() && ctx.applyParsedText(quick, false)) {
                host = trimAscii(wideToUtf8(getControlText(ctx.hostEdit)));
                port = std::atoi(trimAscii(wideToUtf8(getControlText(ctx.portEdit))).c_str());
            }
        }
        if (host.empty() || port < 1 || port > 65535) {
            ctx.parseHint = L"请填写有效的 IP/域名和端口（1 - 65535），或粘贴 IP:端口:用户名:密码";
            ctx.parseError = true;
            InvalidateRect(dlg, nullptr, FALSE);
            SetFocus(ctx.quickEdit);
            return;
        }
        std::string user = trimAscii(wideToUtf8(getControlText(ctx.userEdit)));
        std::string pass = wideToUtf8(getControlText(ctx.passEdit));
        std::string name = trimAscii(wideToUtf8(getControlText(ctx.nameEdit)));
        if (name.empty()) {
            name = "SOCKS5 · " + host + ":" + std::to_string(port);
        }

        std::string formattedHost = (host.find(':') != std::string::npos) ? ("[" + host + "]") : host;
        std::string canonical = formattedHost + ":" + std::to_string(port);
        if (!user.empty() || !pass.empty()) {
            canonical += ":" + user + ":" + pass;
        }

        JsonValue params = JsonValue::makeObject();
        params["username"] = user;
        params["password"] = pass;

        ctx.outNode = ProxyNode{};
        ctx.outNode.id = UriParser::nextNodeId();
        ctx.outNode.name = name;
        ctx.outNode.protocol = ProxyProtocol::Socks5;
        ctx.outNode.server = host;
        ctx.outNode.port = port;
        ctx.outNode.group = "本地节点";
        ctx.outNode.rawUri = canonical;
        ctx.outNode.params = std::move(params);
        ctx.outNode.detourNodeId = ctx.detourId;
        ctx.outNode.createdAt = nowIso8601();

        ctx.accepted = true;
        ctx.done = true;
    }
}

LRESULT CALLBACK AddSocks5WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<AddSocks5Ctx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
        if (ctx && ctx->editBrush) {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, ctx->colors.text);
            SetBkColor(hdc, ctx->colors.cardSub);
            return reinterpret_cast<LRESULT>(ctx->editBrush);
        }
        break;
    case WM_TIMER:
        if (ctx && wp == TIMER_S5_PASTE_RESET) {
            KillTimer(hwnd, TIMER_S5_PASTE_RESET);
            ctx->pastedFeedback = false;
            InvalidateRect(hwnd, &ctx->pasteBtnRc, FALSE);
        }
        return 0;
    case WM_COMMAND:
        if (ctx && !ctx->updatingFields && LOWORD(wp) == ID_S5_QUICK_EDIT && HIWORD(wp) == EN_CHANGE) {
            std::string raw = wideToUtf8(getControlText(ctx->quickEdit));
            ctx->applyParsedText(raw, true);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (ctx && w > 0 && h > 0) {
            ctx->layoutRects(w, h);
            const auto& c = ctx->colors;
            UINT dpi = ctx->dpi;
            int pad = dpiScale(16, dpi);
            int cw = w - pad * 2;
            int innerPad = dpiScale(14, dpi);
            int cardR = dpiScale(13, dpi);

            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(mem, bmp);

            HBRUSH bgBr = CreateSolidBrush(c.bg);
            FillRect(mem, &rc, bgBr);
            DeleteObject(bgBr);

            int y = dpiScale(14, dpi);

            // 卡片 1：快捷粘贴自动识别
            int c1H = dpiScale(102, dpi);
            fillRoundRect(mem, {pad, y, pad + cw, y + c1H}, cardR, c.card);
            drawTextRect(mem, L"快捷粘贴自动识别（IP:端口:用户名:密码）",
                         {pad + innerPad, y + dpiScale(10, dpi), ctx->pasteBtnRc.left - dpiScale(8, dpi), y + dpiScale(34, dpi)},
                         c.textMuted, ctx->fonts.section);

            COLORREF pasteBg = ctx->pastedFeedback
                ? blendColor(c.card, c.green, gDarkMode ? 65 : 32)
                : blendColor(c.card, c.primary, ctx->hoverId == 1 ? (gDarkMode ? 88 : 50) : (gDarkMode ? 65 : 28));
            fillRoundRect(mem, ctx->pasteBtnRc, dpiScale(7, dpi), pasteBg);
            drawTextRect(mem, ctx->pastedFeedback ? L"✓ 已识别" : L"从剪贴板识别", ctx->pasteBtnRc,
                         ctx->pastedFeedback ? c.green : c.primary,
                         ctx->fonts.smallFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            fillRoundRect(mem, ctx->quickBoxRc, dpiScale(8, dpi), c.cardSub, c.divider);
            std::wstring hint = ctx->parseHint.empty()
                ? L"支持直接粘贴 IP:端口:用户名:密码、无密码 IP:端口 或 socks5:// 链接"
                : ctx->parseHint;
            COLORREF hintCol = ctx->parseHint.empty() ? c.textMuted : (ctx->parseError ? c.red : c.green);
            drawTextRect(mem, hint,
                         {pad + innerPad, y + dpiScale(78, dpi), pad + cw - innerPad, y + dpiScale(96, dpi)},
                         hintCol, ctx->fonts.smallFont);
            y += c1H + dpiScale(12, dpi);

            // 卡片 2：连接信息
            int c2H = dpiScale(204, dpi);
            fillRoundRect(mem, {pad, y, pad + cw, y + c2H}, cardR, c.card);
            drawTextRect(mem, L"备注名称",
                         {ctx->nameBoxRc.left, y + dpiScale(10, dpi), ctx->nameBoxRc.right, y + dpiScale(28, dpi)},
                         c.textMuted, ctx->fonts.section);
            fillRoundRect(mem, ctx->nameBoxRc, dpiScale(8, dpi), c.cardSub, c.divider);

            drawTextRect(mem, L"服务器 IP / 域名",
                         {ctx->hostBoxRc.left, y + dpiScale(72, dpi), ctx->hostBoxRc.right, y + dpiScale(90, dpi)},
                         c.textMuted, ctx->fonts.section);
            fillRoundRect(mem, ctx->hostBoxRc, dpiScale(8, dpi), c.cardSub, c.divider);

            drawTextRect(mem, L"端口",
                         {ctx->portBoxRc.left, y + dpiScale(72, dpi), ctx->portBoxRc.right, y + dpiScale(90, dpi)},
                         c.textMuted, ctx->fonts.section);
            fillRoundRect(mem, ctx->portBoxRc, dpiScale(8, dpi), c.cardSub, c.divider);

            drawTextRect(mem, L"用户名（可选）",
                         {ctx->userBoxRc.left, y + dpiScale(134, dpi), ctx->userBoxRc.right, y + dpiScale(152, dpi)},
                         c.textMuted, ctx->fonts.section);
            fillRoundRect(mem, ctx->userBoxRc, dpiScale(8, dpi), c.cardSub, c.divider);

            drawTextRect(mem, L"密码（可选）",
                         {ctx->passBoxRc.left, y + dpiScale(134, dpi), ctx->passBoxRc.right, y + dpiScale(152, dpi)},
                         c.textMuted, ctx->fonts.section);
            fillRoundRect(mem, ctx->passBoxRc, dpiScale(8, dpi), c.cardSub, c.divider);
            y += c2H + dpiScale(12, dpi);

            // 卡片 3：前置代理（链式转发）
            int c3H = dpiScale(104, dpi);
            fillRoundRect(mem, {pad, y, pad + cw, y + c3H}, cardR, c.card);
            if (ctx->hoverId == 2) {
                RECT hoverRc{pad + dpiScale(4, dpi), y + dpiScale(4, dpi),
                             pad + cw - dpiScale(4, dpi), y + dpiScale(49, dpi)};
                fillRoundRect(mem, hoverRc, dpiScale(9, dpi),
                              gDarkMode ? RGB(34, 42, 56) : RGB(238, 245, 255));
            }
            int bsz = dpiScale(28, dpi);
            RECT cIcon{pad + innerPad, y + (dpiScale(52, dpi) - bsz) / 2,
                       pad + innerPad + bsz, y + (dpiScale(52, dpi) + bsz) / 2};
            drawIconBadge(mem, cIcon, c.purple, VecIcon::Chain);
            drawTextRect(mem, L"前置代理（链式转发）",
                         {cIcon.right + dpiScale(10, dpi), y, pad + cw / 2 + dpiScale(16, dpi), y + dpiScale(52, dpi)},
                         c.text, ctx->fonts.bodyBold);

            std::wstring detourLabel = ctx->currentDetourLabel();
            int pillH = dpiScale(30, dpi);
            int pillMaxW = std::min(dpiScale(220, dpi), cw / 2 - dpiScale(22, dpi));
            int estPillW = std::clamp(dpiScale(static_cast<int>(detourLabel.size()) * 13 + 38, dpi),
                                      dpiScale(118, dpi), pillMaxW);
            RECT pillRc{pad + cw - innerPad - estPillW, y + (dpiScale(52, dpi) - pillH) / 2,
                        pad + cw - innerPad, y + (dpiScale(52, dpi) + pillH) / 2};
            COLORREF pillBg = (ctx->hoverId == 2)
                ? blendColor(c.cardSub, c.primary, gDarkMode ? 45 : 22)
                : c.cardSub;
            COLORREF pillBorder = (ctx->hoverId == 2) ? c.primary : c.divider;
            fillRoundRect(mem, pillRc, dpiScale(8, dpi), pillBg, pillBorder);
            drawTextRect(mem, detourLabel,
                         {pillRc.left + dpiScale(10, dpi), pillRc.top, pillRc.right - dpiScale(26, dpi), pillRc.bottom},
                         ctx->detourId.empty() ? c.text : c.purple,
                         ctx->fonts.smallFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            drawVectorIcon(mem, {pillRc.right - dpiScale(21, dpi), pillRc.top + dpiScale(8, dpi),
                                 pillRc.right - dpiScale(7, dpi), pillRc.bottom - dpiScale(8, dpi)},
                           VecIcon::ChevronDown, ctx->detourId.empty() ? c.textMuted : c.purple, 1.9f);

            RECT previewRc{pad + innerPad, y + dpiScale(56, dpi),
                           pad + cw - innerPad, y + dpiScale(90, dpi)};
            fillRoundRect(mem, previewRc, dpiScale(8, dpi),
                          ctx->detourId.empty() ? c.cardSub : blendColor(c.card, c.purple, gDarkMode ? 52 : 24));
            drawVectorIcon(mem, {previewRc.left + dpiScale(10, dpi), previewRc.top + dpiScale(9, dpi),
                                 previewRc.left + dpiScale(26, dpi), previewRc.bottom - dpiScale(9, dpi)},
                           VecIcon::Route, ctx->detourId.empty() ? c.textMuted : c.purple, 1.7f);
            std::wstring previewTxt = ctx->detourId.empty()
                ? L"直连落地，创建后也可在节点详情中随时选择前置代理"
                : (ctx->formatChainPreview ? (L"链路预览：" + ctx->formatChainPreview(ctx->detourId))
                                           : (L"链路预览：本机 → " + detourLabel + L" → SOCKS5落地"));
            drawTextRect(mem, previewTxt,
                         {previewRc.left + dpiScale(32, dpi), previewRc.top,
                          previewRc.right - dpiScale(10, dpi), previewRc.bottom},
                         ctx->detourId.empty() ? c.textMuted : c.purple, ctx->fonts.smallFont);

            // 底部按钮栏
            COLORREF canBg = (ctx->hoverId == 3)
                ? blendColor(c.card, c.textMuted, gDarkMode ? 50 : 28)
                : c.card;
            fillRoundRect(mem, ctx->cancelBtnRc, dpiScale(10, dpi), canBg, c.divider);
            drawTextRect(mem, L"取消", ctx->cancelBtnRc, c.text, ctx->fonts.bodyBold,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            COLORREF saveBg = (ctx->hoverId == 4)
                ? blendColor(c.primary, RGB(255, 255, 255), gDarkMode ? 32 : 20)
                : c.primary;
            fillRoundRect(mem, ctx->saveBtnRc, dpiScale(10, dpi), saveBg);
            drawTextRect(mem, L"添加落地节点", ctx->saveBtnRc, RGB(255, 255, 255), ctx->fonts.bodyBold,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, oldBmp);
            DeleteObject(bmp);
            DeleteDC(mem);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (ctx) {
            int hid = ctx->hitTest(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
            if (hid != ctx->hoverId) {
                ctx->hoverId = hid;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, hid != 0 ? IDC_HAND : IDC_ARROW));
            if (!ctx->trackingLeave) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                ctx->trackingLeave = true;
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (ctx) {
            ctx->trackingLeave = false;
            if (ctx->hoverId != 0) {
                ctx->hoverId = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (ctx) {
            int hid = ctx->hitTest(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
            if (hid != 0) triggerAddSocks5Action(hwnd, *ctx, hid);
        }
        return 0;
    case WM_CLOSE:
        if (ctx) {
            ctx->accepted = false;
            ctx->done = true;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool showAddSocks5Node(
    HWND owner,
    const std::vector<DetourCandidate>& detourCandidates,
    const std::function<std::wstring(const std::string&)>& formatChainPreview,
    ProxyNode& outNode
) {
    ensureAddSocks5Class();
    UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    if (dpi == 0) dpi = 96;

    AddSocks5Ctx ctx;
    ctx.candidates = &detourCandidates;
    ctx.formatChainPreview = formatChainPreview;
    ctx.colors = activeColors();
    ctx.fonts.ensure(dpi);
    ctx.dpi = dpi;
    ctx.editBrush = CreateSolidBrush(ctx.colors.cardSub);

    int cw = dpiScale(520, dpi);
    int ch = dpiScale(504, dpi);
    RECT rc{0, 0, cw, ch};
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectExForDpi(&rc, style, FALSE, WS_EX_DLGMODALFRAME, dpi);
    int ww = rc.right - rc.left;
    int wh = rc.bottom - rc.top;

    RECT work = getWorkAreaForWindow(owner);
    int x = work.left + ((work.right - work.left) - ww) / 2;
    int y = work.top + ((work.bottom - work.top) - wh) / 2;
    RECT parentRc{};
    if (owner && GetWindowRect(owner, &parentRc)) {
        x = parentRc.left + ((parentRc.right - parentRc.left) - ww) / 2;
        y = parentRc.top + ((parentRc.bottom - parentRc.top) - wh) / 2;
    }
    x = std::clamp(x, static_cast<int>(work.left + 8), std::max(static_cast<int>(work.left + 8), static_cast<int>(work.right - ww - 8)));
    y = std::clamp(y, static_cast<int>(work.top + 8), std::max(static_cast<int>(work.top + 8), static_cast<int>(work.bottom - wh - 8)));

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kAddSocks5Class,
        L"添加落地 SOCKS5",
        style,
        x, y, ww, wh,
        owner, nullptr, GetModuleHandleW(nullptr), nullptr
    );
    SetWindowLongPtrW(dlg, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(AddSocks5WndProc));
    SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&ctx));
    WinSys::applyTitleBarTheme(dlg, gDarkMode);

    auto makeInnerEdit = [&](int id, const wchar_t* initial, const wchar_t* cue, HFONT f) -> HWND {
        HWND e = CreateWindowExW(
            0, L"EDIT", initial,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
            0, 0, 100, 22,
            dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr), nullptr
        );
        setFont(e, f);
        if (cue && *cue) {
            SendMessageW(e, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue));
        }
        return e;
    };

    ctx.quickEdit = makeInnerEdit(ID_S5_QUICK_EDIT, L"", L"粘贴 IP:端口:用户名:密码（自动解析填充）", ctx.fonts.mono);
    ctx.nameEdit = makeInnerEdit(ID_S5_NAME_EDIT, L"", L"可选，留空自动命名为 SOCKS5 · IP:端口", ctx.fonts.body);
    ctx.hostEdit = makeInnerEdit(ID_S5_HOST_EDIT, L"", L"例如 1.2.3.4 或域名", ctx.fonts.mono);
    ctx.portEdit = makeInnerEdit(ID_S5_PORT_EDIT, L"1080", L"1080", ctx.fonts.mono);
    ctx.userEdit = makeInnerEdit(ID_S5_USER_EDIT, L"", L"无鉴权可留空", ctx.fonts.mono);
    ctx.passEdit = makeInnerEdit(ID_S5_PASS_EDIT, L"", L"无鉴权可留空", ctx.fonts.mono);

    RECT clientRc{};
    GetClientRect(dlg, &clientRc);
    ctx.layoutRects(clientRc.right - clientRc.left, clientRc.bottom - clientRc.top);

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);
    SetFocus(ctx.quickEdit);

    MSG msg{};
    while (!ctx.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            ctx.accepted = false;
            ctx.done = true;
            break;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            triggerAddSocks5Action(dlg, ctx, 4);
            continue;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    KillTimer(dlg, TIMER_S5_PASTE_RESET);
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    DestroyWindow(dlg);
    if (ctx.editBrush) DeleteObject(ctx.editBrush);

    if (ctx.accepted) {
        outNode = std::move(ctx.outNode);
        return true;
    }
    return false;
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
    HWND dlg = createModalWindow(owner, title, 620, 480, &ctx);
    HFONT uiFont = makeUiFont(owner);
    HFONT monoFont = makeUiFont(owner, 11, true);

    std::wstring crlf = toCrlf(text);
    HWND edit = makeEdit(dlg, monoFont, crlf, 12, 12, 596, 416, dpi,
                         ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_READONLY | WS_VSCROLL | WS_HSCROLL);
    makeButton(dlg, uiFont, L"复制全部", ID_COPY, 428, 438, 86, 30, dpi);
    makeButton(dlg, uiFont, L"关闭", ID_CANCEL, 522, 438, 86, 30, dpi, BS_DEFPUSHBUTTON);

    ctx.onCommand = [&](int id) {
        if (id == ID_COPY) {
            WinSys::copyTextToClipboard(dlg, text);
            MessageBoxW(dlg, L"已复制到剪贴板", L"MHBOX", MB_ICONINFORMATION);
        } else if (id == ID_CANCEL || id == ID_OK) {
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
    const std::vector<DetourCandidate>& detourCandidates,
    const std::function<std::wstring(const std::string&)>& formatChainPreview,
    std::string& inOutName,
    std::string& inOutDetourId
) {
    ensureNodeDetailClass();
    UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    if (dpi == 0) dpi = 96;

    NodeDetailCtx ctx;
    ctx.node = &node;
    ctx.candidates = &detourCandidates;
    ctx.formatChainPreview = formatChainPreview;
    ctx.detourId = inOutDetourId;
    ctx.colors = activeColors();
    ctx.fonts.ensure(dpi);
    ctx.dpi = dpi;
    ctx.outName = inOutName;
    ctx.bgBrush = CreateSolidBrush(ctx.colors.bg);
    ctx.editBrush = CreateSolidBrush(ctx.colors.cardSub);

    int cw = dpiScale(520, dpi);
    int ch = dpiScale(500, dpi);
    RECT rc{0, 0, cw, ch};
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectExForDpi(&rc, style, FALSE, WS_EX_DLGMODALFRAME, dpi);
    int ww = rc.right - rc.left;
    int wh = rc.bottom - rc.top;

    RECT work = getWorkAreaForWindow(owner);
    int x = work.left + ((work.right - work.left) - ww) / 2;
    int y = work.top + ((work.bottom - work.top) - wh) / 2;
    RECT parentRc{};
    if (owner && GetWindowRect(owner, &parentRc)) {
        x = parentRc.left + ((parentRc.right - parentRc.left) - ww) / 2;
        y = parentRc.top + ((parentRc.bottom - parentRc.top) - wh) / 2;
    }
    x = std::clamp(x, static_cast<int>(work.left + 8), std::max(static_cast<int>(work.left + 8), static_cast<int>(work.right - ww - 8)));
    y = std::clamp(y, static_cast<int>(work.top + 8), std::max(static_cast<int>(work.top + 8), static_cast<int>(work.bottom - wh - 8)));

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kNodeDetailClass,
        L"节点详情与链式代理",
        style,
        x, y, ww, wh,
        owner, nullptr, GetModuleHandleW(nullptr), nullptr
    );
    SetWindowLongPtrW(dlg, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(NodeDetailWndProc));
    SetWindowLongPtrW(dlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&ctx));
    WinSys::applyTitleBarTheme(dlg, gDarkMode);

    // 备注名称无边框内嵌 EDIT
    ctx.nameEdit = CreateWindowExW(
        0, L"EDIT", utf8ToWide(inOutName).c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 100, 22,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_ND_NAME_EDIT)),
        GetModuleHandleW(nullptr), nullptr
    );
    setFont(ctx.nameEdit, ctx.fonts.body);

    // 原始链接只读多行无边框 EDIT
    std::wstring uriText = node.rawUri.empty()
        ? L"（手动创建节点，无原始分享链接）"
        : toCrlf(utf8ToWide(node.rawUri));
    ctx.uriEdit = CreateWindowExW(
        0, L"EDIT", uriText.c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
        0, 0, 100, 60,
        dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_ND_URI_EDIT)),
        GetModuleHandleW(nullptr), nullptr
    );
    setFont(ctx.uriEdit, ctx.fonts.mono);

    RECT clientRc{};
    GetClientRect(dlg, &clientRc);
    ctx.layoutRects(clientRc.right - clientRc.left, clientRc.bottom - clientRc.top);

    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);
    SetFocus(ctx.nameEdit);
    SendMessageW(ctx.nameEdit, EM_SETSEL, -1, -1);

    MSG msg{};
    while (!ctx.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            ctx.result = NodeDetailAction::Cancel;
            ctx.done = true;
            break;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
            HWND focus = GetFocus();
            if (focus != ctx.uriEdit) {
                triggerNodeDetailAction(dlg, ctx, 5);
                continue;
            }
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    KillTimer(dlg, TIMER_COPY_RESET);
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    DestroyWindow(dlg);
    if (ctx.bgBrush) DeleteObject(ctx.bgBrush);
    if (ctx.editBrush) DeleteObject(ctx.editBrush);

    if (ctx.result == NodeDetailAction::Save) {
        inOutName = ctx.outName;
        inOutDetourId = ctx.detourId;
    }
    return ctx.result;
}

} // namespace UiDialogs
} // namespace mhbox
