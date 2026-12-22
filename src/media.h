// Системные медиасессии Windows (SMTC). Вся работа идёт в фоновом потоке по событиям.
#pragma once
#include "common.h"

struct Art {
    static constexpr UINT kSize = 192, kGlow = 12;
    std::vector<BYTE> px;    // kSize x kSize, BGRA premultiplied
    std::vector<BYTE> glow;  // kGlow x kGlow, размытая копия
    UINT64 hash = 0;
    ColorF tint{0, 0, 0, 0};  // яркий цвет обложки для кнопки и полосок; a = 0 - обложка серая, остаётся свой зелёный
};

struct MediaState {
    bool has = false, playing = false, canNext = false, canPrev = false, canSeek = false;
    std::wstring app, title, artist;
    double pos = 0, end = 0, rate = 1;
    ULONGLONG stamp = 0;     // GetTickCount64 в момент чтения pos
    std::shared_ptr<Art> art;

    bool yandex() const {     // приложение Яндекс Музыка, а не Яндекс Браузер
        std::wstring a = app;
        CharLowerW(a.data());
        return a.find(L"yandex") != std::wstring::npos && a.find(L"music") != std::wstring::npos;
    }
    double now() const {
        double p = pos + (playing ? (GetTickCount64() - stamp) / 1000.0 * rate : 0);
        return end > 0 ? std::min(p, end) : p;
    }
};

// Разовый вопрос: играет ли сейчас что-то этот браузер (exe в нижнем регистре). Ответ приходит из фонового потока.
void browserPlaying(const std::wstring& exe, std::function<void(bool)> answer);

class Media {
public:
    using Callback = std::function<void(const MediaState&)>;
    explicit Media(Callback cb);   // cb зовётся из фонового потока
    ~Media();
    enum Mode { Yandex, Music, Any };
    void start(Mode m);
    void stop();                   // отписка от всех событий
    void toggle();
    void next();
    void prev();
    void seek(double sec);
private:
    struct Impl;
    std::shared_ptr<Impl> p_;
};
