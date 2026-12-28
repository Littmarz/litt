// Всплывающее меню в стиле острова, одно и то же у острова и у значка в трее. Что в нём лежит, решает main.cpp.
#pragma once
#include "block.h"

// struct Menu - в block.h: строки меню нужны и блокам (правый клик)

// Окно меню. Живёт, только пока открыто: закрылось - графика и память отданы обратно.
// Подменю рисуется в том же окне сбоку, место под него прозрачное.
class MenuWindow {
public:
    using Fill = std::function<void(Menu&)>;
    ~MenuWindow() { destroy(); }
    bool shown() const { return wnd_ != nullptr; }
    HWND window() const { return wnd_; }

    // Обычное контекстное меню: углом к курсору, вниз или вверх, смотря где есть место.
    void open(POINT at, float size, bool warp, Fill fill, std::function<void()> closed) {
        destroy();
        fill_ = std::move(fill); closed_ = std::move(closed);
        menu_ = {}; zones_.clear(); shown_.clear();
        t_ = subT_ = 0; sub_ = want_ = -1; closing_ = tracking_ = false;
        static const ATOM cls = [] {
            WNDCLASSW c{};
            c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = LITT_NAME(L"LittMenu"); c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            return RegisterClassW(&c);
        }();
        MONITORINFO mi{sizeof mi};
        GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &mi);
        const RECT wa = mi.rcWork;
        scale_ = size;
        fill_(menu_);
        auto px = [&](float v) { return (int)std::ceil(v * scale_); };
        const int w = px(kW + kGap + kSubW + kEdge * 2), h = px(mainHeight() + kEdge * 2), e = px(kEdge), own = px(kW);
        up_ = at.y + h - e * 2 > wa.bottom;
        int x = at.x + own > wa.right ? at.x - own : at.x;                  // левый край самого меню
        x = std::clamp(x, (int)wa.left, std::max((int)wa.left, (int)wa.right - own));
        left_ = x + own + px(kGap + kSubW) > wa.right;                      // подменю справа не влезет - откроется слева
        int y = up_ ? at.y - h + e * 2 : at.y;
        y = std::clamp(y, (int)wa.top, std::max((int)wa.top, (int)wa.bottom - h + e * 2));
        x -= e + (left_ ? px(kGap + kSubW) : 0);
        prev_ = GetForegroundWindow();
        wnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, MAKEINTATOM(cls), L"Litt", WS_POPUP, x, y - e, w, h, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!wnd_) { if (auto f = std::move(closed_)) f(); return; }
        SetWindowLongPtrW(wnd_, GWLP_USERDATA, (LONG_PTR)this);
        gfx_.create(wnd_, w, h, warp);
        layout();
        frame(0);
        ShowWindow(wnd_, SW_SHOW);
        SetForegroundWindow(wnd_);
        if (GetForegroundWindow() != wnd_) SetTimer(wnd_, T_WATCH, 50, nullptr);   // фокус не дали: клик мимо придётся ловить самим
        run();
    }
    void close() {
        if (!wnd_ || closing_) return;
        closing_ = true;
        if (GetForegroundWindow() == wnd_ && IsWindow(prev_)) SetForegroundWindow(prev_);
        run();
    }
    void destroy() {
        if (!wnd_) return;
        HWND w = wnd_;
        wnd_ = nullptr;
        SetWindowLongPtrW(w, GWLP_USERDATA, 0);
        gfx_.destroy();
        DestroyWindow(w);
        if (auto f = std::move(closed_)) f();
    }

private:
    static constexpr float kW = 218, kSubW = 136, kGap = 5, kPad = 12, kPadV = 6, kRow = 24, kFoot = 26, kEdge = 16, kR = 14;
    enum : UINT_PTR { T_FRAME = 1, T_SUB, T_WATCH };
    HWND wnd_{}, prev_{};
    Gfx gfx_;
    Menu menu_;
    std::vector<Zone> zones_;        // строки, ссылки снизу, варианты подменю
    std::map<std::wstring, float> shown_;   // где сейчас кружок переключателя
    Fill fill_;
    std::function<void()> closed_;
    float scale_ = 1, t_ = 0, subT_ = 0;
    int sub_ = -1, want_ = -1;       // чьё подменю открыто и чьё откроется, если курсор задержится
    bool closing_ = false, tracking_ = false, up_ = false, left_ = false;
    ULONGLONG last_ = 0;

    float mainHeight() const { return kPadV * 2 + menu_.rows.size() * kRow + kFoot; }
    Rect mainRect() const { return rectWH(kEdge + (left_ ? kSubW + kGap : 0), kEdge, kW, mainHeight()); }
    Rect subRect() const {
        const Rect m = mainRect();
        const float h = kPadV * 2 + menu_.rows[sub_].picks.size() * kRow;
        const float y = std::clamp(m.top + sub_ * kRow, m.top, std::max(m.top, m.bottom - h));
        return rectWH(left_ ? m.left - kGap - kSubW : m.right + kGap, y, kSubW, h);
    }
    bool hasSub() const { return sub_ >= 0 && sub_ < (int)menu_.rows.size() && !menu_.rows[sub_].picks.empty(); }
    void layout() {
        const size_t total = menu_.rows.size() + menu_.foot.size();
        const Rect m = mainRect();
        zones_.resize(total + (hasSub() ? menu_.rows[sub_].picks.size() : 0));
        for (size_t i = 0; i < menu_.rows.size(); ++i) {
            zones_[i].r = rectWH(m.left + 5, m.top + kPadV + i * kRow, kW - 10, kRow);
            zones_[i].click = menu_.rows[i].act;
        }
        float gap = kW - kPad * 2, x = m.left + kPad;
        for (auto& f : menu_.foot) gap -= gfx_.textWidth(f.text, 10.5f) + 2;
        if (menu_.foot.size() > 1) gap /= menu_.foot.size() - 1;
        for (size_t i = 0; i < menu_.foot.size(); ++i) {
            const float w = gfx_.textWidth(menu_.foot[i].text, 10.5f) + 2;
            zones_[menu_.rows.size() + i].r = rectWH(x, m.bottom - kFoot, w, kFoot - 2);
            x += w + gap;
            zones_[menu_.rows.size() + i].click = menu_.foot[i].act;
        }
        if (!hasSub()) return;
        const Rect s = subRect();
        for (size_t i = 0; i < menu_.rows[sub_].picks.size(); ++i) {
            zones_[total + i].r = rectWH(s.left + 5, s.top + kPadV + i * kRow, kSubW - 10, kRow);
            zones_[total + i].click = menu_.rows[sub_].picks[i].act;
        }
    }
    void showSub(int row) {
        KillTimer(wnd_, T_SUB);
        want_ = row;
        if (sub_ == row) return;
        sub_ = row; subT_ = 0;
        zones_.resize(menu_.rows.size() + menu_.foot.size());
        layout();
        run();
    }
public:
    void poke() { run(); }          // перерисовать, например пока меняется тема
private:
    void run() { if (wnd_) { last_ = GetTickCount64(); SetTimer(wnd_, T_FRAME, 10, nullptr); } }   // таймер только на время движения

    void panel(Rect r, float a) {
        for (int i = 0; i < 11; ++i) { const float s = 1 - i / 11.f; gfx_.stroke(inflate(r, i + .5f), kR + i, ColorF(0, 0, 0, .16f * s * s * a), 1.4f); }
        gfx_.fill(r, kR, fade(theme::bg, a));
        gfx_.stroke(inflate(r, -.5f), kR - .5f, theme::over(.1f * a));
    }
    void drawSwitch(Rect r, float t, float a) {
        const float rad = height(r) / 2, x = lerp(r.left + rad, r.right - rad, t), y = r.top + rad;
        gfx_.fill(r, rad, fade(theme::over(.13f), a * (1 - t)));
        gfx_.fill(r, rad, fade(theme::accent, a * t));
        gfx_.circle(x, y, 4.2f, fade(theme::over(.75f), a * (1 - t)));
        gfx_.circle(x, y, 4.2f, fade(theme::ink, a * t));
    }
    void drawMain(float a) {
        const Rect m = mainRect();
        panel(m, a);
        size_t n = 0;
        for (auto& row : menu_.rows) {
            const Zone& z = zones_[n];
            const Rect t{m.left + kPad, z.r.top, m.right - kPad, z.r.bottom};
            const float cy = (t.top + t.bottom) / 2;
            gfx_.fill(z.r, 7, fade(theme::over(.08f), a * (sub_ == (int)n ? 1.f : z.hover)));
            gfx_.text(row.title, {t.left, t.top, t.right - (row.action ? 0.f : 28.f), t.bottom}, 11.5f, fade(row.action ? theme::warn : theme::text, a));
            if (!row.picks.empty()) {
                gfx_.text(row.side, {t.left, t.top, t.right - 13, t.bottom}, 10.5f, fade(theme::dim, a), Align::Right);
                gfx_.icon(left_ ? Icon::Left : Icon::Right, t.right - 4, cy, 12, fade(theme::text, a * .6f));
            } else if (!row.action) drawSwitch({t.right - 23, cy - 6.5f, t.right, cy + 6.5f}, smooth(knob(row)), a);
            ++n;
        }
        gfx_.fill({m.left + kPad, m.bottom - kFoot - 1, m.right - kPad, m.bottom - kFoot}, 0, theme::over(.07f * a));
        for (size_t i = 0; i < menu_.foot.size(); ++i, ++n)
            gfx_.text(menu_.foot[i].text, zones_[n].r, 10.5f, fade(theme::text, a * (.5f + .5f * zones_[n].hover)));
    }
    void drawSub(float a) {
        const Rect s = subRect();
        panel(s, a);
        size_t n = menu_.rows.size() + menu_.foot.size();
        for (auto& p : menu_.rows[sub_].picks) {
            if (n >= zones_.size()) return;
            const Zone& z = zones_[n++];
            gfx_.fill(z.r, 7, fade(theme::over(.08f), a * z.hover));
            float tx = s.left + kPad;
            if (!p.dots.empty()) {           // образец: кружок фона, в нём точка акцента
                const float cx = tx + 6, cy = (z.r.top + z.r.bottom) / 2;
                gfx_.circle(cx, cy, 6, fade(p.dots[0], a));
                gfx_.ring(cx, cy, 6, 0, 1, fade(theme::over(.28f), a), 1);
                for (size_t i = 1; i < p.dots.size(); ++i) gfx_.circle(cx, cy, 2.6f, fade(p.dots[i], a));
                tx += 18;
            }
            gfx_.text(p.text, {tx, z.r.top, s.right - 26, z.r.bottom}, 11.5f, fade(theme::text, a * (p.on ? 1.f : .65f + .35f * z.hover)));
            if (p.on) gfx_.icon(Icon::Check, s.right - kPad - 5, (z.r.top + z.r.bottom) / 2, 13, fade(theme::accent, a));
        }
    }
    float& knob(const Menu::Row& r) { return shown_.try_emplace(r.title, r.on ? 1.f : 0.f).first->second; }

    void frame(float dt) {
        bool mv = approach(t_, closing_ ? 0.f : 1.f, dt, closing_ ? 26.f : 17.f);
        mv |= approach(subT_, hasSub() ? 1.f : 0.f, dt, 20);
        for (auto& z : zones_) { mv |= approach(z.hover, z.over ? 1.f : 0.f, dt, 18); mv |= approach(z.press, z.down ? 1.f : 0.f, dt, 24); }
        for (auto& r : menu_.rows) if (r.picks.empty() && !r.action) { float& k = knob(r); mv |= approach(k, r.on ? 1.f : 0.f, dt, 18); }
        if (!mv) KillTimer(wnd_, T_FRAME);
        if (closing_ && t_ < .02f) { destroy(); return; }
        if (!gfx_.begin(scale_)) return;
        const float a = smooth(t_), k = .95f + .05f * a, s = smooth(subT_);
        const Rect m = mainRect();
        const auto base = D2D1::Matrix3x2F::Scale(k, k, {(m.left + m.right) / 2, up_ ? m.bottom : m.top}) * D2D1::Matrix3x2F::Translation(0, (up_ ? 6 : -6) * (1 - a));
        gfx_.dc()->Clear(ColorF(0, 0, 0, 0));
        gfx_.dc()->SetTransform(base);
        if (hasSub()) {
            gfx_.dc()->SetTransform(D2D1::Matrix3x2F::Translation((left_ ? 10 : -10) * (1 - s), 0) * base);
            drawSub(a * s);
            gfx_.dc()->SetTransform(base);
        }
        drawMain(a);
        gfx_.end();
    }

    int at(LPARAM lp) const {
        const float x = GET_X_LPARAM(lp) / scale_, y = GET_Y_LPARAM(lp) / scale_;
        for (size_t i = 0; i < zones_.size(); ++i) if (contains(zones_[i].r, x, y)) return (int)i;
        return -1;
    }
    LRESULT on(UINT m, WPARAM wp, LPARAM lp) {
        const int rows = (int)menu_.rows.size();
        switch (m) {
        case WM_TIMER: {
            if (wp == T_SUB) { showSub(want_); return 0; }
            if (wp == T_WATCH) {
                POINT p; GetCursorPos(&p);
                if (GetForegroundWindow() == wnd_) KillTimer(wnd_, T_WATCH);
                else if ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000 && WindowFromPoint(p) != wnd_) close();
                return 0;
            }
            const ULONGLONG n = GetTickCount64();
            const float dt = std::clamp((n - last_) / 1000.f, .004f, .05f);
            last_ = n;
            frame(dt);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!tracking_) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, wnd_, 0}; tracking_ = TrackMouseEvent(&t); }
            const int hit = at(lp);
            for (int i = 0; i < (int)zones_.size(); ++i) if (zones_[i].over != (i == hit)) { zones_[i].over = i == hit; run(); }
            // Подменю меняется с задержкой: по дороге к нему курсор может задеть соседнюю строку.
            const int want = hit < 0 || hit >= rows + (int)menu_.foot.size() ? sub_ : hit < rows && !menu_.rows[hit].picks.empty() ? hit : -1;
            if (want != want_) { want_ = want; if (want == sub_) KillTimer(wnd_, T_SUB); else SetTimer(wnd_, T_SUB, sub_ < 0 ? 90 : 220, nullptr); }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            KillTimer(wnd_, T_SUB);
            want_ = sub_;
            for (auto& z : zones_) z.over = false;
            run();
            return 0;
        case WM_LBUTTONDOWN: {
            const float x = GET_X_LPARAM(lp) / scale_, y = GET_Y_LPARAM(lp) / scale_;
            if (const int i = at(lp); i >= 0) { zones_[i].down = true; run(); }
            else if (!contains(mainRect(), x, y) && !(hasSub() && contains(subRect(), x, y))) close();   // прозрачное поле - это клик мимо
            return 0;
        }
        case WM_LBUTTONUP: {
            const int i = at(lp);
            const bool fire = i >= 0 && zones_[i].down && !closing_;
            for (auto& z : zones_) z.down = false;
            run();
            if (!fire) return 0;
            if (i < rows && !menu_.rows[i].picks.empty()) { showSub(i); return 0; }
            const auto act = zones_[i].click;
            if (i < rows ? menu_.rows[i].action : i < rows + (int)menu_.foot.size()) { close(); act(); return 0; }   // действие или ссылка
            act();
            if (!wnd_) return 0;
            fill_(menu_);
            layout();
            run();
            return 0;
        }
        case WM_KEYDOWN: if (wp == VK_ESCAPE) close(); return 0;
        case WM_ACTIVATE: if (LOWORD(wp) == WA_INACTIVE) close(); return 0;
        case WM_PAINT: ValidateRect(wnd_, nullptr); return 0;
        }
        return DefWindowProcW(wnd_, m, wp, lp);
    }
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        auto* me = (MenuWindow*)GetWindowLongPtrW(h, GWLP_USERDATA);
        return me && me->wnd_ == h ? me->on(m, w, l) : DefWindowProcW(h, m, w, l);
    }
};
