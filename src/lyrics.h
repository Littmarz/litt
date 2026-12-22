// Текст песни с отметками времени из открытой базы LRCLIB (lrclib.net). Туда уходят только название, исполнитель
// и длительность трека. Включается в меню, по умолчанию выключено.
#pragma once
#include "common.h"

struct Lyrics {
    std::vector<std::pair<double, std::wstring>> lines;   // секунда начала и строка, по порядку
    bool synced() const { return !lines.empty(); }
    // Строка, которая звучит в момент sec; -1 - ещё вступление.
    int at(double sec) const {
        int i = -1;
        for (int k = 0; k < (int)lines.size() && lines[k].first <= sec + .15; ++k) i = k;
        return i;
    }
};

// Ищет в фоновом потоке, ответ приходит туда же: nullptr - не нашлось или нет сети.
void findLyrics(const std::wstring& title, const std::wstring& artist, double seconds, std::function<void(std::shared_ptr<Lyrics>)> done);
