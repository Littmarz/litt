#include "gfx.h"

#define TRY(x) if (FAILED(x)) { destroy(); return false; }

bool Gfx::create(HWND hwnd, UINT w, UINT h, bool warp) {
    destroy();
    ComPtr<IDXGIFactory6> fac;
    TRY(CreateDXGIFactory2(0, IID_PPV_ARGS(&fac)));
    // Берём самую экономную видеокарту, чтобы не будить дискретную.
    ComPtr<IDXGIAdapter1> ad;
    if (!warp) fac->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_MINIMUM_POWER, IID_PPV_ARGS(&ad));
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED |
                       D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
    const D3D_FEATURE_LEVEL lv[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = E_FAIL;
    if (ad) hr = D3D11CreateDevice(ad.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, lv, 2, D3D11_SDK_VERSION, &d3d_, nullptr, nullptr);
    if (FAILED(hr)) hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, lv, 2, D3D11_SDK_VERSION, &d3d_, nullptr, nullptr);
    TRY(hr);
    ComPtr<IDXGIDevice1> dx;
    TRY(d3d_.As(&dx));
    dx->SetMaximumFrameLatency(1);

    D2D1_FACTORY_OPTIONS fo{};
    TRY(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory3), &fo, (void**)d2d_.GetAddressOf()));
    ComPtr<ID2D1Device2> dev;
    TRY(d2d_->CreateDevice(dx.Get(), &dev));
    TRY(dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc_));
    TRY(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)dw_.GetAddressOf()));

    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = w; d.Height = h;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    d.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    ComPtr<IDXGIFactory2> f2;
    TRY(fac.As(&f2));
    TRY(f2->CreateSwapChainForComposition(d3d_.Get(), &d, nullptr, &swap_));
    TRY(DCompositionCreateDevice(dx.Get(), IID_PPV_ARGS(&comp_)));
    TRY(comp_->CreateTargetForHwnd(hwnd, TRUE, &target_));
    TRY(comp_->CreateVisual(&visual_));
    visual_->SetContent(swap_.Get());
    target_->SetRoot(visual_.Get());
    comp_->Commit();

    TRY(dc_->CreateSolidColorBrush(theme::text, &brush_));
    d2d_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                            D2D1_LINE_JOIN_ROUND), nullptr, 0, &round_);
    dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    return true;
}

void Gfx::destroy() {
    full_ = 0;
    cache_.clear();
    glows_.clear();
    round_.Reset(); brush_.Reset(); visual_.Reset(); target_.Reset(); comp_.Reset(); swap_.Reset();
    paths_.clear(); dw_.Reset(); dc_.Reset(); d2d_.Reset(); d3d_.Reset();
}

bool Gfx::begin(float scale, const Rect* part) {
    if (!dc_) return false;
#ifdef LITT_LAB
    LARGE_INTEGER qa, qb, qf; QueryPerformanceCounter(&qa); QueryPerformanceFrequency(&qf);
#endif
    ComPtr<IDXGISurface> s;
    if (FAILED(swap_->GetBuffer(0, IID_PPV_ARGS(&s)))) return false;
    const float dpi = 96.f * scale;
    ComPtr<ID2D1Bitmap1> bmp;
    auto p = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                     D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi);
    if (FAILED(dc_->CreateBitmapFromDxgiSurface(s.Get(), &p, &bmp))) return false;
    dc_->SetTarget(bmp.Get());
#ifdef LITT_LAB
    QueryPerformanceCounter(&qb); beginMs += (qb.QuadPart - qa.QuadPart) * 1000.0 / qf.QuadPart;
#endif
    dc_->SetDpi(dpi, dpi);
    dc_->BeginDraw();
    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
    part_ = part && partialOk();
    if (part_) {
        dirty_ = {(LONG)std::floor(part->left * scale), (LONG)std::floor(part->top * scale),
                  (LONG)std::ceil(part->right * scale), (LONG)std::ceil(part->bottom * scale)};
        dc_->PushAxisAlignedClip({dirty_.left / scale, dirty_.top / scale, dirty_.right / scale, dirty_.bottom / scale}, D2D1_ANTIALIAS_MODE_ALIASED);
    }
    dc_->Clear(ColorF(0, 0, 0, 0));
    return true;
}

HRESULT Gfx::end() {
    if (part_) dc_->PopAxisAlignedClip();
    HRESULT hr = dc_->EndDraw();
    dc_->SetTarget(nullptr);
    if (FAILED(hr)) return hr;
#ifdef LITT_LAB
    LARGE_INTEGER a, b, f; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&f);
#endif
#ifdef LITT_LAB
    static const std::wstring shots = [] { wchar_t v[MAX_PATH] = L""; GetEnvironmentVariableW(L"LITT_SHOTS", v, MAX_PATH); return std::wstring(v); }();
    if (!shots.empty() && !part_) {              // каждый кадр в файл: ширина, высота, BGRA
        static int n = 0;
        ComPtr<ID3D11Texture2D> back, copy;
        ComPtr<ID3D11DeviceContext> ctx;
        D3D11_TEXTURE2D_DESC d{};
        D3D11_MAPPED_SUBRESOURCE m{};
        d3d_->GetImmediateContext(&ctx);
        if (SUCCEEDED(swap_->GetBuffer(0, IID_PPV_ARGS(&back)))) {
            back->GetDesc(&d);
            d.Usage = D3D11_USAGE_STAGING; d.BindFlags = d.MiscFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            FILE* f = nullptr;
            if (SUCCEEDED(d3d_->CreateTexture2D(&d, nullptr, &copy))) {
                ctx->CopyResource(copy.Get(), back.Get());
                if (SUCCEEDED(ctx->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m))) {
                    const UINT32 z[] = {d.Width, d.Height, GetTickCount()};
                    if (!_wfopen_s(&f, (shots + L"\\" + std::to_wstring(n++) + L".raw").c_str(), L"wb") && f) {
                        fwrite(z, 12, 1, f);
                        for (UINT y = 0; y < d.Height; ++y) fwrite((BYTE*)m.pData + y * m.RowPitch, 4, d.Width, f);
                        fclose(f);
                    }
                    ctx->Unmap(copy.Get(), 0);
                }
            }
        }
    }
#endif
    if (!part_) ++full_;
    DXGI_PRESENT_PARAMETERS pp{1, &dirty_, nullptr, nullptr};
    hr = part_ ? swap_->Present1(1, 0, &pp) : swap_->Present(1, 0);
#ifdef LITT_LAB
    QueryPerformanceCounter(&b); presentMs += (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart;
#endif
    return hr;
}

ID2D1SolidColorBrush* Gfx::brush(ColorF c) { brush_->SetColor(c); return brush_.Get(); }

IDWriteTextLayout* Gfx::layout(const std::wstring& s, float size, const wchar_t* font, int weight, float w, Align a) {
    wchar_t k[96];
    swprintf_s(k, L"|%.1f|%s|%d|%.0f|%d", size, font, weight, w, (int)a);
    std::wstring key = s + k;
    for (size_t i = 0; i < cache_.size(); ++i)
        if (cache_[i].key == key) {
            if (i) std::rotate(cache_.begin(), cache_.begin() + i, cache_.begin() + i + 1);
            return cache_[0].layout.Get();
        }
#ifdef LITT_LAB
    ++misses;
#endif
    ComPtr<IDWriteTextFormat> f;
    if (FAILED(dw_->CreateTextFormat(font, nullptr, (DWRITE_FONT_WEIGHT)weight, DWRITE_FONT_STYLE_NORMAL,
                                     DWRITE_FONT_STRETCH_NORMAL, size, L"ru-ru", &f))) return nullptr;
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    f->SetTextAlignment(a == Align::Left ? DWRITE_TEXT_ALIGNMENT_LEADING : a == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_TRAILING);
    DWRITE_TRIMMING tr{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    ComPtr<IDWriteInlineObject> dots;
    dw_->CreateEllipsisTrimmingSign(f.Get(), &dots);
    f->SetTrimming(&tr, dots.Get());
    ComPtr<IDWriteTextLayout> l;
    if (FAILED(dw_->CreateTextLayout(s.c_str(), (UINT32)s.size(), f.Get(), std::max(w, 0.f), size * 1.6f, &l))) return nullptr;
    if (cache_.size() >= 32) cache_.pop_back();
    cache_.insert(cache_.begin(), {key, l});
    return cache_[0].layout.Get();
}

void Gfx::text(const std::wstring& s, Rect r, float size, ColorF c, Align a, const wchar_t* font, int weight) {
    if (s.empty() || c.a <= 0.003f || width(r) < 2) return;
    if (auto* l = layout(s, size, font, weight, width(r), a)) {
        float y = (r.top + r.bottom - size * 1.6f) / 2;
        if (base_) {        // строка в рамке высотой size*1.6 стоит по центру: её базовая линия - на base_
            DWRITE_LINE_METRICS lm{};
            UINT32 n = 0;
            if (SUCCEEDED(l->GetLineMetrics(&lm, 1, &n)) && n) y = base_ - ((size * 1.6f - lm.height) / 2 + lm.baseline);
        }
        dc_->DrawTextLayout({r.left, y + nudge_}, l, brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    }
}

IDWriteTextLayout* Gfx::wrapped(const std::wstring& s, float size, float w, int weight, bool center) {
    wchar_t k[64];
    swprintf_s(k, L"|wrap|%.1f|%.0f|%d|%d", size, w, weight, (int)center);
    const std::wstring key = s + k;
    for (size_t i = 0; i < cache_.size(); ++i)
        if (cache_[i].key == key) {
            if (i) std::rotate(cache_.begin(), cache_.begin() + i, cache_.begin() + i + 1);
            return cache_[0].layout.Get();
        }
#ifdef LITT_LAB
    ++misses;
#endif
    ComPtr<IDWriteTextFormat> f;
    if (!dw_ || FAILED(dw_->CreateTextFormat(theme::ui, nullptr, (DWRITE_FONT_WEIGHT)weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, size, L"ru-ru", &f))) return nullptr;
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
    if (center) f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);    // длинное слово без пробелов тоже переносится
    f->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, size * 1.45f, size * 1.12f);
    ComPtr<IDWriteTextLayout> l;
    if (FAILED(dw_->CreateTextLayout(s.c_str(), (UINT32)s.size(), f.Get(), std::max(w, 1.f), 100000, &l))) return nullptr;
    if (cache_.size() >= 32) cache_.pop_back();
    cache_.insert(cache_.begin(), {key, l});
    return l.Get();
}
float Gfx::paragraph(const std::wstring& s, Rect r, float size, ColorF c, float scroll, int weight, bool center) {
    auto* l = wrapped(s, size, width(r), weight, center);
    if (!l) return 0;
    DWRITE_TEXT_METRICS m{};
    l->GetMetrics(&m);
    if (c.a > .003f && !s.empty()) {
        dc_->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
        dc_->DrawTextLayout({r.left, r.top - scroll}, l, brush(c), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        dc_->PopAxisAlignedClip();
    }
    return std::ceil(m.height);
}
float Gfx::paragraphHeight(const std::wstring& s, float size, float w, int weight, bool center) {
    DWRITE_TEXT_METRICS m{};
    if (auto* l = wrapped(s, size, w, weight, center)) l->GetMetrics(&m);
    return std::ceil(std::max(m.height, size * 1.45f));
}
Rect Gfx::caret(const std::wstring& s, float size, float w, size_t pos) {
    auto* l = wrapped(s, size, w);
    FLOAT x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS h{};
    if (l) l->HitTestTextPosition((UINT32)std::min(pos, s.size()), FALSE, &x, &y, &h);
    const float lh = size * 1.45f;
    return {x, y, x + 1.5f, y + (h.height > 0 ? h.height : lh)};
}

float Gfx::textWidth(const std::wstring& s, float size, const wchar_t* font, int weight) {
    DWRITE_TEXT_METRICS m{};
    if (!dw_) return 0;
    if (auto* l = layout(s, size, font, weight, 4000, Align::Left)) l->GetMetrics(&m);
    return std::ceil(m.widthIncludingTrailingWhitespace);
}

void Gfx::fill(Rect r, float rad, ColorF c) {
    if (c.a > 0.003f) dc_->FillRoundedRectangle({r, rad, rad}, brush(c));
}
void Gfx::stroke(Rect r, float rad, ColorF c, float w) {
    if (c.a > 0.003f) dc_->DrawRoundedRectangle({r, rad, rad}, brush(c), w);
}
void Gfx::circle(float x, float y, float r, ColorF c) {
    if (c.a > 0.003f) dc_->FillEllipse({{x, y}, r, r}, brush(c));
}

void Gfx::ring(float x, float y, float r, float from, float to, ColorF c, float w) {
    if (to - from <= 0.001f) return;
    if (to - from >= 0.999f) { dc_->DrawEllipse({{x, y}, r, r}, brush(c), w); return; }
    auto pt = [&](float t) { float a = t * 6.28318f - 1.5708f; return D2D1::Point2F(x + std::cos(a) * r, y + std::sin(a) * r); };
    ComPtr<ID2D1PathGeometry> g; ComPtr<ID2D1GeometrySink> s;
    if (FAILED(d2d_->CreatePathGeometry(&g)) || FAILED(g->Open(&s))) return;
    s->BeginFigure(pt(from), D2D1_FIGURE_BEGIN_HOLLOW);
    s->AddArc({pt(to), {r, r}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, to - from > 0.5f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
    s->EndFigure(D2D1_FIGURE_END_OPEN);
    s->Close();
    dc_->DrawGeometry(g.Get(), brush(c), w, round_.Get());
}

void Gfx::image(ID2D1Bitmap1* b, Rect r, float rad, float alpha) {
    if (!b || alpha <= 0.003f) return;
    const auto sz = b->GetSize();
    // Обрезка по центру до пропорций прямоугольника.
    const float k = std::max(width(r) / sz.width, height(r) / sz.height);
    ComPtr<ID2D1BitmapBrush1> br;
    auto bp = D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    auto m = D2D1::Matrix3x2F::Scale(k, k) *
             D2D1::Matrix3x2F::Translation((r.left + r.right - sz.width * k) / 2, (r.top + r.bottom - sz.height * k) / 2);
    auto pp = D2D1::BrushProperties(alpha, m);
    if (SUCCEEDED(dc_->CreateBitmapBrush(b, &bp, &pp, &br))) dc_->FillRoundedRectangle({r, rad, rad}, br.Get());
}

void Gfx::glow(ID2D1Bitmap1* b, Rect r, float alpha) {
    if (!b || alpha <= 0.003f) return;
#ifdef LITT_LAB
    static const bool off = GetEnvironmentVariableW(L"LITT_NO_GLOW", nullptr, 0) > 0;   // опыт: без подсветки обложки
    if (off) return;
#endif
    // Обложка с маской рисуется один раз на трек и размер, дальше в кадре - готовый битмап с нужной прозрачностью.
    // Слой с маской на каждом кадре при программной отрисовке стоил ~1,2 мс процессора на кадр.
    const float w = width(r), h = height(r);
    auto it = std::find_if(glows_.begin(), glows_.end(), [&](const Glow& g) { return g.src.Get() == b && g.w == w && g.h == h; });
    if (it == glows_.end()) {
        Glow g{b, w, h, nullptr};
        ComPtr<ID2D1BitmapRenderTarget> rt;
        if (FAILED(dc_->CreateCompatibleRenderTarget({w, h}, &rt))) return;
        const D2D1_GRADIENT_STOP st[] = {{0.f, ColorF(0, 0, 0, 1.f)}, {1.f, ColorF(0, 0, 0, 0.f)}};
        ComPtr<ID2D1GradientStopCollection> col;
        ComPtr<ID2D1RadialGradientBrush> mask;
        if (FAILED(rt->CreateGradientStopCollection(st, 2, &col))) return;
        rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({h * .35f, h * .35f}, {0, 0}, w * .85f, h * .64f), col.Get(), &mask);
        if (!mask) return;
        rt->BeginDraw();
        rt->Clear(ColorF(0, 0, 0, 0));
        rt->PushLayer(D2D1::LayerParameters({0, 0, w, h}, nullptr, D2D1_ANTIALIAS_MODE_ALIASED, D2D1::Matrix3x2F::Identity(), 1.f, mask.Get()), nullptr);
        rt->DrawBitmap(b, {0, 0, w, h}, 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        rt->PopLayer();
        if (FAILED(rt->EndDraw()) || FAILED(rt->GetBitmap(&g.out))) return;
        if (glows_.size() >= 2) glows_.erase(glows_.begin());   // нужны только старый и новый трек
        glows_.push_back(std::move(g));
        it = glows_.end() - 1;
    }
    dc_->DrawBitmap(it->out.Get(), r, alpha, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

void Gfx::pushClip(Rect r, float rad, float alpha) {
    ComPtr<ID2D1RoundedRectangleGeometry> g;
    d2d_->CreateRoundedRectangleGeometry({r, rad, rad}, &g);
    dc_->PushLayer(D2D1::LayerParameters(r, g.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::Matrix3x2F::Identity(), alpha), nullptr);
}
void Gfx::popClip() { dc_->PopLayer(); }

ComPtr<ID2D1Bitmap1> Gfx::bitmap(UINT w, UINT h, const void* px) {
    ComPtr<ID2D1Bitmap1> b;
    if (dc_ && w && h)
        dc_->CreateBitmap({w, h}, px, w * 4, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,
                          D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &b);
    return b;
}

// Иконки рисуются векторами в квадрате size x size, поэтому чёткие при любом DPI.
// ---- Разбор строки SVG: ровно те команды, что есть в glyph.h ----
static void svg(const char* s, ID2D1GeometrySink* k) {
    float x = 0, y = 0, sx = 0, sy = 0, hx = 0, hy = 0;     // h - вторая опора прошлой кривой, для «s»
    bool open = false;
    char cmd = 0;
    auto skip = [&] { while (*s == ' ' || *s == ',') ++s; };
    auto num = [&] {            // «6-6» и «0 0 1 20» - числа могут идти без пробела
        skip();
        float sign = 1, v = 0, f = .1f;
        if (*s == '-') { sign = -1; ++s; }
        while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
        if (*s == '.') for (++s; *s >= '0' && *s <= '9'; f *= .1f) v += (*s++ - '0') * f;
        return v * sign;
    };
    auto start = [&] { if (!open) { k->BeginFigure({x, y}, D2D1_FIGURE_BEGIN_FILLED); sx = x; sy = y; open = true; } };
    for (skip(); *s; skip()) {
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z')) cmd = *s++;
        const bool rel = cmd >= 'a';
        const float ox = rel ? x : 0, oy = rel ? y : 0;
        switch (cmd | 32) {
        case 'm':
            if (open) { k->EndFigure(D2D1_FIGURE_END_OPEN); open = false; }
            x = ox + num(); y = oy + num();
            cmd = rel ? 'l' : 'L';
            break;
        case 'l': start(); x = ox + num(); y = oy + num(); k->AddLine({x, y}); break;
        case 'h': start(); x = ox + num(); k->AddLine({x, y}); break;
        case 'v': start(); y = oy + num(); k->AddLine({x, y}); break;
        case 'a': {
            start();
            const float rx = num(), ry = num(), rot = num();
            const bool big = num() != 0, cw = num() != 0;
            x = ox + num(); y = oy + num();
            k->AddArc({{x, y}, {rx, ry}, rot, cw ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, big ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
            break;
        }
        case 'c': case 's': {
            start();
            D2D1_POINT_2F a{2 * x - hx, 2 * y - hy}, b;
            if ((cmd | 32) == 'c') { a.x = ox + num(); a.y = oy + num(); }
            b.x = ox + num(); b.y = oy + num();
            x = ox + num(); y = oy + num();
            k->AddBezier({a, b, {x, y}});
            hx = b.x; hy = b.y;
            break;
        }
        case 'z': if (open) { k->EndFigure(D2D1_FIGURE_END_CLOSED); open = false; } x = sx; y = sy; break;
        default: if (open) k->EndFigure(D2D1_FIGURE_END_OPEN); return;
        }
        if ((cmd | 32) != 'c' && (cmd | 32) != 's') { hx = x; hy = y; }
    }
    if (open) k->EndFigure(D2D1_FIGURE_END_OPEN);
}

void Gfx::icon(const char* path, float cx, float cy, float size, ColorF c, float w) {
    if (c.a <= .003f) return;
    auto& g = paths_[path];
    if (!g) {
        ComPtr<ID2D1GeometrySink> s;
        if (FAILED(d2d_->CreatePathGeometry(&g)) || FAILED(g->Open(&s))) { g.Reset(); return; }
        svg(path, s.Get());
        s->Close();
    }
    D2D1_MATRIX_3X2_F was;
    dc_->GetTransform(&was);
    const float u = size / 24;
    dc_->SetTransform(D2D1::Matrix3x2F(u, 0, 0, u, cx - size / 2, cy - size / 2) * *(D2D1::Matrix3x2F*)&was);
    dc_->DrawGeometry(g.Get(), brush(c), w, round_.Get());
    dc_->SetTransform(was);
}
void Gfx::icon(Icon i, float cx, float cy, float size, ColorF c) {
    if (c.a <= 0.003f) return;
    const float u = size / 24.f;  // сетка 24x24, центр в (12,12)
    auto P = [&](float x, float y) { return D2D1::Point2F(cx + (x - 12) * u, cy + (y - 12) * u); };
    auto R = [&](float x, float y, float w, float h, float r) { auto a = P(x, y); fill(rectWH(a.x, a.y, w * u, h * u), r * u, c); };
    auto poly = [&](std::initializer_list<D2D1_POINT_2F> pts) {
        ComPtr<ID2D1PathGeometry> g; ComPtr<ID2D1GeometrySink> s;
        if (FAILED(d2d_->CreatePathGeometry(&g)) || FAILED(g->Open(&s))) return;
        auto it = pts.begin();
        s->BeginFigure(*it++, D2D1_FIGURE_BEGIN_FILLED);
        for (; it != pts.end(); ++it) s->AddLine(*it);
        s->EndFigure(D2D1_FIGURE_END_CLOSED);
        s->Close();
        dc_->FillGeometry(g.Get(), brush(c));
        dc_->DrawGeometry(g.Get(), brush(c), 1.6f * u, round_.Get());  // скругляет углы
    };
    auto arc = [&](float x, float y, float r) {
        ComPtr<ID2D1PathGeometry> g; ComPtr<ID2D1GeometrySink> s;
        if (FAILED(d2d_->CreatePathGeometry(&g)) || FAILED(g->Open(&s))) return;
        s->BeginFigure(P(x + r * .64f, y - r * .77f), D2D1_FIGURE_BEGIN_HOLLOW);
        s->AddArc({P(x + r * .64f, y + r * .77f), {r * u, r * u}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
        s->EndFigure(D2D1_FIGURE_END_OPEN); s->Close();
        dc_->DrawGeometry(g.Get(), brush(c), 1.7f * u, round_.Get());
    };
    auto path = [&](std::initializer_list<D2D1_POINT_2F> p) {
        for (auto a = p.begin(), b = a + 1; b != p.end(); ++a, ++b) dc_->DrawLine(*a, *b, brush(c), 2.f * u, round_.Get());
    };
    switch (i) {
    case Icon::Left: path({P(14, 7), P(9, 12), P(14, 17)}); break;
    case Icon::Right: path({P(10, 7), P(15, 12), P(10, 17)}); break;
    case Icon::Plus: path({P(12, 6), P(12, 18)}); path({P(6, 12), P(18, 12)}); break;
    case Icon::Minus: path({P(6, 12), P(18, 12)}); break;
    case Icon::Cross: path({P(7, 7), P(17, 17)}); path({P(17, 7), P(7, 17)}); break;
    case Icon::Check: path({P(6, 12.5f), P(10.5f, 17), P(18, 8)}); break;
    case Icon::Play: poly({P(8, 5.5f), P(19, 12), P(8, 18.5f)}); break;
    case Icon::Pause: R(6.5f, 5, 4, 14, 1.4f); R(13.5f, 5, 4, 14, 1.4f); break;
    case Icon::Next: poly({P(6, 6.5f), P(14.5f, 12), P(6, 17.5f)}); R(16.5f, 5.7f, 2.4f, 12.6f, 1.1f); break;
    case Icon::Prev: poly({P(18, 6.5f), P(9.5f, 12), P(18, 17.5f)}); R(5.1f, 5.7f, 2.4f, 12.6f, 1.1f); break;
    case Icon::Volume: case Icon::VolumeLow: case Icon::Mute:
        poly({P(3.5f, 9.5f), P(6.5f, 9.5f), P(10.5f, 6), P(10.5f, 18), P(6.5f, 14.5f), P(3.5f, 14.5f)});
        if (i != Icon::Mute) arc(10.5f, 12, 5);
        if (i == Icon::Volume) arc(10.5f, 12, 9);
        if (i == Icon::Mute) {
            dc_->DrawLine(P(15, 9.5f), P(20, 14.5f), brush(c), 1.7f * u, round_.Get());
            dc_->DrawLine(P(20, 9.5f), P(15, 14.5f), brush(c), 1.7f * u, round_.Get());
        }
        break;
    case Icon::Bolt: poly({P(13.5f, 4), P(7, 13), P(11.3f, 13), P(10.5f, 20), P(17, 11), P(12.7f, 11)}); break;
    case Icon::Headphones: {
        ComPtr<ID2D1PathGeometry> g; ComPtr<ID2D1GeometrySink> s;
        if (SUCCEEDED(d2d_->CreatePathGeometry(&g)) && SUCCEEDED(g->Open(&s))) {
            s->BeginFigure(P(5, 14), D2D1_FIGURE_BEGIN_HOLLOW);
            s->AddArc({P(19, 14), {7 * u, 7 * u}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE});
            s->EndFigure(D2D1_FIGURE_END_OPEN); s->Close();
            dc_->DrawGeometry(g.Get(), brush(c), 2.f * u, round_.Get());
        }
        R(3.5f, 13, 4.5f, 7, 2); R(16, 13, 4.5f, 7, 2);
        break;
    }
    case Icon::Device: R(7, 4, 10, 16, 4); break;
    case Icon::Note:
        circle(P(8.5f, 17).x, P(8.5f, 17).y, 2.7f * u, c); circle(P(17, 15).x, P(17, 15).y, 2.7f * u, c);
        dc_->DrawLine(P(10.5f, 17), P(10.5f, 7), brush(c), 1.6f * u, round_.Get());
        dc_->DrawLine(P(19, 15), P(19, 5), brush(c), 1.6f * u, round_.Get());
        dc_->DrawLine(P(10.5f, 7), P(19, 5), brush(c), 2.4f * u, round_.Get());
        break;
    }
}
