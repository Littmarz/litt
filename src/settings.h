// Настройки в island.ini рядом с программой.
#pragma once
#include "common.h"

struct Settings {
    bool hover = true;        // раскрывать при наведении (иначе по клику)
    bool bars = true;         // живые полоски эквалайзера в свёрнутом виде
    bool hideFullscreen = true;
    bool onlyYandex = false;  // показывать только приложение Яндекс Музыка
    bool gpu = false;         // рисовать видеокартой вместо процессора (больше памяти)
    int scale = 100;          // размер в процентах
    int top = 6;              // отступ сверху
    int offset = 0;           // сдвиг от центра по горизонтали
    std::wstring monitor;     // имя вида \\.\DISPLAY1, пусто - основной
    std::vector<std::wstring> blocks{L"clock", L"player", L"volume", L"launcher"};
    std::vector<std::wstring> launch;

    std::wstring path;
    void load();              // создаёт файл при первом запуске
    void save();
};

std::wstring exeDir();
bool autostartEnabled();
void setAutostart(bool on);
