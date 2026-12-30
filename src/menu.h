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
        fill_(menu_);
        scale_ = std::min(size, (wa.bottom - wa.top) / (mainHeight() + 8));    // на низком экране меню мельче, но целиком
        auto px = [&](float v) { return (int)std::ceil(v * scale_); };
        float tall = mainHeight() + kRow;                                   // строка про запас: «Свои цвета» добавляются на ходу
        for (int i = 0; i < (int)menu_.rows.size(); ++i) if (opens(i)) tall = std::max(tall, subHeight(i));
        const int e = px(kEdge), own = px(kW), high = px(mainHeight());
        const int w = px(kW + kGap + kSubW + kEdge * 2), h = px(tall + kEdge * 2);
        up_ = at.y + high > wa.bottom && at.y - high >= wa.top;
        int x = at.x + own > wa.right ? at.x - own : at.x;                  // левый край самого меню
        x = std::clamp(x, (int)wa.left, std::max((int)wa.left, (int)wa.right - own));
        left_ = x + own + px(kGap + kSubW) > wa.right;                      // подменю справа не влезет - откроется слева
        const int top = up_ ? at.y - high : std::clamp((int)at.y, (int)wa.top, std::max((int)wa.top, (int)wa.bottom - high));
        const int y = up_ ? at.y + e - h : top - e;
        h_ = h / scale_;
        subTop_ = std::max(kEdge, (wa.top - y) / scale_ + 4);
        subEnd_ = std::min(h_ - kEdge, (wa.bottom - y) / scale_ - 4);
        x -= e + (left_ ? px(kGap + kSubW) : 0);
        prev_ = GetForegroundWindow();
        wnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, MAKEINTATOM(cls), L"Litt", WS_POPUP, x, y, w, h, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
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
    static constexpr float kW = 304, kSubW = 292, kGap = 6, kPad = 6, kIn = 10, kHead = 40, kRow = 36, kLine = 11, kFoot = 56, kSeg = 36, kCell = 40, kEdge = 18, kR = 16, kText = 13.5f;
    enum : UINT_PTR { T_FRAME = 1, T_SUB, T_WATCH };
    HWND wnd_{}, prev_{};
    Gfx gfx_;
    Menu menu_;
    std::vector<Zone> zones_;        // строки, плитки снизу, варианты в строке, варианты подменю
    std::map<std::wstring, float> shown_;   // где сейчас кружок переключателя
    Fill fill_;
    std::function<void()> closed_;
    float scale_ = 1, t_ = 0, subT_ = 0, h_ = 0, subTop_ = 0, subEnd_ = 0;
    int sub_ = -1, want_ = -1;       // чьё подменю открыто и чьё откроется, если курсор задержится
    bool closing_ = false, tracking_ = false, up_ = false, left_ = false;
    ULONGLONG last_ = 0;

    using Row = Menu::Row;
    static float high(const Row& r) { return r.kind == Row::Line ? kLine : kRow; }
    float mainHeight() const { float h = kPad * 2 + kHead + kLine + kFoot; for (auto& r : menu_.rows) h += high(r); return h; }
    Rect mainRect() const { const float h = mainHeight(); return rectWH(kEdge + (left_ ? kSubW + kGap : 0), up_ ? h_ - kEdge - h : kEdge, kW, h); }
    bool opens(int i) const { return i >= 0 && i < (int)menu_.rows.size() && !menu_.rows[i].picks.empty() && menu_.rows[i].kind != Row::Seg; }
    float subWidth(int i) const {
        const Row& r = menu_.rows[i];
        if (r.kind == Row::Grid) return kPad * 2 + kCell * 4;
        for (auto& p : r.picks) if (p.toggle) return kSubW;
        return 204;
    }
    float subHeight(int i) const { const Row& r = menu_.rows[i]; return kPad * 2 + (r.kind == Row::Grid ? (r.picks.size() + 3) / 4 * kCell : r.picks.size() * kRow); }
    Rect subRect() const {
        const Rect m = mainRect();
        const float h = subHeight(sub_), w = subWidth(sub_);
        const float y = std::max(subTop_, std::min(zones_[sub_].r.top - kPad, subEnd_ - h));
        return rectWH(left_ ? m.left - kGap - w : m.right + kGap, y, w, h);
    }
    bool hasSub() const { return opens(sub_); }
    size_t footAt() const { return menu_.rows.size(); }
    size_t segAt() const { return footAt() + menu_.foot.size(); }
    size_t subAt() const { size_t n = segAt(); for (auto& r : menu_.rows) if (r.kind == Row::Seg) n += r.picks.size(); return n; }
    void layout() {
        const Rect m = mainRect();
        zones_.resize(subAt());
        size_t s = segAt();
        float y = m.top + kPad + kHead;
        for (size_t i = 0; i < menu_.rows.size(); ++i) {
            const Row& r = menu_.rows[i];
            zones_[i].r = rectWH(m.left + kPad, y, kW - kPad * 2, high(r));
            zones_[i].on = r.kind == Row::Item || r.kind == Row::Grid;
            zones_[i].click = r.act;
            if (r.kind == Row::Seg) for (size_t k = 0; k < r.picks.size(); ++k, ++s) {
                zones_[s].r = rectWH(m.right - kPad - kIn + 2 - kSeg * (r.picks.size() - k), y + 4, kSeg, kRow - 8);
                zones_[s].click = r.picks[k].act;
            }
            y += high(r);
        }
        const float w = (kW - kPad * 2) / std::max<size_t>(1, menu_.foot.size());
        for (size_t i = 0; i < menu_.foot.size(); ++i) {
            zones_[footAt() + i].r = rectWH(m.left + kPad + i * w, m.bottom - kPad - kFoot, w, kFoot);
            zones_[footAt() + i].click = menu_.foot[i].act;
        }
        if (!hasSub()) return;
        const Row& r = menu_.rows[sub_];
        const Rect q = subRect();
        const size_t from = zones_.size();
        zones_.resize(from + r.picks.size());
        for (size_t i = 0; i < r.picks.size(); ++i) {
            zones_[from + i].r = r.kind == Row::Grid ? rectWH(q.left + kPad + i % 4 * kCell, q.top + kPad + i / 4 * kCell, kCell, kCell)
                                                     : rectWH(q.left + kPad, q.top + kPad + i * kRow, width(q) - kPad * 2, kRow);
            zones_[from + i].click = r.picks[i].act;
        }
    }
    void showSub(int row) {
        KillTimer(wnd_, T_SUB);
        want_ = row;
        if (sub_ == row) return;
        sub_ = row; subT_ = 0;
        zones_.resize(subAt());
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
    void drawSwitch(float right, float cy, float t, float a) {
        const Rect r = rectWH(right - 34, cy - 10, 34, 20);
        const float x = lerp(r.left + 10, r.right - 10, t);
        gfx_.fill(r, 10, fade(theme::over(.14f), a * (1 - t)));
        gfx_.fill(r, 10, fade(theme::accent, a * t));
        gfx_.circle(x, cy, 6.5f, fade(theme::over(.75f), a * (1 - t)));
        gfx_.circle(x, cy, 6.5f, fade(theme::ink, a * t));
    }
    // Начало строки: образец темы или значок. Возвращает, откуда писать текст.
    float lead(float x, float cy, const char* glyph, const std::vector<ColorF>& dots, ColorF c, float a) {
        if (!dots.empty()) {
            const Rect q = rectWH(x - 1, cy - 11, 22, 22);
            gfx_.fill(q, 7, fade(dots[0], a));
            gfx_.stroke(inflate(q, -.5f), 6.5f, theme::over(.2f * a));
            for (size_t i = 1; i < dots.size(); ++i) gfx_.circle(x + 10, cy, 4, fade(dots[i], a));
            return x + 32;
        }
        if (glyph) { gfx_.icon(glyph, x + 10, cy, 19, fade(c, a)); return x + 32; }
        return x;
    }
    void hover(const Zone& z, float a, float more = 0) { gfx_.fill(z.r, 9, theme::over((.08f * std::max(z.hover, more) + .04f * z.press) * a)); }
    void drawMain(float a) {
        const Rect m = mainRect();
        panel(m, a);
        gfx_.text(menu_.title, {m.left + kPad + kIn, m.top + kPad, m.right - kPad, m.top + kPad + kHead - 4}, 17, fade(theme::text, a), Align::Left, L"Segoe UI Variable Display", 600);
        size_t s = segAt();
        for (size_t n = 0; n < menu_.rows.size(); ++n) {
            const Row& row = menu_.rows[n];
            const Zone& z = zones_[n];
            const float cy = (z.r.top + z.r.bottom) / 2, x = z.r.left + kIn;
            float e = z.r.right - kIn;
            if (row.kind == Row::Line) { gfx_.fill({x, cy - .5f, e, cy + .5f}, 0, theme::over(.09f * a)); continue; }
            const ColorF ink = row.danger ? theme::warn : theme::text;
            if (row.kind != Row::Seg) hover(z, a, sub_ == (int)n ? 1.f : 0.f);
            const float tx = lead(x, cy, row.glyph, row.dots, ink, a);
            if (row.kind == Row::Seg) {
                e = zones_[s].r.left;
                gfx_.fill({e, z.r.top + 4, zones_[s + row.picks.size() - 1].r.right, z.r.bottom - 4}, 8, theme::over(.07f * a));
                for (auto& p : row.picks) {
                    const Zone& c = zones_[s++];
                    if (p.on) gfx_.fill(c.r, 8, fade(theme::accent, a));
                    else gfx_.fill(c.r, 8, theme::over(.09f * c.hover * a));
                    gfx_.text(p.text, c.r, 12, fade(p.on ? theme::ink : theme::text, a), Align::Center, theme::ui, p.on ? 600 : 400);
                }
            } else if (!row.picks.empty()) {
                gfx_.icon(left_ ? Icon::Left : Icon::Right, e - 6, cy, 15, fade(theme::dim, a));
                e -= 20;
                const float w = gfx_.textWidth(row.side, 12.5f) + 2;
                gfx_.text(row.side, {e - w, z.r.top, e, z.r.bottom}, 12.5f, fade(theme::dim, a), Align::Right);
                e -= w + 8;
            } else if (!row.action) { drawSwitch(e, cy, smooth(knob(row.title, row.on)), a); e -= 42; }
            gfx_.text(row.title, {tx, z.r.top, e, z.r.bottom}, kText, fade(ink, a));
        }
        const float ly = m.bottom - kPad - kFoot - kLine / 2;
        gfx_.fill({m.left + kPad + kIn, ly - .5f, m.right - kPad - kIn, ly + .5f}, 0, theme::over(.09f * a));
        for (size_t i = 0; i < menu_.foot.size(); ++i) {
            const Zone& z = zones_[footAt() + i];
            const float cx = (z.r.left + z.r.right) / 2;
            hover(z, a);
            gfx_.icon(menu_.foot[i].glyph, cx, z.r.top + 20, 19, fade(theme::text, a));
            gfx_.text(menu_.foot[i].text, {z.r.left, z.r.top + 32, z.r.right, z.r.top + 50}, 11, fade(theme::text, a * (.6f + .4f * z.hover)), Align::Center);
        }
    }
    void drawSub(float a) {
        const Rect s = subRect();
        const Row& row = menu_.rows[sub_];
        panel(s, a);
        size_t n = subAt();
        for (auto& p : row.picks) {
            if (n >= zones_.size()) return;
            const Zone& z = zones_[n++];
            const float cy = (z.r.top + z.r.bottom) / 2;
            float e = z.r.right - kIn;
            if (row.kind == Row::Grid) {
                const Rect c = inflate(z.r, -2);
                gfx_.fill(c, 9, p.on ? fade(theme::accent, a) : theme::over((.05f + .08f * z.hover) * a));
                gfx_.text(p.text, c, 13, fade(p.on ? theme::ink : theme::text, a), Align::Center, theme::ui, p.on ? 600 : 400);
                continue;
            }
            hover(z, a);
            const float tx = lead(z.r.left + kIn, cy, p.glyph, p.dots, theme::text, a);
            if (p.toggle) { drawSwitch(e, cy, smooth(knob(p.text, p.on)), a); e -= 42; }
            else if (p.on) { gfx_.icon(Icon::Check, e - 7, cy, 18, fade(theme::accent, a)); e -= 22; }
            gfx_.text(p.text, {tx, z.r.top, e, z.r.bottom}, kText, fade(theme::text, a));
        }
    }
    float& knob(const std::wstring& name, bool on) { return shown_.try_emplace(name, on ? 1.f : 0.f).first->second; }
    bool turn(const std::wstring& name, bool on, float dt) { return approach(knob(name, on), on ? 1.f : 0.f, dt, 18); }

    void frame(float dt) {
        bool mv = approach(t_, closing_ ? 0.f : 1.f, dt, closing_ ? 26.f : 17.f);
        mv |= approach(subT_, hasSub() ? 1.f : 0.f, dt, 20);
        for (auto& z : zones_) { mv |= approach(z.hover, z.over ? 1.f : 0.f, dt, 18); mv |= approach(z.press, z.down ? 1.f : 0.f, dt, 24); }
        for (auto& r : menu_.rows) {
            if (r.kind == Row::Item && r.picks.empty() && !r.action) mv |= turn(r.title, r.on, dt);
            for (auto& p : r.picks) if (p.toggle) mv |= turn(p.text, p.on, dt);
        }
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
        for (size_t i = 0; i < zones_.size(); ++i) if (zones_[i].on && contains(zones_[i].r, x, y)) return (int)i;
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
            const int want = hit < 0 || hit >= (int)subAt() ? sub_ : opens(hit) ? hit : -1;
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
            if (opens(i)) { showSub(i); return 0; }
            const auto act = zones_[i].click;
            if (i < rows ? menu_.rows[i].action : i < (int)segAt()) { close(); act(); return 0; }   // действие или ссылка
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
