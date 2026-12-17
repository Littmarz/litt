// Сайты иркутских вузов и колледжей. У каждого своя пара функций: найти группы и загрузить недели.
// Чтобы добавить место: две функции здесь, строка в kSites внизу и строка в Schedule::schools().
#include "sources.h"
#include <cstring>
#include <map>
#include <winhttp.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
using namespace winrt::Windows::Data::Json;
using Groups = std::vector<Schedule::Group>;

// ---------- сеть ----------
Web::Web() : s_(WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)) {
    if (s_) WinHttpSetTimeouts(s_, 8000, 8000, 10000, 15000);
}
Web::~Web() { if (s_) WinHttpCloseHandle(s_); }

bool Web::get(const std::wstring& url, std::string& out, const std::string& form, const wchar_t* header) {
    struct H { HINTERNET h; ~H() { if (h) WinHttpCloseHandle(h); } };
    out.clear();
    wchar_t host[256], path[2048], extra[2048];
    URL_COMPONENTS u{sizeof u};
    u.lpszHostName = host; u.dwHostNameLength = ARRAYSIZE(host);
    u.lpszUrlPath = path; u.dwUrlPathLength = ARRAYSIZE(path);
    u.lpszExtraInfo = extra; u.dwExtraInfoLength = ARRAYSIZE(extra);
    if (!s_ || !WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return false;
    std::wstring full = path;
    full += extra;
    if (const size_t p = full.find(L'#'); p != std::wstring::npos) full.resize(p);
    if (full.empty()) full = L"/";
    H c{WinHttpConnect(s_, host, u.nPort, 0)};
    if (!c.h) return false;
    H r{WinHttpOpenRequest(c.h, form.empty() ? L"GET" : L"POST", full.c_str(), nullptr, nullptr, nullptr, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)};
    const wchar_t* head = form.empty() ? header : L"Content-Type: application/x-www-form-urlencoded";
    if (!r.h || !WinHttpSendRequest(r.h, head, head ? (DWORD)-1 : 0, (void*)form.data(), (DWORD)form.size(), (DWORD)form.size(), 0) || !WinHttpReceiveResponse(r.h, nullptr)) return false;
    DWORD code = 0, n = sizeof code;
    WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr);
    if (code != 200) return false;
    std::vector<char> buf(16384);
    for (;;) {
        if (!WinHttpReadData(r.h, buf.data(), (DWORD)buf.size(), &n)) return false;   // оборвалось на середине
        if (!n) break;
        out.append(buf.data(), n);
        if (out.size() > 8u << 20) return false;
    }
    return !out.empty();
}

std::string percent(const std::wstring& s) {
    std::string r;
    for (unsigned char ch : narrow(s)) { char b[4]; sprintf_s(b, "%%%02X", ch); r += b; }
    return r;
}

// ---------- помощники ----------
static std::wstring lower(std::wstring s) { CharLowerBuffW(s.data(), (DWORD)s.size()); return s; }
static std::wstring str(const JsonObject& o, const wchar_t* k) {
    if (!o.HasKey(k)) return {};
    const auto v = o.GetNamedValue(k);
    std::wstring r;
    if (v.ValueType() == JsonValueType::String) r = v.GetString();
    else if (v.ValueType() == JsonValueType::Number) r = std::to_wstring((long long)v.GetNumber());
    for (auto& c : r) if (c < 32) c = L' ';
    while (!r.empty() && r.back() == L' ') r.pop_back();
    while (!r.empty() && r.front() == L' ') r.erase(0, 1);
    return r;
}
static JsonArray list(const JsonObject& o, const wchar_t* k) {
    return o.HasKey(k) && o.GetNamedValue(k).ValueType() == JsonValueType::Array ? o.GetNamedArray(k) : JsonArray();
}
static bool clock(const std::wstring& s, int& out) {
    int h = 0, m = 0;
    if (swscanf_s(s.c_str(), L"%d:%d", &h, &m) != 2) return false;
    out = h * 60 + m;
    return true;
}
static bool span(Lesson& l, const std::wstring& a, const std::wstring& b) {
    int e = 0;
    if (!clock(a, l.start)) return false;
    if (clock(b, e) && e > l.start) l.len = e - l.start;
    return true;
}
static void put(std::vector<Lesson>& day, const Lesson& l) {   // одинаковые строки сайты иногда повторяют
    if (l.name.empty()) return;
    for (auto& x : day) if (x.start == l.start && x.sub == l.sub && x.name == l.name && x.type == l.type && x.room == l.room) return;
    day.push_back(l);
}
static std::wstring iso(int day) {
    int y, m, d;
    civil(day, y, m, d);
    wchar_t b[16];
    swprintf_s(b, L"%04d-%02d-%02d", y, m, d);
    return b;
}
static int dayOf(const std::wstring& s) {   // 2026-12-18 или 18.12.2026
    int a = 0, b = 0, c = 0;
    if (swscanf_s(s.c_str(), L"%d-%d-%d", &a, &b, &c) == 3) return dayNumber(a, b, c);
    if (swscanf_s(s.c_str(), L"%d.%d.%d", &a, &b, &c) == 3 && c > 2000) return dayNumber(c, b, a);
    return 0;
}
static void week(Days& out, int mon) { for (int i = 0; i < 7; ++i) out[mon + i]; }   // сайт ответил за всю неделю, даже если пар нет
static bool fits(const std::wstring& name, const std::wstring& q) { return lower(name).find(q) != std::wstring::npos; }
// Кусок HTML между метками, начиная с from. from сдвигается за найденное.
static std::string cut(const std::string& s, size_t& from, const char* a, const char* b) {
    const size_t i = s.find(a, from);
    if (i == std::string::npos) return {};
    const size_t p = i + strlen(a), e = s.find(b, p);
    if (e == std::string::npos) return {};
    from = e;
    return s.substr(p, e - p);
}
static std::string cut0(const std::string& s, const char* a, const char* b) { size_t p = 0; return cut(s, p, a, b); }
static std::vector<std::string> pieces(const std::string& s, const char* mark) {
    std::vector<std::string> r;
    for (size_t p = s.find(mark); p != std::string::npos;) {
        const size_t e = s.find(mark, p + 1);
        r.push_back(s.substr(p, e == std::string::npos ? e : e - p));
        p = e;
    }
    return r;
}

// ---------- ИГУ: открытый JSON, из которого рисуется страница расписания ----------
static bool isuFind(Web& w, const std::wstring& q, Groups& out) {
    std::string s;
    if (!w.get(L"https://schedule.isu.ru/api/catalog", s)) return false;
    for (const auto& v : list(JsonObject::Parse(wide(s)), L"groups")) {
        const auto name = str(v.GetObject(), L"name");
        if (fits(name, q)) out.push_back({name, name});
    }
    return true;
}
static bool isuLoad(Web& w, const std::wstring& group, int mon, Days& out) {
    std::string s;
    if (!w.get(L"https://schedule.isu.ru/api/schedule?group=" + wide(percent(group)) + L"&from=" + iso(mon) + L"&to=" + iso(mon + 6), s)) return false;
    const auto o = JsonObject::Parse(wide(s));
    if (!o.HasKey(L"lessons")) return false;
    week(out, mon);
    for (const auto& v : list(o, L"lessons")) {
        const auto x = v.GetObject();
        Lesson l;
        const int d = dayOf(str(x, L"date"));
        if (!d || !span(l, str(x, L"start"), str(x, L"end"))) continue;
        l.name = str(x, L"discipline");
        l.type = lower(str(x, L"type"));
        for (const auto& r : list(x, L"rooms")) {
            const auto n = str(r.GetObject(), L"name");
            if (!n.empty()) l.room += (l.room.empty() ? L"" : L", ") + n;
        }
        if (l.room.empty() && x.HasKey(L"remote") && x.GetNamedValue(L"remote").ValueType() == JsonValueType::Boolean && x.GetNamedBoolean(L"remote")) l.room = L"дистант";
        const auto subs = list(x, L"subgroups");
        if (!subs.Size()) { put(out[d], l); continue; }
        for (const auto& n : subs) if (n.ValueType() == JsonValueType::Number) { l.sub = (int)n.GetNumber(); put(out[d], l); }
    }
    return true;
}

// ---------- ИрГУПС: обычная страница на две недели, дни подписаны датами ----------
static bool irgupsFind(Web& w, const std::wstring& q, Groups& out) {
    std::string s;
    if (!w.get(L"https://rasp.irgups.ru/", s)) return false;
    const std::string token = cut0(s, "name=\"_csrf\" value=\"", "\"");   // поле самой формы поиска
    if (token.empty() || !w.get(L"https://rasp.irgups.ru/index.php", s, "_csrf=" + token + "&action=student&type=grp&grName=" + percent(q))) return false;
    for (size_t p = 0;;) {
        const auto id = cut(s, p, "'index.php?action=student&pid=", "&");
        if (id.empty()) break;
        const auto name = cleanHtml(cut(s, p, "jystify-conten-start\">", "</div>"));
        if (!name.empty()) out.push_back({wide(id), name});
    }
    if (out.empty() && s.find("action=student&amp;pid=") != std::string::npos) {   // группа одна - сайт сразу открывает её расписание
        const auto id = cut0(s, "action=student&amp;pid=", "&");
        const auto name = cleanHtml(cut0(s, "Группа ", "<"));
        if (!id.empty() && !name.empty()) out.push_back({wide(id), name});
    }
    return true;
}
static bool irgupsLoad(Web& w, const std::wstring& group, int, Days& out) {
    std::string s;
    if (!w.get(L"https://rasp.irgups.ru/index.php?action=student&pid=" + wide(percent(group)), s)) return false;
    if (s.find("Расписание занятий") == std::string::npos) return false;
    const std::string link = "action=student&pid=" + narrow(group);
    for (auto& sec : pieces(s, "<section id=\"scrollspy")) {
        const int d = dayOf(cleanHtml(cut0(sec, "<div class=\"fs-6\">", "</div>")));
        if (!d) continue;
        auto& day = out[d];
        for (auto& card : pieces(sec, "form-control shadow my-1 border-secondary-subtle")) {
            Lesson l;
            const auto t = cleanHtml(cut0(card, "<div class=\"fs-6 fw-bolder\">", "</div>"));
            const size_t dash = t.find(L'-');
            if (dash == std::wstring::npos || !span(l, t, t.substr(dash + 1))) continue;
            l.name = cleanHtml(cut0(card, "style=\"font-size: 1.15rem;\">", "</div>"));
            if (size_t p = card.find("action=aud&pid="); p != std::string::npos && (p = card.find("text-dark", p)) != std::string::npos) l.room = cleanHtml(cut(card, p, ">", "</div>"));
            l.type = lower(cleanHtml(cut0(card, "<i>(", ")</i>")));
            bool all = false;                                        // ссылка "pid=6110" - вся группа, "pid=6110&subgroup=2" - вторая подгруппа
            std::vector<int> subs;
            for (size_t p = card.find(link); p != std::string::npos; p = card.find(link, p + 1)) {
                const size_t e = p + link.size();
                if (!card.compare(e, 10, "&subgroup=")) subs.push_back(atoi(card.c_str() + e + 10));
                else if (e < card.size() && card[e] == '"') all = true;
            }
            if (all || subs.empty()) subs = {0};
            for (int k : subs) { l.sub = k; put(day, l); }
        }
    }
    return !out.empty();
}

// ---------- Авиационный техникум: JSON его публичной страницы, пары по номерам ----------
static bool iatFind(Web& w, const std::wstring& q, Groups& out) {
    std::string s;
    if (!w.get(L"https://schedule.irkat.ru/api/groups/all", s, {}, L"is-public: true")) return false;
    for (const auto& v : JsonArray::Parse(wide(s))) {
        const auto o = v.GetObject();
        const auto name = str(o, L"name");
        if (fits(name, q)) out.push_back({str(o, L"groupId"), name});
    }
    return true;
}
static bool iatLoad(Web& w, const std::wstring& group, int mon, Days& out) {
    static const int starts[] = {510, 610, 730, 830, 950, 1050, 1150};   // звонки из самой страницы, все пары по 90 минут
    std::string s;
    if (!w.get(L"https://schedule.irkat.ru/api/schedule/period?start=" + iso(mon) + L"&end=" + iso(mon + 6), s, {}, L"is-public: true")) return false;
    const auto o = JsonObject::Parse(wide(s));
    if (!o.HasKey(L"main")) return false;
    week(out, mon);
    auto at = [&](const JsonObject& x, Lesson& l) {
        const int n = _wtoi(str(x, L"lesson_number").c_str());
        if (n < 1 || n > 7) return 0;
        l.start = starts[n - 1];
        return dayOf(str(x, L"date"));
    };
    for (const auto& v : list(o, L"main")) {
        const auto x = v.GetObject();
        if (str(x, L"groupId") != group) continue;
        Lesson l;
        const int d = at(x, l);
        if (!d) continue;
        l.name = str(x, L"subject");
        l.room = str(x, L"cabinet");
        if (const auto r = str(x, L"second_cabinet"); !r.empty() && r != l.room) l.room += L" / " + r;
        const auto c = str(x, L"category");
        l.type = c == L"t" ? L"теория" : c == L"p" ? L"практика" : c == L"l" ? L"лабораторная работа" : c == L"c" ? L"курсовая работа" : L"";
        put(out[d], l);
    }
    for (const auto& v : list(o, L"custom")) {
        const auto x = v.GetObject();
        Lesson l;
        const int d = str(x, L"group_id") == group ? at(x, l) : 0;
        if (!d) continue;
        l.name = str(x, L"name") == L"class_hour" ? L"Классный час" : L"Событие";
        l.room = str(x, L"cabinet");
        put(out[d], l);
    }
    return true;
}

// ---------- ИРКПО: одно расписание на семестр, часть пар идёт через неделю ----------
static bool irkpoFind(Web& w, const std::wstring& q, Groups& out) {
    std::string s;
    if (!w.get(L"https://irkpo.ru/mtr/api/schedule/find?query=" + wide(percent(q)), s)) return false;
    for (const auto& v : JsonArray::Parse(wide(s))) {
        const auto o = v.GetObject();
        if (str(o, L"type") == L"groupId") out.push_back({str(o, L"id"), str(o, L"name")});   // там же ищутся преподаватели
    }
    return true;
}
static bool irkpoLoad(Web& w, const std::wstring& group, int, Days& out) {
    static const wchar_t* names[] = {L"ПН", L"ВТ", L"СР", L"ЧТ", L"ПТ", L"СБ", L"ВС"};
    std::string s;
    if (!w.get(L"https://irkpo.ru/mtr/api/schedule?groupId=" + wide(percent(group)), s)) return false;
    const auto o = JsonObject::Parse(wide(s));
    const int now = dayOf(str(o, L"currentDate")), type = _wtoi(str(o, L"currentWeekType").c_str());   // какая неделя сейчас, говорит сам сайт
    if (!now || !o.HasKey(L"items")) return false;
    const int base = mondayOf(now), weeks = 4;
    for (int k = 0; k < weeks; ++k) week(out, base + k * 7);
    for (const auto& dv : list(o, L"items")) {
        const auto dayName = str(dv.GetObject(), L"dayOfWeek");
        const int wd = int(std::find(names, names + 7, dayName) - names);
        if (wd > 6) continue;
        for (const auto& lv : list(dv.GetObject(), L"lessonIndexes")) for (const auto& iv : list(lv.GetObject(), L"items")) {
            const auto x = iv.GetObject();
            Lesson l;
            if (!str(x, L"studentName").empty()) continue;   // индивидуальные занятия одного студента
            if (!span(l, str(lv.GetObject(), L"lessonStartTime"), str(lv.GetObject(), L"lessonEndTime"))) continue;
            l.name = str(x, L"lessonName");
            const auto comment = str(x, L"comment");
            if (l.name.empty()) { l.name = comment; if (!l.name.empty()) CharUpperBuffW(l.name.data(), 1); }
            else l.note = comment;
            l.room = str(x, L"classroom");
            if (const auto where = str(x, L"location"); !where.empty()) l.room += (l.room.empty() ? L"" : L" ") + where;
            l.sub = _wtoi(str(x, L"subgroup").c_str());
            const int t = _wtoi(str(x, L"weekType").c_str());
            for (int k = 0; k < weeks; ++k) if (!t || !type || (t == type) == (k % 2 == 0)) put(out[base + k * 7 + wd], l);
        }
    }
    return true;
}

// ---------- Базовый медколледж: страницы программы "Экспресс-расписание", две недели начиная с сегодня ----------
using Files = std::vector<std::pair<std::string, std::wstring>>;
static bool ibmkList(Web& w, Files& out) {
    std::string s;
    if (!w.get(L"http://rasp.irkbmk.ru/cg.htm", s)) return false;
    for (size_t p = 0; (p = s.find("href=\"cg", p)) != std::string::npos;) {
        p += 6;
        const auto file = s.substr(p, s.find('"', p) - p);
        if (!isdigit((unsigned char)file[2])) continue;
        if (const auto name = cleanHtml(cut(s, p, ">", "</a>")); !name.empty()) out.push_back({file, name});
    }
    return !out.empty();
}
static bool ibmkFind(Web& w, const std::wstring& q, Groups& out) {
    Files all;
    if (!ibmkList(w, all)) return false;
    for (auto& [f, n] : all) if (fits(n, q)) out.push_back({n, n});
    return true;
}
static bool ibmkLoad(Web& w, const std::wstring& group, int, Days& out) {
    // Звонки с irkbmk.ru/raspisanie: понедельник, остальные дни. 7 и 8 - две пары очно-заочной формы.
    static const int bell[2][9][2] = {{{480, 30}, {520, 90}, {620, 90}, {730, 90}, {830, 90}, {940, 90}, {1040, 90}, {1020, 90}, {1120, 90}},
                                      {{450, 30}, {480, 90}, {580, 90}, {690, 90}, {790, 90}, {900, 90}, {1000, 90}, {1020, 90}, {1120, 90}}};
    static const std::pair<std::wstring, const wchar_t*> kinds[] = {{L" (Лек)", L"лекция"}, {L" (Пр)", L"практика"}, {L" (Лаб)", L"лабораторная работа"},
                                                                    {L" (Э)", L"экзамен"}, {L" (ПП)", L"производственная практика"}};
    Files all;
    std::string s;
    if (!ibmkList(w, all)) return false;
    const auto me = std::find_if(all.begin(), all.end(), [&](auto& x) { return x.second == group; });   // номер файла может смениться, имя - нет
    if (me == all.end() || !w.get(L"http://rasp.irkbmk.ru/" + wide(me->first), s)) return false;
    auto width = [](const std::string& cell) { return std::max(1, atoi(cut0(cell, "colspan=\"", "\"").c_str())); };
    int d = 0, n = -1;
    for (auto& row : pieces(s, "<TR>")) {
        const auto cells = pieces(row, "<TD ");
        auto head = [](const std::string& c) { return c.substr(0, c.find('>')).find("class=hd") != std::string::npos; };
        int total = 0, from = 0;
        for (auto& c : cells) if (!head(c)) total += width(c);
        for (auto& cell : cells) {
            const auto body = cut0(cell, ">", "</TD>");
            if (head(cell)) {
                if (cell.find("rowspan") != std::string::npos) { d = dayOf(cleanHtml(body.substr(0, body.find('<')))); n = -1; if (d) out[d]; }
                else if (body.size() == 1 && isdigit((unsigned char)body[0])) n = body[0] - '0';
                continue;
            }
            const int first = from, size = width(cell);
            from += size;
            if (!d || n < 0 || n > 8) continue;
            for (auto& one : pieces(body, "<a class=\"z1\"")) {
                Lesson l;
                const auto& b = bell[d != mondayOf(d)][n];
                l.start = b[0]; l.len = b[1];
                l.name = cleanHtml(cut0(one, ">", "</a>"));
                if (size_t z = one.find("class=\"z2\""); z != std::string::npos) l.room = cleanHtml(cut(one, z, ">", "</a>"));
                for (auto& [k, v] : kinds) if (l.name.ends_with(k)) { l.type = v; l.name.resize(l.name.size() - k.size()); break; }
                if (one.find(">СРС</a>") != std::string::npos) l.type = L"самостоятельная работа";
                // Ячейка на всю ширину - общая пара, на часть - только этим подгруппам.
                if (size >= total) put(out[d], l);
                else for (int k = 0; k < size; ++k) { l.sub = first + k + 1; put(out[d], l); }
            }
        }
    }
    return !out.empty();
}

// ---------- РАЭПК: JSON его страницы, недели считаются от начала семестра ----------
static const wchar_t* kRaepk = L"https://raepk.raspisanie-online.ru/api/";
static bool raepkFind(Web& w, const std::wstring& q, Groups& out) {
    for (int course = 1; course <= 4; ++course) {
        std::string s;
        if (!w.get(kRaepk + (L"groups?city=irkutsk&course=" + std::to_wstring(course)), s)) return false;
        for (const auto& v : JsonArray::Parse(wide(s))) {
            const auto name = str(v.GetObject(), L"name");
            if (fits(name, q)) out.push_back({std::to_wstring(course) + L"-" + str(v.GetObject(), L"id"), name});
        }
    }
    return true;
}
static bool raepkLoad(Web& w, const std::wstring& group, int mon, Days& out) {
    static const wchar_t* names[] = {L"Понедельник", L"Вторник", L"Среда", L"Четверг", L"Пятница", L"Суббота"};
    std::string s;
    int course = 0, id = 0;
    if (swscanf_s(group.c_str(), L"%d-%d", &course, &id) != 2 || !w.get(std::wstring(kRaepk) + L"semester-dates?city=irkutsk", s)) return false;
    const auto term = JsonObject::Parse(wide(s));
    const int a = dayOf(str(term, L"start")), b = dayOf(str(term, L"end"));
    if (!a || !b) return false;
    if (mon < mondayOf(a) || mon > b) return true;   // за пределами семестра сайт ничего не знает
    wchar_t tail[120];
    swprintf_s(tail, L"schedule?city=irkutsk&course=%d&group_id=%d&week=%d", course, id, (mon - mondayOf(a)) / 7);
    if (!w.get(std::wstring(kRaepk) + tail, s)) return false;
    const auto o = JsonObject::Parse(wide(s));
    week(out, mon);
    for (int i = 0; i < 6; ++i) {
        int n = 0;
        for (const auto& v : list(o, names[i])) {
            if (v.ValueType() != JsonValueType::Object) { ++n; continue; }   // пустое место в сетке приходит как []
            const auto x = v.GetObject();
            Lesson l;
            if (!span(l, str(x, L"time_start"), str(x, L"time_end"))) { l.start = 540 + n * 90; l.len = 80; }   // так же считает страница сайта
            ++n;
            l.name = str(x, L"subject");
            l.room = str(x, L"room");
            l.note = str(x, L"note");
            put(out[mon + i], l);
        }
    }
    return true;
}

// ---------- общее ----------
struct Site {
    const wchar_t* key;
    bool (*find)(Web&, const std::wstring&, Groups&);
    bool (*load)(Web&, const std::wstring&, int, Days&);
};
static const Site kSites[] = {{L"isu", isuFind, isuLoad}, {L"irgups", irgupsFind, irgupsLoad}, {L"iat", iatFind, iatLoad},
                              {L"irkpo", irkpoFind, irkpoLoad}, {L"ibmk", ibmkFind, ibmkLoad}, {L"raepk", raepkFind, raepkLoad}};
static const Site* site(const std::wstring& key) {
    for (auto& s : kSites) if (key == s.key) return &s;
    return nullptr;
}
bool siteKnown(const std::wstring& key) { return site(key) != nullptr; }
bool siteFind(const std::wstring& key, const std::wstring& q, Groups& out) try {
    const auto* s = site(key);
    Web w;
    if (!s || !s->find(w, lower(q), out)) return false;
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.name < b.name; });
    if (out.size() > 200) out.resize(200);
    return true;
} catch (...) { return false; }
bool siteLoad(const std::wstring& key, const std::wstring& group, int monday, Days& out) try {
    const auto* s = site(key);
    Web w;
    return s && s->load(w, group, monday, out);
} catch (...) { return false; }
