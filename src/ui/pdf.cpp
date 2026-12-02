// DriverForge — informe PDF del escenario (escritor PDF mínimo, sin dependencias)
#include "app.h"
#include <shlobj.h>
#include <shellapi.h>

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
        auto lines = split(src, L'\n'); while (!lines.empty() && trim(lines.back()).empty()) lines.pop_back(); float lh = size * 1.32f; int n = 1;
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
        for (size_t o : off) { std::string n = std::to_string(o); out += std::string(10 - std::min<size_t>(10, n.size()), '0') + n + " 00000 n \n"; }
        out += "trailer\n<< /Size " + std::to_string(objs.size() + 1) + " /Root 1 0 R /Info 6 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
        return out;
    }
};
std::wstring presetName(const std::wstring& p) { return p == L"admin" ? L"Administrador elevado (integridad alta)" : p == L"filtered" ? L"Administrador filtrado por UAC (integridad media)" : p == L"low" ? L"Integridad baja (sandbox)" : p == L"system" ? L"SYSTEM" : L"Usuario estándar (integridad media)"; }
u32 layerColor(const std::wstring& l) {
    if (l == L"Usuario") return 0x7C3AED; if (l == L"Object Manager") return 0x0284C7; if (l == L"SRM") return 0x059669; if (l == L"I/O Manager") return 0xEA580C;
    if (l == L"Driver") return 0xDC2626; if (l == L"Kernel") return 0xA16207; if (l == L"Análisis") return 0xD97706; return 0x64748B;
}
}

bool ExportScenarioPdf(const std::wstring& path, std::wstring& err) {
    Pdf p; p.footer = L"DriverForge · " + A.sc.name;
    p.newPage();
    // portada
    p.y -= 30; p.text(p.ML, p.y, ansi(L"DriverForge"), 1, 30, 0xD9650B); p.y -= 30;
    p.text(p.ML, p.y, ansi(L"Informe del escenario"), 0, 14, 0x5F6B7A); p.y -= 40;
    p.para(A.sc.name, 1, 20, 0x0A0E14, 0, 10);
    p.para(L"Generado el " + nowStr(false) + L". Simulación de Windows 11 x64: los datos (direcciones, PIDs, LUIDs…) son inventados pero coherentes; las reglas del I/O manager, el Object Manager y el SRM se aplican tal y como funcionan en Windows.", 0, 10, 0x5F6B7A, 0, 14);
    int loaded = 0; for (auto& d : A.w.drvs) if (d->loaded) loaded++;
    int failed = 0; for (auto& o : A.w.ops) if (o.failed) failed++;
    p.para(std::to_wstring(A.sc.drivers.size()) + L" driver(s) (" + std::to_wstring(loaded) + L" cargados) · " + std::to_wstring(A.sc.procs.size()) + L" proceso(s) · " + std::to_wstring(A.w.ops.size()) + L" operaciones (" + std::to_wstring(failed) + L" con error)" + (A.w.bsod.active ? L" · terminó en PANTALLAZO AZUL " + A.w.bsod.name : L""), 1, 11, 0x1F2733, 0, 12);
    if (!A.sc.notes.empty()) { p.heading(L"Notas", 2); p.para(A.sc.notes, 0, 10); }
    // escenario
    p.heading(L"1. Escenario", 1);
    for (auto& d : A.sc.drivers) { auto dd = A.w.drv(d.name); p.para(L"• Driver " + d.name + L".sys — " + (dd && dd->loaded ? L"cargado; DriverEntry devolvió " + df::NtStatusText(dd->lastEntryStatus) : dd && dd->failed ? L"no se pudo cargar" : L"no cargado"), 0, 10, 0x1F2733, 8, 2); }
    for (auto& pd : A.sc.procs) {
        df::Proc* pr = nullptr; for (auto& x : A.w.procs) if (x->pid != 4 && ieq(x->name, pd.name)) pr = x.get();
        p.para(L"• Proceso " + pd.name + (pr ? L" (PID " + std::to_wstring(pr->pid) + L")" : L"") + L" — token: " + presetName(pd.preset) + (pr ? L"; usuario " + pr->tok.user + L"; " + (pr->finished ? L"terminado" : pr->crashed ? L"cerrado por excepción" : pr->hung ? L"colgado" : std::to_wstring(pr->pc) + L" sentencias ejecutadas") : L""), 0, 10, 0x1F2733, 8, 2);
    }
    // código
    p.heading(L"2. Código fuente", 1);
    for (auto& d : A.sc.drivers) { p.heading(d.name + L".c (driver, modo kernel)", 2); p.code(d.source); }
    if (!A.sc.header.empty()) { p.heading(L"comun.h (cabecera común)", 2); p.code(A.sc.header); }
    for (auto& pd : A.sc.procs) { p.heading(pd.name + L" (script de modo usuario)", 2); p.code(pd.script); }
    // flujos
    p.heading(L"3. Flujo de las operaciones", 1);
    if (A.w.ops.empty()) p.para(L"No se ejecutó ninguna operación.", 0, 10, 0x5F6B7A);
    int k = 0;
    for (auto& op : A.w.ops) {
        k++;
        p.heading(std::to_wstring(k) + L". " + op.title + L"  →  " + op.result, 2);
        for (auto& s : op.steps) {
            u32 kc = s.kind >= 3 ? 0xD3264A : s.kind == 2 ? 0xB86E00 : s.kind == 1 ? 0x0F9D58 : 0x5F6B7A;
            p.need(14); float y0 = p.y;
            p.rect(p.ML + 2, y0 - 10, 4, 9, layerColor(s.layer));
            p.text(p.ML + 10, y0 - 9, ansi(s.layer), 1, 7.5f, layerColor(s.layer));
            p.y -= 0;
            p.para((s.kind >= 3 ? L"ERROR: " : s.kind == 2 ? L"AVISO: " : L"") + s.title + (s.line ? L"  (línea " + std::to_wstring(s.line) + L")" : L""), s.kind >= 2 ? 1 : 0, 9, kc, 80, 1);
            if (!s.detail.empty() && (s.kind >= 2 || s.detail.size() < 400)) p.para(s.detail, 2, 7.2f, 0x5F6B7A, 80, 2);
            if (!s.fixText.empty()) p.para(L"Cómo arreglarlo: " + s.fixText, 2, 7.2f, 0x0F7A45, 80, 3);
        }
        p.y -= 4;
    }
    // objetos
    p.heading(L"4. Objetos del kernel al final de la simulación", 1);
    int shown = 0;
    for (auto& kv : A.w.objs) {
        auto& o = kv.second; if (o.dead) continue;
        const std::wstring& s = o.schema;
        if (!(s == L"DRIVER_OBJECT" || s == L"DEVICE_OBJECT" || s == L"FILE_OBJECT" || s == L"OBJECT_SYMBOLIC_LINK" || s == L"SECURITY_DESCRIPTOR" || s == L"EPROCESS" || s == L"TOKEN" || s == L"HANDLE_TABLE_ENTRY")) continue;
        if (s == L"EPROCESS" && o.label.find(L"PID 4)") != std::wstring::npos) continue;
        if (++shown > 40) break;
        p.heading(o.schema + (o.label.empty() ? L"" : L" · " + o.label) + L"  @ " + df::addrw(o.addr), 2);
        for (auto& f : df::ViewObject(A.w, o)) {
            if (!f.important && !f.edited) continue;
            std::wstring row = L"+" + df::hexw(f.off, 3, false) + L"  " + f.name + L" = " + f.value;
            p.para(row, 2, 7.2f, f.edited ? (f.good ? 0xD3264A : 0x1769D2) : 0x1F2733, 6, 0);
        }
        for (auto& e : o.edits) p.para(L"Modificado a mano: " + e.field + L" " + e.before + L" → " + e.after + (e.isFix ? L" (corrección)" : L""), 0, 8, e.isFix ? 0xD3264A : 0x1769D2, 6, 0);
        p.y -= 6;
    }
    // namespace
    p.heading(L"5. Object Manager: objetos creados", 1);
    int nsCount = 0;
    std::function<void(std::shared_ptr<df::NsNode>)> walk = [&](std::shared_ptr<df::NsNode> n) {
        for (auto& kv : n->kids) {
            auto& c = kv.second;
            if (!c->system) { nsCount++; p.para(c->path() + L"   [" + c->type + L"]" + (c->type == L"SymbolicLink" ? L"  →  " + c->target : L"") + L"   creado por " + c->createdBy, 2, 8, 0x1F2733, 6, 1); }
            if (c->type == L"Directory") walk(c);
        }
    };
    walk(A.w.root);
    if (!nsCount) p.para(L"Ningún objeto creado (los directorios estándar del sistema no se listan).", 0, 10, 0x5F6B7A);
    // salida
    p.heading(L"6. Salida", 1);
    p.heading(L"DbgPrint", 2);
    if (A.w.dbgOut.empty()) p.para(L"(sin mensajes)", 0, 9, 0x5F6B7A); else { std::wstring all; for (auto& l : A.w.dbgOut) all += l; p.code(all); }
    for (auto& x : A.w.procs) if (x->pid != 4) { std::wstring all; for (auto& l : x->console) all += l + L"\n"; if (!trim(all).empty()) { p.heading(L"Consola de " + x->name, 2); p.code(trim(all)); } }
    if (A.w.bsod.active) {
        auto& b = A.w.bsod;
        p.heading(L"7. Pantallazo azul", 1);
        p.para(L"Código de detención: " + b.name + L" (" + df::hexw(b.code, 8) + L")", 1, 11, 0x0F5AC4);
        p.para(L"Parámetros: " + df::addrw(b.p[0]) + L", " + df::addrw(b.p[1]) + L", " + df::addrw(b.p[2]) + L", " + df::addrw(b.p[3]), 2, 8, 0x1F2733);
        if (!b.driver.empty()) p.para(L"Qué ha fallado: " + b.driver + L".sys" + (b.line ? L" (línea " + std::to_wstring(b.line) + L")" : L""), 0, 10);
        p.para(b.explanation, 0, 10); if (!b.fix.empty()) p.para(L"Cómo evitarlo: " + b.fix, 0, 10, 0x0F7A45);
    }
    std::string data = p.build();
    if (!writeFileBytes(path, data.data(), data.size())) { err = L"No se pudo escribir " + path; return false; }
    return true;
}
void ActPdf() {
    std::wstring nm; for (wchar_t c : A.sc.name) nm += (iswalnum(c) || c == L'-' || c == L'_') ? c : L'_';
    std::wstring dir = DocsDir() + L"\\" + nm; SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    std::wstring path = dir + L"\\" + nm + L"_informe_" + nowStr(false) + L".pdf";
    for (auto& c : path) if (c == L':' && &c != &path[1]) c = L'-';
    std::wstring err;
    if (ExportScenarioPdf(path, err)) { ToastMsg(L"PDF generado", T.ok, path); ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
    else ShowMessage(L"No se pudo generar el PDF", err);
}
