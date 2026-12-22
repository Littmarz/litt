#include "media.h"
#include <atomic>
#include <mutex>
#include <shlwapi.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

using namespace winrt;
using namespace std::chrono_literals;
namespace wmc = winrt::Windows::Media::Control;
namespace wss = winrt::Windows::Storage::Streams;
using Manager = wmc::GlobalSystemMediaTransportControlsSessionManager;
using Session = wmc::GlobalSystemMediaTransportControlsSession;
using Status = wmc::GlobalSystemMediaTransportControlsSessionPlaybackStatus;

enum : unsigned { kStart = 1, kStop = 2, kSessions = 4, kPlayback = 8, kProps = 16, kTimeline = 32 };

template <class Op> static auto await(Op const& op) {
    if (op.wait_for(2500ms) != winrt::Windows::Foundation::AsyncStatus::Completed) throw hresult_error(E_FAIL);
    return op.GetResults();
}

// Самый заметный цвет обложки: пиксели раскладываем по 12 оттенкам с весом «насыщенность × яркость»,
// берём самую тяжёлую корзину, усредняем и вытягиваем до светлого и сочного, чтобы читалось на тёмном острове.
static ColorF tintOf(const std::vector<BYTE>& px) {
    double w[12]{}, r[12]{}, g[12]{}, b[12]{}, total = 0;
    for (size_t i = 0; i + 3 < px.size(); i += 16) {          // каждый четвёртый пиксель, хватает
        const float B = px[i] / 255.f, G = px[i + 1] / 255.f, R = px[i + 2] / 255.f;
        const float mx = std::max({R, G, B}), mn = std::min({R, G, B}), d = mx - mn;
        total += 1;
        if (mx < .18f || d < .12f) continue;                  // тёмное и серое не в счёт
        float h = mx == R ? std::fmod((G - B) / d, 6.f) : mx == G ? (B - R) / d + 2 : (R - G) / d + 4;
        if (h < 0) h += 6;
        const int k = std::min(11, (int)(h * 2));
        const double wt = (d / mx) * mx;
        w[k] += wt; r[k] += R * wt; g[k] += G * wt; b[k] += B * wt;
    }
    const int k = (int)(std::max_element(w, w + 12) - w);
    if (total == 0 || w[k] / total < .02) return {0, 0, 0, 0};   // почти чёрно-белая обложка
    float R = (float)(r[k] / w[k]), G = (float)(g[k] / w[k]), B = (float)(b[k] / w[k]);
    float mx = std::max({R, G, B}), mn = std::min({R, G, B});
    // насыщенность 0.5..0.85, яркость 0.95
    const float s = std::clamp((mx - mn) / mx, .5f, .85f), v = .95f;
    auto ch = [&](float c) { const float t = mx > mn ? (c - mn) / (mx - mn) : 1; return v * (1 - s * (1 - t)); };
    return {ch(R), ch(G), ch(B), 1};
}

static std::shared_ptr<Art> decode(wss::IRandomAccessStreamReference const& ref, UINT64 known) {
    auto st = await(ref.OpenReadAsync());
    const uint32_t n = (uint32_t)st.Size();
    if (!n || n > 32u << 20) return nullptr;
    wss::Buffer buf(n);
    auto got = await(st.ReadAsync(buf, n, wss::InputStreamOptions::None));
    UINT64 h = 1469598103934665603ull;
    for (uint32_t i = 0; i < got.Length(); ++i) h = (h ^ got.data()[i]) * 1099511628211ull;
    auto a = std::make_shared<Art>();
    a->hash = h;
    if (h == known) return a;  // та же картинка, пиксели не нужны

    ComPtr<IWICImagingFactory> wic;
    ComPtr<IStream> mem;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> fr;
    mem.Attach(SHCreateMemStream(got.data(), got.Length()));
    check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)));
    check_hresult(wic->CreateDecoderFromStream(mem.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec));
    check_hresult(dec->GetFrame(0, &fr));
    UINT w, hgt;
    fr->GetSize(&w, &hgt);
    const UINT s = std::min(w, hgt);
    if (!s) return nullptr;
    auto scaled = [&](UINT to, std::vector<BYTE>& out) {
        ComPtr<IWICBitmapClipper> clip;
        ComPtr<IWICBitmapScaler> sc;
        ComPtr<IWICFormatConverter> cv;
        WICRect rc{(INT)(w - s) / 2, (INT)(hgt - s) / 2, (INT)s, (INT)s};
        wic->CreateBitmapClipper(&clip);
        check_hresult(clip->Initialize(fr.Get(), &rc));
        wic->CreateBitmapScaler(&sc);
        check_hresult(sc->Initialize(clip.Get(), to, to, WICBitmapInterpolationModeFant));
        wic->CreateFormatConverter(&cv);
        check_hresult(cv->Initialize(sc.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
        out.resize(to * to * 4);
        check_hresult(cv->CopyPixels(nullptr, to * 4, (UINT)out.size(), out.data()));
    };
    scaled(Art::kSize, a->px);
    scaled(Art::kGlow, a->glow);
    for (int pass = 0; pass < 2; ++pass) {  // размытие подсветки
        auto src = a->glow;
        const int k = Art::kGlow;
        for (int y = 0; y < k; ++y) for (int x = 0; x < k; ++x) for (int c = 0; c < 4; ++c) {
            int sum = 0;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx)
                sum += src[(std::clamp(y + dy, 0, k - 1) * k + std::clamp(x + dx, 0, k - 1)) * 4 + c];
            a->glow[(y * k + x) * 4 + c] = (BYTE)(sum / 9);
        }
    }
    a->tint = tintOf(a->px);
    // Прозрачность по яркости: тёмные места обложки не затемняют фон, а просто не светят.
    for (size_t i = 0; i < a->glow.size(); i += 4) a->glow[i + 3] = std::max({a->glow[i], a->glow[i + 1], a->glow[i + 2]});
    return a;
}

struct Media::Impl : std::enable_shared_from_this<Media::Impl> {
    Callback cb;
    std::atomic<unsigned> bits{0};
    std::atomic<bool> running{false}, active{false};
    std::atomic<int> mode{Media::Music};
    std::mutex m;             // защищает cur
    Session cur{nullptr};

    // Дальше всё трогает только рабочий поток.
    struct Sub { Session s{nullptr}; event_token pb{}, pr{}, tl{}; };
    Manager mgr{nullptr};
    event_token tSessions{}, tCurrent{};
    std::vector<Sub> subs;
    MediaState st;

    std::mutex cbLock;        // после ~Media() cb больше не вызывается
    void emit() {
        std::lock_guard g(cbLock);
        if (active && cb) cb(st);
    }

    void raise(unsigned b) {
        bits |= b;
        if (running.exchange(true)) return;
        auto* self = new std::shared_ptr<Impl>(shared_from_this());
        if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* c) {
                std::unique_ptr<std::shared_ptr<Impl>> me((std::shared_ptr<Impl>*)c);
                (*me)->work();
            }, self, nullptr)) { delete self; running = false; }
    }

    void work() {
        for (;;) {
            while (unsigned b = bits.exchange(0)) {
                try { handle(b); } catch (...) {}
            }
            running = false;
            if (!bits || running.exchange(true)) return;
        }
    }

    void unhook() {
        for (auto& s : subs) try {
            s.s.PlaybackInfoChanged(s.pb);
            s.s.MediaPropertiesChanged(s.pr);
            s.s.TimelinePropertiesChanged(s.tl);
        } catch (...) {}
        subs.clear();
    }

    void handle(unsigned b) {
        if (b & kStop && !active) {
            unhook();
            if (mgr) { mgr.SessionsChanged(tSessions); mgr.CurrentSessionChanged(tCurrent); }
            mgr = nullptr;
            std::lock_guard g(m);
            cur = nullptr;
            return;
        }
        if (!active) return;
        std::weak_ptr<Impl> weak = shared_from_this();
        auto on = [weak](unsigned f) { return [weak, f](auto&&...) { if (auto p = weak.lock()) p->raise(f); }; };
        if (!mgr) {
            mgr = await(Manager::RequestAsync());
            tSessions = mgr.SessionsChanged(on(kSessions));
            tCurrent = mgr.CurrentSessionChanged(on(kPlayback));
            b |= kSessions;
        }
        if (b & (kSessions | kStart)) {
            unhook();
            for (auto const& s : mgr.GetSessions()) {
                Sub u; u.s = s;
                u.pb = s.PlaybackInfoChanged(on(kPlayback));
                u.pr = s.MediaPropertiesChanged(on(kProps));
                u.tl = s.TimelinePropertiesChanged(on(kTimeline));
                subs.push_back(std::move(u));
            }
            b |= kPlayback | kProps;
        }
        if (!read(b)) {                 // при смене трека сессия может на миг исчезнуть
            for (int i = 0; i < 8 && !bits; ++i) Sleep(100);
            if (!bits) { if (!read(b)) { st = {}; { std::lock_guard g(m); cur = nullptr; } emit(); } }
            else bits |= b & (kProps | kPlayback);
        }
    }

    static bool browser(const std::wstring& id) {   // id в нижнем регистре
        for (auto* b : {L"chrome", L"msedge", L"edge", L"firefox", L"308046b0af4a39cb", L"opera", L"brave", L"vivaldi", L"arc"})
            if (id.find(b) != std::wstring::npos) return true;
        return id.find(L"yandex") != std::wstring::npos && id.find(L"music") == std::wstring::npos;   // Яндекс Браузер
    }
    bool read(unsigned b) {
        Session best{nullptr};
        int bestScore = -1;
        hstring curId;
        if (auto c = mgr.GetCurrentSession()) curId = c.SourceAppUserModelId();
        for (auto& u : subs) {
            std::wstring id{u.s.SourceAppUserModelId()};
            CharLowerW(id.data());
            const bool ya = id.find(L"yandex") != std::wstring::npos && id.find(L"music") != std::wstring::npos;
            if (mode == Media::Yandex && !ya) continue;
            auto info = u.s.GetPlaybackInfo();
            if (!info || info.PlaybackStatus() == Status::Closed) continue;
            // В режиме «музыка главнее» приложение-плеер остаётся на острове и на паузе, пока в браузере идёт видео.
            const bool app = mode == Media::Music && !browser(id);
            int sc = (app ? 8 : 0) + (info.PlaybackStatus() == Status::Playing ? 4 : 0) + (ya ? 2 : 0) + (u.s.SourceAppUserModelId() == curId ? 1 : 0);
            if (sc > bestScore) { bestScore = sc; best = u.s; }
        }
        if (!best) return false;
        const bool changed = best != cur;
        if (changed) { std::lock_guard g(m); cur = best; }

        MediaState n = st;
        n.has = true;
        n.app = best.SourceAppUserModelId();
        auto info = best.GetPlaybackInfo();
        auto c = info.Controls();
        n.playing = info.PlaybackStatus() == Status::Playing;
        n.canNext = c.IsNextEnabled();
        n.canPrev = c.IsPreviousEnabled();
        n.canSeek = c.IsPlaybackPositionEnabled();
        n.rate = 1;
        if (auto r = info.PlaybackRate(); r && r.Value() > 0.01) n.rate = r.Value();
        auto t = best.GetTimelineProperties();
        auto sec = [](auto d) { return std::chrono::duration<double>(d).count(); };
        n.end = sec(t.EndTime() - t.StartTime());
        n.pos = sec(t.Position() - t.StartTime());
        if (n.playing) {
            const double ago = sec(winrt::clock::now() - t.LastUpdatedTime());
            if (ago > 0 && ago < 24 * 3600) n.pos += ago * n.rate;
        }
        if (n.end > 0) n.pos = std::min(n.pos, n.end);
        n.stamp = GetTickCount64();

        if (b & kProps || changed) {
            auto p = await(best.TryGetMediaPropertiesAsync());
            n.title = p.Title();
            n.artist = p.Artist();
            if (n.title.empty() && n.artist.empty()) return false;
            if (auto th = p.Thumbnail()) {
                try {
                    auto a = decode(th, n.art ? n.art->hash : 0);
                    if (a && !a->px.empty()) n.art = a;
                } catch (...) {}
            } else if (changed || n.title != st.title) n.art = nullptr;
        }
        st = n;
        emit();
        return true;
    }

    template <class F> void command(F f) {
        Session s{nullptr};
        { std::lock_guard g(m); s = cur; }
        if (s) try { f(s); } catch (...) {}
    }
};

Media::Media(Callback cb) : p_(std::make_shared<Impl>()) { p_->cb = std::move(cb); }
Media::~Media() {
    { std::lock_guard g(p_->cbLock); p_->cb = nullptr; }
    stop();
}
void Media::start(Mode m) { p_->mode = m; p_->active = true; p_->raise(kStart); }
void Media::stop() { p_->active = false; p_->raise(kStop); }
void Media::toggle() { p_->command([](Session& s) { s.TryTogglePlayPauseAsync(); }); }
void Media::next() { p_->command([](Session& s) { s.TrySkipNextAsync(); }); }
void Media::prev() { p_->command([](Session& s) { s.TrySkipPreviousAsync(); }); }
void Media::seek(double sec) { p_->command([=](Session& s) { s.TryChangePlaybackPositionAsync((int64_t)(sec * 1e7)); }); }

void browserPlaying(const std::wstring& exe, std::function<void(bool)> answer) {
    struct Job { std::wstring exe; std::function<void(bool)> fn; };
    auto* job = new Job{exe, std::move(answer)};
    const auto work = [](PTP_CALLBACK_INSTANCE, void* c) {
        std::unique_ptr<Job> j((Job*)c);
        bool yes = false;
        try {
            for (auto const& s : await(Manager::RequestAsync()).GetSessions()) {
                std::wstring id{s.SourceAppUserModelId()};
                CharLowerW(id.data());
                auto has = [&](const wchar_t* x) { return id.find(x) != std::wstring::npos; };
                const std::wstring& e = j->exe;
                const bool mine = e == L"msedge.exe" ? has(L"edge") : e == L"firefox.exe" ? has(L"firefox") || has(L"308046b0af4a39cb")
                                : e == L"browser.exe" ? has(L"yandex") && !has(L"desktop.music") : has(e.substr(0, e.find(L'.')).c_str());
                if (mine && s.GetPlaybackInfo().PlaybackStatus() == Status::Playing) yes = true;
            }
        } catch (...) {}
        j->fn(yes);
    };
    if (!TrySubmitThreadpoolCallback(work, job, nullptr)) { job->fn(false); delete job; }
}
