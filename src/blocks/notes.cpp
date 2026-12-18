// Заметки: сочетание клавиш, текст, Enter. Клик открывает заметку целиком, там её можно поправить. Хранится в data/notes.txt, сверху новые.
#include "../block.h"
#include <ctime>
#include <fstream>

class NotesBlock : public Block {
public:
    explicit NotesBlock(Host& h) : Block(h) { load(); }
    ~NotesBlock() override { stop(); }
    const wchar_t* page() override { return L"карман"; }
    bool first() override { return true; }
    bool section() override { return true; }
    void pageClosed() override { closeView(); gone_ = {}; first_ = 0; copied_ = 0; error_ = false; }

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

    bool busy() override { return view_ >= 0; }          // открытая заметка держит остров, как ввод
    bool solo() override { return view_ >= 0; }
    float panelHeight() override {
        if (view_ >= 0) return kHead + body() + 6;
        return kHead + field() + 8 + (items_.empty() ? 26.f : std::min(items_.size(), kShown) * kRow);
    }
    void layout(Rect r) override {
        if (view_ >= (int)items_.size()) closeView();
        if (view_ >= 0) { layoutView(r); return; }
        first_ = items_.size() > kShown ? std::min(first_, items_.size() - kShown) : 0;
        const size_t n = std::min(items_.size(), kShown);
        zones.resize(2 + n * 2);
        zones[0].r = rectWH(r.right - 76, r.top, 76, 26);
        zones[0].on = !gone_.text.empty();
        zones[0].click = [this] { bringBack(); };
        zones[1].r = rectWH(r.left - 4, r.top + kHead, width(r) + 8, field());
        zones[1].on = true;
        zones[1].click = [this] { type(false); };
        for (size_t i = 0; i < n; ++i) {
            const float y = r.top + kHead + field() + 8 + i * kRow;
            zones[2 + i * 2].r = {r.left - 8, y, r.right - 24, y + kRow};
            zones[2 + i * 2].on = true;
            zones[2 + i * 2].click = [this, k = first_ + i] { openView(k); };
            zones[3 + i * 2].r = {r.right - 24, y, r.right + 8, y + kRow};
            zones[3 + i * 2].on = true;
            zones[3 + i * 2].click = [this, k = first_ + i] { remove(k); };
        }
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        if (view_ >= 0) { drawView(r, a); return; }
        if (zones.size() < 2) return;
        g.text(L"Заметки", {r.left, r.top, r.right - 80, r.top + 26}, 14, fade(theme::text, a), Align::Left, theme::ui, 600);
        if (!gone_.text.empty()) g.text(L"вернуть", zones[0].r, 11, fade(theme::accent, a * (.8f + .2f * zones[0].hover)), Align::Right, theme::mono);
        const Rect f = zones[1].r, t{f.left + 10, f.top + 6, f.right - 10, f.bottom - 6};
        const bool typing = host.typing(this) && !editing_;
        g.fill(f, 9, fade(ColorF(1, 1, 1, typing ? .11f : .06f + .04f * zones[1].hover), a));
        if (typing) host.drawInputBox(t, 12.5f, a);
        else {
            g.text(L"новая заметка", {t.left, f.top, t.right, f.bottom}, 12.5f, fade(theme::dim, a));
            if (keyOk_) g.text(host.cfg().noteKey, {t.left, f.top, t.right, f.bottom}, 10.5f, fade(theme::faint, a), Align::Right, theme::mono);
        }
        const float top = r.top + kHead + field() + 8;
        if (items_.empty() || error_) {
            g.text(error_ ? L"Не удалось сохранить: нет доступа к папке" : L"Впиши мысль и нажми Enter.", rectWH(r.left, top, width(r), 22), 12, fade(error_ ? theme::warn : theme::dim, a));
            if (items_.empty()) return;
        }
        for (size_t i = 0; i * 2 + 3 < zones.size() && first_ + i < items_.size(); ++i) {
            if (error_ && !i) continue;
            const auto& it = items_[first_ + i];
            const float y = top + i * kRow, row = zones[2 + i * 2].hover, del = zones[3 + i * 2].hover, any = std::max(row, del);
            g.fill({r.left - 8, y, r.right + 8, y + kRow - 1}, 8, fade(ColorF(1, 1, 1, .07f), a * any));
            const std::wstring side = when(it.at);
            const float w = g.textWidth(side, 10.5f, theme::mono);
            g.text(side, {r.right - w - 2, y, r.right, y + kRow - 1}, 10.5f, fade(theme::faint, a * (1 - any)), Align::Right, theme::mono);
            g.icon(Icon::Cross, r.right - 8, y + kRow / 2, 15, fade(theme::text, a * any * (.4f + .6f * del)));
            g.text(oneLine(it.text), {r.left, y, r.right - std::max(w, 24.f) - 10, y + kRow - 1}, 12.5f, fade(theme::text, a * .92f));   // длинное кончается «…»
        }
        drawScroll(g, {r.left, top + 4, r.right, top + kShown * kRow - 4}, first_, kShown, items_.size(), a);
    }
    bool wheel(int d) override {
        if (view_ >= 0) {                    // длинная заметка прокручивается внутри, остров не растёт
            if (editing_) return true;
            scroll_ = std::clamp(scroll_ - d / 120.f * 40, 0.f, std::max(0.f, textHeight() - kBody));
            host.animate();
            return true;
        }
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
    static constexpr float kHead = 32, kRow = 28, kBody = 210, kText = 12.5f, kInner = 340;   // kInner - ширина текста в поле
    static constexpr const wchar_t* kEditHint = L"текст заметки";
    static constexpr size_t kShown = 3;
    HWND wnd_{};
    std::vector<Note> items_;
    Note gone_;                 // последняя удалённая, пока вкладка открыта
    size_t goneAt_ = 0, first_ = 0;
    int view_ = -1;             // открытая целиком заметка
    bool editing_ = false;
    float scroll_ = 0;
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

    // ---- заметка целиком ----
    static std::wstring oneLine(const std::wstring& t) {
        const size_t n = t.find(L'\n');
        return n == std::wstring::npos ? t : t.substr(0, n) + L" …";
    }
    float field() { return std::clamp(host.typing(this) && !editing_ ? host.inputHeight(this, kText, kInner) + 12 : 28.f, 28.f, 92.f); }
    float textHeight() { return view_ >= 0 ? host.gfx().paragraphHeight(items_[view_].text, kText, kInner + 14) : 0; }
    float body() {
        if (editing_) return std::clamp(host.inputHeight(this, kText, kInner) + 14, 40.f, kBody);
        return std::min(textHeight() + 8, kBody);
    }
    void openView(size_t i) { view_ = (int)i; editing_ = false; scroll_ = 0; copied_ = 0; host.relayout(); }
    void closeView() {
        if (editing_) host.cancelInput(this);
        view_ = -1; editing_ = false; scroll_ = 0;
    }
    void layoutView(Rect r) {
        zones.resize(4);
        auto& g = host.gfx();
        const std::wstring b = editing_ ? L"сохранить" : L"изменить", c = editing_ ? L"отмена" : copied_ ? L"в буфере" : L"копировать";
        const float wb = g.textWidth(b, 11, theme::mono) + 8, wc = g.textWidth(c, 11, theme::mono) + 8;
        zones[0].r = rectWH(r.left - 6, r.top, 80, 26);
        zones[0].click = [this] { closeView(); host.relayout(); };
        zones[1].r = rectWH(r.right - wb - 14 - wc, r.top, wc, 26);
        zones[1].click = [this] { if (editing_) { host.cancelInput(this); editing_ = false; host.relayout(); } else copy(view_); };
        zones[2].r = rectWH(r.right - wb + 4, r.top, wb, 26);
        zones[2].click = [this] { if (editing_) host.submitInput(this); else edit(); };
        zones[3].r = {r.left - 8, r.top + kHead, r.right + 8, r.top + kHead + body()};
        zones[3].click = [this] { if (editing_) edit(); };
        for (auto& z : zones) z.on = true;
        zones[3].on = editing_;
    }
    void drawView(Rect r, float a) {
        auto& g = host.gfx();
        if (zones.size() < 4 || view_ < 0) return;
        const auto& it = items_[view_];
        g.icon(Icon::Left, r.left + 4, r.top + 13, 15, fade(theme::text, a * (.55f + .45f * zones[0].hover)));
        g.text(L"заметки", {r.left + 16, r.top, r.left + 80, r.top + 26}, 11, fade(theme::text, a * (.55f + .45f * zones[0].hover)), Align::Left, theme::mono);
        tm m{};
        localtime_s(&m, &it.at);
        wchar_t d[40];
        swprintf_s(d, L"%d.%02d, %d:%02d", m.tm_mday, m.tm_mon + 1, m.tm_hour, m.tm_min);
        g.text(d, {r.left + 86, r.top, zones[1].r.left - 6, r.top + 26}, 11, fade(theme::faint, a), Align::Left, theme::mono);
        const bool done = copied_ && !editing_;
        g.text(editing_ ? L"отмена" : done ? L"в буфере" : L"копировать", zones[1].r, 11, fade(done ? theme::accent : theme::dim, a * (.75f + .25f * zones[1].hover)), Align::Right, theme::mono);
        g.text(editing_ ? L"сохранить" : L"изменить", zones[2].r, 11, fade(theme::accent, a * (.8f + .2f * zones[2].hover)), Align::Right, theme::mono);
        const Rect box{r.left - 4, r.top + kHead, r.right + 4, r.top + kHead + body()};
        if (editing_) {
            g.fill(box, 9, fade(ColorF(1, 1, 1, .11f), a));
            host.drawInputBox({box.left + 10, box.top + 7, box.right - 10, box.bottom - 7}, kText, a);
            return;
        }
        const Rect t{r.left, box.top + 2, r.right + 2, box.bottom};
        const float h = g.paragraph(it.text, t, kText, fade(theme::text, a * .95f), scroll_);
        if (h > height(t)) drawScroll(g, {r.left, t.top + 2, r.right, t.bottom - 4}, (size_t)scroll_, (size_t)height(t), (size_t)h, a);
    }
    void edit() {
        if (view_ < 0) return;
        if (!(editing_ && host.typing(this))) host.draft(this, kEditHint, items_[view_].text);   // начатая правка продолжается с того же места
        editing_ = true;
        const int k = view_;
        host.input(this, kEditHint, [this, k](const std::wstring& s) {
            const std::wstring t = clean(s);
            if (t.empty() || k >= (int)items_.size()) return false;    // пустую лучше удалить крестиком в списке
            const std::wstring old = items_[k].text;
            items_[k].text = t;
            if ((error_ = !save())) { items_[k].text = old; host.relayout(); return false; }
            editing_ = false; scroll_ = 0;
            host.relayout();
            return true;
        }, true);
        host.relayout();
    }
    static std::wstring clean(std::wstring t) {
        for (auto& c : t) if (c < 32 && c != L'\n') c = L' ';
        while (!t.empty() && (t.back() == L' ' || t.back() == L'\n')) t.pop_back();
        while (!t.empty() && (t.front() == L' ' || t.front() == L'\n')) t.erase(0, 1);
        return t;
    }

    void type(bool byKey) {
        if (view_ >= 0) { editing_ = false; view_ = -1; }   // начатая правка уйдёт в черновик
        if (byKey) {
            if (host.isOpen() && host.typing(this)) { host.close(); return; }   // второе нажатие прячет, текст останется черновиком
            host.show(this);
        }
        host.input(this, L"мысль и Enter", [this, byKey](const std::wstring& s) {
            const std::wstring t = clean(s);
            if (t.empty()) return true;
            items_.insert(items_.begin(), {(long long)time(nullptr), t});
            error_ = !save();
            if (error_) { items_.erase(items_.begin()); host.relayout(); return false; }   // текст остаётся в поле
            first_ = 0;
            if (byKey) { host.close(); saved(); }
            host.relayout();
            return true;
        }, true);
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
    void copy(int i) {
        if (i < 0 || i >= (int)items_.size() || !OpenClipboard(wnd_)) return;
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
    // Следующие строки многострочной заметки начинаются с табуляции.
    void load() {
        std::ifstream f(dataFile(L"notes.txt"), std::ios::binary);
        for (std::string line; std::getline(f, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
            if (line[0] == '\t' && !items_.empty()) { items_.back().text += L"\n" + wide(line.substr(1)); continue; }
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
            std::string t = narrow(n.text);
            for (size_t p = 0; (p = t.find('\n', p)) != std::string::npos; p += 3) t.replace(p, 1, "\r\n\t");
            s += b + ("\t" + t) + "\r\n";
        }
        return writeFile(dataFile(L"notes.txt"), s);
    }
};
REGISTER_BLOCK(notes, NotesBlock)
