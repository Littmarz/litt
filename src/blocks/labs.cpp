// Лабы: по каждому предмету строка с клетками "не сделана -> сделана -> сдана -> не сделана". Хранится в data/labs.txt.
// Видны во вкладке «учёба», когда сверху выбрано «лабы» (переключатель рисует блок пар). Клетки сразу в строке,
// число лаб, «всё сдано» и удаление - правым кликом по предмету, новый предмет - «+» внизу.
#include "../schedule.h"
#include <fstream>

// Сколько лаб осталось сдать по всем предметам, кроме автоматов; -1 - отметок нет вообще. Нужна и блоку пар для переключателя.
int labsLeft(Schedule& s) {
    std::ifstream f(dataFile(L"labs.txt"), std::ios::binary);
    int left = 0, total = 0;
    for (std::string line; std::getline(f, line);) {
        const size_t t = line.find('\t');
        if (t == std::string::npos || s.passed(wide(line.substr(0, t)), today())) continue;
        for (char c : line.substr(t + 1)) if (c >= '0' && c <= '2') { ++total; left += c != '2'; }
    }
    return total ? left : -1;
}

class LabsBlock : public Block {
public:
    explicit LabsBlock(Host& h) : Block(h), sched_(Schedule::get(h)) {
        live_ = this;
        load();
        sortItems();
        sched_->listen(this, [this] { if (adding_) host.relayout(); });
    }
    ~LabsBlock() override { sched_->unlisten(this); if (live_ == this) live_ = nullptr; }
    // Для командной строки: список и отметка. Работает через живой блок, чтобы он не затёр изменения своим save().
    static std::vector<std::pair<std::wstring, std::string>> list(Host& h) {
        std::unique_ptr<LabsBlock> tmp;
        LabsBlock* b = live_ ? live_ : (tmp = std::make_unique<LabsBlock>(h, 0)).get();
        std::vector<std::pair<std::wstring, std::string>> v;
        for (auto& i : b->items_) v.push_back({i.name, i.st});
        return v;
    }
    static bool set(Host& h, const std::wstring& name, size_t k, char st) {
        std::unique_ptr<LabsBlock> tmp;
        LabsBlock* b = live_ ? live_ : (tmp = std::make_unique<LabsBlock>(h, 0)).get();
        Item* i = b->find(name);
        if (!i || k >= i->st.size()) return false;
        i->st[k] = st;
        b->save();
        if (!tmp) b->host.relayout();
        return true;
    }
    LabsBlock(Host& h, int) : Block(h), sched_(Schedule::get(h)) { load(); }   // временный, без подписок
    const wchar_t* page() override { return L"учёба"; }
    bool solo() override { return adding_; }
    bool busy() override { return adding_; }
    // Полностью сданное уходит вниз, когда вкладку закрыли: строка не убегает из-под мыши сразу после клика.
    void pageClosed() override { host.cancelInput(this); adding_ = false; first_ = 0; sortItems(); }

    float panelHeight() override {
        if (adding_) return kHead + std::min(options().size(), kMaxPick) * kPick + 30;
        if (!shown()) return 0;
        // По числу предметов, но не выше вкладки: лишнее листается колесом, пустого места снизу нет.
        const float want = std::max<size_t>(items_.size(), 1) * kRow + kFoot + 4;
        return std::min(want, std::max(host.room(this), kRow * 2 + kFoot));
    }

    void layout(Rect r) override {
        hits_.clear();
        if (adding_) {
            float y = r.top + kHead;
            add(rectWH(r.right - 84, r.top, 84, 26), Act::Toggle);
            const size_t n = options().size();
            first_ = std::min(first_, n > kMaxPick ? n - kMaxPick : 0);
            for (size_t i = first_; i < std::min(n, first_ + kMaxPick); ++i, y += kPick) add(rectWH(r.left - 8, y, width(r) + 16, kPick), Act::Pick, (int)i);
            add(rectWH(r.left - 8, y, width(r) + 16, 28), Act::Custom);
        } else {
            first_ = std::min(first_, items_.size() > fits(r) ? items_.size() - fits(r) : 0);
            float y = r.top;
            for (size_t i = first_; i < std::min(items_.size(), first_ + fits(r)); ++i, y += kRow) {
                const Geo g = geo(r, y, items_[i]);
                if (!passed(items_[i]))
                    for (size_t k = 0; k < items_[i].st.size(); ++k) add(inflate(g.cells[k], g.gap / 2), Act::Cell, (int)i, (int)k, g.cells[k]);
                add({r.left - 8, y, r.right + 8, y + kRow}, Act::Row, (int)i);
            }
            add({r.left - 8, r.bottom - kFoot + 2, r.right + 8, r.bottom}, Act::Toggle);
        }
        zones.resize(hits_.size());
        for (size_t i = 0; i < hits_.size(); ++i) {
            auto& z = zones[i];
            z.r = hits_[i].r;
            z.on = true;
            z.click = hits_[i].act == Act::Row ? std::function<void()>{} : [this, h = hits_[i]] { act(h); };
            z.menuRows = nullptr;
            if (hits_[i].act == Act::Row || hits_[i].act == Act::Cell)
                z.menuRows = [this, name = items_[hits_[i].i].name](std::vector<Menu::Row>& rows) { itemMenu(name, rows); };
        }
    }

    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        if (adding_) {
            g.text(L"Какой предмет добавить?", {r.left, r.top, r.right - 88, r.top + 26}, 14, fade(theme::text, a), Align::Left, theme::ui, 600);
            for (size_t n = 0; n < hits_.size() && n < zones.size(); ++n) drawHit(hits_[n], zones[n], a);
            return;
        }
        if (items_.empty())
            g.text(L"Пока пусто: добавь предмет кнопкой внизу.", rectWH(r.left, r.top + 4, width(r), 22), 12, fade(theme::dim, a));
        float y = r.top;
        for (size_t i = first_; i < std::min(items_.size(), first_ + fits(r)); ++i, y += kRow) {
            const auto& it = items_[i];
            const Geo ge = geo(r, y, it);
            const bool done = passed(it) || (!it.st.empty() && it.st.find_first_not_of('2') == std::string::npos);
            const float hov = rowHover((int)i);
            g.fill({r.left - 8, y + 1, r.right + 8, y + kRow - 1}, 8, fade(theme::over(.045f), a * hov));
            // Без клеток справа подпись: автомат или подсказка, сколько лаб.
            const std::wstring side = passed(it) ? L"автомат" : it.st.empty() ? L"сколько лаб? правый клик" : L"";
            float nameRight = ge.nameRight;
            if (!side.empty()) {
                nameRight = r.right - g.textWidth(side, 10.5f, theme::mono) - 12;
                g.text(side, {nameRight, y, r.right, y + kRow}, 10.5f, fade(passed(it) ? theme::accent : theme::faint, a * (passed(it) ? .8f : 1.f)), Align::Right, theme::mono);
            }
            g.text(it.name, {r.left, y, nameRight, y + kRow}, 12.5f, fade(theme::text, a * (done ? .45f : 1.f)), Align::Left, theme::ui, 500);
        }
        for (size_t n = 0; n < hits_.size() && n < zones.size(); ++n) drawHit(hits_[n], zones[n], a);
        drawScroll(g, {r.left, r.top + 4, r.right, r.bottom - kFoot - 4}, first_, fits(r), items_.size(), a);
    }

    bool wheel(int d) override {
        const size_t n = adding_ ? options().size() : items_.size(), vis = adding_ ? kMaxPick : fits(last_);
        if (n <= vis) return false;
        if (d < 0 && first_ + vis < n) ++first_;
        if (d > 0 && first_ > 0) --first_;
        host.relayout();
        return true;
    }

private:
    struct Item { std::wstring name; std::string st; };          // st: по символу на лабу: 0 нет, 1 сделана, 2 сдана
    enum class Act { Toggle, Pick, Custom, Cell, Row };
    struct Hit { Rect r; Act act; int i = 0, k = 0; Rect cell{}; };   // cell - сама клетка, r шире на промежуток
    struct Geo { std::vector<Rect> cells; float nameRight = 0, gap = 5; };
    static constexpr float kHead = 30, kRow = 30, kPick = 27, kFoot = 28, kCell = 14, kGap = 4, kName = 110;
    static constexpr size_t kMaxPick = 7, kMaxLabs = 32, kPerLine = 16;

    static inline LabsBlock* live_ = nullptr;
    std::shared_ptr<Schedule> sched_;
    std::vector<Item> items_;
    std::vector<Hit> hits_;      // что под какой зоной, порядок тот же, что в zones
    bool adding_ = false;
    size_t first_ = 0;           // прокрутка
    Rect last_{};

    bool shown() const { return host.cfg().study == L"labs"; }
    void add(Rect r, Act a, int i = 0, int k = 0, Rect cell = {}) { hits_.push_back({r, a, i, k, cell}); }
    size_t fits(Rect r) {
        last_ = r;
        return (size_t)std::max(1.f, (height(r) - kFoot) / kRow);
    }
    // Клетки справа: до 8 лаб - полного размера, больше - мельче; больше 16 - в две строки. Названию остаётся не меньше kName.
    Geo geo(Rect r, float y, const Item& it) const {
        Geo g;
        const size_t n = it.st.size();
        if (!n || passed(it)) { g.nameRight = r.right - 8; return g; }
        const size_t lines = n > kPerLine ? 2 : 1, per = (n + lines - 1) / lines;
        float c = std::min(kCell, (kRow - 8 - (lines - 1) * 3.f) / lines);
        g.gap = kGap;
        const float room = width(r) - kName - 10;
        if (per * c + (per - 1) * g.gap > room) { c = room / (per + (per - 1) * .3f); g.gap = c * .3f; }
        const float w = per * c + (per - 1) * g.gap, x0 = r.right - w, top = y + (kRow - (lines * c + (lines - 1) * 3.f)) / 2;
        for (size_t k = 0; k < n; ++k) g.cells.push_back(rectWH(x0 + (k % per) * (c + g.gap), top + (k / per) * (c + 3), c, c));
        g.nameRight = x0 - 10;
        return g;
    }
    void sortItems() {
        std::stable_partition(items_.begin(), items_.end(), [this](auto& i) { return !passed(i) && (i.st.empty() || i.st.find_first_not_of('2') != std::string::npos); });
    }
    bool passed(const Item& i) const { return sched_->passed(i.name, today()); }
    static int count(const Item& i, char c) { return (int)std::count(i.st.begin(), i.st.end(), c); }
    bool known(const std::wstring& n) const { return std::any_of(items_.begin(), items_.end(), [&](auto& i) { return i.name == n; }); }
    Item* find(const std::wstring& n) { for (auto& i : items_) if (i.name == n) return &i; return nullptr; }
    std::vector<std::wstring> options() const {   // предметы с лабораторными из расписания, которых ещё нет в списке
        auto v = sched_->labSubjects();
        std::erase_if(v, [&](auto& n) { return known(n); });
        return v;
    }
    float rowHover(int i) const {
        float h = 0;
        for (size_t n = 0; n < hits_.size() && n < zones.size(); ++n) if (hits_[n].i == i && (hits_[n].act == Act::Row || hits_[n].act == Act::Cell)) h = std::max(h, zones[n].hover);
        return h;
    }

    // Правый клик по предмету: сколько лаб, всё сдано, удалить.
    void itemMenu(const std::wstring& name, std::vector<Menu::Row>& rows) {
        Item* it = find(name);
        if (!it) return;
        Menu::Row n{L"Сколько лаб"};
        n.glyph = glyph::hash; n.kind = Menu::Row::Grid;
        const size_t cur = it->st.size();
        for (size_t k = 1; k <= std::max<size_t>(16, cur); ++k)
            n.picks.push_back({std::to_wstring(k), k == cur, [this, name, k] { setCount(name, k); }});
        n.side = cur ? std::to_wstring(cur) : L"не указано";
        rows.push_back(n);
        if (cur && it->st.find_first_not_of('2') != std::string::npos) {
            Menu::Row all{L"Отметить всё сданным"};
            all.action = true; all.glyph = glyph::done;
            all.act = [this, name] { if (Item* i = find(name)) { i->st.assign(i->st.size(), '2'); changed(); } };
            rows.push_back(all);
        }
        Menu::Row del{L"Убрать предмет из лаб"};
        del.action = del.danger = true; del.glyph = glyph::trash;
        del.act = [this, name] { std::erase_if(items_, [&](auto& i) { return i.name == name; }); changed(); };
        rows.push_back(del);
    }
    // Меньше лаб: отрезаем только пустые клетки с конца, чтобы не стереть отметки.
    void setCount(const std::wstring& name, size_t k) {
        Item* i = find(name);
        if (!i) return;
        k = std::min(k, kMaxLabs);
        while (i->st.size() < k) i->st += '0';
        while (i->st.size() > k && i->st.back() == '0') i->st.pop_back();
        changed();
    }
    void changed() { save(); host.relayout(); }
    void addItem(std::wstring n) {
        std::erase_if(n, [](wchar_t c) { return c < 32; });
        if (n.empty() || known(n)) return;
        items_.insert(items_.begin(), {n, ""});    // сверху, чтобы сразу видеть
        adding_ = false;
        first_ = 0;
        changed();
    }
    void act(const Hit& h) {
        switch (h.act) {
        case Act::Toggle:
            adding_ = !adding_;
            if (!adding_) host.cancelInput(this);
            first_ = 0;
            if (adding_) { sched_->want(today()); sched_->want(today() + 7); }  // две недели, чтобы увидеть обе половины сетки
            host.relayout();
            return;
        case Act::Pick: { const auto o = options(); if (h.i < (int)o.size()) addItem(o[h.i]); return; }
        case Act::Custom: host.input(this, L"название и Enter", [this](const std::wstring& s) { addItem(s); return true; }); return;
        case Act::Cell: { char& c = items_[h.i].st[h.k]; c = c == '2' ? '0' : c + 1; changed(); return; }
        case Act::Row: return;
        }
    }

    void drawHit(const Hit& h, const Zone& z, float a) {
        auto& g = host.gfx();
        const Rect t{h.r.left + 8, h.r.top, h.r.right - 8, h.r.bottom};
        switch (h.act) {
        case Act::Toggle:
            if (adding_) g.text(L"отмена", h.r, 11, fade(theme::dim, a * (.8f + .2f * z.hover)), Align::Right, theme::mono);
            else {
                g.fill(h.r, 8, fade(theme::over(.05f), a * z.hover));
                g.icon(Icon::Plus, h.r.left + 16, (h.r.top + h.r.bottom) / 2, 14, fade(theme::accent, a * (.75f + .25f * z.hover)));
                g.text(L"предмет", {h.r.left + 28, h.r.top, h.r.right, h.r.bottom}, 11, fade(theme::accent, a * (.75f + .25f * z.hover)), Align::Left, theme::mono);
            }
            break;
        case Act::Pick: {
            const auto o = options();
            g.fill(h.r, 8, fade(theme::over(.07f), a * z.hover));
            if (h.i < (int)o.size()) g.text(o[h.i], t, 12.5f, fade(theme::text, a));
            break;
        }
        case Act::Custom:
            g.fill(h.r, 8, fade(theme::over(.07f), a * (host.typing(this) ? 1.f : z.hover)));
            if (host.typing(this)) host.drawInput(t, 12.5f, a);
            else g.text(L"свой предмет…", t, 12.5f, fade(theme::dim, a));
            break;
        case Act::Cell: drawCell(h.cell, items_[h.i].st[h.k], z.hover, z.press, a); break;
        case Act::Row: break;
        }
    }
    void drawCell(Rect r, char st, float hover, float press, float a) {
        auto& g = host.gfx();
        r = inflate(r, hover * .6f - press * 1.2f);
        const float rad = std::min(4.f, width(r) * .3f);
        if (st == '2') {
            g.fill(r, rad, fade(theme::accent, a));          // сдана - просто мятная, без галочки
        } else if (st == '1') {
            g.fill(r, rad, fade(theme::accent, a * .22f));
            g.stroke(inflate(r, -.6f), rad - .6f, fade(theme::accent, a * .9f), 1.2f);
        } else {
            g.fill(r, rad, fade(theme::over(.05f + .06f * hover), a));
            g.stroke(inflate(r, -.5f), rad - .5f, fade(theme::over(.2f), a));
        }
    }

    void load() {
        std::ifstream f(dataFile(L"labs.txt"), std::ios::binary);
        for (std::string line; std::getline(f, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t t = line.find('\t');
            if (t == std::string::npos) continue;
            Item i{wide(line.substr(0, t)), ""};
            for (char c : line.substr(t + 1)) if (c >= '0' && c <= '2' && i.st.size() < kMaxLabs) i.st += c;
            items_.push_back(i);
        }
    }
    void save() const {
        std::string s;
        for (auto& i : items_) s += narrow(i.name) + "\t" + i.st + "\n";
        writeFile(dataFile(L"labs.txt"), s);
    }
};
REGISTER_BLOCK(labs, LabsBlock)

std::vector<std::pair<std::wstring, std::string>> labsList(Host& h) { return LabsBlock::list(h); }
bool labsSet(Host& h, const std::wstring& name, size_t k, char st) { return LabsBlock::set(h, name, k, st); }
