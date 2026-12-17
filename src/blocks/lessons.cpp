// Пары: ближайшая в свёрнутом виде, список на день в раскрытом.
#include "../sources.h"

class LessonsBlock : public Block {
public:
    explicit LessonsBlock(Host& h) : Block(h), sched_(Schedule::get(h)) {
        sched_->listen(this, [this] { refresh(); host.relayout(); });
    }
    ~LessonsBlock() override { sched_->unlisten(this); }
    const wchar_t* page() override { return L"пары"; }
    void pageClosed() override { closePicker(); }
    void start() override { day_ = 0; fetch(); refresh(); }

    // ---- свёрнутый вид ----
    float chipWidth(Side s) override {
        if (s != Side::Center || chip_.empty()) return 0;
        return std::min(host.gfx().textWidth(chip_, 11.5f), 210.f) + 16;
    }
    void drawChip(Side, Rect r, float a) override {
        auto& g = host.gfx();
        g.circle(r.left + 4, (r.top + r.bottom) / 2, 1.6f, fade(soon_ ? theme::accent : theme::faint, a));
        r.left += 11;
        g.text(chip_, r, 11.5f, fade(soon_ ? theme::text : theme::dim, a));
    }
    UINT tick(bool) override {
        SYSTEMTIME t; GetLocalTime(&t);
        return (60 - t.wSecond) * 1000 - t.wMilliseconds + 30;
    }
    void onTick() override {
        fetch();
        const auto was = chip_;
        refresh();
        if (was != chip_) host.relayout();
        else if (host.isOpen()) host.animate();
    }

    // ---- раскрытый вид ----
    float panelHeight() override {
        if (picking()) {
            if (schoolStep()) return kHead + (Schedule::schools().size() + 2) * kPick;
            return kHead + kField + (found_.empty() ? 34.f : std::min(found_.size(), kMaxPick) * kPick + (found_.size() > kMaxPick ? 12.f : 0.f)) + kFoot;
        }
        return kHead + std::max<size_t>(shown().size(), 1) * kRow + (sched_->isOwn() ? kPick : 0.f) + kFoot;
    }
    void layout(Rect r) override {
        size_t n = 0;
        auto put = [&](Rect z, bool on, std::function<void()> f) {
            if (zones.size() <= n) zones.emplace_back();
            zones[n].r = z; zones[n].on = on; zones[n].click = std::move(f);
            ++n;
        };
        if (picking()) layoutPicker(r, put);
        else {
            put(rectWH(r.right - 52, r.top, 26, 26), true, [this] { go(-1); });
            put(rectWH(r.right - 26, r.top, 26, 26), true, [this] { go(1); });
            put(rectWH(r.left, r.top, 220, 26), day_ != 0, [this] { day_ = 0; fade_ = 0; host.relayout(); });   // клик по дате возвращает к ближайшему дню
            put({r.left - 8, r.bottom - kFoot + 4, r.right + 8, r.bottom + 2}, true, [this] { openPicker(); });
            if (sched_->isOwn()) {   // своё расписание правится прямо здесь
                put({r.left - 8, r.bottom - kFoot - kPick + 2, r.right + 8, r.bottom - kFoot + 2}, true, [this] { typePair(); });
                const auto list = shown();
                for (size_t i = 0; i < list.size(); ++i) {
                    const float y = r.top + kHead + i * kRow;
                    put(rectWH(r.right - 22, y + 3, 26, 28), true, [this, o = list[i].own] { stay(); sched_->removeOwn(o); });
                    put({r.left, y, r.right - 24, y + kRow - 2}, true, [this, o = list[i].own] { stay(); sched_->toggleEvery(o, day_); });
                }
            }
        }
        zones.resize(n);
    }
    bool wheel(int d) override {
        if (!picking() || schoolStep() || found_.size() <= kMaxPick) return false;
        if (d < 0 && first_ + kMaxPick < found_.size()) ++first_;
        if (d > 0 && first_ > 0) --first_;
        host.relayout();
        return true;
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        if (picking()) { drawPicker(r, a * smooth(fade_)); return; }
        const int d = current(), t = today();
        drawFoot(r, a);
        drawHead(r, a, d, t);
        a *= smooth(fade_);
        const auto list = shown();
        if (list.empty()) {
            const auto s = sched_->state(d);
            g.text(s == Schedule::State::Ready ? (sched_->isOwn() ? L"На этот день пар нет" : L"Пар нет, отдыхай") : s == Schedule::State::Failed ?
                   (sched_->isIcal() ? L"Календарь не открылся, проверь ссылку" : L"Сайт вуза не ответил, попробую позже") : L"Загружаю…",
                   rectWH(r.left, r.top + kHead, width(r), kRow), 12.5f, fade(theme::dim, a));
            return;
        }
        for (size_t i = 0; i < list.size(); ++i)
            drawLesson(list[i], rectWH(r.left, r.top + kHead + i * kRow, width(r), kRow), a, d, t, sched_->isOwn() && zones.size() >= 7 + i * 2 ? (int)(5 + i * 2) : -1);
    }
    bool step(float dt) override { return approach(fade_, 1, dt, 12); }

private:
    static constexpr float kHead = 30, kRow = 38, kFoot = 26, kField = 36, kPick = 27;
    static constexpr size_t kMax = 10, kMaxPick = 6;
    std::shared_ptr<Schedule> sched_;
    std::wstring chip_;
    bool soon_ = false;
    int day_ = 0;        // выбранный день, 0 - ближайший с парами
    float fade_ = 1;
    // выбор расписания
    bool picking_ = false;
    bool schools_ = false;                // шаг "где учишься"
    std::wstring source_;                 // выбранное место, пока группа ещё не подтверждена
    std::vector<Schedule::Group> found_;
    size_t first_ = 0;
    std::wstring message_, hint_;
    int search_ = 0;     // номер последнего поиска, ответы на старые не нужны

    bool picking() const { return picking_ || !sched_->ready(); }
    bool schoolStep() const { return schools_ || source_.empty(); }
    bool chosen() const { return sched_->ready() && source_ == sched_->source(); }
    static const Schedule::School* school(const std::wstring& key) {
        for (auto& s : Schedule::schools()) if (key == s.key) return &s;
        return nullptr;
    }
    std::wstring title() const {
        if (sched_->isOwn()) return L"своё расписание";
        if (sched_->isIcal()) return L"календарь по ссылке";
        const auto& n = host.cfg().groupName;
        return n.empty() ? L"группа " + sched_->group() : n;
    }
    void openPicker() {
        picking_ = true; fade_ = 0;
        source_ = sched_->source();
        schools_ = sched_->isOwn();
        if (!schools_) type(); else host.relayout();
    }
    void closePicker() { host.cancelInput(this); picking_ = schools_ = false; source_.clear(); found_.clear(); message_.clear(); hint_.clear(); first_ = 0; ++search_; }
    void pickSchool(const std::wstring& key) {
        host.cancelInput(this);
        picking_ = true; schools_ = false; source_ = key; fade_ = 0;
        found_.clear(); message_.clear(); first_ = 0; ++search_;
        if (key == L"own") { closePicker(); day_ = today(); sched_->setOwn(); host.relayout(); }
        else type();
    }
    void type() {
        if (source_ == L"ical") host.input(this, L"Ctrl+V и Enter", [this](const std::wstring& s) { useLink(s); });
        else if (auto* s = school(source_)) host.input(this, std::wstring(L"например, ") + s->example + L" и Enter", [this](const std::wstring& q) { search(q); });
        host.relayout();
    }
    static std::wstring trimmed(std::wstring q) {
        while (!q.empty() && q.front() == L' ') q.erase(0, 1);
        while (!q.empty() && q.back() == L' ') q.pop_back();
        return q;
    }
    void useLink(std::wstring s) {
        s = trimmed(s);
        std::wstring low = s;
        CharLowerW(low.data());
        if (low.rfind(L"webcal://", 0) == 0) s = L"https://" + s.substr(9);
        else if (low.rfind(L"https://", 0) && low.rfind(L"http://", 0)) { message_ = L"Это не ссылка. Нужна вида https://…"; host.relayout(); return; }
        closePicker();
        day_ = 0; fade_ = 0;
        sched_->setCalendar(s);
        fetch();
        host.relayout();
    }
    void typePair() {
        hint_.clear();
        stay();
        host.input(this, L"10:00 лаб Физика, 305", [this](const std::wstring& s) {
            Lesson l;
            if (parseTyped(s, l)) sched_->addOwn(day_, l);
            else hint_ = L"Начни со времени: 10:00 Физика, 305";
            host.relayout();
        });
        host.relayout();
    }
    void search(std::wstring q) {
        q = trimmed(q);
        if (q.empty()) return;
        picking_ = true;
        found_.clear(); first_ = 0;
        const int id = ++search_;
        if (source_ != L"istu" && q.size() < 3) { message_ = L"Впиши хотя бы три знака"; host.relayout(); return; }
        message_ = L"Ищу…";
        sched_->find(source_, q, [this, id](bool ok, std::vector<Schedule::Group> v) {
            if (id != search_) return;
            found_ = std::move(v);
            auto* s = school(source_);
            message_ = !ok ? L"Сайт вуза не ответил, попробуй ещё раз" : std::wstring(L"Такой группы нет, попробуй короче: ") + (s ? s->example : L"");
            if (!found_.empty()) message_.clear();
            fade_ = 0;
            host.relayout();
        });
        host.relayout();
    }
    void choose(const Schedule::Group g, int sub) {
        host.cancelInput(this);
        picking_ = true;                       // остаёмся здесь, чтобы выбрать подгруппу
        found_.clear(); message_.clear(); first_ = 0;
        day_ = 0;
        sched_->setGroup(source_, g, sub);
        fetch();
        host.relayout();
    }
    static Rect subChip(Rect r, int i) { return rectWH(r.right - 136 + i * 44, r.top + kHead + kField + 4, i == 2 ? 48.f : 40.f, 24); }

    template <class Put> void layoutPicker(Rect r, Put put) {
        put(rectWH(r.right - 70, r.top, 70, 26), sched_->ready(), [this] { closePicker(); fade_ = 0; host.relayout(); });
        if (schoolStep()) {
            float y = r.top + kHead;
            auto row = [&](std::wstring key) { put(rectWH(r.left - 8, y, width(r) + 16, kPick), true, [this, key] { pickSchool(key); }); y += kPick; };
            for (auto& s : Schedule::schools()) row(s.key);
            row(L"ical");
            row(L"own");
            return;
        }
        const float y = r.top + kHead + kField;
        put(rectWH(r.left - 4, r.top + kHead, width(r) + 8, 28), true, [this] { type(); });
        put({r.left - 8, r.bottom - kFoot + 4, r.right + 8, r.bottom + 2}, true, [this] { host.cancelInput(this); picking_ = schools_ = true; fade_ = 0; found_.clear(); message_.clear(); ++search_; host.relayout(); });
        if (!found_.empty())
            for (size_t i = first_; i < std::min(found_.size(), first_ + kMaxPick); ++i)
                put(rectWH(r.left - 8, y + (i - first_) * kPick, width(r) + 16, kPick), true, [this, i] { if (i < found_.size()) choose(found_[i], sched_->sub()); });
        else if (subsShown())
            for (int i = 0; i < 3; ++i) put(subChip(r, i), true, [this, i] { choose({sched_->group(), host.cfg().groupName}, (i + 1) % 3); });
    }
    bool subsShown() const { return found_.empty() && message_.empty() && chosen() && !sched_->isIcal() && sched_->hasSubs(); }
    void drawPicker(Rect r, float a) {
        auto& g = host.gfx();
        if (zones.size() < 3) return;
        auto head = [&](const std::wstring& t) {
            g.text(t, {r.left, r.top, r.right - 74, r.top + 26}, 14, fade(theme::text, a), Align::Left, theme::ui, 600);
            if (sched_->ready()) g.text(L"готово", zones[0].r, 11, fade(theme::accent, a * (.8f + .2f * zones[0].hover)), Align::Right, theme::mono);
        };
        if (schoolStep()) {
            head(L"Откуда взять пары?");
            const auto& list = Schedule::schools();
            for (size_t i = 0; i < list.size() + 2 && i + 1 < zones.size(); ++i) {
                const Rect q = zones[i + 1].r;
                const bool own = i == list.size() + 1, link = i == list.size();
                const std::wstring key = own ? L"own" : link ? L"ical" : list[i].key;
                g.fill(q, 8, fade(ColorF(1, 1, 1, .07f), a * zones[i + 1].hover));
                const Rect t{q.left + 8, q.top, q.right - 8, q.bottom};
                g.text(own ? L"Впишу пары сам" : link ? L"Календарь по ссылке" : list[i].title, t, 12.5f, fade(sched_->ready() && key == sched_->source() ? theme::accent : theme::text, a));
                if (own || link) g.text(own ? L"для любого места" : L"iCal", t, 10.5f, fade(theme::dim, a), Align::Right, theme::mono);
            }
            return;
        }
        const float y = r.top + kHead + kField;
        const bool has = chosen(), typing = host.typing(this), link = source_ == L"ical";
        auto* s = school(source_);
        head(link ? L"Календарь по ссылке" : s ? s->title : L"");
        const Rect f = zones[1].r, t{f.left + 10, f.top, f.right - 10, f.bottom};
        g.fill(f, 9, fade(ColorF(1, 1, 1, typing ? .11f : .06f + .04f * zones[1].hover), a));
        if (typing) host.drawInput(t, 12.5f, a);
        else {
            g.text(has ? title() : link ? L"нажми и вставь ссылку" : std::wstring(L"нажми и впиши, например ") + (s ? s->example : L""), {t.left, t.top, t.right - (has ? 104.f : 0.f), t.bottom}, 12.5f, fade(has ? theme::text : theme::dim, a), Align::Left, theme::ui, has ? 500 : 400);
            if (has) g.text(link ? L"другая ссылка" : L"другая группа", t, 10.5f, fade(theme::dim, a), Align::Right, theme::mono);
        }
        g.text(L"другой вуз или колледж", {r.left, r.bottom - kFoot + 4, r.right, r.bottom + 2}, 10.5f, fade(theme::accent, a * (.6f + .4f * zones[2].hover)), Align::Left, theme::mono);
        if (!found_.empty()) {
            for (size_t i = first_, z = 3; i < found_.size() && z < zones.size(); ++i, ++z) {
                const Rect q = zones[z].r;
                g.fill(q, 8, fade(ColorF(1, 1, 1, .07f), a * zones[z].hover));
                g.text(found_[i].name, {q.left + 14, q.top, q.right - 8, q.bottom}, 12.5f, fade(has && found_[i].id == sched_->group() ? theme::accent : theme::text, a));
            }
            if (found_.size() > kMaxPick) {
                const float b = r.bottom - kFoot;
                g.text(L"колесо мыши: ещё группы", {r.left, b - 11, r.right, b + 2}, 9.5f, fade(theme::faint, a), Align::Center, theme::mono);
            }
            return;
        }
        if (!subsShown()) {
            const std::wstring m = !message_.empty() ? message_ : link ? L"Подойдёт адрес .ics из вуза или Google Календаря." : has ? L"Группа выбрана." : L"Расписание загрузится с сайта вуза.";
            g.text(m, rectWH(r.left, y, width(r), 30), 12, fade(theme::dim, a));
            return;
        }
        g.text(L"Подгруппа", {r.left + 2, y + 4, r.left + 120, y + 28}, 12.5f, fade(theme::dim, a));
        for (size_t i = 0; i < 3 && i + 3 < zones.size(); ++i) {
            const bool on = sched_->sub() == (int)(i + 1) % 3;
            const Rect q = zones[i + 3].r;
            g.fill(q, 12, fade(on ? theme::accent : ColorF(1, 1, 1, .07f + .05f * zones[i + 3].hover), a));
            g.text(i == 2 ? L"обе" : i ? L"2" : L"1", q, 12, fade(on ? ColorF(0x07110b) : theme::text, a), Align::Center, theme::ui, 500);
        }
    }
    void drawFoot(Rect r, float a) {
        if (zones.size() < 4) return;
        auto& g = host.gfx();
        const Rect z{r.left, r.bottom - kFoot + 4, r.right, r.bottom + 2};
        const float h = zones[3].hover;
        const int s = sched_->sub();
        const bool subs = !sched_->isOwn() && !sched_->isIcal() && sched_->hasSubs();
        g.text(title() + (!subs ? L"" : s ? L" · подгруппа " + std::to_wstring(s) : L" · обе подгруппы"), {z.left, z.top, z.right - 64, z.bottom}, 10.5f, fade(theme::dim, a * (.75f + .25f * h)), Align::Left, theme::mono);
        g.text(L"сменить", z, 10.5f, fade(theme::accent, a * (.6f + .4f * h)), Align::Right, theme::mono);
        if (!sched_->isOwn() || zones.size() < 5) return;
        const Rect q = zones[4].r, t{q.left + 8, q.top, q.right - 8, q.bottom};
        const bool typing = host.typing(this);
        g.fill(q, 8, fade(ColorF(1, 1, 1, .07f), a * (typing ? 1.f : zones[4].hover)));
        if (typing) host.drawInput(t, 12.5f, a);
        else g.text(hint_.empty() ? L"+ пара: 10:00 лаб Физика, 305" : hint_, t, 12, fade(hint_.empty() ? theme::dim : theme::accent, a));
    }

    static std::wstring hm(int m) { wchar_t b[16]; swprintf_s(b, L"%d:%02d", m / 60, m % 60); return b; }

    void drawHead(Rect r, float a, int d, int t) {
        auto& g = host.gfx();
        int y, m, dd;
        civil(d, y, m, dd);
        SYSTEMTIME st{(WORD)y, (WORD)m, 0, (WORD)dd};
        wchar_t b[64];
        GetDateFormatEx(L"ru-RU", 0, &st, L"dddd, d MMMM", b, 64, nullptr);
        std::wstring date = b;
        const bool near_ = d == t || d == t + 1;
        std::wstring title = d == t ? L"Сегодня" : d == t + 1 ? L"Завтра" : date;
        CharUpperBuffW(title.data(), 1);
        g.text(title, {r.left, r.top, r.right - 60, r.top + 26}, 14, fade(theme::text, a), Align::Left, theme::ui, 600);
        if (near_) {
            const float w = g.textWidth(title, 14, theme::ui, 600);
            g.text(date, {r.left + w + 10, r.top + 1, r.right - 60, r.top + 27}, 11, fade(theme::dim, a), Align::Left, theme::mono);
        }
        for (int i : {0, 1}) {
            const Rect z = zones[i].r;
            const float cx = (z.left + z.right) / 2, cy = (z.top + z.bottom) / 2;
            g.circle(cx, cy, 12, fade(ColorF(1, 1, 1, .1f), a * zones[i].hover));
            g.icon(i ? Icon::Right : Icon::Left, cx, cy, 16, fade(theme::text, a * (.55f + .45f * zones[i].hover)));
        }
    }
    void drawLesson(const Lesson& l, Rect r, float a, int d, int t, int z) {
        auto& g = host.gfx();
        const float del = z < 0 ? 0 : zones[z].hover, row = z < 0 ? 0 : zones[z + 1].hover, edit = std::max(del, row);
        const int now = nowMinutes();
        const bool live = d == t && !l.gone && now >= l.start && now < l.end(), past = d < t || (d == t && now >= l.end());
        a *= l.gone ? .45f : past ? .5f : 1.f;
        if (live) g.fill({r.left - 8, r.top, r.right + 8, r.bottom - 2}, 10, fade(theme::accent, a * .08f));
        g.fill({r.left, r.top + 5, r.left + 3, r.bottom - 7}, 1.5f, fade(l.lab() ? theme::accent : ColorF(1, 1, 1, .25f), a));  // мятная полоска - лабораторная
        g.text(hm(l.start), {r.left + 11, r.top + 2, r.left + 56, r.top + 19}, 11.5f, fade(live ? theme::accent : theme::text, a), Align::Left, theme::mono, 500);
        g.text(hm(l.end()), {r.left + 11, r.top + 18, r.left + 56, r.top + 34}, 10, fade(theme::faint, a), Align::Left, theme::mono);
        const float rw = l.room.empty() ? 0 : g.textWidth(l.room, 11, theme::mono) + 2, x = r.left + 58;
        g.text(l.room, {r.right - rw, r.top + 2, r.right, r.top + 19}, 11, fade(theme::dim, a * (1 - edit)), Align::Right, theme::mono);
        if (edit > .01f) g.icon(Icon::Cross, r.right - 9, r.top + 17, 15, fade(theme::text, a * edit * (.45f + .55f * del)));
        const Rect n{x, r.top + 1, r.right - rw - 8, r.top + 19};
        g.text(l.name, n, 12.5f, fade(theme::text, a), Align::Left, theme::ui, 500);
        if (l.gone) g.fill({x, r.top + 10, std::min(n.right, x + g.textWidth(l.name, 12.5f, theme::ui, 500)), r.top + 11}, 0, fade(theme::text, a));
        std::wstring sub = l.type;
        if (l.sub && !sched_->sub()) sub += (sub.empty() ? L"" : L" · ") + std::to_wstring(l.sub) + L" подгруппа";
        if (!l.note.empty()) sub += (sub.empty() ? L"" : L" · ") + l.note;
        if (l.every) sub += (sub.empty() ? L"" : L" · ") + std::wstring(L"через неделю");
        if (row > .5f) sub = l.every ? L"нажми, если каждую неделю" : L"нажми, если через неделю";
        else if (del > .5f) sub = L"убрать пару";
        if (live && edit < .5f) sub += L" · ещё " + std::to_wstring(l.end() - now) + L" мин";
        g.text(sub, {x, r.top + 18, r.right, r.top + 34}, 10.5f, fade(theme::dim, a));
    }

    std::vector<Lesson> shown() const { auto v = sched_->day(current()); if (v.size() > kMax) v.resize(kMax); return v; }
    void stay() { day_ = current(); }        // после правки не перескакивать на другой день
    static const Lesson* upcoming(const std::vector<Lesson>& v, int now) {
        for (auto& l : v) if (!l.gone && l.end() > now) return &l;
        return nullptr;
    }
    int current() const {
        if (day_) return day_;
        const int t = today();
        if (upcoming(sched_->day(t), nowMinutes())) return t;
        for (int d = t + 1; d < t + 8; ++d) if (upcoming(sched_->day(d), -1)) return d;
        return t;
    }
    void go(int n) {
        day_ = current() + n;
        sched_->want(day_);
        fade_ = 0;
        host.relayout();
    }
    void fetch() {  // текущая неделя, а ближе к выходным и следующая
        const int t = today();
        sched_->want(t);
        if (mondayOf(t + 2) != mondayOf(t)) sched_->want(t + 2);
    }
    void refresh() {
        chip_.clear();
        const int t = today(), now = nowMinutes();
        auto tail = [](const Lesson& l) { return shortName(l.name) + (l.room.empty() ? L"" : L", " + l.room); };
        soon_ = false;
        const auto v = sched_->day(t), next = sched_->day(t + 1);
        if (auto* l = upcoming(v, now)) {
            const int left = l->start - now;
            soon_ = left <= 20;
            if (left <= 0) chip_ = L"до " + hm(l->end()) + L" " + tail(*l);
            else if (left <= 90) chip_ = L"через " + std::to_wstring(left) + L" мин " + tail(*l);
            else chip_ = hm(l->start) + L" " + tail(*l);
        } else if (auto* n = upcoming(next, -1); n && now >= 18 * 60) chip_ = L"завтра " + hm(n->start) + L" " + tail(*n);
    }
};
REGISTER_BLOCK(lessons, LessonsBlock)
