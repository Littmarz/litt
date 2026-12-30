// Общие подключения, цвета и мелкие помощники.
#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <map>
#include <vector>
#include <d2d1_3.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite_3.h>
#include <dxgi1_6.h>
#include <wincodec.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
using D2D1::ColorF;
using Rect = D2D1_RECT_F;

// Пробная сборка (build.ps1 -Lab): свои имена окон и мьютекса, чтобы жить рядом с рабочим Litt и не задевать его.
// В обычную сборку не попадает.
#ifdef LITT_LAB
#define LITT_NAME(s) s L"Lab"
#else
#define LITT_NAME(s) s
#endif

// ---- Палитра. Текущие цвета темы: их ставит theme.cpp, наборы и правила там же ----
namespace theme {
inline ColorF bg{0x0b0c0d};       // фон острова и меню (panel)
inline ColorF text{0xf1f3f2};
inline ColorF dim{0x8b918e};
inline ColorF faint{0x565c59};    // ещё тусклее dim
inline ColorF accent{0x5dffa0};
inline ColorF warn{0xff8a5d};
inline ColorF ink{0x07110b};      // текст и значки на accent
inline ColorF card{0x1c1f1e};     // заглушка обложки
inline bool light = false;        // фон светлее текста
inline ColorF over(float a) { ColorF c = text; c.a = a; return c; }   // подложки, наведение и линии: цвет текста с прозрачностью
inline const wchar_t* ui = L"Segoe UI Variable Text";
inline const wchar_t* mono = L"Cascadia Mono";
}

inline Rect rectWH(float x, float y, float w, float h) { return {x, y, x + w, y + h}; }
inline float width(const Rect& r) { return r.right - r.left; }
inline float height(const Rect& r) { return r.bottom - r.top; }
inline bool contains(const Rect& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
inline Rect inflate(Rect r, float d) { return {r.left - d, r.top - d, r.right + d, r.bottom + d}; }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
inline float smooth(float t) { t = clamp01(t); return t * t * (3 - 2 * t); }
inline ColorF fade(ColorF c, float a) { c.a *= a; return c; }

// Плавно тянет v к цели. Возвращает true, пока движение не закончилось.
inline bool approach(float& v, float target, float dt, float speed = 14.f) {
    if (v == target) return false;
    v += (target - v) * (1.f - std::exp(-speed * dt));
    if (std::fabs(v - target) < 0.004f) { v = target; return false; }
    return true;
}

// Пружина: response - примерная длительность в секундах, damping < 1 даёт лёгкий отскок.
struct Spring {
    float v = 0, vel = 0, target = 0;
    bool step(float dt, float response, float damping) {
        if (v == target && vel == 0) return false;
        const float w = 6.2832f / response;
        for (float left = dt; left > 0; left -= 0.004f) {
            const float h = std::min(left, 0.004f);
            vel += (-w * w * (v - target) - 2 * damping * w * vel) * h;
            v += vel * h;
        }
        if (std::fabs(v - target) < 0.15f && std::fabs(vel) < 4.f) { v = target; vel = 0; return false; }
        return true;
    }
    void snap(float t) { v = target = t; vel = 0; }
};

inline std::wstring timeText(double sec) {
    int s = (int)std::max(0.0, sec);
    wchar_t b[32];
    if (s >= 3600) swprintf_s(b, L"%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    else swprintf_s(b, L"%d:%02d", s / 60, s % 60);
    return b;
}
