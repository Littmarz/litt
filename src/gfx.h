// Тонкая обёртка над Direct2D + DirectComposition.
#pragma once
#include "common.h"

enum class Align { Left, Center, Right };
enum class Icon { Play, Pause, Next, Prev, Volume, VolumeLow, Mute, Bolt, Note, Left, Right, Plus, Minus, Cross, Check, Headphones, Device };

class Gfx {
public:
    bool create(HWND hwnd, UINT w, UINT h, bool warp);  // w,h в пикселях
    void destroy();
    bool ready() const { return (bool)dc_; }
    bool begin(float scale, const Rect* part = nullptr);  // part - перерисовать только этот прямоугольник
    HRESULT end();                                       // показывает кадр, ждёт vsync
    bool partialOk() const { return full_ >= 2; }        // оба буфера уже содержат целый кадр
#ifdef LITT_LAB
    double presentMs = 0;                                // замеры пробной сборки: сколько ушло на Present
    double beginMs = 0;                                  // и на ожидание свободного буфера в begin
    int misses = 0;                                      // сколько раз раскладку текста пришлось строить заново
#endif

    void text(const std::wstring& s, Rect r, float size, ColorF c, Align a = Align::Left,
              const wchar_t* font = theme::ui, int weight = 400);
    float textWidth(const std::wstring& s, float size, const wchar_t* font = theme::ui, int weight = 400);
    // Абзац с переносом строк: рисуется в r, сдвинутый вверх на scroll, и обрезается по r. Возвращает высоту всего текста.
    float paragraph(const std::wstring& s, Rect r, float size, ColorF c, float scroll = 0, int weight = 400, bool center = false);
    float paragraphHeight(const std::wstring& s, float size, float w, int weight = 400, bool center = false);
    Rect caret(const std::wstring& s, float size, float w, size_t pos);   // где в абзаце стоит курсор, от его левого верхнего угла
    void fill(Rect r, float radius, ColorF c);
    void stroke(Rect r, float radius, ColorF c, float w = 1.f);
    void circle(float x, float y, float r, ColorF c);
    void ring(float x, float y, float r, float from, float to, ColorF c, float w);  // доли оборота 0..1
    void icon(Icon i, float cx, float cy, float size, ColorF c);
    void icon(const char* path, float cx, float cy, float size, ColorF c, float w = 1.7f);   // контурный, из glyph.h
    void image(ID2D1Bitmap1* b, Rect r, float radius, float alpha);
    void glow(ID2D1Bitmap1* b, Rect r, float alpha);     // размытая подсветка с растворением вниз и вбок
    void pushClip(Rect r, float radius, float alpha = 1.f);
    void popClip();
    ComPtr<ID2D1Bitmap1> bitmap(UINT w, UINT h, const void* bgraPremul);
    ID2D1DeviceContext* dc() { return dc_.Get(); }

    // Свёрнутый вид: все надписи на одной базовой линии y, независимо от шрифта и размера. 0 - как обычно, по центру.
    void baseline(float y) { base_ = y; }
    void nudge(float dy) { nudge_ = dy; }   // сдвиг надписей по вертикали, для смены текста
private:
    float base_ = 0, nudge_ = 0;
    struct Cached { std::wstring key; ComPtr<IDWriteTextLayout> layout; };
    IDWriteTextLayout* layout(const std::wstring& s, float size, const wchar_t* font, int weight, float w, Align a);
    IDWriteTextLayout* wrapped(const std::wstring& s, float size, float w, int weight = 400, bool center = false);
    ID2D1SolidColorBrush* brush(ColorF c);

    int full_ = 0;
    RECT dirty_{};
    bool part_ = false;
    ComPtr<ID3D11Device> d3d_;
    ComPtr<ID2D1Factory3> d2d_;
    ComPtr<ID2D1DeviceContext> dc_;
    ComPtr<IDXGISwapChain1> swap_;
    ComPtr<IDCompositionDevice> comp_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> visual_;
    ComPtr<IDWriteFactory> dw_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<ID2D1StrokeStyle> round_;
    std::vector<Cached> cache_;
    std::map<const char*, ComPtr<ID2D1PathGeometry>> paths_;
    struct Glow { ComPtr<ID2D1Bitmap1> src; float w, h; ComPtr<ID2D1Bitmap> out; };   // подсветка обложки, уже с маской
    std::vector<Glow> glows_;
};
