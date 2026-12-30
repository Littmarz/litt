// Цвет развёрнутого окна рядом с островом: одна строка точек по бокам от него, из неё только средний цвет, картинка нигде не остаётся.
#pragma once
#include "common.h"

namespace backdrop {
enum class Got { None, Hidden, Mixed, Ok };     // нет развёрнутого окна; край закрыт другим; пёстро или снимать нельзя; есть цвет
struct Look { Got got = Got::None; HWND window = nullptr; UINT32 color = 0; };
// x, y - середина свёрнутого острова на экране, scale - его масштаб. Читает экран до 25 мс: звать не из потока окон.
Look read(HMONITOR mon, int x, int y, float scale);
}
