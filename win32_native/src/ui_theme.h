#pragma once

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace mhbox {

struct UiColors {
    COLORREF bg;
    COLORREF card;
    COLORREF cardSub;
    COLORREF navBg;
    COLORREF divider;
    COLORREF text;
    COLORREF textMuted;
    COLORREF primary;
    COLORREF green;
    COLORREF purple;
    COLORREF orange;
    COLORREF red;
    COLORREF redBg;
    COLORREF redBorder;
    COLORREF termBg;
    COLORREF termText;
    COLORREF switchOff;

    static UiColors light() {
        return {
            RGB(242, 242, 247), // bg
            RGB(255, 255, 255), // card
            RGB(242, 242, 247), // cardSub
            RGB(249, 249, 251), // navBg
            RGB(229, 229, 234), // divider
            RGB(28, 28, 30),    // text
            RGB(110, 110, 115), // textMuted
            RGB(0, 122, 255),   // primary
            RGB(52, 199, 89),   // green
            RGB(88, 86, 214),   // purple
            RGB(255, 149, 0),   // orange
            RGB(255, 59, 48),   // red
            RGB(255, 234, 232), // redBg
            RGB(255, 179, 173), // redBorder
            RGB(20, 20, 22),    // termBg
            RGB(229, 229, 234), // termText
            RGB(209, 209, 214), // switchOff
        };
    }

    static UiColors dark() {
        return {
            RGB(0, 0, 0),       // bg
            RGB(28, 28, 30),    // card
            RGB(44, 44, 46),    // cardSub
            RGB(18, 18, 20),    // navBg
            RGB(44, 44, 46),    // divider
            RGB(245, 245, 247), // text
            RGB(142, 142, 147), // textMuted
            RGB(10, 132, 255),  // primary
            RGB(48, 209, 88),   // green
            RGB(94, 92, 230),   // purple
            RGB(255, 159, 10),  // orange
            RGB(255, 69, 58),   // red
            RGB(58, 24, 22),    // redBg
            RGB(120, 44, 40),   // redBorder
            RGB(16, 16, 18),    // termBg
            RGB(229, 229, 234), // termText
            RGB(72, 72, 74),    // switchOff
        };
    }
};

inline int dpiScale(int px, UINT dpi) {
    return MulDiv(px, static_cast<int>(dpi), 96);
}

inline COLORREF blendColor(COLORREF base, COLORREF tint, int alpha255) {
    int r = (GetRValue(base) * (255 - alpha255) + GetRValue(tint) * alpha255) / 255;
    int g = (GetGValue(base) * (255 - alpha255) + GetGValue(tint) * alpha255) / 255;
    int b = (GetBValue(base) * (255 - alpha255) + GetBValue(tint) * alpha255) / 255;
    return RGB(r, g, b);
}

inline void fillRoundRect(HDC hdc, const RECT& r, int radius, COLORREF fill, COLORREF border = CLR_INVALID) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = (border == CLR_INVALID)
        ? CreatePen(PS_NULL, 0, fill)
        : CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

inline void fillCircle(HDC hdc, int cx, int cy, int rad, COLORREF color) {
    HBRUSH br = CreateSolidBrush(color);
    HPEN pen = CreatePen(PS_NULL, 0, color);
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    Ellipse(hdc, cx - rad, cy - rad, cx + rad, cy + rad);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

inline void drawIosSwitch(HDC hdc, const RECT& r, bool on, COLORREF activeColor, COLORREF offColor) {
    int h = r.bottom - r.top;
    int rad = h / 2;
    fillRoundRect(hdc, r, rad, on ? activeColor : offColor);
    int pad = (h > 20) ? 3 : 2;
    int knobDia = h - pad * 2;
    int kx = on ? (r.right - pad - knobDia / 2) : (r.left + pad + knobDia / 2);
    int ky = (r.top + r.bottom) / 2;
    fillCircle(hdc, kx, ky, knobDia / 2, RGB(255, 255, 255));
}

inline void drawTextRect(
    HDC hdc,
    const std::wstring& text,
    const RECT& r,
    COLORREF color,
    HFONT font,
    UINT format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS
) {
    HGDIOBJ oldFont = SelectObject(hdc, font);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);
    RECT copy = r;
    DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &copy, format);
    SelectObject(hdc, oldFont);
}

inline void drawHLine(HDC hdc, int x1, int x2, int y, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    MoveToEx(hdc, x1, y, nullptr);
    LineTo(hdc, x2, y);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
}

struct UiFonts {
    HFONT title = nullptr;
    HFONT section = nullptr;
    HFONT body = nullptr;
    HFONT bodyBold = nullptr;
    HFONT smallFont = nullptr;
    HFONT badge = nullptr;
    HFONT mono = nullptr;
    HFONT statNum = nullptr;
    HFONT nav = nullptr;
    UINT dpi = 0;

    void release() {
        auto del = [](HFONT& f) {
            if (f) {
                DeleteObject(f);
                f = nullptr;
            }
        };
        del(title);
        del(section);
        del(body);
        del(bodyBold);
        del(smallFont);
        del(badge);
        del(mono);
        del(statNum);
        del(nav);
        dpi = 0;
    }

    static HFONT makeFont(int ptPx, UINT curDpi, int weight, const wchar_t* face) {
        int h = -dpiScale(ptPx, curDpi);
        return CreateFontW(h, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    }

    void ensure(UINT newDpi) {
        if (dpi == newDpi && body != nullptr) return;
        release();
        dpi = newDpi;
        const wchar_t* uiFace = L"Microsoft YaHei UI";
        title = makeFont(20, dpi, FW_BOLD, uiFace);
        section = makeFont(12, dpi, FW_SEMIBOLD, uiFace);
        body = makeFont(14, dpi, FW_NORMAL, uiFace);
        bodyBold = makeFont(14, dpi, FW_SEMIBOLD, uiFace);
        smallFont = makeFont(12, dpi, FW_NORMAL, uiFace);
        badge = makeFont(9, dpi, FW_BOLD, L"Segoe UI");
        mono = makeFont(11, dpi, FW_NORMAL, L"Consolas");
        statNum = makeFont(16, dpi, FW_BOLD, L"Segoe UI");
        nav = makeFont(11, dpi, FW_SEMIBOLD, uiFace);
    }

    ~UiFonts() { release(); }
};

} // namespace mhbox
