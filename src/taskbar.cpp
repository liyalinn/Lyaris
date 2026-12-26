#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <objbase.h>
#include <ocidl.h>
#include <oleauto.h>
#include <xamlom.h>

inline void *operator new(size_t, void *p) noexcept { return p; }

static const CLSID CLSID_LyarisTb = {
    0x7a3d8c21, 0x4b6e, 0x4e9f, {0x9a, 0x12, 0x5c, 0x8d, 0x3e, 0x1f, 0x2a, 0x4b}
};
static const IID kIID_IUnknown = {
    0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};
static const IID kIID_IClassFactory = {
    0x00000001, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};
static const IID kIID_IObjectWithSite = {
    0xfc4801a3, 0x2ba9, 0x11cf, {0xa2, 0x29, 0x00, 0xaa, 0x00, 0x3d, 0x73, 0x52}
};
static const IID kIID_IVisualTreeService = {
    0xa593b11a, 0xd17f, 0x48bb, {0x8f, 0x66, 0x83, 0x91, 0x07, 0x31, 0xc8, 0xa5}
};
static const IID kIID_IVisualTreeServiceCallback = {
    0xaa7a8931, 0x80e4, 0x4fec, {0x8f, 0x3b, 0x55, 0x3f, 0x87, 0xb4, 0x96, 0x6e}
};
static const IID kIID_IVisualTreeServiceCallback2 = {
    0xbad9eb88, 0xae77, 0x4397, {0xb9, 0x48, 0x5f, 0xa2, 0xdb, 0x0a, 0x19, 0xea}
};
static const IID kIID_IXamlDiagnostics = {
    0x18c9e2b6, 0x3f43, 0x4116, {0x9f, 0x2b, 0xff, 0x93, 0x5d, 0x77, 0x70, 0xd2}
};

static volatile LONG g_mod_refs = 0;

static inline bool guid_eq(REFGUID a, REFGUID b) {
    const unsigned int *pa = reinterpret_cast<const unsigned int *>(&a);
    const unsigned int *pb = reinterpret_cast<const unsigned int *>(&b);
    return pa[0] == pb[0] && pa[1] == pb[1] && pa[2] == pb[2] && pa[3] == pb[3];
}

static inline bool wstr_eq(const wchar_t *a, const wchar_t *b) {
    if (!a || !b) return false;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static inline bool wstr_ieq(const wchar_t *a, const wchar_t *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        wchar_t ca = (*a >= L'A' && *a <= L'Z') ? (*a + 32) : *a;
        wchar_t cb = (*b >= L'A' && *b <= L'Z') ? (*b + 32) : *b;
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == *b;
}

static inline bool wstr_has(const wchar_t *hay, const wchar_t *needle) {
    if (!hay || !needle) return false;
    for (; *hay; hay++) {
        const wchar_t *h = hay, *n = needle;
        while (*h && *n && *h == *n) { h++; n++; }
        if (!*n) return true;
    }
    return false;
}

static void *alloc_zero(size_t n) {
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n);
}
static void free_mem(void *p) {
    if (p) HeapFree(GetProcessHeap(), 0, p);
}

static void free_chain(unsigned int sc, PropertyChainSource *srcs, unsigned int pc, PropertyChainValue *props) {
    if (srcs) {
        for (unsigned int i = 0; i < sc; i++) {
            SysFreeString(srcs[i].TargetType);
            SysFreeString(srcs[i].Name);
            SysFreeString(srcs[i].SrcInfo.FileName);
            SysFreeString(srcs[i].SrcInfo.Hash);
        }
        CoTaskMemFree(srcs);
    }
    if (props) {
        for (unsigned int i = 0; i < pc; i++) {
            SysFreeString(props[i].Type);
            SysFreeString(props[i].DeclaringType);
            SysFreeString(props[i].ValueType);
            SysFreeString(props[i].ItemType);
            SysFreeString(props[i].Value);
            SysFreeString(props[i].PropertyName);
        }
        CoTaskMemFree(props);
    }
}

class LyarisTap final : public IObjectWithSite, public IVisualTreeServiceCallback2 {
    volatile LONG m_ref = 1;
    IVisualTreeService *m_vts = nullptr;
    bool m_want_hide = true;
    int m_applied = 0;

    void apply_visibility(InstanceHandle handle, bool hide) {
        IVisualTreeService *vts = m_vts;
        if (!vts) return;
        unsigned int sc = 0, pc = 0;
        PropertyChainSource *srcs = nullptr;
        PropertyChainValue *props = nullptr;
        if (FAILED(vts->GetPropertyValuesChain(handle, &sc, &srcs, &pc, &props))) return;

        unsigned int vis_idx = 0;
        bool has_vis = false;
        bool is_start_btn = false;
        bool saw_auto_id = false;
        for (unsigned int i = 0; i < pc; i++) {
            if (!props[i].PropertyName) continue;
            if (wstr_eq(props[i].PropertyName, L"Visibility")) {
                vis_idx = props[i].Index;
                has_vis = true;
            } else if (wstr_has(props[i].PropertyName, L"AutomationId")) {
                saw_auto_id = true;
                if (wstr_eq(props[i].Value, L"StartButton")) {
                    is_start_btn = true;
                }
            }
        }
        free_chain(sc, srcs, pc, props);

        if (!has_vis || (saw_auto_id && !is_start_btn)) return;

        BSTR ty = SysAllocString(L"Windows.UI.Xaml.Visibility");
        BSTR val = SysAllocString(hide ? L"Collapsed" : L"Visible");
        InstanceHandle val_handle = 0;
        if (ty && val && SUCCEEDED(vts->CreateInstance(ty, val, &val_handle)) && val_handle) {
            if (SUCCEEDED(vts->SetProperty(handle, val_handle, vis_idx))) {
                m_applied++;
            }
        }
        if (ty) SysFreeString(ty);
        if (val) SysFreeString(val);
    }

public:
    static LyarisTap *Create() {
        void *mem = alloc_zero(sizeof(LyarisTap));
        return mem ? new (mem) LyarisTap() : nullptr;
    }

    LyarisTap() { InterlockedIncrement(&g_mod_refs); }
    ~LyarisTap() {
        if (m_vts) { m_vts->Release(); m_vts = nullptr; }
        InterlockedDecrement(&g_mod_refs);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
        if (!ppv) return E_POINTER;
        if (guid_eq(riid, kIID_IUnknown) || guid_eq(riid, kIID_IObjectWithSite)) {
            *ppv = static_cast<IObjectWithSite *>(this);
        } else if (guid_eq(riid, kIID_IVisualTreeServiceCallback) || guid_eq(riid, kIID_IVisualTreeServiceCallback2)) {
            *ppv = static_cast<IVisualTreeServiceCallback2 *>(this);
        } else {
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_ref));
    }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_ref));
        if (r == 0) {
            this->~LyarisTap();
            free_mem(this);
        }
        return r;
    }

    HRESULT STDMETHODCALLTYPE SetSite(IUnknown *pUnkSite) override {
        if (!pUnkSite) {
            if (m_vts) { m_vts->Release(); m_vts = nullptr; }
            return S_OK;
        }

        IXamlDiagnostics *diag = nullptr;
        if (SUCCEEDED(pUnkSite->QueryInterface(kIID_IXamlDiagnostics, (void **)&diag)) && diag) {
            BSTR data = nullptr;
            if (SUCCEEDED(diag->GetInitializationData(&data)) && data) {
                m_want_hide = !wstr_ieq(data, L"show");
                SysFreeString(data);
            }
            diag->Release();
        }

        if (SUCCEEDED(pUnkSite->QueryInterface(kIID_IVisualTreeService, (void **)&m_vts)) && m_vts) {
            if (SUCCEEDED(m_vts->AdviseVisualTreeChange(this))) {
                DWORD start = GetTickCount();
                DWORD applied_at = 0;
                while (GetTickCount() - start < 1200) {
                    MSG msg;
                    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                        TranslateMessage(&msg);
                        DispatchMessageW(&msg);
                    }
                    if (m_applied > 0) {
                        if (!applied_at) applied_at = GetTickCount();
                        if (GetTickCount() - applied_at >= 40) break;
                    }
                    MsgWaitForMultipleObjects(0, nullptr, FALSE, 15, QS_ALLINPUT);
                }
                m_vts->UnadviseVisualTreeChange(this);
            }
            m_vts->Release();
            m_vts = nullptr;
        }
        HeapCompact(GetProcessHeap(), 0);
        return E_ABORT;
    }
    HRESULT STDMETHODCALLTYPE GetSite(REFIID, void **ppv) override {
        if (ppv) *ppv = nullptr;
        return E_FAIL;
    }

    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(ParentChildRelation, VisualElement element, VisualMutationType mutation) override {
        if (mutation == Add && wstr_eq(element.Name, L"LaunchListButton")) {
            if (!element.Type || wstr_has(element.Type, L"ExperienceToggleButton")) {
                apply_visibility(element.Handle, m_want_hide);
            }
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnElementStateChanged(InstanceHandle, VisualElementState, LPCWSTR) override {
        return S_OK;
    }
};

class LyarisFactory final : public IClassFactory {
    volatile LONG m_ref = 1;
public:
    static LyarisFactory *Create() {
        void *mem = alloc_zero(sizeof(LyarisFactory));
        return mem ? new (mem) LyarisFactory() : nullptr;
    }
    LyarisFactory() { InterlockedIncrement(&g_mod_refs); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
        if (!ppv) return E_POINTER;
        if (guid_eq(riid, kIID_IUnknown) || guid_eq(riid, kIID_IClassFactory)) {
            *ppv = static_cast<IClassFactory *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_ref));
        if (r == 0) {
            InterlockedDecrement(&g_mod_refs);
            free_mem(this);
        }
        return r;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *outer, REFIID riid, void **ppv) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        LyarisTap *tap = LyarisTap::Create();
        if (!tap) return E_OUTOFMEMORY;
        HRESULT hr = tap->QueryInterface(riid, ppv);
        tap->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
        if (fLock) InterlockedIncrement(&g_mod_refs);
        else InterlockedDecrement(&g_mod_refs);
        return S_OK;
    }
};

extern "C" {
BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) {
    return TRUE;
}

__declspec(dllexport) HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID *ppv) {
    if (!guid_eq(rclsid, CLSID_LyarisTb)) return CLASS_E_CLASSNOTAVAILABLE;
    LyarisFactory *f = LyarisFactory::Create();
    if (!f) return E_OUTOFMEMORY;
    HRESULT hr = f->QueryInterface(riid, ppv);
    f->Release();
    return hr;
}

__declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow(void) {
    return InterlockedCompareExchange(&g_mod_refs, 0, 0) == 0 ? S_OK : S_FALSE;
}
}
