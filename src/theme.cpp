#include "theme.h"
#include <thread>

namespace theme {

bool Palette::operator==(const Palette& o) const {
    auto eq = [](const ColorF& a, const ColorF& b) { return a.r == b.r && a.g == b.g && a.b == b.b; };
    return eq(panel, o.panel) && eq(text, o.text) && eq(dim, o.dim) && eq(accent, o.accent) && eq(warn, o.warn);
}

const Preset presets[4] = {
    {L"coffee", L"Тёмная", {ColorF(0x191715), ColorF(0xefebe4), ColorF(0x9b948a), ColorF(0xefebe4), ColorF(0xd98a5b)}},
    {L"latte", L"Светлая", {ColorF(0xf1ebe2), ColorF(0x1f1a16), ColorF(0x736a60), ColorF(0xad4a0c), ColorF(0xb3261e)}},
    {L"caramel", L"Оранжевая", {ColorF(0x211a15), ColorF(0xf3e9dc), ColorF(0xa8988a), ColorF(0xd9a066), ColorF(0xe07a4f)}},
    {L"mint", L"Зелёная", {}},
};

const Preset* find(const std::wstring& key) {
    for (auto& p : presets) if (key == p.key) return &p;
    return nullptr;
}

bool parse(const std::wstring& s, ColorF& c) {
    std::wstring v = s;
    if (!v.empty() && v[0] == L'#') v.erase(0, 1);
    if (v.size() != 6 || v.find_first_not_of(L"0123456789abcdefABCDEF") != std::wstring::npos) return false;
    c = ColorF((UINT32)wcstoul(v.c_str(), nullptr, 16));
    return true;
}
std::wstring hex(const ColorF& c) {
    wchar_t b[8];
    swprintf_s(b, L"#%02x%02x%02x", (int)std::lround(c.r * 255), (int)std::lround(c.g * 255), (int)std::lround(c.b * 255));
    return b;
}

std::wstring sharedFile() {
    wchar_t b[MAX_PATH * 2];
    if (DWORD n = GetEnvironmentVariableW(L"LITT_THEME_FILE", b, ARRAYSIZE(b)); n && n < ARRAYSIZE(b)) return b;
    if (!GetEnvironmentVariableW(L"USERPROFILE", b, ARRAYSIZE(b))) return L"";
    return std::wstring(b) + L"\\.litt\\theme.ini";
}

bool readFile(const std::wstring& path, Palette& p, std::wstring* name) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    std::string raw(4096, 0);
    DWORD n = 0;
    ReadFile(f, raw.data(), (DWORD)raw.size(), &n, nullptr);
    CloseHandle(f);
    raw.resize(n);
    if (raw.rfind("\xEF\xBB\xBF", 0) == 0) raw.erase(0, 3);
    std::wstring t(MultiByteToWideChar(CP_UTF8, 0, raw.data(), (int)raw.size(), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, raw.data(), (int)raw.size(), t.data(), (int)t.size());
    // Сначала имя: недостающие ключи берём из набора с этим именем, иначе из мяты.
    std::vector<std::pair<std::wstring, std::wstring>> kv;
    size_t at = 0;
    while (at <= t.size()) {
        size_t e = t.find(L'\n', at);
        if (e == std::wstring::npos) e = t.size();
        std::wstring line = t.substr(at, e - at);
        at = e + 1;
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' ' || line.back() == L'\t')) line.pop_back();
        while (!line.empty() && (line[0] == L' ' || line[0] == L'\t')) line.erase(0, 1);
        const size_t eq = line.find(L'=');
        if (line.empty() || line[0] == L';' || line[0] == L'#' || line[0] == L'[' || eq == std::wstring::npos) continue;
        std::wstring k = line.substr(0, eq), v = line.substr(eq + 1);
        while (!k.empty() && k.back() == L' ') k.pop_back();
        while (!v.empty() && v[0] == L' ') v.erase(0, 1);
        CharLowerW(k.data());
        kv.push_back({k, v});
    }
    std::wstring nm;
    for (auto& [k, v] : kv) if (k == L"name") nm = v;
    if (name) *name = nm;
    p = find(nm) ? find(nm)->p : Palette{};
    for (auto& [k, v] : kv) {
        ColorF* c = k == L"panel" ? &p.panel : k == L"text" ? &p.text : k == L"dim" ? &p.dim : k == L"accent" ? &p.accent : k == L"warn" ? &p.warn : nullptr;
        if (c) parse(v, *c);
    }
    return true;
}

Palette resolve(const std::wstring& mode, const Palette& custom) {
    if (mode == L"custom") return custom;
    if (const Preset* p = find(mode)) return p->p;
    Palette p;
    readFile(sharedFile(), p);      // auto: нет файла - прежний мятный вид
    return p;
}

// ---- производные цвета и переход ----
static float lum(const ColorF& c) {
    auto ch = [](float v) { return v <= .03928f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); };
    return .2126f * ch(c.r) + .7152f * ch(c.g) + .0722f * ch(c.b);
}
static float contrast(const ColorF& a, const ColorF& b) {
    const float x = lum(a), y = lum(b);
    return (std::max(x, y) + .05f) / (std::min(x, y) + .05f);
}
static ColorF mix(const ColorF& a, const ColorF& b, float t) { return ColorF(lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t), 1); }

static void apply(const Palette& p) {
    bg = p.panel; dim = p.dim; accent = p.accent; warn = p.warn;
    text = p.text;
    if (contrast(text, bg) < 4.5f) text = contrast(ColorF(1, 1, 1), bg) > contrast(ColorF(0, 0, 0), bg) ? ColorF(1, 1, 1) : ColorF(0, 0, 0);
    light = lum(bg) > lum(text);
    faint = mix(dim, bg, .4f);
    ink = contrast(bg, accent) >= contrast(text, accent) ? bg : text;
    card = mix(bg, text, .08f);
}

// Те же правила, что у полосы оболочки (look::merged): сначала цвета самой темы, чистые чёрный и белый - на крайний случай.
Palette merged(const Palette& t, UINT32 rgb) {
    const ColorF panel(rgb), white(1, 1, 1), black(0, 0, 0);
    const auto clean = [&] { return contrast(white, panel) >= contrast(black, panel) ? white : black; };
    Palette p = t;
    p.panel = panel;
    if (contrast(p.text, panel) < 4.5f && contrast(t.panel, panel) > contrast(p.text, panel)) p.text = t.panel;
    if (contrast(p.text, panel) < 4.5f) p.text = contrast(white, panel) >= 4.2f ? white : clean();
    const bool other = p.text.r != t.text.r || p.text.g != t.text.g || p.text.b != t.text.b;
    if (other || contrast(t.dim, panel) < 3.5f) for (float k = .45f; k > 0 && contrast(p.dim = mix(p.text, panel, k), panel) < 3.5f; k -= .1f) {}
    const bool plain = t.accent.r == t.text.r && t.accent.g == t.text.g && t.accent.b == t.text.b;     // акцент той же краски, что и текст: меняются вместе
    if (plain || contrast(t.accent, panel) < 3) p.accent = p.text;
    for (float k = .2f; contrast(p.warn, panel) < 3 && k <= 1; k += .2f) p.warn = mix(t.warn, p.text, k);
    return p;
}

static Palette from_, to_;
static float t_ = 1;

void set(const Palette& p, bool animate) {
    if (p == to_ && (t_ >= 1 || !animate)) { if (!animate && t_ < 1) { t_ = 1; apply(to_); } return; }
    if (animate) {
        // Из того, что видно сейчас: переход посреди перехода не прыгает.
        from_ = {mix(from_.panel, to_.panel, smooth(t_)), mix(from_.text, to_.text, smooth(t_)), mix(from_.dim, to_.dim, smooth(t_)),
                 mix(from_.accent, to_.accent, smooth(t_)), mix(from_.warn, to_.warn, smooth(t_))};
        t_ = 0;
    } else t_ = 1;
    to_ = p;
    if (!animate) apply(to_);
}
const Palette& target() { return to_; }

bool step(float dt) {
    if (t_ >= 1) return false;
    t_ = std::min(1.f, t_ + dt / .45f);
    const float k = smooth(t_);
    apply({mix(from_.panel, to_.panel, k), mix(from_.text, to_.text, k), mix(from_.dim, to_.dim, k), mix(from_.accent, to_.accent, k), mix(from_.warn, to_.warn, k)});
    return t_ < 1;
}

// ---- слежение за папкой ----
static HANDLE stop_ = nullptr;
static std::thread th_;

void watch(std::function<void()> changed) {
    unwatch();
    stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    th_ = std::thread([stop = stop_, changed = std::move(changed)] {
        for (;;) {
            const std::wstring file = sharedFile();
            const std::wstring dir = file.substr(0, file.find_last_of(L'\\'));
            const DWORD at = GetFileAttributesW(dir.c_str());
            const bool has = at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY);
            // Папки ещё нет: ждём, когда она появится в родительской.
            const std::wstring where = has ? dir : dir.substr(0, dir.find_last_of(L'\\'));
            HANDLE h = FindFirstChangeNotificationW(where.c_str(), FALSE,
                has ? FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_DIR_NAME : FILE_NOTIFY_CHANGE_DIR_NAME);
            if (h == INVALID_HANDLE_VALUE) {            // следить не за чем: ждём только выхода
                WaitForSingleObject(stop, INFINITE);
                return;
            }
            HANDLE w[2] = {stop, h};
            const DWORD r = WaitForMultipleObjects(2, w, FALSE, INFINITE);
            FindCloseChangeNotification(h);
            if (r != WAIT_OBJECT_0 + 1) return;
            if (WaitForSingleObject(stop, 150) == WAIT_OBJECT_0) return;   // запись через временный файл - даём ей закончиться
            changed();
        }
    });
}
void unwatch() {
    if (!stop_) return;
    SetEvent(stop_);
    if (th_.joinable()) th_.join();
    CloseHandle(stop_);
    stop_ = nullptr;
}
}
