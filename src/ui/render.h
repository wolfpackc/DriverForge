#pragma once
#include "base.h"
#include <d2d1.h>
#include <dwrite.h>

struct Theme {
    bool dark = true;
    u32 bg, bg2, panel, panel2, raised, border, borderHi, text, textHi, dim, faint, accent, accentDim, link, warn, danger, ok, sel, grid, shadow; u32 kw, type, str, num, cmt, mac, api, fn;
};
extern Theme T;
void SetTheme(bool dark);

inline D2D1_RECT_F RC(float l, float t, float r, float b) { return D2D1::RectF(l, t, r, b); }
inline D2D1_RECT_F RW(float x, float y, float w, float h) { return D2D1::RectF(x, y, x + w, y + h); }
inline bool InR(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
inline float RWd(const D2D1_RECT_F& r) { return r.right - r.left; }
inline float RHt(const D2D1_RECT_F& r) { return r.bottom - r.top; }

enum Font { F_SANS, F_SANS_B, F_SANS_S, F_TITLE, F_H1, F_MONO, F_MONO_S, F_MONO_B, F_ICON, F_ICON_S, F_ICON_L, F_WRAP, F_WRAP_MONO, F_CODE, F_CODE_B, F_CODE_I, F_HUGE, F_BSOD, F_BSOD_S, F_COUNT };
enum Align { AL_LEFT = 0, AL_CENTER = 1, AL_RIGHT = 2 };

class Renderer {
public:
    ID2D1Factory* fac = nullptr; IDWriteFactory* dw = nullptr;
    ID2D1HwndRenderTarget* hrt = nullptr; ID2D1RenderTarget* rt = nullptr;
    ID2D1SolidColorBrush* br = nullptr;
    IDWriteTextFormat* fmt[F_COUNT] = {};
    std::wstring iconFamily, monoFamily, sansFamily;
    float dpiScale = 1.0f; float codeSize = 13.f;
    HWND hwnd = nullptr;
    bool Init(HWND h);
    void CreateFormats();
    bool EnsureTarget();
    void Resize(UINT w, UINT h);
    void Discard();
    // Dibujo
    void fill(const D2D1_RECT_F& r, u32 c, float a = 1);
    void rfill(const D2D1_RECT_F& r, float rad, u32 c, float a = 1);
    void rstroke(const D2D1_RECT_F& r, float rad, u32 c, float a = 1, float w = 1);
    void stroke(const D2D1_RECT_F& r, u32 c, float a = 1, float w = 1);
    void line(float x1, float y1, float x2, float y2, u32 c, float a = 1, float w = 1);
    void text(const std::wstring& s, const D2D1_RECT_F& r, Font f, u32 c, float a = 1, int align = AL_LEFT, bool vcenter = true);
    void icon(wchar_t glyph, const D2D1_RECT_F& r, u32 c, float a = 1, Font f = F_ICON);
    float measure(const std::wstring& s, Font f, float maxW = 4000);
    float measureWrapH(const std::wstring& s, Font f, float width);
    void bezier(float x1, float y1, float cx1, float cy1, float cx2, float cy2, float x2, float y2, u32 c, float a, float w, bool arrow);
    void circle(float cx, float cy, float r, u32 c, float a = 1, bool filled = true, float w = 1);
    void push(const D2D1_RECT_F& clip); void pop();
    void setXform(const D2D1_MATRIX_3X2_F& m); void resetXform();
    IDWriteTextLayout* layout(const std::wstring& s, Font f, float w, float h);
    void clearCache();
    ID2D1RenderTarget* Target() { return rt; }
private:
    struct LKey { std::wstring s; int f; int w; int h; bool operator==(const LKey& o) const { return f == o.f && w == o.w && h == o.h && s == o.s; } };
    struct LHash { size_t operator()(const LKey& k) const { return std::hash<std::wstring>()(k.s) ^ (k.f * 131) ^ (k.w * 7919) ^ (k.h * 31); } };
    std::unordered_map<LKey, IDWriteTextLayout*, LHash> cache;
    IDWriteInlineObject* ellipsis[F_COUNT] = {};
};
extern Renderer G;
inline D2D1_COLOR_F Col(u32 c, float a = 1) { return D2D1::ColorF(((c >> 16) & 0xFF) / 255.f, ((c >> 8) & 0xFF) / 255.f, (c & 0xFF) / 255.f, a); }
u32 Mix(u32 a, u32 b, float t);
