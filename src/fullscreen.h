#pragma once
#include "common.h"
// Есть ли на мониторе видимое полноэкранное окно (игра, видео, F11). Развёрнутое окно им не считается.
HWND fullscreenOn(HMONITOR mon);

// Что это за окно. Всё неизвестное считаем игрой, чтобы ей не мешать.
enum class FullKind { Game, Browser, VideoPlayer };
FullKind fullscreenKind(HWND h, std::wstring& exe);
