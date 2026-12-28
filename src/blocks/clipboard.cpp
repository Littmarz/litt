// Буфер: последние скопированные тексты и файлы. Только в памяти: после выхода из программы ничего не остаётся.
#include "../block.h"
#include <shlobj.h>

namespace {
struct Clip {
    std::wstring text;                  // скопированный текст
    std::vector<std::wstring> files;    // или список файлов
    std::wstring title, time;           // что показывать
    bool same(const Clip& o) const { return text == o.text && files == o.files; }
};
// Живут отдельно от блока: он пересоздаётся при каждой смене настроек.
std::vector<Clip> items;
DWORD lastSeq = 0;

struct OpenBoard {                      // буфер часто занят тем, кто только что скопировал
    bool ok;
    explicit OpenBoard(HWND w) : ok(OpenClipboard(w)) {}
    ~OpenBoard() { if (ok) CloseClipboard(); }
};
}

class ClipboardBlock : public Block {
public:
    explicit ClipboardBlock(Host& h) : Block(h) { if (!h.cfg().clips) items.clear(); }
    ~ClipboardBlock() override { stop(); }
    const wchar_t* page() override { return L"карман"; }
    bool section() override { return true; }
    void pageClosed() override { copied_ = 0; first_ = 0; }

    void start() override {
        if (!host.cfg().clips || wnd_) return;
        static const ATOM cls = [] {
            WNDCLASSW c{};
            c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = LITT_NAME(L"LittClips");
            return RegisterClassW(&c);
        }();
        wnd_ = CreateWindowExW(0, MAKEINTATOM(cls), L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!wnd_) return;
        SetWindowLongPtrW(wnd_, GWLP_USERDATA, (LONG_PTR)this);
        AddClipboardFormatListener(wnd_);
        if (lastSeq && lastSeq != GetClipboardSequenceNumber()) later();   // скопировали, пока остров спал
        lastSeq = GetClipboardSequenceNumber();                            // то, что лежало до запуска, не трогаем
    }
    void stop() override {
        if (!wnd_) return;
        RemoveClipboardFormatListener(wnd_);
        DestroyWindow(wnd_);
        wnd_ = nullptr;
    }

    float panelHeight() override { return kHead + (items.empty() ? 22.f : shown() * kRow); }
    void layout(Rect r) override {
        const size_t n = shown();
        first_ = std::min(first_, items.size() - n);
        zones.resize(1 + n * 2);
        zones[0].r = rectWH(r.right - 76, r.top, 76, 26);
        zones[0].on = !items.empty();
        zones[0].click = [this] { items.clear(); items.shrink_to_fit(); copied_ = 0; first_ = 0; host.relayout(); };
        for (size_t i = 0; i < n; ++i) {
            const float y = r.top + kHead + i * kRow;
            zones[1 + i * 2].r = {r.left - 8, y, r.right - 24, y + kRow};
            zones[1 + i * 2].click = [this, k = first_ + i] { take(k); };
            zones[2 + i * 2].r = {r.right - 24, y, r.right + 8, y + kRow};
            zones[2 + i * 2].click = [this, k = first_ + i] { if (k < items.size()) items.erase(items.begin() + k); copied_ = 0; host.relayout(); };
        }
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        g.text(L"Скопированное", {r.left, r.top, r.right - 80, r.top + 26}, 14, fade(theme::text, a), Align::Left, theme::ui, 600);
        if (items.empty()) {
            const bool on = host.cfg().clips;
            g.text(on ? L"Здесь появится то, что ты скопируешь." : L"Выключено: правый клик, «Помнить скопированное».", rectWH(r.left, r.top + kHead, width(r), 20), 12, fade(theme::dim, a));
            return;
        }
        g.text(L"очистить", zones[0].r, 11, fade(theme::accent, a * (.8f + .2f * zones[0].hover)), Align::Right, theme::mono);
        for (size_t i = 0; 2 + i * 2 < zones.size() && first_ + i < items.size(); ++i) {
            const auto& it = items[first_ + i];
            const float y = r.top + kHead + i * kRow, row = zones[1 + i * 2].hover, del = zones[2 + i * 2].hover, any = std::max(row, del);
            const bool done = copied_ && !(first_ + i);
            g.fill({r.left - 8, y, r.right + 8, y + kRow - 1}, 8, fade(theme::over(.07f), a * any));
            const std::wstring side = done ? L"в буфере" : it.time;
            const float w = g.textWidth(side, 10.5f, theme::mono);
            g.text(side, {r.right - w - 2, y, r.right, y + kRow - 1}, 10.5f, fade(done ? theme::accent : theme::faint, a * (done ? 1 : 1 - any)), Align::Right, theme::mono);
            if (!done) g.icon(Icon::Cross, r.right - 8, y + kRow / 2, 15, fade(theme::text, a * any * (.4f + .6f * del)));
            g.text(it.title, {r.left, y, r.right - std::max(w, 24.f) - 10, y + kRow - 1}, 12.5f, fade(it.files.empty() ? theme::text : theme::accent, a * .92f));
        }
        drawScroll(g, {r.left, r.top + kHead + 4, r.right, r.bottom - 4}, first_, shown(), items.size(), a);
    }
    bool wheel(int d) override {
        const size_t n = shown();
        if (items.size() <= n) return false;
        if (d < 0 && first_ + n < items.size()) ++first_;
        if (d > 0 && first_ > 0) --first_;
        host.relayout();
        return true;
    }
    UINT tick(bool) override { const ULONGLONG n = GetTickCount64(); return copied_ ? (copied_ > n ? (UINT)(copied_ - n) : 1) : 0; }
    void onTick() override { copied_ = 0; host.animate(); }

private:
    static constexpr float kHead = 32, kRow = 28;
    size_t shown() const {              // сколько строк влезает под заметками
        const int fit = std::max(3, (int)((host.room(const_cast<ClipboardBlock*>(this)) - kHead) / kRow));
        return std::min(items.size(), (size_t)fit);
    }
    size_t first_ = 0;                  // прокрутка
    static constexpr size_t kMax = 10, kMaxText = 200000;
    static constexpr UINT_PTR kTimer = 1;
    HWND wnd_{};
    int tries_ = 0;
    ULONGLONG copied_ = 0;              // до какого момента показывать "в буфере"

    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (auto* me = (ClipboardBlock*)GetWindowLongPtrW(h, GWLP_USERDATA)) {
            if (m == WM_CLIPBOARDUPDATE) { me->later(); return 0; }
            if (m == WM_TIMER) { KillTimer(h, kTimer); me->read(); return 0; }
        }
        return DefWindowProcW(h, m, w, l);
    }
    void later() { tries_ = 0; SetTimer(wnd_, kTimer, 80, nullptr); }   // программы пишут в буфер в несколько приёмов, ждём конца

    // Менеджеры паролей помечают скопированное особыми форматами: такое не запоминаем и даже не читаем.
    static bool secret() {
        static const UINT skip = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"), ignore = RegisterClipboardFormatW(L"Clipboard Viewer Ignore"),
                          allowed = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
        if (IsClipboardFormatAvailable(skip) || IsClipboardFormatAvailable(ignore)) return true;
        if (!IsClipboardFormatAvailable(allowed)) return false;
        HANDLE h = GetClipboardData(allowed);
        const auto* v = h && GlobalSize(h) >= sizeof(DWORD) ? (const DWORD*)GlobalLock(h) : nullptr;
        const bool no = !v || !*v;
        if (v) GlobalUnlock(h);
        return no;
    }
    void read() {
        DWORD pid = 0;                      // это мы сами вернули строку или скопировали заметку
        GetWindowThreadProcessId(GetClipboardOwner(), &pid);
        if (pid == GetCurrentProcessId()) { lastSeq = GetClipboardSequenceNumber(); return; }
        Clip c;
        {
            OpenBoard b(wnd_);
            if (!b.ok) { if (++tries_ < 8) SetTimer(wnd_, kTimer, 120, nullptr); return; }
            lastSeq = GetClipboardSequenceNumber();
            if (secret()) return;
            if (HANDLE h = GetClipboardData(CF_HDROP)) {
                const UINT n = DragQueryFileW((HDROP)h, 0xFFFFFFFF, nullptr, 0);
                for (UINT i = 0; i < n && i < 2000; ++i) {
                    std::wstring p(DragQueryFileW((HDROP)h, i, nullptr, 0), 0);
                    DragQueryFileW((HDROP)h, i, p.data(), (UINT)p.size() + 1);
                    c.files.push_back(p);
                }
            } else if (HANDLE t = GetClipboardData(CF_UNICODETEXT)) {
                if (const auto* s = (const wchar_t*)GlobalLock(t)) {
                    const size_t n = wcsnlen(s, GlobalSize(t) / sizeof(wchar_t));
                    if (n <= kMaxText) c.text.assign(s, n);
                    GlobalUnlock(t);
                }
            }
        }
        describe(c);
        if (c.title.empty()) return;        // картинки, пустота и слишком длинное
        add(std::move(c));
    }
    static void describe(Clip& c) {
        if (!c.files.empty()) {
            const auto& f = c.files[0];
            const size_t p = f.find_last_of(L'\\', f.size() > 1 ? f.size() - 2 : 0);
            c.title = p == std::wstring::npos ? f : f.substr(p + 1);
            if (c.files.size() > 1) c.title += L" и ещё " + std::to_wstring(c.files.size() - 1);
        }
        for (wchar_t ch : c.text) {
            const bool gap = iswspace(ch) || ch < 32;
            if (gap && (c.title.empty() || c.title.back() == L' ')) continue;
            c.title += gap ? L' ' : ch;
            if (c.title.size() >= 120) break;
        }
        SYSTEMTIME t; GetLocalTime(&t);
        wchar_t b[16]; swprintf_s(b, L"%d:%02d", t.wHour, t.wMinute);
        c.time = b;
    }
    void add(Clip c) {
        std::erase_if(items, [&](auto& x) { return x.same(c); });
        items.insert(items.begin(), std::move(c));
        if (items.size() > kMax) items.resize(kMax);
        copied_ = 0;
        if (host.isOpen()) host.relayout();
    }

    static bool put(UINT format, const void* data, size_t bytes) {
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
        void* p = h ? GlobalLock(h) : nullptr;
        if (!p) { if (h) GlobalFree(h); return false; }
        memcpy(p, data, bytes);
        GlobalUnlock(h);
        if (SetClipboardData(format, h)) return true;
        GlobalFree(h);
        return false;
    }
    void take(size_t i) {
        if (i >= items.size() || !wnd_) return;
        const Clip c = items[i];
        {
            OpenBoard b(wnd_);
            if (!b.ok) return;
            EmptyClipboard();
            bool ok;
            if (c.files.empty()) ok = put(CF_UNICODETEXT, c.text.c_str(), (c.text.size() + 1) * sizeof(wchar_t));
            else {
                DROPFILES d{sizeof d};
                d.fWide = TRUE;
                std::string raw((const char*)&d, sizeof d);
                for (auto& f : c.files) raw.append((const char*)f.c_str(), (f.size() + 1) * sizeof(wchar_t));
                raw.append(sizeof(wchar_t), 0);
                ok = put(CF_HDROP, raw.data(), raw.size());
                const DWORD copy = DROPEFFECT_COPY;      // даже если файл вырезали, вставка его скопирует, а не перенесёт
                put(RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT), &copy, sizeof copy);
            }
            if (!ok) return;
        }
        items.erase(items.begin() + i);
        items.insert(items.begin(), c);
        copied_ = GetTickCount64() + 1600;
        first_ = 0;
        host.relayout();
    }
};
REGISTER_BLOCK(clipboard, ClipboardBlock)
