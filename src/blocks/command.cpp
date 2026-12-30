// Командная строка: сочетание клавиш (cmdKey в litt.ini), строка, Enter. Пары, лабы, заметки, счёт, таймер,
// сайты и программы без мышки. Остров раскрывается только с ней, вкладок не видно. Опечатки и не та раскладка прощаются.
// Правила сайтов - как в новой вкладке (terminal-newtab/intent.js).
#include "../schedule.h"
#include <climits>
#include <shlobj.h>
#include <cmath>
#include <ctime>

std::vector<std::pair<std::wstring, std::string>> labsList(Host& h);       // labs.cpp
bool labsSet(Host& h, const std::wstring& name, size_t k, char st);
bool notesAdd(Host& h, const std::wstring& text);                          // notes.cpp
int labsLeft(Schedule& s);

namespace {
using std::wstring;
using Words = std::vector<wstring>;
wstring lower(wstring s) { CharLowerW(s.data()); return s; }

// ---------- слова ----------
wstring norm(wstring t) {
    t = lower(t);
    for (auto& c : t) if (c == L'ё') c = L'е';
    while (!t.empty() && (t.back() == L' ' || t.back() == L'!' || t.back() == L'.' || t.back() == L',')) t.pop_back();
    while (!t.empty() && t.front() == L' ') t.erase(0, 1);
    return t;
}
Words split(const wstring& s) {
    Words v;
    wstring w;
    for (wchar_t c : s + L" ") {
        if (c == L' ' || c == L'\t') { if (!w.empty()) v.push_back(w); w.clear(); }
        else w += c;
    }
    return v;
}
wstring join(const Words& v, size_t from, size_t to = SIZE_MAX) {
    wstring s;
    for (size_t i = from; i < std::min(to, v.size()); ++i) s += (s.empty() ? L"" : L" ") + v[i];
    return s;
}
bool starts(const wstring& s, const wstring& p) { return s.rfind(p, 0) == 0; }
bool isNum(const wstring& s) { return !s.empty() && s.size() <= 3 && std::all_of(s.begin(), s.end(), iswdigit); }

int typo(const wstring& a, const wstring& b) {      // расстояние с перестановкой соседних букв
    std::vector<std::vector<int>> d(a.size() + 1, std::vector<int>(b.size() + 1));
    for (size_t i = 0; i <= a.size(); ++i) d[i][0] = (int)i;
    for (size_t j = 0; j <= b.size(); ++j) d[0][j] = (int)j;
    for (size_t i = 1; i <= a.size(); ++i)
        for (size_t j = 1; j <= b.size(); ++j) {
            d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (a[i - 1] != b[j - 1])});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
        }
    return d[a.size()][b.size()];
}
// Набрано не в той раскладке: «пшерги» -> «github», «ещвщ» -> «todo».
const wstring kEn = L"`qwertyuiop[]asdfghjkl;'zxcvbnm,.", kRu = L"ёйцукенгшщзхъфывапролджэячсмитьбю";
wstring swapLayout(const wstring& t) {
    wstring s = lower(t);
    for (auto& c : s) {
        if (const size_t i = kEn.find(c); i != wstring::npos) c = kRu[i];
        else if (const size_t k = kRu.find(c); k != wstring::npos) c = kEn[k];
    }
    return s;
}
// Слово-команда с опечаткой: «таймре», «пвры» не пройдут, «пары» с одной ошибкой при длине от 5.
bool sayWord(const wstring& w, std::initializer_list<const wchar_t*> list) {
    for (auto* n : list) if (w == n) return true;
    for (auto* n : list) { const wstring s = n; if (s.size() >= 5 && typo(w, s) <= 1) return true; }
    return false;
}

// ---------- сайты ----------
struct Site { const wchar_t *name, *url, *q, *alias; };
const Site kSites[] = {
    {L"ютуб", L"https://www.youtube.com/", L"https://www.youtube.com/results?search_query=%s", L"youtube yt ютьюб"},
    {L"гитхаб", L"https://github.com/", L"https://github.com/search?q=%s", L"github гх gh"},
    {L"кинопоиск", L"https://www.kinopoisk.ru/", L"https://www.kinopoisk.ru/index.php?kp_query=%s", L"kinopoisk кп"},
    {L"озон", L"https://www.ozon.ru/", L"https://www.ozon.ru/search/?text=%s", L"ozon"},
    {L"вб", L"https://www.wildberries.ru/", L"https://www.wildberries.ru/catalog/0/search.aspx?search=%s", L"wb wildberries вайлдберриз валдберис"},
    {L"вк", L"https://vk.com/", L"https://vk.com/search?c%5Bq%5D=%s", L"vk вконтакте контакт"},
    {L"пинтерест", L"https://www.pinterest.com/", L"https://www.pinterest.com/search/pins/?q=%s", L"pinterest"},
    {L"хабр", L"https://habr.com/ru/", L"https://habr.com/ru/search/?q=%s", L"habr"},
    {L"вики", L"https://ru.wikipedia.org/", L"https://ru.wikipedia.org/w/index.php?search=%s", L"википедия wiki wikipedia"},
    {L"гугл", L"https://www.google.com/", L"https://www.google.com/search?q=%s", L"google"},
    {L"яндекс", L"https://ya.ru/", L"https://ya.ru/search/?text=%s", L"yandex"},
    {L"переводчик", L"https://translate.yandex.ru/", L"https://translate.yandex.ru/?text=%s", L"translate"},
    {L"карты", L"https://yandex.ru/maps/", L"https://yandex.ru/maps/?text=%s", L"maps"},
    {L"2гис", L"https://2gis.ru/irkutsk", L"https://2gis.ru/irkutsk/search/%s", L"2gis"},
    {L"музыка", L"https://music.yandex.ru/", L"https://music.yandex.ru/search?text=%s", L"ям"},
    {L"рутуб", L"https://rutube.ru/", L"https://rutube.ru/search/?query=%s", L"rutube"},
    {L"твич", L"https://www.twitch.tv/", L"https://www.twitch.tv/search?term=%s", L"twitch"},
    {L"стим", L"https://store.steampowered.com/", L"https://store.steampowered.com/search/?term=%s", L"steam"},
    {L"авито", L"https://www.avito.ru/irkutsk", L"https://www.avito.ru/irkutsk?q=%s", L"avito"},
    {L"реддит", L"https://www.reddit.com/", L"https://www.reddit.com/search/?q=%s", L"reddit"},
    {L"stackoverflow", L"https://stackoverflow.com/", L"https://stackoverflow.com/search?q=%s", L"стековерфлоу"},
    {L"почта", L"https://e.mail.ru/", L"", L"mail мейл"},
    {L"гмейл", L"https://mail.google.com/", L"https://mail.google.com/mail/u/0/#search/%s", L"gmail"},
    {L"диск", L"https://drive.google.com/", L"", L"drive гугл-диск"},
    {L"яндекс-диск", L"https://disk.yandex.ru/", L"", L"ядиск"},
    {L"телеграм", L"https://web.telegram.org/", L"", L"telegram тг tg"},
    {L"дискорд", L"https://discord.com/app", L"", L"discord дс"},
    {L"claude", L"https://claude.ai/", L"", L"клод"},
};
Words namesOf(const Site& s) { Words v = split(s.alias); v.insert(v.begin(), s.name); return v; }
const wchar_t* kEndings[] = {L"е", L"а", L"у", L"ом", L"ой", L"ов", L"ы", L"и", L"ах", L"ам", L"ю", L"ей", L"ке"};
// Слово с падежным окончанием тоже подходит: «на ютубе», «в вк», «на озоне».
const Site* siteFor(const wstring& w, bool fuzzy) {
    for (auto& s : kSites) for (auto& n : namesOf(s)) if (n == w) return &s;
    if (w.size() < 3) return nullptr;
    for (auto& s : kSites)
        for (auto& n : namesOf(s))
            if (n.size() >= 3 && starts(w, n)) for (auto* e : kEndings) if (w.substr(n.size()) == e) return &s;
    if (!fuzzy) return nullptr;
    for (auto& s : kSites) for (auto& n : namesOf(s)) if (n.size() >= 5 && typo(w, n) <= (n.size() >= 8 ? 2 : 1)) return &s;
    for (auto& s : kSites) for (auto& n : namesOf(s)) if (n.size() == 4 && w.size() == 4 && w[0] == n[0] && typo(w, n) <= 1) return &s;   // «ютбу»
    return nullptr;
}
wstring hostOf(const wstring& url) {
    size_t a = url.find(L"://");
    a = a == wstring::npos ? 0 : a + 3;
    wstring h = url.substr(a, url.find_first_of(L"/?#:", a) - a);
    return starts(h, L"www.") ? h.substr(4) : h;
}
wstring encode(const wstring& s) {
    static const char* hex = "0123456789ABCDEF";
    wstring out;
    for (unsigned char c : narrow(s)) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (wchar_t)c;
        else if (c == ' ') out += L"+";
        else { out += L'%'; out += (wchar_t)hex[c >> 4]; out += (wchar_t)hex[c & 15]; }
    }
    return out;
}
bool looksUrl(const wstring& s) {
    if (s.find(L' ') != wstring::npos || s.empty()) return false;
    if (starts(s, L"http://") || starts(s, L"https://")) return true;
    const wstring h = s.substr(0, s.find_first_of(L"/?#:"));
    const size_t dot = h.rfind(L'.');
    if (dot == wstring::npos || dot == 0 || h.size() - dot - 1 < 2) return false;
    for (auto* ext : {L".js", L".py", L".md", L".txt", L".css", L".html", L".json", L".exe", L".cpp", L".cs", L".ts"})
        if (h.size() >= wcslen(ext) && h.compare(h.size() - wcslen(ext), wcslen(ext), ext) == 0) return false;
    for (size_t i = dot + 1; i < h.size(); ++i) if (!iswalpha(h[i])) return false;
    return true;
}

// ---------- счёт ----------
struct Calc {
    const wstring& s;
    size_t p = 0;
    bool bad = false, zero = false;
    void ws() { while (p < s.size() && s[p] == L' ') ++p; }
    bool eat(wchar_t c) { ws(); if (p < s.size() && s[p] == c) { ++p; return true; } return false; }
    double expr() {
        double v = term();
        for (;;) { if (eat(L'+')) v += term(); else if (eat(L'-')) v -= term(); else return v; }
    }
    double term() {
        double v = power();
        for (;;) {
            if (eat(L'*')) v *= power();
            else if (eat(L'/')) { const double d = power(); if (d == 0) zero = true; else v /= d; }
            else return v;
        }
    }
    double power() { const double b = unary(); return eat(L'^') ? std::pow(b, power()) : b; }
    double unary() { if (eat(L'-')) return -unary(); if (eat(L'+')) return unary(); return primary(); }
    double primary() {
        if (eat(L'(')) { const double v = expr(); if (!eat(L')')) bad = true; return v; }
        ws();
        wstring n;
        while (p < s.size() && (iswdigit(s[p]) || s[p] == L'.')) n += s[p++];
        if (n.empty() || n == L".") { bad = true; return 0; }
        double v = _wtof(n.c_str());
        if (eat(L'%')) v /= 100;
        return v;
    }
};
// Похоже на пример: только цифры и знаки, есть хотя бы одна цифра и знак действия.
bool calcLike(const wstring& t) {
    bool digit = false, op = false;
    for (wchar_t c : t) {
        if (iswdigit(c)) digit = true;
        else if (wcschr(L"+-*/^×÷:хx", c)) op = true;
        else if (!wcschr(L" .,()%", c)) return false;
    }
    return digit && op;
}
wstring calcPrep(wstring t) {
    for (auto& c : t) {
        if (c == L',') c = L'.';
        else if (c == L'×' || c == L'х' || c == L'x') c = L'*';
        else if (c == L'÷' || c == L':') c = L'/';
    }
    return t;
}
wstring number(double v) {
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) return std::to_wstring((long long)std::llround(v));
    wchar_t b[64];
    if (std::fabs(v) >= 1) swprintf_s(b, L"%.2f", v); else swprintf_s(b, L"%.4g", v);
    wstring s = b;
    if (s.find(L'.') != wstring::npos && s.find(L'e') == wstring::npos) { while (s.back() == L'0') s.pop_back(); if (s.back() == L'.') s.pop_back(); }
    return s;
}

// ---------- день ----------
const wchar_t* kWeek[][2] = {{L"пн", L"пон"}, {L"вт", L"вто"}, {L"ср", L"сре"}, {L"чт", L"чет"}, {L"пт", L"пят"}, {L"сб", L"суб"}, {L"вс", L"вос"}};
const wchar_t* kMonths[] = {L"янв", L"фев", L"мар", L"апр", L"ма", L"июн", L"июл", L"авг", L"сен", L"окт", L"ноя", L"дек"};
int parseDay(wstring t, int now) {        // INT_MIN - не понял
    t = norm(t);
    for (auto* p : {L"на ", L"во ", L"в "}) if (starts(t, p)) t = t.substr(wcslen(p));
    if (t.empty() || t == L"сегодня") return now;
    if (t == L"завтра") return now + 1;
    if (t == L"послезавтра") return now + 2;
    if (t == L"вчера") return now - 1;
    int y, m, d;
    civil(now, y, m, d);
    int dd = 0, mm = 0;
    if (swscanf_s(t.c_str(), L"%d.%d", &dd, &mm) == 2 || swscanf_s(t.c_str(), L"%d/%d", &dd, &mm) == 2) {}
    else {
        wchar_t mon[32] = {};
        if (swscanf_s(t.c_str(), L"%d %31s", &dd, mon, (unsigned)_countof(mon)) == 2)
            for (int i = 0; i < 12; ++i) if (starts(mon, kMonths[i])) { mm = i + 1; break; }
    }
    if (dd >= 1 && dd <= 31 && mm >= 1 && mm <= 12) {
        int day = dayNumber(y, mm, dd);
        if (day < now - 183) day = dayNumber(y + 1, mm, dd);
        else if (day > now + 183) day = dayNumber(y - 1, mm, dd);
        int cy, cm, cd;
        civil(day, cy, cm, cd);
        return cm == mm && cd == dd ? day : INT_MIN;
    }
    int shift = 0;
    if (starts(t, L"след")) { shift = 7; t = t.find(L' ') == wstring::npos ? L"" : t.substr(t.find(L' ') + 1); }
    if (t.find(L' ') != wstring::npos) return INT_MIN;
    for (int i = 0; i < 7; ++i)
        if (starts(t, kWeek[i][0]) || starts(t, kWeek[i][1])) {
            int day = mondayOf(now) + i;
            if (day < now) day += 7;                // ближайший такой день, сегодня тоже считается
            return day + shift;
        }
    return INT_MIN;
}
wstring dayTitle(int day, int now) {
    static const wchar_t* wd[] = {L"понедельник", L"вторник", L"среда", L"четверг", L"пятница", L"суббота", L"воскресенье"};
    static const wchar_t* mo[] = {L"января", L"февраля", L"марта", L"апреля", L"мая", L"июня", L"июля", L"августа", L"сентября", L"октября", L"ноября", L"декабря"};
    int y, m, d;
    civil(day, y, m, d);
    const wstring rel = day == now ? L"сегодня, " : day == now + 1 ? L"завтра, " : L"";
    return rel + wd[day - mondayOf(day)] + L", " + std::to_wstring(d) + L" " + mo[m - 1];
}

// ---------- программы ----------
// Русское название по-латински и упрощённо, чтобы «фотошоп» совпал с «Photoshop», а «дискорд» с «Discord».
wstring simple(const wstring& s) {
    static const wchar_t* tr[] = {L"a", L"b", L"v", L"g", L"d", L"e", L"zh", L"z", L"i", L"i", L"k", L"l", L"m", L"n", L"o", L"p", L"r", L"s", L"t", L"u", L"f", L"h", L"c", L"ch", L"sh", L"sh", L"", L"i", L"", L"e", L"u", L"ya"};
    wstring a;
    for (wchar_t c : lower(s)) {
        if (c >= L'а' && c <= L'я') a += tr[c - L'а'];
        else if (c == L'ё') a += L"e";
        else if (iswalnum(c)) a += c;
    }
    wstring b;
    for (size_t i = 0; i < a.size(); ++i) {
        const wchar_t c = a[i], n = i + 1 < a.size() ? a[i + 1] : 0;
        if (c == L'p' && n == L'h') { b += L'f'; ++i; }
        else if (c == L'c' && n == L'k') { b += L'k'; ++i; }
        else if ((c == L'e' && (n == L'e' || n == L'a'))) { b += L'i'; ++i; }
        else if (c == L'o' && n == L'o') { b += L'u'; ++i; }
        else if (c == L'c' || c == L'q') b += L'k';
        else if (c == L'w') b += L'v';
        else if (c == L'y' || c == L'j') b += L'i';
        else if (c == L'x') b += L"ks";
        else if (!b.empty() && b.back() == c) {}
        else b += c;
    }
    return b;
}
struct App { wstring path, name; Words keys; };
const std::pair<const wchar_t*, const wchar_t*> kAppAlias[] = {
    {L"тг", L"telegram"}, {L"телега", L"telegram"}, {L"хром", L"chrome"}, {L"ворд", L"word"}, {L"эксель", L"excel"},
    {L"вскод", L"visual studio code"}, {L"vscode", L"visual studio code"}, {L"ям", L"яндекс музыка"}, {L"фш", L"photoshop"},
    {L"пауэрпоинт", L"powerpoint"}, {L"павер", L"powerpoint"}, {L"обс", L"obs studio"}, {L"блокнот", L"notepad"},
    {L"клод", L"claude"}, {L"клауд", L"claude"},
};
}  // namespace

class CommandBlock : public Block {
public:
    explicit CommandBlock(Host& h) : Block(h), sched_(Schedule::get(h)) {
        sched_->listen(this, [this] { planned_ = L"\x1"; if (active_) host.relayout(); });   // неделя загрузилась
    }
    ~CommandBlock() override { stop(); sched_->unlisten(this); }
    const wchar_t* page() override { return L""; }
    bool alone() override { return active_; }
    bool busy() override { return false; }
    void closed() override { active_ = false; }
    void pageClosed() override { active_ = false; }

    // Сочетание живёт, только пока остров не спит: над игрой клавиши остаются игре.
    void start() override {
        finishIfDue();
        if (wnd_) return;
        static const ATOM cls = [] {
            WNDCLASSW c{};
            c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = LITT_NAME(L"LittCommand");
            return RegisterClassW(&c);
        }();
        wnd_ = CreateWindowExW(0, MAKEINTATOM(cls), L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!wnd_) return;
        SetWindowLongPtrW(wnd_, GWLP_USERDATA, (LONG_PTR)this);
        bind();
    }
    void stop() override {
        if (!wnd_) return;
        UnregisterHotKey(wnd_, 1);
        DestroyWindow(wnd_);
        wnd_ = nullptr;
    }

    // Строка в общем меню: какое сочетание. Занятое помечено, чтобы было видно, почему не работает.
    void menuRows(std::vector<Menu::Row>& rows) override {
        Menu::Row r{L"Командная строка"};
        r.glyph = glyph::prompt;
        for (auto* k : {L"Alt+Space", L"Ctrl+Alt+Space", L"Win+Alt+Space", L"Alt+`", L"Win+Alt+K"})
            r.picks.push_back({k, host.cfg().cmdKey == k, [this, k] { rebind(k); }});
        r.picks.push_back({L"Выключить", host.cfg().cmdKey.empty(), [this] { rebind(L""); }});
        r.side = host.cfg().cmdKey.empty() ? L"выкл" : keyOk_ ? host.cfg().cmdKey : L"занята";
        rows.push_back(r);
    }

    // ---- свёрнутый вид: идущий таймер ----
    bool pinnedChip() override { return end_ || rang_; }
    float chipWidth(Side s) override { return s == Side::Right && (end_ || rang_) ? 62.f : 0.f; }
    void drawChip(Side, Rect r, float a) override {
        auto& g = host.gfx();
        const long long left = end_ ? std::max(0LL, end_ - nowMs()) : 0;
        const float cy = (r.top + r.bottom) / 2;
        const float part = end_ && total_ ? (float)left / total_ : 0.f;
        g.ring(r.left + 8, cy, 5.5f, 0, 1, fade(theme::over(.15f), a), 1.6f);
        if (part > 0) g.ring(r.left + 8, cy, 5.5f, 1 - part, 1, fade(theme::accent, a), 1.6f);
        const bool blink = rang_ && (GetTickCount64() / 500) % 2;
        g.text(end_ ? clock(left) : L"время", {r.left + 18, r.top, r.right, r.bottom}, 12, fade(rang_ ? theme::accent : theme::text, a * (blink ? .35f : 1.f)), Align::Left, theme::mono);
    }
    UINT tick(bool) override {
        if (rang_) return 500;
        if (!end_) return 0;
        const long long left = end_ - nowMs();
        return left <= 0 ? 1 : (UINT)(left % 1000 + 5);
    }
    void onTick() override {
        finishIfDue();
        if (rang_ && GetTickCount64() > rangUntil_) { rang_ = false; host.relayout(); return; }
        host.animate();
    }

    // ---- раскрытый вид: строка, подсказка, что под ней ----
    float panelHeight() override {
        if (!active_) return 0;
        update();
        return kField + 8 + kHint + (plan_.rows.empty() ? 0.f : 4 + plan_.rows.size() * kRow);
    }
    void layout(Rect r) override {
        zones.resize(1);
        zones[0].r = rectWH(r.left - 4, r.top, width(r) + 8, kField);
        zones[0].on = true;
        zones[0].click = [this] { type(); };
    }
    void drawPanel(Rect r, float a) override {
        auto& g = host.gfx();
        update();
        const Rect f{r.left - 4, r.top, r.right + 4, r.top + kField};
        g.fill(f, 10, fade(theme::over(.1f), a));
        g.icon(Icon::Right, f.left + 15, (f.top + f.bottom) / 2, 14, fade(theme::accent, a));
        const Rect t{f.left + 28, f.top, f.right - 12, f.bottom};
        if (host.typing(this)) host.drawInput(t, 14, a);
        if (host.typed(this).empty()) g.text(host.cfg().cmdKey, t, 10.5f, fade(theme::faint, a), Align::Right, theme::mono);
        const float y = f.bottom + 8;
        const Rect h{r.left, y, r.right, y + kHint};
        const ColorF hc = !plan_.ok ? theme::warn : plan_.act == Act::None ? theme::dim : theme::text;
        float x = h.left;
        if (!plan_.fixed.empty()) {
            const wstring s = plan_.fixed + L" · ";
            g.text(s, h, 11, fade(theme::accent, a * .9f), Align::Left, theme::mono);
            x += g.textWidth(s, 11, theme::mono);
        }
        g.text(plan_.hint, {x, h.top, h.right - (plan_.side.empty() ? 0 : g.textWidth(plan_.side, 11, theme::mono) + 10), h.bottom}, 12, fade(hc, a * (plan_.act == Act::None && plan_.ok ? .9f : 1.f)));
        if (!plan_.side.empty()) g.text(plan_.side, h, 11, fade(theme::accent, a), Align::Right, theme::mono);
        float ry = h.bottom + 4;
        for (auto& row : plan_.rows) {
            const Rect rr{r.left, ry, r.right, ry + kRow};
            float rw = row.right.empty() ? 0.f : g.textWidth(row.right, 11, theme::mono) + 12;
            if (!row.cells.empty()) {          // клетки как во вкладке лаб, только мельче
                const float c = row.cells.size() > 16 ? 6.f : 9.f, gap = c * .4f, w = row.cells.size() * (c + gap) - gap, x0 = rr.right - rw - w, cy = (rr.top + rr.bottom) / 2;
                for (size_t k = 0; k < row.cells.size(); ++k) {
                    const Rect q = rectWH(x0 + k * (c + gap), cy - c / 2, c, c);
                    if (row.cells[k] == '2') g.fill(q, 2, fade(theme::accent, a * (row.dim ? .6f : 1.f)));
                    else if (row.cells[k] == '1') { g.fill(q, 2, fade(theme::accent, a * .22f)); g.stroke(inflate(q, -.5f), 1.5f, fade(theme::accent, a * .9f), 1); }
                    else g.stroke(inflate(q, -.5f), 1.5f, fade(theme::over(.3f), a), 1);
                }
                rw += w + 10;
            }
            const float lw = row.left.empty() ? 0.f : 50.f;
            if (lw) g.text(row.left, {rr.left, rr.top, rr.left + lw, rr.bottom}, 11.5f, fade(row.dim ? theme::faint : theme::dim, a), Align::Left, theme::mono);
            g.text(row.text, {rr.left + lw, rr.top, rr.right - rw, rr.bottom}, 12.5f, fade(theme::text, a * (row.dim ? .45f : 1.f)));
            if (rw) g.text(row.right, rr, 11, fade(row.mark ? theme::accent : theme::dim, a), Align::Right, theme::mono);
            ry += kRow;
        }
    }

private:
    enum class Act { None, Open, Pairs, Lab, Note, Copy, Timer, TimerStop, Run };
    struct Row { wstring left, text, right; bool dim = false, mark = false; std::string cells; };   // cells - клетки лаб справа
    struct Plan {
        Act act = Act::None;
        bool ok = true;                 // false - Enter ничего не делает, строка остаётся
        wstring hint, fixed, side;      // что будет по Enter; поправка опечатки или раскладки; справа
        wstring url, text, subject;     // адрес или путь; текст заметки или число; предмет
        size_t lab = 0; char st = 0;
        long long ms = 0;
        std::vector<Row> rows;
    };
    static constexpr float kField = 38, kHint = 22, kRow = 24;
    static constexpr size_t kMaxRows = 7;
    std::shared_ptr<Schedule> sched_;
    HWND wnd_{};
    bool active_ = false, keyOk_ = false, told_ = false;
    Plan plan_;
    wstring raw_;                       // строка как набрана, для текста заметки
    wstring planned_ = L"\x1";          // для какого текста посчитан plan_
    long long end_ = 0, total_ = 0;      // таймер: конец по настенным часам (переживает сон компьютера)
    bool rang_ = false;
    ULONGLONG rangUntil_ = 0;
    std::vector<App> apps_;
    bool listing_ = false;

    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_HOTKEY) if (auto* me = (CommandBlock*)GetWindowLongPtrW(h, GWLP_USERDATA)) { me->pressed(); return 0; }
        return DefWindowProcW(h, m, w, l);
    }
    static long long nowMs() { FILETIME f; GetSystemTimeAsFileTime(&f); return (((long long)f.dwHighDateTime << 32) | f.dwLowDateTime) / 10000; }
    static wstring clock(long long ms) {
        const long long s = (ms + 999) / 1000;
        wchar_t b[24];
        if (s >= 3600) swprintf_s(b, L"%lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60);
        else swprintf_s(b, L"%lld:%02lld", s / 60, s % 60);
        return b;
    }

    void bind() {
        UnregisterHotKey(wnd_, 1);
        keyOk_ = false;
        const wstring k = host.cfg().cmdKey;
        if (k.empty()) return;
        UINT mods = 0, key = 0;
        keyOk_ = parseHotKey(k, mods, key) && RegisterHotKey(wnd_, 1, mods | MOD_NOREPEAT, key);
        if (!keyOk_ && !told_) {         // не молчим: занятая клавиша видна сразу и в меню
            told_ = true;
            host.post([this, k] { busyToast(k); });
        }
    }
    void rebind(const wstring& k) {
        host.cfg().cmdKey = k;
        host.cfg().save();
        told_ = true;
        if (wnd_) bind();
        if (!k.empty() && wnd_ && !keyOk_) busyToast(k);
    }
    void busyToast(const wstring& k) {
        const wstring s = k + L" занята другой программой: выбери другую в меню";
        host.toast(host.gfx().textWidth(s, 12) + 36, 9000, [this, s](Rect r, float a) {
            host.gfx().text(s, {r.left + 18, r.top, r.right - 12, r.bottom}, 12, fade(theme::warn, a));
        });
    }

    void pressed() {
        if (active_ && host.isOpen()) { host.close(); return; }     // второе нажатие прячет, набранное остаётся
        active_ = true;
        if (!listing_ && apps_.empty()) listApps();
        host.show(this);
        type();
        host.relayout();
    }
    void type() {
        host.input(this, L"что сделать?", [this](const wstring& s) { return run(s); });
    }

    // ---------- разбор ----------
    void update() {
        const wstring t = host.typed(this);
        if (t == planned_) return;
        planned_ = t;
        plan_ = parse(t);
    }
    Plan parse(const wstring& raw) {
        raw_ = raw;
        const wstring line = norm(raw);
        if (line.empty()) return idle();
        if (Plan p = direct(line); p.act != Act::None || !p.ok) return p;
        // Не та раскладка: сначала только первое слово («ещвщ купить кабель»), потом вся строка.
        if (const Words w = split(line); w.size() > 1) {
            const wstring first = norm(swapLayout(w[0]));
            Plan p = direct(first + L" " + join(w, 1));
            if (p.act != Act::None && p.act != Act::Run && p.act != Act::Open) { p.fixed = first; return p; }
        }
        const wstring sw = norm(swapLayout(line));
        if (sw != line) {
            Plan p = direct(sw);
            if (p.act != Act::None && p.act != Act::Run) { p.fixed = sw; return p; }
        }
        if (Plan p = program(line, raw); p.act == Act::Run) return p;
        Plan p;
        p.act = Act::Open;
        p.url = L"https://www.google.com/search?q=" + encode(norm(raw));
        p.hint = L"поиск в интернете: " + norm(raw);
        return p;
    }
    Plan idle() {
        Plan p;
        if (end_) {
            p.hint = L"таймер идёт · «таймер стоп» остановит";
            p.side = clock(end_ - nowMs());
        } else p.hint = L"пары пт · бд 3 сдана · 1920/1.15 · todo … · таймер 25";
        return p;
    }
    Plan direct(const wstring& line) {
        const Words w = split(line);
        if (w.empty()) return {};
        if (calcLike(line)) return calc(line);
        const wstring& c = w[0];
        if (sayWord(c, {L"пары", L"пара", L"расписание", L"что"})) {
            size_t i = 1;
            if (i + 1 < w.size() && w[i] == L"у" && w[i + 1] == L"меня") i += 2;
            const wstring arg = join(w, i);
            if (c == L"что" && arg.empty()) return {};
            const int d = parseDay(arg, today());
            if (d == INT_MIN) { if (c == L"что") return {}; Plan p; p.ok = false; p.hint = L"не понял день: " + arg + L" (пт, завтра, 30.12)"; return p; }
            return pairs(d);
        }
        if (sayWord(c, {L"todo", L"туду", L"заметка", L"запиши", L"зам", L"note"})) {
            Plan p;
            p.text = join(split(raw_), 1);      // как набрано, с большими буквами
            if (p.text.empty()) { p.ok = false; p.hint = L"что записать? todo купить кабель"; return p; }
            p.act = Act::Note;
            p.hint = L"в заметки: " + p.text;
            return p;
        }
        if (sayWord(c, {L"таймер", L"timer", L"тм"})) return timer(w);
        if (sayWord(c, {L"лабы", L"лаба", L"лабу", L"лаб", L"labs"})) return labs(Words(w.begin() + 1, w.end()), true);
        if (Plan p = labs(w, false); p.act != Act::None || !p.ok) return p;
        return site(line, w);
    }

    Plan calc(const wstring& line) {
        Plan p;
        const wstring e = calcPrep(line);
        Calc c{e};
        const double v = c.expr();
        c.ws();
        if (c.bad || c.p < e.size() || !std::isfinite(v)) { p.ok = false; p.hint = L"допиши пример"; return p; }
        if (c.zero) { p.ok = false; p.hint = L"на ноль делить нельзя"; return p; }
        p.act = Act::Copy;
        p.text = number(v);
        p.hint = L"Enter скопирует";
        p.side = L"= " + p.text;
        return p;
    }

    Plan pairs(int d) {
        Plan p;
        p.act = Act::Pairs;
        const int now = today();
        p.hint = dayTitle(d, now);
        p.side = L"Enter закроет";
        if (!sched_->ready()) { p.hint = L"группа не выбрана: вкладка «учёба»"; p.ok = false; return p; }
        sched_->want(d);
        const auto st = sched_->state(d);
        const auto list = sched_->day(d);
        if (list.empty()) {
            p.rows.push_back({L"", st == Schedule::State::Ready ? L"Пар нет, отдыхай" : st == Schedule::State::Failed ? L"Сайт вуза не ответил" : st == Schedule::State::Unknown ? L"Сайт этот день пока не показывает" : L"Загружаю…", L"", true});
            return p;
        }
        for (auto& l : list) {
            if (p.rows.size() == kMaxRows) break;
            wchar_t b[8];
            swprintf_s(b, L"%d:%02d", l.start / 60, l.start % 60);
            const bool off = l.gone || sched_->passed(l, d);
            wstring kind = l.lab() ? L"лаб" : l.type.find(L"екци") != wstring::npos ? L"лек" : l.exam() ? L"экз" : L"пр";
            p.rows.push_back({b, l.name, (sched_->passed(l, d) ? L"автомат · " : L"") + kind + (l.room.empty() ? L"" : L" · " + l.room), off, sched_->passed(l, d)});
        }
        return p;
    }

    Plan timer(const Words& w) {
        Plan p;
        const wstring rest = join(w, 1);
        if (rest.empty()) {
            if (!end_) { p.ok = false; p.hint = L"на сколько? таймер 25 (минуты), 90с, 1ч, 1:30"; return p; }
            p.hint = L"таймер идёт · «таймер стоп» остановит";
            p.side = clock(end_ - nowMs());
            return p;
        }
        if (sayWord(w[1], {L"стоп", L"отмена", L"stop", L"сброс", L"выкл"})) {
            if (!end_) { p.ok = false; p.hint = L"таймер и так не идёт"; return p; }
            p.act = Act::TimerStop; p.hint = L"остановить таймер"; p.side = clock(end_ - nowMs());
            return p;
        }
        long long ms = 0;
        int mm = 0, ss = 0;
        if (swscanf_s(rest.c_str(), L"%d:%d", &mm, &ss) == 2 && rest.find(L':') != wstring::npos) ms = (mm * 60LL + ss) * 1000;
        else {
            wstring num, unit;
            auto flush = [&] {
                if (num.empty()) return true;
                const double v = _wtof(num.c_str());
                if (unit.empty() || starts(unit, L"м") || starts(unit, L"m")) ms += (long long)(v * 60000);
                else if (starts(unit, L"с") || starts(unit, L"s")) ms += (long long)(v * 1000);
                else if (starts(unit, L"ч") || starts(unit, L"h")) ms += (long long)(v * 3600000);
                else return false;
                num.clear(); unit.clear();
                return true;
            };
            for (wchar_t ch : rest + L" ") {
                if (iswdigit(ch) || ch == L'.' || ch == L',') { if (!unit.empty() && !flush()) return badTimer(); num += ch == L',' ? L'.' : ch; }
                else if (ch == L' ') { if (!unit.empty() && !flush()) return badTimer(); }
                else { if (num.empty()) return badTimer(); unit += ch; }
            }
            if (!flush()) return badTimer();
        }
        if (ms <= 0) return badTimer();
        if (ms > 24 * 3600000LL) { p.ok = false; p.hint = L"не больше суток"; return p; }
        p.act = Act::Timer;
        p.ms = ms;
        p.hint = (end_ ? L"заменить таймер: " : L"таймер на ") + clock(ms);
        p.side = L"в свёрнутом виде";
        return p;
    }
    Plan badTimer() { Plan p; p.ok = false; p.hint = L"не понял время: таймер 25, 90с, 1ч 30м, 1:30"; return p; }

    // ---------- лабы ----------
    static wstring initials(const wstring& name) {
        wstring s, w;
        for (wchar_t c : norm(name) + L" ") {
            if (c == L' ' || c == L'-') { if (w.size() > 1) s += w[0]; w.clear(); }
            else w += c;
        }
        return s;
    }
    int score(const wstring& name, const wstring& q) const {
        const wstring n = norm(name);
        if (n == q) return 100;
        if (q == initials(name) || q == norm(shortName(name))) return 90;
        if (q.size() >= 3 && starts(n, q)) return 80;
        if (q.size() >= 3) for (auto& w : split(n)) if (starts(w, q)) return 70;
        if (q.size() >= 5) {
            const Words nw = split(n);
            if (!nw.empty() && typo(q, nw[0].substr(0, std::min(nw[0].size(), q.size() + 1))) <= 1) return 50;
            if (typo(q, n.substr(0, std::min(n.size(), q.size()))) <= (q.size() >= 8 ? 2 : 1)) return 50;
        }
        return 0;
    }
    std::vector<wstring> subjects(const wstring& q, const std::vector<std::pair<wstring, std::string>>& all) const {
        int best = 0;
        std::vector<wstring> v;
        for (auto& [n, st] : all) {
            const int s = std::max(score(n, q), q.size() >= 2 ? score(n, swapLayout(q)) : 0);
            if (!s || s < best) continue;
            if (s > best) { best = s; v.clear(); }
            v.push_back(n);
        }
        return v;
    }
    static char state(const wstring& s, bool& known) {
        known = true;
        if (s.empty()) { known = false; return 0; }
        const bool no = starts(s, L"не ") || s == L"0" || s == L"-" || starts(s, L"сброс") || s == L"нет" || starts(s, L"убери");
        if (no) return '0';
        if (starts(s, L"сдан") || starts(s, L"сдал") || starts(s, L"сдать") || starts(s, L"сдала") || s == L"+" || s == L"2" || starts(s, L"зачт") || s == L"сд") return '2';
        if (starts(s, L"сдел") || starts(s, L"готов") || s == L"1") return '1';
        known = false;
        return 1;
    }
    static wstring stateName(char c) { return c == '2' ? L"сдана" : c == '1' ? L"сделана" : L"не сделана"; }
    Plan labs(const Words& w, bool asked) {
        Plan p;
        size_t num = SIZE_MAX;
        for (size_t i = 0; i < w.size(); ++i) if (isNum(w[i])) { num = i; break; }
        Words subj;
        for (size_t i = 0; i < std::min(num, w.size()); ++i)
            if (!sayWord(w[i], {L"лаба", L"лабу", L"лабы", L"лаб", L"по"})) subj.push_back(w[i]);
        const wstring q = join(subj, 0);
        const auto all = labsList(host);
        if (num == SIZE_MAX) {
            if (!asked) return {};
            return labsSummary(q, all);
        }
        if (q.empty()) { if (!asked) return {}; p.ok = false; p.hint = L"какой предмет? бд 3 сдана"; return p; }
        const auto found = subjects(q, all);
        if (found.empty()) { if (!asked) return {}; p.ok = false; p.hint = L"в лабах нет предмета «" + q + L"»"; return p; }
        if (found.size() > 1) {                // неоднозначно - ничего не меняем, показываем варианты
            p.ok = false;
            p.hint = L"подходит несколько, уточни:";
            for (auto& n : found) if (p.rows.size() < kMaxRows) p.rows.push_back({L"", n, initials(n)});
            return p;
        }
        p.subject = found[0];
        const std::string st = std::find_if(all.begin(), all.end(), [&](auto& x) { return x.first == p.subject; })->second;
        const int k = _wtoi(w[num].c_str());
        if (sched_->passed(p.subject, today())) { p.ok = false; p.hint = p.subject + L": автомат, лабы не нужны"; return p; }
        if (st.empty()) { p.ok = false; p.hint = p.subject + L": не указано, сколько лаб (правый клик в лабах)"; return p; }
        if (k < 1 || k > (int)st.size()) { p.ok = false; p.hint = p.subject + L": лаб всего " + std::to_wstring(st.size()); return p; }
        bool known = false;
        const wstring s = join(w, num + 1);
        char to = state(s, known);
        if (!s.empty() && !known) { p.ok = false; p.hint = L"не понял «" + s + L"»: сделана, сдана или не сделана"; return p; }
        const char was = st[k - 1];
        if (!known) to = was == '2' ? '0' : (char)(was + 1);       // без слова - как клик по клетке
        p.act = Act::Lab;
        p.lab = (size_t)k - 1;
        p.st = to;
        p.hint = p.subject + L", лаба " + std::to_wstring(k) + L": " + stateName(was) + L" → " + stateName(to);
        p.rows.push_back(cells(p.subject, st, p.lab, to));
        return p;
    }
    Row cells(const wstring& name, std::string st, size_t k, char to) const {
        if (k < st.size()) st[k] = to;
        const int left = (int)std::count_if(st.begin(), st.end(), [](char x) { return x != '2'; });
        Row r{L"", name, left ? L"осталось " + std::to_wstring(left) : L"всё сдано", false, !left};
        r.cells = st;
        return r;
    }
    Plan labsSummary(const wstring& q, const std::vector<std::pair<wstring, std::string>>& all) {
        Plan p;
        p.act = Act::Pairs;          // только показать
        const int left = labsLeft(*sched_);
        p.hint = all.empty() ? L"лаб пока нет: вкладка «учёба» → лабы" : left > 0 ? L"осталось сдать: " + std::to_wstring(left) : L"всё сдано";
        p.side = L"бд 3 сдана";
        const auto only = q.empty() ? std::vector<wstring>{} : subjects(q, all);
        for (auto& [n, st] : all) {
            if (p.rows.size() == kMaxRows) break;
            if (!q.empty() && std::find(only.begin(), only.end(), n) == only.end()) continue;
            if (sched_->passed(n, today())) { p.rows.push_back({L"", n, L"автомат", true, true}); continue; }
            Row r = cells(n, st, SIZE_MAX, 0);
            r.dim = r.mark;
            p.rows.push_back(r);
        }
        return p;
    }

    // ---------- сайты и программы ----------
    Plan openSite(const Site* s, const wstring& q) {
        Plan p;
        p.act = Act::Open;
        if (q.empty()) { p.url = s->url; p.hint = L"открыть " + wstring(s->name); p.side = hostOf(s->url); return p; }
        if (*s->q) { p.url = s->q; p.url.replace(p.url.find(L"%s"), 2, encode(q)); }
        else p.url = L"https://www.google.com/search?q=" + encode(q + L" site:" + hostOf(s->url));
        p.hint = wstring(s->name) + L": " + q;
        p.side = L"поиск";
        return p;
    }
    Plan site(const wstring& line, const Words& w) {
        static const wchar_t* open[] = {L"открой", L"открыть", L"откр", L"зайди", L"зайти", L"перейди", L"перейти", L"запусти", L"покажи", L"го", L"open", L"go"};
        static const wchar_t* find[] = {L"найди", L"найти", L"поищи", L"ищи", L"поиск", L"загугли", L"search", L"find"};
        auto in = [](const wstring& x, auto& list) { return std::any_of(std::begin(list), std::end(list), [&](auto* s) { return x == s; }); };
        size_t i = 0;
        if (in(w[0], open)) {
            i = 1;
            if (i < w.size() && (w[i] == L"на" || w[i] == L"в" || w[i] == L"во" || w[i] == L"to")) ++i;
            if (i >= w.size()) return {};
            if (i == 1 && w.size() == 2)   // «открой клод»: установленная программа лучше сайта, «зайди на ...» - всегда сайт
                if (Plan p = program(w[1], w[1], true); p.act == Act::Run) return p;
            if (const Site* s = siteFor(w[i], true)) return openSite(s, join(w, i + 1));
            if (looksUrl(w[i]) && w.size() == i + 1) return url(w[i]);
            Plan p = program(join(w, i), join(w, i));
            return p.act == Act::Run ? p : Plan{};
        }
        if (in(w[0], find) && w.size() > 1) {
            if (w.size() >= 4 && (w[w.size() - 2] == L"на" || w[w.size() - 2] == L"в" || w[w.size() - 2] == L"во"))
                if (const Site* s = siteFor(w.back(), false)) return openSite(s, join(w, 1, w.size() - 2));
            if (const Site* s = siteFor(w[1], false); s && w.size() > 2 && *s->q) return openSite(s, join(w, 2));
            Plan p;
            p.act = Act::Open;
            p.url = L"https://www.google.com/search?q=" + encode(join(w, 1));
            p.hint = L"поиск в интернете: " + join(w, 1);
            return p;
        }
        if (w.size() == 1 && looksUrl(line)) return url(line);
        if (const Site* s = siteFor(w[0], w.size() > 1)) {      // с запросом после имени опечатка прощается
            if (w.size() == 1) {           // установленная программа с тем же именем лучше сайта: «телеграм», «стим»
                if (Plan p = program(line, line, true); p.act == Act::Run) return p;
                return openSite(s, L"");
            }
            if (*s->q) return openSite(s, join(w, 1));
        }
        return {};
    }
    Plan url(const wstring& u) {
        Plan p;
        p.act = Act::Open;
        p.url = starts(u, L"http") ? u : L"https://" + u;
        p.hint = L"открыть " + hostOf(p.url);
        return p;
    }
    // Программы из «Пуска», в том числе из Магазина. Только уверенные совпадения: остальное уходит в поиск.
    Plan program(const wstring& line, const wstring& raw, bool exactOnly = false) {
        (void)raw;
        Plan p;
        if (apps_.empty()) return p;
        wstring q = line;
        for (auto& [a, b] : kAppAlias) if (q == a) q = b;
        const wstring s = simple(q);
        if (s.size() < 2) return p;
        int best = 0;
        const App* hit = nullptr;
        for (auto& a : apps_) {
            int sc = 0;
            const wstring whole = a.keys[0];
            if (whole == s) sc = 100;
            else for (size_t k = 1; k < a.keys.size(); ++k) if (a.keys[k] == s) sc = std::max(sc, 90);
            if (!exactOnly && !sc) {
                if (s.size() >= 4 && starts(whole, s)) sc = 70;
                else if (s.size() >= 4) for (size_t k = 1; k < a.keys.size(); ++k) if (starts(a.keys[k], s)) sc = std::max(sc, 60);
                if (!sc && s.size() >= 5) for (size_t k = 1; k < a.keys.size(); ++k) if (typo(a.keys[k], s) <= 1) sc = std::max(sc, 50);
            }
            if (sc > best || (sc == best && hit && a.name.size() < hit->name.size())) { if (sc) { best = sc; hit = &a; } }
        }
        if (!hit) return p;
        p.act = Act::Run;
        p.url = hit->path;
        p.hint = L"запустить " + hit->name;
        p.side = L"программа";
        return p;
    }
    void listApps() {
        listing_ = true;
        struct Ctx { CommandBlock* me; Host* h; };
        auto* c = new Ctx{this, &host};
        if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* p) {
            std::unique_ptr<Ctx> c((Ctx*)p);
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            std::vector<App> v;
            {
                ComPtr<IShellItem> dir;
                ComPtr<IEnumShellItems> en;
                if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DONT_VERIFY, nullptr, IID_PPV_ARGS(&dir))) &&
                    SUCCEEDED(dir->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&en)))) {
                    ComPtr<IShellItem> it;
                    while (en->Next(1, &it, nullptr) == S_OK) {
                        PWSTR name = nullptr, id = nullptr;
                        if (SUCCEEDED(it->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && SUCCEEDED(it->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &id))) {
                            const wstring low = lower(name), key = id;
                            if (low.rfind(L"удалить", 0) && low.rfind(L"uninstall", 0) && key.rfind(L"http", 0)) {
                                App a{L"shell:AppsFolder\\" + key, name, {simple(name)}};
                                for (auto& w : split(low)) if (w.size() >= 3) a.keys.push_back(simple(w));
                                v.push_back(std::move(a));
                            }
                        }
                        CoTaskMemFree(name); CoTaskMemFree(id);
                        it.Reset();
                    }
                }
            }
            CoUninitialize();
            auto* me = c->me;
            c->h->post([me, v = std::move(v)]() mutable { if (alive(me)) { me->apps_ = std::move(v); me->listing_ = false; me->planned_ = L"\x1"; if (me->active_) me->host.relayout(); } });
        }, c, nullptr)) { delete c; listing_ = false; }
    }
    static inline std::vector<CommandBlock*> all_;
    static bool alive(CommandBlock* b) { return std::find(all_.begin(), all_.end(), b) != all_.end(); }
    struct Reg { CommandBlock* b; Reg(CommandBlock* x) : b(x) { all_.push_back(b); } ~Reg() { std::erase(all_, b); } } reg_{this};

    // ---------- Enter ----------
    bool run(const wstring& raw) {
        planned_ = L"\x1";
        const wstring keep = raw;
        Plan p = parse(raw);
        if (!p.ok) { plan_ = p; planned_ = raw; host.relayout(); return false; }
        switch (p.act) {
        case Act::None: return false;
        case Act::Pairs: host.close(); return true;
        case Act::Open: case Act::Run:
            AllowSetForegroundWindow(ASFW_ANY);
            ShellExecuteW(nullptr, L"open", p.url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            host.leave();
            return true;
        case Act::Lab:
            if (!labsSet(host, p.subject, p.lab, p.st)) { plan_ = p; plan_.ok = false; plan_.hint = L"не получилось сохранить лабы"; planned_ = raw; return false; }
            host.close();
            done(p.subject + L" · лаба " + std::to_wstring(p.lab + 1) + L" " + stateName(p.st));
            return true;
        case Act::Note:
            if (!notesAdd(host, p.text)) { plan_ = p; plan_.ok = false; plan_.hint = L"не получилось сохранить заметку"; planned_ = raw; return false; }
            host.close();
            done(L"записано в заметки");
            return true;
        case Act::Copy:
            copy(p.text);
            host.close();
            done(p.text + L" скопировано");
            return true;
        case Act::Timer:
            total_ = p.ms;
            end_ = nowMs() + p.ms;
            rang_ = false;
            host.close();
            host.relayout();
            return true;
        case Act::TimerStop:
            end_ = 0; rang_ = false;
            host.close();
            done(L"таймер остановлен");
            host.relayout();
            return true;
        }
        return false;
    }
    void copy(const wstring& s) {
        if (!OpenClipboard(nullptr)) return;
        EmptyClipboard();
        if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t))) {
            memcpy(GlobalLock(g), s.c_str(), (s.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(g);
            if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
        }
        CloseClipboard();
    }
    void done(const wstring& s) {
        const float w = std::min(host.gfx().textWidth(s, 12) + 44, 380.f);
        host.toast(w, 1600, [this, s](Rect r, float a) {
            auto& g = host.gfx();
            g.icon(Icon::Check, r.left + 18, (r.top + r.bottom) / 2, 15, fade(theme::accent, a));
            g.text(s, {r.left + 32, r.top, r.right - 12, r.bottom}, 12, fade(theme::text, a));
        });
    }
    void finishIfDue() {
        if (!end_ || nowMs() < end_) return;
        const long long late = nowMs() - end_;
        end_ = 0;
        rang_ = true;
        rangUntil_ = GetTickCount64() + 10000;
        MessageBeep(MB_ICONASTERISK);
        const wstring s = late > 60000 ? L"таймер вышел, пока компьютер спал" : L"время вышло";
        host.toast(host.gfx().textWidth(s, 12.5f) + 44, 6000, [this, s](Rect r, float a) {
            auto& g = host.gfx();
            g.circle(r.left + 18, (r.top + r.bottom) / 2, 4, fade(theme::accent, a));
            g.text(s, {r.left + 32, r.top, r.right - 12, r.bottom}, 12.5f, fade(theme::text, a));
        });
        host.relayout();
    }
};
REGISTER_BLOCK(command, CommandBlock)
