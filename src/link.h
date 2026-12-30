// Разговор оболочки с островом Litt. Один и тот же файл лежит в обоих проектах: shell/src/link.h и island/src/link.h.
// Оболочка -> остров: WM_COPYDATA с kMessage, wParam - окно для ответов. Вернул 1 - показывает.
// Остров -> оболочка: обычные сообщения ниже.
#pragma once
#include "common.h"
#include <string>
#include <vector>

namespace link_ {
constexpr ULONG_PTR kMessage = 0x4C49544D;      // «LITM», новое число при смене устройства
enum : UINT {
    WM_DROP = WM_APP + 95,                      // остров сжался в кружок: wParam - диаметр в пикселях << 32 | цвет RGB, lParam - номер << 32 | центр на экране, x и y по 16 бит
    WM_OPEN,                                    // по сообщению щёлкнули: wParam - номер
    WM_GONE,                                    // показ прервали (остров раскрыли, экран погас): wParam - номер
};
struct Message {
    UINT32 id = 0;
    std::wstring app, title, text;
    int size = 0;                               // значок: сторона в точках, BGRA с умножением на прозрачность
    std::vector<UINT32> px;
};
struct Head { UINT32 id, size, app, title, text; };                 // дальше три строки без нулей, потом точки
inline std::vector<BYTE> pack(const Message& m) {
    const Head h{m.id, m.px.size() == (size_t)m.size * m.size ? (UINT32)m.size : 0, (UINT32)m.app.size(), (UINT32)m.title.size(), (UINT32)m.text.size()};
    std::vector<BYTE> v((const BYTE*)&h, (const BYTE*)(&h + 1));
    auto add = [&](const void* p, size_t n) { v.insert(v.end(), (const BYTE*)p, (const BYTE*)p + n); };
    for (auto* s : {&m.app, &m.title, &m.text}) add(s->data(), s->size() * 2);
    if (h.size) add(m.px.data(), m.px.size() * 4);
    return v;
}
inline bool unpack(const COPYDATASTRUCT* c, Message& m) {           // прислать может кто угодно: размеры проверяются все
    if (!c || c->dwData != kMessage || !c->lpData || c->cbData < sizeof(Head)) return false;
    Head h;
    memcpy(&h, c->lpData, sizeof h);
    if (h.size > 256 || h.app > 200 || h.title > 400 || h.text > 400) return false;
    if (c->cbData != sizeof h + (h.app + h.title + h.text) * 2 + h.size * h.size * 4) return false;
    const BYTE* p = (const BYTE*)c->lpData + sizeof h;
    m.id = h.id;
    auto take = [&](std::wstring& s, UINT32 n) { s.resize(n); memcpy(s.data(), p, n * 2); p += n * 2; };
    take(m.app, h.app); take(m.title, h.title); take(m.text, h.text);
    m.size = (int)h.size; m.px.resize(h.size * h.size);
    if (h.size) memcpy(m.px.data(), p, h.size * h.size * 4);
    return true;
}
}
