// Темы: готовые наборы, общий файл %USERPROFILE%\.litt\theme.ini, свои цвета и плавная смена.
// Договор общий с оболочкой и Flick: C:\Design\windows-max\theme.md.
#pragma once
#include "common.h"

namespace theme {
struct Palette {
    ColorF panel{0x0b0c0d}, text{0xf1f3f2}, dim{0x8b918e}, accent{0x5dffa0}, warn{0xff8a5d};   // без настроек - мята
    bool operator==(const Palette& o) const;
};
struct Preset { const wchar_t* key; const wchar_t* name; Palette p; };
extern const Preset presets[4];     // coffee, latte, caramel, mint

std::wstring sharedFile();          // общий файл; для проверок путь можно подменить переменной LITT_THEME_FILE
// Разбирает файл темы. false - файла нет. name - что в нём написано в name=.
bool readFile(const std::wstring& path, Palette& p, std::wstring* name = nullptr);
const Preset* find(const std::wstring& key);
bool parse(const std::wstring& s, ColorF& c);      // #rrggbb
std::wstring hex(const ColorF& c);

// mode: auto, имя набора или custom. custom - свои цвета.
Palette resolve(const std::wstring& mode, const Palette& custom);
Palette merged(const Palette& t, UINT32 panel);     // та же тема на чужом фоне: всё остаётся читаемым
void set(const Palette& p, bool animate);          // сразу или плавно
const Palette& target();
bool step(float dt);                                // true, пока идёт переход

// Следит за папкой общего файла (событие, без опроса). changed зовётся из чужого потока.
void watch(std::function<void()> changed);
void unwatch();
}
