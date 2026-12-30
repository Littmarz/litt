// Блок острова. Чтобы добавить новый: создайте src/blocks/имя.cpp, унаследуйте Block,
// в конце файла напишите REGISTER_BLOCK(имя, Класс) и допишите имя в blocks= в litt.ini.
#pragma once
#include "common.h"
#include "gfx.h"
#include "glyph.h"
#include "settings.h"
#include <map>

struct Block;
enum class Side { Left, Center, Right };

// Что остров даёт блокам. post() можно звать из любого потока, остальное - только из основного.
struct Host {
    virtual Gfx& gfx() = 0;
    virtual Settings& cfg() = 0;
    virtual bool isOpen() = 0;
    virtual bool quiet() = 0;      // поверх видео: никаких постоянных анимаций
    virtual void animate() = 0;    // перерисовать и крутить кадры, пока step() возвращает true
    virtual void invalidate(Rect r) = 0;  // перерисовать один раз только этот кусочек (дешевле animate)
    virtual void relayout() = 0;   // изменились размеры блока или чипа
    virtual void toast(float width, int ms, std::function<void(Rect, float alpha)> draw, bool tall = false) = 0;  // ненадолго расширить остров; tall - в две строки, как сообщение
    virtual void post(std::function<void()> fn) = 0;
    // Ввод текста. Пока он идёт (или блок отвечает busy()), остров держит фокус и не закрывается от ухода мыши.
    // Клик мимо закрывает остров, но текст остаётся черновиком: тот же блок с той же подсказкой продолжит с него.
    // Esc стирает. done возвращает false, если текст не подошёл: тогда ввод продолжается.
    // multi: можно несколько строк (Shift+Enter), рисуется drawInputBox. Стрелки, Home, End и Delete работают везде.
    virtual void input(Block* owner, std::wstring hint, std::function<bool(const std::wstring&)> done, bool multi = false) = 0;
    virtual void submitInput(Block* owner) = 0;  // как Enter
    virtual void cancelInput(Block* owner) = 0;  // бросить ввод этого блока вместе с черновиком
    virtual void draft(Block* owner, const std::wstring& hint, const std::wstring& text) = 0;  // подложить черновик к следующему input
    virtual std::wstring typed(Block* owner) = 0;  // что уже набрано, для поиска по ходу ввода
    virtual bool typing(Block* owner) = 0;       // идёт ввод или лежит незаконченный
    virtual void show(Block* b) = 0;             // раскрыть остров на вкладке блока
    virtual void close() = 0;
    virtual void leave() = 0;                    // свернуться, не возвращая фокус: его заберёт то, что мы только что запустили
    virtual void drawInput(Rect r, float size, float alpha) = 0;
    virtual void drawInputBox(Rect r, float size, float alpha) = 0;   // с переносом строк, длинное прокручивается к курсору
    virtual float inputHeight(Block* owner, float size, float w) = 0;  // высота набранного с переносами
    // Сколько высоты осталось блоку на вкладке, чтобы остров не разрастался. Спрашивать может только один блок на вкладку.
    virtual float room(Block* b) = 0;
    virtual bool onChip(Block* b) = 0;           // блок сейчас показан в свёрнутом виде
};

// Область, реагирующая на мышь. hover и press (0..1) анимируются сами.
// Строки всплывающего меню (само меню - menu.h).
struct Menu {
    struct Pick {
        std::wstring text;
        bool on = false;
        std::function<void()> act;
        std::vector<ColorF> dots;    // образец цвета: фон и акцент
        const char* glyph = nullptr;
        bool toggle = false;         // переключатель, а не выбор одного из списка
    };
    struct Row {
        std::wstring title;
        bool on = false;
        std::function<void()> act;   // переключатель или действие
        std::vector<Pick> picks;     // если не пусто - варианты во всплывающем подменю
        std::wstring side;           // что выбрано сейчас, рядом со стрелкой
        bool action = false;         // просто нажать, без переключателя
        const char* glyph = nullptr;
        enum Kind { Item, Line, Seg, Grid } kind = Item;   // черта; варианты прямо в строке; подменю клетками
        std::vector<ColorF> dots;    // образец вместо значка
        bool danger = false;         // удаление: цвет предупреждения
    };
    std::wstring title;
    std::vector<Row> rows;
    std::vector<Pick> foot;
};

struct Zone {
    Rect r{};
    bool on = true;
    std::function<void()> click;
    std::function<void(float frac, bool done)> drag;  // для ползунков: доля ширины 0..1
    float hover = 0, press = 0;
    bool over = false, down = false;
    std::wstring menu;                      // своя строка в меню по правому клику
    std::function<void()> menuClick;
    std::function<void(std::vector<Menu::Row>&)> menuRows;   // или сразу несколько строк, с подменю
};

struct Block {
    explicit Block(Host& h) : host(h) {}
    virtual ~Block() = default;

    virtual const wchar_t* page() { return L"плеер"; }  // вкладка в раскрытом виде, пусто - на всех
    virtual bool first() { return false; }  // встать на своей вкладке выше соседей, что бы ни было в blocks=
    virtual bool section() { return false; }  // раздел со своим заголовком: сверху отделяется чертой
    virtual bool solo() { return false; }   // на время выбора спрятать соседей по вкладке
    virtual bool busy() { return false; }   // человек что-то выбирает, но ещё не закончил: не закрываться и не сбрасывать
    virtual bool alone() { return false; }  // раскрыт только этот блок: без вкладок и соседей (командная строка)
    virtual void closed() {}                // остров свернулся
    virtual void menuRows(std::vector<Menu::Row>&) {}   // свои строки в общем меню настроек
    virtual void pageClosed() {}            // вкладку закрыли или выбор отменили: вернуться к обычному виду. При busy() зовётся только по Esc
    virtual void start() {}                 // подписаться на события (запуск и пробуждение)
    virtual void stop() {}                  // отписаться от всего (сон и выход)
    virtual void releaseGfx() {}            // выбросить картинки видеокарты

    virtual void powerChanged() {}          // зарядку подключили или отключили

    virtual float panelHeight() { return 0; }          // высота в раскрытом виде, 0 - не показывать
    virtual void layout(Rect) {}                       // расставить zones
    virtual void drawPanel(Rect, float /*alpha*/) {}
    virtual bool pinnedChip() { return false; }        // виден в свёрнутом виде при любом режиме
    virtual int chipRank() { return 0; }               // в режиме «что-то одно» свёрнутый вид показывает блок, у кого число больше; 0 - нечего
    virtual float chipWidth(Side) { return 0; }        // ширина в свёрнутом виде, 0 - не показывать
    virtual void drawChip(Side, Rect, float /*alpha*/) {}

    virtual bool step(float /*dt*/) { return false; }  // свои анимации: true, пока движется
    virtual UINT tick(bool /*open*/) { return 0; }     // через сколько мс нужен следующий кадр, 0 - не нужен
    virtual void onTick() { host.animate(); }          // время из tick() вышло, перерисуйте что нужно
    virtual bool wheel(int /*delta*/) { return false; }

    Host& host;
    std::vector<Zone> zones;
    std::wstring name;                      // имя из blocks=
    ULONGLONG due = 0;                      // служебное: когда звать onTick
};

// Тонкая полоска справа у списка, который прокручивается колесом.
// Надпись, которая меняется плавно: старая уходит вверх и тает, новая приходит снизу, за 220 мс.
// Кадры просит только пока идёт смена, в покое ничего не стоит.
struct Swap {
    std::wstring now, was;
    ULONGLONG at = 0;
    template <class F> void draw(Host& h, const std::wstring& s, float a, F&& f) {   // f(текст, прозрачность)
        if (s != now) { was = now; now = s; at = was.empty() ? 0 : GetTickCount64(); }
        const float t = at ? smooth(std::min(1.f, (GetTickCount64() - at) / 220.f)) : 1.f;
        auto& g = h.gfx();
        if (t < 1) {
            g.nudge(-5 * t); f(was, a * (1 - t));
            g.nudge(5 * (1 - t)); f(now, a * t);
            g.nudge(0);
            h.animate();
        } else f(now, a);
    }
};

// "Win+Alt+N" -> модификаторы и клавиша для RegisterHotKey.
inline bool parseHotKey(std::wstring s, UINT& mods, UINT& key) {
    mods = key = 0;
    CharUpperW(s.data());
    s += L'+';
    for (size_t p = 0, e; (e = s.find(L'+', p)) != std::wstring::npos; p = e + 1) {
        std::wstring t = s.substr(p, e - p);
        std::erase(t, L' ');
        if (t == L"WIN") mods |= MOD_WIN;
        else if (t == L"ALT") mods |= MOD_ALT;
        else if (t == L"CTRL") mods |= MOD_CONTROL;
        else if (t == L"SHIFT") mods |= MOD_SHIFT;
        else if (t == L"SPACE" || t == L"ПРОБЕЛ") key = VK_SPACE;
        else if (t == L"`" || t == L"~") key = VK_OEM_3;
        else if (t.size() == 1 && ((t[0] >= L'A' && t[0] <= L'Z') || iswdigit(t[0]))) key = t[0];
        else if (t.size() > 1 && t[0] == L'F' && _wtoi(t.c_str() + 1) >= 1 && _wtoi(t.c_str() + 1) <= 24) key = VK_F1 + _wtoi(t.c_str() + 1) - 1;
        else return false;
    }
    return mods && key;
}

inline void drawScroll(Gfx& g, Rect area, size_t first, size_t shown, size_t total, float a) {
    if (!total || shown >= total) return;
    const float h = height(area), x = area.right + 10, y = area.top + h * first / total;
    g.fill({x, area.top, x + 2, area.bottom}, 1, fade(theme::over(.05f), a));
    g.fill({x, y, x + 2, y + h * shown / total}, 1, fade(theme::over(.28f), a));
}

using BlockFactory = std::function<std::unique_ptr<Block>(Host&)>;
std::map<std::wstring, BlockFactory>& blockRegistry();
struct BlockRegistrar {
    BlockRegistrar(const wchar_t* n, BlockFactory f) { blockRegistry()[n] = std::move(f); }
};
#define REGISTER_BLOCK(id, Cls) \
    static BlockRegistrar reg_##id(L## #id, [](Host& h) { std::unique_ptr<Block> b(new Cls(h)); b->name = L## #id; return b; });
