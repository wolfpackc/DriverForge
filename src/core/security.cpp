#include "sim.h"
namespace df {

const GenericMapping kFileMapping = { 0x120089, 0x120116, 0x1200A0, 0x1F01FF };
u32 MapGeneric(u32 m, const GenericMapping& g) {
    u32 r = m & 0x0FFFFFFF;
    if (m & 0x80000000) r |= g.r; if (m & 0x40000000) r |= g.w; if (m & 0x20000000) r |= g.x; if (m & 0x10000000) r |= g.a;
    return r;
}
std::wstring AccessMaskText(u32 m) {
    static const std::pair<u32, const wchar_t*> b[] = { { 0x1, L"FILE_READ_DATA" }, { 0x2, L"FILE_WRITE_DATA" }, { 0x4, L"FILE_APPEND_DATA" }, { 0x8, L"FILE_READ_EA" }, { 0x10, L"FILE_WRITE_EA" },
        { 0x20, L"FILE_EXECUTE" }, { 0x40, L"FILE_DELETE_CHILD" }, { 0x80, L"FILE_READ_ATTRIBUTES" }, { 0x100, L"FILE_WRITE_ATTRIBUTES" }, { 0x10000, L"DELETE" }, { 0x20000, L"READ_CONTROL" },
        { 0x40000, L"WRITE_DAC" }, { 0x80000, L"WRITE_OWNER" }, { 0x100000, L"SYNCHRONIZE" }, { 0x1000000, L"ACCESS_SYSTEM_SECURITY" }, { 0x2000000, L"MAXIMUM_ALLOWED" },
        { 0x10000000, L"GENERIC_ALL" }, { 0x20000000, L"GENERIC_EXECUTE" }, { 0x40000000, L"GENERIC_WRITE" }, { 0x80000000, L"GENERIC_READ" } };
    if ((m & 0x1F01FF) == 0x1F01FF) { u32 rest = m & ~0x1F01FFu; return rest ? L"FILE_ALL_ACCESS | " + AccessMaskText(rest) : L"FILE_ALL_ACCESS"; }
    std::vector<std::wstring> v; for (auto& x : b) if (m & x.first) v.push_back(x.second);
    return v.empty() ? L"0" : joinw(v, L" | ");
}

namespace {
struct SidInfo { const wchar_t* alias; const wchar_t* sid; const wchar_t* name; };
const SidInfo kSids[] = {
    { L"SY", L"S-1-5-18", L"NT AUTHORITY\\SYSTEM" }, { L"BA", L"S-1-5-32-544", L"BUILTIN\\Administradores" }, { L"BU", L"S-1-5-32-545", L"BUILTIN\\Usuarios" },
    { L"BG", L"S-1-5-32-546", L"BUILTIN\\Invitados" }, { L"WD", L"S-1-1-0", L"Todos (Everyone)" }, { L"AU", L"S-1-5-11", L"NT AUTHORITY\\Usuarios autentificados" },
    { L"RC", L"S-1-5-12", L"NT AUTHORITY\\RESTRICTED" }, { L"LS", L"S-1-5-19", L"NT AUTHORITY\\LOCAL SERVICE" }, { L"NS", L"S-1-5-20", L"NT AUTHORITY\\NETWORK SERVICE" },
    { L"IU", L"S-1-5-4", L"NT AUTHORITY\\INTERACTIVE" }, { L"AC", L"S-1-15-2-1", L"APPLICATION PACKAGE AUTHORITY\\TODOS LOS PAQUETES DE APLICACIONES" },
    { L"CO", L"S-1-3-0", L"CREATOR OWNER" }, { L"OW", L"S-1-3-4", L"OWNER RIGHTS" }, { L"LW", L"S-1-16-4096", L"Mandatory Label\\Low Mandatory Level" },
    { L"ME", L"S-1-16-8192", L"Mandatory Label\\Medium Mandatory Level" }, { L"MP", L"S-1-16-8448", L"Mandatory Label\\Medium Plus Mandatory Level" },
    { L"HI", L"S-1-16-12288", L"Mandatory Label\\High Mandatory Level" }, { L"SI", L"S-1-16-16384", L"Mandatory Label\\System Mandatory Level" },
    { nullptr, L"S-1-2-0", L"LOCAL" }, { nullptr, L"S-1-2-1", L"CONSOLE LOGON" }, { nullptr, L"S-1-5-15", L"NT AUTHORITY\\Esta compañía" },
    { nullptr, L"S-1-5-113", L"NT AUTHORITY\\Cuenta local" }, { nullptr, L"S-1-5-114", L"NT AUTHORITY\\Cuenta local y miembro del grupo Administradores" },
    { nullptr, L"S-1-5-64-10", L"NT AUTHORITY\\Autenticación NTLM" }, { nullptr, L"S-1-5-6", L"NT AUTHORITY\\SERVICE" }, { nullptr, L"S-1-16-0", L"Mandatory Label\\Untrusted Mandatory Level" },
};
}
std::wstring SidName(const std::wstring& sid) { for (auto& s : kSids) if (sid == s.sid) return s.name; if (startsw(sid, L"S-1-5-5-")) return L"NT AUTHORITY\\LogonSessionId_" + sid.substr(8); return sid; }
std::wstring SidAlias(const std::wstring& sid) { for (auto& s : kSids) if (s.alias && sid == s.sid) return s.alias; return sid; }
static std::wstring aliasToSid(const std::wstring& a) { for (auto& s : kSids) if (s.alias && a == s.alias) return s.sid; return a; }

std::wstring IntegrityName(u32 rid) {
    if (rid >= 0x4000) return L"System (0x4000)"; if (rid >= 0x3000) return L"High (0x3000)"; if (rid >= 0x2100) return L"Medium Plus (0x2100)";
    if (rid >= 0x2000) return L"Medium (0x2000)"; if (rid >= 0x1000) return L"Low (0x1000)"; return L"Untrusted (0x0)";
}
std::wstring PrivName(int l) {
    static const wchar_t* n[] = { L"", L"", L"SeCreateTokenPrivilege", L"SeAssignPrimaryTokenPrivilege", L"SeLockMemoryPrivilege", L"SeIncreaseQuotaPrivilege", L"SeMachineAccountPrivilege",
        L"SeTcbPrivilege", L"SeSecurityPrivilege", L"SeTakeOwnershipPrivilege", L"SeLoadDriverPrivilege", L"SeSystemProfilePrivilege", L"SeSystemtimePrivilege", L"SeProfileSingleProcessPrivilege",
        L"SeIncreaseBasePriorityPrivilege", L"SeCreatePagefilePrivilege", L"SeCreatePermanentPrivilege", L"SeBackupPrivilege", L"SeRestorePrivilege", L"SeShutdownPrivilege", L"SeDebugPrivilege",
        L"SeAuditPrivilege", L"SeSystemEnvironmentPrivilege", L"SeChangeNotifyPrivilege", L"SeRemoteShutdownPrivilege", L"SeUndockPrivilege", L"SeSyncAgentPrivilege", L"SeEnableDelegationPrivilege",
        L"SeManageVolumePrivilege", L"SeImpersonatePrivilege", L"SeCreateGlobalPrivilege", L"SeTrustedCredManAccessPrivilege", L"SeRelabelPrivilege", L"SeIncreaseWorkingSetPrivilege",
        L"SeTimeZonePrivilege", L"SeCreateSymbolicLinkPrivilege", L"SeDelegateSessionUserImpersonatePrivilege" };
    return (l >= 0 && l < (int)(sizeof(n) / sizeof(n[0]))) ? n[l] : L"Privilegio " + std::to_wstring(l);
}
bool TokenInfo::hasSid(const std::wstring& s, bool forDeny) const {
    if (s == userSid) return true;
    for (auto& g : groups) if (g.sid == s) {
        bool enabled = g.attrs & 0x4, denyOnly = g.attrs & 0x10;
        if (enabled) return true;
        if (denyOnly && forDeny) return true;
    }
    return false;
}

u16 SecDesc::control() const {
    u16 c = 0x8000; // SE_SELF_RELATIVE
    if (daclPresent) c |= 0x4; if (saclPresent) c |= 0x10; if (daclProtected) c |= 0x1000;
    return c;
}
static std::wstring rightsSddl(u32 m) {
    if (m == 0x10000000) return L"GA";
    std::wstring r; u32 rest = m;
    auto take = [&](u32 bits, const wchar_t* s) { if ((rest & bits) == bits && bits) { r += s; rest &= ~bits; } };
    take(0x80000000, L"GR"); take(0x40000000, L"GW"); take(0x20000000, L"GX"); take(0x10000000, L"GA");
    take(0x1F01FF, L"FA"); take(0x120089, L"FR"); take(0x120116, L"FW"); take(0x1200A0, L"FX");
    take(0x20000, L"RC"); take(0x40000, L"WD"); take(0x80000, L"WO"); take(0x10000, L"SD");
    if (rest) r += hexw(rest);
    return r;
}
std::wstring SecDesc::sddl() const {
    std::wstring s = L"O:" + SidAlias(owner) + L"G:" + SidAlias(group);
    if (daclPresent) {
        s += L"D:"; if (daclProtected) s += L"P";
        if (nullDacl) s += L"NO_ACCESS_CONTROL";
        for (auto& a : dacl) {
            std::wstring fl; if (a.flags & 1) fl += L"OI"; if (a.flags & 2) fl += L"CI"; if (a.flags & 8) fl += L"IO"; if (a.flags & 0x10) fl += L"ID";
            s += L"(" + std::wstring(a.type == 1 ? L"D" : L"A") + L";" + fl + L";" + rightsSddl(a.mask) + L";;;" + SidAlias(a.sid) + L")";
        }
    }
    if (saclPresent && !sacl.empty()) {
        s += L"S:";
        for (auto& a : sacl) { std::wstring m; if (a.mask & 1) m += L"NW"; if (a.mask & 2) m += L"NR"; if (a.mask & 4) m += L"NX"; s += L"(ML;;" + m + L";;;" + SidAlias(a.sid) + L")"; }
    }
    return s;
}
bool ParseSddl(const std::wstring& in, SecDesc& o, std::wstring& err) {
    o = SecDesc(); o.daclPresent = false;
    std::wstring s; for (wchar_t c : in) if (!iswspace(c)) s += c;
    size_t i = 0;
    auto readSid = [&]() { std::wstring r; if (i + 1 < s.size() && s[i] == L'S' && s[i + 1] == L'-') { while (i < s.size() && (iswalnum(s[i]) || s[i] == L'-')) r += s[i++]; return r; } r = s.substr(i, 2); i += 2; return aliasToSid(r); };
    auto parseAces = [&](std::vector<Ace>& list, bool sacl) -> bool {
        while (i < s.size() && s[i] == L'(') {
            size_t e = s.find(L')', i); if (e == std::wstring::npos) { err = L"Falta ')' en una ACE"; return false; }
            auto parts = splitw(s.substr(i + 1, e - i - 1), L';');
            if (parts.size() < 6) { err = L"ACE mal formada: " + s.substr(i, e - i + 1) + L" (formato: tipo;flags;derechos;;;SID)"; return false; }
            Ace a;
            if (parts[0] == L"A") a.type = 0; else if (parts[0] == L"D") a.type = 1; else if (parts[0] == L"ML") a.type = 0x11;
            else { err = L"Tipo de ACE no soportado: " + parts[0] + L" (usa A, D o ML)"; return false; }
            std::wstring f = parts[1];
            for (size_t k = 0; k + 1 < f.size() + 1 && k < f.size(); k += 2) { std::wstring x = f.substr(k, 2); if (x == L"OI") a.flags |= 1; else if (x == L"CI") a.flags |= 2; else if (x == L"NP") a.flags |= 4; else if (x == L"IO") a.flags |= 8; else if (x == L"ID") a.flags |= 0x10; }
            std::wstring r = parts[2];
            if (startsw(r, L"0x")) a.mask = (u32)std::wcstoul(r.c_str(), nullptr, 16);
            else for (size_t k = 0; k + 1 < r.size() + 1 && k < r.size(); k += 2) {
                std::wstring x = r.substr(k, 2);
                if (x == L"GA") a.mask |= 0x10000000; else if (x == L"GR") a.mask |= 0x80000000; else if (x == L"GW") a.mask |= 0x40000000; else if (x == L"GX") a.mask |= 0x20000000;
                else if (x == L"FA") a.mask |= 0x1F01FF; else if (x == L"FR") a.mask |= 0x120089; else if (x == L"FW") a.mask |= 0x120116; else if (x == L"FX") a.mask |= 0x1200A0;
                else if (x == L"RC") a.mask |= 0x20000; else if (x == L"WD") a.mask |= 0x40000; else if (x == L"WO") a.mask |= 0x80000; else if (x == L"SD") a.mask |= 0x10000;
                else if (x == L"NW") a.mask |= 1; else if (x == L"NR") a.mask |= 2; else if (x == L"NX") a.mask |= 4;
                else if (x == L"CC") a.mask |= 1; else if (x == L"DC") a.mask |= 2; else if (x == L"LC") a.mask |= 4; else if (x == L"SW") a.mask |= 8; else if (x == L"RP") a.mask |= 0x10;
                else if (x == L"WP") a.mask |= 0x20; else if (x == L"DT") a.mask |= 0x40; else if (x == L"LO") a.mask |= 0x80; else if (x == L"CR") a.mask |= 0x100;
                else { err = L"Derecho SDDL desconocido: " + x; return false; }
            }
            std::wstring sid = parts[5]; a.sid = (sid.size() == 2) ? aliasToSid(sid) : sid;
            if (!startsw(a.sid, L"S-1-")) { err = L"SID desconocido en SDDL: " + sid; return false; }
            if (sacl != (a.type == 0x11) && a.type == 0x11) { err = L"Las ACE ML van en la SACL (S:)"; return false; }
            list.push_back(a); i = e + 1;
        }
        return true;
    };
    while (i < s.size()) {
        if (s.compare(i, 2, L"O:") == 0) { i += 2; o.owner = readSid(); continue; }
        if (s.compare(i, 2, L"G:") == 0) { i += 2; o.group = readSid(); continue; }
        if (s.compare(i, 2, L"D:") == 0) {
            i += 2; o.daclPresent = true;
            while (i < s.size() && s[i] != L'(' && s[i] != L'S' && s[i] != L'O' && s[i] != L'G') { if (s[i] == L'P') o.daclProtected = true; i++; }
            if (!parseAces(o.dacl, false)) return false; continue;
        }
        if (s.compare(i, 2, L"S:") == 0) { i += 2; o.saclPresent = true; while (i < s.size() && s[i] != L'(') i++; if (!parseAces(o.sacl, true)) return false; continue; }
        err = L"SDDL no válido cerca de «" + s.substr(i, 12) + L"»"; return false;
    }
    if (!o.daclPresent) { err = L"El SDDL de IoCreateDeviceSecure debe incluir una DACL (D:…)"; return false; }
    return true;
}

AccessResult AccessCheck(const SecDesc& sd, const TokenInfo& tok, u32 desired, const GenericMapping& gm) {
    AccessResult r;
    bool maxAllowed = desired & 0x2000000;
    u32 want = MapGeneric(desired & ~0x2000000u, gm);
    r.desiredMapped = want;
    r.trace.push_back(L"Acceso pedido: " + hexw(desired, 8) + L" → mapeo genérico (GENERIC_MAPPING de File/Device) → " + hexw(want, 8) + L" = " + AccessMaskText(want));
    if (want & 0x1000000) {
        if (!tok.privEnabled(8)) { r.status = 0xC0000061; r.missing = 0x1000000; r.reason = L"ACCESS_SYSTEM_SECURITY requiere SeSecurityPrivilege habilitado"; r.trace.push_back(r.reason); return r; }
        r.granted |= 0x1000000; want &= ~0x1000000u;
    }
    // Integridad obligatoria (Mandatory Integrity Control)
    u32 objIl = 0x2000, policy = 1; bool explicitLabel = false;
    for (auto& a : sd.sacl) if (a.type == 0x11) { objIl = (u32)std::wcstoul(a.sid.substr(7).c_str(), nullptr, 10); policy = a.mask; explicitLabel = true; }
    r.trace.push_back(L"MIC: integridad del token " + IntegrityName(tok.integrity) + L"; etiqueta del objeto " + IntegrityName(objIl) + (explicitLabel ? L"" : L" (sin etiqueta explícita → Medium + NO_WRITE_UP por defecto)"));
    u32 labelDenied = 0;
    if (tok.integrity < objIl) {
        if (policy & 1) labelDenied |= gm.w & ~0x100000u & ~0x20000u;
        if (policy & 2) labelDenied |= gm.r & ~0x100000u & ~0x20000u;
        if (policy & 4) labelDenied |= gm.x & ~0x100000u & ~0x20000u;
        if (labelDenied) r.trace.push_back(L"MIC: el token tiene MENOS integridad que el objeto → se niegan " + AccessMaskText(labelDenied) + L" (NO_WRITE_UP/NO_READ_UP)");
    }
    u32 granted = 0, denied = 0;
    if (!sd.daclPresent || sd.nullDacl) { granted = 0x1F01FF; r.trace.push_back(L"DACL NULA: el objeto concede todo a todos (peligroso)"); }
    else {
        if (sd.dacl.empty()) r.trace.push_back(L"DACL vacía: nadie tiene acceso");
        bool isOwner = tok.hasSid(sd.owner, false);
        if (isOwner) { granted |= 0x20000 | 0x40000; r.trace.push_back(L"El token es propietario (" + SidName(sd.owner) + L") → READ_CONTROL y WRITE_DAC implícitos"); }
        int idx = 0;
        for (auto& a : sd.dacl) {
            idx++;
            if (a.flags & 8) continue;
            u32 m = MapGeneric(a.mask, gm);
            bool match = tok.hasSid(a.sid, a.type == 1);
            std::wstring line = L"ACE[" + std::to_wstring(idx) + L"] " + (a.type == 1 ? L"DENY " : L"ALLOW ") + SidName(a.sid) + L" " + AccessMaskText(m) + L" → ";
            if (!match) { r.trace.push_back(line + L"no aplica (el token no contiene ese SID)"); continue; }
            if (a.type == 1) { u32 d = m & ~granted; denied |= d; r.trace.push_back(line + (d ? L"NIEGA " + AccessMaskText(d) : L"sin efecto")); }
            else { u32 g2 = m & ~denied; granted |= g2; r.trace.push_back(line + L"concede " + AccessMaskText(g2)); }
        }
    }
    if (tok.privEnabled(9) && (want & 0x80000)) { granted |= 0x80000; r.trace.push_back(L"SeTakeOwnershipPrivilege → WRITE_OWNER"); }
    granted &= ~labelDenied;
    if (maxAllowed) {
        r.granted |= granted & 0x1F01FF;
        if (!r.granted) { r.status = 0xC0000022; r.reason = L"MAXIMUM_ALLOWED: el token no obtiene ningún derecho"; return r; }
        r.ok = true; r.trace.push_back(L"MAXIMUM_ALLOWED → concedido " + AccessMaskText(r.granted)); return r;
    }
    u32 missing = want & ~granted;
    if (missing) {
        r.status = 0xC0000022; r.missing = missing; r.byLabel = (missing & labelDenied) != 0;
        r.reason = L"Faltan derechos: " + AccessMaskText(missing) + (r.byLabel ? L" (bloqueados por el nivel de integridad)" : (denied & missing) ? L" (una ACE DENY los niega)" : L" (ninguna ACE los concede a los SIDs del token)");
        r.trace.push_back(L"Resultado: ACCESO DENEGADO. " + r.reason);
        return r;
    }
    r.ok = true; r.granted |= want; r.status = 0;
    r.trace.push_back(L"Resultado: concedido " + AccessMaskText(r.granted));
    return r;
}
}
