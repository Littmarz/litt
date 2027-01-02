// Остров: окна, цикл кадров, сон, трей. Содержимое живёт в blocks/.
#include "link.h"
#include "backdrop.h"
#include <thread>
#include "block.h"
#include "fullscreen.h"
#include "media.h"
#include "menu.h"
#include "theme.h"
#include <commdlg.h>
#include <dwmapi.h>
#include <array>
#include <mutex>
#include <shellscalingapi.h>
#include <wtsapi32.h>

std::map<std::wstring, BlockFactory>& blockRegistry() { static std::map<std::wstring, BlockFactory> r; return r; }

#ifdef LITT_LAB
void labPhones(int what);                // gadgets.cpp: выдуманные наушники
#endif
namespace {
constexpr float kPanelW = 384, kPadX = 16, kPadY = 12, kGap = 4, kPillH = 32, kTabsH = 26;
constexpr float kPageH = 320, kSplit = 10;                          // потолок высоты вкладки и черта между разделами
constexpr float kCanvasW = 480, kMargin = 26;                       // поле холста под тень и отскок
constexpr UINT WM_POST = WM_APP + 1, WM_TRAY = WM_APP + 2, WM_BAR = WM_APP + 3, WM_SHOWUP = WM_APP + 4,
               WM_PIN = WM_APP + 5;                                // для проверок: держать раскрытым без мыши
enum { T_TICK = 1, T_OPEN, T_CLOSE, T_TOAST, T_CHECK1, T_CHECK2, T_CHECK3, T_MSG, T_BACK, T_BACK2, T_DIAG };
enum : unsigned { S_FULLSCREEN = 1, S_HIDDEN = 2, S_DISPLAY = 4, S_LOCKED = 8 };
const wchar_t* kClass = LITT_NAME(L"LittView");
const wchar_t* kPadClass = LITT_NAME(L"LittPad");
// Вкладок не больше трёх: новое ищет место в этих или обходится без вкладки.
struct Tab { const wchar_t *key, *page, *title; };
const Tab kTabs[] = {{L"player", L"плеер", L"Плеер"}, {L"study", L"учёба", L"Учёба"}, {L"pocket", L"карман", L"Карман"}};
}

class App : public Host {
public:
    int run(HINSTANCE inst, bool log);
    Gfx& gfx() override { return gfx_; }
    Settings& cfg() override { return cfg_; }
    bool isOpen() override { return open_; }
    bool quiet() override { return video_; }
    void input(Block* owner, std::wstring hint, std::function<bool(const std::wstring&)> done, bool multi = false) override {
        if (typer_ != owner || hint_ != hint) {
            stash();
            typer_ = owner; hint_ = std::move(hint);
            typed_ = std::move(drafts_[draftKey(owner, hint_)]);
            drafts_.erase(draftKey(owner, hint_));
            caret_ = typed_.size(); boxScroll_ = 0;
        }
        multi_ = multi;
        typeDone_ = std::move(done);
        parked_ = false;
        grabFocus();
        animate();
    }
    void submitInput(Block* owner) override { if (typing(owner)) { parked_ = false; submit(); } }
    void cancelInput(Block* owner) override { if (typing(owner)) { typer_ = nullptr; parked_ = false; typed_.clear(); caret_ = 0; typeDone_ = nullptr; } }
    void draft(Block* owner, const std::wstring& hint, const std::wstring& text) override { drafts_[draftKey(owner, hint)] = text; }
    std::wstring typed(Block* owner) override { return typing(owner) ? typed_ : L""; }
    bool typing(Block* owner) override { return typer_ && typer_ == owner; }
    void show(Block* b) override {
        if (sleep_) return;
        setOpen(true);
        for (size_t i = 0; i < pages_.size(); ++i) if (pages_[i] == b->page()) setPage(i);
    }
    void close() override { setOpen(false); }
    void leave() override { focus_ = false; setOpen(false); }
    void drawInput(Rect r, float size, float a) override {
        if (typed_.empty()) gfx_.text(hint_, {r.left + 5, r.top, r.right, r.bottom}, size, fade(theme::faint, a));
        std::wstring s = typed_;
        for (auto& c : s) if (c == L'\n') c = L' ';
        // Длинный текст сдвигаем так, чтобы курсор был виден.
        size_t from = 0;
        const size_t at = std::min(caret_, s.size());
        while (from < at && gfx_.textWidth(s.substr(from, at - from), size) > width(r) - 6) ++from;
        if (!s.empty()) gfx_.text(s.substr(from), r, size, fade(parked_ ? theme::dim : theme::text, a));
        if (parked_) return;                // лежит черновик, продолжить можно кликом
        const float w = std::min(gfx_.textWidth(s.substr(from, at - from), size), width(r) - 6), cy = (r.top + r.bottom) / 2;
        gfx_.fill({r.left + w + 1, cy - size * .65f, r.left + w + 2.5f, cy + size * .65f}, .7f, fade(theme::accent, a));
    }
    void drawInputBox(Rect r, float size, float a) override {
        if (typed_.empty()) { gfx_.paragraph(hint_, {r.left + 1, r.top, r.right, r.bottom}, size, fade(theme::faint, a)); boxScroll_ = 0; }
        const float w = width(r);
        if (!parked_) {                     // окно поля едет за курсором
            const Rect c = gfx_.caret(typed_, size, w, caret_);
            if (c.bottom - boxScroll_ > height(r)) boxScroll_ = c.bottom - height(r);
            if (c.top < boxScroll_) boxScroll_ = c.top;
        }
        boxScroll_ = std::clamp(boxScroll_, 0.f, std::max(0.f, gfx_.paragraphHeight(typed_, size, w) - height(r)));
        if (!typed_.empty()) gfx_.paragraph(typed_, r, size, fade(parked_ ? theme::dim : theme::text, a), boxScroll_);
        if (parked_) return;
        const Rect c = gfx_.caret(typed_, size, w, caret_);
        const float y = r.top + c.top - boxScroll_;
        if (y >= r.top - 1 && y + height(c) <= r.bottom + 1) gfx_.fill({r.left + c.left, y + 1, r.left + c.left + 1.5f, y + height(c) - 1}, .7f, fade(theme::accent, a));
    }
    float inputHeight(Block* owner, float size, float w) override { return gfx_.paragraphHeight(typing(owner) && !typed_.empty() ? typed_ : hint_, size, w); }
    float room(Block* me) override {
        float h = kPageH;
        bool first = true;
        for (auto& b : blocks_) {
            if (!*b->page() || !visible(*b)) continue;
            const float own = b.get() == me ? 0.f : b->panelHeight();
            if (b.get() != me && own <= 0) continue;   // спрятанный блок места не занимает
            if (b->section() && !first) h -= kSplit;
            if (own > 0) h -= own + kGap;
            first = false;
        }
        return h;
    }
    bool onChip(Block* b) override { return cfg_.chipAll || chip_ == b || b->pinnedChip(); }
    void animate() override { moving_ = true; }
    void invalidate(Rect r) override {
        if (!part_) { dirty_ = r; part_ = true; return; }
        dirty_ = {std::min(dirty_.left, r.left), std::min(dirty_.top, r.top), std::max(dirty_.right, r.right), std::max(dirty_.bottom, r.bottom)};
    }
    void relayout() override { layoutDirty_ = true; moving_ = true; }
    void toast(float w, int ms, std::function<void(Rect, float)> d, bool tall) override {
        if (sleep_ || open_ || msgOn_) return;
        toast_ = std::move(d); toastW_ = w; toastTall_ = tall; toastOn_ = true;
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
    bool toastOn_ = false, toastTall_ = false;
    float toastW_ = 0, toastA_ = 0;
    // Сообщение от оболочки: показать, сжаться в кружок и отдать его каплей к часам. Саму каплю рисует оболочка.
    enum { NoMsg, Shown, Ball };
    int msgOn_ = NoMsg;
    link_::Message msg_;
    HWND msgFrom_ = nullptr;
    ComPtr<ID2D1Bitmap1> msgIcon_;
    float msgW_ = 0, msgA_ = 0, ball_ = 0;
    unsigned sleep_ = 0;
    Zone* drag_ = nullptr;
    std::vector<std::wstring> pages_;   // вкладки раскрытого вида
    std::vector<Zone> tabs_;
    size_t page_ = 0;
    float pageT_ = 1, tabX_ = 0;        // появление вкладки и положение подсветки
    int pageDir_ = 1;
    ULONGLONG closedAt_ = 0;
    UINT closeDelay_ = 320;
    HWND full_ = nullptr;               // полноэкранное окно на мониторе острова
    bool video_ = false, asking_ = false;
    MenuWindow popup_;                  // меню по правому клику
    Block* chip_ = nullptr;             // кого показывает свёрнутый вид
    Block* typer_ = nullptr;            // кто сейчас принимает текст
    bool parked_ = false;               // остров закрыли посреди ввода: текст лежит и ждёт
    bool focus_ = false;                // клавиатура сейчас у острова
    std::map<std::wstring, std::wstring> drafts_;   // тексты остальных полей, которые бросили на полпути
    std::wstring typed_, hint_;
    size_t caret_ = 0;                  // курсор в typed_
    bool multi_ = false;
    float boxScroll_ = 0;
    std::function<bool(const std::wstring&)> typeDone_;
    HWND before_ = nullptr;             // кому вернуть фокус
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
        if (_wfopen_s(&f, (exeDir() + L"\\litt.log").c_str(), L"a, ccs=UTF-8") || !f) return;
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
    HWND top() const { return popup_.shown() ? popup_.window() : HWND_TOPMOST; }   // открытое меню остаётся выше острова
    void place() {
        MONITORINFO mi{sizeof mi};
        GetMonitorInfoW(mon_, &mi);
        const int w = (int)std::ceil(kCanvasW * scale_), h = (int)std::ceil(canvasH_ * scale_);
        px_ = (mi.rcMonitor.left + mi.rcMonitor.right - w) / 2 + (int)(cfg_.offset * scale_);
        // Верх считаем от края монитора: чужая верхняя полоса (оболочка с панелью) острову не мешает, он встаёт с ней в линию.
        // Под панелью задач Windows, перенесённой наверх (Start11 и подобные), остаёмся, как раньше.
        py_ = taskbarOnTop(mon_, mi.rcMonitor) ? mi.rcWork.top : mi.rcMonitor.top;
        SetWindowPos(view_, top(), px_, py_, w, h, SWP_NOACTIVATE | SWP_NOREDRAW);
    }
    static bool taskbarOnTop(HMONITOR mon, const RECT& m) {
        for (auto cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"})
            for (HWND h = nullptr; (h = FindWindowExW(nullptr, h, cls, nullptr));) {
                RECT r;
                if (!IsWindowVisible(h) || !GetWindowRect(h, &r) || MonitorFromWindow(h, MONITOR_DEFAULTTONULL) != mon) continue;
                if (r.top <= m.top && r.right - r.left > r.bottom - r.top) return true;   // горизонтальная полоса у верхнего края
            }
        return false;
    }
    Rect shape() const {
        const float cx = kCanvasW / 2, t = cfg_.top + y_.v;
        return {cx - w_.v / 2, t, cx + w_.v / 2, t + h_.v};
    }
    void movePad() {            // сразу ставим конечную форму, а не двигаем окно каждый кадр
        const float w = w_.target, h = h_.target;
        const int x = px_ + (int)std::lround((kCanvasW - w) / 2 * scale_), y = py_ + (int)std::lround(cfg_.top * scale_);
        const int pw = (int)std::lround(w * scale_), ph = (int)std::lround(h * scale_), r = (int)std::lround(radius(h) * 2 * scale_);
        SetWindowPos(pad_, top(), x, y, pw, ph, SWP_NOACTIVATE | SWP_NOREDRAW);
        SetWindowRgn(pad_, CreateRoundRectRgn(0, 0, pw + 1, ph + 1, r, r), FALSE);
    }
    static float radius(float h) { return std::min(h / 2, 26.f); }

    bool onPage(Block& b) const { return !*b.page() || (page_ < pages_.size() && pages_[page_] == b.page()); }
    Block* alone() const { for (auto& b : blocks_) if (b->alone()) return b.get(); return nullptr; }
    bool visible(Block& b) const {      // блок попросил остаться на вкладке один
        if (Block* a = alone()) return a == &b;
        if (!onPage(b)) return false;
        if (*b.page() && !b.solo()) for (auto& o : blocks_) if (o->solo() && onPage(*o)) return false;
        return true;
    }
    // Обходит видимые блоки сверху вниз: общие, полоса вкладок, блоки вкладки. Возвращает нижний край.
    template <class F> float eachPanel(F f) {
        const float x = (kCanvasW - kPanelW) / 2 + kPadX, w = kPanelW - kPadX * 2;
        float y = cfg_.top + kPadY;
        for (int common = 1; common >= 0; --common) {
            bool first = true;
            for (auto& b : blocks_) {
                if (!visible(*b) || !*b->page() != !!common) continue;
                const float h = b->panelHeight();
                if (h <= 0) continue;
                if (b->section() && !first) y += kSplit;
                first = false;
                f(*b, rectWH(x, y, w, h));
                y += h + kGap;
            }
            if (common && pages_.size() > 1 && !alone()) {
                const float tw = w / pages_.size();
                for (size_t i = 0; i < tabs_.size(); ++i) tabs_[i].r = rectWH(x + i * tw, y + 1, tw, kTabsH - 4);
                y += kTabsH + kGap;
            }
        }
        return y - kGap;
    }
    template <class F> void eachZone(F f) {
        for (auto& z : tabs_) f(z);
        for (auto& b : blocks_) for (auto& z : b->zones) f(z);
    }
    void setPage(size_t i) {
        if (i == page_ || i >= pages_.size()) return;
        if (typer_) parked_ = true;
        for (auto& b : blocks_) if (*b->page() && onPage(*b) && !unfinished(*b)) b->pageClosed();
        pageDir_ = i > page_ ? 1 : -1;
        page_ = i;
        pageT_ = 0;
        for (auto& b : blocks_) for (auto& z : b->zones) z.over = z.down = false;
        relayout();
    }
    // ---------- ввод и черновики ----------
    static std::wstring draftKey(Block* b, const std::wstring& hint) { return std::wstring(b->page()) + L"|" + hint; }
    bool unfinished(Block& b) const { return b.busy() || typer_ == &b; }
    bool busyHere() { for (auto& b : blocks_) if (onPage(*b) && b->busy()) return true; return false; }
    void put(const std::wstring& s) {    // вставить у курсора, сколько влезет
        const size_t room = (multi_ ? 20000 : 900) - std::min(typed_.size(), multi_ ? (size_t)20000 : (size_t)900);
        typed_.insert(caret_, s.substr(0, room));
        caret_ += std::min(s.size(), room);
    }
    void stash() {                       // отложить текущий текст, чтобы его поле могло продолжить потом
        if (typer_ && !typed_.empty()) drafts_[draftKey(typer_, hint_)] = typed_;
        typer_ = nullptr; parked_ = false; typed_.clear(); caret_ = 0; typeDone_ = nullptr;
    }
    void grabFocus() {
        KillTimer(view_, T_CLOSE);
        if (focus_) return;
        const HWND was = GetForegroundWindow();
        if (was != pad_) before_ = was;
        SetForegroundWindow(pad_);
        SetFocus(pad_);
        focus_ = GetForegroundWindow() == pad_;
    }
    void dropFocus() {
        if (!focus_) return;
        focus_ = false;                  // раньше, чем придёт WM_KILLFOCUS: это мы сами
        if (GetForegroundWindow() == pad_ && IsWindow(before_)) SetForegroundWindow(before_);
    }
    void syncFocus() {
        if (open_ && ((typer_ && !parked_) || busyHere())) { grabFocus(); return; }
        dropFocus();
        if (open_ && !tracking_) SetTimer(view_, T_CLOSE, 1200, nullptr);
    }
    void submit() {
        Block* who = typer_;
        const std::wstring text = typed_, hint = hint_;
        auto fn = std::move(typeDone_);
        typer_ = nullptr; typeDone_ = nullptr; typed_.clear(); caret_ = 0;
        if (!text.empty() && fn && !fn(text) && !typer_) { typer_ = who; hint_ = hint; typed_ = text; caret_ = text.size(); typeDone_ = std::move(fn); }  // не подошло - правим дальше
        syncFocus();
        animate();
    }
    void cancelAll() {                   // Esc: всё недоделанное на этой вкладке забыть
        if (Block* a = alone()) {        // командная строка: Esc прячет сразу, даже если мышь над островом
            cancelInput(a);
            a->pageClosed();
            setOpen(false);
            return;
        }
        if (typer_) cancelInput(typer_);
        for (auto& b : blocks_) if (onPage(*b) && b->busy()) b->pageClosed();
        syncFocus();
        if (open_ && !tracking_) SetTimer(view_, T_CLOSE, 150, nullptr);
        relayout();
    }

    void layout() {
        layoutDirty_ = false;
        panelH_ = eachPanel([](Block& b, Rect r) { b.layout(r); }) + kPadY - cfg_.top;
        // Панель стала выше холста (добавили блок) - холст подрастает.
        if (const float need = cfg_.top + panelH_ + kMargin; need > canvasH_) { canvasH_ = need; place(); rebuildGfx(); }
        chip_ = nullptr;
        for (auto& b : blocks_) if (b->chipRank() > (chip_ ? chip_->chipRank() : 0)) chip_ = b.get();
        float cw = 20;
        for (auto& b : blocks_) if (onChip(b.get())) for (Side s : {Side::Left, Side::Center, Side::Right}) cw += b->chipWidth(s);
        cw = std::max(cw, 48.f);
        const float tw = open_ ? kPanelW : msgOn_ == Shown ? msgW_ : msgOn_ == Ball ? kPillH : toastOn_ ? toastW_ : cw, th = open_ ? panelH_ : msgOn_ == Shown || !msgOn_ && toastOn_ && toastTall_ ? kMsgH : kPillH;
        if (open_ && th < h_.target - 1 && tracking_) closeDelay_ = 2500;  // панель сжалась под курсором: не торопимся закрывать
        if (tw != w_.target || th != h_.target) { w_.target = tw; h_.target = th; movePad(); }
        moving_ = true;
    }

    // ---------- цвет под окно ----------
    // Развёрнутое окно красит остров в свой цвет, как полосу оболочки. Читаем, только когда сменилось окно, его размер или заголовок.
    HWINEVENTHOOK sizeHook_ = nullptr;
    DWORD sizeTid_ = 0;
    HWND front_ = nullptr, backOf_ = nullptr;
    bool zoomed_ = false, tinted_ = false, reading_ = false;
    UINT32 back_ = 0;
    ULONGLONG backAt_ = 0;
    void backLater(UINT ms) { if (cfg_.adapt && !sleep_) SetTimer(view_, T_BACK, ms, nullptr); }
    // Окно сменилось: первый взгляд быстрый, но может застать на экране ещё прошлое окно. Второй, когда новое уже дорисовано, поправит.
    void backTwice(UINT ms) { backLater(ms); if (cfg_.adapt && !sleep_) SetTimer(view_, T_BACK2, ms + 700, nullptr); }
    void watchFront() {                      // разворачивание видно только по движению окна: слушаем поток активного
        const HWND f = cfg_.adapt ? GetForegroundWindow() : nullptr;
        DWORD pid = 0;
        DWORD tid = f ? GetWindowThreadProcessId(f, &pid) : 0;
        if (pid == GetCurrentProcessId()) return;
        front_ = f; zoomed_ = f && IsZoomed(f);
        if (tid == sizeTid_) return;
        if (sizeHook_) UnhookWinEvent(sizeHook_);
        sizeTid_ = tid;
        sizeHook_ = !tid ? nullptr : SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_NAMECHANGE, nullptr, [](HWINEVENTHOOK, DWORD e, HWND h, LONG obj, LONG, DWORD, DWORD) {
            if (obj != OBJID_WINDOW || h != self_->front_) return;
            if (e == EVENT_OBJECT_NAMECHANGE) {          // другая вкладка браузера; бегущий заголовок чаще раза в три секунды читать не заставит
                const ULONGLONG gone = GetTickCount64() - self_->backAt_;
                if (self_->zoomed_) self_->backLater(gone < 3000 ? (UINT)(3100 - gone) : 500);
            } else if (const bool z = IsZoomed(h) && !IsIconic(h); z != self_->zoomed_) { self_->zoomed_ = z; self_->backTwice(z ? 380 : 30); }
        }, pid, tid, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    void readBack() {
        if (!cfg_.adapt || sleep_) return;
        if (reading_) { backLater(200); return; }
        reading_ = true;
        backAt_ = GetTickCount64();
        const int x = px_ + (int)(kCanvasW / 2 * scale_), y = py_ + (int)((cfg_.top + kPillH / 2) * scale_);
        std::thread([this, mon = mon_, x, y, k = scale_] {
            const auto r = backdrop::read(mon, x, y, k);
            post([this, r] {
                reading_ = false;
                if (!cfg_.adapt || sleep_) return;
                log(L"фон: %d %06x", (int)r.got, r.color);
                if (r.got == backdrop::Got::Hidden && r.window == backOf_) return;      // закрыли на минуту: прежний цвет верен
                const bool on = r.got == backdrop::Got::Ok;
                backOf_ = on ? r.window : nullptr;
                if (on == tinted_ && (!on || r.color == back_)) return;
                tinted_ = on; back_ = r.color;
                applyTheme(true);
            });
        }).detach();
    }
    void setAdapt() {
        cfg_.save();
        watchFront();
        if (cfg_.adapt) { readBack(); return; }
        KillTimer(view_, T_BACK); KillTimer(view_, T_BACK2);
        tinted_ = false; backOf_ = nullptr;
        applyTheme(true);
    }

    // ---------- сообщение ----------
    static constexpr float kMsgH = 60;
    bool takeMsg(HWND from, const COPYDATASTRUCT* c) {
        link_::Message m;
        if (sleep_ || open_ || video_ || menu_ || msgOn_ == Ball || !cfg_.popups || !IsWindow(from) || !link_::unpack(c, m)) return false;
        endMsg(true);
        msg_ = std::move(m); msgFrom_ = from; msgIcon_.Reset();
        const float text = std::max(gfx_.textWidth(msg_.title, 13.5f, theme::ui, 600) + 14 + gfx_.textWidth(msg_.app, 11.5f), gfx_.textWidth(msg_.text, 12.5f));
        msgW_ = std::clamp(56 + text + 22, 230.f, kPanelW);
        msgOn_ = Shown; ball_ = 0; toastOn_ = false;
        KillTimer(view_, T_TOAST); KillTimer(view_, T_OPEN);
        SetTimer(view_, T_MSG, 3800, nullptr);
        keepOnTop();
        relayout();
        PostMessageW(view_, WM_NULL, 0, 0);      // WM_COPYDATA разбирается внутри GetMessage, сам он от этого не возвращается
        return true;
    }
    void endMsg(bool tell) {                 // показ кончился без капли
        if (!msgOn_) return;
        msgOn_ = NoMsg;
        KillTimer(view_, T_MSG);
        if (tell) PostMessageW(msgFrom_, link_::WM_GONE, msg_.id, 0);
        relayout();
    }
    void handDrop() {                        // кружок готов: с этого места его подхватывает оболочка
        const Rect r = shape();
        const ColorF& b = theme::bg;
        const UINT32 rgb = (UINT32)std::lround(b.r * 255) << 16 | (UINT32)std::lround(b.g * 255) << 8 | (UINT32)std::lround(b.b * 255);
        const int x = px_ + (int)std::lround((r.left + r.right) / 2 * scale_), y = py_ + (int)std::lround((r.top + r.bottom) / 2 * scale_);
        PostMessageW(msgFrom_, link_::WM_DROP, (WPARAM)std::lround(height(r) * scale_) << 32 | rgb, (LPARAM)((ULONGLONG)msg_.id << 32 | (DWORD)MAKELONG(x, y)));
        msgOn_ = NoMsg;
        relayout();
    }
    void drawMsg(Rect r, float a) {
        if (!msgIcon_ && msg_.size) msgIcon_ = gfx_.bitmap(msg_.size, msg_.size, msg_.px.data());
        const float b = smooth(ball_), s = lerp(28, 18, b), cx = lerp(r.left + 30, (r.left + r.right) / 2, b), cy = (r.top + r.bottom) / 2;
        if (msgIcon_) gfx_.image(msgIcon_.Get(), rectWH(cx - s / 2, cy - s / 2, s, s), 0, a);
        else gfx_.circle(cx, cy, s * .32f, fade(theme::accent, a));
        const float t = a * clamp01(1 - ball_ * 2.5f), l = r.left + 56, e = r.left + msgW_ - 20;       // раскладка сразу под конечную ширину, форма её открывает
        if (t <= .003f) return;
        const bool two = !msg_.text.empty();
        const float aw = gfx_.textWidth(msg_.app, 11.5f) + 2, y = two ? cy - 19 : cy - 10;
        gfx_.text(msg_.title, {l, y, std::max(l, e - aw - 10), y + 20}, 13.5f, fade(theme::text, t), Align::Left, theme::ui, 600);
        gfx_.text(msg_.app, {e - aw, y, e, y + 20}, 11.5f, fade(theme::dim, t), Align::Right);
        if (two) gfx_.text(msg_.text, {l, cy + 1, e, cy + 20}, 12.5f, fade(theme::dim, t));
    }

    // ---------- кадр ----------
    bool step(float dt) {
        bool mv = false;
        mv |= w_.step(dt, open_ ? .40f : .34f, open_ ? .76f : .86f);
        mv |= h_.step(dt, open_ ? .40f : .34f, open_ ? .76f : .9f);
        mv |= y_.step(dt, .5f, .72f);
        mv |= approach(o_, open_ ? 1.f : 0.f, dt, open_ ? 11.f : 17.f);
        mv |= approach(toastA_, toastOn_ && !open_ ? 1.f : 0.f, dt, 12.f);
        mv |= approach(msgA_, msgOn_ && !open_ ? 1.f : 0.f, dt, msgOn_ ? 11.f : 20.f);
        if (msgOn_ || !msgA_) mv |= approach(ball_, msgOn_ == Ball ? 1.f : 0.f, dt, msgOn_ ? 13.f : 1000.f);
        if (msgOn_ == Ball && w_.v < kPillH + 1.5f && h_.v < kPillH + 1.5f) { ball_ = 1; handDrop(); mv = true; }
        mv |= approach(pageT_, 1.f, dt, 13.f);
        mv |= approach(tabX_, (float)page_, dt, 16.f);
        for (auto& b : blocks_) mv |= b->step(dt);
        if (theme::step(dt)) { mv = true; if (popup_.shown()) popup_.poke(); }
        eachZone([&](Zone& z) {
            mv |= approach(z.hover, z.over && z.on ? 1.f : 0.f, dt, 16);
            mv |= approach(z.press, z.down ? 1.f : 0.f, dt, z.down ? 30.f : 14.f);
        });
        return mv;
    }

    void drawPanel(float a) {
        const float k = .94f + .06f * o_, cx = kCanvasW / 2;
        const auto base = D2D1::Matrix3x2F::Scale(k, k, {cx, (float)cfg_.top}) * D2D1::Matrix3x2F::Translation(0, (1 - o_) * -6 + y_.v);
        const float pt = smooth(pageT_);
        bool first = true;
        eachPanel([&](Block& b, Rect r) {
            const bool common = !*b.page();
            gfx_.dc()->SetTransform(common ? base : D2D1::Matrix3x2F::Translation(pageDir_ * 16 * (1 - pt), 0) * base);
#ifdef LITT_LAB
            static const std::wstring skip = [] { wchar_t v[256] = L""; GetEnvironmentVariableW(L"LITT_SKIP", v, 256); return L"," + std::wstring(v) + L","; }();
            if (skip.find(L"," + b.name + L",") == std::wstring::npos)
#endif
            b.drawPanel(r, common ? a : a * pt);
            if (common) return;
            if (b.section() && !first) gfx_.fill({r.left, r.top - 8, r.right, r.top - 7}, 0, theme::over(.07f * a * pt));
            first = false;
        });
        gfx_.dc()->SetTransform(base);
        if (pages_.size() > 1 && !alone()) {
            const Rect f = tabs_[0].r, l = tabs_.back().r;
            const float tw = width(f);
            gfx_.fill({f.left, f.top, l.right, l.bottom}, 8, theme::over(.045f * a));
            gfx_.fill(inflate(rectWH(f.left + tabX_ * tw, f.top, tw, height(f)), -2), 6.5f, theme::over(.10f * a));
            for (size_t i = 0; i < tabs_.size(); ++i) {
                const float on = clamp01(1 - std::fabs(tabX_ - i));
                gfx_.text(pages_[i], tabs_[i].r, 11, fade(theme::text, a * lerp(.5f + .25f * tabs_[i].hover, 1.f, on)), Align::Center, theme::mono);
            }
        }
        gfx_.dc()->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    void drawChips(Rect line, float a) {
        float lw = 0, cw = 0, rw = 0;
        for (auto& b : blocks_) if (onChip(b.get())) { lw += b->chipWidth(Side::Left); cw += b->chipWidth(Side::Center); rw += b->chipWidth(Side::Right); }
        float lx = line.left + 8, rx = line.right - 8 - rw, mx = (lx + lw + rx) / 2 - cw / 2;
        gfx_.baseline((line.top + line.bottom) / 2 + 4.3f);   // время, пара и проценты на одной линии
        for (auto& b : blocks_)
            for (Side s : {Side::Left, Side::Center, Side::Right}) {
                const float w = onChip(b.get()) ? b->chipWidth(s) : 0;
                if (w <= 0) continue;
                float& x = s == Side::Left ? lx : s == Side::Center ? mx : rx;
                b->drawChip(s, {x, line.top, x + w, line.bottom}, a);
                x += w;
            }
        gfx_.baseline(0);
    }
    void draw(const Rect* part = nullptr) {
        if (!gfx_.begin(scale_, part)) return;
        const Rect r = shape();
        const float rad = radius(height(r));
        // Кусочек целиком внутри свёрнутого острова: тень, скругление и рамка не нужны.
        if (part && !o_ && !toastA_ && !msgA_ && contains(r, part->left, part->top) && contains(r, part->right, part->bottom)) {
            gfx_.dc()->Clear(theme::bg);
            drawChips({r.left, r.top, r.right, r.top + kPillH}, 1);
            finish();
            return;
        }
#ifdef LITT_LAB
        static const bool noShadow = GetEnvironmentVariableW(L"LITT_NO_SHADOW", nullptr, 0) > 0;   // опыт: без тени
        if (!noShadow)
#endif
        for (int i = 0; i < 12; ++i) {          // мягкая тень
            const float k = 1 - i / 12.f;
            gfx_.stroke(inflate(r, i + .5f), rad + i, ColorF(0, 0, 0, (.07f + .10f * o_) * k * k), 1.4f);
        }
        gfx_.fill(r, rad, theme::bg);
        gfx_.pushClip(r, rad);
        const float pa = smooth((o_ - .25f) / .75f), ca = smooth(1 - o_ * 2.6f);
        const float ma = ca * smooth(msgA_), rest = ca * smooth(1 - msgA_ * 1.6f), ta = rest * smooth(toastA_), chips = rest * smooth(1 - toastA_ * 1.6f);
        const Rect line{r.left, r.top, r.right, r.top + kPillH};
        if (pa > .003f) drawPanel(pa);
        if (chips > .003f) drawChips(line, chips);
        if (toast_ && ta > .003f) toast_(toastTall_ ? r : line, ta);
        if (ma > .003f) drawMsg(r, ma);
        gfx_.popClip();
        gfx_.stroke(inflate(r, -.5f), rad - .5f, theme::over(.085f));

        finish();
    }
    void finish() {
        ++frames_;
        if (const HRESULT hr = gfx_.end(); FAILED(hr)) { log(L"видеоустройство потеряно %08x", hr); rebuildGfx(); moving_ = true; }
    }

#ifdef LITT_LAB
    // Замеры пробной сборки: время работы кадра без Present, отклик на ввод, что будит в покое, запуск.
    struct Perf {
        std::vector<float> work;     // мс на кадр без Present, за текущую анимацию
        std::vector<std::array<float, 4>> parts;   // раскладка, шаг, отрисовка, промахи - по кадрам
        double tl = 0, ts = 0;
        double present = 0;          // сумма Present за анимацию
        double begin = 0;            // сумма ожидания буфера
        int misses = 0;              // промахи кэша раскладок за анимацию
        double inputAt = 0;          // когда пришёл ввод, ещё без ответа кадром
        const wchar_t* input = L"";
        bool shown = false;
        std::map<std::wstring, int> wakes;
    } perf_;
    static double qms() { LARGE_INTEGER n, f; QueryPerformanceCounter(&n); QueryPerformanceFrequency(&f); return n.QuadPart * 1000.0 / f.QuadPart; }
    void mark(const wchar_t* what) { const double n = qms(); if (!perf_.inputAt || n - perf_.inputAt > 300) { perf_.inputAt = n; perf_.input = what; } }   // ввод без ответа кадром старше 300 мс не в счёт
    void perfFrame(double t0) {
        const double total = qms() - t0;
        const double wait = gfx_.presentMs + gfx_.beginMs;   // Present и ожидание буфера - это темп экрана, а не работа
        perf_.work.push_back((float)std::max(0.0, total - wait));
        perf_.parts.push_back({(float)perf_.tl, (float)perf_.ts, (float)std::max(0.0, total - wait - perf_.tl - perf_.ts), (float)gfx_.misses});
        perf_.begin += gfx_.beginMs; gfx_.beginMs = 0;
        perf_.tl = perf_.ts = 0;
        perf_.present += gfx_.presentMs;
        perf_.misses += gfx_.misses;
        gfx_.presentMs = 0; gfx_.misses = 0;
        if (perf_.inputAt) { log(L"[perf] отклик (%s): %.2f мс до показанного кадра", perf_.input, qms() - perf_.inputAt); perf_.inputAt = 0; }
        if (!perf_.shown) {
            perf_.shown = true;
            FILETIME c, x, k, u; GetProcessTimes(GetCurrentProcess(), &c, &x, &k, &u);
            FILETIME now; GetSystemTimePreciseAsFileTime(&now);
            const double ms = ((((ULONGLONG)now.dwHighDateTime << 32) | now.dwLowDateTime) - (((ULONGLONG)c.dwHighDateTime << 32) | c.dwLowDateTime)) / 1e4;
            log(L"[perf] запуск: первый кадр через %.1f мс после старта процесса", ms);
        }
    }
    void perfAnim() {
        auto& v = perf_.work;
        if (v.empty()) return;
        std::vector<float> s = v;
        std::sort(s.begin(), s.end());
        const float p95 = s[std::min(s.size() - 1, (size_t)(s.size() * .95))], med = s[s.size() / 2];
        log(L"[perf] анимация %zu кадров: работа медиана %.2f, p95 %.2f, макс %.2f мс; Present в среднем %.2f мс (ожидание буфера %.2f); промахов раскладок %d; процессор на кадр %.2f мс",
            s.size(), med, p95, s.back(), perf_.present / s.size(), perf_.begin / s.size(), perf_.misses, (cpuMs() - animCpu_) / s.size());
        const size_t i = std::max_element(v.begin(), v.end()) - v.begin();
        if (i < perf_.parts.size()) { auto& q = perf_.parts[i]; log(L"[perf]   худший кадр №%zu: раскладка %.2f, шаг %.2f, отрисовка %.2f мс, промахов %.0f", i + 1, q[0], q[1], q[2], q[3]); }
        v.clear(); perf_.parts.clear(); perf_.present = 0; perf_.begin = 0; perf_.misses = 0;
    }
    void perfWake(const MSG& m) {
        wchar_t k[64];
        if (m.message == WM_TIMER) { wchar_t c[32] = L""; GetClassNameW(m.hwnd, c, 32); swprintf_s(k, L"таймер %s#%llu", c, (unsigned long long)m.wParam); }
        else swprintf_s(k, L"сообщение %04x", m.message);
        ++perf_.wakes[k];
    }
    void perfDump() {
        std::wstring s;
        for (auto& [k, n] : perf_.wakes) s += L" " + k + L"=" + std::to_wstring(n) + L";";
        log(L"[perf] пробуждения:%s", s.empty() ? L" нет" : s.c_str());
        perf_.wakes.clear();
    }
#endif
    void frame(bool fresh) {
#ifdef LITT_LAB
        const double t0 = qms();
        struct Done { App* a; double t; ~Done() { a->perfFrame(t); } } done{this, t0};
#endif
        LARGE_INTEGER n; QueryPerformanceCounter(&n);
        const float dt = fresh ? 1 / 120.f : std::min((n.QuadPart - last_.QuadPart) / (float)freq_.QuadPart, .05f);
        last_ = n;
#ifdef LITT_LAB
        double tq = qms();
        if (layoutDirty_) layout();
        perf_.tl = qms() - tq; tq = qms();
        moving_ = step(dt);
        perf_.ts = qms() - tq;
#else
        if (layoutDirty_) layout();
        moving_ = step(dt);
#endif
        draw();
        // Перед покоем нужен ещё один целый кадр, чтобы оба буфера совпали.
        if (!moving_) draw();
    }
    void scheduleTick() {        // один ленивый таймер на весь остров, только если он кому-то нужен
        const ULONGLONG now = GetTickCount64();
        for (auto& b : blocks_) { const UINT t = !open_ || onPage(*b) ? b->tick(open_) : 0; b->due = t ? now + t : 0; }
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
        msgIcon_.Reset();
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
        endMsg(true);
        msgA_ = ball_ = 0; msgIcon_.Reset();
        for (UINT t : {T_TICK, T_OPEN, T_CLOSE, T_TOAST}) KillTimer(view_, t);
        if (typer_) parked_ = true;          // черновик переживает сон
        dropFocus();
        if (open_) closedAt_ = GetTickCount64();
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
        canvasH_ = cfg_.top + 404.f + kMargin;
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
        backTwice(300);
    }
    void checkFullscreen() {
        const HWND f = cfg_.hideFullscreen ? fullscreenOn(mon_) : nullptr;
        if (f != full_) { full_ = f; setVideo(false); asking_ = false; }
        if (!f) { setSleep(S_FULLSCREEN, false); return; }
        if (video_ || asking_) return;
        std::wstring exe;
        const FullKind kind = cfg_.overVideo ? fullscreenKind(f, exe) : FullKind::Game;
        if (kind == FullKind::Browser) {        // браузер на весь экран: видео или нет, знает медиасессия
            asking_ = true;
            browserPlaying(exe, [this, f, exe](bool yes) {
                post([this, f, exe, yes] {
                    if (f != full_ || !asking_) return;
                    asking_ = false;
                    log(L"полный экран: %s, видео: %d", exe.c_str(), yes);
                    setVideo(yes);
                    setSleep(S_FULLSCREEN, !yes);
                });
            });
            return;
        }
        if (!(sleep_ & S_FULLSCREEN)) log(L"полный экран: %s", exe.c_str());
        setVideo(kind == FullKind::VideoPlayer);
        setSleep(S_FULLSCREEN, kind == FullKind::Game);
    }
    void setVideo(bool on) {
        if (video_ == on) return;
        video_ = on;
        if (sleep_) return;
        if (on) { setOpen(false); SetWindowPos(view_, top(), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); movePad(); }
        relayout();
    }
    // Остров topmost, но Windows иногда оставляет его под обычными окнами (замечено после перезапуска Проводника).
    // Проверка только по событиям: если выше острова лежит видимое обычное окно и задевает его, поднимаем остров обратно.
    // Чужие topmost-окна не трогаем и с ними за верх не спорим.
    void keepOnTop() {
        if (sleep_ || !IsWindowVisible(view_)) return;
        RECT me;
        if (!GetWindowRect(pad_, &me)) return;
        for (HWND h = GetWindow(view_, GW_HWNDPREV); h; h = GetWindow(h, GW_HWNDPREV)) {
            if (h == pad_ || h == popup_.window() || !IsWindowVisible(h) || IsIconic(h)) continue;
            if (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) continue;
            int cloaked = 0;
            DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
            RECT r, x;
            if (cloaked || !GetWindowRect(h, &r) || !IntersectRect(&x, &r, &me)) continue;
            wchar_t cls[64] = L"";
            GetClassNameW(h, cls, 64);
            log(L"остров оказался под обычным окном %s, поднимаю", cls);
#ifdef LITT_LAB
            zlog(L"keepOnTop нашёл перекрытие");
#endif
            SetWindowPos(pad_, top(), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            SetWindowPos(view_, pad_, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);   // сразу под площадкой
            return;
        }
    }
    void checkSoon() {           // игры меняют размер окна не сразу: проверяем сейчас и ещё дважды, потом тишина
        checkFullscreen();
        keepOnTop();
        SetTimer(view_, T_CHECK1, 400, nullptr);
        SetTimer(view_, T_CHECK2, 2000, nullptr);
        SetTimer(view_, T_CHECK3, 8000, nullptr);  // видео часто запускают уже после входа в полный экран
    }
    bool tabOff(const std::wstring& page) const {
        for (auto& t : kTabs) if (page == t.page) return std::find(cfg_.tabs.begin(), cfg_.tabs.end(), t.key) == cfg_.tabs.end();
        return false;
    }
    void buildBlocks() {
        for (auto& b : blocks_) b->stop();
        stash();
        chip_ = nullptr;
        blocks_.clear();
        { std::lock_guard g(qm_); queue_.clear(); }
        reading_ = false;                     // ответ про фон мог пропасть вместе с очередью
        drag_ = nullptr;
        for (size_t i = cfg_.blocks.size(); i-- > 0;)  // одно имя - один блок
            if (std::find(cfg_.blocks.begin(), cfg_.blocks.begin() + i, cfg_.blocks[i]) != cfg_.blocks.begin() + i) cfg_.blocks.erase(cfg_.blocks.begin() + i);
        for (auto& n : cfg_.blocks)
            if (n == L"launcher" && !cfg_.apps) continue;   // приложения выключены в меню
            else if (auto it = blockRegistry().find(n); it != blockRegistry().end()) blocks_.push_back(it->second(*this));
        std::erase_if(blocks_, [&](auto& b) { return tabOff(b->page()); });
        std::stable_partition(blocks_.begin(), blocks_.end(), [](auto& b) { return b->first(); });
        pages_.clear();
        for (auto& n : cfg_.blocks)          // порядок вкладок - как в blocks=
            for (auto& b : blocks_) if (*b->page() && b->name == n && std::find(pages_.begin(), pages_.end(), b->page()) == pages_.end()) pages_.push_back(b->page());
        page_ = 0; tabX_ = 0;
        tabs_.assign(pages_.size(), {});
        for (size_t i = 0; i < tabs_.size(); ++i) tabs_[i].click = [this, i] { setPage(i); };
    }
    void reload() {
        cfg_.load();
        applyTheme(true);
        if (!sleep_) goSleep();
        full_ = nullptr; video_ = asking_ = false;
        buildBlocks();
        if (!sleep_) wake();
        checkFullscreen();
        watchFront();
    }

    // ---------- мышь ----------
    void setOpen(bool on) {
        if (open_ == on || sleep_) return;
        open_ = on;
        closeDelay_ = 320;
        if (on) {
            endMsg(true);
            keepOnTop();
            toastOn_ = false;
            KillTimer(view_, T_TOAST);
            const ULONGLONG away = GetTickCount64() - closedAt_;
            bool keep = false;                   // недоделанное ждёт на своём месте, но не вечно
            for (auto& b : blocks_) if (onPage(*b) && unfinished(*b)) { if (away < 30 * 60000) keep = true; else { if (typing(b.get())) stash(); b->pageClosed(); } }
            if (away > 10000 && page_ && !keep) { page_ = 0; tabX_ = 0; pageT_ = 1; }  // давно закрыт - начинаем с плеера
        } else {
            closedAt_ = GetTickCount64();
            if (typer_) parked_ = true;
            for (auto& b : blocks_) b->closed();
            dropFocus();
            for (auto& b : blocks_) if (onPage(*b) && !unfinished(*b)) b->pageClosed();
            clearMouse();
        }
        relayout();
    }
    void clearMouse() {
        drag_ = nullptr;
        eachZone([](Zone& z) { z.over = z.down = false; });
    }
    D2D1_POINT_2F toCanvas(LPARAM lp) const {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(pad_, &p);
        return {(p.x - px_) / scale_, (p.y - py_) / scale_};
    }
    Zone* zoneAt(D2D1_POINT_2F p) {
        if (!open_) return nullptr;
        for (auto& z : tabs_) if (tabs_.size() > 1 && !alone() && contains(z.r, p.x, p.y)) return &z;
        for (auto& b : blocks_) {
            if (!visible(*b) || b->panelHeight() <= 0) continue;
            for (auto& z : b->zones) if (z.on && contains(z.r, p.x, p.y)) return &z;
        }
        return nullptr;
    }
    static float frac(const Zone& z, float x) { return clamp01((x - z.r.left) / width(z.r)); }

    LRESULT pad(UINT m, WPARAM wp, LPARAM lp) {
#ifdef LITT_LAB
        if (m == WM_MOUSEMOVE) mark(L"движение мыши");
        else if (m == WM_LBUTTONDOWN || m == WM_LBUTTONUP) mark(L"клик");
        else if (m == WM_CHAR) mark(L"символ");
        else if (m == WM_MOUSEWHEEL) mark(L"колесо");
#endif
        switch (m) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_ARROW)); return TRUE;
        case WM_MOUSEMOVE: {
            if (msgOn_ == Shown) KillTimer(view_, T_MSG);      // читают: ждём, пока мышь уйдёт
            if (!tracking_) {
                TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, pad_, 0};
                tracking_ = TrackMouseEvent(&t);
                KillTimer(view_, T_CLOSE);
                if (!open_ && cfg_.hover && !video_ && !msgOn_) SetTimer(view_, T_OPEN, 110, nullptr);
            }
            const auto p = toCanvas(lp);
            if (drag_) { drag_->drag(frac(*drag_, p.x), false); return 0; }
            Zone* hit = zoneAt(p);
            closeDelay_ = 320;
            eachZone([&](Zone& z) { if (z.over != (&z == hit)) { z.over = &z == hit; animate(); } });
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            KillTimer(view_, T_OPEN);
            if (msgOn_ == Shown) SetTimer(view_, T_MSG, 1500, nullptr);
            eachZone([&](Zone& z) { if (z.over) { z.over = false; animate(); } });
            if (open_ && !drag_) SetTimer(view_, T_CLOSE, closeDelay_, nullptr);
            return 0;
        case WM_LBUTTONDOWN: {
            if (popup_.shown()) { popup_.close(); return 0; }
            if (msgOn_ == Shown) {               // открыть программу: щелчок был у нас, поэтому право выйти вперёд передаём оболочке
                DWORD pid = 0;
                GetWindowThreadProcessId(msgFrom_, &pid);
                AllowSetForegroundWindow(pid);
                PostMessageW(msgFrom_, link_::WM_OPEN, msg_.id, 0);
                endMsg(false);
                return 0;
            }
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
            eachZone([&](Zone& z) {
                if (z.down && z.click && z.on && contains(z.r, p.x, p.y)) fire = &z;
                z.down = false;
            });
            if (GetCapture() == pad_) ReleaseCapture();
            animate();
            if (fire) {
                auto f = fire->click;
                f();
                if (open_ && typer_ && parked_ && onPage(*typer_) && busyHere()) parked_ = false;   // вернулись к делу - вернулся и ввод
                syncFocus();
            }
            POINT c; GetCursorPos(&c);           // отпустили ползунок уже за краем острова
            if (open_ && WindowFromPoint(c) != pad_) SetTimer(view_, T_CLOSE, 320, nullptr);
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (drag_) { auto* z = drag_; clearMouse(); z->drag(frac(*z, z->r.left), false); animate(); }
            return 0;
        case WM_MOUSEWHEEL:
            if (open_) {                         // сначала список под курсором, потом остальные на вкладке
                const float my = (GET_Y_LPARAM(lp) - py_) / scale_;
                Block* under = nullptr;
                eachPanel([&](Block& b, Rect r) { if (my >= r.top && my < r.bottom) under = &b; });
                if (under && under->wheel(GET_WHEEL_DELTA_WPARAM(wp))) return 0;
                for (auto& b : blocks_) if (b.get() != under && visible(*b) && b->wheel(GET_WHEEL_DELTA_WPARAM(wp))) return 0;
            }
            for (auto& b : blocks_) if ((!open_ || !onPage(*b)) && std::wstring(b->page()) == L"плеер" && b->wheel(GET_WHEEL_DELTA_WPARAM(wp))) break;
            return 0;
        case WM_CHAR:
            if (wp == 27) { cancelAll(); return 0; }
            if (!typer_ || parked_) return 0;
            layoutDirty_ = true;                 // список под полем мог измениться от набранного
            caret_ = std::min(caret_, typed_.size());
            if (wp == 13 && multi_ && GetKeyState(VK_SHIFT) < 0) put(L"\n");   // Shift+Enter - новая строка
            else if (wp == 13 || wp == 10) submit();
            else if (wp == 8) { if (caret_) typed_.erase(--caret_, 1); }
            else if (wp == 127) { typed_.erase(0, caret_); caret_ = 0; }          // Ctrl+Backspace: всё до курсора
            else if (wp == 22) {                // Ctrl+V
                if (OpenClipboard(pad_)) {
                    std::wstring add;
                    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) if (auto* t = (const wchar_t*)GlobalLock(h)) {
                        for (; *t; ++t) {
                            if (*t == L'\r') continue;
                            if (*t == L'\n' && !multi_) break;           // в однострочное поле - только первая строка
                            add += *t < 32 && *t != L'\n' ? L' ' : *t;
                        }
                        GlobalUnlock(h);
                    }
                    CloseClipboard();
                    put(add);
                }
            } else if (wp >= 32) put(std::wstring(1, (wchar_t)wp));
            animate();
            return 0;
        case WM_KEYDOWN:
            if (!typer_ || parked_) break;
            caret_ = std::min(caret_, typed_.size());
            if (wp == VK_LEFT) { if (caret_) --caret_; }
            else if (wp == VK_RIGHT) { if (caret_ < typed_.size()) ++caret_; }
            else if (wp == VK_HOME) { while (caret_ && typed_[caret_ - 1] != L'\n') --caret_; }
            else if (wp == VK_END) { while (caret_ < typed_.size() && typed_[caret_] != L'\n') ++caret_; }
            else if (wp == VK_DELETE) { if (caret_ < typed_.size()) typed_.erase(caret_, 1); layoutDirty_ = true; }
            else break;
            animate();
            return 0;
        case WM_KILLFOCUS:                       // кликнули мимо или переключились на другое окно
            if (!focus_) return 0;
            focus_ = false;
            if (typer_) parked_ = true;
            if (!menu_) setOpen(false);
            return 0;
        case WM_RBUTTONUP: openMenu(open_ ? zoneAt(toCanvas(lp)) : nullptr, false); return 0;
        case WM_PAINT: ValidateRect(pad_, nullptr); return 0;
        }
        return DefWindowProcW(pad_, m, wp, lp);
    }

    // ---------- меню ----------
    void openMenu(const Zone* on, bool tray) {
        if (popup_.shown()) { popup_.close(); return; }
        std::vector<Menu::Row> extra;        // строки того, по чему кликнули: «Убрать из приложений», настройки предмета в лабах
        if (on && on->menuClick) { Menu::Row r; r.title = on->menu; r.action = r.danger = true; r.glyph = glyph::trash; r.act = on->menuClick; extra.push_back(r); }
        if (on && on->menuRows) on->menuRows(extra);
        KillTimer(view_, T_OPEN);
        POINT p; GetCursorPos(&p);
        float size = scale_;
        if (tray) {                          // у экрана со значком может быть свой масштаб
            UINT dx = 96, dy = 96;
            GetDpiForMonitor(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dx, &dy);
            size = dx / 96.f * cfg_.scale / 100.f;
        }
        menu_ = true;                        // пока меню открыто, остров не сворачивается и не раскрывается сам
        popup_.open(p, size, !cfg_.gpu, [this, extra](Menu& m) { fillMenu(m, extra); }, [this] {
            menu_ = false;
            if (open_) SetTimer(view_, T_CLOSE, 320, nullptr);
        });
    }
    // Настройки применяются сразу, остров при этом не закрывается.
    enum class Redo { Nothing, Blocks, Place, Full };
    void change(Redo what) {
        cfg_.save();
        if (what == Redo::Blocks) { buildBlocks(); if (!sleep_) for (auto& b : blocks_) b->start(); }
        if (what == Redo::Place) { pickMonitor(); if (!sleep_) { place(); rebuildGfx(); movePad(); } }
        if (!sleep_) relayout();
        if (what == Redo::Full) { full_ = nullptr; asking_ = false; checkFullscreen(); }
    }
    void flip(Menu::Row& r, const char* icon, const wchar_t* title, bool& v, Redo what) { r.picks.push_back({title, v, [this, &v, what] { v = !v; change(what); }, {}, icon, true}); }
    struct Screen { std::wstring first, second; bool main; };
    static std::vector<Screen> monitors() {   // имя и размер
        std::vector<Screen> v;
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR h, HDC, LPRECT, LPARAM lp) -> BOOL {
            MONITORINFOEXW mi{}; mi.cbSize = sizeof mi;
            DEVMODEW dm{}; dm.dmSize = sizeof dm;
            if (GetMonitorInfoW(h, &mi) && EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm))
                ((decltype(v)*)lp)->push_back({mi.szDevice, std::to_wstring(dm.dmPelsWidth) + L"×" + std::to_wstring(dm.dmPelsHeight), (mi.dwFlags & MONITORINFOF_PRIMARY) != 0});
            return TRUE;
        }, (LPARAM)&v);
        return v;
    }
    void fillMenu(Menu& m, const std::vector<Menu::Row>& extra) {
        m.rows.clear();
        m.title = L"Остров";
        Menu::Row line; line.kind = Menu::Row::Line;
        for (auto& x : extra) m.rows.push_back(x);
        if (!extra.empty()) m.rows.push_back(line);

        themeRows(m);
        Menu::Row adapt{L"Цвет под окно", cfg_.adapt, [this] { cfg_.adapt = !cfg_.adapt; setAdapt(); }};
        adapt.glyph = glyph::frame;
        m.rows.push_back(adapt);
        Menu::Row size{L"Размер"}, mon{L"Монитор"}, live{L"Поведение"}, what{L"Что показывать"}, tabs{L"Вкладки"}, play{L"Плеер"};
        size.glyph = glyph::size; size.kind = Menu::Row::Seg;
        for (int s : {85, 100, 115, 130, 150})
            size.picks.push_back({std::to_wstring(s), cfg_.scale == s, [this, s] { cfg_.scale = s; change(Redo::Place); }});
        m.rows.push_back(size);
        if (const auto v = monitors(); v.size() > 1) {
            mon.glyph = glyph::screens;
            for (size_t i = 0; i < v.size() && i < 3; ++i)
                mon.picks.push_back({v[i].second, cfg_.monitor == v[i].first || (cfg_.monitor.empty() && v[i].main), [this, n = v[i].first] { cfg_.monitor = n; change(Redo::Place); }});
            for (auto& p : mon.picks) if (p.on) mon.side = p.text;
            m.rows.push_back(mon);
        }
        m.rows.push_back(line);

        live.glyph = glyph::gear;
        flip(live, glyph::cursor, L"Раскрывать при наведении", cfg_.hover, Redo::Nothing);
        flip(live, glyph::expand, L"Прятаться в полном экране", cfg_.hideFullscreen, Redo::Full);
        flip(live, glyph::film, L"Оставаться поверх видео", cfg_.overVideo, Redo::Full);
        live.picks.push_back({L"Запускать с Windows", autostartEnabled(), [this] { setAutostart(!autostartEnabled()); }, {}, glyph::windows, true});
        what.glyph = glyph::layers;
        flip(what, glyph::clock, L"Время, пара и трек вместе", cfg_.chipAll, Redo::Blocks);
        flip(what, glyph::battery, L"Заряд устройств", cfg_.devices, Redo::Blocks);
        flip(what, glyph::bell, L"Всплывашки", cfg_.popups, Redo::Nothing);
        flip(what, glyph::grid, L"Приложения", cfg_.apps, Redo::Blocks);
        flip(what, glyph::bars, L"Живой эквалайзер", cfg_.bars, Redo::Nothing);
        flip(what, glyph::clip, L"Помнить скопированное", cfg_.clips, Redo::Blocks);
        tabs.glyph = glyph::tabs;
        const char* pic[] = {glyph::music, glyph::book, glyph::pocket};
        for (auto& t : kTabs)
            tabs.picks.push_back({t.title, !tabOff(t.page), [this, k = std::wstring(t.key)] { if (!std::erase(cfg_.tabs, k)) cfg_.tabs.push_back(k); change(Redo::Blocks); }, {}, pic[&t - kTabs], true});
        tabs.side = std::to_wstring(cfg_.tabs.size()) + L" из " + std::to_wstring(ARRAYSIZE(kTabs));
        play.glyph = glyph::music;
        for (auto [k, t] : {std::pair{L"yandex", L"Только ЯМ"}, {L"music", L"Музыка главнее"}, {L"any", L"Кто играет"}}) {
            play.picks.push_back({t, cfg_.players == k, [this, k] { cfg_.players = k; change(Redo::Blocks); }});
            if (cfg_.players == k) play.side = k == std::wstring(L"yandex") ? L"ЯМ" : k == std::wstring(L"music") ? L"музыка" : L"любой";
        }
        for (auto* r : {&live, &what, &tabs, &play}) m.rows.push_back(*r);
        for (auto& b : blocks_) b->menuRows(m.rows);

        const bool off = sleep_ & S_HIDDEN;
        m.foot = {{L"litt.ini", false, [this] { ShellExecuteW(nullptr, L"open", cfg_.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }, {}, glyph::file},
                    {L"Перечитать", false, [this] { reload(); }, {}, glyph::again},
                    {off ? L"Показать" : L"Скрыть", false, [this] { setSleep(S_HIDDEN, !(sleep_ & S_HIDDEN)); }, {}, off ? glyph::eye : glyph::hide},
                    {L"Выход", false, [this] { DestroyWindow(view_); }, {}, glyph::power}};
    }

    // ---------- тема ----------
    void applyTheme(bool smooth) {
        const theme::Palette own = theme::resolve(cfg_.theme, cfg_.custom);
        theme::set(tinted_ && cfg_.adapt ? theme::merged(own, back_) : own, smooth && !sleep_ && gfx_.ready());
        moving_ = true;
    }
    void themeRows(Menu& m) {
        Menu::Row row{L"Тема"};
        auto pick = [&](const wchar_t* text, const std::wstring& key, std::vector<ColorF> dots) {
            row.picks.push_back({text, cfg_.theme == key, [this, key] {
                if (key == L"custom" && cfg_.theme != L"custom") cfg_.custom = theme::target();   // свои цвета начинаются с того, что видно
                cfg_.theme = key; cfg_.saveTheme(); applyTheme(true);
            }, std::move(dots)});
            if (cfg_.theme == key) row.side = key == L"auto" ? L"как в системе" : text;
        };
        theme::Palette shared;
        const bool has = theme::readFile(theme::sharedFile(), shared);
        pick(L"Как в системе", L"auto", has ? std::vector<ColorF>{shared.panel, shared.accent} : std::vector<ColorF>{});
        for (auto& p : theme::presets) pick(p.name, p.key, {p.p.panel, p.p.accent});
        pick(L"Свои цвета", L"custom", {cfg_.custom.panel, cfg_.custom.accent});
        row.glyph = glyph::drop;
        row.dots = {theme::target().panel, theme::target().accent};
        m.rows.push_back(row);
        if (cfg_.theme != L"custom") return;
        Menu::Row own{L"Свои цвета"};
        own.glyph = glyph::gear;
        const std::pair<const wchar_t*, ColorF theme::Palette::*> keys[] = {{L"Фон", &theme::Palette::panel}, {L"Текст", &theme::Palette::text},
            {L"Подписи", &theme::Palette::dim}, {L"Акцент", &theme::Palette::accent}, {L"Внимание", &theme::Palette::warn}};
        for (auto [t, f] : keys)
            own.picks.push_back({t, false, [this, f, t] { post([this, f, t] { pickColor(f, t); }); }, {cfg_.custom.*f}});
        m.rows.push_back(own);
    }
    // Штатное окно выбора цвета Windows. Меню при этом закрывается само: фокус уходит в окно.
    void pickColor(ColorF theme::Palette::* f, const wchar_t* what) {
        static COLORREF mine[16]{};
        const ColorF c = cfg_.custom.*f;
        CHOOSECOLORW cc{sizeof cc};
        cc.rgbResult = RGB((int)std::lround(c.r * 255), (int)std::lround(c.g * 255), (int)std::lround(c.b * 255));
        cc.lpCustColors = mine;
        cc.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR | CC_ENABLEHOOK;
        static std::wstring title;
        title = L"Litt: " + std::wstring(what);
        cc.lpfnHook = [](HWND h, UINT m, WPARAM, LPARAM) -> UINT_PTR {
            if (m == WM_INITDIALOG) { SetWindowTextW(h, title.c_str()); SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); SetForegroundWindow(h); }
            return 0;
        };
        if (!ChooseColorW(&cc)) return;
        cfg_.custom.*f = ColorF(GetRValue(cc.rgbResult) / 255.f, GetGValue(cc.rgbResult) / 255.f, GetBValue(cc.rgbResult) / 255.f);
        cfg_.theme = L"custom"; cfg_.saveTheme(); applyTheme(true);
    }

    // ---------- трей ----------
    void tray(DWORD op) {
#ifdef LITT_LAB
        return;                  // пробная копия живёт без значка: она бывает на невидимом столе, а трей у пользователя на виду
#endif
        NOTIFYICONDATAW n{sizeof n};
        n.hWnd = view_; n.uID = 1;
        n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        n.uCallbackMessage = WM_TRAY;
        n.hIcon = (HICON)LoadImageW(inst_, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
        wcscpy_s(n.szTip, LITT_NAME(L"Litt"));
        Shell_NotifyIconW(op, &n);
    }
    LRESULT view(UINT m, WPARAM wp, LPARAM lp) {
        if (m == msgTaskbar_ && m) { tray(NIM_ADD); keepOnTop(); return 0; }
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
            if (wp == T_OPEN) { if (!menu_) setOpen(true); }
            else if (wp == T_CLOSE) {
                POINT p; GetCursorPos(&p);
                if (!menu_ && !pinned_ && !focus_ && !(typer_ && !parked_) && WindowFromPoint(p) != pad_) setOpen(false);
            }
            else if (wp == T_TOAST) { toastOn_ = false; relayout(); }
            else if (wp == T_BACK || wp == T_BACK2) readBack();
            else if (wp == T_MSG) { if (msgOn_ == Shown) { msgOn_ = Ball; relayout(); } }
            else if (wp == T_CHECK1 || wp == T_CHECK2 || wp == T_CHECK3) checkFullscreen();
#ifdef LITT_LAB
            else if (wp >= T_DIAG && wp < T_DIAG + 3) zlog(L"через %d мс", wp == T_DIAG ? 50 : wp == T_DIAG + 1 ? 150 : 400);
#endif
            return 0;
        case WM_TRAY:
            if (LOWORD(lp) == WM_RBUTTONUP) openMenu(nullptr, true);
            else if (LOWORD(lp) == WM_LBUTTONUP) setSleep(S_HIDDEN, !(sleep_ & S_HIDDEN));
            return 0;
        case WM_BAR:
            if (wp == ABN_FULLSCREENAPP) checkSoon();
            return 0;
#ifdef LITT_LAB
        case WM_APP + 42: labPhones((int)wp); return 0;
        case WM_APP + 40: perfDump(); return 0;
        case WM_APP + 41: {              // меню в заданной точке; wp=1 - со строками предмета лаб, wp=2 - закрыть
            if (wp == 2) { popup_.close(); return 0; }
            std::vector<Menu::Row> x;
            if (wp == 1) {
                Menu::Row n{L"Сколько лаб"}, all{L"Отметить всё сданным"}, del{L"Убрать предмет из лаб"};
                n.glyph = glyph::hash; n.kind = Menu::Row::Grid; n.side = L"6";
                for (int k = 1; k <= 16; ++k) n.picks.push_back({std::to_wstring(k), k == 6, [] {}});
                all.action = true; all.glyph = glyph::done; all.act = [] {};
                del.action = del.danger = true; del.glyph = glyph::trash; del.act = [] {};
                x = {n, all, del};
            }
            popup_.open({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}, scale_, !cfg_.gpu, [this, x](Menu& q) { fillMenu(q, x); }, [] {});
            return 0;
        }
#endif
        case WM_PIN:
#ifdef LITT_LAB
            mark(wp ? L"раскрыть" : L"закрыть");
#endif
            pinned_ = wp != 0; setOpen(pinned_); if (wp) setPage(wp - 1); return 0;
        case WM_COPYDATA: return takeMsg((HWND)wp, (const COPYDATASTRUCT*)lp);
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
    static void CALLBACK onForeground(HWINEVENTHOOK, DWORD, HWND h, LONG, LONG, DWORD, DWORD) {
#ifdef LITT_LAB
        wchar_t cls[64] = L"";
        GetClassNameW(h, cls, 64);
        self_->zlog(L"событие: активно %s (событие о %p, сейчас %p)", cls, (void*)h, (void*)GetForegroundWindow());
        for (int i = 0; i < 3; ++i) SetTimer(self_->view_, T_DIAG + i, i == 0 ? 50 : i == 1 ? 150 : 400, nullptr);
#endif
        self_->checkSoon();
        self_->watchFront();
        self_->backTwice(120);
    }
#ifdef LITT_LAB
    // Диагностика пробной копии: что лежит выше острова прямо сейчас.
    void zlog(const wchar_t* fmt, int arg) { wchar_t b[200]; swprintf_s(b, fmt, arg); zlog(b); }
    void zlog(const wchar_t* fmt, const wchar_t* a, void* p, void* q) { wchar_t b[300]; swprintf_s(b, fmt, a, p, q); zlog(b); }
    void zlog(const wchar_t* what) {
        RECT me; GetWindowRect(pad_, &me);
        std::wstring s;
        int n = 0;
        for (HWND h = GetWindow(view_, GW_HWNDPREV); h; h = GetWindow(h, GW_HWNDPREV)) {
            ++n;
            if (h == pad_ || !IsWindowVisible(h) || IsIconic(h) || GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) continue;
            RECT r, x;
            if (!GetWindowRect(h, &r) || !IntersectRect(&x, &r, &me)) continue;
            wchar_t cls[64] = L""; GetClassNameW(h, cls, 64);
            s += L" "; s += cls;
        }
        log(L"[z] %s | остров topmost %d, выше %d окон, обычные поверх:%s", what, (GetWindowLongPtrW(view_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0, n, s.empty() ? L" нет" : s.c_str());
    }
#endif
};
App* App::self_ = nullptr;

int App::run(HINSTANCE inst, bool logOn) {
    inst_ = inst; logOn_ = logOn; self_ = this;
    QueryPerformanceFrequency(&freq_);
    cfg_.load();
    applyTheme(false);

    WNDCLASSEXW c{sizeof c};
    c.hInstance = inst;
    c.lpfnWndProc = viewProc; c.lpszClassName = kClass;
    RegisterClassExW(&c);
    c.lpfnWndProc = padProc; c.lpszClassName = kPadClass;
    c.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassExW(&c);
    const DWORD ex = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED;
    view_ = CreateWindowExW(ex | WS_EX_TRANSPARENT | WS_EX_NOREDIRECTIONBITMAP, kClass, L"Litt", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    pad_ = CreateWindowExW(ex, kPadClass, L"Litt", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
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
    watchFront();
    backTwice(300);
    // Общий файл темы меняет оболочка: ловим событие папки, опроса нет.
    theme::watch([this] { post([this] { if (cfg_.theme == L"auto") applyTheme(true); }); });

    // Когда открывается тяжёлая программа, поток видеодрайвера стоял в общей очереди и кадр занимал 70 мс вместо 7. В покое остров спит.
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    bool wasMoving = false;
    MSG msg;
    while (!quit_) {
        if ((!moving_ && !part_) || sleep_) {               // покой: поток спит до следующего события
            if (GetMessageW(&msg, nullptr, 0, 0) <= 0) break;
#ifdef LITT_LAB
            perfWake(msg);
#endif
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        while (!quit_ && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (quit_ || sleep_) { moving_ = wasMoving = part_ = false; continue; }
        if (moving_) {
            if (!wasMoving) { animFrames_ = frames_; animStart_ = GetTickCount64(); animCpu_ = cpuMs(); }
            frame(!wasMoving);                  // Present внутри ждёт vsync
#ifdef LITT_LAB
            if (!moving_) perfAnim();
#endif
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
    theme::unwatch();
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
    CreateMutexW(nullptr, TRUE, LITT_NAME(L"LittSingle"));
#ifdef LITT_LAB
    if (wcsstr(cmd, L"--back")) {            // что остров прочитал бы сейчас на каждом мониторе: только итог, без картинки
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        FILE* f = nullptr;
        _wfopen_s(&f, (exeDir() + L"\\back.txt").c_str(), L"w");
        if (f) EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT r, LPARAM p) -> BOOL {
            LARGE_INTEGER a, b, q; QueryPerformanceFrequency(&q); QueryPerformanceCounter(&a);
            const auto l = backdrop::read(m, (r->left + r->right) / 2, r->top + 25, 1.15f);
            QueryPerformanceCounter(&b);
            fwprintf((FILE*)p, L"%d,%d: %d %06x %.1f ms\n", r->left, r->top, (int)l.got, l.color, (b.QuadPart - a.QuadPart) * 1000.0 / q.QuadPart);
            return TRUE;
        }, (LPARAM)f);
        if (f) fclose(f);
        return 0;
    }
#endif
    const bool quit = wcsstr(cmd, L"--quit") != nullptr;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND h = FindWindowW(kClass, nullptr)) PostMessageW(h, quit ? WM_CLOSE : WM_SHOWUP, 0, 0);
        return 0;
    }
    if (quit) return 0;
#ifndef LITT_LAB
    if (HWND old = FindWindowW(L"LittmarzIslandView", nullptr)) PostMessageW(old, WM_CLOSE, 0, 0);  // версия со старым именем
    migrateName();
#endif
    CO_MTA_USAGE_COOKIE ck;
    CoIncrementMTAUsage(&ck);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    static App app;
    ExitProcess(app.run(inst, wcsstr(cmd, L"--log") != nullptr));
}
