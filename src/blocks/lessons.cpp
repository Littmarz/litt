// Пары: в свёрнутом виде ближайшая, в раскрытом список на день.
#include "../sources.h"
#include <ctime>

int labsLeft(Schedule& s);   // labs.cpp

class LessonsBlock : public Block {
public:
    explicit LessonsBlock(Host& h) : Block(h), sched_(Schedule::get(h)) {
        sched_->listen(this, [this] { refresh(); host.relayout(); });
    }
    ~LessonsBlock() override { sched_->unlisten(this); }
    const wchar_t* page() override { return L"учёба"; }
    bool section() override { return true; }
    bool solo() override { return picking_; }
    bool busy() override { return picking_ && !applied_; }
    void pageClosed() override { closePicker(); scroll_ = -1; }
    void start() override { if (!host.typing(this)) day_ = 0; fetch(); refresh(); }   // недописанная пара помнит свой день

    // ---- свёрнутый вид ----
    int chipRank() override { return chip_.empty() ? 0 : 3; }
    float chipWidth(Side s) override {
        if (s != Side::Center || chip_.empty()) return 0;
        return std::min(host.gfx().textWidth(chip_, 11.5f), 210.f) + 16;
    }
    void drawChip(Side, Rect r, float a) override {
        auto& g = host.gfx();
        g.circle(r.left + 4, (r.top + r.bottom) / 2, 1.6f, fade(soon_ ? theme::accent : theme::faint, a));
        r.left += 11;
        swap_.draw(host, chip_, a, [&](const std::wstring& t, float k) { g.text(t, r, 11.5f, fade(soon_ ? theme::text : theme::dim, k)); });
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
        if (!picking() && labsView()) return kSwitch;   // под переключателем - лабы
        return (picking() ? 0.f : kSwitch) + pairsHeight();
    }
    float pairsHeight() {
        if (picking()) {
            if (schoolStep()) return kHead + rows().size() * kPick;
            return kHead + kField + (found_.empty() ? 34.f : std::min(found_.size(), kMaxPick) * kPick + (found_.size() > kMaxPick ? 12.f : 0.f)) + kFoot;
        }
        return kHead + std::clamp<size_t>(shown().size(), 1, kRows) * kRow + (sched_->isOwn() ? kPick : 0.f) + kFoot;
    }
    void layout(Rect r) override {
        size_t n = 0;
        auto put = [&](Rect z, bool on, std::function<void()> f) {
            if (zones.size() <= n) zones.emplace_back();
            zones[n].r = z; zones[n].on = on; zones[n].click = std::move(f);
            ++n;
        };
        // Переключатель «пары | лабы» (выбор запоминается). Его зоны - в конце: остальной код берёт зоны по номерам.
        const Rect whole = r;
        auto toggles = [&] {
            sw_ = n;
            left_ = labsLeft(*sched_);
            put(rectWH(whole.left - 6, whole.top, 58, 26), true, [this] { view(L"pairs"); });
            put(rectWH(whole.left + 56, whole.top, 74, 26), true, [this] { view(L"labs"); });
        };
        if (!picking()) {
            r.top += kSwitch;
            if (labsView()) { toggles(); zones.resize(n); return; }
        }
        if (picking()) layoutPicker(r, put);
        else {
            put(rectWH(r.right - 52, r.top, 26, 26), true, [this] { go(-1); });
            put(rectWH(r.right - 26, r.top, 26, 26), true, [this] { go(1); });
            put(rectWH(r.left, r.top, 220, 26), day_ != 0, [this] { day_ = 0; fade_ = 0; host.relayout(); });   // клик по дате возвращает к ближайшему дню
            put({r.left - 8, r.bottom - kFoot + 4, r.right + 8, r.bottom + 2}, true, [this] { openPicker(); });
            if (sched_->isOwn()) {   // своё расписание правится прямо здесь
                put({r.left - 8, r.bottom - kFoot - kPick + 2, r.right + 8, r.bottom - kFoot + 2}, true, [this] { typePair(); });
                const auto list = shown();
                const size_t from = first(list);
                for (size_t i = from; i < std::min(list.size(), from + kRows); ++i) {
                    const float y = r.top + kHead + (i - from) * kRow;
                    put(rectWH(r.right - 96, y + 18, 72, 18), !list[i].exam(), [this, n = list[i].name] { togglePassed(n); });
                    put(rectWH(r.right - 22, y + 3, 26, 28), true, [this, o = list[i].own] { stay(); sched_->removeOwn(o); });
                    put({r.left, y, r.right - 24, y + kRow - 2}, true, [this, o = list[i].own] { stay(); sched_->toggleEvery(o, day_); });
                }
            } else {
                const auto list = shown();
                const size_t from = first(list);
                for (size_t i = from; i < std::min(list.size(), from + kRows); ++i)      // клик по паре - автомат по предмету
                    put({r.left - 8, r.top + kHead + (i - from) * kRow, r.right + 8, r.top + kHead + (i - from + 1) * kRow - 2}, !list[i].exam(), [this, n = list[i].name] { togglePassed(n); });
            }
        }
        if (!picking()) toggles();
        zones.resize(n);
    }
    bool wheel(int d) override {
        if (!picking()) {
            const auto list = shown();
            if (list.size() <= kRows) return false;
            scroll_ = std::clamp((int)first(list) + (d < 0 ? 1 : -1), 0, (int)(list.size() - kRows));
            host.relayout();
            return true;
        }
        if (schoolStep() || found_.size() <= kMaxPick) return false;
        if (d < 0 && first_ + kMaxPick < found_.size()) ++first_;
        if (d > 0 && first_ > 0) --first_;
        host.relayout();
        return true;
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        if (picking()) { drawPicker(r, a * smooth(fade_)); return; }
        drawSwitch(r, a);
        r.top += kSwitch;
        if (labsView()) return;
        const int d = current(), t = today();
        drawFoot(r, a);
        drawHead(r, a, d, t);
        a *= smooth(fade_);
        const auto list = shown();
        if (list.empty()) {
            const auto s = sched_->state(d);
            g.text(s == Schedule::State::Ready ? (sched_->isOwn() ? L"На этот день пар нет" : L"Пар нет, отдыхай") : s == Schedule::State::Unknown ? L"Сайт этот день пока не показывает" : s == Schedule::State::Failed ?
                   (sched_->isIcal() ? L"Календарь не открылся, проверь ссылку" : L"Сайт вуза не ответил, попробую позже") : L"Загружаю…",
                   rectWH(r.left, r.top + kHead, width(r), kRow), 12.5f, fade(theme::dim, a));
            return;
        }
        const size_t from = first(list);
        for (size_t i = 0; i < kRows && from + i < list.size(); ++i)
            drawLesson(list[from + i], rectWH(r.left, r.top + kHead + i * kRow, width(r), kRow), a, d, t, i);
        drawScroll(g, {r.left, r.top + kHead + 4, r.right, r.top + kHead + kRows * kRow - 6}, from, kRows, list.size(), a);
    }
    bool step(float dt) override { return approach(fade_, 1, dt, 12); }

private:
    static constexpr float kSwitch = 32, kHead = 30, kRow = 38, kFoot = 26, kField = 36, kPick = 27;
    static constexpr size_t kRows = 5, kMaxPick = 6;
    static constexpr int kSoon = 20;      // за сколько минут пара появляется в свёрнутом виде
    std::shared_ptr<Schedule> sched_;
    std::wstring chip_;
    Swap swap_;
    bool soon_ = false;
    int scroll_ = -1;    // первая показанная пара, -1 - ближайшая
    int day_ = 0;        // выбранный день, 0 - ближайший с парами
    float fade_ = 1;
    // выбор расписания
    bool picking_ = false;
    int left_ = -1;              // сколько лаб осталось сдать, для переключателя
    size_t sw_ = 0;              // номер первой зоны переключателя
    bool labsView() const { return host.cfg().study == L"labs"; }
    void view(const wchar_t* v) {
        if (host.cfg().study == v) return;
        host.cfg().study = v;
        host.cfg().save();
        host.relayout();
    }
    void drawSwitch(Rect r, float a) {
        auto& g = host.gfx();
        const bool labs = labsView();
        const float y = r.top, w1 = g.textWidth(L"пары", 14, theme::ui, 600), w2 = g.textWidth(L"лабы", 14, theme::ui, 600), x2 = r.left + 62;
        g.text(L"пары", {r.left, y, r.left + 56, y + 26}, 14, fade(labs ? theme::dim : theme::text, a * (labs ? .8f + .2f * zones[sw_].hover : 1.f)), Align::Left, theme::ui, 600);
        g.text(L"лабы", {x2, y, x2 + 70, y + 26}, 14, fade(labs ? theme::text : theme::dim, a * (labs ? 1.f : .8f + .2f * zones[sw_ + 1].hover)), Align::Left, theme::ui, 600);
        const float ux = labs ? x2 : r.left, uw = labs ? w2 : w1;
        g.fill({ux, y + 25, ux + uw, y + 27}, 1, fade(theme::accent, a));
        if (!labs && left_ > 0) g.text(std::to_wstring(left_), {x2 + w2 + 4, y + 1, x2 + w2 + 30, y + 15}, 9.5f, fade(theme::accent, a * .85f), Align::Left, theme::mono);
        if (labs && left_ >= 0) g.text(left_ ? L"осталось сдать: " + std::to_wstring(left_) : L"всё сдано", {x2 + 80, y, r.right, y + 26}, 11, fade(left_ ? theme::dim : theme::accent, a), Align::Right, theme::mono);
    }
    bool applied_ = false;                // группу уже выбрали, осталось только закрыть
    bool schools_ = false;                // шаг "где учишься"
    int level_ = 0;                       // список мест: 0 - ИРНИТУ и "другой", 1 - остальное, 2 - другие города
    std::wstring source_;                 // выбранное место, пока группа ещё не подтверждена
    std::vector<Schedule::Group> found_;
    size_t first_ = 0;
    std::wstring message_, hint_;
    int search_ = 0;     // номер последнего поиска, ответы на старые не нужны

    bool picking() const { return picking_ || !sched_->ready(); }
    bool schoolStep() const { return schools_ || source_.empty(); }
    struct Row { std::wstring key, title, side; };
    std::vector<Row> rows() const {
        std::vector<Row> v;
        for (auto& s : Schedule::schools()) {
            const int level = std::wstring(s.key) == L"istu" ? 0 : s.irkutsk ? 1 : 2;
            if (level == level_) v.push_back({s.key, s.title, L""});
        }
        if (level_ == 0) v.push_back({L">", L"Другой вуз или колледж", L"выбрать"});
        if (level_ == 1) {
            v.push_back({L"ical", L"Календарь по ссылке", L"iCal"});
            v.push_back({L"own", L"Впишу пары сам", L"для любого места"});
            v.push_back({L">", L"Вузы других городов", L""});
        }
        if (level_) v.push_back({L"<", L"Назад", L""});
        return v;
    }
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
        picking_ = true; applied_ = false; fade_ = 0;
        source_ = sched_->source();
        schools_ = sched_->isOwn();
        if (!schools_) type(); else host.relayout();
    }
    void closePicker() { host.cancelInput(this); picking_ = schools_ = applied_ = false; level_ = 0; source_.clear(); found_.clear(); message_.clear(); hint_.clear(); first_ = 0; ++search_; }
    void pickSchool(const std::wstring& key) {
        host.cancelInput(this);
        picking_ = true; applied_ = false; schools_ = false; source_ = key; fade_ = 0;
        found_.clear(); message_.clear(); first_ = 0; ++search_;
        if (key == L"own") { closePicker(); day_ = today(); sched_->setOwn(); host.relayout(); }
        else type();
    }
    static std::wstring askFor(const Schedule::School& s) { return std::wstring(L"например, ") + s.example + L" и Enter"; }
    void type() {
        picking_ = true; applied_ = false;
        if (source_ == L"ical") host.input(this, L"Ctrl+V и Enter", [this](const std::wstring& s) { return useLink(s); });
        else if (auto* s = school(source_)) host.input(this, askFor(*s), [this](const std::wstring& q) { search(q); return true; });
        host.relayout();
    }
    static std::wstring trimmed(std::wstring q) {
        while (!q.empty() && q.front() == L' ') q.erase(0, 1);
        while (!q.empty() && q.back() == L' ') q.pop_back();
        return q;
    }
    bool useLink(std::wstring s) {
        s = trimmed(s);
        std::wstring low = s;
        CharLowerW(low.data());
        if (low.rfind(L"webcal://", 0) == 0) s = L"https://" + s.substr(9);
        else if (low.rfind(L"https://", 0) && low.rfind(L"http://", 0)) { message_ = L"Это не ссылка. Нужна вида https://…"; host.relayout(); return false; }
        closePicker();
        day_ = 0; fade_ = 0;
        sched_->setCalendar(s);
        fetch();
        host.relayout();
        return true;
    }
    void typePair() {
        hint_.clear();
        stay();
        host.input(this, L"10:00 лаб Физика, 305", [this](const std::wstring& s) {
            Lesson l;
            const bool ok = parseTyped(s, l);
            if (ok) sched_->addOwn(day_, l);
            hint_ = ok ? L"" : L"начни со времени: 10:00 Физика, 305";
            host.relayout();
            return ok;
        });
        host.relayout();
    }
    void search(std::wstring q) {
        q = trimmed(q);
        if (q.empty()) return;
        picking_ = true;
        found_.clear(); first_ = 0;
        const int id = ++search_;
        if (source_.find(L'.') != std::wstring::npos && q.size() < 3) { message_ = L"Впиши хотя бы три знака"; host.relayout(); return; }
        message_ = L"Ищу…";
        sched_->find(source_, q, [this, id, q](bool ok, std::vector<Schedule::Group> v) {
            if (id != search_) return;
            found_ = std::move(v);
            auto* s = school(source_);
            message_ = !ok ? L"Сайт вуза не ответил, попробуй ещё раз" : std::wstring(L"Такой группы нет, попробуй короче: ") + (s ? s->example : L"");
            if (!found_.empty()) message_.clear();
            else if (s) host.draft(this, askFor(*s), q);   // кликнешь по полю - поправишь, а не впишешь заново
            fade_ = 0;
            host.relayout();
        });
        host.relayout();
    }
    void choose(const Schedule::Group g, int sub) {
        host.cancelInput(this);
        applied_ = picking_ = true;            // остаёмся здесь, чтобы выбрать подгруппу
        found_.clear(); message_.clear(); first_ = 0;
        day_ = 0;
        sched_->setGroup(source_, g, sub);
        fetch();
        host.relayout();
    }
    std::vector<int> subChoices() const { auto v = sched_->subs(); if (v.size() > 5) v.resize(5); v.push_back(0); return v; }   // 0 - все
    static Rect subChip(Rect r, size_t i, size_t n) { return rectWH(r.right - 48 - (n - 1 - i) * 44.f, r.top + kHead + kField + 4, i + 1 == n ? 48.f : 40.f, 24); }

    template <class Put> void layoutPicker(Rect r, Put put) {
        put(rectWH(r.right - 70, r.top, 70, 26), sched_->ready(), [this] { closePicker(); fade_ = 0; host.relayout(); });
        if (schoolStep()) {
            float y = r.top + kHead;
            for (auto& x : rows()) {
                put(rectWH(r.left - 8, y, width(r) + 16, kPick), true, [this, key = x.key] {
                    if (key != L">" && key != L"<") { pickSchool(key); return; }
                    level_ += key == L">" ? 1 : -1;
                    fade_ = 0; host.relayout();
                });
                y += kPick;
            }
            return;
        }
        const float y = r.top + kHead + kField;
        put(rectWH(r.left - 4, r.top + kHead, width(r) + 8, 28), true, [this] { type(); });
        put({r.left - 8, r.bottom - kFoot + 4, r.right + 8, r.bottom + 2}, true, [this] { host.cancelInput(this); applied_ = false; picking_ = schools_ = true; level_ = 0; fade_ = 0; found_.clear(); message_.clear(); ++search_; host.relayout(); });
        if (!found_.empty())
            for (size_t i = first_; i < std::min(found_.size(), first_ + kMaxPick); ++i)
                put(rectWH(r.left - 8, y + (i - first_) * kPick, width(r) + 16, kPick), true, [this, i] { if (i < found_.size()) choose(found_[i], sched_->sub()); });
        else if (subsShown())
            for (size_t i = 0, n = subChoices().size(); i < n; ++i)
                put(subChip(r, i, n), true, [this, k = subChoices()[i]] { choose({sched_->group(), host.cfg().groupName}, k); });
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
            const auto list = rows();
            for (size_t i = 0; i < list.size() && i + 1 < zones.size(); ++i) {
                const Rect q = zones[i + 1].r, t{q.left + 8, q.top, q.right - 8, q.bottom};
                g.fill(q, 8, fade(ColorF(1, 1, 1, .07f), a * zones[i + 1].hover));
                g.text(list[i].title, t, 12.5f, fade(list[i].key == L"<" ? theme::dim : sched_->ready() && list[i].key == sched_->source() ? theme::accent : theme::text, a));
                if (!list[i].side.empty()) g.text(list[i].side, t, 10.5f, fade(theme::dim, a), Align::Right, theme::mono);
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
        g.text(L"сменить вуз", {r.left, r.bottom - kFoot + 4, r.right, r.bottom + 2}, 10.5f, fade(theme::accent, a * (.6f + .4f * zones[2].hover)), Align::Left, theme::mono);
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
        const auto subs = subChoices();
        for (size_t i = 0; i < subs.size() && i + 3 < zones.size(); ++i) {
            const bool on = sched_->sub() == subs[i];
            const Rect q = zones[i + 3].r;
            g.fill(q, 12, fade(on ? theme::accent : ColorF(1, 1, 1, .07f + .05f * zones[i + 3].hover), a));
            g.text(subs[i] ? std::to_wstring(subs[i]) : subs.size() > 3 ? L"все" : L"обе", q, 12, fade(on ? ColorF(0x07110b) : theme::text, a), Align::Center, theme::ui, 500);
        }
    }
    void drawFoot(Rect r, float a) {
        if (zones.size() < 4) return;
        auto& g = host.gfx();
        const long long old = sched_->stale(current());
        if (old) {                                 // не выдаём старое за свежее
            tm m{};
            localtime_s(&m, &old);
            wchar_t b[80];
            swprintf_s(b, L"сайт молчит, пары от %d.%02d, %d:%02d", m.tm_mday, m.tm_mon + 1, m.tm_hour, m.tm_min);
            g.text(b, {r.left, r.bottom - kFoot + 4, r.right - 64, r.bottom + 2}, 10.5f, fade(theme::warn, a), Align::Left, theme::mono);
        }
        const Rect z{r.left, r.bottom - kFoot + 4, r.right, r.bottom + 2};
        const float h = zones[3].hover;
        const int s = sched_->sub();
        const bool subs = !sched_->isOwn() && !sched_->isIcal() && sched_->hasSubs();
        if (!hint_.empty() && sched_->isOwn()) g.text(hint_, {z.left, z.top, z.right - 64, z.bottom}, 10.5f, fade(theme::warn, a), Align::Left, theme::mono);
        else if (!old) g.text(title() + (!subs ? L"" : s ? L" · подгруппа " + std::to_wstring(s) : (sched_->subs().size() > 2 ? L" · все подгруппы" : L" · обе подгруппы")), {z.left, z.top, z.right - 64, z.bottom}, 10.5f, fade(theme::dim, a * (.75f + .25f * h)), Align::Left, theme::mono);
        g.text(L"сменить", z, 10.5f, fade(theme::accent, a * (.6f + .4f * h)), Align::Right, theme::mono);
        if (!sched_->isOwn() || zones.size() < 5) return;
        const Rect q = zones[4].r, t{q.left + 8, q.top, q.right - 8, q.bottom};
        const bool typing = host.typing(this);
        g.fill(q, 8, fade(ColorF(1, 1, 1, .07f), a * (typing ? 1.f : zones[4].hover)));
        if (typing) host.drawInput(t, 12.5f, a);
        else g.text(L"+ пара: 10:00 лаб Физика, 305", t, 12, fade(theme::dim, a));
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
    void drawLesson(const Lesson& l, Rect r, float a, int d, int t, size_t i) {
        auto& g = host.gfx();
        const bool own = sched_->isOwn(), pass = sched_->passed(l, d);
        auto hover = [&](size_t z) { return z < zones.size() ? zones[z].hover : 0.f; };
        const float mark = own ? hover(5 + i * 3) : hover(4 + i);      // наведено на «автомат»
        const float del = own ? hover(6 + i * 3) : 0, row = own ? hover(7 + i * 3) : 0, edit = own ? std::max({del, row, mark}) : 0;
        const int now = nowMinutes();
        const bool live = d == t && !l.gone && !pass && now >= l.start && now < l.end(), past = d < t || (d == t && now >= l.end());
        const float full = a;
        a *= l.gone || pass ? .45f : past ? .5f : 1.f;
        if (!own) g.fill({r.left - 8, r.top, r.right + 8, r.bottom - 2}, 10, fade(ColorF(1, 1, 1, .05f), full * mark));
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
        if (pass) sub += (sub.empty() ? L"" : L" · ") + std::wstring(L"автомат");
        if (!own && mark > .5f) sub = pass ? L"нажми, чтобы снять автомат" : L"нажми, если автомат";
        else if (own && mark > .5f) sub = pass ? L"снять автомат" : L"весь предмет зачтён";
        else if (row > .5f) sub = l.every ? L"нажми, если каждую неделю" : L"нажми, если через неделю";
        else if (del > .5f) sub = L"убрать пару";
        if (live && edit < .5f) sub += L" · ещё " + std::to_wstring(l.end() - now) + L" мин";
        const bool ask = !own && mark > .5f;
        g.text(sub, {x, r.top + 18, r.right - (own ? 80.f * edit : 0.f), r.top + 34}, 10.5f, fade(theme::dim, ask ? full : a));
        if (own && edit > .01f && !l.exam()) g.text(L"автомат", {r.right - 94, r.top + 18, r.right - 26, r.top + 34}, 10.5f, fade(theme::accent, full * edit * (.55f + .45f * mark)), Align::Right, theme::mono);
    }

    std::vector<Lesson> shown() const { return sched_->day(current()); }
    size_t first(const std::vector<Lesson>& v) const {   // в длинный день список сам доезжает до текущей пары
        if (v.size() <= kRows) return 0;
        size_t i = 0;
        if (scroll_ >= 0) i = scroll_;
        else if (current() == today()) while (i < v.size() && v[i].end() <= nowMinutes()) ++i;
        return std::min(i, v.size() - kRows);
    }
    void togglePassed(const std::wstring& name) { stay(); sched_->togglePassed(name, day_); }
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
        scroll_ = -1;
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
        soon_ = !host.cfg().chipAll;
        if (host.cfg().chipAll) {            // ближайшая пара видна весь день, предметы с автоматом пропускаем
            auto next = [&](int d, int from) {
                auto v = sched_->day(d);
                std::erase_if(v, [&](auto& l) { return sched_->passed(l, d); });
                const Lesson* l = upcoming(v, from);
                return l ? *l : Lesson{};
            };
            if (const Lesson l = next(t, now); !l.name.empty()) {
                const int left = l.start - now;
                soon_ = left <= kSoon;
                if (left <= 0) chip_ = L"до " + hm(l.end()) + L" " + tail(l);
                else if (left <= 90) chip_ = L"через " + std::to_wstring(left) + L" мин " + tail(l);
                else chip_ = hm(l.start) + L" " + tail(l);
            } else if (const Lesson n = next(t + 1, -1); !n.name.empty() && now >= 18 * 60) chip_ = L"завтра " + hm(n.start) + L" " + tail(n);
            return;
        }
        for (auto& l : sched_->day(t))       // первая, которая вот-вот начнётся, даже если текущая ещё идёт
            if (const int left = l.start - now; !l.gone && left > 0 && left <= kSoon && !sched_->passed(l, t)) { chip_ = L"через " + std::to_wstring(left) + L" мин " + tail(l); break; }
    }
};
REGISTER_BLOCK(lessons, LessonsBlock)
