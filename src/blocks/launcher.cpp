// Быстрый запуск: значки из раздела [launch] в litt.ini. «+» добавляет, правый клик по значку убирает.
#include "../block.h"
#include <thread>
#include <shlobj.h>

namespace {
constexpr size_t kMaxItems = 8;
std::wstring baseName(const std::wstring& p) {   // имя, пока система не подсказала настоящее
    if (const size_t s = p.find(L"://"); s != std::wstring::npos) {
        std::wstring h = p.substr(s + 3);
        h = h.substr(0, h.find(L'/'));
        return h.rfind(L"www.", 0) == 0 ? h.substr(4) : h;
    }
    std::wstring n = p.substr(p.find_last_of(L"\\/") + 1);
    if (const size_t d = n.rfind(L'.'); d != std::wstring::npos && d > 0) n.resize(d);
    return n;
}
std::wstring lower(std::wstring s) { CharLowerW(s.data()); return s; }
bool storeApp(const std::wstring& p) { return p.rfind(L"shell:", 0) == 0; }
}

class LauncherBlock : public Block {
public:
    explicit LauncherBlock(Host& h) : Block(h) { me = this; sync(); }
    ~LauncherBlock() override { if (me == this) me = nullptr; }
    void releaseGfx() override { for (auto& i : items_) i.bmp.Reset(); }
    bool solo() override { return picking_; }
    bool busy() override { return picking_; }
    void pageClosed() override { closePicker(); }

    float panelHeight() override {
        return picking_ ? kHead + kField + std::clamp<size_t>(found().size(), 1, kRows) * kRow + kFoot : 40.f;
    }
    void layout(Rect r) override {
        size_t n = 0;
        auto put = [&](Rect z, std::function<void()> f) -> Zone& {
            if (zones.size() <= n) zones.emplace_back();
            zones[n].r = z; zones[n].click = std::move(f); zones[n].menu.clear(); zones[n].menuClick = nullptr;
            return zones[n++];
        };
        if (picking_) {
            const auto list = found();
            first_ = list.size() > kRows ? std::min(first_, list.size() - kRows) : 0;
            put(rectWH(r.right - 70, r.top, 70, 26), [this] { closePicker(); host.relayout(); });
            put(rectWH(r.left - 4, r.top + kHead, width(r) + 8, 28), [this] { type(); });
            put({r.left - 8, r.bottom - kFoot + 4, r.right + 8, r.bottom + 2}, [this] { browse(); });
            for (size_t i = first_; i < std::min(list.size(), first_ + kRows); ++i)
                put(rectWH(r.left - 8, r.top + kHead + kField + (i - first_) * kRow, width(r) + 16, kRow), [this, p = list[i]->path] { add(p); });
        } else {
            for (size_t i = 0; i <= items_.size() && i < kMaxItems; ++i) {
                const Rect z = rectWH(r.left - 5 + i * 37.f, r.top + 2, 37, 37);
                if (i == items_.size()) { put(z, [this] { openPicker(); }); break; }
                Zone& q = put(z, [p = items_[i].path] { ShellExecuteW(nullptr, nullptr, p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
                q.menu = L"Убрать «" + items_[i].name + L"»";
                q.menuClick = [this, p = items_[i].path] { remove(p); };
            }
            load();
        }
        zones.resize(n);
    }
    void drawPanel(Rect r, float a) override {
        if (picking_) { drawPicker(r, a); return; }
        auto& g = host.gfx();
        float named = 0;
        for (size_t i = 0; i < items_.size() && i < zones.size(); ++i) {
            auto& it = items_[i]; auto& z = zones[i];
            if (!it.bmp && !it.px.empty()) it.bmp = g.bitmap(it.size, it.size, it.px.data());
            g.fill(inflate(z.r, -1), 10, fade(ColorF(1, 1, 1, .09f), a * z.hover));
            const float cx = (z.r.left + z.r.right) / 2, cy = (z.r.top + z.r.bottom) / 2, s = 12 * (1 + .1f * z.hover - .14f * z.press);
            if (it.bmp) g.image(it.bmp.Get(), {cx - s, cy - s, cx + s, cy + s}, 0, a);
            else if (it.tried) {                  // у сайтов значка нет - первая буква
                std::wstring c = it.name.substr(0, 1);
                CharUpperW(c.data());
                g.circle(cx, cy, s, fade(ColorF(1, 1, 1, .12f), a));
                g.text(c, {cx - s, cy - s, cx + s, cy + s}, 12.5f, fade(theme::text, a), Align::Center, theme::ui, 600);
            }
            named = std::max(named, z.over ? z.hover : 0.f);
        }
        if (items_.size() < zones.size()) {        // плюс уступает место имени под курсором
            const auto& z = zones[items_.size()];
            const float cx = (z.r.left + z.r.right) / 2, cy = (z.r.top + z.r.bottom) / 2, k = a * (1 - named);
            g.circle(cx, cy, 12 * (1 + .08f * z.hover - .12f * z.press), fade(ColorF(1, 1, 1, .06f + .08f * z.hover), k));
            g.icon(Icon::Plus, cx, cy, 16, fade(theme::text, k * (.5f + .5f * z.hover)));
            g.text(items_.empty() ? L"добавить приложение" : L"добавить", {z.r.right + 2, r.top, r.right, r.bottom}, 11, fade(theme::dim, items_.empty() ? k : k * z.hover), Align::Right, theme::mono);
        }
        for (size_t i = 0; i < items_.size() && i < zones.size(); ++i)   // имя под курсором - в свободном месте справа
            if (zones[i].hover > .01f)
                g.text(items_[i].name, {r.left + items_.size() * 37.f + 4, r.top, r.right, r.bottom}, 11,
                       fade(theme::dim, a * zones[i].hover * (zones[i].over ? 1 : 0)), Align::Right, theme::mono);
    }
    bool wheel(int d) override {
        if (!picking_) return false;
        const size_t n = found().size();
        if (d < 0 && first_ + kRows < n) ++first_;
        if (d > 0 && first_ > 0) --first_;
        host.relayout();
        return true;
    }

private:
    struct Item { std::wstring path, name; std::vector<BYTE> px; UINT size = 0; bool tried = false; ComPtr<ID2D1Bitmap1> bmp; };
    struct App { std::wstring path, name, low; };
    static constexpr float kHead = 32, kField = 36, kRow = 27, kFoot = 28;
    static constexpr size_t kRows = 7;
    static inline LauncherBlock* me = nullptr;   // кому отдать ответ из другого потока: блок могли пересоздать
    std::vector<Item> items_;
    std::vector<App> apps_;
    bool picking_ = false, listed_ = false;
    size_t first_ = 0;

    void sync() {                                // привести значки к списку из настроек, загруженные не терять
        std::vector<Item> v;
        for (auto& p : host.cfg().launch) {
            auto old = std::find_if(items_.begin(), items_.end(), [&](auto& i) { return i.path == p; });
            if (old != items_.end()) { v.push_back(std::move(*old)); items_.erase(old); continue; }
            Item it; it.path = p; it.name = baseName(p);
            v.push_back(std::move(it));
        }
        items_ = std::move(v);
        host.relayout();
    }
    void add(const std::wstring& path) {
        closePicker();
        auto& l = host.cfg().launch;
        if (l.size() >= kMaxItems || std::find(l.begin(), l.end(), path) != l.end()) { host.relayout(); return; }
        l.push_back(path);
        host.cfg().saveLaunch();
        sync();
    }
    void remove(const std::wstring& path) {
        std::erase(host.cfg().launch, path);
        host.cfg().saveLaunch();
        sync();
    }

    // ---- выбор приложения ----
    void openPicker() {
        picking_ = true;
        first_ = 0;
        if (!listed_) list();
        type();
    }
    void closePicker() {
        host.cancelInput(this);
        picking_ = listed_ = false;
        first_ = 0;
        apps_.clear(); apps_.shrink_to_fit();
    }
    void type() {
        host.input(this, L"название или ссылка https://", [this](const std::wstring& s) {
            if (s.find(L"://") != std::wstring::npos) {
                const auto low = lower(s);
                if (low.rfind(L"http://", 0) && low.rfind(L"https://", 0)) return false;   // прочие схемы могут запускать что угодно
                add(s);
                return true;
            }
            const auto v = matches(s);
            if (v.empty()) return false;
            add(std::wstring(v[0]->path));
            return true;
        });
        host.relayout();
    }
    std::vector<const App*> matches(const std::wstring& q) const {   // сначала те, что начинаются с набранного
        const auto low = lower(q);
        std::vector<const App*> v, rest;
        for (auto& a : apps_) {
            const size_t p = a.low.find(low);
            if (p == 0) v.push_back(&a); else if (p != std::wstring::npos) rest.push_back(&a);
        }
        v.insert(v.end(), rest.begin(), rest.end());
        return v;
    }
    std::vector<const App*> found() const { return matches(host.typed(const_cast<LauncherBlock*>(this))); }
    void drawPicker(Rect r, float a) {
        auto& g = host.gfx();
        if (zones.size() < 3) return;
        g.text(L"Добавить приложение", {r.left, r.top, r.right - 74, r.top + 26}, 14, fade(theme::text, a), Align::Left, theme::ui, 600);
        g.text(L"отмена", zones[0].r, 11, fade(theme::dim, a * (.8f + .2f * zones[0].hover)), Align::Right, theme::mono);
        const Rect f = zones[1].r, t{f.left + 10, f.top, f.right - 10, f.bottom};
        const bool typing = host.typing(this);
        g.fill(f, 9, fade(ColorF(1, 1, 1, typing ? .11f : .06f + .04f * zones[1].hover), a));
        if (typing) host.drawInput(t, 12.5f, a);
        else g.text(L"нажми и впиши название", t, 12.5f, fade(theme::dim, a));
        const auto list = found();
        const float top = r.top + kHead + kField;
        if (list.empty()) {
            const bool link = host.typed(this).find(L"://") != std::wstring::npos;
            g.text(!listed_ ? L"Ищу приложения…" : link ? L"Нажми Enter, чтобы добавить ссылку" : L"Не нашлось. Попробуй выбрать файл", rectWH(r.left, top, width(r), kRow), 12, fade(theme::dim, a));
        }
        for (size_t i = first_, z = 3; i < list.size() && z < zones.size(); ++i, ++z) {
            g.fill(zones[z].r, 8, fade(ColorF(1, 1, 1, .07f), a * zones[z].hover));
            g.text(list[i]->name, {r.left, zones[z].r.top, r.right - 8, zones[z].r.bottom}, 12.5f, fade(theme::text, a));
        }
        drawScroll(g, {r.left, top + 4, r.right, top + kRows * kRow - 4}, first_, kRows, list.size(), a);
        g.text(L"выбрать файл или ярлык…", {r.left, r.bottom - kFoot + 4, r.right, r.bottom + 2}, 10.5f, fade(theme::accent, a * (.65f + .35f * zones[2].hover)), Align::Left, theme::mono);
    }
    // Всё, что видно в «Пуске», включая приложения из Магазина. Читается один раз на открытие, в фоне.
    void list() {
        if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* c) {
            auto* host = (Host*)c;
            std::vector<App> v;
            ComPtr<IShellItem> dir;
            ComPtr<IEnumShellItems> en;
            if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DONT_VERIFY, nullptr, IID_PPV_ARGS(&dir))) &&
                SUCCEEDED(dir->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&en)))) {
                ComPtr<IShellItem> it;
                while (en->Next(1, &it, nullptr) == S_OK) {
                    PWSTR name = nullptr, id = nullptr;
                    if (SUCCEEDED(it->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && SUCCEEDED(it->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &id))) {
                        const auto low = lower(name);
                        const std::wstring key = id;
                        if (low.rfind(L"удалить", 0) && low.rfind(L"uninstall", 0) && key.rfind(L"http", 0))
                            v.push_back({L"shell:AppsFolder\\" + key, name, low});
                    }
                    CoTaskMemFree(name); CoTaskMemFree(id);
                    it.Reset();
                }
            }
            std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return CompareStringOrdinal(a.low.c_str(), -1, b.low.c_str(), -1, FALSE) == CSTR_LESS_THAN; });
            host->post([v = std::move(v)]() mutable {
                if (!me || !me->picking_) return;
                std::erase_if(v, [](auto& a) { return std::any_of(me->items_.begin(), me->items_.end(), [&](auto& i) { return lower(i.name) == a.low; }); });
                me->apps_ = std::move(v);
                me->listed_ = true;
                me->host.relayout();
            });
        }, &host, nullptr)) listed_ = true;
    }
    void browse() {      // в своём потоке, чтобы остров не замирал, пока окно открыто
        std::thread([h = &host] {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            std::wstring path;
            {
                ComPtr<IFileOpenDialog> d;
                ComPtr<IShellItem> it;
                PWSTR p = nullptr;
                if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
                    DWORD o = 0;
                    d->GetOptions(&o);
                    d->SetOptions(o | FOS_NODEREFERENCELINKS | FOS_FORCEFILESYSTEM | FOS_DONTADDTORECENT);
                    d->SetTitle(L"Что добавить в остров");
                    d->SetOkButtonLabel(L"Добавить");
                    if (SUCCEEDED(d->Show(nullptr)) && SUCCEEDED(d->GetResult(&it)) && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) { path = p; CoTaskMemFree(p); }
                }
            }
            CoUninitialize();
            h->post([path] {
                if (!me) return;
                if (!path.empty()) me->add(path); else if (me->picking_) me->closePicker();
                me->host.relayout();
                if (!path.empty()) me->host.toast(190, 1500, [n = baseName(path)](Rect r, float a) {
                    auto& g = me->host.gfx();
                    g.icon(Icon::Check, r.left + 18, (r.top + r.bottom) / 2, 15, fade(theme::accent, a));
                    g.text(L"добавлено: " + n, {r.left + 32, r.top, r.right - 12, r.bottom}, 12, fade(theme::text, a));
                });
            });
        }).detach();
    }

    // ---- значки ----
    struct Job { std::vector<std::wstring> paths; Host* host; };
    void load() {        // каждый значок читается один раз, в фоне
        auto* j = new Job{{}, &host};
        for (auto& i : items_) if (!i.tried) { i.tried = true; j->paths.push_back(i.path); }
        if (j->paths.empty()) { delete j; return; }
        if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* c) {
            std::unique_ptr<Job> j((Job*)c);
            for (auto& path : j->paths) {
                ComPtr<IShellItem> item;
                ComPtr<IShellItemImageFactory> f;
                HBITMAP hb = nullptr;
                if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) || FAILED(item.As(&f))) continue;
                std::wstring name;
                if (PWSTR s = nullptr; storeApp(path) && SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &s))) { name = s; CoTaskMemFree(s); }
                int w = 0;
                std::vector<BYTE> px;
                if (SUCCEEDED(f->GetImage({48, 48}, SIIGBF_ICONONLY, &hb))) {
                    BITMAP b{};
                    GetObjectW(hb, sizeof b, &b);
                    const int h = std::abs(b.bmHeight);
                    w = b.bmWidth;
                    px.resize(w * h * 4);
                    BITMAPINFO bi{};
                    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
                    HDC dc = GetDC(nullptr);
                    GetDIBits(dc, hb, 0, h, px.data(), &bi, DIB_RGB_COLORS);
                    ReleaseDC(nullptr, dc);
                    DeleteObject(hb);
                    if (w != h) px.clear();
                }
                j->host->post([path, name, w, px = std::move(px)]() mutable {
                    if (!me) return;
                    for (auto& i : me->items_) if (i.path == path) {
                        i.px = std::move(px); i.size = w;
                        if (!name.empty()) i.name = name;
                    }
                    me->host.relayout();
                });
            }
        }, j, nullptr)) delete j;
    }
};
REGISTER_BLOCK(launcher, LauncherBlock)
