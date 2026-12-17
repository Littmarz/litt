// Лабы: по каждому предмету клетки "не сделана -> сделана -> сдана". Хранится в data/labs.txt.
#include "../schedule.h"
#include <fstream>

class LabsBlock : public Block {
public:
    explicit LabsBlock(Host& h) : Block(h), sched_(Schedule::get(h)) {
        load();
        sortItems();
        sched_->listen(this, [this] { if (adding_) host.relayout(); });
    }
    ~LabsBlock() override { sched_->unlisten(this); }
    const wchar_t* page() override { return L"учёба"; }
    bool section() override { return true; }
    bool solo() override { return adding_; }
    bool busy() override { return adding_; }
    void pageClosed() override { host.cancelInput(this); adding_ = false; first_ = 0; opened_ = -1; sortItems(); }

    float panelHeight() override {
        if (adding_) return kHead + std::min(options().size(), kMaxPick) * kPick + 30;
        if (items_.empty()) return kHead + 22;
        float h = kHead;
        for (size_t i = from(); i < last(); ++i) h += rowHeight(i);
        return h;
    }

    void layout(Rect r) override {
        hits_.clear();
        if (!adding_) first_ = from();
        float y = r.top + kHead;
        add(rectWH(r.right - 84, r.top, 84, 26), Act::Toggle);
        if (adding_) {
            const size_t n = options().size();
            for (size_t i = first_; i < std::min(n, first_ + kMaxPick); ++i, y += kPick) add(rectWH(r.left - 8, y, width(r) + 16, kPick), Act::Pick, (int)i);
            add(rectWH(r.left - 8, y, width(r) + 16, 28), Act::Custom);
        } else
            for (size_t i = first_; i < last(); ++i) {
                if ((int)i == opened_) {
                    add(rectWH(r.right - 46, y + 2, 23, 22), Act::Minus, (int)i);
                    add(rectWH(r.right - 23, y + 2, 23, 22), Act::Plus, (int)i);
                    add(rectWH(r.right - 196, y + 2, 144, 22), Act::All, (int)i);
                    for (size_t k = 0; k < items_[i].st.size(); ++k) add(inflate(cell(r, y, k), 2.5f), Act::Cell, (int)i, (int)k);
                }
                add(rectWH(r.left - 8, y, width(r) + 16, kRow), Act::Open, (int)i);
                y += rowHeight(i);
            }
        zones.resize(hits_.size());
        for (size_t i = 0; i < hits_.size(); ++i) {
            zones[i].r = hits_[i].r;
            zones[i].on = enabled(hits_[i]);
            zones[i].click = [this, h = hits_[i]] { act(h); };
        }
    }

    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        int make = 0, give = 0, total = 0;
        for (auto& i : items_) if (!passed(i)) { make += count(i, '0'); give += count(i, '0') + count(i, '1'); total += (int)i.st.size(); }
        const std::wstring head = adding_ ? L"Какой предмет добавить?" : L"Лабы";
        g.text(head, {r.left, r.top, r.right - 88, r.top + 26}, 14, fade(theme::text, a), Align::Left, theme::ui, 600);
        if (!adding_ && total) {
            const float w = g.textWidth(head, 14, theme::ui, 600);
            g.text(!give ? L"всё сдано" : remains(make, give), {r.left + w + 10, r.top + 1, r.right - 88, r.top + 27}, 11, fade(!give ? theme::accent : theme::dim, a), Align::Left, theme::mono);
        }
        for (size_t n = 0; n < hits_.size() && n < zones.size(); ++n) drawHit(hits_[n], zones[n], a);
        if (adding_) return;
        if (items_.empty()) {
            g.text(L"Добавь предмет и укажи, сколько лаб нужно.", rectWH(r.left, r.top + kHead, width(r), 20), 12, fade(theme::dim, a));
            return;
        }
        float y = r.top + kHead;
        for (size_t i = first_; i < last(); ++i) {
            const auto& it = items_[i];
            const int m = count(it, '0'), s = m + count(it, '1');
            const bool open = (int)i == opened_, all = open && hovered(Act::All, (int)i);   // под курсором надпись превращается в кнопку
            const std::wstring st = all ? L"отметить всё сданным" : passed(it) ? L"автомат" : it.st.empty() ? (open ? L"сколько лаб? жми +" : L"сколько лаб?") : !s ? L"всё сдано" : remains(m, s);
            const float w = g.textWidth(st, 10.5f, theme::mono), x = r.right - (open ? 54.f : 0.f);
            g.text(st, {x - w, y, x + 2, y + kRow}, 10.5f, fade(all || (!it.st.empty() && !s && !passed(it)) ? theme::accent : theme::dim, a), Align::Left, theme::mono);
            g.text(it.name, {r.left, y, x - w - 10, y + kRow}, 12.5f, fade(theme::text, a * (!open && (passed(it) || (!it.st.empty() && !s)) ? .6f : 1.f)), Align::Left, theme::ui, 500);
            y += rowHeight(i);
        }
        drawScroll(g, {r.left, r.top + kHead + 4, r.right, r.bottom - 4}, first_, last() - first_, items_.size(), a);
    }

    bool wheel(int d) override {
        const size_t n = adding_ ? options().size() : items_.size(), vis = adding_ ? kMaxPick : fits();
        if (n <= vis) return false;
        if (d < 0 && first_ + vis < n) ++first_;
        if (d > 0 && first_ > 0) --first_;
        host.relayout();
        return true;
    }

private:
    struct Item { std::wstring name; std::string st; };          // st: по символу на лабу: 0 нет, 1 сделана, 2 сдана
    enum class Act { Toggle, Pick, Custom, Minus, Plus, All, Cell, Open };
    struct Hit { Rect r; Act act; int i = 0, k = 0; };
    static constexpr float kHead = 30, kRow = 26, kPick = 27, kCell = 17, kStep = 22;
    static constexpr size_t kPerLine = 16, kMaxPick = 7, kMaxLabs = 32;

    std::shared_ptr<Schedule> sched_;
    std::vector<Item> items_;
    std::vector<Hit> hits_;      // что под какой зоной, порядок тот же, что в zones
    bool adding_ = false;
    size_t first_ = 0;           // прокрутка
    int opened_ = -1;            // предмет, у которого раскрыты клетки

    void add(Rect r, Act a, int i = 0, int k = 0) { hits_.push_back({r, a, i, k}); }
    size_t fits() const {        // сколько предметов влезает под парами: остров не растёт, остальное - колесом
        const float cells = opened_ >= 0 && opened_ < (int)items_.size() ? rowHeight(opened_) - kRow : 0;
        const int n = (int)((host.room(const_cast<LabsBlock*>(this)) - kHead - cells) / kRow);
        return std::min(items_.size(), (size_t)std::max(n, 2));
    }
    size_t from() const { return std::min(first_, items_.size() - fits()); }
    size_t last() const { return from() + fits(); }
    float rowHeight(size_t i) const {
        const size_t n = items_[i].st.size();
        return (int)i != opened_ || !n ? kRow : kRow + 4 + ((n + kPerLine - 1) / kPerLine) * kStep;
    }
    void sortItems() {           // видно мало строк, поэтому полностью сданное и автоматы уходят вниз; не под курсором, а когда вкладку закрыли
        std::stable_partition(items_.begin(), items_.end(), [this](auto& i) { return !passed(i) && (i.st.empty() || i.st.find_first_not_of('2') != std::string::npos); });
    }
    bool passed(const Item& i) const { return sched_->passed(i.name, today()); }
    void reveal(int i) {         // раскрытый предмет не должен остаться за краем списка
        opened_ = i;
        if (i < 0) return;
        if ((size_t)i < first_) first_ = i;
        if (const size_t n = fits(); (size_t)i >= first_ + n) first_ = i + 1 - n;
    }
    static Rect cell(Rect r, float y, size_t k) { return rectWH(r.left + (k % kPerLine) * kStep, y + kRow + 2 + (k / kPerLine) * kStep, kCell, kCell); }
    static int count(const Item& i, char c) { return (int)std::count(i.st.begin(), i.st.end(), c); }
    static std::wstring remains(int make, int give) {
        return (make ? L"сделать " + std::to_wstring(make) + L" · " : L"") + L"сдать " + std::to_wstring(give);
    }
    bool known(const std::wstring& n) const { return std::any_of(items_.begin(), items_.end(), [&](auto& i) { return i.name == n; }); }
    std::vector<std::wstring> options() const {   // предметы с лабораторными из расписания, которых ещё нет в списке
        auto v = sched_->labSubjects();
        std::erase_if(v, [&](auto& n) { return known(n); });
        return v;
    }
    // Убавить можно только пустую клетку в конце, чтобы случайно не стереть отметку. Предмет без клеток удаляется.
    bool enabled(const Hit& h) const {
        if (h.act == Act::Minus) { auto& s = items_[h.i].st; return s.empty() || s.back() == '0'; }
        if (h.act == Act::All) return items_[h.i].st.find_first_not_of('2') != std::string::npos;
        if (h.act == Act::Plus) return items_[h.i].st.size() < kMaxLabs;
        return true;
    }
    void addItem(std::wstring n) {
        std::erase_if(n, [](wchar_t c) { return c < 32; });
        if (n.empty() || known(n)) return;
        items_.push_back({n, ""});
        adding_ = false;
        first_ = 0;
        reveal((int)items_.size() - 1);      // сразу видно, где указать количество
        save();
        host.relayout();
    }
    void act(const Hit& h) {
        switch (h.act) {
        case Act::Toggle:
            adding_ = !adding_;
            if (!adding_) host.cancelInput(this);
            first_ = 0;
            if (adding_) { sched_->want(today()); sched_->want(today() + 7); }  // две недели, чтобы увидеть обе половины сетки
            break;
        case Act::Pick: { const auto o = options(); if (h.i < (int)o.size()) addItem(o[h.i]); return; }
        case Act::Custom: host.input(this, L"название и Enter", [this](const std::wstring& s) { addItem(s); return true; }); return;
        case Act::Minus:
            if (!items_[h.i].st.empty()) items_[h.i].st.pop_back();
            else { items_.erase(items_.begin() + h.i); opened_ = -1; }
            break;
        case Act::Plus: items_[h.i].st += '0'; break;
        case Act::Open: reveal(opened_ == h.i ? -1 : h.i); host.relayout(); return;
        case Act::All: items_[h.i].st.assign(items_[h.i].st.size(), '2'); break;
        case Act::Cell: { char& c = items_[h.i].st[h.k]; c = c == '2' ? '0' : c + 1; break; }
        }
        if (h.act != Act::Toggle) save();
        host.relayout();
    }

    bool hovered(Act a, int i) const {
        for (size_t n = 0; n < hits_.size() && n < zones.size(); ++n)
            if (hits_[n].act == a && hits_[n].i == i) return zones[n].on && zones[n].over;
        return false;
    }
    void drawHit(const Hit& h, const Zone& z, float a) {
        auto& g = host.gfx();
        const float cx = (h.r.left + h.r.right) / 2, cy = (h.r.top + h.r.bottom) / 2;
        const Rect t{h.r.left + 8, h.r.top, h.r.right - 8, h.r.bottom};
        switch (h.act) {
        case Act::Toggle:
            g.text(adding_ ? L"отмена" : L"+ предмет", h.r, 11, fade(adding_ ? theme::dim : theme::accent, a * (.8f + .2f * z.hover)), Align::Right, theme::mono);
            break;
        case Act::Pick: {
            const auto o = options();
            g.fill(h.r, 8, fade(ColorF(1, 1, 1, .07f), a * z.hover));
            if (h.i < (int)o.size()) g.text(o[h.i], t, 12.5f, fade(theme::text, a));
            break;
        }
        case Act::Custom:
            g.fill(h.r, 8, fade(ColorF(1, 1, 1, .07f), a * (host.typing(this) ? 1.f : z.hover)));
            if (host.typing(this)) host.drawInput(t, 12.5f, a);
            else g.text(L"свой предмет…", t, 12.5f, fade(theme::dim, a));
            break;
        case Act::Minus: case Act::Plus: {
            const bool del = h.act == Act::Minus && items_[h.i].st.empty();
            g.circle(cx, cy, 10, fade(ColorF(1, 1, 1, .1f), a * z.hover));
            g.icon(h.act == Act::Plus ? Icon::Plus : del ? Icon::Cross : Icon::Minus, cx, cy, 15, fade(theme::text, a * (z.on ? .6f + .4f * z.hover : .18f)));
            break;
        }
        case Act::Open: g.fill(h.r, 8, fade(ColorF(1, 1, 1, .07f), a * z.hover)); break;
        case Act::Cell: drawCell(inflate(h.r, -2.5f + z.hover - 1.5f * z.press), items_[h.i].st[h.k], z.hover, a); break;
        }
    }
    void drawCell(Rect r, char st, float hover, float a) {
        auto& g = host.gfx();
        if (st == '2') {
            g.fill(r, 5, fade(theme::accent, a));
            g.icon(Icon::Check, (r.left + r.right) / 2, (r.top + r.bottom) / 2, 15, fade(ColorF(0x07110b), a));
        } else if (st == '1') {
            g.fill(r, 5, fade(theme::accent, a * .22f));
            g.stroke(inflate(r, -.6f), 4.4f, fade(theme::accent, a * .9f), 1.2f);
        } else {
            g.fill(r, 5, fade(ColorF(1, 1, 1, .05f + .06f * hover), a));
            g.stroke(inflate(r, -.5f), 4.5f, fade(ColorF(1, 1, 1, .18f), a));
        }
    }

    void load() {
        std::ifstream f(dataFile(L"labs.txt"), std::ios::binary);
        for (std::string line; std::getline(f, line);) {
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
