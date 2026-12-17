// Пары: ближайшая в свёрнутом виде, список на день в раскрытом.
#include "../schedule.h"

class LessonsBlock : public Block {
public:
    explicit LessonsBlock(Host& h) : Block(h), sched_(Schedule::get(h)) {
        zones.resize(3);
        zones[0].click = [this] { go(-1); };
        zones[1].click = [this] { go(1); };
        zones[2].click = [this] { day_ = 0; fade_ = 0; host.relayout(); };   // клик по дате возвращает к ближайшему дню
        sched_->listen(this, [this] { refresh(); host.relayout(); });
    }
    ~LessonsBlock() override { sched_->unlisten(this); }
    const wchar_t* page() override { return L"пары"; }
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
    float panelHeight() override { return kHead + std::max<size_t>(shown().size(), 1) * kRow; }
    void layout(Rect r) override {
        zones[0].r = rectWH(r.right - 52, r.top, 26, 26);
        zones[1].r = rectWH(r.right - 26, r.top, 26, 26);
        zones[2].r = rectWH(r.left, r.top, 220, 26);
        zones[2].on = day_ != 0;
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        const int d = current(), t = today();
        drawHead(r, a, d, t);
        a *= smooth(fade_);
        const auto list = shown();
        if (list.empty()) {
            const auto s = sched_->state(d);
            g.text(s == Schedule::State::Ready ? L"Пар нет, отдыхай" : s == Schedule::State::Failed ? L"Сайт ИРНИТУ не ответил, попробую позже" : L"Загружаю…",
                   rectWH(r.left, r.top + kHead, width(r), kRow), 12.5f, fade(theme::dim, a));
            return;
        }
        for (size_t i = 0; i < list.size(); ++i)
            drawLesson(list[i], rectWH(r.left, r.top + kHead + i * kRow, width(r), kRow), a, d, t);
    }
    bool step(float dt) override { return approach(fade_, 1, dt, 12); }

private:
    static constexpr float kHead = 30, kRow = 38;
    static constexpr size_t kMax = 7;
    std::shared_ptr<Schedule> sched_;
    std::wstring chip_;
    bool soon_ = false;
    int day_ = 0;        // выбранный день, 0 - ближайший с парами
    float fade_ = 1;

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
    void drawLesson(const Lesson& l, Rect r, float a, int d, int t) {
        auto& g = host.gfx();
        const int now = nowMinutes();
        const bool live = d == t && !l.gone && now >= l.start && now < l.end(), past = d < t || (d == t && now >= l.end());
        a *= l.gone ? .45f : past ? .5f : 1.f;
        if (live) g.fill({r.left - 8, r.top, r.right + 8, r.bottom - 2}, 10, fade(theme::accent, a * .08f));
        g.fill({r.left, r.top + 5, r.left + 3, r.bottom - 7}, 1.5f, fade(l.lab() ? theme::accent : ColorF(1, 1, 1, .25f), a));  // мятная полоска - лабораторная
        g.text(hm(l.start), {r.left + 11, r.top + 2, r.left + 56, r.top + 19}, 11.5f, fade(live ? theme::accent : theme::text, a), Align::Left, theme::mono, 500);
        g.text(hm(l.end()), {r.left + 11, r.top + 18, r.left + 56, r.top + 34}, 10, fade(theme::faint, a), Align::Left, theme::mono);
        const float rw = l.room.empty() ? 0 : g.textWidth(l.room, 11, theme::mono) + 2, x = r.left + 58;
        g.text(l.room, {r.right - rw, r.top + 2, r.right, r.top + 19}, 11, fade(theme::dim, a), Align::Right, theme::mono);
        const Rect n{x, r.top + 1, r.right - rw - 8, r.top + 19};
        g.text(l.name, n, 12.5f, fade(theme::text, a), Align::Left, theme::ui, 500);
        if (l.gone) g.fill({x, r.top + 10, std::min(n.right, x + g.textWidth(l.name, 12.5f, theme::ui, 500)), r.top + 11}, 0, fade(theme::text, a));
        std::wstring sub = l.type;
        if (!l.note.empty()) sub += (sub.empty() ? L"" : L" · ") + l.note;
        if (live) sub += L" · ещё " + std::to_wstring(l.end() - now) + L" мин";
        g.text(sub, {x, r.top + 18, r.right, r.top + 34}, 10.5f, fade(theme::dim, a));
    }

    std::vector<Lesson> shown() const { auto v = sched_->day(current()); if (v.size() > kMax) v.resize(kMax); return v; }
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
