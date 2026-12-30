#include "settings.h"
#include <knownfolders.h>
#include <shlobj.h>

std::wstring exeDir() {
    wchar_t b[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, b, ARRAYSIZE(b));
    std::wstring s = b;
    return s.substr(0, s.find_last_of(L'\\'));
}

std::wstring dataFile(const wchar_t* name) {
    const std::wstring dir = exeDir() + L"\\data";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\" + name;
}
bool writeFile(const std::wstring& path, const std::string& text) {
    const std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool ok = WriteFile(f, text.data(), (DWORD)text.size(), &n, nullptr) && n == text.size();
    CloseHandle(f);
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}
std::string narrow(const std::wstring& s) {
    std::string r(WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), r.data(), (int)r.size(), nullptr, nullptr);
    return r;
}
std::wstring wide(const std::string& s) {
    std::wstring r(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), r.data(), (int)r.size());
    return r;
}

static std::vector<std::wstring> split(const std::wstring& s, wchar_t sep) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : s + sep) {
        if (c != sep) { cur += c; continue; }
        while (!cur.empty() && cur.front() == L' ') cur.erase(0, 1);
        while (!cur.empty() && cur.back() == L' ') cur.pop_back();
        if (!cur.empty()) out.push_back(cur);
        cur.clear();
    }
    return out;
}

static void writeUtf16(const std::wstring& path, const std::wstring& text) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD n;
    WriteFile(f, L"\xFEFF", 2, &n, nullptr);
    WriteFile(f, text.data(), (DWORD)(text.size() * 2), &n, nullptr);
    CloseHandle(f);
}

// Для первого запуска: ищем ярлыки популярных программ в меню "Пуск".
static std::wstring defaultLaunch() {
    const wchar_t* names[] = {L"Яндекс Музыка.lnk", L"Google Chrome.lnk", L"Telegram.lnk", L"Telegram Desktop\\Telegram.lnk", L"Discord.lnk",
                              L"Discord Inc\\Discord.lnk", L"Steam.lnk", L"Steam\\Steam.lnk", L"Visual Studio Code.lnk",
                              L"Visual Studio Code\\Visual Studio Code.lnk", L"Obsidian.lnk"};
    std::wstring out, seen;
    int n = 1;
    for (auto name : names) {
        std::wstring file = name;
        file = file.substr(file.find_last_of(L'\\') + 1);
        if (seen.find(file) != std::wstring::npos) continue;
        for (const auto& id : {FOLDERID_Programs, FOLDERID_CommonPrograms}) {
            PWSTR p = nullptr;
            if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &p))) continue;
            std::wstring full = std::wstring(p) + L"\\" + name;
            CoTaskMemFree(p);
            if (GetFileAttributesW(full.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
            out += std::to_wstring(n++) + L"=" + full + L"\r\n";
            seen += file + L"|";
            break;
        }
    }
    return out;
}

void Settings::load() {
    path = exeDir() + L"\\litt.ini";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        writeUtf16(path,
            L"; Настройки Litt. После правки: значок в трее -> Перечитать настройки.\r\n"
            L"[island]\r\nhover=1\r\nbars=1\r\nhideFullscreen=1\r\noverVideo=1\r\nclips=1\r\nplayers=music\r\napps=0\r\nscale=100\r\n"
            L"; 1 - рисовать видеокартой: больше памяти, выгоды обычно нет\r\ngpu=0\r\n"
            L"; отступ от верхнего края и сдвиг от центра (минус - влево)\r\ntop=6\r\noffset=0\r\n"
            L"; пусто - основной монитор, иначе имя вида \\\\.\\DISPLAY1\r\nmonitor=\r\n"
            L"; порядок блоков сверху вниз, лишнее можно убрать\r\nblocks=clock,gadgets,player,volume,launcher,lessons,labs,notes,clipboard,command\r\nseen=clipboard,notes,gadgets,command\r\n"
            L"; какие вкладки показывать: плеер, учёба, карман\r\ntabs=player,study,pocket\r\n"
            L"; новая заметка из любого места, пусто - выключить\r\nnoteKey=Win+Alt+N\r\n"
            L"; командная строка из любого места, пусто - выключить\r\ncmdKey=Alt+Space\r\n"
            L"; тема: auto (как в системе), coffee, latte, caramel, mint или custom (цвета в разделе [theme])\r\ntheme=auto\r\n"
            L"; расписание: проще выбрать в самом острове, вкладка «учёба»; подгруппа 0 - обе\r\nsource=\r\ncalendar=\r\ngroup=\r\ngroupName=\r\nsubgroup=0\r\n\r\n"
            L"; быстрый запуск: ярлыки, программы, папки или ссылки, до 8 штук\r\n[launch]\r\n" + defaultLaunch());
    auto num = [&](const wchar_t* k, int d) { return (int)GetPrivateProfileIntW(L"island", k, d, path.c_str()); };
    auto str = [&](const wchar_t* sec, const wchar_t* k, const wchar_t* d) {
        wchar_t b[1024];
        GetPrivateProfileStringW(sec, k, d, b, ARRAYSIZE(b), path.c_str());
        return std::wstring(b);
    };
    hover = num(L"hover", 1) != 0;
    bars = num(L"bars", 1) != 0;
    hideFullscreen = num(L"hideFullscreen", 1) != 0;
    onlyYandex = num(L"onlyYandex", 0) != 0;
    players = str(L"island", L"players", onlyYandex ? L"yandex" : L"any");   // старые файлы ведут себя как раньше
    if (players != L"yandex" && players != L"music" && players != L"any") players = L"music";
    gpu = num(L"gpu", 0) != 0;
    scale = std::clamp(num(L"scale", 100), 70, 200);
    top = std::clamp(num(L"top", 6), 0, 400);
    offset = num(L"offset", 0);
    monitor = str(L"island", L"monitor", L"");
    std::wstring order = str(L"island", L"blocks", L"clock,player,volume,launcher,lessons,labs");
    // Блоки новых версий дописываем в старый файл один раз: если потом убрать их из blocks, они не вернутся.
    std::wstring seen = str(L"island", L"seen", L"");
    for (const std::wstring n : {L"clipboard", L"notes", L"gadgets", L"command"}) {
        const auto old = split(seen, L','), have = split(order, L',');
        if (std::find(old.begin(), old.end(), n) != old.end()) continue;
        if (std::find(have.begin(), have.end(), n) == have.end()) order += L"," + n;
        seen += (seen.empty() ? L"" : L",") + n;
        WritePrivateProfileStringW(L"island", L"blocks", order.c_str(), path.c_str());
        WritePrivateProfileStringW(L"island", L"seen", seen.c_str(), path.c_str());
    }
    group = str(L"island", L"group", L"");
    source = str(L"island", L"source", L"");
    if (source.empty() && !group.empty()) source = L"istu";   // версии до 0.3 знали только ИРНИТУ
    calendar = str(L"island", L"calendar", L"");
    groupName = str(L"island", L"groupName", L"");
    subgroup = num(L"subgroup", 0);
    noteKey = str(L"island", L"noteKey", L"Win+Alt+N");
    cmdKey = str(L"island", L"cmdKey", L"Alt+Space");
#ifdef LITT_LAB
    noteKey.clear(); cmdKey.clear();      // пробная копия не отбирает сочетания у рабочей
#endif
    theme = str(L"island", L"theme", L"auto");
    if (theme != L"auto" && theme != L"custom" && !::theme::find(theme)) theme = L"auto";
    custom = ::theme::Palette{};
    for (auto [k, c] : {std::pair{L"panel", &custom.panel}, {L"text", &custom.text}, {L"dim", &custom.dim}, {L"accent", &custom.accent}, {L"warn", &custom.warn}})
        ::theme::parse(str(L"theme", k, L""), *c);
    clips = num(L"clips", 1) != 0;
    chipAll = num(L"chipAll", 1) != 0;
    devices = num(L"devices", 1) != 0;
    popups = num(L"popups", 1) != 0;
    apps = num(L"apps", 1) != 0;
    study = str(L"island", L"study", L"pairs") == L"labs" ? L"labs" : L"pairs";          // новые установки пишут apps=0, у старых строки нет - приложения остаются
    overVideo = num(L"overVideo", 1) != 0;
    adapt = num(L"adapt", 0) != 0;
    blocks = split(order, L',');
    tabs = split(str(L"island", L"tabs", L"player,study,pocket"), L',');
    launch.clear();
    for (int i = 1; i <= 8; ++i) {
        auto s = str(L"launch", std::to_wstring(i).c_str(), L"");
        if (!s.empty()) launch.push_back(s);
    }
}

void Settings::save() {
    auto put = [&](const wchar_t* k, const std::wstring& v) { WritePrivateProfileStringW(L"island", k, v.c_str(), path.c_str()); };
    put(L"hover", hover ? L"1" : L"0");
    put(L"bars", bars ? L"1" : L"0");
    put(L"hideFullscreen", hideFullscreen ? L"1" : L"0");
    put(L"clips", clips ? L"1" : L"0");
    put(L"chipAll", chipAll ? L"1" : L"0");
    put(L"devices", devices ? L"1" : L"0");
    put(L"popups", popups ? L"1" : L"0");
    put(L"apps", apps ? L"1" : L"0");
    put(L"study", study);
    put(L"cmdKey", cmdKey);
    put(L"overVideo", overVideo ? L"1" : L"0");
    put(L"adapt", adapt ? L"1" : L"0");
    onlyYandex = players == L"yandex";
    put(L"onlyYandex", onlyYandex ? L"1" : L"0");
    put(L"players", players);
    put(L"scale", std::to_wstring(scale));
    put(L"monitor", monitor);
    std::wstring on;
    for (auto& t : tabs) on += (on.empty() ? L"" : L",") + t;
    put(L"tabs", on);
}

void Settings::saveLaunch() {
    for (size_t i = 0; i < 8; ++i)
        WritePrivateProfileStringW(L"launch", std::to_wstring(i + 1).c_str(), i < launch.size() ? launch[i].c_str() : nullptr, path.c_str());
}

void Settings::saveTheme() {
    WritePrivateProfileStringW(L"island", L"theme", theme.c_str(), path.c_str());
    if (theme != L"custom") return;
    for (auto [k, c] : {std::pair{L"panel", &custom.panel}, {L"text", &custom.text}, {L"dim", &custom.dim}, {L"accent", &custom.accent}, {L"warn", &custom.warn}})
        WritePrivateProfileStringW(L"theme", k, ::theme::hex(*c).c_str(), path.c_str());
}

void Settings::saveGroup() {
    WritePrivateProfileStringW(L"island", L"source", source.c_str(), path.c_str());
    WritePrivateProfileStringW(L"island", L"calendar", calendar.c_str(), path.c_str());
    WritePrivateProfileStringW(L"island", L"group", group.c_str(), path.c_str());
    WritePrivateProfileStringW(L"island", L"groupName", groupName.c_str(), path.c_str());
    WritePrivateProfileStringW(L"island", L"subgroup", std::to_wstring(subgroup).c_str(), path.c_str());
}

static const wchar_t* kRun = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool autostartEnabled() {
#ifdef LITT_LAB
    return false;
#endif
    return RegGetValueW(HKEY_CURRENT_USER, kRun, L"Litt", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

void setAutostart(bool on) {
#ifdef LITT_LAB
    return;                               // автозапуск - дело рабочей копии
#endif
    if (!on) { RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, L"Litt"); return; }
    wchar_t b[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, b, ARRAYSIZE(b));
    std::wstring v = L"\"" + std::wstring(b) + L"\"";
    RegSetKeyValueW(HKEY_CURRENT_USER, kRun, L"Litt", REG_SZ, v.c_str(), (DWORD)((v.size() + 1) * 2));
}

void migrateName() {
    MoveFileW((exeDir() + L"\\island.ini").c_str(), (exeDir() + L"\\litt.ini").c_str());  // готовый litt.ini не перезапишет
    if (RegGetValueW(HKEY_CURRENT_USER, kRun, L"LittmarzIsland", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) != ERROR_SUCCESS) return;
    setAutostart(true);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, L"LittmarzIsland");
}
