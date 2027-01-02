#include "backdrop.h"
#include <dwmapi.h>
#include <algorithm>
#include <vector>

namespace backdrop {
static HWND maximized(HMONITOR mon) {
    struct Scan { HMONITOR mon; HWND hit; } s{mon, nullptr};
    EnumWindows([](HWND h, LPARAM p) -> BOOL {          // сверху вниз
        auto& s = *(Scan*)p;
        if (!IsWindowVisible(h) || IsIconic(h) || !IsZoomed(h) || GetWindowLongPtrW(h, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT)) return TRUE;
        int cloaked = 0;                                // окно другого рабочего стола
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        if (cloaked || MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST) != s.mon) return TRUE;
        s.hit = h;
        return FALSE;
    }, (LPARAM)&s);
    return s.hit;
}
static int part(UINT32 c, int i) { return c >> (16 - 8 * i) & 255; }
// Середина по каждому цвету. Меньше трёх пятых точек на неё похожи - там картинка, а не фон.
static bool middle(const std::vector<UINT32>& v, UINT32& out) {
    UINT32 r = 0;
    std::vector<int> c(v.size());
    for (int i = 0; i < 3; ++i) {
        std::transform(v.begin(), v.end(), c.begin(), [&](UINT32 x) { return part(x, i); });
        std::nth_element(c.begin(), c.begin() + c.size() / 2, c.end());
        r = r << 8 | (UINT32)c[c.size() / 2];
    }
    const auto same = std::count_if(v.begin(), v.end(), [&](UINT32 x) { for (int i = 0; i < 3; ++i) if (std::abs(part(x, i) - part(r, i)) >= 20) return false; return true; });
    out = r;
    return same * 5 >= (long long)v.size() * 3;
}
Look read(HMONITOR mon, int x, int y, float k) {
    Look r;
#ifdef LITT_LAB
    if (wchar_t v[16]; GetEnvironmentVariableW(L"LITT_BACK", v, 16)) { r.got = Got::Ok; r.window = GetDesktopWindow(); 
        static int seen = 0;                            // «прошлое,новое»: первый взгляд застаёт ещё прошлое окно
        const wchar_t* next = wcschr(v, L',');
        r.color = wcstoul(next && seen++ ? next + 1 : v, nullptr, 16); return r; }     // на невидимом столе снимать нечего
#endif
    r.window = maximized(mon);
    if (!r.window) return r;
    r.got = Got::Mixed;
    DWORD guard = 0;
    if (GetWindowDisplayAffinity(r.window, &guard) && guard != WDA_NONE) return r;
    const int in = (int)(110 * k), out = (int)(420 * k), l = x - out, w = out * 2;
    std::vector<int> at;
    for (int i = 0; i < 24; ++i) for (int side : {-1, 1}) {
        const int d = in + (out - in) * i / 24, px = x + side * d;
        if (GetAncestor(WindowFromPoint({px, y}), GA_ROOT) == r.window) at.push_back(px - l);
    }
    if (at.size() < 16) { r.got = Got::Hidden; return r; }
    BITMAPINFO bi{{sizeof(BITMAPINFOHEADER), w, 1, 1, 32, BI_RGB}};
    UINT32* px = nullptr;
    HDC s = GetDC(nullptr), m = CreateCompatibleDC(s);
    HBITMAP b = CreateDIBSection(m, &bi, DIB_RGB_COLORS, (void**)&px, nullptr, 0);
    std::vector<UINT32> v;
    if (b) {
        HGDIOBJ was = SelectObject(m, b);
        if (BitBlt(m, 0, 0, w, 1, s, l, y, SRCCOPY)) { GdiFlush(); for (int i : at) v.push_back(px[i] & 0xffffff); }
        SelectObject(m, was);
        DeleteObject(b);
    }
    DeleteDC(m);
    ReleaseDC(nullptr, s);
    if (!v.empty() && middle(v, r.color)) r.got = Got::Ok;
    return r;
}
}
