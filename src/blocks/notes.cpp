// Заметки: сочетание клавиш, строка, Enter. Хранится в data/notes.txt, сверху новые.
#include "../block.h"
#include <ctime>
#include <fstream>

class NotesBlock : public Block {
public:
    explicit NotesBlock(Host& h) : Block(h) { load(); }
    ~NotesBlock() override { stop(); }
    const wchar_t* page() override { return L"заметки"; }
    void pageClosed() override { gone_ = {}; first_ = 0; copied_ = 0; error_ = false; }

    // Сочетание живёт, только пока остров не спит: в играх клавиши остаются игре.
    void start() override {
        if (wnd_) return;
        static const ATOM cls = [] {
            WNDCLASSW c{};
            c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"LittNotes";
            return RegisterClassW(&c);
        }();
        wnd_ = CreateWindowExW(0, MAKEINTATOM(cls), L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!wnd_) return;
        SetWindowLongPtrW(wnd_, GWLP_USERDATA, (LONG_PTR)this);
        UINT mods = 0, key = 0;
        keyOk_ = parseKey(host.cfg().noteKey, mods, key) && RegisterHotKey(wnd_, 1, mods | MOD_NOREPEAT, key);
    }
    void stop() override {
        if (!wnd_) return;
        UnregisterHotKey(wnd_, 1);
        DestroyWindow(wnd_);
        wnd_ = nullptr;
    }

    float panelHeight() override { return kHead + kField + (items_.empty() ? 26.f : std::min(items_.size(), kShown) * kRow + (items_.size() > kShown ? 12.f : 0.f)); }
    void layout(Rect r) override {
        first_ = items_.size() > kShown ? std::min(first_, items_.size() - kShown) : 0;
        const size_t n = std::min(items_.size(), kShown);
        zones.resize(2 + n * 2);
        zones[0].r = rectWH(r.right - 76, r.top, 76, 26);
        zones[0].on = !gone_.text.empty();
        zones[0].click = [this] { bringBack(); };
        zones[1].r = rectWH(r.left - 4, r.top + kHead, width(r) + 8, 28);
        zones[1].click = [this] { type(false); };
        for (size_t i = 0; i < n; ++i) {
            const float y = r.top + kHead + kField + i * kRow;
            zones[2 + i * 2].r = {r.left - 8, y, r.right - 24, y + kRow};
            zones[2 + i * 2].click = [this, k = first_ + i] { copy(k); };
            zones[3 + i * 2].r = {r.right - 24, y, r.right + 8, y + kRow};
            zones[3 + i * 2].click = [this, k = first_ + i] { remove(k); };
        }
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        if (zones.size() < 2) return;
        g.text(L"Заметки", {r.left, r.top, r.right - 80, r.top + 26}, 14, fade(theme::text, a), Align::Left, theme::ui, 600);
        if (!gone_.text.empty()) g.text(L"вернуть", zones[0].r, 11, fade(theme::accent, a * (.8f + .2f * zones[0].hover)), Align::Right, theme::mono);
        const Rect f = zones[1].r, t{f.left + 10, f.top, f.right - 10, f.bottom};
        const bool typing = host.typing(this);
        g.fill(f, 9, fade(ColorF(1, 1, 1, typing ? .11f : .06f + .04f * zones[1].hover), a));
        if (typing) host.drawInput(t, 12.5f, a);
        else {
            g.text(L"новая заметка", t, 12.5f, fade(theme::dim, a));
            if (keyOk_) g.text(host.cfg().noteKey, t, 10.5f, fade(theme::faint, a), Align::Right, theme::mono);
        }
        const float top = r.top + kHead + kField;
        if (items_.empty() || error_) {
            g.text(error_ ? L"Не удалось сохранить: нет доступа к папке" : L"Впиши мысль и нажми Enter.", rectWH(r.left, top, width(r), 22), 12, fade(error_ ? theme::warn : theme::dim, a));
            if (items_.empty()) return;
        }
        for (size_t i = 0; i * 2 + 3 < zones.size() && first_ + i < items_.size(); ++i) {
            if (error_ && !i) continue;
            const auto& it = items_[first_ + i];
            const float y = top + i * kRow, row = zones[2 + i * 2].hover, del = zones[3 + i * 2].hover, any = std::max(row, del);
            const bool done = copied_ && copiedRow_ == first_ + i;
            g.fill({r.left - 8, y, r.right + 8, y + kRow - 1}, 8, fade(ColorF(1, 1, 1, .07f), a * any));
            const std::wstring side = done ? L"в буфере" : when(it.at);
            const float w = g.textWidth(side, 10.5f, theme::mono);
            g.text(side, {r.right - w - 2, y, r.right, y + kRow - 1}, 10.5f, fade(done ? theme::accent : theme::faint, a * (done ? 1 : 1 - any)), Align::Right, theme::mono);
            if (!done) g.icon(Icon::Cross, r.right - 8, y + kRow / 2, 15, fade(theme::text, a * any * (.4f + .6f * del)));
            g.text(it.text, {r.left, y, r.right - std::max(w, 24.f) - 10, y + kRow - 1}, 12.5f, fade(theme::text, a * .92f));
        }
        if (items_.size() > kShown)
            g.text(L"колесо мыши: остальные", {r.left, r.bottom - 12, r.right, r.bottom + 1}, 9.5f, fade(theme::faint, a), Align::Center, theme::mono);
    }
    bool wheel(int d) override {
        if (items_.size() <= kShown) return false;
        if (d < 0 && first_ + kShown < items_.size()) ++first_;
        if (d > 0 && first_ > 0) --first_;
        host.relayout();
        return true;
    }
    UINT tick(bool) override { const ULONGLONG n = GetTickCount64(); return copied_ ? (copied_ > n ? (UINT)(copied_ - n) : 1) : 0; }
    void onTick() override { copied_ = 0; host.animate(); }

private:
    struct Note { long long at = 0; std::wstring text; };
    static constexpr float kHead = 32, kField = 36, kRow = 28;
    static constexpr size_t kShown = 8;
    HWND wnd_{};
    std::vector<Note> items_;
    Note gone_;                 // последняя удалённая, пока вкладка открыта
    size_t goneAt_ = 0, first_ = 0, copiedRow_ = 0;
    ULONGLONG copied_ = 0;
    bool keyOk_ = false, error_ = false;

    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_HOTKEY) if (auto* me = (NotesBlock*)GetWindowLongPtrW(h, GWLP_USERDATA)) { me->type(true); return 0; }
        return DefWindowProcW(h, m, w, l);
    }
    static bool parseKey(std::wstring s, UINT& mods, UINT& key) {   // "Win+Alt+N"
        CharUpperW(s.data());
        s += L'+';
        for (size_t p = 0, e; (e = s.find(L'+', p)) != std::wstring::npos; p = e + 1) {
            std::wstring t = s.substr(p, e - p);
            std::erase(t, L' ');
            if (t == L"WIN") mods |= MOD_WIN;
            else if (t == L"ALT") mods |= MOD_ALT;
            else if (t == L"CTRL") mods |= MOD_CONTROL;
            else if (t == L"SHIFT") mods |= MOD_SHIFT;
            else if (t == L"SPACE") key = VK_SPACE;
            else if (t.size() == 1 && ((t[0] >= L'A' && t[0] <= L'Z') || iswdigit(t[0]))) key = t[0];
            else if (t.size() > 1 && t[0] == L'F' && _wtoi(t.c_str() + 1) >= 1 && _wtoi(t.c_str() + 1) <= 24) key = VK_F1 + _wtoi(t.c_str() + 1) - 1;
            else return false;
        }
        return mods && key;
    }

    void type(bool byKey) {
        if (byKey) {
            if (host.isOpen() && host.typing(this)) { host.close(); return; }   // второе нажатие прячет, текст останется черновиком
            host.show(this);
        }
        host.input(this, L"мысль и Enter", [this, byKey](const std::wstring& s) {
            std::wstring t = s;
            for (auto& c : t) if (c < 32) c = L' ';
            while (!t.empty() && t.back() == L' ') t.pop_back();
            while (!t.empty() && t.front() == L' ') t.erase(0, 1);
            if (t.empty()) return true;
            items_.insert(items_.begin(), {(long long)time(nullptr), t});
            error_ = !save();
            if (error_) { items_.erase(items_.begin()); host.relayout(); return false; }   // текст остаётся в поле
            first_ = 0; copied_ = 0;
            if (byKey) { host.close(); saved(); }
            host.relayout();
            return true;
        });
        host.relayout();
    }
    void saved() {
        host.toast(150, 1300, [this](Rect r, float a) {
            auto& g = host.gfx();
            const float w = g.textWidth(L"записано", 12) + 20, x = (r.left + r.right - w) / 2;
            g.icon(Icon::Check, x + 6, (r.top + r.bottom) / 2, 15, fade(theme::accent, a));
            g.text(L"записано", {x + 20, r.top, r.right, r.bottom}, 12, fade(theme::text, a));
        });
    }
    void remove(size_t i) {
        if (i >= items_.size()) return;
        gone_ = items_[i];
        goneAt_ = i;
        items_.erase(items_.begin() + i);
        if (!save()) { bringBack(); error_ = true; }
        copied_ = 0;
        host.relayout();
    }
    void bringBack() {
        if (gone_.text.empty()) return;
        items_.insert(items_.begin() + std::min(goneAt_, items_.size()), gone_);
        gone_ = {};
        error_ = !save();
        host.relayout();
    }
    void copy(size_t i) {
        if (i >= items_.size() || !OpenClipboard(nullptr)) return;
        const size_t bytes = (items_[i].text.size() + 1) * sizeof(wchar_t);
        EmptyClipboard();
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
        bool ok = false;
        if (void* p = h ? GlobalLock(h) : nullptr) {
            memcpy(p, items_[i].text.c_str(), bytes);
            GlobalUnlock(h);
            ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
        }
        if (!ok && h) GlobalFree(h);
        CloseClipboard();
        if (!ok) return;
        copied_ = GetTickCount64() + 1600;
        copiedRow_ = i;
        host.relayout();
    }

    static std::wstring when(long long at) {
        tm m{}, n{};
        const long long now = time(nullptr);
        localtime_s(&m, &at);
        localtime_s(&n, &now);
        wchar_t b[24];
        if (m.tm_yday == n.tm_yday && m.tm_year == n.tm_year) swprintf_s(b, L"%d:%02d", m.tm_hour, m.tm_min);
        else swprintf_s(b, L"%d.%02d", m.tm_mday, m.tm_mon + 1);
        return b;
    }
    // Строка файла: дата, время, табуляция, текст. Можно читать и править блокнотом.
    void load() {
        std::ifstream f(dataFile(L"notes.txt"), std::ios::binary);
        for (std::string line; std::getline(f, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
            tm m{};
            m.tm_isdst = -1;
            const size_t t = line.find('\t');
            const bool dated = t != std::string::npos && sscanf_s(line.c_str(), "%d-%d-%d %d:%d", &m.tm_year, &m.tm_mon, &m.tm_mday, &m.tm_hour, &m.tm_min) == 5;
            m.tm_year -= 1900; --m.tm_mon;
            const auto text = wide(dated ? line.substr(t + 1) : line);
            if (!text.empty()) items_.push_back({dated ? (long long)mktime(&m) : (long long)time(nullptr), text});
        }
    }
    bool save() const {
        std::string s;
        for (auto& n : items_) {
            tm m{};
            localtime_s(&m, &n.at);
            char b[32];
            strftime(b, sizeof b, "%Y-%m-%d %H:%M", &m);
            s += b + ("\t" + narrow(n.text)) + "\r\n";
        }
        return writeFile(dataFile(L"notes.txt"), s);
    }
};
REGISTER_BLOCK(notes, NotesBlock)
