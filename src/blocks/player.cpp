// Плеер: Яндекс Музыка и всё остальное, что видно в системных медиасессиях.
#include "../audio.h"
#include "../block.h"
#include "../lyrics.h"
#include "../media.h"

class PlayerBlock : public Block {
public:
    explicit PlayerBlock(Host& h) : Block(h), media_([this](const MediaState& s) { host.post([this, s] { onMedia(s); }); }) {
        zones.resize(5);
        zones[kPrev].click = [this] { dir_ = -1; media_.prev(); };
        zones[kToggle].click = [this] { if (m_.has) media_.toggle(); else openYandex(); };
        zones[kNext].click = [this] { dir_ = 1; media_.next(); };
        zones[kSeek].drag = [this](float f, bool done) {
            seek_ = f;
            if (done) { m_.pos = f * m_.end; m_.stamp = GetTickCount64(); media_.seek(m_.pos); seek_ = -1; }
            host.animate();
        };
        zones[kCover].click = [this] { if (!m_.has || m_.yandex()) openYandex(); };
    }

    void start() override {
        awake_ = true;
        media_.start(host.cfg().players == L"yandex" ? Media::Yandex : host.cfg().players == L"any" ? Media::Any : Media::Music);
        audio_.start([this] { host.post([this] { if (awake_) audio_.reopen(); }); });
    }
    void stop() override {
        awake_ = false;
        media_.stop();
        audio_.stop();
        for (auto& b : bar_) b = 0;
        quiet_ = true;   // после сна не показываем трек как новый
    }
    void releaseGfx() override { cur_.drop(); old_.drop(); }

    // ---- раскрытый вид ----
    float panelHeight() override { return m_.has ? 122.f + (words() ? kWords : 0.f) : 50.f; }   // высота не прыгает от строки к строке
    void layout(Rect r) override {
        const bool has = m_.has;
        zones[kCover].r = has ? rectWH(r.left, r.top + 4, 80, 80) : Rect{};
        const float x = r.left + 94, y = r.top + 67;
        zones[kPrev].r = rectWH(x - 4, y - 16, 32, 32);
        zones[kToggle].r = has ? rectWH(x + 32, y - 17, 34, 34) : rectWH(r.right - 34, r.top + 8, 34, 34);
        zones[kNext].r = rectWH(x + 70, y - 16, 32, 32);
        zones[kSeek].r = {r.left + 40, r.top + 96, r.right - 40, r.top + 118};
        zones[kPrev].on = has && m_.canPrev;
        zones[kNext].on = has && m_.canNext;
        zones[kSeek].on = has && m_.canSeek && m_.end > 0;
        zones[kCover].on = has;
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        if (!m_.has) {
            g.icon(Icon::Note, r.left + 16, r.top + 25, 22, fade(theme::faint, a));
            g.text(L"Ничего не играет", {r.left + 40, r.top + 6, r.right - 44, r.top + 26}, 13.5f, fade(theme::text, a), Align::Left, theme::ui, 600);
            g.text(L"открыть Яндекс Музыку", {r.left + 40, r.top + 25, r.right - 44, r.top + 43}, 11, fade(theme::dim, a), Align::Left, theme::mono);
            playButton(a, false);
            return;
        }
        // Мягкий свет от обложки позади плеера.
        const Rect gr{r.left - 16, r.top - 72, r.right + 16, r.bottom + 40};
        const float t = smooth(trans_);
        g.glow(old_.glowBmp(g), gr, a * .42f * (1 - t));
        g.glow(cur_.glowBmp(g), gr, a * .42f * t * smooth(cur_.fade));

        drawTrack(old_, r, a * clamp01(1 - t * 2.2f), -dir_ * 22 * t, 1 - .12f * t);
        drawTrack(cur_, r, a * clamp01(t * 1.6f - .6f), dir_ * 22 * (1 - t), .88f + .12f * t);

        for (int i : {kPrev, kNext}) {
            auto& z = zones[i];
            const float cx = (z.r.left + z.r.right) / 2, cy = (z.r.top + z.r.bottom) / 2, k = z.on ? 1.f : .3f;
            g.circle(cx, cy, 15, fade(ColorF(1, 1, 1, .1f), a * z.hover * k));
            g.icon(i == kPrev ? Icon::Prev : Icon::Next, cx + (i == kPrev ? -2 : 2) * z.press, cy, 20, fade(theme::text, a * k * (.82f + .18f * z.hover)));
        }
        playButton(a, m_.playing);

        const Rect nx = zones[kNext].r;
        eqRect_ = {nx.right + 10, nx.top + 6, nx.right + 10 + 5 * 5.f, nx.bottom - 6};
        if (host.cfg().bars) {        // живые полоски и в раскрытом виде
            const float ecy = (eqRect_.top + eqRect_.bottom) / 2;
            for (int i = 0; i < 5; ++i) {
                const float lv = !m_.playing ? 0.f : host.quiet() ? .3f : bar_[i % 4] * (i == 4 ? .7f : 1.f), h = 3 + 15 * lv, x = eqRect_.left + i * 5.f;
                g.fill({x, ecy - h / 2, x + 3, ecy + h / 2}, 1.5f, fade(m_.playing ? tone() : theme::faint, a * .9f));
            }
        }
        g.text(source(), {eqRect_.right + 8, nx.top, r.right, nx.bottom}, 10, fade(theme::faint, a), Align::Right, theme::mono);

        const double pos = seek_ >= 0 ? seek_ * m_.end : m_.now();
        const Rect z = zones[kSeek].r;
        const float cy = (z.top + z.bottom) / 2, hot = zones[kSeek].on ? std::max(zones[kSeek].hover, zones[kSeek].press) : 0, h = 3 + 2 * hot;
        Rect bar{z.left, cy - h / 2, z.right, cy + h / 2};
        g.fill(bar, h / 2, fade(ColorF(1, 1, 1, .13f), a));
        if (m_.end > 0) {
            bar.right = lerp(bar.left, bar.right, clamp01((float)(pos / m_.end)));
            if (width(bar) > 1) g.fill(bar, std::min(h, width(bar)) / 2, fade(tone(), a));
            g.circle(bar.right, cy, 5.5f * hot, fade(theme::text, a * hot));
        }
        g.text(timeText(pos), {r.left, z.top, z.left - 6, z.bottom}, 10.5f, fade(theme::dim, a), Align::Left, theme::mono);
        if (m_.end > 0) g.text(timeText(m_.end), {z.right + 2, z.top, r.right, z.bottom}, 10.5f, fade(theme::dim, a), Align::Right, theme::mono);
        if (words()) drawWords({r.left, z.bottom + 6, r.right, z.bottom + 6 + kWords - 6}, pos, a);
    }

    // ---- свёрнутый вид ----
    int chipRank() override { return chipVisible() ? 2 : 0; }
    float chipWidth(Side s) override {
        if (!chipVisible()) return 0;
        if (s == Side::Left) return 0;      // обложка только в раскрытом виде
        return s != Side::Center ? 26.f : host.cfg().chipAll ? 0.f : cur_.title.empty() ? 8.f : std::min(host.gfx().textWidth(cur_.title, 12.f), 150.f) + 14;
    }
    void drawChip(Side s, Rect r, float a) override {
        auto& g = host.gfx();
        const float cy = (r.top + r.bottom) / 2;
        a *= m_.playing ? 1.f : .55f;
        if (s == Side::Center) {
            titleSwap_.draw(host, cur_.title, a, [&](const std::wstring& t, float k) { g.text(t, {r.left + 4, r.top, r.right - 4, r.bottom}, 12, fade(theme::text, k * .92f)); });
            return;
        }
        barsRect_ = {r.right - 22, r.top + 5, r.right + 1, r.bottom - 5};
        for (int i = 0; i < 4; ++i) {
            const float still[4] = {.35f, .75f, .5f, .25f}, h = 3 + 12 * (!m_.playing ? 0.f : host.quiet() ? still[i] : bar_[i]), x = r.right - 20 + i * 5.f;
            g.fill({x, cy - h / 2, x + 3, cy + h / 2}, 1.5f, fade(m_.playing ? tone() : theme::dim, a));
        }
    }

    bool step(float dt) override {
        bool mv = approach(morph_, m_.playing ? 1.f : 0.f, dt, 18);
        if (trans_ < 1) { trans_ = std::min(1.f, trans_ + dt / .42f); mv = true; if (trans_ >= 1) { old_ = {}; dir_ = 1; } }
        if (cur_.art && cur_.fade < 1) { cur_.fade = std::min(1.f, cur_.fade + dt / .25f); mv = true; }
        return mv;
    }
    UINT tick(bool open) override {
        if (!m_.has) return 0;
        if (open) {
            if (!m_.playing) return 0;
            if (host.cfg().bars && !host.quiet()) return 70;
            const double p = m_.now();  // ровно к смене секунды на счётчике
            return (UINT)((1 - (p - std::floor(p))) * 1000 / m_.rate) + 10;
        }
        if (m_.playing) return host.cfg().bars && !host.quiet() && host.onChip(this) ? 70u : 0u;
        const ULONGLONG idle = GetTickCount64() - paused_;
        return idle < kHideAfter ? (UINT)(kHideAfter - idle) + 20 : 0;
    }
    void onTick() override {
        if (!m_.playing) { if (chipWas_ != chipVisible()) { chipWas_ = chipVisible(); host.relayout(); } return; }
        if (host.isOpen()) {  // только строка с прогрессом, полоски и текст песни
            const Rect z = zones[kSeek].r;
            if (host.cfg().bars && !host.quiet()) { levels(); host.invalidate(eqRect_); }
            host.invalidate({z.left - 42, z.top, z.right + 42, z.bottom});
            if (words()) host.invalidate(lyricRect_);
            return;
        }
        if (!host.onChip(this)) return;
        if (levels()) host.invalidate(barsRect_);
    }
    // Полоски идут от настоящего звука. Масштаб подстраивается, чтобы жили и при тихой музыке.
    bool levels() {
        const float raw = audio_.peak();
        top_ = std::max({raw, top_ * .985f, .0004f});
        const float p = std::pow(clamp01(raw / top_), 1.3f);
        static const float gain[4] = {.72f, 1.f, .86f, .6f}, fall[4] = {.52f, .62f, .46f, .56f};
        bool moved = false;
        for (int i = 0; i < 4; ++i) {
            seed_ = seed_ * 1664525u + 1013904223u;
            const float target = clamp01(p * gain[i] * (.55f + .6f * (seed_ >> 24) / 255.f));
            const float v = target > bar_[i] ? lerp(bar_[i], target, .75f) : lerp(bar_[i], target, fall[i]);
            moved = moved || std::fabs(v - bar_[i]) > .02f;
            bar_[i] = v;
        }
        return moved;
    }

private:
    enum { kPrev, kToggle, kNext, kSeek, kCover };
    static constexpr ULONGLONG kHideAfter = 60000;  // через минуту паузы остаются только часы

    struct Track {
        std::wstring title, artist;
        std::shared_ptr<Art> art;
        ComPtr<ID2D1Bitmap1> big, glow;
        float fade = 0;
        void drop() { big.Reset(); glow.Reset(); }
        ID2D1Bitmap1* bmp(Gfx& g) { if (!big && art) big = g.bitmap(Art::kSize, Art::kSize, art->px.data()); return big.Get(); }
        ID2D1Bitmap1* glowBmp(Gfx& g) { if (!glow && art) glow = g.bitmap(Art::kGlow, Art::kGlow, art->glow.data()); return glow.Get(); }
    };

    MediaState m_;
    Track cur_, old_;
    float trans_ = 1, morph_ = 0, seek_ = -1, bar_[4]{}, top_ = 0;
    Rect barsRect_{}, eqRect_{}, lyricRect_{};
    std::shared_ptr<Lyrics> words_;
    int shown_ = -2, from_ = -2;          // какая строка на экране и с какой идёт смена
    ULONGLONG swapAt_ = 0;
    std::wstring shownFor_;
    Swap titleSwap_;
    std::wstring wordsFor_;     // для какого трека искали
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);   // ответ сети может прийти, когда блока уже нет
    int dir_ = 1;
    unsigned seed_ = 7;
    bool awake_ = false, quiet_ = true, chipWas_ = false;
    ULONGLONG paused_ = 0;
    Audio audio_;
    Media media_;  // последним: его поток не должен пережить остальные поля

    bool chipVisible() const { return m_.has && (m_.playing || GetTickCount64() - paused_ < kHideAfter); }

    std::wstring source() const {
        if (m_.yandex()) return L"яндекс музыка";
        std::wstring s = m_.app;
        if (auto e = s.find(L'!'); e != std::wstring::npos) s.resize(e);
        if (auto d = s.rfind(L".exe"); d != std::wstring::npos) s.resize(d);
        CharLowerW(s.data());
        return s.size() > 22 ? s.substr(0, 22) : s;
    }
    void openYandex() {
        for (auto& p : host.cfg().launch)
            if (p.find(L"Яндекс Музыка") != std::wstring::npos || p.find(L"yandex.desktop.music") != std::wstring::npos) { ShellExecuteW(nullptr, nullptr, p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; }
        ShellExecuteW(nullptr, nullptr, L"https://music.yandex.ru", nullptr, nullptr, SW_SHOWNORMAL);
    }

    void onMedia(const MediaState& s) {
        if (!awake_) return;
        const bool had = m_.has, changed = s.title != m_.title || s.artist != m_.artist, wasPlaying = m_.playing;
        if (wasPlaying && !s.playing) paused_ = GetTickCount64();
        if (!had && s.has && !s.playing) paused_ = GetTickCount64() - kHideAfter;  // давно стоящая пауза чипа не заслуживает
        m_ = s;
        if (changed && s.has) {
            old_ = std::move(cur_);
            cur_ = {};
            cur_.title = s.title; cur_.artist = s.artist;
            trans_ = had && !quiet_ ? 0.f : 1.f;
        }
        if (s.art != cur_.art) {
            // Новая обложка приходит чуть позже названия; до неё держим место пустым.
            if (!changed || s.art != old_.art) { cur_.art = s.art; cur_.drop(); cur_.fade = 0; }
            else { cur_.art = s.art; cur_.fade = 1; }
        }
        if (host.cfg().lyrics && s.has) wantWords();
        else if (words_) { words_ = nullptr; wordsFor_.clear(); }
        chipWas_ = chipVisible();
        host.relayout();
        if (changed && s.has && s.playing && !quiet_ && !host.isOpen()) trackToast();
        quiet_ = false;
    }

    // Текст ищем один раз на трек. Если длительность ещё неизвестна, ждём её: по ней отсекаются чужие песни.
    bool words() const { return words_ && words_->synced() && host.cfg().lyrics && m_.has && wordsFor_ == m_.title + L"\t" + m_.artist; }
    void wantWords() {
        const std::wstring key = m_.title + L"\t" + m_.artist;
        if (key == wordsFor_ || m_.title.empty() || m_.end <= 0) return;
        wordsFor_ = key;
        words_ = nullptr;
        std::weak_ptr<int> alive = alive_;
        Host* h = &host;
        findLyrics(m_.title, m_.artist, m_.end, [this, key, alive, h](std::shared_ptr<Lyrics> l) {
            h->post([this, key, l, alive] {
                if (alive.expired() || key != wordsFor_) return;     // блок пересоздан или трек уже сменился
                words_ = l;
                host.relayout();
            });
        });
    }
    // Цвет обложки вместо своего зелёного; плавно переходит при смене трека.
    ColorF tone() const {
        const ColorF a = cur_.art && cur_.art->tint.a > 0 ? cur_.art->tint : theme::accent, b = old_.art && old_.art->tint.a > 0 ? old_.art->tint : theme::accent;
        const float t = smooth(trans_) * (cur_.art ? smooth(cur_.fade) : 1.f);
        const ColorF from = trans_ < 1 ? b : theme::accent;
        return {lerp(from.r, a.r, t), lerp(from.g, a.g, t), lerp(from.b, a.b, t), 1};
    }
    // Текст песни: строка, которая звучит, крупно и до двух строк с переносом; под ней мельче следующая.
    // Новая строка выезжает снизу и проявляется, старая уходит вверх и гаснет, 300 мс. Перемотка и новый трек - сразу, без анимации.
    static constexpr float kWords = 76, kBig = 15.5f, kSmall = 12;
    std::wstring wordAt(int i) const {
        if (i < 0 || i >= (int)words_->lines.size()) return L"";
        return words_->lines[i].second;
    }
    void drawWords(Rect r, double pos, float a) {
        auto& g = host.gfx();
        lyricRect_ = {r.left - 4, r.top - 20, r.right + 4, r.bottom + 4};
        const int i = words_->at(pos);
        const ULONGLONG now = GetTickCount64();
        if (shownFor_ != wordsFor_) { shownFor_ = wordsFor_; shown_ = i; swapAt_ = 0; }
        else if (i != shown_) {
            if (i == shown_ + 1 && seek_ < 0) { from_ = shown_; swapAt_ = now; }   // песня идёт дальше - красиво
            else swapAt_ = 0;                                                       // перемотали - сразу нужная строка
            shown_ = i;
        }
        const float t = swapAt_ ? smooth(std::min(1.f, (now - swapAt_) / 300.f)) : 1.f;
        if (t < 1) host.animate();
        const float boxH = kBig * 1.45f * 2, w = width(r);
        auto big = [&](int k, float dy, float al) {
            if (al <= .003f) return;
            std::wstring s = wordAt(k);
            const bool pause = s.empty();
            if (pause) s = L"♪";
            const float h = std::min(boxH, g.paragraphHeight(s, kBig, w, 600, true)), y = r.top + (boxH - h) / 2 + dy;
            g.pushClip({r.left - 4, r.top - 2, r.right + 4, r.top + boxH + 2}, 0);
            g.paragraph(s, {r.left, y, r.right, y + h}, kBig, fade(pause ? theme::faint : theme::text, a * al), 0, 600, true);
            g.popClip();
        };
        auto after = [&](int k, float dy, float al) {
            const std::wstring s = wordAt(k);
            if (s.empty() || al <= .003f) return;
            g.text(s, {r.left, r.top + boxH + 2 + dy, r.right, r.top + boxH + 22 + dy}, kSmall, fade(theme::faint, a * al), Align::Center);
        };
        if (t < 1) {
            big(from_, -22 * t, (1 - t) * (1 - t));         // старая уходит вверх и гаснет быстрее, чем приходит новая
            after(from_ + 1, -6 * t, 1 - t);                 // бывшая «следующая» тает на своём месте, пока растёт в главную
            big(shown_, 22 * (1 - t), t * t);
            after(shown_ + 1, 10 * (1 - t), t);
        } else {
            big(shown_, 0, 1);
            after(shown_ + 1, 0, 1);
        }
    }
    void trackToast() {
        auto& g = host.gfx();
        const std::wstring t = cur_.title, ar = cur_.artist;
        const float tw = g.textWidth(t, 12.5f, theme::ui, 600), aw = ar.empty() ? 0 : g.textWidth(ar, 12.5f);
        const float w = std::clamp(tw + aw + 60, 130.f, 380.f);
        host.toast(w, 3200, [this, t, ar, tw](Rect r, float a) {
            auto& g = host.gfx();
            cover(cur_, rectWH(r.left + 5, (r.top + r.bottom) / 2 - 11, 22, 22), 7, a);
            r.left += 36; r.right -= 14;
            const float w1 = std::min(tw + 2, width(r));
            g.text(t, {r.left, r.top, r.left + w1, r.bottom}, 12.5f, fade(theme::text, a), Align::Left, theme::ui, 600);
            if (r.right - r.left - w1 > 24) g.text(ar, {r.left + w1 + 8, r.top, r.right, r.bottom}, 12.5f, fade(theme::dim, a));
        });
    }
    void cover(Track& t, Rect r, float rad, float a) {
        auto& g = host.gfx();
        const float f = t.art ? smooth(t.fade) : 0;
        if (f < 1) {
            g.fill(r, rad, fade(ColorF(0x1c1f1e), a));
            g.icon(Icon::Note, (r.left + r.right) / 2, (r.top + r.bottom) / 2, width(r) * .55f, fade(theme::faint, a * (1 - f)));
        }
        g.image(t.bmp(g), r, rad, a * f);
    }
    void drawTrack(Track& t, Rect r, float a, float dx, float k) {
        if (a <= .003f || (t.title.empty() && t.artist.empty())) return;
        auto& g = host.gfx();
        const float s = 40 * k * (1 + .02f * zones[kCover].hover), cx = r.left + 40, cy = r.top + 44;
        const Rect c{cx - s, cy - s, cx + s, cy + s};
        cover(t, c, 14 * k, a);
        g.stroke(inflate(c, -.5f), 13.5f * k, fade(ColorF(1, 1, 1, .08f), a));
        const float x = r.left + 94 + dx;
        g.text(t.title, {x, r.top + 5, r.right + std::min(dx, 0.f), r.top + 27}, 15.5f, fade(theme::text, a), Align::Left, theme::ui, 600);
        g.text(t.artist, {x, r.top + 26, r.right + std::min(dx, 0.f), r.top + 45}, 12.5f, fade(theme::dim, a));
    }
    void playButton(float a, bool) {
        auto& g = host.gfx();
        auto& z = zones[kToggle];
        const float cx = (z.r.left + z.r.right) / 2, cy = (z.r.top + z.r.bottom) / 2, r = 17 * (1 + .05f * z.hover - .1f * z.press);
        g.circle(cx, cy, r, fade(tone(), a * (.92f + .08f * z.hover)));
        const ColorF ink(0x07110b);
        const float m = m_.has ? morph_ : 0;
        g.icon(Icon::Play, cx + .5f, cy, 19 * (1 - .4f * m), fade(ink, a * (1 - m)));
        g.icon(Icon::Pause, cx, cy, 19 * (.6f + .4f * m), fade(ink, a * m));
    }
};
REGISTER_BLOCK(player, PlayerBlock)
