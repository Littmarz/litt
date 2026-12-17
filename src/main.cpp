// Остров: окна, цикл кадров, сон, трей. Содержимое живёт в blocks/.
#include "block.h"
#include "fullscreen.h"
#include <mutex>
#include <shellscalingapi.h>
#include <wtsapi32.h>

std::map<std::wstring, BlockFactory>& blockRegistry() { static std::map<std::wstring, BlockFactory> r; return r; }

namespace {
constexpr float kPanelW = 384, kPadX = 16, kPadY = 12, kGap = 4, kPillH = 32;
constexpr float kCanvasW = 480, kMargin = 26;                       // поле холста под тень и отскок
constexpr UINT WM_POST = WM_APP + 1, WM_TRAY = WM_APP + 2, WM_BAR = WM_APP + 3, WM_SHOWUP = WM_APP + 4,
               WM_PIN = WM_APP + 5;                                // для проверок: держать раскрытым без мыши
enum { T_TICK = 1, T_OPEN, T_CLOSE, T_TOAST, T_CHECK1, T_CHECK2 };
enum : unsigned { S_FULLSCREEN = 1, S_HIDDEN = 2, S_DISPLAY = 4, S_LOCKED = 8 };
const wchar_t* kClass = L"LittmarzIslandView";
const wchar_t* kPadClass = L"LittmarzIslandPad";
}

class App : public Host {
public:
    int run(HINSTANCE inst, bool log);
    Gfx& gfx() override { return gfx_; }
    const Settings& cfg() override { return cfg_; }
    bool isOpen() override { return open_; }
    void animate() override { moving_ = true; }
    void invalidate(Rect r) override {
        if (!part_) { dirty_ = r; part_ = true; return; }
        dirty_ = {std::min(dirty_.left, r.left), std::min(dirty_.top, r.top), std::max(dirty_.right, r.right), std::max(dirty_.bottom, r.bottom)};
    }
    void relayout() override { layoutDirty_ = true; moving_ = true; }
    void toast(float w, int ms, std::function<void(Rect, float)> d) override {
        if (sleep_ || open_) return;
        toast_ = std::move(d); toastW_ = w; toastOn_ = true;
        SetTimer(view_, T_TOAST, ms, nullptr);
        relayout();
    }
    void post(std::function<void()> fn) override {
        { std::lock_guard g(qm_); queue_.push_back(std::move(fn)); }
        PostMessageW(view_, WM_POST, 0, 0);
    }

private:
    HINSTANCE inst_{};
    HWND view_{}, pad_{};       // view_ рисует и прозрачно для мыши, pad_ невидимо и ловит мышь ровно по форме острова
    HMONITOR mon_{};
    Gfx gfx_;
    Settings cfg_;
    std::vector<std::unique_ptr<Block>> blocks_;
    std::mutex qm_;
    std::vector<std::function<void()>> queue_;
    UINT msgTaskbar_ = 0, msgShell_ = 0;
    bool logOn_ = false, quit_ = false;

    float scale_ = 1, canvasH_ = 300, panelH_ = 200;
    int px_ = 0, py_ = 0;       // левый верхний угол холста на экране
    bool open_ = false, moving_ = false, layoutDirty_ = true, tracking_ = false, menu_ = false, pinned_ = false;
    Spring w_, h_, y_;
    float o_ = 0;               // 0 свёрнут .. 1 раскрыт
    std::function<void(Rect, float)> toast_;
    bool toastOn_ = false;
    float toastW_ = 0, toastA_ = 0;
    unsigned sleep_ = 0;
    Zone* drag_ = nullptr;
    LARGE_INTEGER freq_{}, last_{};
    ULONGLONG frames_ = 0;
    ULONGLONG animFrames_ = 0, animStart_ = 0;
    double animCpu_ = 0;
    Rect dirty_{};
    bool part_ = false;         // ждёт частичная перерисовка

    static double cpuMs() {
        FILETIME a, b, k, u;
        GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
        return ((((ULONGLONG)k.dwHighDateTime + u.dwHighDateTime) << 32) + k.dwLowDateTime + (ULONGLONG)u.dwLowDateTime) / 1e4;
    }
    void log(const wchar_t* fmt, ...) {
        if (!logOn_) return;
        wchar_t b[512]; va_list a; va_start(a, fmt); vswprintf_s(b, fmt, a); va_end(a);
        SYSTEMTIME t; GetLocalTime(&t);
        FILE* f = nullptr;
        if (_wfopen_s(&f, (exeDir() + L"\\island.log").c_str(), L"a, ccs=UTF-8") || !f) return;
        fwprintf(f, L"%02d:%02d:%02d.%03d %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, b);
        fclose(f);
    }

    // ---------- размещение ----------
    void pickMonitor() {
        struct Ctx { const std::wstring& want; HMONITOR got; } c{cfg_.monitor, nullptr};
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM lp) -> BOOL {
            auto& c = *(Ctx*)lp;
            MONITORINFOEXW mi{}; mi.cbSize = sizeof mi;
            if (GetMonitorInfoW(m, &mi) && c.want == mi.szDevice) c.got = m;
            return TRUE;
        }, (LPARAM)&c);
        mon_ = c.got ? c.got : MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        UINT dx = 96, dy = 96;
        GetDpiForMonitor(mon_, MDT_EFFECTIVE_DPI, &dx, &dy);
        scale_ = dx / 96.f * cfg_.scale / 100.f;
    }
    void place() {
        MONITORINFO mi{sizeof mi};
        GetMonitorInfoW(mon_, &mi);
        const int w = (int)std::ceil(kCanvasW * scale_), h = (int)std::ceil(canvasH_ * scale_);
        px_ = (mi.rcMonitor.left + mi.rcMonitor.right - w) / 2 + (int)(cfg_.offset * scale_);
        py_ = mi.rcWork.top;
        SetWindowPos(view_, HWND_TOPMOST, px_, py_, w, h, SWP_NOACTIVATE | SWP_NOREDRAW);
    }
    Rect shape() const {
        const float cx = kCanvasW / 2, t = cfg_.top + y_.v;
        return {cx - w_.v / 2, t, cx + w_.v / 2, t + h_.v};
    }
    void movePad() {            // сразу ставим конечную форму, а не двигаем окно каждый кадр
        const float w = w_.target, h = h_.target;
        const int x = px_ + (int)std::lround((kCanvasW - w) / 2 * scale_), y = py_ + (int)std::lround(cfg_.top * scale_);
        const int pw = (int)std::lround(w * scale_), ph = (int)std::lround(h * scale_), r = (int)std::lround(radius(h) * 2 * scale_);
        SetWindowPos(pad_, HWND_TOPMOST, x, y, pw, ph, SWP_NOACTIVATE | SWP_NOREDRAW);
        SetWindowRgn(pad_, CreateRoundRectRgn(0, 0, pw + 1, ph + 1, r, r), FALSE);
    }
    static float radius(float h) { return std::min(h / 2, 26.f); }

    void layout() {
        layoutDirty_ = false;
        const float x = (kCanvasW - kPanelW) / 2 + kPadX;
        float y = cfg_.top + kPadY;
        for (auto& b : blocks_) {
            const float h = b->panelHeight();
            if (h <= 0) continue;
            b->layout(rectWH(x, y, kPanelW - kPadX * 2, h));
            y += h + kGap;
        }
        panelH_ = y - kGap + kPadY - cfg_.top;
        // Панель стала выше холста (добавили блок) - холст подрастает.
        if (const float need = cfg_.top + panelH_ + kMargin; need > canvasH_) { canvasH_ = need; place(); rebuildGfx(); }
        float cw = 20;
        for (auto& b : blocks_) for (Side s : {Side::Left, Side::Center, Side::Right}) cw += b->chipWidth(s);
        const float tw = open_ ? kPanelW : toastOn_ ? toastW_ : cw, th = open_ ? panelH_ : kPillH;
        if (tw != w_.target || th != h_.target) { w_.target = tw; h_.target = th; movePad(); }
        moving_ = true;
    }

    // ---------- кадр ----------
    bool step(float dt) {
        bool mv = false;
        mv |= w_.step(dt, open_ ? .40f : .34f, open_ ? .76f : .86f);
        mv |= h_.step(dt, open_ ? .40f : .34f, open_ ? .76f : .9f);
        mv |= y_.step(dt, .5f, .72f);
        mv |= approach(o_, open_ ? 1.f : 0.f, dt, open_ ? 11.f : 17.f);
        mv |= approach(toastA_, toastOn_ && !open_ ? 1.f : 0.f, dt, 12.f);
        for (auto& b : blocks_) {
            mv |= b->step(dt);
            for (auto& z : b->zones) {
                mv |= approach(z.hover, z.over && z.on ? 1.f : 0.f, dt, 16);
                mv |= approach(z.press, z.down ? 1.f : 0.f, dt, z.down ? 30.f : 14.f);
            }
        }
        return mv;
    }

    void drawPanel(float a) {
        const float k = .94f + .06f * o_, cx = kCanvasW / 2;
        gfx_.dc()->SetTransform(D2D1::Matrix3x2F::Scale(k, k, {cx, (float)cfg_.top}) * D2D1::Matrix3x2F::Translation(0, (1 - o_) * -6 + y_.v));
        const float x = (kCanvasW - kPanelW) / 2 + kPadX;
        float y = cfg_.top + kPadY;
        for (auto& b : blocks_) {
            const float h = b->panelHeight();
            if (h <= 0) continue;
            b->drawPanel(rectWH(x, y, kPanelW - kPadX * 2, h), a);
            y += h + kGap;
        }
        gfx_.dc()->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    void drawChips(Rect line, float a) {
        float lw = 0, cw = 0, rw = 0;
        for (auto& b : blocks_) { lw += b->chipWidth(Side::Left); cw += b->chipWidth(Side::Center); rw += b->chipWidth(Side::Right); }
        float lx = line.left + 8, rx = line.right - 8 - rw, mx = (lx + lw + rx) / 2 - cw / 2;
        for (auto& b : blocks_)
            for (Side s : {Side::Left, Side::Center, Side::Right}) {
                const float w = b->chipWidth(s);
                if (w <= 0) continue;
                float& x = s == Side::Left ? lx : s == Side::Center ? mx : rx;
                b->drawChip(s, {x, line.top, x + w, line.bottom}, a);
                x += w;
            }
    }
    void draw(const Rect* part = nullptr) {
        if (!gfx_.begin(scale_, part)) return;
        const Rect r = shape();
        const float rad = radius(height(r));
        // Кусочек целиком внутри свёрнутого острова: тень, скругление и рамка не нужны.
        if (part && !o_ && !toastA_ && contains(r, part->left, part->top) && contains(r, part->right, part->bottom)) {
            gfx_.dc()->Clear(theme::bg);
            drawChips({r.left, r.top, r.right, r.top + kPillH}, 1);
            finish();
            return;
        }
        for (int i = 0; i < 12; ++i) {          // мягкая тень
            const float k = 1 - i / 12.f;
            gfx_.stroke(inflate(r, i + .5f), rad + i, ColorF(0, 0, 0, (.07f + .10f * o_) * k * k), 1.4f);
        }
        gfx_.fill(r, rad, theme::bg);
        gfx_.pushClip(r, rad);
        const float pa = smooth((o_ - .25f) / .75f), ca = smooth(1 - o_ * 2.6f);
        const float ta = ca * smooth(toastA_), chips = ca * smooth(1 - toastA_ * 1.6f);
        const Rect line{r.left, r.top, r.right, r.top + kPillH};
        if (pa > .003f) drawPanel(pa);
        if (chips > .003f) drawChips(line, chips);
        if (toast_ && ta > .003f) toast_(line, ta);
        gfx_.popClip();
        gfx_.stroke(inflate(r, -.5f), rad - .5f, ColorF(1, 1, 1, .085f));

        finish();
    }
    void finish() {
        ++frames_;
        if (const HRESULT hr = gfx_.end(); FAILED(hr)) { log(L"видеоустройство потеряно %08x", hr); rebuildGfx(); moving_ = true; }
    }

    void frame(bool fresh) {
        LARGE_INTEGER n; QueryPerformanceCounter(&n);
        const float dt = fresh ? 1 / 120.f : std::min((n.QuadPart - last_.QuadPart) / (float)freq_.QuadPart, .05f);
        last_ = n;
        if (layoutDirty_) layout();
        moving_ = step(dt);
        draw();
        // Перед покоем нужен ещё один целый кадр, чтобы оба буфера совпали.
        if (!moving_) draw();
    }
    void scheduleTick() {        // один ленивый таймер на весь остров, только если он кому-то нужен
        const ULONGLONG now = GetTickCount64();
        for (auto& b : blocks_) { const UINT t = b->tick(open_); b->due = t ? now + t : 0; }
        armTimer();
    }
    void armTimer() {
        const ULONGLONG now = GetTickCount64();
        ULONGLONG at = 0;
        for (auto& b : blocks_) if (b->due) at = at ? std::min(at, b->due) : b->due;
        if (!at) { KillTimer(view_, T_TICK); return; }
        const UINT ms = at > now ? (UINT)(at - now) : 1;
        SetCoalescableTimer(view_, T_TICK, ms, nullptr, std::min(ms / 8, 250u));
    }
    void onTick() {
        const ULONGLONG now = GetTickCount64() + 8;
        for (auto& b : blocks_)
            if (b->due && b->due <= now) {
                b->due = 0;
                b->onTick();
                if (const UINT t = b->tick(open_)) b->due = now + t;
            }
        armTimer();
    }

    // ---------- сон ----------
    void rebuildGfx() {
        for (auto& b : blocks_) b->releaseGfx();
        if (!gfx_.create(view_, (UINT)std::ceil(kCanvasW * scale_), (UINT)std::ceil(canvasH_ * scale_), !cfg_.gpu)) log(L"не удалось создать графику");
    }
    void setSleep(unsigned why, bool on) {
        const unsigned was = sleep_;
        sleep_ = on ? sleep_ | why : sleep_ & ~why;
        if (!was == !sleep_) return;
        log(L"%s (причина %u), кадров всего %llu", sleep_ ? L"СОН" : L"ПРОБУЖДЕНИЕ", why, frames_);
        if (sleep_) goSleep(); else wake();
    }
    void goSleep() {
        for (UINT t : {T_TICK, T_OPEN, T_CLOSE, T_TOAST}) KillTimer(view_, t);
        clearMouse();
        if (GetCapture() == pad_) ReleaseCapture();
        open_ = toastOn_ = moving_ = tracking_ = false;
        toast_ = nullptr; o_ = toastA_ = 0;
        ShowWindow(pad_, SW_HIDE);
        ShowWindow(view_, SW_HIDE);
        for (auto& b : blocks_) { b->stop(); b->releaseGfx(); }
        gfx_.destroy();
        SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);  // отдать память игре
    }
    void wake() {
        pickMonitor();
        canvasH_ = cfg_.top + 270.f + kMargin;
        place();
        rebuildGfx();
        for (auto& b : blocks_) b->start();
        w_.target = h_.target = 0;
        layout();
        w_.snap(w_.target); h_.snap(h_.target);
        y_.v = -kPillH - cfg_.top - 8; y_.vel = 0; y_.target = 0;  // выезжает сверху
        frame(true);
        ShowWindow(view_, SW_SHOWNOACTIVATE);
        ShowWindow(pad_, SW_SHOWNOACTIVATE);
        movePad();
        moving_ = true;
    }
    void checkFullscreen() {
        std::wstring who;
        const bool fs = cfg_.hideFullscreen && fullscreenOn(mon_, &who);
        if (fs != !!(sleep_ & S_FULLSCREEN)) { log(L"полный экран: %d %s", fs, who.c_str()); setSleep(S_FULLSCREEN, fs); }
    }
    void checkSoon() {           // игры меняют размер окна не сразу: проверяем сейчас и ещё дважды, потом тишина
        checkFullscreen();
        SetTimer(view_, T_CHECK1, 400, nullptr);
        SetTimer(view_, T_CHECK2, 2000, nullptr);
    }
    void buildBlocks() {
        for (auto& b : blocks_) b->stop();
        blocks_.clear();
        { std::lock_guard g(qm_); queue_.clear(); }
        drag_ = nullptr;
        for (auto& n : cfg_.blocks)
            if (auto it = blockRegistry().find(n); it != blockRegistry().end()) blocks_.push_back(it->second(*this));
    }
    void reload() {
        cfg_.load();
        if (!sleep_) goSleep();
        buildBlocks();
        if (!sleep_) wake();
        checkFullscreen();
    }

    // ---------- мышь ----------
    void setOpen(bool on) {
        if (open_ == on || sleep_) return;
        open_ = on;
        if (on) { toastOn_ = false; KillTimer(view_, T_TOAST); } else clearMouse();
        relayout();
    }
    void clearMouse() {
        drag_ = nullptr;
        for (auto& b : blocks_) for (auto& z : b->zones) z.over = z.down = false;
    }
    D2D1_POINT_2F toCanvas(LPARAM lp) const {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(pad_, &p);
        return {(p.x - px_) / scale_, (p.y - py_) / scale_};
    }
    Zone* zoneAt(D2D1_POINT_2F p) {
        if (!open_) return nullptr;
        for (auto& b : blocks_) {
            if (b->panelHeight() <= 0) continue;
            for (auto& z : b->zones) if (z.on && contains(z.r, p.x, p.y)) return &z;
        }
        return nullptr;
    }
    static float frac(const Zone& z, float x) { return clamp01((x - z.r.left) / width(z.r)); }

    LRESULT pad(UINT m, WPARAM wp, LPARAM lp) {
        switch (m) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_ARROW)); return TRUE;
        case WM_MOUSEMOVE: {
            if (!tracking_) {
                TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, pad_, 0};
                tracking_ = TrackMouseEvent(&t);
                KillTimer(view_, T_CLOSE);
                if (!open_ && cfg_.hover) SetTimer(view_, T_OPEN, 110, nullptr);
            }
            const auto p = toCanvas(lp);
            if (drag_) { drag_->drag(frac(*drag_, p.x), false); return 0; }
            Zone* hit = zoneAt(p);
            for (auto& b : blocks_) for (auto& z : b->zones)
                if (z.over != (&z == hit)) { z.over = &z == hit; animate(); }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            KillTimer(view_, T_OPEN);
            for (auto& b : blocks_) for (auto& z : b->zones) if (z.over) { z.over = false; animate(); }
            if (open_ && !drag_) SetTimer(view_, T_CLOSE, 320, nullptr);
            return 0;
        case WM_LBUTTONDOWN: {
            if (!open_) { KillTimer(view_, T_OPEN); setOpen(true); return 0; }
            const auto p = toCanvas(lp);
            if (Zone* z = zoneAt(p)) {
                z->down = true;
                SetCapture(pad_);
                if (z->drag) { drag_ = z; z->drag(frac(*z, p.x), false); }
                animate();
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            const auto p = toCanvas(lp);
            Zone* fire = nullptr;
            if (drag_) { auto* z = drag_; drag_ = nullptr; z->drag(frac(*z, p.x), true); }
            for (auto& b : blocks_) for (auto& z : b->zones) {
                if (z.down && z.click && z.on && contains(z.r, p.x, p.y)) fire = &z;
                z.down = false;
            }
            if (GetCapture() == pad_) ReleaseCapture();
            animate();
            if (fire) { auto f = fire->click; f(); }
            POINT c; GetCursorPos(&c);           // отпустили ползунок уже за краем острова
            if (open_ && WindowFromPoint(c) != pad_) SetTimer(view_, T_CLOSE, 320, nullptr);
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (drag_) { auto* z = drag_; clearMouse(); z->drag(frac(*z, z->r.left), false); animate(); }
            return 0;
        case WM_MOUSEWHEEL:
            for (auto& b : blocks_) if (b->wheel(GET_WHEEL_DELTA_WPARAM(wp))) break;
            return 0;
        case WM_RBUTTONUP: showMenu(); return 0;
        case WM_PAINT: ValidateRect(pad_, nullptr); return 0;
        }
        return DefWindowProcW(pad_, m, wp, lp);
    }

    // ---------- трей ----------
    void tray(DWORD op) {
        NOTIFYICONDATAW n{sizeof n};
        n.hWnd = view_; n.uID = 1;
        n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        n.uCallbackMessage = WM_TRAY;
        n.hIcon = (HICON)LoadImageW(inst_, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
        wcscpy_s(n.szTip, L"Остров");
        Shell_NotifyIconW(op, &n);
    }
    void showMenu() {
        if (menu_) return;
        menu_ = true;
        enum { HOVER = 1, BARS, FULLSCR, ONLYYA, HIDE, AUTORUN, EDIT, RELOAD, QUIT, SCALE = 100, MON = 300 };
        HMENU m = CreatePopupMenu(), sz = CreatePopupMenu(), mn = CreatePopupMenu();
        auto add = [](HMENU h, int id, const std::wstring& t, bool on = false) { AppendMenuW(h, MF_STRING | (on ? MF_CHECKED : 0), id, t.c_str()); };
        for (int s : {85, 100, 115, 130, 150}) add(sz, SCALE + s - 85, std::to_wstring(s) + L"%", cfg_.scale == s);
        std::vector<std::wstring> mons{L""};
        add(mn, MON, L"Основной", cfg_.monitor.empty());
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR h, HDC, LPRECT, LPARAM lp) -> BOOL {
            MONITORINFOEXW mi{}; mi.cbSize = sizeof mi;
            if (GetMonitorInfoW(h, &mi)) ((std::vector<std::wstring>*)lp)->push_back(mi.szDevice);
            return TRUE;
        }, (LPARAM)&mons);
        for (size_t i = 1; i < mons.size(); ++i) {
            DEVMODEW dm{}; dm.dmSize = sizeof dm;
            EnumDisplaySettingsW(mons[i].c_str(), ENUM_CURRENT_SETTINGS, &dm);
            add(mn, MON + (int)i, std::to_wstring(dm.dmPelsWidth) + L"×" + std::to_wstring(dm.dmPelsHeight) + L"  " + mons[i].substr(4), cfg_.monitor == mons[i]);
        }
        add(m, HIDE, sleep_ & S_HIDDEN ? L"Показать остров" : L"Скрыть остров");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        add(m, HOVER, L"Раскрывать при наведении", cfg_.hover);
        add(m, BARS, L"Живой эквалайзер", cfg_.bars);
        add(m, ONLYYA, L"Только приложение Яндекс Музыка", cfg_.onlyYandex);
        add(m, FULLSCR, L"Прятаться в полном экране", cfg_.hideFullscreen);
        AppendMenuW(m, MF_POPUP, (UINT_PTR)sz, L"Размер");
        AppendMenuW(m, MF_POPUP, (UINT_PTR)mn, L"Монитор");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        add(m, EDIT, L"Открыть файл настроек");
        add(m, RELOAD, L"Перечитать настройки");
        add(m, AUTORUN, L"Запускать вместе с Windows", autostartEnabled());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        add(m, QUIT, L"Выход");
        POINT p; GetCursorPos(&p);
        SetForegroundWindow(view_);  // без этого меню не закрывается по клику мимо
        const int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, view_, nullptr);
        PostMessageW(view_, WM_NULL, 0, 0);
        DestroyMenu(m);
        menu_ = false;
        if (open_) SetTimer(view_, T_CLOSE, 320, nullptr);
        bool save = true;
        if (id == HIDE) { setSleep(S_HIDDEN, !(sleep_ & S_HIDDEN)); save = false; }
        else if (id == HOVER) cfg_.hover = !cfg_.hover;
        else if (id == BARS) cfg_.bars = !cfg_.bars;
        else if (id == ONLYYA) cfg_.onlyYandex = !cfg_.onlyYandex;
        else if (id == FULLSCR) cfg_.hideFullscreen = !cfg_.hideFullscreen;
        else if (id == AUTORUN) { setAutostart(!autostartEnabled()); save = false; }
        else if (id == EDIT) { ShellExecuteW(nullptr, L"open", cfg_.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL); save = false; }
        else if (id == RELOAD) { reload(); save = false; }
        else if (id == QUIT) { DestroyWindow(view_); return; }
        else if (id >= MON) cfg_.monitor = mons[id - MON];
        else if (id >= SCALE) cfg_.scale = id - SCALE + 85;
        else save = false;
        if (save) { cfg_.save(); reload(); }
    }

    LRESULT view(UINT m, WPARAM wp, LPARAM lp) {
        if (m == msgTaskbar_ && m) { tray(NIM_ADD); return 0; }
        if (m == msgShell_ && m) {
            if (wp == 53 || wp == 54) checkSoon();   // окно вошло в полный экран / вышло из него
            return 0;
        }
        switch (m) {
        case WM_POST: {
            std::vector<std::function<void()>> q;
            { std::lock_guard g(qm_); q.swap(queue_); }
            for (auto& f : q) f();
            return 0;
        }
        case WM_TIMER:
            if (wp == T_TICK) {
                if (sleep_) { KillTimer(view_, T_TICK); return 0; }
                onTick();
                return 0;
            }
            KillTimer(view_, wp);
            if (wp == T_OPEN) setOpen(true);
            else if (wp == T_CLOSE) {
                POINT p; GetCursorPos(&p);
                if (!menu_ && !pinned_ && WindowFromPoint(p) != pad_) setOpen(false);
            }
            else if (wp == T_TOAST) { toastOn_ = false; relayout(); }
            else if (wp == T_CHECK1 || wp == T_CHECK2) checkFullscreen();
            return 0;
        case WM_TRAY:
            if (LOWORD(lp) == WM_RBUTTONUP) showMenu();
            else if (LOWORD(lp) == WM_LBUTTONUP) setSleep(S_HIDDEN, !(sleep_ & S_HIDDEN));
            return 0;
        case WM_BAR:
            if (wp == ABN_FULLSCREENAPP) checkSoon();
            return 0;
        case WM_PIN: pinned_ = wp != 0; setOpen(pinned_); return 0;
        case WM_SHOWUP: setSleep(S_HIDDEN, false); return 0;
        case WM_DISPLAYCHANGE: case WM_DPICHANGED:
            if (!sleep_) { goSleep(); wake(); } else pickMonitor();
            checkSoon();
            return 0;
        case WM_POWERBROADCAST:
            if (wp == PBT_POWERSETTINGCHANGE) {
                auto* s = (POWERBROADCAST_SETTING*)lp;
                if (s->PowerSetting == GUID_CONSOLE_DISPLAY_STATE) setSleep(S_DISPLAY, *(DWORD*)s->Data == 0);
            } else if (wp == PBT_APMPOWERSTATUSCHANGE && !sleep_) {
                for (auto& b : blocks_) b->powerChanged();
            }
            return TRUE;
        case WM_WTSSESSION_CHANGE:
            if (wp == WTS_SESSION_LOCK) setSleep(S_LOCKED, true);
            if (wp == WTS_SESSION_UNLOCK) { setSleep(S_LOCKED, false); checkSoon(); }
            return 0;
        case WM_NCHITTEST: return HTTRANSPARENT;
        case WM_PAINT: ValidateRect(view_, nullptr); return 0;
        case WM_DESTROY: quit_ = true; return 0;
        }
        return DefWindowProcW(view_, m, wp, lp);
    }

    static App* self_;
    static LRESULT CALLBACK viewProc(HWND h, UINT m, WPARAM w, LPARAM l) {
        return self_ && self_->view_ == h ? self_->view(m, w, l) : DefWindowProcW(h, m, w, l);
    }
    static LRESULT CALLBACK padProc(HWND h, UINT m, WPARAM w, LPARAM l) {
        return self_ && self_->pad_ == h ? self_->pad(m, w, l) : DefWindowProcW(h, m, w, l);
    }
    static void CALLBACK onForeground(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) { self_->checkSoon(); }
};
App* App::self_ = nullptr;

int App::run(HINSTANCE inst, bool logOn) {
    inst_ = inst; logOn_ = logOn; self_ = this;
    QueryPerformanceFrequency(&freq_);
    cfg_.load();

    // Тёмное меню, как в остальной системе.
    if (HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
        if (auto mode = (int(WINAPI*)(int))GetProcAddress(ux, MAKEINTRESOURCEA(135))) mode(2);

    WNDCLASSEXW c{sizeof c};
    c.hInstance = inst;
    c.lpfnWndProc = viewProc; c.lpszClassName = kClass;
    RegisterClassExW(&c);
    c.lpfnWndProc = padProc; c.lpszClassName = kPadClass;
    c.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassExW(&c);
    const DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED;
    view_ = CreateWindowExW(ex | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP, kClass, L"Остров", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    pad_ = CreateWindowExW(ex, kPadClass, L"Остров", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    SetLayeredWindowAttributes(view_, 0, 255, LWA_ALPHA);
    SetLayeredWindowAttributes(pad_, 0, 1, LWA_ALPHA);  // почти невидимо, но мышь ловит

    buildBlocks();
    wake();

    // Всё ниже - события; опроса нет.
    msgTaskbar_ = RegisterWindowMessageW(L"TaskbarCreated");
    msgShell_ = RegisterWindowMessageW(L"SHELLHOOK");
    RegisterShellHookWindow(view_);
    APPBARDATA ab{sizeof ab};
    ab.hWnd = view_; ab.uCallbackMessage = WM_BAR;
    SHAppBarMessage(ABM_NEW, &ab);
    HWINEVENTHOOK hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, onForeground, 0, 0,
                                         WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    HPOWERNOTIFY pn = RegisterPowerSettingNotification(view_, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
    WTSRegisterSessionNotification(view_, NOTIFY_FOR_THIS_SESSION);
    tray(NIM_ADD);
    checkFullscreen();

    bool wasMoving = false;
    MSG msg;
    while (!quit_) {
        if ((!moving_ && !part_) || sleep_) {               // покой: поток спит до следующего события
            if (GetMessageW(&msg, nullptr, 0, 0) <= 0) break;
            DispatchMessageW(&msg);
        }
        while (!quit_ && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (quit_ || sleep_) { moving_ = wasMoving = part_ = false; continue; }
        if (moving_) {
            if (!wasMoving) { animFrames_ = frames_; animStart_ = GetTickCount64(); animCpu_ = cpuMs(); }
            frame(!wasMoving);                  // Present внутри ждёт vsync
            if (!moving_ && logOn_ && frames_ - animFrames_ > 8)
                log(L"анимация: %llu кадров за %llu мс, процессор %.1f мс", frames_ - animFrames_, GetTickCount64() - animStart_, cpuMs() - animCpu_);
            wasMoving = moving_;
            part_ = false;
            if (!moving_) scheduleTick();
        } else if (part_) {
            part_ = false;
            draw(&dirty_);
        }
    }
    tray(NIM_DELETE);
    SHAppBarMessage(ABM_REMOVE, &ab);
    UnhookWinEvent(hook);
    UnregisterPowerSettingNotification(pn);
    for (auto& b : blocks_) b->stop();
    blocks_.clear();
    gfx_.destroy();
    DestroyWindow(pad_);
    return 0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int) {
    CreateMutexW(nullptr, TRUE, L"LittmarzIslandSingle");
    const bool quit = wcsstr(cmd, L"--quit") != nullptr;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND h = FindWindowW(kClass, nullptr)) PostMessageW(h, quit ? WM_CLOSE : WM_SHOWUP, 0, 0);
        return 0;
    }
    if (quit) return 0;
    CO_MTA_USAGE_COOKIE ck;
    CoIncrementMTAUsage(&ck);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    static App app;
    ExitProcess(app.run(inst, wcsstr(cmd, L"--log") != nullptr));
}
