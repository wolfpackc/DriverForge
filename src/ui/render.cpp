#include "render.h"
#include <cmath>

Renderer G;
Theme T;

void SetTheme(bool dark) {
    T.dark = dark;
    if (dark) {
        T.bg = 0x07090D; T.bg2 = 0x0A0D12; T.panel = 0x0D1117; T.panel2 = 0x111620; T.raised = 0x161C27; T.border = 0x1C2330; T.borderHi = 0x2A3446;
        T.text = 0xC9D1D9; T.textHi = 0xF4F7FA; T.dim = 0x7D8796; T.faint = 0x4A5464; T.accent = 0x2BFF88; T.accentDim = 0x1B8F55; T.link = 0x5AB0FF;
        T.warn = 0xFFC640; T.danger = 0xFF4D6D; T.ok = 0x3DDC97; T.sel = 0x3A2310; T.grid = 0x141A24; T.shadow = 0x000000;
        T.accent = 0xFF9F43; T.accentDim = 0x9A5A22; T.link = 0x5AB0FF;
        T.kw = 0xFF7AB6; T.type = 0x56D4E8; T.str = 0xA6E22E; T.num = 0xC39BFF; T.cmt = 0x5C6878; T.mac = 0xFFC640; T.api = 0x7AB8FF; T.fn = 0xF4F7FA;
    } else {
        T.bg = 0xF3F5F8; T.bg2 = 0xECEFF4; T.panel = 0xFFFFFF; T.panel2 = 0xF7F9FB; T.raised = 0xFFFFFF; T.border = 0xDCE1E8; T.borderHi = 0xC2CAD6;
        T.text = 0x1F2733; T.textHi = 0x0A0E14; T.dim = 0x5F6B7A; T.faint = 0x9AA4B2; T.accent = 0x00A85A; T.accentDim = 0x7FD3A9; T.link = 0x1769D2;
        T.warn = 0xB86E00; T.danger = 0xD3264A; T.ok = 0x0F9D58; T.sel = 0xFFE7CF; T.grid = 0xE3E7ED; T.shadow = 0x5A6B80;
        T.accent = 0xD9650B; T.accentDim = 0xF3B47A; T.link = 0x1769D2;
        T.kw = 0xB0207A; T.type = 0x0B7C93; T.str = 0x3D7A0E; T.num = 0x7A3FD1; T.cmt = 0x8A94A3; T.mac = 0x9A5B00; T.api = 0x1F5FBF; T.fn = 0x0A0E14;
    }
}
u32 Mix(u32 a, u32 b, float t) {
    auto ch = [&](int s) { float x = ((a >> s) & 0xFF) * (1 - t) + ((b >> s) & 0xFF) * t; return ((u32)clampv(x, 0.f, 255.f)) << s; };
    return ch(16) | ch(8) | ch(0);
}

static bool hasFamily(IDWriteFactory* dw, const wchar_t* name) {
    IDWriteFontCollection* c = nullptr; if (FAILED(dw->GetSystemFontCollection(&c, FALSE)) || !c) return false;
    UINT32 i = 0; BOOL ex = FALSE; c->FindFamilyName(name, &i, &ex); c->Release(); return ex != FALSE;
}

bool Renderer::Init(HWND h) {
    hwnd = h;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &fac))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dw))) return false;
    auto pick = [&](std::initializer_list<const wchar_t*> l) { for (auto f : l) if (hasFamily(dw, f)) return std::wstring(f); return std::wstring(*l.begin()); };
    iconFamily = pick({ L"Segoe Fluent Icons", L"Segoe MDL2 Assets" });
    monoFamily = pick({ L"Cascadia Mono", L"Cascadia Code", L"Consolas", L"Courier New", L"DejaVu Sans Mono", L"Liberation Mono" });
    sansFamily = pick({ L"Segoe UI Variable Text", L"Segoe UI", L"Tahoma", L"Arial", L"DejaVu Sans", L"Liberation Sans", L"Inter" });
    CreateFormats();
    return EnsureTarget();
}
void Renderer::CreateFormats() {
    auto mk = [&](int i, const std::wstring& fam, float sz, DWRITE_FONT_WEIGHT w, bool wrap) {
        if (fmt[i]) fmt[i]->Release();
        dw->CreateTextFormat(fam.c_str(), nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sz, L"es-es", &fmt[i]);
        fmt[i]->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        if (!wrap) {
            if (!ellipsis[i]) dw->CreateEllipsisTrimmingSign(fmt[i], &ellipsis[i]);
            DWRITE_TRIMMING tr{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
            fmt[i]->SetTrimming(&tr, ellipsis[i]);
        }
    };
    mk(F_SANS, sansFamily, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, false);
    mk(F_SANS_B, sansFamily, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, false);
    mk(F_SANS_S, sansFamily, 11.f, DWRITE_FONT_WEIGHT_NORMAL, false);
    mk(F_TITLE, sansFamily, 14.f, DWRITE_FONT_WEIGHT_BOLD, false);
    mk(F_H1, sansFamily, 20.f, DWRITE_FONT_WEIGHT_BOLD, false);
    mk(F_MONO, monoFamily, 12.f, DWRITE_FONT_WEIGHT_NORMAL, false);
    mk(F_MONO_S, monoFamily, 10.5f, DWRITE_FONT_WEIGHT_NORMAL, false);
    mk(F_MONO_B, monoFamily, 12.f, DWRITE_FONT_WEIGHT_BOLD, false);
    mk(F_ICON, iconFamily, 14.f, DWRITE_FONT_WEIGHT_NORMAL, false);
    mk(F_ICON_S, iconFamily, 11.f, DWRITE_FONT_WEIGHT_NORMAL, false);
    mk(F_ICON_L, iconFamily, 36.f, DWRITE_FONT_WEIGHT_NORMAL, false);
    mk(F_WRAP, sansFamily, 12.f, DWRITE_FONT_WEIGHT_NORMAL, true);
    mk(F_WRAP_MONO, monoFamily, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, true);
    mk(F_CODE, monoFamily, codeSize, DWRITE_FONT_WEIGHT_NORMAL, false);
    mk(F_CODE_B, monoFamily, codeSize, DWRITE_FONT_WEIGHT_BOLD, false);
    mk(F_CODE_I, monoFamily, codeSize, DWRITE_FONT_WEIGHT_NORMAL, false);
    mk(F_HUGE, sansFamily, 120.f, DWRITE_FONT_WEIGHT_LIGHT, false);
    mk(F_BSOD, sansFamily, 26.f, DWRITE_FONT_WEIGHT_LIGHT, true);
    mk(F_BSOD_S, sansFamily, 15.f, DWRITE_FONT_WEIGHT_NORMAL, true);
}
bool Renderer::EnsureTarget() {
    if (hrt) return true;
    RECT rc; GetClientRect(hwnd, &rc);
    UINT dpi = GetDpiForWindow(hwnd); if (!dpi) dpi = 96;
    dpiScale = dpi / 96.f;
    D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), (float)dpi, (float)dpi);
    if (FAILED(fac->CreateHwndRenderTarget(p, D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(rc.right, rc.bottom)), &hrt))) return false;
    hrt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    rt = hrt;
    rt->CreateSolidColorBrush(Col(0xFFFFFF), &br);
    return true;
}
void Renderer::Resize(UINT w, UINT h) {
    if (hrt) {
        hrt->Resize(D2D1::SizeU(w, h));
        UINT dpi = GetDpiForWindow(hwnd); if (dpi) { dpiScale = dpi / 96.f; hrt->SetDpi((float)dpi, (float)dpi); }
    }
}
void Renderer::Discard() {
    clearCache();
    if (br) { br->Release(); br = nullptr; }
    if (hrt) { hrt->Release(); hrt = nullptr; rt = nullptr; }
}
void Renderer::clearCache() { for (auto& p : cache) p.second->Release(); cache.clear(); }

IDWriteTextLayout* Renderer::layout(const std::wstring& s, Font f, float w, float h) {
    LKey k{ s, f, (int)w, (int)h };
    auto it = cache.find(k);
    if (it != cache.end()) return it->second;
    if (cache.size() > 6000) clearCache();
    IDWriteTextLayout* l = nullptr;
    dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), fmt[f], std::max(1.f, w), std::max(1.f, h), &l);
    if (l) cache.emplace(std::move(k), l);
    return l;
}
void Renderer::fill(const D2D1_RECT_F& r, u32 c, float a) { br->SetColor(Col(c, a)); rt->FillRectangle(r, br); }
void Renderer::rfill(const D2D1_RECT_F& r, float rad, u32 c, float a) { br->SetColor(Col(c, a)); rt->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), br); }
void Renderer::rstroke(const D2D1_RECT_F& r, float rad, u32 c, float a, float w) { br->SetColor(Col(c, a)); rt->DrawRoundedRectangle(D2D1::RoundedRect(r, rad, rad), br, w); }
void Renderer::stroke(const D2D1_RECT_F& r, u32 c, float a, float w) { br->SetColor(Col(c, a)); rt->DrawRectangle(r, br, w); }
void Renderer::line(float x1, float y1, float x2, float y2, u32 c, float a, float w) { br->SetColor(Col(c, a)); rt->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), br, w); }
void Renderer::circle(float cx, float cy, float r, u32 c, float a, bool filled, float w) {
    br->SetColor(Col(c, a)); auto e = D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r);
    if (filled) rt->FillEllipse(e, br); else rt->DrawEllipse(e, br, w);
}
void Renderer::text(const std::wstring& s, const D2D1_RECT_F& r, Font f, u32 c, float a, int align, bool vcenter) {
    if (s.empty() || r.right <= r.left) return;
    auto l = layout(s, f, r.right - r.left, r.bottom - r.top);
    if (!l) return;
    l->SetTextAlignment(align == AL_CENTER ? DWRITE_TEXT_ALIGNMENT_CENTER : align == AL_RIGHT ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
    l->SetParagraphAlignment(vcenter ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER : DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    br->SetColor(Col(c, a));
    rt->DrawTextLayout(D2D1::Point2F(r.left, r.top), l, br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void Renderer::icon(wchar_t g, const D2D1_RECT_F& r, u32 c, float a, Font f) { text(std::wstring(1, g), r, f, c, a, AL_CENTER, true); }
float Renderer::measure(const std::wstring& s, Font f, float maxW) {
    if (s.empty()) return 0;
    auto l = layout(s, f, maxW, 40);
    DWRITE_TEXT_METRICS m{}; if (l) l->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}
float Renderer::measureWrapH(const std::wstring& s, Font f, float w) {
    auto l = layout(s, f, w, 4000);
    DWRITE_TEXT_METRICS m{}; if (l) l->GetMetrics(&m);
    return m.height;
}
void Renderer::bezier(float x1, float y1, float cx1, float cy1, float cx2, float cy2, float x2, float y2, u32 c, float a, float w, bool arrow) {
    ID2D1PathGeometry* g = nullptr; ID2D1GeometrySink* s = nullptr;
    if (FAILED(fac->CreatePathGeometry(&g))) return;
    g->Open(&s);
    s->BeginFigure(D2D1::Point2F(x1, y1), D2D1_FIGURE_BEGIN_HOLLOW);
    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(cx1, cy1), D2D1::Point2F(cx2, cy2), D2D1::Point2F(x2, y2)));
    s->EndFigure(D2D1_FIGURE_END_OPEN); s->Close(); s->Release();
    br->SetColor(Col(c, a)); rt->DrawGeometry(g, br, w); g->Release();
    if (arrow) {
        float dx = x2 - cx2, dy = y2 - cy2, len = sqrtf(dx * dx + dy * dy); if (len < 0.01f) { dx = 1; dy = 0; len = 1; }
        dx /= len; dy /= len; float sz = 6 + w;
        ID2D1PathGeometry* t = nullptr; ID2D1GeometrySink* ts = nullptr;
        fac->CreatePathGeometry(&t); t->Open(&ts);
        ts->BeginFigure(D2D1::Point2F(x2, y2), D2D1_FIGURE_BEGIN_FILLED);
        ts->AddLine(D2D1::Point2F(x2 - dx * sz - dy * sz * 0.55f, y2 - dy * sz + dx * sz * 0.55f));
        ts->AddLine(D2D1::Point2F(x2 - dx * sz + dy * sz * 0.55f, y2 - dy * sz - dx * sz * 0.55f));
        ts->EndFigure(D2D1_FIGURE_END_CLOSED); ts->Close(); ts->Release();
        rt->FillGeometry(t, br); t->Release();
    }
}
void Renderer::push(const D2D1_RECT_F& c) { rt->PushAxisAlignedClip(c, D2D1_ANTIALIAS_MODE_ALIASED); }
void Renderer::pop() { rt->PopAxisAlignedClip(); }
void Renderer::setXform(const D2D1_MATRIX_3X2_F& m) { rt->SetTransform(m); }
void Renderer::resetXform() { rt->SetTransform(D2D1::Matrix3x2F::Identity()); }
