#include "sources.h"
#include <cstring>
#include <set>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
using namespace winrt::Windows::Data::Json;

static std::wstring trim(std::wstring s) {
    while (!s.empty() && iswspace(s.front())) s.erase(0, 1);
    while (!s.empty() && iswspace(s.back())) s.pop_back();
    return s;
}
static std::wstring oneLine(std::wstring s) {   // в файлах поля разделены табуляцией, строки - переводом
    for (auto& c : s) if (c < 32) c = L' ';
    return trim(s);
}
static std::wstring lower(std::wstring s) { CharLowerBuffW(s.data(), (DWORD)s.size()); return s; }

// ---------- РУЗ ----------
static std::wstring field(const JsonObject& o, const wchar_t* k) {
    if (!o.HasKey(k)) return {};
    const auto v = o.GetNamedValue(k);
    if (v.ValueType() == JsonValueType::String) return oneLine(std::wstring(v.GetString()));
    if (v.ValueType() == JsonValueType::Number) return std::to_wstring((long long)v.GetNumber());
    return {};
}

bool parseRuz(const std::string& json, Days& out) try {
    JsonArray a{nullptr};
    if (!JsonArray::TryParse(wide(json), a)) return false;
    for (const auto& v : a) {
        if (v.ValueType() != JsonValueType::Object) continue;
        const auto o = v.GetObject();
        int y = 0, m = 0, d = 0, h1 = 0, m1 = 0, h2 = 0, m2 = 0;
        if (swscanf_s(field(o, L"date").c_str(), L"%d%*[-.]%d%*[-.]%d", &y, &m, &d) != 3) continue;  // 2026-12-14 или 2026.12.14
        if (swscanf_s(field(o, L"beginLesson").c_str(), L"%d:%d", &h1, &m1) != 2) continue;
        Lesson l;
        l.start = h1 * 60 + m1;
        if (swscanf_s(field(o, L"endLesson").c_str(), L"%d:%d", &h2, &m2) == 2 && h2 * 60 + m2 > l.start) l.len = h2 * 60 + m2 - l.start;
        l.name = field(o, L"discipline");
        l.type = lower(field(o, L"kindOfWork"));
        l.room = field(o, L"auditorium");
        const auto sub = field(o, L"subGroup");   // "ИВТ-251/2"; в других вузах подгруппы названы как попало, их не угадываем
        if (sub.size() > 2 && sub[sub.size() - 2] == L'/' && iswdigit(sub.back())) l.sub = sub.back() - L'0';
        if (l.name.empty()) continue;
        auto& day = out[dayNumber(y, m, d)];
        if (std::none_of(day.begin(), day.end(), [&](auto& x) { return x.start == l.start && x.sub == l.sub && x.name == l.name && x.type == l.type && x.room == l.room; })) day.push_back(l);
    }
    return true;
} catch (...) { return false; }

bool parseRuzGroups(const std::string& json, std::vector<Schedule::Group>& out) try {
    JsonArray a{nullptr};
    if (!JsonArray::TryParse(wide(json), a)) { JsonObject e{nullptr}; return JsonObject::TryParse(wide(json), e); }  // {"error":1} - просто ничего не нашлось
    for (const auto& v : a) {
        if (v.ValueType() != JsonValueType::Object) continue;
        Schedule::Group g{field(v.GetObject(), L"id"), field(v.GetObject(), L"label")};
        std::erase_if(g.id, [](wchar_t c) { return !iswdigit(c); });
        if (!g.id.empty() && !g.name.empty() && g.name.find(L';') == std::wstring::npos) out.push_back(g);
    }
    std::sort(out.begin(), out.end(), [](auto& x, auto& y) { return x.name < y.name; });
    return true;
} catch (...) { return false; }

// ---------- iCal ----------
struct Stamp { int day = 0, min = 0; bool timed = false, ok = false; };

static Stamp stamp(const std::string& v) {   // 20261214T083000, 20261214T003000Z или 20261214
    Stamp s;
    int y, m, d, h = 0, n = 0;
    if (sscanf_s(v.c_str(), "%4d%2d%2d", &y, &m, &d) != 3 || m < 1 || m > 12 || d < 1 || d > 31) return s;
    s.ok = true;
    s.timed = v.size() >= 13 && v[8] == 'T' && sscanf_s(v.c_str() + 9, "%2d%2d", &h, &n) == 2;
    if (s.timed && v.back() == 'Z') {        // время UTC переводим в местное, остальное считаем местным как есть
        SYSTEMTIME u{(WORD)y, (WORD)m, 0, (WORD)d, (WORD)h, (WORD)n}, l;
        if (SystemTimeToTzSpecificLocalTime(nullptr, &u, &l)) { y = l.wYear; m = l.wMonth; d = l.wDay; h = l.wHour; n = l.wMinute; }
    }
    s.day = dayNumber(y, m, d);
    s.min = h * 60 + n;
    return s;
}
static std::wstring unescape(const std::string& v) {
    std::string r;
    for (size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '\\' || i + 1 == v.size()) { r += v[i]; continue; }
        ++i;
        r += v[i] == 'n' || v[i] == 'N' ? ' ' : v[i];
    }
    return oneLine(wide(r));
}
static std::wstring guessType(const std::wstring& text) {
    const auto t = lower(text);
    auto has = [&](const wchar_t* k) { return t.find(k) != std::wstring::npos; };
    if (has(L"лабор") || has(L"лаб.") || has(L"(лаб")) return L"лабораторная работа";
    if (has(L"лекци") || has(L"(лек") || has(L"лек.")) return L"лекция";
    if (has(L"практ") || has(L"(пр")) return L"практика";
    if (has(L"семинар")) return L"семинар";
    if (has(L"экзамен")) return L"экзамен";
    if (has(L"зачёт") || has(L"зачет")) return L"зачёт";
    return {};
}

bool parseIcal(const std::string& raw, int from, int to, Days& out) {
    if (raw.find("BEGIN:VCALENDAR") == std::string::npos) return false;
    struct Event { std::string uid, rule; Stamp start, end, replaces; std::set<int> skip; std::wstring name, room, about; bool off = false; };
    std::vector<Event> all;
    Event e;
    bool in = false;
    int nested = 0;                          // напоминания внутри события пропускаем
    auto line = [&](const std::string& s) {
        if (s == "BEGIN:VEVENT") { e = {}; in = true; nested = 0; return; }
        if (!in) return;
        if (s == "END:VEVENT") { in = false; all.push_back(e); return; }
        if (!s.compare(0, 6, "BEGIN:")) { ++nested; return; }
        if (!s.compare(0, 4, "END:")) { --nested; return; }
        size_t colon = 0;
        for (bool q = false; colon < s.size() && (q || s[colon] != ':'); ++colon) if (s[colon] == '"') q = !q;
        if (nested || colon >= s.size()) return;
        const std::string key = s.substr(0, std::min(colon, s.find(';'))), v = s.substr(colon + 1);
        if (key == "UID") e.uid = v;
        else if (key == "DTSTART") e.start = stamp(v);
        else if (key == "DTEND") e.end = stamp(v);
        else if (key == "RECURRENCE-ID") e.replaces = stamp(v);
        else if (key == "RRULE") e.rule = ";" + v + ";";
        else if (key == "SUMMARY") e.name = unescape(v);
        else if (key == "LOCATION") e.room = unescape(v);
        else if (key == "DESCRIPTION" || key == "CATEGORIES") e.about += L" " + unescape(v);
        else if (key == "STATUS") e.off = v == "CANCELLED";
        else if (key == "EXDATE") for (size_t p = 0; p < v.size(); p = std::min(v.find(',', p), v.size() - 1) + 1) e.skip.insert(stamp(v.substr(p, v.find(',', p) - p)).day);
    };
    std::string cur;
    for (size_t i = 0; i < raw.size();) {    // длинные строки в iCal перенесены: продолжение начинается с пробела
        size_t n = raw.find('\n', i);
        if (n == std::string::npos) n = raw.size();
        std::string s = raw.substr(i, n - i);
        if (!s.empty() && s.back() == '\r') s.pop_back();
        if (!s.empty() && (s[0] == ' ' || s[0] == '\t')) cur += s.substr(1);
        else { line(cur); cur = s; }
        i = n + 1;
    }
    line(cur);

    std::map<std::string, std::set<int>> moved;   // отдельные изменённые повторы заменяют обычные
    for (auto& x : all) if (x.replaces.ok) moved[x.uid].insert(x.replaces.day);
    for (auto& x : all) {
        if (x.off || !x.start.timed || x.name.empty()) continue;
        Lesson l;
        l.start = x.start.min;
        if (x.end.ok) { const int n = (x.end.day - x.start.day) * 1440 + x.end.min - x.start.min; if (n > 0 && n <= 720) l.len = n; }
        l.name = x.name; l.room = x.room;
        l.type = guessType(x.name);
        if (l.type.empty()) l.type = guessType(x.about);
        auto put = [&](int d) {
            if (d < from || d > to || x.skip.count(d)) return;
            if (!x.replaces.ok) if (auto m = moved.find(x.uid); m != moved.end() && m->second.count(d)) return;
            out[d].push_back(l);
        };
        auto rule = [&](const char* k) {
            const std::string key = std::string(";") + k + "=";
            const size_t p = x.rule.find(key);
            return p == std::string::npos ? std::string() : x.rule.substr(p + key.size(), x.rule.find(';', p + 1) - p - key.size());
        };
        const std::string freq = rule("FREQ");
        if (x.replaces.ok || (freq != "DAILY" && freq != "WEEKLY")) { put(x.start.day); continue; }
        const int step = std::max(1, atoi(rule("INTERVAL").c_str()));
        int left = rule("COUNT").empty() ? INT_MAX : atoi(rule("COUNT").c_str());
        const Stamp until = stamp(rule("UNTIL"));
        const int end = until.ok ? std::min(to, until.day) : to;
        bool days[7] = {};                   // с понедельника
        const std::string by = rule("BYDAY");
        static const char* names[] = {"MO", "TU", "WE", "TH", "FR", "SA", "SU"};
        for (int i = 0; i < 7; ++i) days[i] = by.find(names[i]) != std::string::npos;
        if (by.empty()) { if (freq == "DAILY") std::fill_n(days, 7, true); else days[x.start.day - mondayOf(x.start.day)] = true; }
        for (int d = x.start.day; d <= end && left > 0; ++d) {
            const int passed = freq == "DAILY" ? d - x.start.day : (mondayOf(d) - mondayOf(x.start.day)) / 7;
            if (passed % step || !days[d - mondayOf(d)]) continue;
            --left;
            put(d);
        }
    }
    return true;
}

// ---------- вписанное руками ----------
bool parseTyped(std::wstring t, Lesson& l) {
    l = {};
    t = oneLine(t);
    auto clock = [&](int& out) {             // 10:00, 10.00, 9-30
        size_t i = 0;
        int h = 0, m = 0, n = 0;
        while (i < t.size() && iswdigit(t[i]) && i < 2) h = h * 10 + t[i++] - L'0';
        if (!i || i >= t.size() || !wcschr(L":.-", t[i])) return false;
        for (++i; i < t.size() && iswdigit(t[i]) && n < 2; ++n) m = m * 10 + t[i++] - L'0';
        if (n != 2 || h > 23 || m > 59) return false;
        out = h * 60 + m;
        t.erase(0, i);
        return true;
    };
    if (!clock(l.start)) return false;
    t = trim(t);
    if (!t.empty() && (t[0] == L'-' || t[0] == 0x2013)) {   // 10:00-11:20
        t = trim(t.substr(1));
        int e = 0;
        if (!clock(e) || e <= l.start) return false;
        l.len = e - l.start;
        t = trim(t);
    }
    const size_t sp = t.find(L' ');
    if (sp != std::wstring::npos) {
        auto w = lower(t.substr(0, sp));
        if (!w.empty() && w.back() == L'.') w.pop_back();
        const std::pair<const wchar_t*, const wchar_t*> types[] = {{L"лаб", L"лабораторная работа"}, {L"лаба", L"лабораторная работа"}, {L"лабораторная", L"лабораторная работа"},
            {L"лек", L"лекция"}, {L"лекция", L"лекция"}, {L"пр", L"практика"}, {L"практика", L"практика"}, {L"сем", L"семинар"}, {L"семинар", L"семинар"}};
        for (auto& [k, v] : types) if (w == k) { l.type = v; t = trim(t.substr(sp)); break; }
    }
    if (const size_t c = t.rfind(L','); c != std::wstring::npos) { l.room = trim(t.substr(c + 1)); t = trim(t.substr(0, c)); }
    l.name = t;
    return !t.empty();
}
