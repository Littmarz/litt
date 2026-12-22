// Часы, дата и заряд. В свёрнутом виде: время по центру, рядом заряд, если заряжается или садится.
#include "../block.h"

float drawGadgets(Rect r, float a);   // gadgets.cpp: заряд устройств справа налево, возвращает ширину

class ClockBlock : public Block {
public:
    using Block::Block;
    const wchar_t* page() override { return L""; }
    void start() override { readPower(false); }
    void powerChanged() override { readPower(true); }

    int chipRank() override { return 1; }
    float chipWidth(Side s) override {
        if (s == Side::Center) return 46;
        if (s == Side::Right && showBattery()) return 40;
        return 0;
    }
    void drawChip(Side s, Rect r, float a) override {
        if (s == Side::Center) time_.draw(host, clock(), a, [&](const std::wstring& t, float k) { host.gfx().text(t, r, 12.5f, fade(theme::text, k), Align::Center, theme::mono, 500); });
        else battery(r, a, Align::Center, &pctSwap_);
    }

    float panelHeight() override { return 24; }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        SYSTEMTIME t; GetLocalTime(&t);
        wchar_t d[64];
        GetDateFormatEx(L"ru-RU", 0, &t, L"ddd, d MMMM", d, 64, nullptr);
        g.text(d, r, 11, fade(theme::dim, a), Align::Left, theme::mono);
        g.text(clock(), r, 13, fade(theme::text, a), Align::Center, theme::mono, 600);
        float right = r.right;
        if (has_) right -= battery(r, a, Align::Right) + 12;
        const float mid = (r.left + r.right) / 2 + g.textWidth(clock(), 13, theme::mono, 600) / 2 + 10;
        drawGadgets({mid, r.top, right, r.bottom}, a);   // заряд наушников и мыши
    }
    UINT tick(bool) override {
        SYSTEMTIME t; GetLocalTime(&t);
        return (60 - t.wSecond) * 1000 - t.wMilliseconds + 20;
    }

private:
    bool has_ = false, ac_ = false;
    Swap time_, pctSwap_;
    int pct_ = 0;

    bool showBattery() const { return has_ && ((!ac_ && pct_ <= 20) || (host.cfg().chipAll && ac_ && pct_ < 95)); }
    static std::wstring clock() {
        SYSTEMTIME t; GetLocalTime(&t);
        wchar_t b[16]; swprintf_s(b, L"%02d:%02d", t.wHour, t.wMinute);
        return b;
    }
    void readPower(bool notify) {
        SYSTEM_POWER_STATUS p;
        if (!GetSystemPowerStatus(&p)) return;
        const bool ac = p.ACLineStatus == 1, before = showBattery(), plugged = ac && !ac_, had = has_;
        const int was = pct_;
        has_ = p.BatteryFlag != 128 && p.BatteryFlag != 255 && p.BatteryLifePercent <= 100;
        ac_ = ac;
        pct_ = p.BatteryLifePercent;
        if (before != showBattery()) host.relayout();
        else if (notify) host.animate();
        const int low = !ac && has_ && notify && host.cfg().popups ? (pct_ <= 10 && was > 10 ? 10 : pct_ <= 20 && was > 20 ? 20 : 0) : 0;
        if (low) {          // садится: один раз на 20% и один раз на 10%
            const int pct = pct_;
            host.toast(176, 3000, [this, pct](Rect r, float a) {
                auto& g = host.gfx();
                g.icon(Icon::Bolt, r.left + 18, (r.top + r.bottom) / 2, 15, fade(theme::warn, a));
                r.left += 32; r.right -= 14;
                g.text(L"Садится", r, 12.5f, fade(theme::text, a), Align::Left, theme::ui, 600);
                g.text(std::to_wstring(pct) + L"%", r, 12, fade(theme::warn, a), Align::Right, theme::mono);
            });
        }
        if (notify && had && has_ && plugged && host.cfg().popups) {
            const int pct = pct_;
            host.toast(176, 2200, [this, pct](Rect r, float a) {
                auto& g = host.gfx();
                g.icon(Icon::Bolt, r.left + 18, (r.top + r.bottom) / 2, 15, fade(theme::accent, a));
                r.left += 32; r.right -= 14;
                g.text(L"Зарядка", r, 12.5f, fade(theme::text, a), Align::Left, theme::ui, 600);
                g.text(std::to_wstring(pct) + L"%", r, 12, fade(theme::accent, a), Align::Right, theme::mono);
            });
        }
    }
    float battery(Rect r, float a, Align al, Swap* sw = nullptr) {
        auto& g = host.gfx();
        const auto txt = std::to_wstring(pct_) + L"%";
        const ColorF c = fade(ac_ ? theme::accent : pct_ <= 20 ? theme::warn : theme::dim, a);
        const float tw = g.textWidth(txt, 11, theme::mono), w = tw + (ac_ ? 13.f : 0.f);
        const float x = al == Align::Right ? r.right - w : (r.left + r.right - w) / 2, cy = (r.top + r.bottom) / 2;
        if (ac_) g.icon(Icon::Bolt, x + 5, cy, 12, c);
        const Rect tr{x + w - tw - 1, r.top, x + w + 3, r.bottom};
        if (sw) sw->draw(host, txt, 1.f, [&](const std::wstring& t, float k) { g.text(t, tr, 11, fade(c, k), Align::Left, theme::mono); });
        else g.text(txt, tr, 11, c, Align::Left, theme::mono);
        return w;
    }
};
REGISTER_BLOCK(clock, ClockBlock)
