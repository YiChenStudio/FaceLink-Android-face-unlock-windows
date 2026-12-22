// Test-only user list for the in-process host. No credential data.
template<class I> struct TestInterface : I {
    LONG refs=1;
    HR QueryInterface(REFIID id,void** out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(id!=IID_IUnknown && id!=__uuidof(I))return E_NOINTERFACE;
        *out=static_cast<I*>(this); AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override{return InterlockedDecrement(&refs);}
};
struct LabUser final : TestInterface<ICredentialProviderUser>{
    LPCWSTR id;
    explicit LabUser(LPCWSTR s):id(s){}
    HR GetSid(LPWSTR* value) override{return id?SHStrDupW(id,value):E_FAIL;}
    HR GetProviderID(GUID*) override{return E_NOTIMPL;}
    HR GetStringValue(REFPROPERTYKEY,LPWSTR*) override{return E_NOTIMPL;}
    HR GetValue(REFPROPERTYKEY,PROPVARIANT*) override{return E_NOTIMPL;}
};
struct LabUsers final : TestInterface<ICredentialProviderUserArray>{
    LabUser* entries[2];
    LabUsers(LabUser* a=nullptr, LabUser* b=nullptr):entries{a,b}{}
    HR SetProviderFilter(REFGUID) override{return E_NOTIMPL;}
    HR GetAccountOptions(CREDENTIAL_PROVIDER_ACCOUNT_OPTIONS*) override{return E_NOTIMPL;}
    HR GetCount(DWORD* n) override{if(!n)return E_POINTER;*n=entries[1]?2:entries[0]?1:0;return S_OK;}
    HR GetAt(DWORD i,ICredentialProviderUser** out) override{
        if(!out)return E_POINTER;*out=nullptr;
        if(i>=2||!entries[i])return E_INVALIDARG;
        *out=entries[i];(*out)->AddRef();return S_OK;
    }
};

static bool CountIs(ICredentialProvider* p,DWORD expected){
    DWORD count=99,def=0;BOOL automatic=TRUE;
    if(FAILED(p->GetCredentialCount(&count,&def,&automatic))||count!=expected||
            def!=CREDENTIAL_PROVIDER_NO_DEFAULT||automatic)return false;
    ICredentialProviderCredential* unexpected=nullptr;
    return FAILED(p->GetCredentialAt(expected,&unexpected))&&!unexpected;
}
extern "C" __declspec(dllexport) int TestUserArray(LPCWSTR owner){
    if(!owner)return 100;
    Preview preview(owner);
    ICredentialProvider* p=&preview;
    ICredentialProviderSetUserArray* list=nullptr;
    if(FAILED(p->QueryInterface(IID_PPV_ARGS(&list))))return 101;
    LabUser self(owner),other(L"S-1-0-0"),broken(nullptr);
    LabUsers empty,wrong(&other),both(&other,&self),dup(&self,&self),invalid(&self,&broken);
    if(FAILED(p->SetUsageScenario(CPUS_UNLOCK_WORKSTATION,0))||!CountIs(p,0))return 102;
    if(FAILED(list->SetUserArray(&empty))||!CountIs(p,0))return 103;
    if(FAILED(list->SetUserArray(&wrong))||!CountIs(p,0))return 104;
    if(FAILED(list->SetUserArray(&both))||!CountIs(p,1))return 105;
    ICredentialProviderCredential* tile=nullptr;
    BOOL automatic=TRUE;
    if(FAILED(p->GetCredentialAt(0,&tile))||FAILED(tile->SetSelected(&automatic))||automatic)return 106;
    if(FAILED(list->SetUserArray(&wrong))||!CountIs(p,0))return 107;
    CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE r=CPGSR_RETURN_CREDENTIAL_FINISHED;
    CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION b={};
    HRESULT hr=tile->GetSerialization(&r,&b,nullptr,nullptr);
    tile->Release();
    if(SUCCEEDED(hr)||r!=CPGSR_NO_CREDENTIAL_NOT_FINISHED||b.cbSerialization||b.rgbSerialization)return 108;
    if(SUCCEEDED(list->SetUserArray(&dup))||!CountIs(p,0))return 109;
    if(SUCCEEDED(list->SetUserArray(&invalid))||!CountIs(p,0))return 110;
    if(SUCCEEDED(list->SetUserArray(nullptr))||!CountIs(p,0))return 111;
    if(SUCCEEDED(p->SetUsageScenario(CPUS_CREDUI,0))||!CountIs(p,0))return 112;
    void* filter=nullptr;
    if(p->QueryInterface(__uuidof(ICredentialProviderFilter),&filter)!=E_NOINTERFACE||filter)return 113;
    list->Release();
    if(self.refs!=1||other.refs!=1||broken.refs!=1)return 114;
    return 0;
}
