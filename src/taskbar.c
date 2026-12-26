#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <objbase.h>
#include <ocidl.h>
#include <oleauto.h>
#include <xamlom.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

static inline bool guid_eq(const GUID *a, const GUID *b) {
    const uint32_t *pa = (const uint32_t *)a;
    const uint32_t *pb = (const uint32_t *)b;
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
        wchar_t ca = (*a >= L'A' && *a <= L'Z') ? (wchar_t)(*a + 32) : *a;
        wchar_t cb = (*b >= L'A' && *b <= L'Z') ? (wchar_t)(*b + 32) : *b;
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

typedef struct {
    IObjectWithSite site;
    IVisualTreeServiceCallback2 cb;
    volatile LONG ref;
    SRWLOCK lock;
    IVisualTreeService *vts;
    bool want_hide;
    volatile LONG applied;
} LyarisTap;

static inline LyarisTap *tap_from_site(IObjectWithSite *p) {
    return (LyarisTap *)((uint8_t *)p - offsetof(LyarisTap, site));
}

static inline LyarisTap *tap_from_cb(IVisualTreeServiceCallback2 *p) {
    return (LyarisTap *)((uint8_t *)p - offsetof(LyarisTap, cb));
}

static ULONG tap_addref_impl(LyarisTap *self) {
    return (ULONG)InterlockedIncrement(&self->ref);
}

static ULONG tap_release_impl(LyarisTap *self) {
    ULONG r = (ULONG)InterlockedDecrement(&self->ref);
    if (r == 0) {
        if (self->vts) {
            self->vts->lpVtbl->Release(self->vts);
            self->vts = NULL;
        }
        InterlockedDecrement(&g_mod_refs);
        free_mem(self);
    }
    return r;
}

static HRESULT tap_qi_impl(LyarisTap *self, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    if (guid_eq(riid, &kIID_IUnknown) || guid_eq(riid, &kIID_IObjectWithSite)) {
        *ppv = &self->site;
    } else if (guid_eq(riid, &kIID_IVisualTreeServiceCallback) || guid_eq(riid, &kIID_IVisualTreeServiceCallback2)) {
        *ppv = &self->cb;
    } else {
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    tap_addref_impl(self);
    return S_OK;
}

static void tap_apply_visibility(LyarisTap *self, InstanceHandle handle, bool hide) {
    AcquireSRWLockShared(&self->lock);
    IVisualTreeService *vts = self->vts;
    if (vts) vts->lpVtbl->AddRef(vts);
    ReleaseSRWLockShared(&self->lock);
    if (!vts) return;
    unsigned int sc = 0, pc = 0;
    PropertyChainSource *srcs = NULL;
    PropertyChainValue *props = NULL;
    if (FAILED(vts->lpVtbl->GetPropertyValuesChain(vts, handle, &sc, &srcs, &pc, &props))) {
        vts->lpVtbl->Release(vts);
        return;
    }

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

    if (!has_vis || (saw_auto_id && !is_start_btn)) {
        vts->lpVtbl->Release(vts);
        return;
    }

    BSTR ty = SysAllocString(L"Windows.UI.Xaml.Visibility");
    BSTR val = SysAllocString(hide ? L"Collapsed" : L"Visible");
    InstanceHandle val_handle = 0;
    if (ty && val && SUCCEEDED(vts->lpVtbl->CreateInstance(vts, ty, val, &val_handle)) && val_handle) {
        if (SUCCEEDED(vts->lpVtbl->SetProperty(vts, handle, val_handle, vis_idx))) {
            InterlockedIncrement(&self->applied);
        }
    }
    if (ty) SysFreeString(ty);
    if (val) SysFreeString(val);
    vts->lpVtbl->Release(vts);
}

static HRESULT STDMETHODCALLTYPE tap_site_qi(IObjectWithSite *This, REFIID riid, void **ppv) {
    return tap_qi_impl(tap_from_site(This), riid, ppv);
}

static ULONG STDMETHODCALLTYPE tap_site_addref(IObjectWithSite *This) {
    return tap_addref_impl(tap_from_site(This));
}

static ULONG STDMETHODCALLTYPE tap_site_release(IObjectWithSite *This) {
    return tap_release_impl(tap_from_site(This));
}

static HRESULT STDMETHODCALLTYPE tap_set_site(IObjectWithSite *This, IUnknown *pUnkSite) {
    LyarisTap *self = tap_from_site(This);
    if (!pUnkSite) {
        AcquireSRWLockExclusive(&self->lock);
        IVisualTreeService *old = self->vts;
        self->vts = NULL;
        ReleaseSRWLockExclusive(&self->lock);
        if (old) old->lpVtbl->Release(old);
        return S_OK;
    }

    IXamlDiagnostics *diag = NULL;
    if (SUCCEEDED(pUnkSite->lpVtbl->QueryInterface(pUnkSite, &kIID_IXamlDiagnostics, (void **)&diag)) && diag) {
        BSTR data = NULL;
        if (SUCCEEDED(diag->lpVtbl->GetInitializationData(diag, &data)) && data) {
            self->want_hide = !wstr_ieq(data, L"show");
            SysFreeString(data);
        }
        diag->lpVtbl->Release(diag);
    }

    IVisualTreeService *vts = NULL;
    if (SUCCEEDED(pUnkSite->lpVtbl->QueryInterface(pUnkSite, &kIID_IVisualTreeService, (void **)&vts)) && vts) {
        AcquireSRWLockExclusive(&self->lock);
        IVisualTreeService *prev = self->vts;
        self->vts = vts;
        ReleaseSRWLockExclusive(&self->lock);
        if (prev) prev->lpVtbl->Release(prev);

        if (SUCCEEDED(vts->lpVtbl->AdviseVisualTreeChange(vts, (IVisualTreeServiceCallback *)&self->cb))) {
            LONG want_mons = (LONG)GetSystemMetrics(SM_CMONITORS);
            if (want_mons < 1) want_mons = 1;
            DWORD start = GetTickCount();
            DWORD applied_at = 0;
            LONG last_applied = 0;
            bool got_quit = false;
            while (GetTickCount() - start < 1500) {
                MSG msg;
                while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
                    if (msg.message == WM_QUIT) {
                        PostQuitMessage((int)msg.wParam);
                        got_quit = true;
                        break;
                    }
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                if (got_quit) break;
                LONG cur_applied = InterlockedCompareExchange(&self->applied, 0, 0);
                if (cur_applied != last_applied) {
                    last_applied = cur_applied;
                    applied_at = GetTickCount();
                }
                if (cur_applied > 0) {
                    DWORD wait_ms = (cur_applied >= want_mons) ? 40u : 250u;
                    if (GetTickCount() - applied_at >= wait_ms) break;
                }
                MsgWaitForMultipleObjects(0, NULL, FALSE, 15, QS_ALLINPUT);
            }
            vts->lpVtbl->UnadviseVisualTreeChange(vts, (IVisualTreeServiceCallback *)&self->cb);
        }
        AcquireSRWLockExclusive(&self->lock);
        IVisualTreeService *old = self->vts;
        self->vts = NULL;
        ReleaseSRWLockExclusive(&self->lock);
        if (old) old->lpVtbl->Release(old);
    }
    HeapCompact(GetProcessHeap(), 0);
    return E_ABORT;
}

static HRESULT STDMETHODCALLTYPE tap_get_site(IObjectWithSite *This, REFIID riid, void **ppv) {
    (void)This; (void)riid;
    if (ppv) *ppv = NULL;
    return E_FAIL;
}

static HRESULT STDMETHODCALLTYPE tap_cb_qi(IVisualTreeServiceCallback2 *This, REFIID riid, void **ppv) {
    return tap_qi_impl(tap_from_cb(This), riid, ppv);
}

static ULONG STDMETHODCALLTYPE tap_cb_addref(IVisualTreeServiceCallback2 *This) {
    return tap_addref_impl(tap_from_cb(This));
}

static ULONG STDMETHODCALLTYPE tap_cb_release(IVisualTreeServiceCallback2 *This) {
    return tap_release_impl(tap_from_cb(This));
}

static HRESULT STDMETHODCALLTYPE tap_on_vtc(IVisualTreeServiceCallback2 *This, ParentChildRelation rel, VisualElement element, VisualMutationType mutation) {
    (void)rel;
    LyarisTap *self = tap_from_cb(This);
    if (mutation == Add && wstr_eq(element.Name, L"LaunchListButton")) {
        if (!element.Type || wstr_has(element.Type, L"ExperienceToggleButton")) {
            tap_apply_visibility(self, element.Handle, self->want_hide);
        }
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE tap_on_state(IVisualTreeServiceCallback2 *This, InstanceHandle h, VisualElementState st, LPCWSTR ctx) {
    (void)This; (void)h; (void)st; (void)ctx;
    return S_OK;
}

static IObjectWithSiteVtbl kTapSiteVtbl = {
    tap_site_qi,
    tap_site_addref,
    tap_site_release,
    tap_set_site,
    tap_get_site
};

static IVisualTreeServiceCallback2Vtbl kTapCbVtbl = {
    tap_cb_qi,
    tap_cb_addref,
    tap_cb_release,
    tap_on_vtc,
    tap_on_state
};

static LyarisTap *tap_create(void) {
    LyarisTap *t = (LyarisTap *)alloc_zero(sizeof(LyarisTap));
    if (!t) return NULL;
    InitializeSRWLock(&t->lock);
    t->site.lpVtbl = &kTapSiteVtbl;
    t->cb.lpVtbl = &kTapCbVtbl;
    t->ref = 1;
    t->want_hide = true;
    InterlockedIncrement(&g_mod_refs);
    return t;
}

typedef struct {
    IClassFactory cf;
    volatile LONG ref;
} LyarisFactory;

static HRESULT STDMETHODCALLTYPE fac_qi(IClassFactory *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    if (guid_eq(riid, &kIID_IUnknown) || guid_eq(riid, &kIID_IClassFactory)) {
        *ppv = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE fac_addref(IClassFactory *This) {
    return (ULONG)InterlockedIncrement(&((LyarisFactory *)This)->ref);
}

static ULONG STDMETHODCALLTYPE fac_release(IClassFactory *This) {
    LyarisFactory *self = (LyarisFactory *)This;
    ULONG r = (ULONG)InterlockedDecrement(&self->ref);
    if (r == 0) {
        InterlockedDecrement(&g_mod_refs);
        free_mem(self);
    }
    return r;
}

static HRESULT STDMETHODCALLTYPE fac_create(IClassFactory *This, IUnknown *outer, REFIID riid, void **ppv) {
    (void)This;
    if (outer) return CLASS_E_NOAGGREGATION;
    LyarisTap *tap = tap_create();
    if (!tap) return E_OUTOFMEMORY;
    HRESULT hr = tap_qi_impl(tap, riid, ppv);
    tap_release_impl(tap);
    return hr;
}

static HRESULT STDMETHODCALLTYPE fac_lock(IClassFactory *This, BOOL fLock) {
    (void)This;
    if (fLock) InterlockedIncrement(&g_mod_refs);
    else InterlockedDecrement(&g_mod_refs);
    return S_OK;
}

static IClassFactoryVtbl kFacVtbl = {
    fac_qi,
    fac_addref,
    fac_release,
    fac_create,
    fac_lock
};

static LyarisFactory *fac_create_obj(void) {
    LyarisFactory *f = (LyarisFactory *)alloc_zero(sizeof(LyarisFactory));
    if (!f) return NULL;
    f->cf.lpVtbl = &kFacVtbl;
    f->ref = 1;
    InterlockedIncrement(&g_mod_refs);
    return f;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst; (void)reason; (void)reserved;
    return TRUE;
}

__declspec(dllexport) HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID *ppv) {
    if (!guid_eq(rclsid, &CLSID_LyarisTb)) return CLASS_E_CLASSNOTAVAILABLE;
    LyarisFactory *f = fac_create_obj();
    if (!f) return E_OUTOFMEMORY;
    HRESULT hr = fac_qi(&f->cf, riid, ppv);
    fac_release(&f->cf);
    return hr;
}

__declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow(void) {
    return InterlockedCompareExchange(&g_mod_refs, 0, 0) == 0 ? S_OK : S_FALSE;
}
