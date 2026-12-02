// DriverForge — compilación y firma REALES (WDK + MSVC o MinGW-w64), certificado de pruebas y scripts de instalación.
// Nada de lo que hace este módulo carga drivers en el sistema: solo produce archivos.
#include "../ui/app.h"
#include "df_compat_res.h"
#include <winhttp.h>
#include <wincrypt.h>
#include <imagehlp.h>
#include <shlobj.h>

namespace {
using Log = std::function<void(const std::wstring&)>;

// ---------------------------------------------------------------- utilidades de procesos y archivos
DWORD runProcess(const std::wstring& cmd, const std::wstring& cwd, const std::wstring& extraPath, const Log& log, DWORD timeoutMs = 600000) {
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE rd = nullptr, wr = nullptr; CreatePipe(&rd, &wr, &sa, 0); SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{ sizeof(si) }; si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; si.hStdOutput = wr; si.hStdError = wr; si.wShowWindow = SW_HIDE;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    // entorno con PATH ampliado
    std::wstring env; {
        wchar_t* e = GetEnvironmentStringsW(); bool pathDone = false;
        for (wchar_t* p = e; *p; p += wcslen(p) + 1) {
            std::wstring kv = p;
            if (istarts(kv, L"PATH=")) { kv = L"PATH=" + extraPath + (extraPath.empty() ? L"" : L";") + kv.substr(5); pathDone = true; }
            env += kv; env.push_back(0);
        }
        if (!pathDone) { env += L"PATH=" + extraPath; env.push_back(0); }
        env.push_back(0); FreeEnvironmentStringsW(e);
    }
    PROCESS_INFORMATION pi{};
    std::wstring c = cmd;
    log(L"> " + cmd);
    BOOL ok = CreateProcessW(nullptr, c.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, env.data(), cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    CloseHandle(wr);
    if (!ok) { log(L"ERROR: no se pudo ejecutar (" + winErr(GetLastError()) + L")"); CloseHandle(rd); return (DWORD)-1; }
    std::string buf; char tmp[4096]; DWORD n;
    auto flush = [&](bool all) {
        size_t p;
        while ((p = buf.find('\n')) != std::string::npos) { std::string line = buf.substr(0, p); if (!line.empty() && line.back() == '\r') line.pop_back(); std::wstring wl = u8w(line); if (wl.find(L'\xFFFD') != std::wstring::npos) wl = a2w(line.c_str()); log(L"  " + wl); buf.erase(0, p + 1); }
        if (all && !buf.empty()) { log(L"  " + u8w(buf)); buf.clear(); }
    };
    while (ReadFile(rd, tmp, sizeof(tmp), &n, nullptr) && n) { buf.append(tmp, n); flush(false); }
    flush(true);
    WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD code = 0; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread); CloseHandle(rd);
    return code;
}
std::wstring captureProcess(const std::wstring& cmd) {
    std::wstring out; runProcess(cmd, L"", L"", [&](const std::wstring& l) { if (!istarts(l, L"> ")) out += trim(l) + L"\n"; }, 20000);
    return trim(out);
}
bool writeText(const std::wstring& p, const std::wstring& t) { return writeFileUtf8(p, t, false); }
bool writeAnsi(const std::wstring& p, const std::string& t) { return writeFileBytes(p, t.data(), t.size()); }
std::wstring regStr(HKEY root, const wchar_t* key, const wchar_t* val, REGSAM extra = 0) {
    HKEY k; if (RegOpenKeyExW(root, key, 0, KEY_READ | extra, &k) != ERROR_SUCCESS) return L"";
    wchar_t buf[1024]; DWORD sz = sizeof(buf), type = 0; std::wstring r;
    if (RegQueryValueExW(k, val, nullptr, &type, (BYTE*)buf, &sz) == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) r = buf;
    RegCloseKey(k); return r;
}
std::vector<std::wstring> listDirs(const std::wstring& dir) {
    std::vector<std::wstring> v; WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return v;
    do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') v.push_back(fd.cFileName); } while (FindNextFileW(h, &fd));
    FindClose(h); std::sort(v.begin(), v.end()); return v;
}
std::wstring q(const std::wstring& s) { return L"\"" + s + L"\""; }
std::wstring safeName(const std::wstring& s) { std::wstring r; for (wchar_t c : s) r += (iswalnum(c) || c == L'-' || c == L'_' || c == L'.') ? c : L'_'; return r.empty() ? L"escenario" : r; }

// ---------------------------------------------------------------- detección
bool detectMsvc(Toolchain& t, std::vector<std::wstring>& log) {
    std::wstring pf86 = expandEnv(L"%ProgramFiles(x86)%");
    std::wstring vswhere = pf86 + L"\\Microsoft Visual Studio\\Installer\\vswhere.exe";
    if (!fileExists(vswhere)) { log.push_back(L"MSVC: vswhere.exe no encontrado (Visual Studio no instalado)"); return false; }
    std::wstring vs = captureProcess(q(vswhere) + L" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath");
    if (vs.empty() || !dirExists(vs)) { log.push_back(L"MSVC: Visual Studio sin las herramientas C++ x64"); return false; }
    std::vector<u8> b; std::wstring ver;
    if (readFileBytes(vs + L"\\VC\\Auxiliary\\Build\\Microsoft.VCToolsVersion.default.txt", b)) ver = trim(u8w(std::string(b.begin(), b.end())));
    if (ver.empty()) { auto d = listDirs(vs + L"\\VC\\Tools\\MSVC"); if (!d.empty()) ver = d.back(); }
    std::wstring tools = vs + L"\\VC\\Tools\\MSVC\\" + ver;
    t.cl = tools + L"\\bin\\Hostx64\\x64\\cl.exe"; t.link = tools + L"\\bin\\Hostx64\\x64\\link.exe"; t.vcInc = tools + L"\\include"; t.vcLib = tools + L"\\lib\\x64";
    if (!fileExists(t.cl)) { log.push_back(L"MSVC: no existe " + t.cl); return false; }
    std::wstring kits = regStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots", L"KitsRoot10", KEY_WOW64_32KEY);
    if (kits.empty()) kits = regStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots", L"KitsRoot10");
    if (kits.empty()) kits = pf86 + L"\\Windows Kits\\10\\";
    if (!kits.empty() && kits.back() != L'\\') kits += L'\\';
    std::wstring kver;
    for (auto& d : listDirs(kits + L"Include")) if (fileExists(kits + L"Include\\" + d + L"\\km\\ntddk.h") && fileExists(kits + L"Lib\\" + d + L"\\km\\x64\\ntoskrnl.lib")) kver = d;
    if (kver.empty()) { log.push_back(L"WDK: no se encontró Include\\<versión>\\km\\ntddk.h en " + kits + L" (instala el Windows Driver Kit)"); return false; }
    t.kmInc = kits + L"Include\\" + kver + L"\\km"; t.crtInc = t.kmInc + L"\\crt"; t.sharedInc = kits + L"Include\\" + kver + L"\\shared"; t.ucrtInc = kits + L"Include\\" + kver + L"\\ucrt";
    t.kmLib = kits + L"Lib\\" + kver + L"\\km\\x64"; t.umLib = kits + L"Lib\\" + kver + L"\\um\\x64"; t.ucrtLib = kits + L"Lib\\" + kver + L"\\ucrt\\x64";
    t.kind = 1; t.version = ver + L" / WDK " + kver; t.desc = L"Visual Studio (MSVC " + ver + L") + Windows Driver Kit " + kver;
    log.push_back(L"OK MSVC " + ver + L" en " + vs); log.push_back(L"OK WDK " + kver + L" en " + kits);
    return true;
}
bool mingwAt(const std::wstring& root, Toolchain& t) {
    std::wstring gcc = root + L"\\bin\\gcc.exe";
    if (!fileExists(gcc)) gcc = root + L"\\bin\\x86_64-w64-mingw32-gcc.exe";
    if (!fileExists(gcc)) return false;
    std::wstring inc = root + L"\\x86_64-w64-mingw32\\include\\ddk";
    if (!fileExists(inc + L"\\ntddk.h")) inc = root + L"\\include\\ddk";
    if (!fileExists(inc + L"\\ntddk.h")) return false;
    t.kind = 2; t.gcc = gcc; t.mingwRoot = root; t.kmInc = inc;
    t.version = captureProcess(q(gcc) + L" -dumpversion"); t.desc = L"MinGW-w64 GCC " + t.version + L" (" + root + L")";
    return true;
}
bool detectMingw(Toolchain& t, std::vector<std::wstring>& log) {
    std::vector<std::wstring> cands;
    if (!A.st.mingwDir.empty()) cands.push_back(A.st.mingwDir);
    cands.push_back(appDataDir() + L"\\mingw64");
    cands.push_back(L"C:\\msys64\\mingw64"); cands.push_back(L"C:\\msys64\\ucrt64"); cands.push_back(L"C:\\mingw64"); cands.push_back(L"C:\\winlibs\\mingw64");
    { wchar_t buf[MAX_PATH]; if (SearchPathW(nullptr, L"gcc.exe", nullptr, MAX_PATH, buf, nullptr)) cands.push_back(dirName(dirName(buf))); }
    for (auto& c : cands) if (mingwAt(c, t)) { log.push_back(L"OK " + t.desc); return true; }
    log.push_back(L"MinGW-w64: no encontrado en " + join(cands, L", "));
    return false;
}

// ---------------------------------------------------------------- certificado y firma
PCCERT_CONTEXT findOrCreateCert(const std::wstring& subject, const Log& log) {
    HCERTSTORE st = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_CURRENT_USER, L"My");
    if (!st) { log(L"ERROR: no se pudo abrir el almacén CurrentUser\\My"); return nullptr; }
    PCCERT_CONTEXT c = nullptr;
    while ((c = CertFindCertificateInStore(st, X509_ASN_ENCODING, 0, CERT_FIND_SUBJECT_STR_W, subject.c_str(), c))) {
        DWORD sz = 0; if (CertGetCertificateContextProperty(c, CERT_KEY_PROV_INFO_PROP_ID, nullptr, &sz) && CompareFileTime(&c->pCertInfo->NotAfter, nullptr) != 0) {
            FILETIME now; GetSystemTimeAsFileTime(&now);
            if (CompareFileTime(&now, &c->pCertInfo->NotAfter) < 0) { log(L"OK certificado existente «" + subject + L"» en CurrentUser\\My"); PCCERT_CONTEXT r = CertDuplicateCertificateContext(c); CertFreeCertificateContext(c); CertCloseStore(st, 0); return r; }
        }
    }
    log(L"Creando certificado de firma de código de pruebas «" + subject + L"» (RSA 2048, SHA-256, 5 años)…");
    std::wstring container = L"DriverForge-" + safeName(subject);
    HCRYPTPROV prov = 0;
    if (!CryptAcquireContextW(&prov, container.c_str(), MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, CRYPT_NEWKEYSET)) {
        if (GetLastError() == (DWORD)NTE_EXISTS) CryptAcquireContextW(&prov, container.c_str(), MS_ENH_RSA_AES_PROV_W, PROV_RSA_AES, 0);
    }
    if (!prov) { log(L"ERROR: CryptAcquireContext: " + winErr(GetLastError())); CertCloseStore(st, 0); return nullptr; }
    HCRYPTKEY key = 0;
    if (!CryptGetUserKey(prov, AT_SIGNATURE, &key)) { if (!CryptGenKey(prov, AT_SIGNATURE, (2048u << 16) | CRYPT_EXPORTABLE, &key)) { log(L"ERROR: CryptGenKey: " + winErr(GetLastError())); CryptReleaseContext(prov, 0); CertCloseStore(st, 0); return nullptr; } }
    CryptDestroyKey(key);
    std::wstring dn = L"CN=" + subject + L", O=DriverForge (solo pruebas)";
    BYTE nameBuf[512]; DWORD nameSz = sizeof(nameBuf);
    if (!CertStrToNameW(X509_ASN_ENCODING, dn.c_str(), CERT_X500_NAME_STR, nullptr, nameBuf, &nameSz, nullptr)) { log(L"ERROR: CertStrToName"); CryptReleaseContext(prov, 0); CertCloseStore(st, 0); return nullptr; }
    CERT_NAME_BLOB name{ nameSz, nameBuf };
    CRYPT_KEY_PROV_INFO kpi{}; kpi.pwszContainerName = (LPWSTR)container.c_str(); kpi.pwszProvName = (LPWSTR)MS_ENH_RSA_AES_PROV_W; kpi.dwProvType = PROV_RSA_AES; kpi.dwKeySpec = AT_SIGNATURE;
    CRYPT_ALGORITHM_IDENTIFIER alg{}; alg.pszObjId = (LPSTR)szOID_RSA_SHA256RSA;
    // extensiones: uso de clave (firma digital) + EKU firma de código
    LPSTR ekuOids[] = { (LPSTR)szOID_PKIX_KP_CODE_SIGNING }; CERT_ENHKEY_USAGE eku{ 1, ekuOids };
    BYTE ekuBuf[64]; DWORD ekuSz = sizeof(ekuBuf); CryptEncodeObject(X509_ASN_ENCODING, X509_ENHANCED_KEY_USAGE, &eku, ekuBuf, &ekuSz);
    BYTE kuBits = CERT_DIGITAL_SIGNATURE_KEY_USAGE; CRYPT_BIT_BLOB ku{ 1, &kuBits, 0 };
    BYTE kuBuf[16]; DWORD kuSz = sizeof(kuBuf); CryptEncodeObject(X509_ASN_ENCODING, X509_KEY_USAGE, &ku, kuBuf, &kuSz);
    CERT_EXTENSION ext[2] = { { (LPSTR)szOID_ENHANCED_KEY_USAGE, FALSE, { ekuSz, ekuBuf } }, { (LPSTR)szOID_KEY_USAGE, TRUE, { kuSz, kuBuf } } };
    CERT_EXTENSIONS exts{ 2, ext };
    SYSTEMTIME end; GetSystemTime(&end); end.wYear += 5;
    PCCERT_CONTEXT cert = CertCreateSelfSignCertificate(prov, &name, 0, &kpi, &alg, nullptr, &end, &exts);
    if (!cert) { log(L"ERROR: CertCreateSelfSignCertificate: " + winErr(GetLastError())); CryptReleaseContext(prov, 0); CertCloseStore(st, 0); return nullptr; }
    PCCERT_CONTEXT stored = nullptr;
    if (!CertAddCertificateContextToStore(st, cert, CERT_STORE_ADD_REPLACE_EXISTING, &stored)) { log(L"ERROR: no se pudo guardar el certificado: " + winErr(GetLastError())); CertFreeCertificateContext(cert); CryptReleaseContext(prov, 0); CertCloseStore(st, 0); return nullptr; }
    CertSetCertificateContextProperty(stored, CERT_KEY_PROV_INFO_PROP_ID, 0, &kpi);
    CertFreeCertificateContext(cert); CryptReleaseContext(prov, 0); CertCloseStore(st, 0);
    log(L"OK certificado creado y guardado en CurrentUser\\My (la clave privada no sale de tu usuario)");
    return stored;
}
// estructuras de mssign32 (no están en los headers públicos)
struct SIGNER_FILE_INFO { DWORD cbSize; LPCWSTR pwszFileName; HANDLE hFile; };
struct SIGNER_SUBJECT_INFO { DWORD cbSize; DWORD* pdwIndex; DWORD dwSubjectChoice; union { SIGNER_FILE_INFO* pSignerFileInfo; void* pSignerBlobInfo; }; };
struct SIGNER_CERT_STORE_INFO { DWORD cbSize; PCCERT_CONTEXT pSigningCert; DWORD dwCertPolicy; HCERTSTORE hCertStore; };
struct SIGNER_CERT { DWORD cbSize; DWORD dwCertChoice; union { LPCWSTR pwszSpcFile; SIGNER_CERT_STORE_INFO* pCertStoreInfo; void* pSpcChainInfo; }; HWND hwnd; };
struct SIGNER_ATTR_AUTHCODE { DWORD cbSize; BOOL fCommercial; BOOL fIndividual; LPCWSTR pwszName; LPCWSTR pwszInfo; };
struct SIGNER_SIGNATURE_INFO { DWORD cbSize; ALG_ID algidHash; DWORD dwAttrChoice; union { SIGNER_ATTR_AUTHCODE* pAttrAuthcode; }; PCRYPT_ATTRIBUTES psAuthenticated; PCRYPT_ATTRIBUTES psUnauthenticated; };
struct SIGNER_CONTEXT { DWORD cbSize; DWORD cbBlob; BYTE* pbBlob; };
typedef HRESULT(WINAPI* SignerSignEx2Fn)(DWORD, SIGNER_SUBJECT_INFO*, SIGNER_CERT*, SIGNER_SIGNATURE_INFO*, void*, DWORD, PCSTR, PCWSTR, PCRYPT_ATTRIBUTES, PVOID, SIGNER_CONTEXT**, void*, PVOID);
typedef HRESULT(WINAPI* SignerSignExFn)(DWORD, SIGNER_SUBJECT_INFO*, SIGNER_CERT*, SIGNER_SIGNATURE_INFO*, void*, LPCWSTR, PCRYPT_ATTRIBUTES, PVOID, SIGNER_CONTEXT**);
typedef HRESULT(WINAPI* SignerFreeFn)(SIGNER_CONTEXT*);
void fixChecksum(const std::wstring& file, const Log& log) {
    DWORD hdr = 0, sum = 0;
    if (MapFileAndCheckSumW(file.c_str(), &hdr, &sum) != CHECKSUM_SUCCESS) { log(L"AVISO: no se pudo calcular el checksum PE"); return; }
    HANDLE f = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return;
    IMAGE_DOS_HEADER dos{}; DWORD rd = 0; ReadFile(f, &dos, sizeof(dos), &rd, nullptr);
    LONG off = dos.e_lfanew + 4 + sizeof(IMAGE_FILE_HEADER) + offsetof(IMAGE_OPTIONAL_HEADER64, CheckSum);
    SetFilePointer(f, off, nullptr, FILE_BEGIN); DWORD wr = 0; WriteFile(f, &sum, 4, &wr, nullptr); CloseHandle(f);
    if (hdr != sum) log(L"Checksum PE corregido: " + hexs(hdr) + L" → " + hexs(sum)); else log(L"Checksum PE correcto (" + hexs(sum) + L")");
}
bool signFile(const std::wstring& file, PCCERT_CONTEXT cert, const Log& log) {
    HMODULE m = LoadLibraryW(L"mssign32.dll");
    if (!m) { log(L"ERROR: mssign32.dll no disponible"); return false; }
    auto s2 = (SignerSignEx2Fn)GetProcAddress(m, "SignerSignEx2"); auto s1 = (SignerSignExFn)GetProcAddress(m, "SignerSignEx"); auto fr = (SignerFreeFn)GetProcAddress(m, "SignerFreeSignerContext");
    SIGNER_FILE_INFO fi{ sizeof(fi), file.c_str(), nullptr };
    DWORD idx = 0; SIGNER_SUBJECT_INFO si{}; si.cbSize = sizeof(si); si.pdwIndex = &idx; si.dwSubjectChoice = 1; si.pSignerFileInfo = &fi;
    SIGNER_CERT_STORE_INFO csi{ sizeof(csi), cert, 2 /*SIGNER_CERT_POLICY_CHAIN*/, nullptr };
    SIGNER_CERT sc{}; sc.cbSize = sizeof(sc); sc.dwCertChoice = 2; sc.pCertStoreInfo = &csi; sc.hwnd = nullptr;
    SIGNER_SIGNATURE_INFO sig{}; sig.cbSize = sizeof(sig); sig.algidHash = CALG_SHA_256; sig.dwAttrChoice = 0;
    SIGNER_CONTEXT* ctx = nullptr; HRESULT hr = E_FAIL;
    if (s2) hr = s2(0, &si, &sc, &sig, nullptr, 0, nullptr, nullptr, nullptr, nullptr, &ctx, nullptr, nullptr);
    else if (s1) hr = s1(0, &si, &sc, &sig, nullptr, nullptr, nullptr, nullptr, &ctx);
    if (ctx && fr) fr(ctx);
    FreeLibrary(m);
    if (FAILED(hr)) { log(L"AVISO: SignerSignEx2 falló (" + hexs((u32)hr) + L"): " + winErr(hr)); return false; }
    log(L"OK firmado con Authenticode SHA-256 (SignerSignEx2)");
    return true;
}
bool signWithSigntool(const std::wstring& file, const std::wstring& subject, const Log& log) {
    std::wstring kits = regStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots", L"KitsRoot10", KEY_WOW64_32KEY);
    if (kits.empty()) return false; if (kits.back() != L'\\') kits += L'\\';
    std::wstring st;
    for (auto& d : listDirs(kits + L"bin")) if (fileExists(kits + L"bin\\" + d + L"\\x64\\signtool.exe")) st = kits + L"bin\\" + d + L"\\x64\\signtool.exe";
    if (st.empty()) return false;
    DWORD c = runProcess(q(st) + L" sign /fd SHA256 /s My /n " + q(subject) + L" " + q(file), L"", L"", log);
    return c == 0;
}
std::wstring signerOf(const std::wstring& file) {
    HCERTSTORE st = nullptr; HCRYPTMSG msg = nullptr; DWORD enc, ct, ft;
    if (!CryptQueryObject(CERT_QUERY_OBJECT_FILE, file.c_str(), CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED, CERT_QUERY_FORMAT_FLAG_BINARY, 0, &enc, &ct, &ft, &st, &msg, nullptr)) return L"";
    std::wstring r; PCCERT_CONTEXT c = CertEnumCertificatesInStore(st, nullptr);
    if (c) { wchar_t n[256]; CertGetNameStringW(c, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, n, 256); r = n; CertFreeCertificateContext(c); }
    if (msg) CryptMsgClose(msg); if (st) CertCloseStore(st, 0);
    return r;
}
void writeScripts(const std::wstring& dir, const std::wstring& name, const std::wstring& cerName, bool addRoot) {
    std::wstring sys = name + L".sys";
    std::string in =
        "@echo off\r\nchcp 65001 >nul\r\nsetlocal\r\n"
        "rem ===== DriverForge: instalar " + w8(sys) + " =====\r\n"
        "rem Úsalo SOLO en una máquina de pruebas (idealmente una máquina virtual).\r\n"
        "rem Requisitos: ejecutar como administrador, Secure Boot desactivado y TESTSIGNING activo:\r\n"
        "rem     bcdedit /set testsigning on    (y reiniciar)\r\n"
        "net session >nul 2>&1 || (echo [!] Ejecuta este script como administrador. & pause & exit /b 1)\r\n"
        "echo Estado de testsigning en el arranque actual:\r\n"
        "bcdedit /enum {current} | findstr /i testsigning\r\n"
        "echo (si no aparece en \"Yes\"/\"Sí\", el driver firmado con un certificado de pruebas no se cargará)\r\n";
    if (addRoot) in += "certutil -addstore -f Root \"%~dp0" + w8(cerName) + "\"\r\ncertutil -addstore -f TrustedPublisher \"%~dp0" + w8(cerName) + "\"\r\n";
    in += "copy /y \"%~dp0" + w8(sys) + "\" \"%SystemRoot%\\System32\\drivers\\" + w8(sys) + "\" || (pause & exit /b 1)\r\n"
          "sc create " + w8(name) + " type= kernel start= demand binPath= \"%SystemRoot%\\System32\\drivers\\" + w8(sys) + "\"\r\n"
          "sc start " + w8(name) + "\r\n"
          "echo.\r\necho Para ver los DbgPrint usa DebugView (Capture Kernel) o WinDbg.\r\npause\r\n";
    writeAnsi(dir + L"\\install.cmd", in);
    std::string un =
        "@echo off\r\nchcp 65001 >nul\r\n"
        "net session >nul 2>&1 || (echo [!] Ejecuta este script como administrador. & pause & exit /b 1)\r\n"
        "sc stop " + w8(name) + "\r\nsc delete " + w8(name) + "\r\n"
        "del /f \"%SystemRoot%\\System32\\drivers\\" + w8(sys) + "\"\r\npause\r\n";
    writeAnsi(dir + L"\\uninstall.cmd", un);
    std::string ts =
        "@echo off\r\nchcp 65001 >nul\r\n"
        "rem Activa el modo de firma de pruebas (requiere Secure Boot desactivado y reiniciar).\r\n"
        "net session >nul 2>&1 || (echo [!] Ejecuta este script como administrador. & pause & exit /b 1)\r\n"
        "bcdedit /set testsigning on\r\necho Reinicia el equipo para aplicar el cambio. Aparecerá la marca de agua \"Modo de prueba\".\r\npause\r\n";
    writeAnsi(dir + L"\\activar_testsigning.cmd", ts);
    std::string rd =
        "DriverForge - " + w8(sys) + "\r\n\r\n"
        "Archivos:\r\n  " + w8(sys) + "        driver compilado y firmado con un certificado de PRUEBAS\r\n  " + w8(cerName) + "  certificado público\r\n"
        "  install.cmd / uninstall.cmd   crean/borran el servicio (sc create / sc start / sc stop / sc delete)\r\n"
        "  activar_testsigning.cmd       bcdedit /set testsigning on\r\n\r\n"
        "Pasos en una máquina de pruebas:\r\n  1. Desactiva Secure Boot en el firmware.\r\n  2. activar_testsigning.cmd (como administrador) y reinicia.\r\n"
        "  3. install.cmd (como administrador).\r\n  4. Ejecuta el cliente o usa DebugView para ver los mensajes.\r\n\r\n"
        "DriverForge NUNCA carga drivers por su cuenta.\r\n";
    writeAnsi(dir + L"\\LEEME.txt", rd);
}
std::string sourceForBuild(const std::wstring& src) {
    // el compilador real recibe exactamente el mismo código; solo se garantiza UTF-8 sin BOM
    return w8(src);
}
}

// ======================================================================= API pública
Toolchain DetectToolchain(std::vector<std::wstring>& log) {
    Toolchain t;
    if (A.st.toolchain != L"mingw" && detectMsvc(t, log)) return t;
    Toolchain m; if (A.st.toolchain != L"msvc" && detectMingw(m, log)) return m;
    return Toolchain();
}
bool DownloadMinGW(std::vector<std::wstring>& log, std::function<void(const std::wstring&)> progress) {
    auto get = [&](const std::wstring& url, const std::wstring& outFile, std::string* mem) -> bool {
        URL_COMPONENTS uc{ sizeof(uc) }; wchar_t host[256], path[2048]; uc.lpszHostName = host; uc.dwHostNameLength = 256; uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
        if (!WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) return false;
        HINTERNET s = WinHttpOpen(L"DriverForge/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!s) s = WinHttpOpen(L"DriverForge/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        HINTERNET c = s ? WinHttpConnect(s, host, uc.nPort, 0) : nullptr;
        HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
        bool ok = r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", (DWORD)-1, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr);
        DWORD code = 0, sz = sizeof(code); if (ok) WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &sz, nullptr);
        u64 total = 0; { wchar_t lenb[64]; DWORD ls = sizeof(lenb); if (ok && WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH, nullptr, lenb, &ls, nullptr)) total = _wtoi64(lenb); }
        HANDLE f = INVALID_HANDLE_VALUE; if (ok && code == 200 && !outFile.empty()) f = CreateFileW(outFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        u64 got = 0; DWORD last = 0;
        if (ok && code == 200) for (;;) {
            DWORD avail = 0; if (!WinHttpQueryDataAvailable(r, &avail) || !avail) break;
            std::vector<char> b(avail); DWORD rd = 0; if (!WinHttpReadData(r, b.data(), avail, &rd) || !rd) break;
            if (mem) mem->append(b.data(), rd); if (f != INVALID_HANDLE_VALUE) { DWORD wr; WriteFile(f, b.data(), rd, &wr, nullptr); }
            got += rd; if (GetTickCount() - last > 700) { last = GetTickCount(); progress(total ? fmt(L"Descargando… %llu / %llu MB", got >> 20, total >> 20) : fmt(L"Descargando… %llu MB", got >> 20)); }
        }
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); if (s) WinHttpCloseHandle(s);
        if (code != 200) log.push_back(L"ERROR HTTP " + std::to_wstring(code) + L" en " + url);
        return ok && code == 200;
    };
    progress(L"Consultando la última versión de WinLibs (MinGW-w64)…");
    std::string json;
    if (!get(L"https://api.github.com/repos/brechtsanders/winlibs_mingw/releases/latest", L"", &json)) { log.push_back(L"ERROR: no se pudo consultar GitHub (¿sin conexión?)"); return false; }
    JVal v; if (!jsonParse(json, v)) { log.push_back(L"ERROR: respuesta de GitHub no válida"); return false; }
    std::wstring url, nm;
    if (auto as = v.get(L"assets")) for (auto& a : as->a) {
        std::wstring n = a.str(L"name"), u = a.str(L"browser_download_url");
        if (icontains(n, L"x86_64") && icontains(n, L"posix-seh-ucrt") && iends(n, L".zip") && !icontains(n, L"llvm")) { url = u; nm = n; break; }
    }
    if (url.empty()) { log.push_back(L"ERROR: no se encontró un paquete x86_64-posix-seh-ucrt .zip en la última versión"); return false; }
    log.push_back(L"Paquete: " + nm);
    std::wstring zip = appDataDir() + L"\\" + nm;
    if (!get(url, zip, nullptr)) { log.push_back(L"ERROR: falló la descarga"); return false; }
    progress(L"Descomprimiendo (tar.exe de Windows)…");
    std::wstring tar = sysDir() + L"\\tar.exe";
    DWORD c = runProcess(q(tar) + L" -xf " + q(zip) + L" -C " + q(appDataDir()), appDataDir(), L"", [&](const std::wstring& l) { (void)l; });
    DeleteFileW(zip.c_str());
    Toolchain t; if (c != 0 || !mingwAt(appDataDir() + L"\\mingw64", t)) { log.push_back(L"ERROR: no se pudo descomprimir o el paquete no trae include\\ddk\\ntddk.h"); return false; }
    log.push_back(L"OK MinGW-w64 instalado en " + appDataDir() + L"\\mingw64 (solo para tu usuario)");
    return true;
}
bool BuildDriver(const std::wstring& name, const std::wstring& source, const std::wstring& header, const std::wstring& outDir, std::function<void(const std::wstring&)> log) {
    std::vector<std::wstring> dl; Toolchain t = DetectToolchain(dl); for (auto& l : dl) log(l);
    if (!t.kind) { log(L"ERROR: no hay compilador. Instala Visual Studio + WDK o deja que DriverForge descargue MinGW-w64."); return false; }
    SHCreateDirectoryExW(nullptr, outDir.c_str(), nullptr);
    log(L"Compilador: " + t.desc);
    log(L"Carpeta: " + outDir);
    writeAnsi(outDir + L"\\" + name + L".c", sourceForBuild(source));
    writeAnsi(outDir + L"\\comun.h", w8(header.empty() ? L"#pragma once\r\n" : header));
    std::wstring sys = outDir + L"\\" + name + L".sys"; DeleteFileW(sys.c_str());
    DWORD code;
    if (t.kind == 1) {
        std::wstring bin = dirName(t.cl);
        std::wstring cc = q(t.cl) + L" /nologo /c /kernel /GS- /Gy /Gz /O2 /W4 /wd4100 /wd4201 /wd4214 /Zc:wchar_t /utf-8 /D_AMD64_ /D_WIN64 /DAMD64 /D_KERNEL_MODE /DPOOL_NX_OPTIN=1 /DNTDDI_VERSION=0x0A00000C /D_WIN32_WINNT=0x0A00 "
            L"/I" + q(t.kmInc) + L" /I" + q(t.crtInc) + L" /I" + q(t.sharedInc) + L" /I" + q(outDir) + L" /Fo" + q(outDir + L"\\" + name + L".obj") + L" " + q(outDir + L"\\" + name + L".c");
        code = runProcess(cc, outDir, bin, log);
        if (code != 0) { log(L"ERROR: la compilación falló (código " + std::to_wstring(code) + L")"); return false; }
        std::wstring ln = q(t.link) + L" /nologo /DRIVER /SUBSYSTEM:NATIVE,10.00 /ENTRY:DriverEntry /NODEFAULTLIB /RELEASE /OPT:REF /OPT:ICF /MACHINE:X64 /DYNAMICBASE /NXCOMPAT "
            L"/OUT:" + q(sys) + L" " + q(outDir + L"\\" + name + L".obj") + L" " + q(t.kmLib + L"\\ntoskrnl.lib") + L" " + q(t.kmLib + L"\\hal.lib") + L" " + q(t.kmLib + L"\\wdmsec.lib");
        code = runProcess(ln, outDir, bin, log);
        if (code != 0) { log(L"ERROR: el enlace falló (código " + std::to_wstring(code) + L")"); return false; }
    } else {
        writeAnsi(outDir + L"\\df_compat.h", kDfCompat);
        if (source.find(L"__try") != std::wstring::npos) log(L"AVISO: GCC (MinGW) no implementa __try/__except: el .sys compila pero las excepciones NO se capturarán. Para este driver usa WDK + MSVC.");
        if (source.find(L"IoCreateDeviceSecure") != std::wstring::npos) log(L"AVISO: con MinGW, IoCreateDeviceSecure usa la implementación de df_compat.h (subconjunto de SDDL: ACE de tipo A con SY, BA, BU, WD, AU, LS, NS, RC).");
        std::wstring cc = q(t.gcc) + L" -O2 -Wall -Wno-multichar -Wno-unknown-pragmas -Wno-unused-function -include " + q(outDir + L"\\df_compat.h") + L" -I" + q(outDir) + L" -I" + q(t.kmInc) + L" " + q(outDir + L"\\" + name + L".c") +
            L" -o " + q(sys) + L" -shared -nostdlib -nostartfiles -fno-stack-protector -mno-stack-arg-probe -Wl,--subsystem,native -Wl,--entry,DriverEntry -Wl,--image-base,0x140000000 -Wl,--dynamicbase -Wl,--nxcompat -lntoskrnl -lhal -lgcc";
        code = runProcess(cc, outDir, dirName(t.gcc), log);
        if (code != 0 || !fileExists(sys)) { log(L"ERROR: la compilación falló (código " + std::to_wstring(code) + L")"); return false; }
    }
    std::vector<u8> img; readFileBytes(sys, img);
    log(L"OK " + name + L".sys generado (" + std::to_wstring(img.size()) + L" bytes, subsistema NATIVE, importa ntoskrnl.exe)");
    fixChecksum(sys, log);
    // firma
    PCCERT_CONTEXT cert = findOrCreateCert(A.st.signer.empty() ? L"DriverForge Test Signing" : A.st.signer, log);
    std::wstring cerName = safeName(A.st.signer.empty() ? L"DriverForge Test Signing" : A.st.signer) + L".cer";
    bool signedOk = false;
    if (cert) {
        writeFileBytes(outDir + L"\\" + cerName, cert->pbCertEncoded, cert->cbCertEncoded);
        signedOk = signFile(sys, cert, log);
        if (!signedOk) { log(L"Probando signtool.exe del WDK…"); signedOk = signWithSigntool(sys, A.st.signer, log); }
        CertFreeCertificateContext(cert);
    }
    fixChecksum(sys, log);
    std::wstring who = signerOf(sys);
    if (signedOk && !who.empty()) log(L"✔ Firma Authenticode presente. Firmante: «" + who + L"» (certificado de pruebas: Windows solo lo acepta con TESTSIGNING activo)");
    else log(L"ERROR: el driver NO quedó firmado; Windows x64 rechazará cargarlo.");
    writeScripts(outDir, name, cerName, A.st.addToRoot);
    log(L"✔ Listo: " + sys);
    log(L"Siguiente paso (en una máquina de pruebas): activar_testsigning.cmd → reiniciar → install.cmd. DriverForge no carga el driver.");
    return signedOk;
}
bool BuildClient(const std::wstring& name, const std::wstring& script, const std::wstring& header, const std::wstring& extraDefines, const std::wstring& outDir, std::function<void(const std::wstring&)> log) {
    std::vector<std::wstring> dl; Toolchain t = DetectToolchain(dl); for (auto& l : dl) log(l);
    if (!t.kind) { log(L"ERROR: no hay compilador disponible"); return false; }
    SHCreateDirectoryExW(nullptr, outDir.c_str(), nullptr);
    std::wstring base = name; if (iends(base, L".exe")) base = base.substr(0, base.size() - 4);
    std::wstring body;
    for (auto& l : split(script, L'\n')) body += L"    " + l + L"\n";
    std::wstring c = L"// Generado por DriverForge a partir del script de «" + name + L"».\n#define WIN32_LEAN_AND_MEAN\n#include <windows.h>\n#include <winioctl.h>\n#include <stdio.h>\n#include \"comun.h\"\n" + extraDefines +
        L"\nint main(void)\n{\n" + body + L"    return 0;\n}\n";
    writeAnsi(outDir + L"\\" + base + L".c", w8(c));
    writeAnsi(outDir + L"\\comun.h", w8(header.empty() ? L"#pragma once\r\n" : header));
    std::wstring exe = outDir + L"\\" + base + L".exe"; DWORD code;
    if (t.kind == 1) {
        std::wstring inc = t.ucrtInc; std::wstring umInc = dirName(t.kmInc) + L"\\um";
        std::wstring cc = q(t.cl) + L" /nologo /O2 /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS /I" + q(t.vcInc) + L" /I" + q(inc) + L" /I" + q(umInc) + L" /I" + q(t.sharedInc) + L" /I" + q(outDir) + L" " + q(outDir + L"\\" + base + L".c") +
            L" /Fe" + q(exe) + L" /Fo" + q(outDir + L"\\" + base + L".obj") + L" /link /LIBPATH:" + q(t.vcLib) + L" /LIBPATH:" + q(t.umLib) + L" /LIBPATH:" + q(t.ucrtLib) + L" kernel32.lib";
        code = runProcess(cc, outDir, dirName(t.cl), log);
    } else {
        std::wstring cc = q(t.gcc) + L" -O2 -Wall -Wno-unused-variable -I" + q(outDir) + L" " + q(outDir + L"\\" + base + L".c") + L" -o " + q(exe) + L" -static";
        code = runProcess(cc, outDir, dirName(t.gcc), log);
    }
    if (code != 0 || !fileExists(exe)) { log(L"ERROR: la compilación del cliente falló"); return false; }
    log(L"✔ " + base + L".exe generado: " + exe);
    return true;
}

// ======================================================================= acciones de la interfaz
static void pushLog(const std::wstring& l) { UI([l] { A.buildLog.push_back(l); }); }
static std::wstring outDirFor(const std::wstring& sub) { return DocsDir() + L"\\" + safeName(A.sc.name) + L"\\" + safeName(sub); }
static void ensureToolchainThen(std::function<void()> then) {
    std::vector<std::wstring> log; Toolchain t = DetectToolchain(log);
    if (t.kind) { then(); return; }
    A.building = false;
    Confirm(L"No se ha encontrado ningún compilador para drivers:\n· Visual Studio con C++ + Windows Driver Kit, o\n· MinGW-w64 (C:\\msys64, WinLibs…).\n\n¿Descargar MinGW-w64 (WinLibs, unos 250 MB) en tu perfil de usuario? No necesita permisos de administrador.", [then] {
        A.building = true; A.bottomTab = 3; A.buildLog.push_back(L"Descargando MinGW-w64…");
        Bg([then] {
            std::vector<std::wstring> log; bool ok = DownloadMinGW(log, [](const std::wstring& p) { UI([p] { if (!A.buildLog.empty() && df::startsw(A.buildLog.back(), L"Descargando…")) A.buildLog.back() = p; else A.buildLog.push_back(p); }); });
            UI([log, ok, then] { for (auto& l : log) A.buildLog.push_back(l); A.building = false; if (ok) { A.building = true; then(); } else ToastMsg(L"No se pudo descargar MinGW-w64", T.danger); });
        });
    });
}
void ActBuild(int di) {
    if (di < 0 || di >= (int)A.sc.drivers.size() || A.building) return;
    A.building = true; A.bottomTab = 3; A.buildLog.clear(); A.bottomScroll = 0;
    std::wstring name = A.sc.drivers[di].name, src = A.sc.drivers[di].source, hdr = A.sc.header, dir = outDirFor(name);
    A.buildLog.push_back(L"Compilar y firmar " + name + L".sys — " + nowStr(false));
    ensureToolchainThen([name, src, hdr, dir] {
        Bg([name, src, hdr, dir] {
            bool ok = BuildDriver(name, src, hdr, dir, pushLog);
            UI([ok, name, dir] { A.building = false; A.lastBuildDir = dir; if (ok) ToastMsg(name + L".sys compilado y firmado", T.ok, dir + L"\\" + name + L".sys"); else ToastMsg(L"La compilación de " + name + L" falló: mira la pestaña «Compilación y firma»", T.danger); });
        });
    });
}
void ActBuildClient(int pi) {
    if (pi < 0 || pi >= (int)A.sc.procs.size() || A.building) return;
    A.building = true; A.bottomTab = 3; A.buildLog.clear(); A.bottomScroll = 0;
    std::wstring name = A.sc.procs[pi].name, src = A.sc.procs[pi].script, hdr = A.sc.header, dir = outDirFor(name);
    std::wstring defs;
    for (auto& d : A.sc.drivers) for (auto& l : split(d.source, L'\n')) {
        auto x = trim(l); if (!istarts(x, L"#define") || (x.find(L"CTL_CODE") == std::wstring::npos && x.find(L"IOCTL_") == std::wstring::npos)) continue;
        std::wstring rest = trim(x.substr(7)); size_t e = rest.find_first_of(L" \t("); std::wstring macro = rest.substr(0, e);
        defs += L"#ifndef " + macro + L"\n" + x + L"\n#endif\n";
    }
    A.buildLog.push_back(L"Compilar " + name + L" (cliente de modo usuario) — " + nowStr(false));
    ensureToolchainThen([name, src, hdr, defs, dir] {
        Bg([name, src, hdr, defs, dir] {
            bool ok = BuildClient(name, src, hdr, defs, dir, pushLog);
            UI([ok, name, dir] { A.building = false; A.lastBuildDir = dir; if (ok) ToastMsg(name + L" compilado", T.ok, dir); else ToastMsg(L"La compilación del cliente falló", T.danger); });
        });
    });
}
