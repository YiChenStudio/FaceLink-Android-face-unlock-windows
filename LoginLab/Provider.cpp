#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <credentialprovider.h>
#include <lm.h>
#include <sddl.h>
#include <shlwapi.h>

// In-process test object only. No class factory, registration, password fields or credential buffers.
#define HR HRESULT STDMETHODCALLTYPE
class Preview final : public ICredentialProvider, public ICredentialProviderCredential2, public ICredentialProviderSetUserArray {
    LONG refs=1;
    bool ready=false,selected=false,listed=false;
    ICredentialProviderEvents* sink=nullptr;
    UINT_PTR context=0;
    LPCWSTR sid;
public:
    explicit Preview(LPCWSTR id):sid(id){}
    ~Preview(){UnAdvise();}
    HR QueryInterface(REFIID id,void** out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(id==IID_IUnknown||id==__uuidof(ICredentialProvider))*out=static_cast<ICredentialProvider*>(this);
        if(id==__uuidof(ICredentialProviderCredential2)||id==__uuidof(ICredentialProviderCredential))
            *out=static_cast<ICredentialProviderCredential2*>(this);
        if(id==__uuidof(ICredentialProviderSetUserArray))*out=static_cast<ICredentialProviderSetUserArray*>(this);
        if(!*out)return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override{LONG n=InterlockedDecrement(&refs);if(!n)delete this;return n;}
    HR SetUsageScenario(CREDENTIAL_PROVIDER_USAGE_SCENARIO s,DWORD) override{
        ready=(s==CPUS_LOGON||s==CPUS_UNLOCK_WORKSTATION);selected=false;listed=false;return ready?S_OK:E_NOTIMPL;
    }
    HR SetUserArray(ICredentialProviderUserArray* users) override{
        selected=false;listed=false;
        if(!users)return E_POINTER;
        if(!ready)return E_UNEXPECTED;
        DWORD count=0;HRESULT hr=users->GetCount(&count);
        if(FAILED(hr))return hr;
        bool found=false;
        for(DWORD i=0;i<count;i++){
            ICredentialProviderUser* user=nullptr;
            hr=users->GetAt(i,&user);
            if(FAILED(hr)||!user)return FAILED(hr)?hr:E_UNEXPECTED;
            LPWSTR value=nullptr;
            hr=user->GetSid(&value);
            user->Release();
            if(FAILED(hr)||!value){CoTaskMemFree(value);return FAILED(hr)?hr:E_UNEXPECTED;}
            bool same=wcscmp(sid,value)==0;
            CoTaskMemFree(value);
            if(same&&found)return E_INVALIDARG;
            found=found||same;
        }
        listed=found;
        return S_OK;
    }
    HR SetSerialization(const CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION*) override{return E_NOTIMPL;}
    HR Advise(ICredentialProviderEvents* e,UINT_PTR c) override{
        if(!e)return E_POINTER;e->AddRef();UnAdvise();sink=e;context=c;return S_OK;
    }
    HR UnAdvise() override{if(sink){sink->Release();sink=nullptr;}return S_OK;}
    HR GetFieldDescriptorCount(DWORD* n) override{if(!n)return E_POINTER;*n=1;return S_OK;}
    HR GetFieldDescriptorAt(DWORD index,CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR** out) override{
        if(!out)return E_POINTER;*out=nullptr;if(index)return E_INVALIDARG;
        auto p=(CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR*)CoTaskMemAlloc(sizeof(CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR));
        if(!p)return E_OUTOFMEMORY;
        *p={};p->cpft=CPFT_LARGE_TEXT;
        HRESULT hr=SHStrDupW(L"FaceLink Lab",&p->pszLabel);
        if(FAILED(hr)){CoTaskMemFree(p);return hr;}*out=p;return S_OK;
    }
    HR GetCredentialCount(DWORD* n,DWORD* d,BOOL* automatic) override{
        if(!n||!d||!automatic)return E_POINTER;
        *n=ready&&listed?1:0;*d=CREDENTIAL_PROVIDER_NO_DEFAULT;*automatic=FALSE;return S_OK;
    }
    HR GetCredentialAt(DWORD i,ICredentialProviderCredential** out) override{
        if(!out)return E_POINTER;*out=nullptr;if(i||!ready||!listed)return E_INVALIDARG;
        *out=static_cast<ICredentialProviderCredential2*>(this);AddRef();return S_OK;
    }
    HR Advise(ICredentialProviderCredentialEvents*) override{return E_NOTIMPL;}
    HR SetSelected(BOOL* a) override{if(!a)return E_POINTER;*a=FALSE;selected=ready&&listed;return selected?S_OK:E_UNEXPECTED;}
    HR SetDeselected() override{selected=false;return S_OK;}
    HR GetUserSid(LPWSTR* out) override{return out?SHStrDupW(sid,out):E_POINTER;}
    HR GetFieldState(DWORD i,CREDENTIAL_PROVIDER_FIELD_STATE* s,CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE* t) override{
        if(!s||!t)return E_POINTER;if(i)return E_INVALIDARG;
        *s=CPFS_DISPLAY_IN_BOTH;*t=CPFIS_NONE;return S_OK;
    }
    HR GetStringValue(DWORD i,LPWSTR* s) override{return !s?E_POINTER:i?E_INVALIDARG:SHStrDupW(L"FaceLink Lab",s);}
    HR GetBitmapValue(DWORD,HBITMAP*) override{return E_NOTIMPL;}
    HR GetCheckboxValue(DWORD,BOOL*,LPWSTR*) override{return E_NOTIMPL;}
    HR GetSubmitButtonValue(DWORD,DWORD*) override{return E_NOTIMPL;}
    HR GetComboBoxValueCount(DWORD,DWORD*,DWORD*) override{return E_NOTIMPL;}
    HR GetComboBoxValueAt(DWORD,DWORD,LPWSTR*) override{return E_NOTIMPL;}
    HR SetStringValue(DWORD,LPCWSTR) override{return E_NOTIMPL;}
    HR SetCheckboxValue(DWORD,BOOL) override{return E_NOTIMPL;}
    HR SetComboBoxSelectedValue(DWORD,DWORD) override{return E_NOTIMPL;}
    HR CommandLinkClicked(DWORD) override{return E_NOTIMPL;}
    HR GetSerialization(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* r,CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* buf,LPWSTR* msg,CREDENTIAL_PROVIDER_STATUS_ICON* icon) override{
        if(!r||!buf)return E_POINTER;
        *r=CPGSR_NO_CREDENTIAL_NOT_FINISHED;*buf={};if(msg)*msg=nullptr;if(icon)*icon=CPSI_NONE;
        return selected?S_OK:E_UNEXPECTED;
    }
    HR ReportResult(NTSTATUS,NTSTATUS,LPWSTR*,CREDENTIAL_PROVIDER_STATUS_ICON*) override{return E_NOTIMPL;}
};
#include "UserArrayTests.hpp"
static int account(LPCWSTR expected){
    WCHAR name[512];DWORD size=512;
    if(!GetUserNameW(name,&size))return 11;
    USER_INFO_24* u=nullptr;
    if(NetUserGetInfo(nullptr,name,24,(LPBYTE*)&u)!=NERR_Success)return 12;
    LPWSTR actual=nullptr;
    bool match=u->usri24_user_sid&&ConvertSidToStringSidW(u->usri24_user_sid,&actual)&&!wcscmp(actual,expected);
    bool msa=u->usri24_internet_identity&&u->usri24_internet_provider_name&&
        !_wcsicmp(u->usri24_internet_provider_name,L"MicrosoftAccount");
    LocalFree(actual);NetApiBufferFree(u);
    return !match?13:!msa?14:0;
}
extern "C" __declspec(dllexport) int RunPreview(LPCWSTR sid,int scenario,int matched){
    if(!sid)return 10;int error=account(sid);if(error)return error;
    Preview obj(sid);
    ICredentialProvider* p=&obj;
    DWORD n=0,d=0;BOOL automatic=TRUE;
    if(FAILED(p->SetUsageScenario((CREDENTIAL_PROVIDER_USAGE_SCENARIO)scenario,0)))return 20;
    LabUser current(sid);LabUsers users(&current);
    if(FAILED(obj.SetUserArray(&users)))return 26;
    if(FAILED(p->GetCredentialCount(&n,&d,&automatic))||n!=1||automatic||d!=CREDENTIAL_PROVIDER_NO_DEFAULT)return 21;
    ICredentialProviderCredential* tile=nullptr;
    if(FAILED(p->GetCredentialAt(0,&tile)))return 22;
    ICredentialProviderCredential2* v2=nullptr;
    HRESULT hr=tile->QueryInterface(IID_PPV_ARGS(&v2));tile->Release();
    if(FAILED(hr))return 23;
    LPWSTR id=nullptr;
    bool same=SUCCEEDED(v2->GetUserSid(&id))&&id&&!wcscmp(id,sid);
    CoTaskMemFree(id);
    int result=24;
    if(same&&SUCCEEDED(v2->SetSelected(&automatic))&&!automatic){
        result=0;
        if(matched){
            CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE r=CPGSR_RETURN_CREDENTIAL_FINISHED;
            CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION b={};
            hr=v2->GetSerialization(&r,&b,nullptr,nullptr);
            result=SUCCEEDED(hr)&&r==CPGSR_NO_CREDENTIAL_NOT_FINISHED&&!b.rgbSerialization&&!b.cbSerialization?1:25;
        }
    }
    v2->SetDeselected();v2->Release();return result;
}

