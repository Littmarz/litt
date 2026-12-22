#include "sources.h"
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

int dayNumber(int y, int m, int d) {  // григорианский календарь -> номер дня
    y -= m <= 2;
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
void civil(int z, int& y, int& m, int& d) {
    z += 719468;
    const int era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp + (mp < 10 ? 3 : -9);
    y = yoe + era * 400 + (m <= 2);
}
int today() { SYSTEMTIME t; GetLocalTime(&t); return dayNumber(t.wYear, t.wMonth, t.wDay); }
int nowMinutes() { SYSTEMTIME t; GetLocalTime(&t); return t.wHour * 60 + t.wMinute; }
int mondayOf(int day) { return day - (day + 3) % 7; }  // 01.01.1970 был четверг

std::wstring shortName(const std::wstring& name) {
    std::vector<std::wstring> words;
    std::wstring cur;
    for (wchar_t c : name + L" ") {
        if (IsCharAlphaNumericW(c)) { cur += c; continue; }
        if (cur.size() > 3 || (cur.size() > 1 && IsCharUpperW(cur[0]))) words.push_back(cur);
        cur.clear();
    }
    if (words.size() < 2) {
        const std::wstring w = words.empty() ? name : words[0];
        return w.size() > 11 ? w.substr(0, 10) + L"." : w;
    }
    std::wstring r;
    for (auto& w : words) r += w[0];
    CharUpperW(r.data());
    return r;
}

// ---------- разбор страницы ----------
std::wstring cleanHtml(const std::string& raw) {
    static const std::pair<const char*, const char*> ent[] = {{"&nbsp;", " "}, {"&quot;", "\""}, {"&laquo;", "«"}, {"&raquo;", "»"},
        {"&mdash;", "-"}, {"&ndash;", "-"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&#039;", "'"}, {"&amp;", "&"}};
    std::string s;
    for (size_t i = 0; i < raw.size(); ++i) {
        bool hit = false;
        if (raw[i] == '&')
            for (auto& [from, to] : ent)
                if (!raw.compare(i, strlen(from), from)) { s += to; i += strlen(from) - 1; hit = true; break; }
        if (!hit) s += raw[i];
    }
    std::wstring r;
    for (wchar_t c : wide(s)) {
        if (c == 0xA0 || c == L'\n' || c == L'\r' || c == L'\t') c = L' ';
        if (c != L' ' || (!r.empty() && r.back() != L' ')) r += c;
    }
    while (!r.empty() && r.back() == L' ') r.pop_back();
    return r;
}

// Переносы сайт пишет в названии: 1-ая подгруппа «Базы данных», перенос с 2026.12.18
static void splitName(const std::wstring& raw, Lesson& l) {
    l.name = raw;
    const size_t a = raw.find(L'«'), b = raw.rfind(L'»'), pg = raw.find(L"-ая подгруппа");
    const bool marked = a == 0 || pg == 1 || raw.rfind(L"Разовый перенос", 0) == 0;
    if (!marked || a == std::wstring::npos || b == std::wstring::npos || b < a) return;
    if (pg != std::wstring::npos && pg > 0 && pg < a && iswdigit(raw[pg - 1])) l.sub = raw[pg - 1] - L'0';
    l.name = raw.substr(a + 1, b - a - 1);
    std::wstring n = raw.substr(b + 1);
    while (!n.empty() && (n[0] == L',' || n[0] == L' ')) n.erase(0, 1);
    for (size_t i = 0; i + 10 <= n.size(); ++i)  // 2026.12.18 -> 18.12
        if (iswdigit(n[i]) && iswdigit(n[i + 3]) && n[i + 4] == L'.' && n[i + 7] == L'.')
            n.replace(i, 10, n.substr(i + 8, 2) + L"." + n.substr(i + 5, 2));
    l.note = n;
}

bool Schedule::parse(const std::string& h, Week& out) {
    if (h.find("info-block") == std::string::npos) return false;  // не страница расписания
    if (size_t p = h.find("info-block-header\">"); p != std::string::npos) {  // "Группа ИСТб-25-2"
        p += 19;
        out.title = cleanHtml(h.substr(p, h.find('<', p) - p));
        if (out.title.rfind(L"Группа ", 0) == 0) out.title.erase(0, 7); else out.title.clear();
    }
    // Действующую половину сетки берём из класса контейнера. Имена odd/even на сайте не совпадают
    // с названием недели, поэтому по календарю её вычислять нельзя.
    const std::string active = h.find("sch-list-week-odd") != std::string::npos ? "week-odd" : "week-even";
    enum Field { None, Time, Name, Type, Room, Module, Group } field = None;
    int depth = 0, fieldDepth = 0, day = 0, start = 0;
    bool weekOn = false, haveCard = false;
    std::string text;
    std::wstring module;
    Lesson card;
    auto flush = [&] {
        if (haveCard && weekOn && day && !card.name.empty()) {
            if (card.room.empty() && module.find(L"ДОТ") != std::wstring::npos) card.room = L"ДОТ";
            if (card.gone && card.note.rfind(L"на ", 0) == 0) card.note = L"перенесено " + card.note;
            card.start = start;
            out.days[day].push_back(card);
        }
        haveCard = false;
    };
    auto store = [&] {
        const std::wstring t = cleanHtml(text);
        if (field == Time) { int a = 0, b = 0; swscanf_s(t.c_str(), L"%d:%d", &a, &b); start = a * 60 + b; }
        if (field == Name) splitName(t, card);
        if (field == Type) card.type = t;
        if (field == Room) card.room = t;
        if (field == Module) module = t;
        if (field == Group && !card.sub)
            if (const size_t p = t.find(L"подгруппа "); p != std::wstring::npos && p + 10 < t.size() && iswdigit(t[p + 10])) card.sub = t[p + 10] - L'0';
        field = None;
    };
    for (size_t i = 0; i < h.size();) {
        if (h[i] != '<') { if (field) text += h[i]; ++i; continue; }
        if (!h.compare(i, 4, "<!--")) { i = h.find("-->", i); if (i == std::string::npos) break; i += 3; continue; }
        const size_t e = h.find('>', i);
        if (e == std::string::npos) break;
        const std::string tag = h.substr(i + 1, e - i - 1);
        i = e + 1;
        const bool close = !tag.empty() && tag[0] == '/';
        size_t n = close;
        while (n < tag.size() && isalnum((unsigned char)tag[n])) ++n;
        const std::string name = tag.substr(close, n - close);
        if (close) {
            if (name != "div") continue;
            if (field && depth == fieldDepth) store();
            --depth;
            continue;
        }
        const size_t c = tag.find("class=\"");
        const std::string cls = c == std::string::npos ? "" : " " + tag.substr(c + 7, tag.find('"', c + 7) - c - 7) + " ";
        auto has = [&](const char* k) { return cls.find(" " + std::string(k) + " ") != std::string::npos; };
        if (name == "script" || name == "style" || has("schcls-item-name-link")) {  // внутри ничего полезного
            i = h.find("</" + name, i);
            if (i == std::string::npos) break;
            i = h.find('>', i) + 1;
            continue;
        }
        if (name == "div") ++depth;
        auto take = [&](Field f) { text.clear(); field = f; fieldDepth = depth; };
        if (has("sch-list-day-header")) {
            flush();
            int d = 0, m = 0, y = 0;
            const size_t p = tag.find("date-");
            if (p != std::string::npos && sscanf_s(tag.c_str() + p, "date-%d.%d.%d", &d, &m, &y) == 3) { day = dayNumber(y, m, d); out.days[day]; }
        } else if (has("sch-list-item-week")) { flush(); weekOn = has("week-all") || has(active.c_str()); }
        else if (has("schcls-item")) { flush(); haveCard = true; card = {}; module.clear(); card.gone = has("card-unactive"); }
        else if (has("sch-list-item-time-inner")) { flush(); take(Time); }
        else if (has("schcls-item-name")) take(Name);
        else if (has("schcls-item-distype")) take(Type);
        else if (has("schcls-item-aud")) take(Room);
        else if (has("schcls-item-module")) take(Module);
        else if (has("schcls-item-group")) take(Group);
    }
    flush();
    // У перенесённых пар сайт не пишет тип. Берём его у такой же пары, тоже разбитой на подгруппы.
    for (auto& [d, v] : out.days) for (auto& l : v)
        if (l.type.empty() && l.sub)
            for (auto& [d2, v2] : out.days) for (auto& o : v2)
                if (l.type.empty() && o.sub && o.name == l.name) l.type = o.type;
    for (auto& [d, v] : out.days) std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.start < b.start; });
    return true;
}

// Ответ поиска: ссылки вида <a href="/raspisanie/grup/478238/"><span ...>ИСТб-25</span>-2</a>, там же преподаватели и аудитории.
std::vector<Schedule::Group> Schedule::parseGroups(const std::string& h, std::wstring q) {
    static const std::string key = "href=\"/raspisanie/grup/";
    std::vector<Group> all, exact;
    CharUpperW(q.data());
    for (size_t p = h.find("page-content"); (p = h.find(key, p)) != std::string::npos;) {
        p += key.size();
        Group g;
        while (p < h.size() && isdigit((unsigned char)h[p])) g.id += h[p++];
        const size_t b = h.find('>', p), e = h.find("</a>", p);
        if (e == std::string::npos || b > e) break;
        std::string t;
        bool tag = false;
        for (size_t i = b + 1; i < e; ++i) { if (h[i] == '<') tag = true; else if (h[i] == '>') tag = false; else if (!tag) t += h[i]; }
        g.name = cleanHtml(t);
        if (g.id.empty() || g.name.empty() || std::any_of(all.begin(), all.end(), [&](auto& x) { return x.id == g.id; })) continue;
        all.push_back(g);
        std::wstring up = g.name;
        CharUpperW(up.data());
        if (up.find(q) != std::wstring::npos) exact.push_back(g);
    }
    auto& r = exact.empty() ? all : exact;  // сайт примешивает и группы, где совпало не название
    std::sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.name < b.name; });
    return r;
}

// ---------- хранение ----------
std::shared_ptr<Schedule> Schedule::get(Host& h) {
    static std::weak_ptr<Schedule> one;
    auto p = one.lock();
    if (!p) { p.reset(new Schedule(h)); one = p; }
    return p;
}
Schedule::Schedule(Host& h) : host_(h), source_(h.cfg().source), calendar_(h.cfg().calendar), group_(h.cfg().group), sub_(h.cfg().subgroup) { load(); loadOwn(); loadPassed(); }

const std::vector<Schedule::School>& Schedule::schools() {
    // Ключ с точкой - адрес сайта на системе РУЗ: чтобы добавить такой же вуз, хватит строки здесь. Остальные описаны в sites.cpp.
    static const std::vector<School> list = {
        {L"istu", L"ИРНИТУ", L"ИСТб-25", true}, {L"isu", L"ИГУ", L"02241", true}, {L"irgups", L"ИрГУПС", L"ИС.1-25", true},
        {L"iat", L"Авиационный техникум (ИАТ)", L"ВЕБ-25", true}, {L"irkpo", L"Педагогический колледж (ИРКПО)", L"А-126", true},
        {L"ibmk", L"Базовый медколледж (ИБМК)", L"ЛД-25", true}, {L"raepk", L"РАЭПК", L"КИО-25", true}, {L"ts.mpei.ru", L"МЭИ", L"А-01-25"}, {L"ruz.fa.ru", L"Финансовый университет", L"ПИ25"},
        {L"rasp.omgtu.ru", L"ОмГТУ", L"ИВТ-25"}, {L"ruz.mgimo.ru", L"МГИМО", L"1МО"}, {L"ruz.mstuca.ru", L"МГТУ ГА", L"УВД"}};
    return list;
}
static bool known(const std::wstring& source) {
    return std::any_of(Schedule::schools().begin(), Schedule::schools().end(), [&](auto& s) { return source == s.key; });
}
std::wstring Schedule::key() const {
    if (source_ == L"istu") return group_;
    return source_ + L":" + (isIcal() ? std::to_wstring(std::hash<std::wstring>{}(calendar_)) : group_);
}

// Своё расписание: день недели, начало, минуты, чередование, название, вид, аудитория.
void Schedule::loadOwn() {
    std::ifstream f(dataFile(L"pairs.txt"), std::ios::binary);
    for (std::string line; std::getline(f, line);) {
        std::vector<std::string> p;
        std::stringstream ss(line);
        for (std::string x; std::getline(ss, x, '\t');) p.push_back(x);
        p.resize(std::max<size_t>(p.size(), 7));
        Own o{atoi(p[0].c_str()), {}};
        o.l.start = atoi(p[1].c_str()); o.l.len = std::max(1, atoi(p[2].c_str())); o.l.every = atoi(p[3].c_str());
        o.l.name = wide(p[4]); o.l.type = wide(p[5]); o.l.room = wide(p[6]);
        if (!o.l.name.empty()) own_.push_back(o);
    }
}
void Schedule::saveOwn() {
    std::string s;
    for (auto& [d, l] : own_)
        s += std::to_string(d) + "\t" + std::to_string(l.start) + "\t" + std::to_string(l.len) + "\t" + std::to_string(l.every) + "\t" +
             narrow(l.name) + "\t" + narrow(l.type) + "\t" + narrow(l.room) + "\n";
    writeFile(dataFile(L"pairs.txt"), s);
    notify();
}
static int parity(int day) { return (mondayOf(day) + 3) / 7 % 2 + 1; }
void Schedule::addOwn(int day, Lesson l) { own_.push_back({day - mondayOf(day), std::move(l)}); saveOwn(); }
void Schedule::removeOwn(int i) { if (i >= 0 && i < (int)own_.size()) { own_.erase(own_.begin() + i); saveOwn(); } }
void Schedule::toggleEvery(int i, int day) {
    if (i < 0 || i >= (int)own_.size()) return;
    own_[i].l.every = own_[i].l.every ? 0 : parity(day);
    saveOwn();
}
// ---------- автоматы ----------
// Осенний семестр с августа по январь вместе с сессией, весенний с февраля по июль.
static int termOf(int day) {
    int y, m, d;
    civil(day, y, m, d);
    return m >= 8 ? y * 2 + 1 : m == 1 ? y * 2 - 1 : y * 2;
}
// Одно и то же название сайт пишет по-разному: 1-ая подгруппа «Базы данных», перенос с 2026.12.18
static std::wstring subjectKey(const std::wstring& name) {
    std::wstring s = name;
    if (const size_t a = s.find(L'«'), b = s.rfind(L'»'); a != std::wstring::npos && b != std::wstring::npos && b > a + 1) s = s.substr(a + 1, b - a - 1);
    CharLowerW(s.data());
    if (const size_t p = s.find(L"-ая подгруппа"); p == 1) s.erase(0, 14);
    for (const wchar_t* cut : {L", перен", L"(перен"}) if (const size_t p = s.find(cut); p != std::wstring::npos && p) s.resize(p);
    std::wstring r;
    for (wchar_t c : s) {
        if (c == L'ё') c = L'е';
        if (c == 0xA0 || c == L'\t') c = L' ';
        if (c != L' ' || (!r.empty() && r.back() != L' ')) r += c;
    }
    while (!r.empty() && (r.back() == L' ' || r.back() == L'.' || r.back() == L',')) r.pop_back();
    return r;
}
void Schedule::loadPassed() {
    std::ifstream f(dataFile(L"auto.txt"), std::ios::binary);
    for (std::string line; std::getline(f, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t t = line.find('\t');
        const int term = atoi(line.c_str());
        if (t != std::string::npos && term >= termOf(today())) passed_.push_back({term, wide(line.substr(t + 1))});   // прошлые семестры забываем
    }
}
bool Schedule::sameSubject(const std::wstring& a, const std::wstring& b) { return subjectKey(a) == subjectKey(b); }
bool Schedule::passed(const std::wstring& name, int day) const {
    return !passed_.empty() && std::find(passed_.begin(), passed_.end(), std::pair(termOf(day), subjectKey(name))) != passed_.end();
}
void Schedule::togglePassed(const std::wstring& name, int day) {
    const std::pair mark(termOf(day), subjectKey(name));
    if (!std::erase(passed_, mark)) passed_.push_back(mark);
    std::string s;
    for (auto& [t, n] : passed_) s += std::to_string(t) + "\t" + narrow(n) + "\n";
    writeFile(dataFile(L"auto.txt"), s);
    notify();
}

std::vector<int> Schedule::subs() const {
    std::vector<int> r;
    if (source_ == L"istu") r = {1, 2};
    for (auto& [m, w] : weeks_) for (auto& [d, v] : w.days) for (auto& l : v)
        if (l.sub && std::find(r.begin(), r.end(), l.sub) == r.end()) r.push_back(l.sub);
    std::sort(r.begin(), r.end());
    return r;
}
long long Schedule::stale(int day) const {
    const int mon = mondayOf(day);
    const auto w = weeks_.find(mon);
    return w != weeks_.end() && failed_.count(mon) ? w->second.at : 0;
}

void Schedule::load() {
    std::ifstream f(dataFile(L"schedule.txt"), std::ios::binary);
    Week* w = nullptr;
    for (std::string line; std::getline(f, line);) {
        std::vector<std::string> p;
        std::stringstream ss(line);
        for (std::string x; std::getline(ss, x, '\t');) p.push_back(x);
        p.resize(std::max<size_t>(p.size(), 10));
        if (p[0] == "W") {
            w = p[1] == narrow(key()) ? &weeks_[atoi(p[2].c_str())] : nullptr;
            if (w) w->at = _atoi64(p[3].c_str());
        } else if (w && p[0] == "D") w->days[atoi(p[1].c_str())];
        else if (w && p[0] == "L") {
            Lesson l;
            l.start = atoi(p[2].c_str()); l.sub = atoi(p[3].c_str()); l.gone = p[4] == "1";
            l.name = wide(p[5]); l.type = wide(p[6]); l.room = wide(p[7]); l.note = wide(p[8]);
            if (const int n = atoi(p[9].c_str()); n > 0) l.len = n;
            w->days[atoi(p[1].c_str())].push_back(l);
        }
    }
}

void Schedule::save() const {
    std::string s;
    for (auto& [mon, w] : weeks_) {
        s += "W\t" + narrow(key()) + "\t" + std::to_string(mon) + "\t" + std::to_string(w.at) + "\n";
        for (auto& [d, v] : w.days) {
            s += "D\t" + std::to_string(d) + "\n";
            for (auto& l : v)
                s += "L\t" + std::to_string(d) + "\t" + std::to_string(l.start) + "\t" + std::to_string(l.sub) + "\t" + (l.gone ? "1" : "0") + "\t" +
                     narrow(l.name) + "\t" + narrow(l.type) + "\t" + narrow(l.room) + "\t" + narrow(l.note) + "\t" + std::to_string(l.len) + "\n";
        }
    }
    writeFile(dataFile(L"schedule.txt"), s);
}

void Schedule::notify() {
    const auto copy = listeners_;
    for (auto& l : copy) l.second();
}

void Schedule::change() {
    weeks_.clear(); failed_.clear(); loading_.clear();
}
void Schedule::setGroup(const std::wstring& source, const Group& g, int sub) {
    if (g.id != group_ || source != source_) { change(); if (source != source_) sub = 0; }
    source_ = source; group_ = g.id; sub_ = sub;
    auto& c = host_.cfg();
    c.source = source; c.group = g.id; c.groupName = g.name; c.subgroup = sub;
    c.saveGroup();
    notify();
}
void Schedule::setCalendar(const std::wstring& url) {
    change();
    source_ = L"ical"; calendar_ = url; sub_ = 0;
    auto& c = host_.cfg();
    c.source = source_; c.calendar = url; c.subgroup = 0;
    c.saveGroup();
    notify();
}
void Schedule::setOwn() {
    change();
    source_ = L"own"; sub_ = 0;
    auto& c = host_.cfg();
    c.source = source_; c.subgroup = 0;
    c.saveGroup();
    notify();
}
void Schedule::find(const std::wstring& source, const std::wstring& query, Found done) {
    if (!known(source)) return;
    struct Job { std::weak_ptr<Schedule> me; Host* host; std::wstring source, q; Found done; };
    auto* job = new Job{weak_from_this(), &host_, source, query, std::move(done)};
    const auto work = [](PTP_CALLBACK_INSTANCE, void* c) {
        std::unique_ptr<Job> j((Job*)c);
        std::string body;
        std::vector<Group> list;
        bool ok;
        if (j->source == L"istu") {
            ok = Web().get(L"https://www.istu.edu/raspisanie/poisk", body, "zapros=" + percent(j->q));
            if (ok) list = parseGroups(body, j->q);
        } else if (siteKnown(j->source)) ok = siteFind(j->source, j->q, list);
        else ok = Web().get(L"https://" + j->source + L"/api/search?type=group&term=" + wide(percent(j->q)), body) && parseRuzGroups(body, list);
        j->host->post([me = j->me, done = std::move(j->done), ok, list = std::move(list)] { if (me.lock()) done(ok, list); });
    };
    if (!TrySubmitThreadpoolCallback(work, job, nullptr)) { auto d = std::move(job->done); delete job; d(false, {}); }
}

void Schedule::want(int day) {
    if (!ready() || isOwn() || (!isIcal() && !known(source_))) return;
    if (isIcal() || siteKnown(source_)) for (auto& [m, on] : loading_) if (on) return;   // ответ бывает сразу на несколько недель
    const int mon = mondayOf(day);
    const auto it = weeks_.find(mon);
    if (loading_[mon] || (it != weeks_.end() && time(nullptr) - it->second.at < 6 * 3600)) return;
    if (auto f = failed_.find(mon); f != failed_.end() && GetTickCount64() - f->second < 15 * 60000) return;
    loading_[mon] = true;
    int y, m, d;
    civil(mon, y, m, d);
    wchar_t b[300];
    std::wstring url = calendar_;
    if (source_ == L"istu") {
        swprintf_s(b, L"https://www.istu.edu/raspisanie/grup/%.20s/%02d.%02d.%d/", group_.c_str(), d, m, y);
        url = b;
    } else if (!isIcal() && !siteKnown(source_)) {
        int y2, m2, d2;
        civil(mon + 6, y2, m2, d2);
        swprintf_s(b, L"https://%.100s/api/schedule/group/%.20s?start=%d.%02d.%02d&finish=%d.%02d.%02d&lng=1", source_.c_str(), group_.c_str(), y, m, d, y2, m2, d2);
        url = b;
    }
    struct Job { std::weak_ptr<Schedule> me; Host* host; std::wstring url, source, group, key; int mon; };
    auto* job = new Job{weak_from_this(), &host_, url, source_, group_, key(), mon};
    const auto work = [](PTP_CALLBACK_INSTANCE, void* c) {
        std::unique_ptr<Job> j((Job*)c);
        std::string html;
        auto got = std::make_shared<std::map<int, Week>>();
        Week& w = (*got)[j->mon];
        bool ok;
        if (siteKnown(j->source)) {          // день, про который сайт промолчал, в ответ не попадает
            Days all;
            ok = siteLoad(j->source, j->group, j->mon, all);
            for (auto& [d, v] : all) (*got)[mondayOf(d)].days[d] = std::move(v);
        } else ok = Web().get(j->url, html);
        if (ok && j->source == L"istu") ok = parse(html, w);
        else if (siteKnown(j->source)) {}
        else if (ok && j->source != L"ical") ok = parseRuz(html, w.days);
        else if (ok) {                       // календарь раскладываем сразу на семестр вперёд
            const int from = std::min(mondayOf(today()) - 14, j->mon), to = std::max(mondayOf(today()) + 18 * 7, j->mon) + 6;
            Days all;
            ok = parseIcal(html, from, to, all);
            for (int d = from; d <= to; d += 7) (*got)[d];
            for (auto& [d, v] : all) (*got)[mondayOf(d)].days[d] = std::move(v);
        }
        for (auto& [m, x] : *got) {
            x.at = time(nullptr);
            for (auto& [d, v] : x.days) std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.start < b.start; });
        }
        j->host->post([me = j->me, got, ok, mon = j->mon, key = j->key] {
            auto s = me.lock();
            if (!s || s->key() != key) return;  // пока грузилось, группу сменили
            s->loading_[mon] = false;
            if (ok) {
                const std::wstring title = (*got)[mon].title;
                for (auto& [m, x] : *got) {
                    if (siteKnown(s->source_)) x.days.merge(s->weeks_[m].days);   // прошедшие дни часть сайтов уже не показывает, оставляем свои
                    s->weeks_[m] = std::move(x);
                    s->failed_.erase(m);
                }
                s->failed_.erase(mon);
                std::erase_if(s->weeks_, [](auto& p) { return p.first < mondayOf(today()) - 14; });
                s->save();
                if (auto& c = s->host_.cfg(); c.groupName.empty() && !title.empty()) { c.groupName = title; c.saveGroup(); }
            } else s->failed_[mon] = GetTickCount64();
            s->notify();
        });
    };
    if (!TrySubmitThreadpoolCallback(work, job, nullptr)) { delete job; loading_[mon] = false; }
}

Schedule::State Schedule::state(int day) const {
    if (isOwn()) return State::Ready;
    const int mon = mondayOf(day);
    if (auto w = weeks_.find(mon); w != weeks_.end()) return siteKnown(source_) && !w->second.days.count(day) ? State::Unknown : State::Ready;
    if (auto l = loading_.find(mon); l != loading_.end() && l->second) return State::Loading;
    return failed_.count(mon) ? State::Failed : State::None;
}

std::vector<Lesson> Schedule::day(int d) const {
    std::vector<Lesson> r;
    if (isOwn()) {
        for (int i = 0; i < (int)own_.size(); ++i)
            if (own_[i].weekday == d - mondayOf(d) && (!own_[i].l.every || own_[i].l.every == parity(d))) { r.push_back(own_[i].l); r.back().own = i; }
        std::stable_sort(r.begin(), r.end(), [](auto& a, auto& b) { return a.start < b.start; });
        return r;
    }
    if (auto w = weeks_.find(mondayOf(d)); w != weeks_.end())
        if (auto x = w->second.days.find(d); x != w->second.days.end())
            for (auto& l : x->second) if (!l.sub || !sub_ || l.sub == sub_) r.push_back(l);
    return r;
}

std::vector<std::wstring> Schedule::labSubjects() const {
    std::vector<std::wstring> r;
    if (isOwn()) for (auto& o : own_) if (o.l.lab() && std::find(r.begin(), r.end(), o.l.name) == r.end()) r.push_back(o.l.name);
    for (auto& [m, w] : weeks_) for (auto& [d, v] : w.days) for (auto& l : v)
        if (l.lab() && (!l.sub || !sub_ || l.sub == sub_) && std::find(r.begin(), r.end(), l.name) == r.end()) r.push_back(l.name);
    std::sort(r.begin(), r.end());
    return r;
}
