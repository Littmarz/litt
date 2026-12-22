// Характер: два глаза в свёрнутом острове. Моргают редко, иногда косятся в сторону, под музыку щурятся.
// Спят, когда к компьютеру 10 минут никто не притрагивался; ночью, если ты за ним, сонные и полуприкрытые.
// 16 декабря в колпаке. Хмурятся, если до зачёта меньше недели, а лабы по этому предмету не сданы.
// За предмет с автоматом не хмурятся, без отметок в лабах - тоже. Рисунок свой, из простых фигур.
#include "../audio.h"
#include "../schedule.h"
#include <fstream>
#include <random>

class EyesBlock : public Block {
public:
    explicit EyesBlock(Host& h) : Block(h), sched_(Schedule::get(h)) {}
    ~EyesBlock() override { stop(); }
    const wchar_t* page() override { return L""; }
    bool pinnedChip() override { return host.cfg().eyes; }

    void start() override {
        if (!host.cfg().eyes || on_) return;
        on_ = true;
        audio_.start([this] { host.post([this] { audio_.reopen(); }); });
        sched_->listen(this, [this] { judge(); });
        sched_->want(today());
        sched_->want(today() + 7);
        judge();
        next_ = GetTickCount64() + pause();
    }
    void stop() override {
        if (!on_) return;
        on_ = false;
        audio_.stop();
        sched_->unlisten(this);
    }

    float chipWidth(Side s) override { return s == Side::Left && host.cfg().eyes ? 32.f : 0; }
    void drawChip(Side, Rect r, float a) override {
        auto& g = host.gfx();
        const float cy = (r.top + r.bottom) / 2 + 1, xs[2] = {r.left + 10, r.left + 22};
        const bool night = asleep();
        // Насколько открыты: моргание - быстро вниз и обратно; из прищура под музыку, хмурого и сонного взгляда берём самый узкий.
        float open = night ? 0.f : 1 - std::sin(std::clamp(blink_, 0.f, 1.f) * 3.14159f);
        if (!night) open *= std::min({frown_ ? .62f : 1.f, music_ ? .45f : 1.f, sleepy() ? .5f : 1.f});
        for (int i = 0; i < 2; ++i) {
            const float cx = xs[i], h = std::max(1.6f, 10.5f * open), w = 7.5f;
            const Rect eye{cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2};
            if (h <= 2.f) { g.fill({cx - w / 2 - .5f, cy - .8f, cx + w / 2 + .5f, cy + .8f}, .8f, fade(theme::dim, a)); continue; }   // закрыт
            g.fill(eye, std::min(w, h) / 2, fade(theme::text, a * .92f));
            g.pushClip(eye, std::min(w, h) / 2);
            g.circle(cx + look_ * 1.6f, cy + (frown_ ? 1.2f : .6f), 2.3f, fade(theme::bg, a));
            g.popClip();
            if (frown_) brow(cx, cy - h / 2 - 2.2f, i == 0, a);
        }
        if (party()) cap(r.left + 10, cy - 5.5f, a);
    }

    bool step(float dt) override {
        bool moving = false;
        if (blinking_) {
            blink_ += dt / .16f;
            if (blink_ >= 1) { blink_ = 0; blinking_ = false; }
            moving = true;
        }
        moving |= approach(look_, lookTo_, dt, 9);
        return moving;
    }
    UINT tick(bool open) override {
        if (!host.cfg().eyes || open) return 0;
        const ULONGLONG n = GetTickCount64();
        return (UINT)std::clamp<long long>((long long)next_ - (long long)n, 50, 2500);   // заодно раз в 2,5 с слушаем, играет ли звук
    }
    void onTick() override {
        const ULONGLONG n = GetTickCount64();
        const bool was = music_, slept = asleep(), drowsy = sleepy();
        const float p = audio_.peak();
        music_ = p > .02f && lastPeak_ > .02f;          // два раза подряд - значит, правда играет
        lastPeak_ = p;
        if (n >= next_) {
            next_ = n + pause();
            if (!asleep()) {
                if (dice_(rng_) < 3) lookTo_ = dice_(rng_) < 5 ? -1.f : 1.f;   // иногда косятся
                else { lookTo_ = 0; blinking_ = true; blink_ = 0; }
            }
            if (today() != day_) judge();                  // наступил новый день
        }
        if (blinking_ || music_ != was || look_ != lookTo_ || slept != asleep() || drowsy != sleepy()) host.animate();
    }

private:
    std::shared_ptr<Schedule> sched_;
    Audio audio_;
    bool on_ = false, blinking_ = false, music_ = false, frown_ = false;
    float blink_ = 0, look_ = 0, lookTo_ = 0, lastPeak_ = 0;
    int day_ = 0;
    ULONGLONG next_ = 0;
    std::mt19937 rng_{std::random_device{}()};
    std::uniform_int_distribution<int> dice_{0, 9};

    ULONGLONG pause() { return 3500 + (ULONGLONG)(std::uniform_int_distribution<int>(0, 5000)(rng_)); }
    // Спят, когда мышь и клавиатура не трогались 10 минут. Проверяется на том же редком тике.
    static bool asleep() {
        LASTINPUTINFO li{sizeof li};
        return GetLastInputInfo(&li) && GetTickCount() - li.dwTime >= 10 * 60 * 1000;
    }
    static bool sleepy() { return nowMinutes() < 7 * 60; }   // с полуночи до семи - сонные
    static bool party() { int y, m, d; civil(today(), y, m, d); return m == 12 && d == 16; }

    // Хмуримся, если зачёт меньше чем через неделю, а в лабах этого предмета есть несданные.
    void judge() {
        day_ = today();
        bool f = false;
        std::vector<std::pair<std::wstring, std::string>> labs;
        std::ifstream in(dataFile(L"labs.txt"), std::ios::binary);
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (const size_t t = line.find('\t'); t != std::string::npos) labs.push_back({wide(line.substr(0, t)), line.substr(t + 1)});
        }
        for (int d = day_; d < day_ + 7 && !f && !labs.empty(); ++d)
            for (auto& l : sched_->day(d)) {
                const bool credit = l.type.find(L"ачёт") != std::wstring::npos || l.type.find(L"ачет") != std::wstring::npos;
                if (!credit || l.exam() || l.gone || sched_->passed(l.name, d)) continue;
                for (auto& [name, st] : labs)
                    if (Schedule::sameSubject(name, l.name) && st.find_first_of("01") != std::string::npos) f = true;
            }
        if (f != frown_) { frown_ = f; host.animate(); }
    }

    void line(float x1, float y1, float x2, float y2, ColorF c, float w) {
        auto* dc = host.gfx().dc();
        ComPtr<ID2D1SolidColorBrush> b;
        if (SUCCEEDED(dc->CreateSolidColorBrush(c, &b))) dc->DrawLine({x1, y1}, {x2, y2}, b.Get(), w);
    }
    void brow(float cx, float y, bool left, float a) {   // к переносице ниже - сердитый вид
        const float k = left ? 1.f : -1.f;
        line(cx - 4.5f * k, y - 2, cx + 3.5f * k, y + .8f, fade(theme::warn, a), 1.6f);
    }
    void cap(float cx, float bottom, float a) {          // праздничный колпак на левом глазу
        auto* dc = host.gfx().dc();
        ComPtr<ID2D1Factory> f;
        dc->GetFactory(&f);
        ComPtr<ID2D1PathGeometry> geo;
        ComPtr<ID2D1GeometrySink> s;
        ComPtr<ID2D1SolidColorBrush> b;
        if (!f || FAILED(f->CreatePathGeometry(&geo)) || FAILED(geo->Open(&s)) || FAILED(dc->CreateSolidColorBrush(fade(theme::accent, a), &b))) return;
        s->BeginFigure({cx - 4.5f, bottom}, D2D1_FIGURE_BEGIN_FILLED);
        s->AddLine({cx + 4.5f, bottom});
        s->AddLine({cx + 1.2f, bottom - 7});
        s->EndFigure(D2D1_FIGURE_END_CLOSED);
        s->Close();
        dc->FillGeometry(geo.Get(), b.Get());
        host.gfx().circle(cx + 1.2f, bottom - 7.3f, 1.3f, fade(theme::text, a));
    }
};
REGISTER_BLOCK(eyes, EyesBlock)
