// Быстрый запуск: значки из раздела [launch] в island.ini.
#include "../block.h"
#include <atomic>
#include <shlobj.h>

class LauncherBlock : public Block {
public:
    explicit LauncherBlock(Host& h) : Block(h) {
        for (auto& p : h.cfg().launch) {
            Item it; it.path = p;
            it.name = p.substr(p.find_last_of(L"\\/") + 1);
            if (auto d = it.name.rfind(L'.'); d != std::wstring::npos && d > 0) it.name.resize(d);
            items_.push_back(std::move(it));
            Zone z;
            z.click = [p] { ShellExecuteW(nullptr, nullptr, p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); };
            zones.push_back(z);
        }
    }
    void releaseGfx() override { for (auto& i : items_) i.bmp.Reset(); }

    float panelHeight() override { return items_.empty() ? 0.f : 40.f; }
    void layout(Rect r) override {
        for (size_t i = 0; i < zones.size(); ++i) zones[i].r = rectWH(r.left - 5 + i * 37.f, r.top + 2, 37, 37);
        if (!items_.empty() && !loading_) { loading_ = true; load(); }
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        for (size_t i = 0; i < items_.size(); ++i) {
            auto& it = items_[i]; auto& z = zones[i];
            if (!it.bmp && !it.px.empty()) it.bmp = g.bitmap(it.size, it.size, it.px.data());
            g.fill(inflate(z.r, -1), 10, fade(ColorF(1, 1, 1, .09f), a * z.hover));
            const float cx = (z.r.left + z.r.right) / 2, cy = (z.r.top + z.r.bottom) / 2, s = 12 * (1 + .1f * z.hover - .14f * z.press);
            g.image(it.bmp.Get(), {cx - s, cy - s, cx + s, cy + s}, 0, a);
        }
        for (size_t i = 0; i < items_.size(); ++i)   // имя под курсором - в свободном месте справа
            if (zones[i].hover > .01f)
                g.text(items_[i].name, {r.left + items_.size() * 37.f + 4, r.top, r.right, r.bottom}, 11,
                       fade(theme::dim, a * zones[i].hover * (zones[i].over ? 1 : 0)), Align::Right, theme::mono);
    }

private:
    struct Item { std::wstring path, name; std::vector<BYTE> px; UINT size = 0; ComPtr<ID2D1Bitmap1> bmp; };
    std::vector<Item> items_;
    bool loading_ = false;
    std::shared_ptr<int> alive_ = std::make_shared<int>();

    struct Job { std::vector<std::wstring> paths; std::weak_ptr<int> alive; LauncherBlock* self; Host* host; };
    void load() {  // значки читаются один раз в фоне
        auto* j = new Job{{}, alive_, this, &host};
        for (auto& i : items_) j->paths.push_back(i.path);
        if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* c) {
            std::unique_ptr<Job> j((Job*)c);
            for (size_t n = 0; n < j->paths.size(); ++n) {
                ComPtr<IShellItemImageFactory> f;
                HBITMAP hb = nullptr;
                if (FAILED(SHCreateItemFromParsingName(j->paths[n].c_str(), nullptr, IID_PPV_ARGS(&f)))) continue;
                if (FAILED(f->GetImage({48, 48}, SIIGBF_ICONONLY, &hb))) continue;
                BITMAP b{};
                GetObjectW(hb, sizeof b, &b);
                const int w = b.bmWidth, h = std::abs(b.bmHeight);
                std::vector<BYTE> px(w * h * 4);
                BITMAPINFO bi{};
                bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
                HDC dc = GetDC(nullptr);
                GetDIBits(dc, hb, 0, h, px.data(), &bi, DIB_RGB_COLORS);
                ReleaseDC(nullptr, dc);
                DeleteObject(hb);
                if (w != h) continue;
                j->host->post([alive = j->alive, self = j->self, n, w, px = std::move(px)]() mutable {
                    if (alive.expired()) return;
                    self->items_[n].px = std::move(px);
                    self->items_[n].size = w;
                    self->host.animate();
                });
            }
        }, j, nullptr)) delete j;
    }
};
REGISTER_BLOCK(launcher, LauncherBlock)
