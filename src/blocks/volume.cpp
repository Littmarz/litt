// Громкость Windows: ползунок, клик по значку - без звука, колесо мыши над островом - громче/тише.
#include "../audio.h"
#include "../block.h"

class VolumeBlock : public Block {
public:
    explicit VolumeBlock(Host& h) : Block(h) {
        zones.resize(2);
        zones[0].click = [this] { audio_.setMuted(!mute_); };
        zones[1].drag = [this](float f, bool) { set(f); };
    }
    void start() override {
        audio_.start([this] { host.post([this] { audio_.reopen(); read(); }); });
        read();
        shown_ = vol_;
    }
    void stop() override { audio_.stop(); }

    float panelHeight() override { return 30; }
    void layout(Rect r) override {
        zones[0].r = rectWH(r.left - 4, r.top, 28, height(r));
        zones[1].r = {r.left + 30, r.top, r.right - 38, r.bottom};
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        const float cy = (r.top + r.bottom) / 2, v = mute_ ? 0 : shown_;
        g.icon(v <= 0.001f ? Icon::Mute : v < .5f ? Icon::VolumeLow : Icon::Volume, r.left + 9, cy, 18,
               fade(theme::dim, a * (1 + zones[0].hover * .6f)));
        const Rect t = zones[1].r;
        const float h = 4 + 2 * std::max(zones[1].hover, zones[1].press);
        Rect bar{t.left, cy - h / 2, t.right, cy + h / 2};
        g.fill(bar, h / 2, fade(ColorF(1, 1, 1, .11f), a));
        bar.right = lerp(bar.left, bar.right, v);
        if (width(bar) > 1) g.fill(bar, std::min(h, width(bar)) / 2, fade(theme::text, a * .9f));
        g.text(std::to_wstring((int)std::lround(vol_ * 100)), r, 11, fade(mute_ ? theme::faint : theme::dim, a), Align::Right, theme::mono);
    }
    bool step(float dt) override { return approach(shown_, vol_, dt, 22); }
    bool wheel(int d) override { set(vol_ + d / 120.f * .02f); return true; }

private:
    Audio audio_;
    float vol_ = 0, shown_ = 0;
    bool mute_ = false;
    void set(float v) {
        vol_ = clamp01(v);
        if (mute_) audio_.setMuted(false);
        audio_.setVolume(vol_);
        host.animate();
    }
    void read() {
        const float v = audio_.volume(); const bool m = audio_.muted();
        if (v == vol_ && m == mute_) return;
        vol_ = v; mute_ = m;
        if (host.isOpen()) host.animate(); else shown_ = vol_;  // свёрнутому острову перерисовка не нужна
    }
};
REGISTER_BLOCK(volume, VolumeBlock)
