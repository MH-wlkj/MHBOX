#pragma once

#include <windows.h>
#include <objidl.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace Gdiplus {
using std::max;
using std::min;
}
#include <gdiplus.h>

namespace mhbox {

struct UiColors {
    COLORREF bg;
    COLORREF card;
    COLORREF cardSub;
    COLORREF topNavBg;
    COLORREF navBg;
    COLORREF divider;
    COLORREF text;
    COLORREF textMuted;
    COLORREF primary;
    COLORREF primarySoft;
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
            RGB(242, 242, 247), // bg (iOS grouped bg)
            RGB(255, 255, 255), // card (pure white)
            RGB(242, 244, 248), // cardSub
            RGB(255, 255, 255), // topNavBg (pure white)
            RGB(255, 255, 255), // navBg (pure white)
            RGB(229, 229, 234), // divider
            RGB(20, 22, 28),    // text
            RGB(134, 138, 148), // textMuted
            RGB(0, 122, 255),   // primary (Shadowrocket blue)
            RGB(232, 242, 255), // primarySoft
            RGB(52, 199, 89),   // green
            RGB(88, 86, 214),   // purple
            RGB(255, 149, 0),   // orange
            RGB(255, 59, 48),   // red
            RGB(255, 238, 236), // redBg
            RGB(255, 192, 187), // redBorder
            RGB(20, 22, 28),    // termBg
            RGB(230, 233, 240), // termText
            RGB(216, 218, 224), // switchOff
        };
    }

    static UiColors dark() {
        return {
            RGB(0, 0, 0),       // bg
            RGB(28, 28, 30),    // card
            RGB(44, 44, 46),    // cardSub
            RGB(22, 22, 24),    // topNavBg
            RGB(22, 22, 24),    // navBg
            RGB(48, 48, 52),    // divider
            RGB(245, 245, 247), // text
            RGB(142, 142, 147), // textMuted
            RGB(10, 132, 255),  // primary
            RGB(20, 48, 82),    // primarySoft
            RGB(48, 209, 88),   // green
            RGB(100, 96, 240),  // purple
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

enum class VecIcon {
    Rocket,
    Route,
    Shield,
    Speed,
    Search,
    Clipboard,
    PlusCircle,
    Code,
    Refresh,
    Trash,
    Copy,
    Close,
    Info,
    Chain,
    Sort,
    ChevronRight,
    ChevronDown,
    Check,
    Globe,
    Home,
    Doc,
    Chart,
    Gear,
    Update,
    Terminal,
    Port,
    Bolt,
    Palette,
    Laptop,
    ArrowDown,
    ArrowUp,
    CloudDown,
    CloudUp,
    Warning,
};

inline int dpiScale(int px, UINT dpi) {
    return MulDiv(px, static_cast<int>(dpi), 96);
}

inline Gdiplus::Color toGdip(COLORREF c, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
}

inline COLORREF blendColor(COLORREF base, COLORREF tint, int alpha255) {
    int r = (GetRValue(base) * (255 - alpha255) + GetRValue(tint) * alpha255) / 255;
    int g = (GetGValue(base) * (255 - alpha255) + GetGValue(tint) * alpha255) / 255;
    int b = (GetBValue(base) * (255 - alpha255) + GetBValue(tint) * alpha255) / 255;
    return RGB(r, g, b);
}

inline void addRoundRectPath(Gdiplus::GraphicsPath& path, Gdiplus::REAL x, Gdiplus::REAL y,
                             Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL rad) {
    if (rad <= 0.1f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    Gdiplus::REAL maxR = std::min(w, h) * 0.5f;
    if (rad > maxR) rad = maxR;
    Gdiplus::REAL d = rad * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

inline void fillRoundRect(HDC hdc, const RECT& r, int radius, COLORREF fill, COLORREF border = CLR_INVALID) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    Gdiplus::REAL x = static_cast<Gdiplus::REAL>(r.left);
    Gdiplus::REAL y = static_cast<Gdiplus::REAL>(r.top);
    Gdiplus::REAL w = static_cast<Gdiplus::REAL>(r.right - r.left);
    Gdiplus::REAL h = static_cast<Gdiplus::REAL>(r.bottom - r.top);
    if (w <= 0 || h <= 0) return;

    Gdiplus::GraphicsPath path;
    addRoundRectPath(path, x, y, w, h, static_cast<Gdiplus::REAL>(radius));
    Gdiplus::SolidBrush br(toGdip(fill));
    g.FillPath(&br, &path);
    if (border != CLR_INVALID) {
        Gdiplus::Pen pen(toGdip(border), 1.0f);
        g.DrawPath(&pen, &path);
    }
}

inline void fillCircle(HDC hdc, int cx, int cy, int rad, COLORREF color) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::SolidBrush br(toGdip(color));
    g.FillEllipse(&br, cx - rad, cy - rad, rad * 2, rad * 2);
}

inline void drawIosSwitch(HDC hdc, const RECT& r, bool on, COLORREF activeColor, COLORREF offColor) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::REAL x = static_cast<Gdiplus::REAL>(r.left);
    Gdiplus::REAL y = static_cast<Gdiplus::REAL>(r.top);
    Gdiplus::REAL w = static_cast<Gdiplus::REAL>(r.right - r.left);
    Gdiplus::REAL h = static_cast<Gdiplus::REAL>(r.bottom - r.top);
    if (w <= 0 || h <= 0) return;

    Gdiplus::GraphicsPath track;
    addRoundRectPath(track, x, y, w, h, h * 0.5f);
    Gdiplus::SolidBrush trackBr(toGdip(on ? activeColor : offColor));
    g.FillPath(&trackBr, &track);

    Gdiplus::REAL pad = h > 20.0f ? 2.5f : 2.0f;
    Gdiplus::REAL kd = h - pad * 2.0f;
    Gdiplus::REAL kx = on ? (x + w - pad - kd) : (x + pad);
    Gdiplus::REAL ky = y + pad;

    // 细微投影提升 iOS 开关立体质感
    Gdiplus::SolidBrush shadowBr(Gdiplus::Color(40, 0, 0, 0));
    g.FillEllipse(&shadowBr, kx, ky + 1.2f, kd, kd);

    Gdiplus::SolidBrush knobBr(Gdiplus::Color(255, 255, 255, 255));
    g.FillEllipse(&knobBr, kx, ky, kd, kd);
}

inline void drawVectorIcon(HDC hdc, const RECT& r, VecIcon icon, COLORREF color, float stroke = 1.65f) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

    Gdiplus::REAL left = static_cast<Gdiplus::REAL>(r.left);
    Gdiplus::REAL top = static_cast<Gdiplus::REAL>(r.top);
    Gdiplus::REAL size = static_cast<Gdiplus::REAL>(std::min(r.right - r.left, r.bottom - r.top));
    Gdiplus::REAL cx = left + (r.right - r.left) * 0.5f;
    Gdiplus::REAL cy = top + (r.bottom - r.top) * 0.5f;
    Gdiplus::REAL u = size / 24.0f;
    auto px = [&](float vx) { return cx + (vx - 12.0f) * u; };
    auto py = [&](float vy) { return cy + (vy - 12.0f) * u; };

    Gdiplus::Pen pen(toGdip(color), std::max(1.1f, stroke * u * 1.15f));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::SolidBrush br(toGdip(color));

    switch (icon) {
    case VecIcon::Rocket: {
        // 简约纸飞机/火箭图标（Shadowrocket 风格）
        Gdiplus::PointF body[4] = {
            {px(20.5f), py(3.5f)},
            {px(13.5f), py(20.5f)},
            {px(10.5f), py(13.5f)},
            {px(3.5f), py(10.5f)},
        };
        g.FillPolygon(&br, body, 4);
        break;
    }
    case VecIcon::Route: {
        g.DrawLine(&pen, px(6), py(19), px(6), py(5));
        g.DrawEllipse(&pen, px(4), py(17), 4 * u, 4 * u);
        g.DrawBezier(&pen, px(6), py(12), px(6), py(8), px(18), py(11), px(18), py(6));
        g.DrawEllipse(&pen, px(16), py(4), 4 * u, 4 * u);
        break;
    }
    case VecIcon::Shield: {
        Gdiplus::PointF pts[5] = {
            {px(12), py(3.5f)}, {px(19), py(6.5f)}, {px(18), py(14)}, {px(12), py(20.5f)}, {px(6), py(14)}
        };
        g.DrawPolygon(&pen, pts, 5);
        g.DrawLine(&pen, px(12), py(3.5f), px(12), py(20.5f));
        break;
    }
    case VecIcon::Speed: {
        g.DrawArc(&pen, px(3.5f), py(4.5f), 17 * u, 17 * u, 140.0f, 260.0f);
        g.DrawLine(&pen, px(12), py(13), px(16.8f), py(8.2f));
        g.FillEllipse(&br, px(10.6f), py(11.6f), 2.8f * u, 2.8f * u);
        break;
    }
    case VecIcon::Search: {
        g.DrawEllipse(&pen, px(4), py(4), 12 * u, 12 * u);
        g.DrawLine(&pen, px(14.5f), py(14.5f), px(20), py(20));
        break;
    }
    case VecIcon::Clipboard: {
        Gdiplus::GraphicsPath p;
        addRoundRectPath(p, px(5.5f), py(5.5f), 13 * u, 15 * u, 2.2f * u);
        g.DrawPath(&pen, &p);
        Gdiplus::GraphicsPath clip;
        addRoundRectPath(clip, px(8.8f), py(3.3f), 6.4f * u, 3.8f * u, 1.4f * u);
        g.FillPath(&br, &clip);
        g.DrawLine(&pen, px(8.5f), py(11.5f), px(15.5f), py(11.5f));
        g.DrawLine(&pen, px(8.5f), py(15.5f), px(13.5f), py(15.5f));
        break;
    }
    case VecIcon::PlusCircle: {
        g.DrawEllipse(&pen, px(3.5f), py(3.5f), 17 * u, 17 * u);
        g.DrawLine(&pen, px(12), py(7.8f), px(12), py(16.2f));
        g.DrawLine(&pen, px(7.8f), py(12), px(16.2f), py(12));
        break;
    }
    case VecIcon::Code: {
        g.DrawLine(&pen, px(9.5f), py(6.5f), px(4.5f), py(12));
        g.DrawLine(&pen, px(4.5f), py(12), px(9.5f), py(17.5f));
        g.DrawLine(&pen, px(14.5f), py(6.5f), px(19.5f), py(12));
        g.DrawLine(&pen, px(19.5f), py(12), px(14.5f), py(17.5f));
        break;
    }
    case VecIcon::Refresh: {
        g.DrawArc(&pen, px(4.5f), py(4.5f), 15 * u, 15 * u, -40.0f, 290.0f);
        g.DrawLine(&pen, px(17.5f), py(3.8f), px(18.0f), py(8.3f));
        g.DrawLine(&pen, px(13.5f), py(8.3f), px(18.0f), py(8.3f));
        break;
    }
    case VecIcon::Trash: {
        g.DrawLine(&pen, px(4.5f), py(7), px(19.5f), py(7));
        g.DrawLine(&pen, px(9), py(4.2f), px(15), py(4.2f));
        Gdiplus::GraphicsPath p;
        addRoundRectPath(p, px(6.5f), py(7), 11 * u, 12.5f * u, 1.8f * u);
        g.DrawPath(&pen, &p);
        g.DrawLine(&pen, px(10), py(10.5f), px(10), py(16));
        g.DrawLine(&pen, px(14), py(10.5f), px(14), py(16));
        break;
    }
    case VecIcon::Copy: {
        Gdiplus::GraphicsPath p1;
        addRoundRectPath(p1, px(8.5f), py(8.5f), 11 * u, 11 * u, 2 * u);
        g.DrawPath(&pen, &p1);
        g.DrawLine(&pen, px(15.5f), py(8.5f), px(15.5f), py(5.5f));
        g.DrawLine(&pen, px(15.5f), py(5.5f), px(5.5f), py(5.5f));
        g.DrawLine(&pen, px(5.5f), py(5.5f), px(5.5f), py(15.5f));
        g.DrawLine(&pen, px(5.5f), py(15.5f), px(8.5f), py(15.5f));
        break;
    }
    case VecIcon::Close: {
        g.DrawLine(&pen, px(6.5f), py(6.5f), px(17.5f), py(17.5f));
        g.DrawLine(&pen, px(17.5f), py(6.5f), px(6.5f), py(17.5f));
        break;
    }
    case VecIcon::Info: {
        g.DrawEllipse(&pen, px(3.5f), py(3.5f), 17 * u, 17 * u);
        g.FillEllipse(&br, px(10.8f), py(7.0f), 2.4f * u, 2.4f * u);
        g.DrawLine(&pen, px(12), py(11.4f), px(12), py(16.6f));
        break;
    }
    case VecIcon::Chain: {
        Gdiplus::GraphicsPath p1, p2;
        addRoundRectPath(p1, px(3.2f), py(8.5f), 9.5f * u, 7 * u, 3.5f * u);
        addRoundRectPath(p2, px(11.3f), py(8.5f), 9.5f * u, 7 * u, 3.5f * u);
        g.DrawPath(&pen, &p1);
        g.DrawPath(&pen, &p2);
        break;
    }
    case VecIcon::Sort: {
        g.DrawLine(&pen, px(8), py(19), px(8), py(5));
        g.DrawLine(&pen, px(4.8f), py(8.2f), px(8), py(5));
        g.DrawLine(&pen, px(11.2f), py(8.2f), px(8), py(5));
        g.DrawLine(&pen, px(16), py(5), px(16), py(19));
        g.DrawLine(&pen, px(12.8f), py(15.8f), px(16), py(19));
        g.DrawLine(&pen, px(19.2f), py(15.8f), px(16), py(19));
        break;
    }
    case VecIcon::ChevronRight: {
        g.DrawLine(&pen, px(9), py(6.5f), px(15), py(12));
        g.DrawLine(&pen, px(15), py(12), px(9), py(17.5f));
        break;
    }
    case VecIcon::ChevronDown: {
        g.DrawLine(&pen, px(6.5f), py(9.2f), px(12), py(14.8f));
        g.DrawLine(&pen, px(12), py(14.8f), px(17.5f), py(9.2f));
        break;
    }
    case VecIcon::Check: {
        g.DrawLine(&pen, px(5.2f), py(12.4f), px(10.0f), py(17.2f));
        g.DrawLine(&pen, px(10.0f), py(17.2f), px(19.0f), py(7.6f));
        break;
    }
    case VecIcon::Globe: {
        g.DrawEllipse(&pen, px(3.5f), py(3.5f), 17 * u, 17 * u);
        g.DrawEllipse(&pen, px(7.8f), py(3.5f), 8.4f * u, 17 * u);
        g.DrawLine(&pen, px(3.8f), py(12), px(20.2f), py(12));
        break;
    }
    case VecIcon::Home: {
        Gdiplus::PointF roof[3] = {{px(4), py(11.2f)}, {px(12), py(4)}, {px(20), py(11.2f)}};
        g.DrawLines(&pen, roof, 3);
        g.DrawLine(&pen, px(6.5f), py(10.5f), px(6.5f), py(19.5f));
        g.DrawLine(&pen, px(17.5f), py(10.5f), px(17.5f), py(19.5f));
        g.DrawLine(&pen, px(6.5f), py(19.5f), px(17.5f), py(19.5f));
        break;
    }
    case VecIcon::Doc: {
        Gdiplus::GraphicsPath p;
        addRoundRectPath(p, px(5), py(3.5f), 14 * u, 17 * u, 2 * u);
        g.DrawPath(&pen, &p);
        g.DrawLine(&pen, px(8.5f), py(9), px(15.5f), py(9));
        g.DrawLine(&pen, px(8.5f), py(13), px(15.5f), py(13));
        g.DrawLine(&pen, px(8.5f), py(17), px(12.5f), py(17));
        break;
    }
    case VecIcon::Chart: {
        Gdiplus::GraphicsPath b1, b2, b3;
        addRoundRectPath(b1, px(4.5f), py(12.5f), 3.6f * u, 7 * u, 1 * u);
        addRoundRectPath(b2, px(10.2f), py(5.5f), 3.6f * u, 14 * u, 1 * u);
        addRoundRectPath(b3, px(15.9f), py(9.5f), 3.6f * u, 10 * u, 1 * u);
        g.FillPath(&br, &b1);
        g.FillPath(&br, &b2);
        g.FillPath(&br, &b3);
        break;
    }
    case VecIcon::Gear: {
        g.DrawEllipse(&pen, px(8.2f), py(8.2f), 7.6f * u, 7.6f * u);
        g.DrawEllipse(&pen, px(4.8f), py(4.8f), 14.4f * u, 14.4f * u);
        for (int i = 0; i < 8; ++i) {
            double ang = i * 3.14159265 / 4.0;
            float x1 = static_cast<float>(12.0 + std::cos(ang) * 7.2);
            float y1 = static_cast<float>(12.0 + std::sin(ang) * 7.2);
            float x2 = static_cast<float>(12.0 + std::cos(ang) * 9.8);
            float y2 = static_cast<float>(12.0 + std::sin(ang) * 9.8);
            g.DrawLine(&pen, px(x1), py(y1), px(x2), py(y2));
        }
        break;
    }
    case VecIcon::Update: {
        g.DrawEllipse(&pen, px(3.5f), py(3.5f), 17 * u, 17 * u);
        g.DrawLine(&pen, px(12), py(16.2f), px(12), py(7.8f));
        g.DrawLine(&pen, px(8.3f), py(11.4f), px(12), py(7.8f));
        g.DrawLine(&pen, px(15.7f), py(11.4f), px(12), py(7.8f));
        break;
    }
    case VecIcon::Terminal: {
        g.DrawLine(&pen, px(5.5f), py(8), px(10), py(12));
        g.DrawLine(&pen, px(10), py(12), px(5.5f), py(16));
        g.DrawLine(&pen, px(12), py(16), px(18.5f), py(16));
        break;
    }
    case VecIcon::Port: {
        Gdiplus::GraphicsPath p;
        addRoundRectPath(p, px(4), py(5.5f), 16 * u, 13 * u, 2.5f * u);
        g.DrawPath(&pen, &p);
        g.FillEllipse(&br, px(7.5f), py(10.8f), 2.4f * u, 2.4f * u);
        g.FillEllipse(&br, px(14.1f), py(10.8f), 2.4f * u, 2.4f * u);
        break;
    }
    case VecIcon::Bolt: {
        Gdiplus::PointF pts[6] = {
            {px(13), py(3.5f)}, {px(6), py(13)}, {px(11.5f), py(13)},
            {px(11), py(20.5f)}, {px(18), py(11)}, {px(12.5f), py(11)}
        };
        g.FillPolygon(&br, pts, 6);
        break;
    }
    case VecIcon::Palette: {
        g.DrawEllipse(&pen, px(4), py(4), 16 * u, 16 * u);
        g.FillEllipse(&br, px(8.2f), py(8.5f), 2.2f * u, 2.2f * u);
        g.FillEllipse(&br, px(13.5f), py(8.5f), 2.2f * u, 2.2f * u);
        g.FillEllipse(&br, px(9.5f), py(13.5f), 2.2f * u, 2.2f * u);
        break;
    }
    case VecIcon::Laptop: {
        Gdiplus::GraphicsPath p;
        addRoundRectPath(p, px(5), py(5.5f), 14 * u, 10 * u, 1.5f * u);
        g.DrawPath(&pen, &p);
        g.DrawLine(&pen, px(3), py(18), px(21), py(18));
        break;
    }
    case VecIcon::ArrowDown: {
        g.DrawLine(&pen, px(12), py(5), px(12), py(19));
        g.DrawLine(&pen, px(7), py(14), px(12), py(19));
        g.DrawLine(&pen, px(17), py(14), px(12), py(19));
        break;
    }
    case VecIcon::ArrowUp: {
        g.DrawLine(&pen, px(12), py(19), px(12), py(5));
        g.DrawLine(&pen, px(7), py(10), px(12), py(5));
        g.DrawLine(&pen, px(17), py(10), px(12), py(5));
        break;
    }
    case VecIcon::CloudDown: {
        g.DrawArc(&pen, px(4), py(8.5f), 8 * u, 8 * u, 90.0f, 180.0f);
        g.DrawArc(&pen, px(8), py(5.5f), 8.5f * u, 8.5f * u, 180.0f, 180.0f);
        g.DrawArc(&pen, px(13), py(9.5f), 7 * u, 7 * u, -90.0f, 180.0f);
        g.DrawLine(&pen, px(8), py(16.5f), px(16.5f), py(16.5f));
        break;
    }
    case VecIcon::CloudUp: {
        g.DrawArc(&pen, px(4), py(8.5f), 8 * u, 8 * u, 90.0f, 180.0f);
        g.DrawArc(&pen, px(8), py(5.5f), 8.5f * u, 8.5f * u, 180.0f, 180.0f);
        g.DrawArc(&pen, px(13), py(9.5f), 7 * u, 7 * u, -90.0f, 180.0f);
        g.DrawLine(&pen, px(12), py(19.5f), px(12), py(13));
        break;
    }
    case VecIcon::Warning: {
        g.DrawEllipse(&pen, px(3.5f), py(3.5f), 17 * u, 17 * u);
        g.DrawLine(&pen, px(12), py(7.5f), px(12), py(13.2f));
        g.FillEllipse(&br, px(10.8f), py(15.2f), 2.4f * u, 2.4f * u);
        break;
    }
    }
}

/**
 * 绘制 Shadowrocket / iOS 风格圆角彩色图标方块。
 */
inline void drawIconBadge(HDC hdc, const RECT& r, COLORREF bgColor, VecIcon icon, COLORREF fgColor = RGB(255, 255, 255)) {
    int size = std::min(r.right - r.left, r.bottom - r.top);
    int rad = std::max(5, size / 4);
    fillRoundRect(hdc, r, rad, bgColor);
    int pad = std::max(4, size / 5);
    RECT inner{r.left + pad, r.top + pad, r.right - pad, r.bottom - pad};
    drawVectorIcon(hdc, inner, icon, fgColor, 1.9f);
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
        title = makeFont(19, dpi, FW_BOLD, uiFace);
        section = makeFont(12, dpi, FW_SEMIBOLD, uiFace);
        body = makeFont(14, dpi, FW_NORMAL, uiFace);
        bodyBold = makeFont(14, dpi, FW_SEMIBOLD, uiFace);
        smallFont = makeFont(11, dpi, FW_NORMAL, uiFace);
        badge = makeFont(9, dpi, FW_BOLD, L"Segoe UI");
        mono = makeFont(11, dpi, FW_NORMAL, L"Consolas");
        statNum = makeFont(16, dpi, FW_BOLD, L"Segoe UI");
        nav = makeFont(11, dpi, FW_SEMIBOLD, uiFace);
    }

    ~UiFonts() { release(); }
};

} // namespace mhbox
