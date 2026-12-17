#pragma once
#include "common.h"
// Есть ли на мониторе видимое полноэкранное окно (игра, видео, F11). Развёрнутое окно им не считается.
bool fullscreenOn(HMONITOR mon, std::wstring* who = nullptr);
