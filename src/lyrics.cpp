#include "lyrics.h"
#include "sources.h"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

using namespace winrt::Windows::Data::Json;

namespace {
// "[01:23.45] строка" -> секунды и текст. Пустые строки тоже оставляем: это паузы в песне.
void parseLrc(const std::wstring& lrc, Lyrics& out) {
    size_t p = 0;
    while (p < lrc.size()) {
        size_t e = lrc.find(L'\n', p);
        if (e == std::wstring::npos) e = lrc.size();
        std::wstring line = lrc.substr(p, e - p);
        p = e + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        std::vector<double> at;
        while (line.size() > 3 && line[0] == L'[') {
            const size_t c = line.find(L']');
            if (c == std::wstring::npos) break;
            int m = 0;
            double s = 0;
            if (swscanf_s(line.substr(1, c - 1).c_str(), L"%d:%lf", &m, &s) == 2) at.push_back(m * 60 + s);
            line.erase(0, c + 1);
        }
        while (!line.empty() && line.front() == L' ') line.erase(0, 1);
        for (double t : at) out.lines.push_back({t, line});
    }
    std::stable_sort(out.lines.begin(), out.lines.end(), [](auto& a, auto& b) { return a.first < b.first; });
}

std::shared_ptr<Lyrics> fromJson(const JsonObject& o) {
    if (!o.HasKey(L"syncedLyrics") || o.GetNamedValue(L"syncedLyrics").ValueType() != JsonValueType::String) return nullptr;
    auto l = std::make_shared<Lyrics>();
    parseLrc(std::wstring(o.GetNamedString(L"syncedLyrics")), *l);
    return l->synced() ? l : nullptr;
}

std::shared_ptr<Lyrics> fetch(const std::wstring& title, const std::wstring& artist, double seconds) {
    Web web;
    std::string body;
    const std::wstring q = L"track_name=" + wide(percent(title)) + L"&artist_name=" + wide(percent(artist));
    // Точный запрос с длительностью, потом поиск: у Яндекса и LRCLIB длительность бывает разной на пару секунд.
    if (seconds > 1 && web.get(L"https://lrclib.net/api/get?" + q + L"&duration=" + std::to_wstring((int)std::lround(seconds)), body)) {
        JsonObject o{nullptr};
        if (JsonObject::TryParse(wide(body), o)) if (auto l = fromJson(o)) return l;
    }
    if (web.get(L"https://lrclib.net/api/search?" + q, body)) {
        JsonArray a{nullptr};
        if (JsonArray::TryParse(wide(body), a))
            for (auto const& v : a) {
                if (v.ValueType() != JsonValueType::Object) continue;
                const auto o = v.GetObject();
                // Чужую песню с тем же названием не берём: длительность должна почти совпасть.
                if (seconds > 1 && o.HasKey(L"duration") && std::fabs(o.GetNamedNumber(L"duration") - seconds) > 4) continue;
                if (auto l = fromJson(o)) return l;
            }
    }
    return nullptr;
}
}

void findLyrics(const std::wstring& title, const std::wstring& artist, double seconds, std::function<void(std::shared_ptr<Lyrics>)> done) {
    struct Job { std::wstring t, a; double s; std::function<void(std::shared_ptr<Lyrics>)> fn; };
    auto* job = new Job{title, artist, seconds, std::move(done)};
    const auto work = [](PTP_CALLBACK_INSTANCE, void* c) {
        std::unique_ptr<Job> j((Job*)c);
        std::shared_ptr<Lyrics> l;
        try { l = fetch(j->t, j->a, j->s); } catch (...) {}
        j->fn(l);
    };
    if (!TrySubmitThreadpoolCallback(work, job, nullptr)) { job->fn(nullptr); delete job; }
}
