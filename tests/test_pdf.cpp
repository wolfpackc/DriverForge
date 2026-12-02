#include "../src/core/cutil.h"
#include <string>
#include <vector>
#include <cstdio>
#include <fstream>
using namespace df; using u32=uint32_t;
static std::vector<std::wstring> split(const std::wstring& s, wchar_t c){ return splitw(s,c); }
namespace {
// anchuras de Helvetica (1/1000 em) para 32..126; el resto se aproxima
const short kHelv[95] = { 278,278,355,556,556,889,667,191,333,333,389,584,278,333,278,278,556,556,556,556,556,556,556,556,556,556,278,278,584,584,584,556,1015,667,667,722,722,667,611,778,722,278,500,667,556,833,722,778,667,778,722,667,611,722,667,944,667,667,611,278,278,278,469,556,333,556,556,500,556,556,278,556,556,222,222,500,222,833,556,556,556,556,333,500,278,556,500,722,500,500,500,334,260,334,584 };
const short kHelvB[95] = { 278,333,474,556,556,889,722,238,333,333,389,584,278,333,278,278,556,556,556,556,556,556,556,556,556,556,333,333,584,584,584,611,975,722,722,722,722,667,611,778,722,278,556,722,611,833,722,778,667,778,722,667,611,722,667,944,667,667,611,333,278,333,584,556,333,556,611,556,611,556,333,611,611,278,278,556,278,889,611,611,611,611,389,556,333,611,556,778,556,556,500,389,280,389,584 };
std::string ansi(const std::wstring& s) {
    std::string r; r.reserve(s.size());
    for (wchar_t c : s) {
        if (c < 128) { r += (char)c; continue; }
        if (c >= 0xA0 && c <= 0xFF) { r += (char)c; continue; }
        switch (c) {
        case L'€': r += (char)0x80; break; case L'…': r += (char)0x85; break; case L'–': r += (char)0x96; break; case L'—': r += (char)0x97; break;
        case L'‘': r += (char)0x91; break; case L'’': r += (char)0x92; break; case L'“': r += (char)0x93; break; case L'”': r += (char)0x94; break; case L'•': r += (char)0x95; break;
        case L'→': r += "->"; break; case L'←': r += "<-"; break; case L'↔': r += "<->"; break; case L'≥': r += ">="; break; case L'≤': r += "<="; break; case L'≠': r += "!="; break;
        case L'✓': case L'✔': r += "OK"; break; case L'✗': case L'✘': r += "X"; break; case L'▶': case L'▸': r += ">"; break; case L'▾': case L'▴': r += "*"; break;
        case L'✎': r += "*"; break; case L'×': r += (char)0xD7; break; case L'·': r += (char)0xB7; break; case L'⏳': case L'⏸': r += ""; break;
        default: r += '?';
        }
    }
    return r;
}
std::string esc(const std::string& s) { std::string r; for (char c : s) { if (c == '(' || c == ')' || c == '\\') r += '\\'; r += c; } return r; }
struct Pdf {
    std::vector<std::string> pages; std::string cur; float y = 0; int page = 0;
    const float W = 595, H = 842, ML = 50, MR = 50, MT = 56, MB = 56;
    std::wstring footer;
    float width(const std::string& s, int font, float size) {
        if (font == 2) return s.size() * 0.6f * size;
        const short* t = font == 1 ? kHelvB : kHelv; float w = 0;
        for (unsigned char c : s) w += (c >= 32 && c < 127) ? t[c - 32] : 556;
        return w * size / 1000.f;
    }
    void newPage() {
        if (!cur.empty()) endPage();
        page++; cur.clear(); y = H - MT;
        // pie
        std::string f = ansi(footer + L"  ·  página " + std::to_wstring(page));
        cur += "0.55 0.58 0.62 rg BT /F1 8 Tf " + std::to_string((int)ML) + " 30 Td (" + esc(f) + ") Tj ET\n";
        cur += "0.85 0.87 0.9 RG 0.5 w " + std::to_string((int)ML) + " 42 m " + std::to_string((int)(W - MR)) + " 42 l S\n";
    }
    void endPage() { pages.push_back(cur); cur.clear(); }
    void need(float h) { if (y - h < MB) newPage(); }
    static std::string rgb(u32 c, bool fill = true) { char b[64]; snprintf(b, 64, "%.3f %.3f %.3f %s", ((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, fill ? "rg" : "RG"); return b; }
    void text(float x, float yy, const std::string& s, int font, float size, u32 col) {
        char b[96]; snprintf(b, 96, "BT /F%d %.1f Tf %.2f %.2f Td (", font + 1, size, x, yy);
        cur += rgb(col) + " " + b + esc(s) + ") Tj ET\n";
    }
    void rect(float x, float yy, float w, float h, u32 col) { char b[96]; snprintf(b, 96, " %.2f %.2f %.2f %.2f re f\n", x, yy, w, h); cur += rgb(col) + b; }
    void line(float x1, float y1, float x2, float y2, u32 col, float w = 0.6f) { char b[128]; snprintf(b, 128, " %.2f w %.2f %.2f m %.2f %.2f l S\n", w, x1, y1, x2, y2); cur += rgb(col, false) + b; }
    std::vector<std::string> wrap(const std::string& s, int font, float size, float maxw) {
        std::vector<std::string> out;
        for (auto& para : [&] { std::vector<std::string> v; std::string c; for (char ch : s) { if (ch == '\n') { v.push_back(c); c.clear(); } else c += ch; } v.push_back(c); return v; }()) {
            std::string line; size_t i = 0;
            if (para.empty()) { out.push_back(""); continue; }
            while (i < para.size()) {
                size_t j = para.find(' ', i); if (j == std::string::npos) j = para.size();
                std::string word = para.substr(i, j - i);
                std::string cand = line.empty() ? word : line + " " + word;
                if (width(cand, font, size) <= maxw) line = cand;
                else {
                    if (!line.empty()) out.push_back(line);
                    while (width(word, font, size) > maxw && word.size() > 1) { size_t k = word.size(); while (k > 1 && width(word.substr(0, k), font, size) > maxw) k--; out.push_back(word.substr(0, k)); word = word.substr(k); }
                    line = word;
                }
                i = j + 1;
            }
            out.push_back(line);
        }
        return out;
    }
    void para(const std::wstring& s, int font = 0, float size = 10, u32 col = 0x1F2733, float indent = 0, float after = 4) {
        float lh = size * 1.35f;
        for (auto& l : wrap(ansi(s), font, size, W - ML - MR - indent)) { need(lh); y -= lh; text(ML + indent, y + size * 0.28f, l, font, size, col); }
        y -= after;
    }
    void heading(const std::wstring& s, int level) {
        float size = level == 0 ? 22 : level == 1 ? 15 : 12;
        need(size * 2.6f + (level == 1 ? 40 : 0));
        y -= level == 0 ? 6 : level == 1 ? 14 : 8;
        y -= size * 1.2f; text(ML, y, ansi(s), 1, size, level == 2 ? 0x1F2733 : 0xD9650B);
        if (level <= 1) { y -= 6; line(ML, y, W - MR, y, 0xF3B47A, level == 0 ? 1.4f : 0.8f); }
        y -= 8;
    }
    void code(const std::wstring& src, float size = 7.6f) {
        auto lines = split(src, L'\n'); float lh = size * 1.32f; int n = 1;
        float cw = W - ML - MR - 26;
        for (auto& l0 : lines) {
            std::wstring l = l0; for (auto& c : l) if (c == L'\t') c = L' ';
            auto parts = wrap(ansi(l), 2, size, cw); bool first = true;
            for (auto& p : parts) {
                need(lh); y -= lh;
                rect(ML, y - 2, W - ML - MR, lh, (n % 2) ? 0xF6F7F9 : 0xFFFFFF);
                if (first) text(ML + 2, y + 1, std::to_string(n), 2, size, 0x9AA4B2);
                text(ML + 26, y + 1, p, 2, size, 0x1F2733); first = false;
            }
            n++;
        }
        y -= 8;
    }
    std::string build() {
        if (!cur.empty()) endPage();
        std::vector<std::string> objs;
        // 1 catálogo, 2 páginas, 3-5 fuentes, luego (contenido, página) por página
        int np = (int)pages.size();
        std::string kids; for (int i = 0; i < np; i++) kids += std::to_string(8 + i * 2) + " 0 R ";
        objs.push_back("<< /Type /Catalog /Pages 2 0 R >>");
        objs.push_back("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(np) + " >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Courier /Encoding /WinAnsiEncoding >>");
        for (int i = 0; i < np; i++) {
            objs.push_back("<< /Length " + std::to_string(pages[i].size()) + " >>\nstream\n" + pages[i] + "\nendstream");
            objs.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Resources << /Font << /F1 3 0 R /F2 4 0 R /F3 5 0 R >> >> /Contents " + std::to_string(7 + i * 2) + " 0 R >>");
        }
        // el objeto 6 debe ser el primer contenido: insertamos un objeto vacío en la posición 6 (índice 5)
        objs.insert(objs.begin() + 5, "<< /Producer (DriverForge) /Title (Informe de escenario) >>");
        std::string out = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n"; std::vector<size_t> off;
        for (size_t i = 0; i < objs.size(); i++) { off.push_back(out.size()); out += std::to_string(i + 1) + " 0 obj\n" + objs[i] + "\nendobj\n"; }
        size_t xref = out.size();
        out += "xref\n0 " + std::to_string(objs.size() + 1) + "\n0000000000 65535 f \n";
        for (size_t o : off) { char b[24]; snprintf(b, 24, "%010zu 00000 n \n", o); out += b; }
        out += "trailer\n<< /Size " + std::to_string(objs.size() + 1) + " /Root 1 0 R /Info 6 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
        return out;
    }
};
}

int main(){ Pdf p; p.footer=L"DriverForge · Prueba"; p.newPage(); p.heading(L"1. Título con acentos: ñ á é → flecha",1);
 for(int i=0;i<60;i++) p.para(L"Línea de párrafo largo con texto que debe envolverse correctamente dentro de los márgenes de la página A4 — número "+std::to_wstring(i),0,10);
 std::wstring code; for(int i=0;i<120;i++) code+=L"    status = IoCreateDevice(DriverObject, sizeof(DEVICE_EXTENSION), &nombre, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &dev);\n";
 p.code(code); std::string d=p.build(); std::ofstream("/tmp/t.pdf",std::ios::binary)<<d; printf("%zu pages %zu bytes\n", p.pages.size(), d.size()); }
