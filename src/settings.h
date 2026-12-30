// Настройки в litt.ini рядом с программой.
#pragma once
#include "theme.h"

struct Settings {
    bool hover = true;        // раскрывать при наведении (иначе по клику)
    bool bars = true;         // живые полоски эквалайзера в свёрнутом виде
    bool hideFullscreen = true;
    bool onlyYandex = false;  // старая галочка, теперь это players=yandex
    // Какой плеер показывать: yandex - только Яндекс Музыка; music - любые, но музыкальные приложения главнее браузера,
    // так что видео в браузере не вытесняет музыку; any - кто сейчас играет.
    std::wstring players = L"music";
    bool gpu = false;         // рисовать видеокартой вместо процессора (больше памяти)
    std::wstring study = L"pairs";   // вкладка «учёба»: pairs или labs, последний выбор
    bool apps = false;        // ряд приложений внизу плеера; список ярлыков в [launch] хранится и когда выключено
    bool popups = true;       // всплывашки: громкость, наушники, батарея
    bool devices = true;      // заряд наушников и других устройств Bluetooth
    bool chipAll = true;      // свёрнутый вид: время, пара и трек вместе; иначе что-то одно
    int scale = 100;          // размер в процентах
    std::wstring theme = L"auto";   // auto - как в общем файле оболочки (нет файла - мята), имя набора или custom
    ::theme::Palette custom;    // свои цвета, раздел [theme]
    std::wstring cmdKey = L"Alt+Space";  // командная строка, пусто - без неё
    std::wstring noteKey = L"Win+Alt+N";  // сочетание для новой заметки, пусто - без него
    bool clips = true;        // помнить скопированное
    bool adapt = false;       // цвет развёрнутого окна вместо фона темы
    bool overVideo = true;    // поверх полноэкранного видео остаётся свёрнутый вид
    std::wstring source;      // откуда расписание: istu, адрес сайта РУЗ, ical или own (своё); пусто - не выбрано
    std::wstring calendar;    // ссылка на календарь для ical
    std::wstring group;       // номер группы на сайте вуза
    std::wstring groupName;   // её название, только для показа
    int subgroup = 0;         // 0 - показывать обе подгруппы
    int top = 6;              // отступ сверху
    int offset = 0;           // сдвиг от центра по горизонтали
    std::wstring monitor;     // имя вида \\.\DISPLAY1, пусто - основной
    std::vector<std::wstring> blocks{L"clock", L"gadgets", L"player", L"volume", L"launcher", L"lessons", L"labs", L"clipboard", L"notes"};
    std::vector<std::wstring> tabs{L"player", L"study", L"pocket"};   // включённые вкладки
    std::vector<std::wstring> launch;

    std::wstring path;
    void load();              // создаёт файл при первом запуске
    void save();
    void saveLaunch();        // раздел [launch]
    void saveTheme();         // theme и свои цвета
    void saveGroup();         // только то, что касается расписания
};

std::wstring exeDir();
std::wstring dataFile(const wchar_t* name);            // путь в папке data рядом с программой
bool writeFile(const std::wstring& path, const std::string& text);  // через временный файл, чтобы не испортить при сбое
std::string narrow(const std::wstring& s);             // UTF-16 -> UTF-8
std::wstring wide(const std::string& s);
void migrateName();        // перенос настроек и автозапуска со старого имени island.exe
bool autostartEnabled();
void setAutostart(bool on);
