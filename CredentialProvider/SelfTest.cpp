// Self-test for FaceLinkCP: loads the test build of the DLL (FACELINK_TESTING),
// drives it like LogonUI does and plays the role of FaceLinkWatch over the pipe.
// Run:  FaceLinkCPSelfTest.exe <path-to-FaceLinkCP.test.dll>
#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <credentialprovider.h>
#include <shlwapi.h>
#include <propkey.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <sddl.h>
#include <wincred.h>
#include <ntsecapi.h>

#include <stdio.h>
#include <string>
#include <vector>

// {C4E7A2D1-5B93-4F06-8A2E-1D7B6C3F9E02}
static const GUID CLSID_TestProvider = {
    0xc4e7a2d1, 0x5b93, 0x4f06, {0x8a, 0x2e, 0x1d, 0x7b, 0x6c, 0x3f, 0x9e, 0x02}};
// {A198529B-730F-4089-B646-A12557F5665E}
static const GUID GUID_LocalProvider = {
    0xa198529b, 0x730f, 0x4089, {0xb6, 0x46, 0xa1, 0x25, 0x57, 0xf5, 0x66, 0x5e}};
// {11111111-2222-3333-4444-555555555555} (not a local account)
static const GUID GUID_OnlineProvider = {
    0x11111111, 0x2222, 0x3333, {0x44, 0x44, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55}};
static const PROPERTYKEY PKEY_Qualified = {
    {0xda520e51, 0xf4e9, 0x4739, {0xac, 0x82, 0x02, 0xe0, 0xa9, 0x5c, 0x90, 0x30}}, 100};

static const wchar_t* kPipe = L"\\\\.\\pipe\\FaceLink.Unlock";
static const wchar_t* kPassword = L"P@ssw0rd!测试#1";
static const wchar_t* kLocalSid = L"S-1-5-21-1111111111-2222222222-3333333333-1001";
static const wchar_t* kLocalQualified = L"TESTPC\\tester";
static const wchar_t* kOnlineSid = L"S-1-5-21-1111111111-2222222222-3333333333-1002";
static const wchar_t* kOnlineQualified = L"MicrosoftAccount\\tester@example.com";
static const char* kEntropy = "FaceLink.Credential.v1";
#ifndef CRED_PACK_PROTECTED_CREDENTIALS
#define CRED_PACK_PROTECTED_CREDENTIALS 0x1
#endif

static int g_pass = 0;
#define CHECK(x)                                                       \
    do {                                                               \
        if (!(x)) {                                                    \
            printf("FAIL line %d: %s\n", __LINE__, #x);                \
            fflush(stdout);                                            \
            return 1;                                                  \
        }                                                              \
        ++g_pass;                                                      \
    } while (0)

// ---------------------------------------------------------------------------
// Fake LogonUI objects
// ---------------------------------------------------------------------------
struct FakeUser final : public ICredentialProviderUser {
    LONG refs = 1;
    std::wstring sid, qualified;
    GUID provider;
    FakeUser(std::wstring s, std::wstring q, GUID p) : sid(std::move(s)), qualified(std::move(q)), provider(p) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == __uuidof(ICredentialProviderUser)) {
            *ppv = static_cast<ICredentialProviderUser*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { return (ULONG)InterlockedDecrement(&refs); }
    HRESULT STDMETHODCALLTYPE GetSid(LPWSTR* out) override {
        if (!out) return E_POINTER;
        return SHStrDupW(sid.c_str(), out);
    }
    HRESULT STDMETHODCALLTYPE GetProviderID(GUID* out) override {
        if (!out) return E_POINTER;
        *out = provider;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStringValue(REFPROPERTYKEY key, LPWSTR* out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (IsEqualGUID(key.fmtid, PKEY_Qualified.fmtid) && key.pid == PKEY_Qualified.pid)
            return SHStrDupW(qualified.c_str(), out);
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY, PROPVARIANT*) override { return E_NOTIMPL; }
};

struct FakeUsers final : public ICredentialProviderUserArray {
    LONG refs = 1;
    std::vector<FakeUser*> entries;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == __uuidof(ICredentialProviderUserArray)) {
            *ppv = static_cast<ICredentialProviderUserArray*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { return (ULONG)InterlockedDecrement(&refs); }
    HRESULT STDMETHODCALLTYPE SetProviderFilter(REFGUID) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetAccountOptions(CREDENTIAL_PROVIDER_ACCOUNT_OPTIONS*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetCount(DWORD* n) override {
        if (!n) return E_POINTER;
        *n = (DWORD)entries.size();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetAt(DWORD i, ICredentialProviderUser** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (i >= entries.size()) return E_INVALIDARG;
        entries[i]->AddRef();
        *out = entries[i];
        return S_OK;
    }
};

struct FakeEvents final : public ICredentialProviderEvents {
    LONG refs = 1;
    volatile LONG changed = 0;
    volatile LONG_PTR lastCtx = -1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (riid == IID_IUnknown || riid == __uuidof(ICredentialProviderEvents)) {
            *ppv = static_cast<ICredentialProviderEvents*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { return (ULONG)InterlockedDecrement(&refs); }
    HRESULT STDMETHODCALLTYPE CredentialsChanged(UINT_PTR ctx) override {
        lastCtx = (LONG_PTR)ctx;
        InterlockedIncrement(&changed);
        return S_OK;
    }
};

// ---------------------------------------------------------------------------
// Small utilities
// ---------------------------------------------------------------------------
static std::string B64(const std::vector<BYTE>& v) {
    DWORD n = 0;
    CryptBinaryToStringA(v.data(), (DWORD)v.size(), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &n);
    std::string s(n, '\0');
    CryptBinaryToStringA(v.data(), (DWORD)v.size(), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, &s[0], &n);
    while (!s.empty() && (s.back() == '\0' || s.back() == '\r' || s.back() == '\n')) s.pop_back();
    return s;
}
static bool UnB64(const std::string& s, std::vector<BYTE>& out) {
    DWORD n = 0;
    if (!CryptStringToBinaryA(s.c_str(), (DWORD)s.size(), CRYPT_STRING_BASE64, nullptr, &n, nullptr, nullptr))
        return false;
    out.resize(n);
    DWORD got = n;
    if (!CryptStringToBinaryA(s.c_str(), (DWORD)s.size(), CRYPT_STRING_BASE64, out.data(), &got, nullptr, nullptr))
        return false;
    out.resize(got);
    return true;
}
static bool WriteFileAll(const std::wstring& path, const void* data, size_t len) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD w = 0;
    bool ok = len == 0 || (WriteFile(h, data, (DWORD)len, &w, nullptr) && w == len);
    CloseHandle(h);
    return ok;
}
static std::wstring CurrentSid() {
    HANDLE tok = nullptr;
    std::wstring r;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        DWORD len = 0;
        GetTokenInformation(tok, TokenUser, nullptr, 0, &len);
        if (len) {
            std::vector<BYTE> buf(len);
            if (GetTokenInformation(tok, TokenUser, buf.data(), len, &len)) {
                LPWSTR s = nullptr;
                if (ConvertSidToStringSidW(((TOKEN_USER*)buf.data())->User.Sid, &s)) {
                    r = s;
                    LocalFree(s);
                }
            }
        }
        CloseHandle(tok);
    }
    return r;
}

// RSA key for the fake phone
static BCRYPT_ALG_HANDLE g_rsaAlg = nullptr;
static BCRYPT_KEY_HANDLE g_rsaKey = nullptr;
static std::vector<BYTE> g_pubBlob;

static bool MakePhoneKey() {
    if (BCryptOpenAlgorithmProvider(&g_rsaAlg, BCRYPT_RSA_ALGORITHM, nullptr, 0) != 0) return false;
    if (BCryptGenerateKeyPair(g_rsaAlg, &g_rsaKey, 2048, 0) != 0) return false;
    if (BCryptFinalizeKeyPair(g_rsaKey, 0) != 0) return false;
    ULONG cb = 0;
    if (BCryptExportKey(g_rsaKey, nullptr, BCRYPT_RSAPUBLIC_BLOB, nullptr, 0, &cb, 0) != 0) return false;
    g_pubBlob.resize(cb);
    return BCryptExportKey(g_rsaKey, nullptr, BCRYPT_RSAPUBLIC_BLOB, g_pubBlob.data(), cb, &cb, 0) == 0;
}

static std::vector<BYTE> SignFaceResult(const std::vector<BYTE>& nonce, const std::string& result) {
    std::vector<BYTE> sig;
    BCRYPT_ALG_HANDLE hSha = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    UCHAR hash[32];
    if (BCryptOpenAlgorithmProvider(&hSha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return sig;
    if (BCryptCreateHash(hSha, &hHash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(hSha, 0);
        return sig;
    }
    static const char prefix[] = "FaceLink-Lab-v1\n";
    BCryptHashData(hHash, (PUCHAR)prefix, sizeof(prefix) - 1, 0);
    BCryptHashData(hHash, (PUCHAR)nonce.data(), (ULONG)nonce.size(), 0);
    BCryptHashData(hHash, (PUCHAR)result.data(), (ULONG)result.size(), 0);
    BCryptFinishHash(hHash, hash, 32, 0);
    BCRYPT_PKCS1_PADDING_INFO pad = {L"SHA256"};
    ULONG cb = 0;
    if (BCryptSignHash(g_rsaKey, &pad, hash, 32, nullptr, 0, &cb, BCRYPT_PAD_PKCS1) == 0 && cb > 0) {
        sig.resize(cb);
        if (BCryptSignHash(g_rsaKey, &pad, hash, 32, sig.data(), cb, &cb, BCRYPT_PAD_PKCS1) != 0) sig.clear();
    }
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hSha, 0);
    return sig;
}

static std::vector<BYTE> DpapiProtect(const std::wstring& pw) {
    std::vector<BYTE> outv;
    DATA_BLOB in = {(DWORD)(pw.size() * sizeof(wchar_t)), (BYTE*)pw.data()};
    DATA_BLOB ent = {(DWORD)(strlen(kEntropy)), (BYTE*)kEntropy};
    DATA_BLOB out = {};
    if (CryptProtectData(&in, nullptr, &ent, nullptr, nullptr,
                         CRYPTPROTECT_LOCAL_MACHINE | CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        outv.assign(out.pbData, out.pbData + out.cbData);
        LocalFree(out.pbData);
    }
    return outv;
}

// ---------------------------------------------------------------------------
// Pipe client (plays FaceLinkWatch)
// ---------------------------------------------------------------------------
static HANDLE PipeConnect(DWORD timeoutMs) {
    ULONGLONG start = GetTickCount64();
    for (;;) {
        HANDLE h = CreateFileW(kPipe, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) return h;
        if (GetTickCount64() - start > timeoutMs) return INVALID_HANDLE_VALUE;
        Sleep(30);
    }
}
static bool PipeSend(HANDLE h, const std::string& s) {
    DWORD w = 0;
    return WriteFile(h, s.data(), (DWORD)s.size(), &w, nullptr) && w == s.size();
}
static std::string PipeRecv(HANDLE h) {
    std::string out;
    char c;
    DWORD r = 0;
    while (ReadFile(h, &c, 1, &r, nullptr) && r == 1) {
        if (c == '\n') break;
        out.push_back(c);
    }
    while (!out.empty() && out.back() == '\r') out.pop_back();
    return out;
}
// ask the provider for a fresh nonce; returns false if denied
static bool GetNonce(std::vector<BYTE>& nonce) {
    HANDLE h = PipeConnect(3000);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = PipeSend(h, "CHALLENGE\n");
    std::string reply = ok ? PipeRecv(h) : std::string();
    CloseHandle(h);
    return ok && UnB64(reply, nonce) && nonce.size() == 32;
}
// send one packet (no challenge) and return the reply line
static std::string SendPacket(const std::string& packet) {
    HANDLE h = PipeConnect(3000);
    if (h == INVALID_HANDLE_VALUE) return "<nopipe>";
    PipeSend(h, packet + "\n");
    std::string r = PipeRecv(h);
    CloseHandle(h);
    return r;
}
// full happy-path proof against the provider
static std::string SubmitFace(const std::string& result, bool* gotNonce = nullptr) {
    HANDLE h = PipeConnect(3000);
    if (h == INVALID_HANDLE_VALUE) return "<nopipe>";
    if (!PipeSend(h, "CHALLENGE\n")) {
        CloseHandle(h);
        return "<sendfail>";
    }
    std::string b64 = PipeRecv(h);
    std::vector<BYTE> nonce;
    if (!UnB64(b64, nonce) || nonce.size() != 32) {
        CloseHandle(h);
        return "<badnonce>";
    }
    if (gotNonce) *gotNonce = true;
    std::vector<BYTE> sig = SignFaceResult(nonce, result);
    bool sent = PipeSend(h, result + "|" + B64(sig) + "\n");
    std::string reply = sent ? PipeRecv(h) : "<sendfail>";
    CloseHandle(h);
    return reply;
}

static bool WaitChanged(FakeEvents* ev, LONG want) {
    for (int i = 0; i < 100; ++i) {
        if (ev->changed >= want) return true;
        Sleep(20);
    }
    return ev->changed >= want;
}

static std::wstring KiulString(const UNICODE_STRING& us, const BYTE* base) {
    if (!us.Length || !us.Buffer) return L"";
    const wchar_t* p = (const wchar_t*)(base + (ULONG_PTR)us.Buffer);
    return std::wstring(p, us.Length / sizeof(wchar_t));
}

int main(int argc, char** argv) {
    if (argc < 2) {
        printf("usage: FaceLinkCPSelfTest <FaceLinkCP.test.dll>\n");
        return 2;
    }
    wchar_t dllPath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, argv[1], -1, dllPath, MAX_PATH);

    // temp test dir
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    wchar_t dir[MAX_PATH];
    swprintf(dir, MAX_PATH, L"%sFaceLinkCPTest-%lu", temp, GetCurrentProcessId());
    CreateDirectoryW(dir, nullptr);
    SetEnvironmentVariableW(L"FACELINK_TEST_DIR", dir);
    std::wstring wdir = dir;

    // keys / config / secret
    if (!MakePhoneKey()) {
        printf("FAIL: cannot create RSA test key\n");
        return 1;
    }
    std::wstring sid = CurrentSid();
    if (sid.empty()) {
        printf("FAIL: cannot read current SID\n");
        return 1;
    }
    std::wstring cfg = L"enabled=1\nsid=" + sid + L"\nqualified=" + kLocalQualified + L"\nlocal=1\n";
    std::string cfgU8;
    {
        int n = WideCharToMultiByte(CP_UTF8, 0, cfg.c_str(), (int)cfg.size(), nullptr, 0, nullptr, nullptr);
        cfgU8.resize(n);
        WideCharToMultiByte(CP_UTF8, 0, cfg.c_str(), (int)cfg.size(), &cfgU8[0], n, nullptr, nullptr);
    }
    bool filesOk = WriteFileAll(wdir + L"\\config.txt", cfgU8.data(), cfgU8.size()) &&
                   WriteFileAll(wdir + L"\\device.pub", g_pubBlob.data(), g_pubBlob.size());
    std::vector<BYTE> secret = DpapiProtect(kPassword);
    filesOk = filesOk && !secret.empty() &&
              WriteFileAll(wdir + L"\\credential.dat", secret.data(), secret.size());
    if (!filesOk) {
        printf("FAIL: cannot write test files in %ls\n", dir);
        return 1;
    }

    CHECK(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED) == S_OK);

    HMODULE mod = LoadLibraryW(dllPath);
    if (!mod) {
        printf("FAIL: LoadLibrary failed err=%lu\n", GetLastError());
        return 1;
    }
    typedef HRESULT(STDAPICALLTYPE * PFN_GCO)(REFCLSID, REFIID, void**);
    typedef HRESULT(STDAPICALLTYPE * PFN_CAN)();
    PFN_GCO dllGetClassObject = (PFN_GCO)GetProcAddress(mod, "DllGetClassObject");
    PFN_CAN dllCanUnloadNow = (PFN_CAN)GetProcAddress(mod, "DllCanUnloadNow");
    CHECK(dllGetClassObject != nullptr);
    CHECK(dllCanUnloadNow != nullptr);

    // wrong CLSID
    void* pv = nullptr;
    CHECK(dllGetClassObject(GUID_OnlineProvider, IID_ICredentialProvider, &pv) == CLASS_E_CLASSNOTAVAILABLE);
    CHECK(pv == nullptr);

    // ---- disabled config -> provider stays inactive ------------------------
    {
        std::string off = "enabled=0\nsid=" + std::string("x") + "\n";
        WriteFileAll(wdir + L"\\config.txt", off.data(), off.size());
        IClassFactory* f = nullptr;
        CHECK(SUCCEEDED(dllGetClassObject(CLSID_TestProvider, IID_IClassFactory, (void**)&f)) && f);
        ICredentialProvider* p = nullptr;
        CHECK(SUCCEEDED(f->CreateInstance(nullptr, IID_ICredentialProvider, (void**)&p)) && p);
        f->Release();
        CHECK(p->SetUsageScenario(CPUS_UNLOCK_WORKSTATION, 0) == E_NOTIMPL);
        DWORD n = 99, d = 0;
        BOOL a = TRUE;
        CHECK(SUCCEEDED(p->GetCredentialCount(&n, &d, &a)) && n == 0 && d == CREDENTIAL_PROVIDER_NO_DEFAULT && !a);
        p->Release();
        CHECK(dllCanUnloadNow() == S_OK);
        WriteFileAll(wdir + L"\\config.txt", cfgU8.data(), cfgU8.size());
    }

    // ---- create provider ---------------------------------------------------
    IClassFactory* factory = nullptr;
    CHECK(SUCCEEDED(dllGetClassObject(CLSID_TestProvider, IID_IClassFactory, (void**)&factory)) && factory);
    ICredentialProvider* prov = nullptr;
    CHECK(SUCCEEDED(factory->CreateInstance(nullptr, IID_ICredentialProvider, (void**)&prov)) && prov);
    factory->Release();
    CHECK(dllCanUnloadNow() == S_FALSE);

    ICredentialProviderSetUserArray* ua = nullptr;
    CHECK(SUCCEEDED(prov->QueryInterface(__uuidof(ICredentialProviderSetUserArray), (void**)&ua)));
    void* filt = nullptr;
    CHECK(prov->QueryInterface(__uuidof(ICredentialProviderFilter), &filt) == E_NOINTERFACE && !filt);

    // unsupported scenario
    CHECK(prov->SetUsageScenario(CPUS_CREDUI, 0) == E_NOTIMPL);
    CHECK(prov->SetUsageScenario(CPUS_CHANGE_PASSWORD, 0) == E_NOTIMPL);
    CHECK(SUCCEEDED(prov->SetUsageScenario(CPUS_UNLOCK_WORKSTATION, 0)));

    DWORD cnt = 99, def = 0;
    BOOL autologon = TRUE;
    ICredentialProviderCredential* cred = nullptr;
    // no user array yet -> no credential
    CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)));
    CHECK(cnt == 0 && def == CREDENTIAL_PROVIDER_NO_DEFAULT && !autologon);
    CHECK(FAILED(prov->GetCredentialAt(0, &cred)) && cred == nullptr);

    FakeUser localUser(sid, kLocalQualified, GUID_LocalProvider);
    FakeUser otherUser(kOnlineSid, kOnlineQualified, GUID_OnlineProvider);
    FakeUser onlineUser(sid, kOnlineQualified, GUID_OnlineProvider);

    // array without our user
    {
        FakeUsers arr;
        arr.entries.push_back(&otherUser);
        CHECK(SUCCEEDED(ua->SetUserArray(&arr)));
        CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)) && cnt == 0);
    }
    // array with other + our user
    {
        FakeUsers arr;
        arr.entries.push_back(&otherUser);
        arr.entries.push_back(&localUser);
        CHECK(SUCCEEDED(ua->SetUserArray(&arr)));
        CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)));
        CHECK(cnt == 1 && def == CREDENTIAL_PROVIDER_NO_DEFAULT && !autologon);
    }
    CHECK(FAILED(prov->GetCredentialAt(1, &cred)) && cred == nullptr);
    CHECK(SUCCEEDED(prov->GetCredentialAt(0, &cred)) && cred != nullptr);

    ICredentialProviderCredential2* cred2 = nullptr;
    CHECK(SUCCEEDED(cred->QueryInterface(__uuidof(ICredentialProviderCredential2), (void**)&cred2)));
    PWSTR gotSid = nullptr;
    CHECK(SUCCEEDED(cred2->GetUserSid(&gotSid)) && gotSid && sid == gotSid);
    CoTaskMemFree(gotSid);
    CHECK(otherUser.refs == 1 && localUser.refs == 1);  // no leaked references from SetUserArray

    // field descriptors
    DWORD fields = 0;
    CHECK(SUCCEEDED(prov->GetFieldDescriptorCount(&fields)) && fields == 3);
    CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR* fd = nullptr;
    CHECK(SUCCEEDED(prov->GetFieldDescriptorAt(0, &fd)) && fd && fd->pszLabel && fd->cpft == CPFT_TILE_IMAGE);
    {
        const GUID logo = {0x2d837775, 0xf6cd, 0x464e, {0xa7, 0x45, 0x48, 0x2f, 0xd0, 0xb4, 0x74, 0x93}};
        CHECK(IsEqualGUID(fd->guidFieldType, logo));
    }
    CoTaskMemFree(fd->pszLabel);
    CoTaskMemFree(fd);
    CHECK(SUCCEEDED(prov->GetFieldDescriptorAt(1, &fd)) && fd && fd->cpft == CPFT_LARGE_TEXT);
    CoTaskMemFree(fd->pszLabel);
    CoTaskMemFree(fd);
    CHECK(SUCCEEDED(prov->GetFieldDescriptorAt(2, &fd)) && fd && fd->cpft == CPFT_SMALL_TEXT);
    CoTaskMemFree(fd->pszLabel);
    CoTaskMemFree(fd);
    CHECK(FAILED(prov->GetFieldDescriptorAt(3, &fd)));

    // credential strings / bitmap / field states
    PWSTR s = nullptr;
    CHECK(SUCCEEDED(cred2->GetStringValue(1, &s)) && s && wcsstr(s, L"FaceLink"));
    CoTaskMemFree(s);
    s = nullptr;
    CHECK(SUCCEEDED(cred2->GetStringValue(2, &s)) && s && *s);
    CoTaskMemFree(s);
    HBITMAP bmp = nullptr;
    CHECK(SUCCEEDED(cred2->GetBitmapValue(0, &bmp)) && bmp != nullptr);
    DeleteObject(bmp);
    CREDENTIAL_PROVIDER_FIELD_STATE fs = CPFS_HIDDEN;
    CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE fis = CPFIS_FOCUSED;
    CHECK(SUCCEEDED(cred2->GetFieldState(0, &fs, &fis)) && fs == CPFS_DISPLAY_IN_BOTH && fis == CPFIS_NONE);
    CHECK(SUCCEEDED(cred2->GetFieldState(2, &fs, &fis)) && fs == CPFS_DISPLAY_IN_SELECTED_TILE);
    CHECK(FAILED(cred2->GetFieldState(3, &fs, &fis)));

    // before any approval: not auto, nothing to serialize
    BOOL autoflag = TRUE;
    CHECK(SUCCEEDED(cred->SetSelected(&autoflag)) && !autoflag);
    cred->SetDeselected();
    {
        CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE r = CPGSR_RETURN_CREDENTIAL_FINISHED;
        CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION cs = {};
        PWSTR msg = nullptr;
        CREDENTIAL_PROVIDER_STATUS_ICON icon = CPSI_SUCCESS;
        CHECK(SUCCEEDED(cred->GetSerialization(&r, &cs, &msg, &icon)));
        CHECK(r == CPGSR_NO_CREDENTIAL_NOT_FINISHED && cs.cbSerialization == 0 && !cs.rgbSerialization);
        CHECK(icon == CPSI_WARNING && msg && *msg);
        CoTaskMemFree(msg);
    }

    // ---- advise -> listener starts ----------------------------------------
    FakeEvents ev;
    CHECK(SUCCEEDED(prov->Advise(&ev, (UINT_PTR)0x1234)));

    // bad command
    {
        HANDLE h = PipeConnect(3000);
        CHECK(h != INVALID_HANDLE_VALUE);
        CHECK(PipeSend(h, "HELLO\n"));
        CHECK(PipeRecv(h) == "DENIED");
        CloseHandle(h);
    }
    // bad signature / low score / wrong text -> DENIED, no notification
    {
        struct Case { std::string text; bool sign; } cases[] = {
            {"SCREEN_OFF LOCKED MATCH 0.120 2495ms", true},   // score below 0.50
            {"SCREEN_OFF LOCKED MATCH 0.999 2495ms", false},  // signature over different text
            {"SCREEN_OFF LOCKED REJECT 0.710 2495ms", true},  // not MATCH
            {"SCREEN_OFF LOCKED MATCH 0.999 2495ms\n", true}, // trailing newline breaks the grammar
        };
        for (auto& c : cases) {
            std::string reply;
            if (c.sign) reply = SubmitFace(c.text);
            else {
                HANDLE h = PipeConnect(3000);
                CHECK(h != INVALID_HANDLE_VALUE);
                CHECK(PipeSend(h, "CHALLENGE\n"));
                std::vector<BYTE> nonce;
                CHECK(UnB64(PipeRecv(h), nonce) && nonce.size() == 32);
                std::vector<BYTE> sig = SignFaceResult(nonce, "SCREEN_OFF LOCKED MATCH 0.500 1ms");
                CHECK(PipeSend(h, c.text + "|" + B64(sig) + "\n"));
                reply = PipeRecv(h);
                CloseHandle(h);
            }
            CHECK(reply == "DENIED");
        }
        Sleep(150);
        CHECK(ev.changed == 0);
        // malformed packets
        CHECK(SendPacket("no-separator") == "DENIED");
        CHECK(SendPacket("SCREEN_OFF LOCKED MATCH 0.999 1ms|!!!notbase64") == "DENIED");
        CHECK(SendPacket("|") == "DENIED");
        CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)) && cnt == 1 && !autologon);
    }
    // closing without a packet must not wedge the listener
    {
        HANDLE h = PipeConnect(3000);
        CHECK(h != INVALID_HANDLE_VALUE);
        CHECK(PipeSend(h, "CHALLENGE\n"));
        std::vector<BYTE> nonce;
        CHECK(UnB64(PipeRecv(h), nonce) && nonce.size() == 32);
        CloseHandle(h);
    }

    // ---- happy path (local account) ---------------------------------------
    std::string goodResult = "SCREEN_OFF LOCKED MATCH 0.710 2495ms";
    std::vector<BYTE> nonceGood, sigGood;
    {
        HANDLE h = PipeConnect(3000);
        CHECK(h != INVALID_HANDLE_VALUE);
        CHECK(PipeSend(h, "CHALLENGE\n"));
        CHECK(UnB64(PipeRecv(h), nonceGood) && nonceGood.size() == 32);
        sigGood = SignFaceResult(nonceGood, goodResult);
        CHECK(!sigGood.empty());
        CHECK(PipeSend(h, goodResult + "|" + B64(sigGood) + "\n"));
        CHECK(PipeRecv(h) == "OK");
        CloseHandle(h);
    }
    CHECK(WaitChanged(&ev, 1));
    CHECK(ev.lastCtx == (LONG_PTR)0x1234);
    CHECK(ev.changed == 1);

    autoflag = FALSE;
    CHECK(SUCCEEDED(cred->SetSelected(&autoflag)) && autoflag);
    CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)));
    CHECK(cnt == 1 && def == 0 && autologon);
    // consumed: a second count does not auto-logon again
    CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)));
    CHECK(cnt == 1 && def == CREDENTIAL_PROVIDER_NO_DEFAULT && !autologon);
    {
        CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE r = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
        CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION cs = {};
        CHECK(SUCCEEDED(cred->GetSerialization(&r, &cs, nullptr, nullptr)));
        CHECK(r == CPGSR_RETURN_CREDENTIAL_FINISHED);
        CHECK(cs.cbSerialization >= sizeof(KERB_INTERACTIVE_UNLOCK_LOGON) && cs.rgbSerialization != nullptr);
        CHECK(IsEqualGUID(cs.clsidCredentialProvider, CLSID_TestProvider));
        ULONG pkg = 0;
        {
            HANDLE lsa = nullptr;
            CHECK(LsaConnectUntrusted(&lsa) == 0);
            LSA_STRING nm = {9, 10, (PCHAR)"Negotiate"};
            CHECK(LsaLookupAuthenticationPackage(lsa, &nm, &pkg) == 0);
            LsaDeregisterLogonProcess(lsa);
        }
        CHECK(cs.ulAuthenticationPackage == pkg);
        KERB_INTERACTIVE_UNLOCK_LOGON* k = (KERB_INTERACTIVE_UNLOCK_LOGON*)cs.rgbSerialization;
        CHECK(k->Logon.MessageType == KerbWorkstationUnlockLogon);
        std::wstring dom = KiulString(k->Logon.LogonDomainName, cs.rgbSerialization);
        std::wstring usr = KiulString(k->Logon.UserName, cs.rgbSerialization);
        CHECK(dom == L"TESTPC");
        CHECK(usr == L"tester");
        // password must be CredProtect'ed; unprotect to compare
        CRED_PROTECTION_TYPE pt = CredUnprotected;
        std::wstring protPw = KiulString(k->Logon.Password, cs.rgbSerialization);
        CHECK(!protPw.empty());
        std::vector<wchar_t> protBuf(protPw.begin(), protPw.end());
        protBuf.push_back(L'\0');
        if (CredIsProtectedW(protBuf.data(), &pt)) {
            CHECK(pt == CredUserProtection || pt == CredTrustedProtection);
            std::vector<wchar_t> plain(1024, L'\0');
            DWORD cch = 1024;
            CHECK(CredUnprotectW(FALSE, protBuf.data(), (DWORD)protBuf.size(), plain.data(), &cch));
            CHECK(std::wstring(plain.data()) == kPassword);
        } else {
            // not protected: must then be the plain password
            CHECK(protPw == kPassword);
        }
        CoTaskMemFree(cs.rgbSerialization);
        // second call must be empty (single use)
        r = CPGSR_RETURN_CREDENTIAL_FINISHED;
        CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION cs2 = {};
        CHECK(SUCCEEDED(cred->GetSerialization(&r, &cs2, nullptr, nullptr)));
        CHECK(r == CPGSR_NO_CREDENTIAL_NOT_FINISHED && cs2.cbSerialization == 0);
    }

    // replay of the old signed packet with a fresh challenge must fail
    {
        std::string reply = SendPacket(goodResult + "|" + B64(sigGood));
        CHECK(reply == "DENIED");
        // and old signature cannot satisfy a new nonce
        HANDLE h = PipeConnect(3000);
        CHECK(h != INVALID_HANDLE_VALUE);
        CHECK(PipeSend(h, "CHALLENGE\n"));
        std::vector<BYTE> n2;
        CHECK(UnB64(PipeRecv(h), n2) && n2.size() == 32 && n2 != nonceGood);
        CHECK(PipeSend(h, goodResult + "|" + B64(sigGood) + "\n"));
        CHECK(PipeRecv(h) == "DENIED");
        CloseHandle(h);
    }
    Sleep(120);
    CHECK(ev.changed == 1);

    // ReportResult failure resets everything
    {
        CHECK(SubmitFace(goodResult) == "OK");
        CHECK(WaitChanged(&ev, 2));
        CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)) && cnt == 1 && def == 0 && autologon);
        PWSTR msg = nullptr;
        CREDENTIAL_PROVIDER_STATUS_ICON icon = CPSI_NONE;
        CHECK(SUCCEEDED(cred->ReportResult((NTSTATUS)0xC000006DL, 0, &msg, &icon)));
        CHECK(icon == CPSI_ERROR && msg && *msg);
        CoTaskMemFree(msg);
        CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)) && !autologon);
        CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE r = CPGSR_RETURN_CREDENTIAL_FINISHED;
        CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION cs = {};
        CHECK(SUCCEEDED(cred->GetSerialization(&r, &cs, nullptr, nullptr)));
        CHECK(r == CPGSR_NO_CREDENTIAL_NOT_FINISHED && cs.cbSerialization == 0);
    }

    // ---- Microsoft / online account path -----------------------------------
    {
        FakeUsers arr;
        arr.entries.push_back(&onlineUser);
        CHECK(SUCCEEDED(ua->SetUserArray(&arr)));
        CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)) && cnt == 1 && !autologon);
        CHECK(SubmitFace("SCREEN_OFF LOCKED MATCH 0.803 1801ms") == "OK");
        CHECK(WaitChanged(&ev, 3));
        CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)) && cnt == 1 && def == 0 && autologon);
        CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE r = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
        CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION cs = {};
        CHECK(SUCCEEDED(cred->GetSerialization(&r, &cs, nullptr, nullptr)));
        CHECK(r == CPGSR_RETURN_CREDENTIAL_FINISHED && cs.cbSerialization > 0 && cs.rgbSerialization);
        CHECK(IsEqualGUID(cs.clsidCredentialProvider, CLSID_TestProvider));
        ULONG pkg = 0;
        {
            HANDLE lsa = nullptr;
            CHECK(LsaConnectUntrusted(&lsa) == 0);
            LSA_STRING nm = {9, 10, (PCHAR)"Negotiate"};
            CHECK(LsaLookupAuthenticationPackage(lsa, &nm, &pkg) == 0);
            LsaDeregisterLogonProcess(lsa);
        }
        CHECK(cs.ulAuthenticationPackage == pkg);
        // the packed buffer must not be a plaintext KIUL (password must be protected)
        bool plainPwInBuffer = false;
        {
            std::wstring needle = kPassword;
            const wchar_t* base = (const wchar_t*)cs.rgbSerialization;
            size_t chars = cs.cbSerialization / sizeof(wchar_t);
            std::wstring hay(base, chars);
            plainPwInBuffer = hay.find(needle) != std::wstring::npos;
        }
        CHECK(!plainPwInBuffer);
        // The identity-provider payload is opaque to us, but it must be a well-formed
        // protected credential buffer (CredUnPackAuthenticationBufferW accepts it).
        {
            wchar_t un[256] = {}, dm[256] = {}, pw[256] = {};
            DWORD cchUn = 256, cchDm = 256, cchPw = 256;
            BOOL ok = CredUnPackAuthenticationBufferW(CRED_PACK_PROTECTED_CREDENTIALS, cs.rgbSerialization,
                                                      cs.cbSerialization, un, &cchUn, dm, &cchDm, pw, &cchPw);
            CHECK(ok);
            printf("  online pack accepted by CredUnPack: cb=%lu\n", (unsigned long)cs.cbSerialization);
        }
        CoTaskMemFree(cs.rgbSerialization);
    }

    // ---- missing secret -> graceful failure, no crash ----------------------
    {
        DeleteFileW((wdir + L"\\credential.dat").c_str());
        CHECK(SubmitFace(goodResult) == "OK");
        CHECK(WaitChanged(&ev, 4));
        CHECK(SUCCEEDED(prov->GetCredentialCount(&cnt, &def, &autologon)) && autologon);
        CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE r = CPGSR_RETURN_CREDENTIAL_FINISHED;
        CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION cs = {};
        PWSTR msg = nullptr;
        CREDENTIAL_PROVIDER_STATUS_ICON icon = CPSI_NONE;
        CHECK(SUCCEEDED(cred->GetSerialization(&r, &cs, &msg, &icon)));
        CHECK(r == CPGSR_NO_CREDENTIAL_NOT_FINISHED && cs.cbSerialization == 0);
        CHECK(icon == CPSI_ERROR && msg && *msg);
        CoTaskMemFree(msg);
    }

    // ---- clean shutdown ----------------------------------------------------
    CHECK(SUCCEEDED(prov->UnAdvise()));
    cred2->Release();
    cred->Release();
    ua->Release();
    prov->Release();
    CHECK(ev.refs == 1);
    {
        HRESULT cu = dllCanUnloadNow();
        printf("  canunload hr=0x%08lX\n", (unsigned long)cu);
        CHECK(cu == S_OK);
    }

    FreeLibrary(mod);
    CoUninitialize();

    // cleanup
    DeleteFileW((wdir + L"\\config.txt").c_str());
    DeleteFileW((wdir + L"\\device.pub").c_str());
    DeleteFileW((wdir + L"\\credential.dat").c_str());
    DeleteFileW((wdir + L"\\provider.log").c_str());
    RemoveDirectoryW(dir);
    printf("ALL PASS (%d checks)\n", g_pass);
    return 0;
}
