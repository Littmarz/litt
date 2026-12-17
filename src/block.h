// Блок острова. Чтобы добавить новый: создайте src/blocks/имя.cpp, унаследуйте Block,
// в конце файла напишите REGISTER_BLOCK(имя, Класс) и допишите имя в blocks= в litt.ini.
#pragma once
#include "common.h"
#include "gfx.h"
#include "settings.h"
#include <map>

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
    virtual void toast(float width, int ms, std::function<void(Rect, float alpha)> draw) = 0;  // ненадолго расширить остров
    virtual void post(std::function<void()> fn) = 0;
    // Ввод текста. Единственный случай, когда остров берёт фокус; после Enter или Esc фокус возвращается.
    virtual void input(void* owner, std::wstring hint, std::function<void(const std::wstring&)> done) = 0;
    virtual void cancelInput(void* owner) = 0;   // бросить ввод, если он начат этим блоком
    virtual bool typing(void* owner) = 0;
    virtual void drawInput(Rect r, float size, float alpha) = 0;
};

// Область, реагирующая на мышь. hover и press (0..1) анимируются сами.
struct Zone {
    Rect r{};
    bool on = true;
    std::function<void()> click;
    std::function<void(float frac, bool done)> drag;  // для ползунков: доля ширины 0..1
    float hover = 0, press = 0;
    bool over = false, down = false;
};

struct Block {
    explicit Block(Host& h) : host(h) {}
    virtual ~Block() = default;

    virtual const wchar_t* page() { return L"плеер"; }  // вкладка в раскрытом виде, пусто - на всех
    virtual void pageClosed() {}            // ушли с вкладки или остров свернулся
    virtual void start() {}                 // подписаться на события (запуск и пробуждение)
    virtual void stop() {}                  // отписаться от всего (сон и выход)
    virtual void releaseGfx() {}            // выбросить картинки видеокарты

    virtual void powerChanged() {}          // зарядку подключили или отключили

    virtual float panelHeight() { return 0; }          // высота в раскрытом виде, 0 - не показывать
    virtual void layout(Rect) {}                       // расставить zones
    virtual void drawPanel(Rect, float /*alpha*/) {}
    virtual float chipWidth(Side) { return 0; }        // ширина в свёрнутом виде, 0 - не показывать
    virtual void drawChip(Side, Rect, float /*alpha*/) {}

    virtual bool step(float /*dt*/) { return false; }  // свои анимации: true, пока движется
    virtual UINT tick(bool /*open*/) { return 0; }     // через сколько мс нужен следующий кадр, 0 - не нужен
    virtual void onTick() { host.animate(); }          // время из tick() вышло, перерисуйте что нужно
    virtual bool wheel(int /*delta*/) { return false; }

    Host& host;
    std::vector<Zone> zones;
    ULONGLONG due = 0;                      // служебное: когда звать onTick
};

using BlockFactory = std::function<std::unique_ptr<Block>(Host&)>;
std::map<std::wstring, BlockFactory>& blockRegistry();
struct BlockRegistrar {
    BlockRegistrar(const wchar_t* n, BlockFactory f) { blockRegistry()[n] = std::move(f); }
};
#define REGISTER_BLOCK(name, Cls) \
    static BlockRegistrar reg_##name(L## #name, [](Host& h) { return std::unique_ptr<Block>(new Cls(h)); });
