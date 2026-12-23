// FaceLink Credential Provider (lock screen / sign-in).
//
// Adds a "FaceLink 人脸解锁" credential tile for one configured Windows account.
// FaceLinkWatch.exe answers the phone's signed face-match result and hands the
// phone's RSA signature to us over a session-local named pipe.  Only when the
// signature (made over a nonce that *we* issued) verifies and the face score is
// >= 0.50 do we ask LogonUI to re-enumerate; GetCredentialCount then reports
// "auto-logon with default credential" and GetSerialization returns the stored
// Windows credential (protected with CredProtect for local accounts, or
// CredPackAuthenticationBuffer for Microsoft / online accounts).
//
// Build with -DFACELINK_TESTING to read config and data from the directory named
// by the FACELINK_TEST_DIR environment variable (used only by the self-test).
#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <credentialprovider.h>
#include <shlwapi.h>
#include <propkey.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <sddl.h>
#include <wincred.h>
#include <ntsecapi.h>
#include <process.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <cwchar>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <regex>

// ---------------------------------------------------------------------------
// Identifiers
// ---------------------------------------------------------------------------
// {C4E7A2D1-5B93-4F06-8A2E-1D7B6C3F9E02}
static const GUID CLSID_FaceLinkProvider = {
    0xc4e7a2d1, 0x5b93, 0x4f06, {0x8a, 0x2e, 0x1d, 0x7b, 0x6c, 0x3f, 0x9e, 0x02}};
// Identity_LocalUserProvider {A198529B-730F-4089-B646-A12557F5665E}
static const GUID GUID_IdentityLocalUserProvider = {
    0xa198529b, 0x730f, 0x4089, {0xb6, 0x46, 0xa1, 0x25, 0x57, 0xf5, 0x66, 0x5e}};
// PKEY_Identity_QualifiedUserName {DA520E51-F4E9-4739-AC82-02E0A95C9030}, 100
static const PROPERTYKEY PKEY_QualifiedUserName = {
    {0xda520e51, 0xf4e9, 0x4739, {0xac, 0x82, 0x02, 0xe0, 0xa9, 0x5c, 0x90, 0x30}}, 100};
// CPFG_CREDENTIAL_PROVIDER_LOGO / CPFG_CREDENTIAL_PROVIDER_LABEL
static const GUID CPFG_Logo = {0x2d837775, 0xf6cd, 0x464e,
                               {0xa7, 0x45, 0x48, 0x2f, 0xd0, 0xb4, 0x74, 0x93}};
static const GUID CPFG_Label = {0x286bbff3, 0xbad4, 0x438f,
                                {0xb0, 0x07, 0x79, 0xb7, 0x26, 0x7c, 0x3d, 0x48}};

static const wchar_t kPipeName[] = L"\\\\.\\pipe\\FaceLink.Unlock";
// CRT headers in this toolchain do not define the CredPack flags.
#ifndef CRED_PACK_PROTECTED_CREDENTIALS
#define CRED_PACK_PROTECTED_CREDENTIALS 0x1
#define CRED_PACK_ID_PROVIDER_CREDENTIALS 0x8
#endif
static const char kEntropy[] = "FaceLink.Credential.v1";  // DPAPI entropy, shared with setup
static const DWORD kNonceWindowMs = 15000;                // phone proof must arrive this fast
static const DWORD kApprovalWindowMs = 15000;             // approved state stays valid this long
static const ULONG kMaxMessage = 2048;

enum FieldId { FI_TILEIMAGE = 0, FI_LABEL, FI_STATUS, FI_COUNT };

static const CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR kFields[FI_COUNT] = {
    {FI_TILEIMAGE, CPFT_TILE_IMAGE, (LPWSTR)L"FaceLink", CPFG_Logo},
    {FI_LABEL, CPFT_LARGE_TEXT, (LPWSTR)L"FaceLink 人脸解锁", CPFG_Label},
    {FI_STATUS, CPFT_SMALL_TEXT, (LPWSTR)L"状态", {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}}},
};

static volatile LONG g_objects = 0;  // provider + credential + server locks

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
static std::wstring DataDir() {
#ifdef FACELINK_TESTING
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"FACELINK_TEST_DIR", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return std::wstring(buf, n);
#endif
    return L"C:\\ProgramData\\FaceLink";
}

static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string o((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &o[0], n, nullptr, nullptr);
    return o;
}

static std::mutex g_log_mu;
static void Log(const wchar_t* fmt, ...) {
    wchar_t msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vswprintf(msg, 1023, fmt, ap);
    va_end(ap);
    msg[1023] = L'\0';

    SYSTEMTIME st;
    GetLocalTime(&st);
    char prefix[64];
    int plen = snprintf(prefix, sizeof(prefix), "%04d-%02d-%02d %02d:%02d:%02d.%03d ",
                        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                        st.wMilliseconds);
    std::string body = WideToUtf8(msg);
    std::wstring path = DataDir() + L"\\provider.log";
    std::lock_guard<std::mutex> lk(g_log_mu);
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD wrote;
    WriteFile(h, prefix, (DWORD)plen, &wrote, nullptr);
    WriteFile(h, body.data(), (DWORD)body.size(), &wrote, nullptr);
    const char eol[] = "\r\n";
    WriteFile(h, eol, 2, &wrote, nullptr);
    CloseHandle(h);
}

static bool ReadWholeFile(const std::wstring& path, std::vector<BYTE>& out, DWORD maxSize) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    bool ok = false;
    if (GetFileSizeEx(h, &size) && size.QuadPart > 0 && size.QuadPart <= (LONGLONG)maxSize) {
        out.resize((size_t)size.QuadPart);
        DWORD got = 0;
        ok = ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size();
        if (!ok) out.clear();
    }
    CloseHandle(h);
    return ok;
}

static std::string B64Encode(const BYTE* data, DWORD len) {
    DWORD chars = 0;
    if (!CryptBinaryToStringA(data, len, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &chars))
        return std::string();
    std::string out((size_t)chars, '\0');
    if (!CryptBinaryToStringA(data, len, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, &out[0], &chars))
        return std::string();
    while (!out.empty() && (out.back() == '\0' || out.back() == '\r' || out.back() == '\n'))
        out.pop_back();
    return out;
}

static bool B64Decode(const std::string& text, std::vector<BYTE>& out) {
    out.clear();
    if (text.empty() || text.size() > 1024) return false;
    DWORD need = 0;
    if (!CryptStringToBinaryA(text.c_str(), (DWORD)text.size(), CRYPT_STRING_BASE64, nullptr, &need,
                              nullptr, nullptr))
        return false;
    if (need == 0 || need > 1024) return false;
    out.resize(need);
    DWORD got = need;
    if (!CryptStringToBinaryA(text.c_str(), (DWORD)text.size(), CRYPT_STRING_BASE64, out.data(), &got,
                              nullptr, nullptr))
        return false;
    out.resize(got);
    return true;
}

// ---------------------------------------------------------------------------
// Configuration (HKLM\SOFTWARE\FaceLink, admin-writable only)
//   Enabled            REG_DWORD  1 = provider may appear
//   UserSid            REG_SZ     SID of the one account FaceLink may unlock
//   QualifiedUserName  REG_SZ     fallback if ICredentialProviderUser has none
//   LocalAccount       REG_DWORD  1 = local account, 0 = Microsoft/online account
// ---------------------------------------------------------------------------
struct CpConfig {
    bool enabled = false;
    std::wstring sid;
    std::wstring qualified;
    bool local = true;
};

static CpConfig LoadConfig() {
    CpConfig c;
#ifdef FACELINK_TESTING
    std::vector<BYTE> raw;
    if (!ReadWholeFile(DataDir() + L"\\config.txt", raw, 8192)) return c;
    std::string text((const char*)raw.data(), raw.size());
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        pos = nl + 1;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "enabled") c.enabled = (v == "1");
        else if (k == "sid") c.sid = Utf8ToWide(v);
        else if (k == "qualified") c.qualified = Utf8ToWide(v);
        else if (k == "local") c.local = (v != "0");
    }
#else
    HKEY k;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\FaceLink", 0,
                      KEY_READ | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS)
        return c;
    DWORD v = 0, sz = sizeof(v), type = 0;
    if (RegQueryValueExW(k, L"Enabled", nullptr, &type, (BYTE*)&v, &sz) == ERROR_SUCCESS &&
        type == REG_DWORD)
        c.enabled = (v == 1);
    wchar_t buf[512];
    sz = sizeof(buf);
    if (RegQueryValueExW(k, L"UserSid", nullptr, &type, (BYTE*)buf, &sz) == ERROR_SUCCESS &&
        type == REG_SZ) {
        buf[511] = L'\0';
        c.sid = buf;
    }
    sz = sizeof(buf);
    if (RegQueryValueExW(k, L"QualifiedUserName", nullptr, &type, (BYTE*)buf, &sz) == ERROR_SUCCESS &&
        type == REG_SZ) {
        buf[511] = L'\0';
        c.qualified = buf;
    }
    v = 1;
    sz = sizeof(v);
    if (RegQueryValueExW(k, L"LocalAccount", nullptr, &type, (BYTE*)&v, &sz) == ERROR_SUCCESS &&
        type == REG_DWORD)
        c.local = (v != 0);
    RegCloseKey(k);
#endif
    return c;
}

// ---------------------------------------------------------------------------
// Phone proof: RSA-2048 PKCS#1 v1.5 / SHA-256 over "FaceLink-Lab-v1\n" + nonce + result
// (identical to DeviceProof.SignedData in the C# side).  Public key blob:
// C:\ProgramData\FaceLink\device.pub (BCRYPT_RSAPUBLIC_BLOB).
// ---------------------------------------------------------------------------
static bool LoadDeviceKey(std::vector<BYTE>& blob) {
    if (!ReadWholeFile(DataDir() + L"\\device.pub", blob, 2048)) return false;
    if (blob.size() < 24) {
        blob.clear();
        return false;
    }
    return true;
}

static bool VerifyPhoneProof(const std::vector<BYTE>& pubBlob, const BYTE nonce[32],
                             const std::string& result, const std::vector<BYTE>& sig) {
    if (sig.size() != 256) return false;  // RSA-2048
    BCRYPT_ALG_HANDLE hSha = nullptr, hRsa = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    bool ok = false;
    UCHAR hash[32];
    do {
        if (BCryptOpenAlgorithmProvider(&hSha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) break;
        if (BCryptCreateHash(hSha, &hHash, nullptr, 0, nullptr, 0, 0) != 0) break;
        static const char prefix[] = "FaceLink-Lab-v1\n";
        if (BCryptHashData(hHash, (PUCHAR)prefix, sizeof(prefix) - 1, 0) != 0) break;
        if (BCryptHashData(hHash, (PUCHAR)nonce, 32, 0) != 0) break;
        if (BCryptHashData(hHash, (PUCHAR)result.data(), (ULONG)result.size(), 0) != 0) break;
        if (BCryptFinishHash(hHash, hash, 32, 0) != 0) break;
        if (BCryptOpenAlgorithmProvider(&hRsa, BCRYPT_RSA_ALGORITHM, nullptr, 0) != 0) break;
        if (BCryptImportKeyPair(hRsa, nullptr, BCRYPT_RSAPUBLIC_BLOB, &hKey,
                                (PUCHAR)pubBlob.data(), (ULONG)pubBlob.size(), 0) != 0)
            break;
        BCRYPT_PKCS1_PADDING_INFO pad = {L"SHA256"};
        ok = BCryptVerifySignature(hKey, &pad, hash, 32, (PUCHAR)sig.data(), (ULONG)sig.size(),
                                   BCRYPT_PAD_PKCS1) == 0;
    } while (false);
    if (hKey) BCryptDestroyKey(hKey);
    if (hHash) BCryptDestroyHash(hHash);
    if (hRsa) BCryptCloseAlgorithmProvider(hRsa, 0);
    if (hSha) BCryptCloseAlgorithmProvider(hSha, 0);
    return ok;
}

// Same grammar as LoginProbe.Frame, and the score must pass the 0.50 threshold.
static bool ValidMatchResult(const std::string& r, double* scoreOut) {
    static const std::regex re("^SCREEN_(ON|OFF) (LOCKED )?MATCH ([01]\\.[0-9]{3}) [0-9]{1,5}ms$",
                               std::regex::ECMAScript);
    std::smatch m;
    if (!std::regex_match(r, m, re)) return false;
    double score = atof(m[3].str().c_str());
    if (!(score >= 0.50 && score <= 1.0)) return false;
    if (scoreOut) *scoreOut = score;
    return true;
}

// ---------------------------------------------------------------------------
// Stored Windows credential (DPAPI LocalMachine, entropy kEntropy):
// C:\ProgramData\FaceLink\credential.dat = UTF-16LE password.
// ---------------------------------------------------------------------------
static bool LoadPassword(std::vector<wchar_t>& pw, std::wstring& err) {
    std::vector<BYTE> blob;
    if (!ReadWholeFile(DataDir() + L"\\credential.dat", blob, 8192)) {
        err = L"credential.dat missing";
        return false;
    }
    DATA_BLOB in = {(DWORD)blob.size(), blob.data()};
    DATA_BLOB ent = {(DWORD)(sizeof(kEntropy) - 1), (BYTE*)kEntropy};
    DATA_BLOB out = {};
    if (!CryptUnprotectData(&in, nullptr, &ent, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        err = L"CryptUnprotectData failed";
        return false;
    }
    bool ok = out.cbData >= 2 && out.cbData <= 1024 && (out.cbData % 2) == 0;
    if (ok) {
        size_t chars = out.cbData / 2;
        pw.assign(chars, L'\0');
        memcpy(pw.data(), out.pbData, out.cbData);
        pw.push_back(L'\0');
    }
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    if (!ok) err = L"credential.dat malformed";
    return ok;
}

// ---------------------------------------------------------------------------
// Serialization for LogonUI (same scheme as the Windows SDK / pGina sample)
// ---------------------------------------------------------------------------
static bool NegotiateAuthPackage(ULONG* pkgOut) {
    HANDLE lsa = nullptr;
    NTSTATUS cs = LsaConnectUntrusted(&lsa);
    if (cs != 0) {
        Log(L"LsaConnectUntrusted failed st=0x%08X", (unsigned)cs);
        return false;
    }
    static const char kNego[] = "Negotiate";
    LSA_STRING name;
    name.Length = (USHORT)(sizeof(kNego) - 1);
    name.MaximumLength = (USHORT)sizeof(kNego);
    name.Buffer = (PCHAR)kNego;
    ULONG pkg = 0;
    NTSTATUS st = LsaLookupAuthenticationPackage(lsa, &name, &pkg);
    LsaDeregisterLogonProcess(lsa);
    if (st != 0) {
        Log(L"LsaLookupAuthenticationPackage failed st=0x%08X", (unsigned)st);
        return false;
    }
    *pkgOut = pkg;  // package id 0 is valid on current Windows builds
    return true;
}

static HRESULT PackKerbUnlock(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus, const std::wstring& domain,
                              const std::wstring& user, const std::wstring& pw, BYTE** out, DWORD* cb) {
    auto bytes = [](const std::wstring& s) { return DWORD(s.size() * sizeof(wchar_t)); };
    DWORD total = sizeof(KERB_INTERACTIVE_UNLOCK_LOGON) + bytes(domain) + bytes(user) + bytes(pw);
    BYTE* buf = (BYTE*)CoTaskMemAlloc(total);
    if (!buf) return E_OUTOFMEMORY;
    ZeroMemory(buf, total);
    KERB_INTERACTIVE_UNLOCK_LOGON* k = (KERB_INTERACTIVE_UNLOCK_LOGON*)buf;
    KERB_INTERACTIVE_LOGON& kil = k->Logon;
    kil.MessageType = cpus == CPUS_UNLOCK_WORKSTATION ? KerbWorkstationUnlockLogon
                                                        : KerbInteractiveLogon;
    BYTE* p = buf + sizeof(KERB_INTERACTIVE_UNLOCK_LOGON);
    auto put = [&](UNICODE_STRING& us, const std::wstring& s) {
        us.Length = us.MaximumLength = (USHORT)bytes(s);
        if (us.Length) memcpy(p, s.data(), us.Length);
        us.Buffer = (PWSTR)(p - buf);  // offset from start of buffer, per the packed format
        p += us.Length;
    };
    put(kil.LogonDomainName, domain);
    put(kil.UserName, user);
    put(kil.Password, pw);
    *out = buf;
    *cb = total;
    return S_OK;
}

static HRESULT BuildSerialization(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus, bool local,
                                  const std::wstring& qualified, const std::vector<wchar_t>& pw,
                                  CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* out) {
    ZeroMemory(out, sizeof(*out));
    ULONG pkg = 0;
    if (!NegotiateAuthPackage(&pkg)) return E_FAIL;
    HRESULT hr = E_FAIL;
    if (local) {
        size_t slash = qualified.find(L'\\');
        std::wstring domain = slash == std::wstring::npos ? L"." : qualified.substr(0, slash);
        std::wstring user = slash == std::wstring::npos ? qualified : qualified.substr(slash + 1);
        std::wstring plain(pw.data());
        std::wstring prot = plain;
        CRED_PROTECTION_TYPE pt = CredUnprotected;
        if (CredIsProtectedW(&plain[0], &pt) && pt == CredUnprotected) {
            DWORD need = 0;
            CredProtectW(FALSE, &plain[0], (DWORD)(plain.size() + 1), nullptr, &need, nullptr);
            if (need > 0) {
                std::vector<wchar_t> buf(need, L'\0');
                DWORD wrote = need;
                if (CredProtectW(FALSE, &plain[0], (DWORD)(plain.size() + 1), buf.data(), &wrote,
                                 nullptr))
                    prot.assign(buf.data());
                SecureZeroMemory(buf.data(), buf.size() * sizeof(wchar_t));
            }
        }
        hr = PackKerbUnlock(cpus, domain, user, prot, &out->rgbSerialization, &out->cbSerialization);
        SecureZeroMemory(&plain[0], plain.size() * sizeof(wchar_t));
        SecureZeroMemory(&prot[0], prot.size() * sizeof(wchar_t));
    } else {
        // Microsoft / online identity: pack through the identity provider format.
        DWORD flags = CRED_PACK_PROTECTED_CREDENTIALS | CRED_PACK_ID_PROVIDER_CREDENTIALS;
        DWORD cb = 0;
        CredPackAuthenticationBufferW(flags, (LPWSTR)qualified.c_str(), (LPWSTR)pw.data(), nullptr,
                                      &cb);
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && cb > 0) {
            out->rgbSerialization = (BYTE*)CoTaskMemAlloc(cb);
            if (!out->rgbSerialization) return E_OUTOFMEMORY;
            if (CredPackAuthenticationBufferW(flags, (LPWSTR)qualified.c_str(), (LPWSTR)pw.data(),
                                              out->rgbSerialization, &cb)) {
                out->cbSerialization = cb;
                hr = S_OK;
            } else {
                CoTaskMemFree(out->rgbSerialization);
                out->rgbSerialization = nullptr;
            }
        }
    }
    if (SUCCEEDED(hr)) {
        out->ulAuthenticationPackage = pkg;
        out->clsidCredentialProvider = CLSID_FaceLinkProvider;
    }
    return hr;
}

// Windows remembers the provider used for the last successful logon in
// LogonUI\LastLoggedOnProvider and shows that provider first on the next lock
// screen.  A face unlock must not replace the PIN pad as the default sign-in
// option, so put the user's previous provider (PIN / password, saved by
// setup\install.ps1 in HKLM\SOFTWARE\FaceLink\DefaultProvider) back whenever
// Windows points the value at us.  Runs as SYSTEM inside LogonUI.
static void RestoreDefaultProviderIfNeeded() {
#ifndef FACELINK_TESTING
    wchar_t ours[64] = {};
    if (!StringFromGUID2(CLSID_FaceLinkProvider, ours, 64)) return;
    HKEY cfg = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\FaceLink", 0, KEY_READ | KEY_WOW64_64KEY,
                      &cfg) != ERROR_SUCCESS)
        return;
    wchar_t def[128] = {};
    DWORD sz = sizeof(def), type = 0;
    bool haveDef = RegQueryValueExW(cfg, L"DefaultProvider", nullptr, &type, (BYTE*)def, &sz) ==
                       ERROR_SUCCESS && type == REG_SZ && def[0] != 0 && _wcsicmp(def, ours) != 0;
    RegCloseKey(cfg);
    if (!haveDef) return;
    def[127] = L'\0';
    static const wchar_t kLogonUi[] =
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\LogonUI";
    auto fixKey = [&](HKEY root, const wchar_t* sub) {
        HKEY k = nullptr;
        if (RegOpenKeyExW(root, sub, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, &k) !=
            ERROR_SUCCESS)
            return;
        wchar_t cur[128] = {};
        DWORD csz = sizeof(cur);
        if (RegQueryValueExW(k, L"LastLoggedOnProvider", nullptr, &type, (BYTE*)cur, &csz) ==
                ERROR_SUCCESS && type == REG_SZ && _wcsicmp(cur, ours) == 0) {
            if (RegSetValueExW(k, L"LastLoggedOnProvider", 0, REG_SZ, (const BYTE*)def,
                               (DWORD)((wcslen(def) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS)
                Log(L"restored LastLoggedOnProvider -> %ls", def);
        }
        RegCloseKey(k);
    };
    fixKey(HKEY_LOCAL_MACHINE, kLogonUi);
    std::wstring sd = std::wstring(kLogonUi) + L"\\SessionData";
    HKEY sess = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, sd.c_str(), 0, KEY_ENUMERATE_SUB_KEYS | KEY_WOW64_64KEY,
                      &sess) == ERROR_SUCCESS) {
        wchar_t name[128];
        for (DWORD i = 0;; ++i) {
            DWORD nlen = 128;
            if (RegEnumKeyExW(sess, i, name, &nlen, nullptr, nullptr, nullptr, nullptr) !=
                ERROR_SUCCESS)
                break;
            fixKey(sess, name);
        }
        RegCloseKey(sess);
    }
#endif
}

// ---------------------------------------------------------------------------
// Shared state between provider and credential object
// ---------------------------------------------------------------------------
struct CpShared {
    std::mutex mu;
    bool active = false;   // SetUsageScenario accepted
    bool matched = false;  // configured user found in the LogonUI user array
    CpConfig cfg;
    CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus = CPUS_INVALID;
    std::wstring sid;
    std::wstring qualified;
    bool local = true;

    // single-use approval produced by a verified phone proof
    bool approved = false;
    ULONGLONG approved_at = 0;
    bool pending_logon = false;

    // outstanding nonce for the pipe protocol
    bool has_nonce = false;
    ULONGLONG nonce_at = 0;
    BYTE nonce[32] = {};

    // LogonUI callback (guarded by mu, released in UnAdvise / destructor)
    ICredentialProviderEvents* events = nullptr;
    UINT_PTR ctx = 0;
};

// ---------------------------------------------------------------------------
// Overlapped named-pipe I/O helpers (the listener must always stay stoppable)
// ---------------------------------------------------------------------------
static bool WaitIo(HANDLE h, OVERLAPPED& ov, HANDLE stop, DWORD timeoutMs, DWORD* got) {
    HANDLE waits[2] = {stop, ov.hEvent};
    DWORD w = WaitForMultipleObjects(2, waits, FALSE, timeoutMs);
    if (w == WAIT_OBJECT_0 + 1) {
        DWORD n = 0;
        if (GetOverlappedResult(h, &ov, &n, FALSE)) {
            if (got) *got = n;
            return true;
        }
        return false;
    }
    CancelIoEx(h, &ov);
    DWORD n = 0;
    GetOverlappedResult(h, &ov, &n, TRUE);  // wait until the cancelled I/O is really done
    return false;
}

static bool PipeReadMessage(HANDLE h, std::string& out, HANDLE stop, DWORD timeoutMs) {
    out.clear();
    char buf[kMaxMessage];
    OVERLAPPED ov = {};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) return false;
    BOOL ok = ReadFile(h, buf, sizeof(buf), nullptr, &ov);
    DWORD got = 0;
    if (!ok) {
        DWORD e = GetLastError();
        if (e == ERROR_IO_PENDING) {
            if (!WaitIo(h, ov, stop, timeoutMs, &got)) {
                CloseHandle(ov.hEvent);
                return false;
            }
        } else {
            CloseHandle(ov.hEvent);
            return false;
        }
    } else {
        DWORD n = 0;
        GetOverlappedResult(h, &ov, &n, FALSE);
        got = n;
    }
    CloseHandle(ov.hEvent);
    if (got == 0) return false;
    // take the first line only (no pipelining is expected)
    const char* nl = (const char*)memchr(buf, '\n', got);
    size_t len = nl ? (size_t)(nl - buf) : (size_t)got;
    if (!nl && got >= sizeof(buf)) return false;  // overlong
    while (len > 0 && buf[len - 1] == '\r') --len;
    out.assign(buf, len);
    return true;
}

static bool PipeWriteMessage(HANDLE h, const std::string& text, HANDLE stop, DWORD timeoutMs) {
    size_t off = 0;
    while (off < text.size()) {
        OVERLAPPED ov = {};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ov.hEvent) return false;
        DWORD chunk = (DWORD)std::min<size_t>(text.size() - off, kMaxMessage);
        BOOL ok = WriteFile(h, text.data() + off, chunk, nullptr, &ov);
        DWORD wrote = 0;
        if (!ok) {
            DWORD e = GetLastError();
            if (e == ERROR_IO_PENDING) {
                if (!WaitIo(h, ov, stop, timeoutMs, &wrote)) {
                    CloseHandle(ov.hEvent);
                    return false;
                }
            } else {
                CloseHandle(ov.hEvent);
                return false;
            }
        } else {
            DWORD n = 0;
            GetOverlappedResult(h, &ov, &n, FALSE);
            wrote = n;
        }
        CloseHandle(ov.hEvent);
        if (wrote == 0) return false;
        off += wrote;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Credential object
// ---------------------------------------------------------------------------
class Credential final : public ICredentialProviderCredential2 {
public:
    explicit Credential(std::shared_ptr<CpShared> sh) : sh_(std::move(sh)) {
        InterlockedIncrement(&g_objects);
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == __uuidof(ICredentialProviderCredential) ||
            riid == __uuidof(ICredentialProviderCredential2)) {
            *ppv = static_cast<ICredentialProviderCredential2*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refs_);
        if (r == 0) delete this;
        return (ULONG)r;
    }

    // ICredentialProviderCredential
    HRESULT STDMETHODCALLTYPE Advise(ICredentialProviderCredentialEvents*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UnAdvise() override { return S_OK; }

    HRESULT STDMETHODCALLTYPE SetSelected(BOOL* autoLogon) override {
        if (!autoLogon) return E_POINTER;
        ULONGLONG now = GetTickCount64();
        std::lock_guard<std::mutex> lk(sh_->mu);
        *autoLogon = (sh_->approved && now - sh_->approved_at <= kApprovalWindowMs) ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetDeselected() override { return S_OK; }

    HRESULT STDMETHODCALLTYPE GetFieldState(DWORD id, CREDENTIAL_PROVIDER_FIELD_STATE* state,
                                            CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE* inter) override {
        if (!state || !inter) return E_POINTER;
        if (id >= FI_COUNT) return E_INVALIDARG;
        *inter = CPFIS_NONE;
        *state = (id == FI_STATUS) ? CPFS_DISPLAY_IN_SELECTED_TILE : CPFS_DISPLAY_IN_BOTH;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetStringValue(DWORD id, LPWSTR* out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id == FI_LABEL) return SHStrDupW(L"FaceLink 人脸解锁", out);
        if (id == FI_STATUS) {
            std::wstring s = StatusText();
            return SHStrDupW(s.c_str(), out);
        }
        return E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE GetBitmapValue(DWORD id, HBITMAP* out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != FI_TILEIMAGE) return E_INVALIDARG;
        *out = MakeTileBitmap(64);
        return *out ? S_OK : E_FAIL;
    }

    HRESULT STDMETHODCALLTYPE GetCheckboxValue(DWORD, BOOL*, LPWSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetSubmitButtonValue(DWORD, DWORD*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetComboBoxValueCount(DWORD, DWORD*, DWORD*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetComboBoxValueAt(DWORD, DWORD, LPWSTR*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetStringValue(DWORD, LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetCheckboxValue(DWORD, BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetComboBoxSelectedValue(DWORD, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CommandLinkClicked(DWORD) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE GetSerialization(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* resp,
                                               CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* cs,
                                               LPWSTR* status, CREDENTIAL_PROVIDER_STATUS_ICON* icon) override {
        if (!resp || !cs) return E_POINTER;
        *resp = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
        ZeroMemory(cs, sizeof(*cs));
        if (status) *status = nullptr;
        if (icon) *icon = CPSI_NONE;

        ULONGLONG now = GetTickCount64();
        bool ok = false;
        std::wstring qualified;
        bool local = true;
        CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus = CPUS_INVALID;
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            ok = sh_->approved && now - sh_->approved_at <= kApprovalWindowMs;
            sh_->approved = false;
            sh_->pending_logon = false;
            sh_->has_nonce = false;
            if (ok) {
                qualified = sh_->qualified;
                local = sh_->local;
                cpus = sh_->cpus;
            }
        }
        if (!ok) {
            if (status) SHStrDupW(L"请先用手机完成人脸识别", status);
            if (icon) *icon = CPSI_WARNING;
            return S_OK;
        }

        std::vector<wchar_t> pw;
        std::wstring err;
        if (!LoadPassword(pw, err)) {
            Log(L"GetSerialization: password unavailable (%ls)", err.c_str());
            if (status) SHStrDupW(L"FaceLink 解锁凭据不可用，请使用密码或 PIN 登录", status);
            if (icon) *icon = CPSI_ERROR;
            return S_OK;
        }
        HRESULT hr = BuildSerialization(cpus, local, qualified, pw, cs);
        SecureZeroMemory(pw.data(), pw.size() * sizeof(wchar_t));
        if (FAILED(hr)) {
            Log(L"GetSerialization: build failed hr=0x%08X", (unsigned)hr);
            if (cs->rgbSerialization) {
                CoTaskMemFree(cs->rgbSerialization);
                cs->rgbSerialization = nullptr;
                cs->cbSerialization = 0;
            }
            if (status) SHStrDupW(L"FaceLink 无法生成登录凭据，请使用密码或 PIN 登录", status);
            if (icon) *icon = CPSI_ERROR;
            return S_OK;
        }
        Log(L"GetSerialization: credential handed to LogonUI (user=%ls local=%d)", qualified.c_str(),
            local ? 1 : 0);
        *resp = CPGSR_RETURN_CREDENTIAL_FINISHED;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ReportResult(NTSTATUS st, NTSTATUS sub, LPWSTR* status,
                                           CREDENTIAL_PROVIDER_STATUS_ICON* icon) override {
        if (status) *status = nullptr;
        if (icon) *icon = CPSI_NONE;
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            sh_->approved = false;
            sh_->pending_logon = false;
            sh_->has_nonce = false;
        }
        if (st != 0) {
            Log(L"ReportResult: logon failed 0x%08X / 0x%08X", (unsigned)st, (unsigned)sub);
            if (status) SHStrDupW(L"Windows 未接受保存的凭据，请使用密码或 PIN 登录", status);
            if (icon) *icon = CPSI_ERROR;
        } else {
            Log(L"ReportResult: logon succeeded");
            RestoreDefaultProviderIfNeeded();
        }
        return S_OK;
    }

    // ICredentialProviderCredential2
    HRESULT STDMETHODCALLTYPE GetUserSid(LPWSTR* sid) override {
        if (!sid) return E_POINTER;
        *sid = nullptr;
        std::wstring s;
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            s = sh_->sid;
        }
        return s.empty() ? E_FAIL : SHStrDupW(s.c_str(), sid);
    }

private:
    ~Credential() { InterlockedDecrement(&g_objects); }

    std::wstring StatusText() {
        ULONGLONG now = GetTickCount64();
        std::lock_guard<std::mutex> lk(sh_->mu);
        if (sh_->approved && now - sh_->approved_at <= kApprovalWindowMs) return L"正在解锁…";
        return L"请使用手机完成人脸识别";
    }

    static HBITMAP MakeTileBitmap(int size) {
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = size;
        bi.bmiHeader.biHeight = -size;  // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC screen = GetDC(nullptr);
        HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp || !bits) {
            if (screen) ReleaseDC(nullptr, screen);
            if (bmp) DeleteObject(bmp);
            return nullptr;
        }
        HDC dc = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);
        HGDIOBJ oldBmp = SelectObject(dc, bmp);
        HBRUSH brush = CreateSolidBrush(RGB(0, 108, 100));
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(0, 108, 100));
        HGDIOBJ oldBrush = SelectObject(dc, brush);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        Ellipse(dc, 2, 2, size - 2, size - 2);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(pen);
        DeleteObject(brush);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        HFONT font = CreateFontW(-(size * 42 / 100), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oldFont = SelectObject(dc, font);
        RECT r = {0, 0, size, size};
        DrawTextW(dc, L"FL", 2, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, oldFont);
        DeleteObject(font);
        GdiFlush();
        // GDI drawing leaves alpha at 0; make every painted pixel opaque (DIB is top-down BGRX).
        DWORD* px = (DWORD*)bits;
        for (int i = 0; i < size * size; ++i)
            if ((px[i] & 0x00FFFFFF) != 0) px[i] |= 0xFF000000;
        SelectObject(dc, oldBmp);
        DeleteDC(dc);
        return bmp;
    }

    LONG refs_ = 1;
    std::shared_ptr<CpShared> sh_;
};

// ---------------------------------------------------------------------------
// Provider object
// ---------------------------------------------------------------------------
class Provider final : public ICredentialProvider, public ICredentialProviderSetUserArray {
public:
    Provider() : sh_(std::make_shared<CpShared>()) { InterlockedIncrement(&g_objects); }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == __uuidof(ICredentialProvider)) {
            *ppv = static_cast<ICredentialProvider*>(this);
        } else if (riid == __uuidof(ICredentialProviderSetUserArray)) {
            *ppv = static_cast<ICredentialProviderSetUserArray*>(this);
        } else {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refs_);
        if (r == 0) delete this;
        return (ULONG)r;
    }

    // ICredentialProvider
    HRESULT STDMETHODCALLTYPE SetUsageScenario(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus, DWORD) override {
        CpConfig cfg = LoadConfig();
        bool ok = cfg.enabled && !cfg.sid.empty() &&
                  (cpus == CPUS_UNLOCK_WORKSTATION || cpus == CPUS_LOGON);
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            sh_->cpus = cpus;
            sh_->active = false;
            sh_->matched = false;
            sh_->cfg = cfg;
            sh_->approved = false;
            sh_->pending_logon = false;
            sh_->has_nonce = false;
            if (!ok) {
                sh_->sid.clear();
                sh_->qualified.clear();
            }
        }
        Log(L"SetUsageScenario %d enabled=%d -> %s", (int)cpus, cfg.enabled ? 1 : 0,
            ok ? L"active" : L"inactive");
        if (!ok) return E_NOTIMPL;
        bool start = false;
        {
            std::lock_guard<std::mutex> lk(mu_);
            start = (events_ != nullptr);
        }
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            sh_->active = true;
        }
        if (start) StartListener();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetSerialization(const CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION*) override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE Advise(ICredentialProviderEvents* events, UINT_PTR ctx) override {
        if (!events) return E_POINTER;
        bool active;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (events_) events_->Release();
            events_ = events;
            events_->AddRef();
            ctx_ = ctx;
            std::lock_guard<std::mutex> lk2(sh_->mu);
            sh_->events = events;
            sh_->ctx = ctx;
            active = sh_->active;
        }
        Log(L"Advise ctx=0x%llX active=%d", (unsigned long long)ctx, active ? 1 : 0);
        if (active) StartListener();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE UnAdvise() override {
        StopListener();
        {
            std::lock_guard<std::mutex> lk(mu_);
            {
                std::lock_guard<std::mutex> lk2(sh_->mu);
                sh_->events = nullptr;
                sh_->ctx = 0;
            }
            if (events_) {
                events_->Release();
                events_ = nullptr;
            }
        }
        Log(L"UnAdvise");
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetFieldDescriptorCount(DWORD* count) override {
        if (!count) return E_POINTER;
        *count = FI_COUNT;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetFieldDescriptorAt(DWORD index,
                                                   CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (index >= FI_COUNT) return E_INVALIDARG;
        CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR* d = (CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR*)CoTaskMemAlloc(
            sizeof(CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR));
        if (!d) return E_OUTOFMEMORY;
        *d = kFields[index];
        d->pszLabel = nullptr;
        if (kFields[index].pszLabel && FAILED(SHStrDupW(kFields[index].pszLabel, &d->pszLabel))) {
            CoTaskMemFree(d);
            return E_OUTOFMEMORY;
        }
        *out = d;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetCredentialCount(DWORD* count, DWORD* def, BOOL* autoLogon) override {
        if (!count || !def || !autoLogon) return E_POINTER;
        ULONGLONG now = GetTickCount64();
        DWORD n = 0, d = CREDENTIAL_PROVIDER_NO_DEFAULT;
        BOOL a = FALSE;
        std::lock_guard<std::mutex> lk(sh_->mu);
        if (sh_->active && sh_->matched && cred_) n = 1;
        if (sh_->pending_logon) {
            sh_->pending_logon = false;
            if (sh_->approved && now - sh_->approved_at <= kApprovalWindowMs && n == 1) {
                d = 0;
                a = TRUE;
            }
        }
        *count = n;
        *def = d;
        *autoLogon = a;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetCredentialAt(DWORD index, ICredentialProviderCredential** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        std::lock_guard<std::mutex> lk(sh_->mu);
        if (index != 0 || !sh_->active || !sh_->matched || !cred_) return E_INVALIDARG;
        cred_->AddRef();
        *out = cred_;
        return S_OK;
    }

    // ICredentialProviderSetUserArray
    HRESULT STDMETHODCALLTYPE SetUserArray(ICredentialProviderUserArray* users) override {
        if (!users) return E_INVALIDARG;
        DWORD count = 0;
        if (FAILED(users->GetCount(&count))) count = 0;
        std::wstring cfgSid, cfgQualified;
        bool cfgLocal = true, active = false;
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            cfgSid = sh_->cfg.sid;
            cfgQualified = sh_->cfg.qualified;
            cfgLocal = sh_->cfg.local;
            active = sh_->active;
        }
        bool found = false;
        std::wstring sid, qualified;
        bool local = cfgLocal;
        for (DWORD i = 0; i < count && !found; ++i) {
            ICredentialProviderUser* u = nullptr;
            if (FAILED(users->GetAt(i, &u)) || !u) continue;
            PWSTR s = nullptr;
            if (SUCCEEDED(u->GetSid(&s)) && s && cfgSid == s) {
                found = true;
                sid = s;
                GUID prov = {};
                bool gotProv = SUCCEEDED(u->GetProviderID(&prov));
                if (gotProv) local = (IsEqualGUID(prov, GUID_IdentityLocalUserProvider) != 0);
                PWSTR qn = nullptr;
                if (SUCCEEDED(u->GetStringValue(PKEY_QualifiedUserName, &qn)) && qn && *qn) {
                    qualified = qn;
                } else {
                    qualified = cfgQualified;
                }
                if (qn) CoTaskMemFree(qn);
                if (qualified.empty()) qualified = cfgQualified;
                if (!gotProv) local = cfgLocal;
            }
            if (s) CoTaskMemFree(s);
            u->Release();
        }
        std::lock_guard<std::mutex> lk(sh_->mu);
        if (!active) {
            sh_->matched = false;
            return S_OK;
        }
        sh_->matched = found;
        if (found) {
            sh_->sid = sid;
            sh_->qualified = qualified;
            sh_->local = local;
            if (!cred_) cred_ = new (std::nothrow) Credential(sh_);  // provider owns the first ref
        }
        Log(L"SetUserArray count=%lu matched=%d qualified=%ls local=%d", count, found ? 1 : 0,
            found ? qualified.c_str() : L"-", local ? 1 : 0);
        return S_OK;
    }

private:
    ~Provider() {
        StopListener();
        {
            std::lock_guard<std::mutex> lk(mu_);
            {
                std::lock_guard<std::mutex> lk2(sh_->mu);
                sh_->events = nullptr;
                sh_->ctx = 0;
            }
            if (events_) {
                events_->Release();
                events_ = nullptr;
            }
        }
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            if (cred_) {
                cred_->Release();
                cred_ = nullptr;
            }
        }
        InterlockedDecrement(&g_objects);
    }

    // ---- listener thread ---------------------------------------------------
    static unsigned __stdcall ThreadThunk(void* self) {
        ((Provider*)self)->PipeLoop();
        return 0;
    }

    void StartListener() {
        std::lock_guard<std::mutex> lk(mu_);
        if (thread_) return;
        if (!stop_evt_) stop_evt_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        else ResetEvent(stop_evt_);
        if (!stop_evt_) return;
        unsigned tid = 0;
        thread_ = (HANDLE)_beginthreadex(nullptr, 0, &Provider::ThreadThunk, this, 0, &tid);
        if (!thread_) Log(L"listener thread create failed err=%lu", GetLastError());
    }

    void StopListener() {
        HANDLE t = nullptr, ev = nullptr;
        {
            std::lock_guard<std::mutex> lk(mu_);
            t = thread_;
            ev = stop_evt_;
        }
        if (!t) return;
        if (ev) SetEvent(ev);
        DWORD w = WaitForSingleObject(t, 5000);
        if (w == WAIT_OBJECT_0) {
            std::lock_guard<std::mutex> lk(mu_);
            CloseHandle(t);
            thread_ = nullptr;
            if (stop_evt_) {
                CloseHandle(stop_evt_);
                stop_evt_ = nullptr;
            }
            Log(L"listener stopped");
        } else {
            Log(L"listener stop timeout");
        }
    }

    void PipeLoop() {
        std::wstring sddl;
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            if (sh_->cfg.sid.empty()) return;
            // FaceLinkBoot service SID only: read/write bytes and synchronize, no instance creation.
            sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)"
                   L"(A;;0x00100083;;;S-1-5-80-3106703864-149116988-1241717647-1242358896-2085679359)"
                   L"(A;;GRGW;;;" + sh_->cfg.sid + L")";
        }
        PSECURITY_DESCRIPTOR sd = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd,
                                                                  nullptr)) {
            Log(L"pipe sddl failed err=%lu", GetLastError());
            return;
        }
        SECURITY_ATTRIBUTES sa = {};
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = sd;
        HANDLE stop = nullptr;
        {
            std::lock_guard<std::mutex> lk(mu_);
            stop = stop_evt_;
            if (stop) ResetEvent(stop);
        }
        Log(L"listener started");
        while (stop && WaitForSingleObject(stop, 0) != WAIT_OBJECT_0) {
            HANDLE h = CreateNamedPipeW(
                kPipeName, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 4096,
                4096, 0, &sa);
            if (h == INVALID_HANDLE_VALUE) {
                Log(L"CreateNamedPipe failed err=%lu", GetLastError());
                break;
            }
            HANDLE cev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            OVERLAPPED ov = {};
            ov.hEvent = cev;
            BOOL ok = ConnectNamedPipe(h, &ov);
            DWORD e = ok ? 0 : GetLastError();
            bool connected = false, stopping = false;
            if (ok || e == ERROR_PIPE_CONNECTED) {
                connected = true;
            } else if (e == ERROR_IO_PENDING) {
                HANDLE waits[2] = {stop, cev};
                DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                if (w == WAIT_OBJECT_0) {
                    stopping = true;
                    CancelIoEx(h, &ov);
                    DWORD n = 0;
                    GetOverlappedResult(h, &ov, &n, TRUE);
                } else {
                    DWORD n = 0;
                    if (GetOverlappedResult(h, &ov, &n, FALSE)) connected = true;
                }
            }
            CloseHandle(cev);
            if (connected && !stopping) {
                ServeClient(h, stop);
                DisconnectNamedPipe(h);
            }
            CloseHandle(h);
            if (stopping || WaitForSingleObject(stop, 0) == WAIT_OBJECT_0) break;
        }
        LocalFree(sd);
        Log(L"listener loop exit");
    }

    void ServeClient(HANDLE h, HANDLE stop) {
        std::string line;
        if (!PipeReadMessage(h, line, stop, 4000)) return;
        // Session 0 cannot use GetLastInputInfo for the console. Return only
        // a recent-activity bit. This branch never issues or approves a proof.
        if (line == "RECENT_INPUT") {
            bool ready;
            {
                std::lock_guard<std::mutex> lk(sh_->mu);
                ready = sh_->active && sh_->matched && sh_->cpus == CPUS_LOGON;
            }
            LASTINPUTINFO li = {sizeof(LASTINPUTINFO), 0};
            const bool recent = ready && GetLastInputInfo(&li) && li.dwTime != 0 &&
                                DWORD(GetTickCount() - li.dwTime) < 1000;
            if (PipeWriteMessage(h, recent ? "ACTIVE\n" : "IDLE\n", stop, 1000))
                FlushFileBuffers(h);
            return;
        }
        if (line != "CHALLENGE") {
            if (PipeWriteMessage(h, "DENIED\n", stop, 1500)) FlushFileBuffers(h);
            return;
        }
        BYTE nonce[32];
        bool allowed = false;
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            allowed = sh_->active && sh_->matched;
            if (allowed) {
                if (BCryptGenRandom(nullptr, nonce, 32, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0) {
                    memcpy(sh_->nonce, nonce, 32);
                    sh_->nonce_at = GetTickCount64();
                    sh_->has_nonce = true;
                } else {
                    allowed = false;
                }
            }
        }
        if (!allowed) {
            if (PipeWriteMessage(h, "DENIED\n", stop, 1500)) FlushFileBuffers(h);
            return;
        }
        if (!PipeWriteMessage(h, B64Encode(nonce, 32) + "\n", stop, 1500)) return;

        std::string packet;
        if (!PipeReadMessage(h, packet, stop, kNonceWindowMs)) {
            std::lock_guard<std::mutex> lk(sh_->mu);
            sh_->has_nonce = false;
            SecureZeroMemory(sh_->nonce, 32);
            return;
        }
        bool ok = EvaluateProof(packet);
        // FlushFileBuffers on the server waits until the client has read the reply,
        // so the reply is not discarded by DisconnectNamedPipe.
        if (PipeWriteMessage(h, ok ? "OK\n" : "DENIED\n", stop, 1500)) FlushFileBuffers(h);
        if (ok) ApproveAndNotify();
    }

    bool EvaluateProof(const std::string& packet) {
        size_t sep = packet.find('|');
        if (sep == std::string::npos || sep == 0 || packet.find('|', sep + 1) != std::string::npos) {
            Log(L"proof rejected: malformed");
            return false;
        }
        std::string result = packet.substr(0, sep);
        std::string sigText = packet.substr(sep + 1);
        if (result.size() > 128 || sigText.size() > 600) return false;
        std::vector<BYTE> sig;
        if (!B64Decode(sigText, sig)) {
            Log(L"proof rejected: bad signature encoding");
            return false;
        }
        BYTE nonce[32];
        bool have = false;
        ULONGLONG now = GetTickCount64();
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            have = sh_->has_nonce && now - sh_->nonce_at <= kNonceWindowMs && sh_->active && sh_->matched;
            if (have) memcpy(nonce, sh_->nonce, 32);
            sh_->has_nonce = false;
            SecureZeroMemory(sh_->nonce, 32);
        }
        if (!have) {
            Log(L"proof rejected: no or expired nonce");
            return false;
        }
        std::vector<BYTE> pub;
        if (!LoadDeviceKey(pub)) {
            Log(L"proof rejected: device key unavailable");
            return false;
        }
        if (!VerifyPhoneProof(pub, nonce, result, sig)) {
            Log(L"proof rejected: bad signature");
            return false;
        }
        double score = 0;
        if (!ValidMatchResult(result, &score)) {
            Log(L"proof rejected: result not an accepted match");
            return false;
        }
        Log(L"proof accepted score=%.3f", score);
        return true;
    }

    void ApproveAndNotify() {
        ICredentialProviderEvents* ev = nullptr;
        UINT_PTR ctx = 0;
        {
            std::lock_guard<std::mutex> lk(sh_->mu);
            if (!sh_->active || !sh_->matched) return;
            sh_->approved = true;
            sh_->approved_at = GetTickCount64();
            sh_->pending_logon = true;
            ev = sh_->events;
            ctx = sh_->ctx;
            if (ev) ev->AddRef();
        }
        Log(L"approved: notifying LogonUI");
        if (ev) {
            ev->CredentialsChanged(ctx);
            ev->Release();
        }
    }

    LONG refs_ = 1;
    std::shared_ptr<CpShared> sh_;
    std::mutex mu_;  // guards events_, ctx_, thread_, stop_evt_
    ICredentialProviderEvents* events_ = nullptr;
    UINT_PTR ctx_ = 0;
    HANDLE thread_ = nullptr;
    HANDLE stop_evt_ = nullptr;
    Credential* cred_ = nullptr;  // also guarded by sh_->mu
};

// ---------------------------------------------------------------------------
// COM plumbing
// ---------------------------------------------------------------------------
class ClassFactory final : public IClassFactory {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refs_);
        if (r == 0) delete this;
        return (ULONG)r;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        Provider* p = new (std::nothrow) Provider();
        if (!p) return E_OUTOFMEMORY;
        HRESULT hr = p->QueryInterface(riid, ppv);
        p->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) InterlockedIncrement(&g_objects);
        else InterlockedDecrement(&g_objects);
        return S_OK;
    }

private:
    LONG refs_ = 1;
};

#ifndef FACELINK_NO_EXPORTS
extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (!IsEqualGUID(clsid, CLSID_FaceLinkProvider)) return CLASS_E_CLASSNOTAVAILABLE;
    ClassFactory* f = new (std::nothrow) ClassFactory();
    if (!f) return E_OUTOFMEMORY;
    HRESULT hr = f->QueryInterface(riid, ppv);
    f->Release();
    return hr;
}

extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow() {
    return g_objects > 0 ? S_FALSE : S_OK;
}

extern "C" __declspec(dllexport) BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(inst);
    return TRUE;
}
#endif
