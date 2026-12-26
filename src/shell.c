#define COBJMACROS
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <xamlom.h>
#include <stdlib.h>
#include <string.h>
#include "lyaris.h"
#include "tb_dll_embed.h"

#define CACHE_MAGIC 0x41584449u
#define CACHE_VERSION 3u

static const GUID kFOLDERID_AppsFolder = {0x1e87508d, 0x89c2, 0x42f0, {0x8a, 0x7e, 0x64, 0x5a, 0x0f, 0x50, 0xca, 0x58}};
static const IID kIID_IShellItem = {0x43826d1e, 0xe718, 0x42ee, {0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe}};
static const IID kIID_IShellItem2 = {0x7e9fb0d3, 0x919f, 0x4307, {0xab, 0x2e, 0x9b, 0x18, 0x60, 0x31, 0x0c, 0x93}};
static const PROPERTYKEY kPKEY_Link_TargetParsingPath = {{0xb9b4b3fc, 0x2b51, 0x4a42, {0xb5, 0xd8, 0x32, 0x41, 0x46, 0xaf, 0xcf, 0x25}}, 2};
static const PROPERTYKEY kPKEY_AppUserModel_PackageInstallPath = {{0x9f4c2855, 0x9f79, 0x4b39, {0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3}}, 15};
static const GUID kBHID_EnumItems = {0x94f60519, 0x2850, 0x4924, {0xaa, 0x5a, 0xd1, 0x5e, 0x84, 0x86, 0x80, 0x39}};
static const IID kIID_IEnumShellItems = {0x70629033, 0xe363, 0x4a28, {0xa5, 0x67, 0x0d, 0xb7, 0x80, 0x06, 0xe6, 0xd7}};
static const IID kIID_IShellItemImageFactory = {0xbcc18b79, 0xba16, 0x442f, {0x80, 0xc4, 0x8a, 0x59, 0xc3, 0x0c, 0x46, 0x3b}};
static const IID kIID_IImageList = {0x46eb5926, 0x582e, 0x4017, {0x9f, 0xdf, 0xe8, 0x99, 0x8d, 0xaa, 0x09, 0x50}};
static const CLSID kCLSID_FileOpenDialog = {0xdc1c5a9c, 0xe88a, 0x4dde, {0xa5, 0xa1, 0x60, 0xf8, 0x2a, 0x20, 0xae, 0xf7}};
static const IID kIID_IFileOpenDialog = {0xd57c7288, 0xd4ad, 0x4768, {0xbe, 0x02, 0x9d, 0x96, 0x95, 0x32, 0xd9, 0x60}};

typedef struct ImgList ImgList;
typedef struct {
    HRESULT(STDMETHODCALLTYPE *QueryInterface)(ImgList *, REFIID, void **);
    ULONG(STDMETHODCALLTYPE *AddRef)(ImgList *);
    ULONG(STDMETHODCALLTYPE *Release)(ImgList *);
    void *Add, *ReplaceIcon, *SetOverlayImage, *Replace, *AddMasked, *Draw, *Remove;
    HRESULT(STDMETHODCALLTYPE *GetIcon)(ImgList *, int, UINT, HICON *);
    void *GetImageInfo, *Copy, *Merge, *Clone, *GetImageRect;
    HRESULT(STDMETHODCALLTYPE *GetIconSize)(ImgList *, int *, int *);
} ImgListVtbl;
struct ImgList { const ImgListVtbl *lpVtbl; };

typedef HRESULT(WINAPI *PFN_CoInitializeEx)(LPVOID, DWORD);
typedef void(WINAPI *PFN_CoUninitialize)(void);
typedef void(WINAPI *PFN_CoTaskMemFree)(LPVOID);
typedef HRESULT(WINAPI *PFN_CoCreateInstance)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
typedef HRESULT(WINAPI *PFN_SHGetKnownFolderItem)(REFKNOWNFOLDERID, DWORD, HANDLE, REFIID, void **);
typedef HRESULT(WINAPI *PFN_SHCreateItemFromParsingName)(PCWSTR, IBindCtx *, REFIID, void **);
typedef DWORD_PTR(WINAPI *PFN_SHGetFileInfoW)(LPCWSTR, DWORD, SHFILEINFOW *, UINT, UINT);
typedef HRESULT(WINAPI *PFN_SHGetImageList)(int, REFIID, void **);
typedef BOOL(WINAPI *PFN_ShellExecuteExW)(SHELLEXECUTEINFOW *);

static struct {
    PFN_CoInitializeEx CoInitializeEx;
    PFN_CoUninitialize CoUninitialize;
    PFN_CoTaskMemFree CoTaskMemFree;
    PFN_CoCreateInstance CoCreateInstance;
    PFN_SHGetKnownFolderItem SHGetKnownFolderItem;
    PFN_SHCreateItemFromParsingName SHCreateItemFromParsingName;
    PFN_SHGetFileInfoW SHGetFileInfoW;
    PFN_SHGetImageList SHGetImageList;
    PFN_ShellExecuteExW ShellExecuteExW;
} api;

static int load_api(void) {
    HMODULE ole = LoadLibraryW(L"ole32.dll");
    HMODULE sh = LoadLibraryW(L"shell32.dll");
    if (!ole || !sh) return 0;
    api.CoInitializeEx = (PFN_CoInitializeEx)(void *)GetProcAddress(ole, "CoInitializeEx");
    api.CoUninitialize = (PFN_CoUninitialize)(void *)GetProcAddress(ole, "CoUninitialize");
    api.CoTaskMemFree = (PFN_CoTaskMemFree)(void *)GetProcAddress(ole, "CoTaskMemFree");
    api.CoCreateInstance = (PFN_CoCreateInstance)(void *)GetProcAddress(ole, "CoCreateInstance");
    api.SHGetKnownFolderItem = (PFN_SHGetKnownFolderItem)(void *)GetProcAddress(sh, "SHGetKnownFolderItem");
    api.SHCreateItemFromParsingName = (PFN_SHCreateItemFromParsingName)(void *)GetProcAddress(sh, "SHCreateItemFromParsingName");
    api.SHGetFileInfoW = (PFN_SHGetFileInfoW)(void *)GetProcAddress(sh, "SHGetFileInfoW");
    api.SHGetImageList = (PFN_SHGetImageList)(void *)GetProcAddress(sh, "SHGetImageList");
    if (!api.SHGetImageList) api.SHGetImageList = (PFN_SHGetImageList)(void *)GetProcAddress(sh, MAKEINTRESOURCEA(727));
    api.ShellExecuteExW = (PFN_ShellExecuteExW)(void *)GetProcAddress(sh, "ShellExecuteExW");
    return api.CoInitializeEx && api.CoUninitialize && api.CoTaskMemFree;
}

typedef struct { uint8_t *p; size_t len, cap; } Buf;

static int buf_push(Buf *b, const void *data, size_t n) {
    if (n == 0) return 1;
    if (b->len + n > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 4096;
        while (nc < b->len + n) nc *= 2;
        uint8_t *np = (uint8_t *)realloc(b->p, nc);
        if (!np) return 0;
        b->p = np;
        b->cap = nc;
    }
    memcpy(b->p + b->len, data, n);
    b->len += n;
    return 1;
}

static int str_push(Buf *pool, const wchar_t *s, uint32_t *off_out, uint32_t *len_out) {
    uint32_t off = (uint32_t)(pool->len / 2);
    uint32_t n = (uint32_t)wcslen(s);
    if (!buf_push(pool, s, (size_t)n * 2)) return 0;
    *off_out = off;
    *len_out = n;
    return 1;
}

static void resample(const uint32_t *src, int sw, int sh, uint32_t *dst, int size) {

    float scale = (float)(sw > sh ? sw : sh) / (float)size;
    int ow = (int)(sw / scale + 0.5f), oh = (int)(sh / scale + 0.5f);
    int ox = (size - ow) / 2, oy = (size - oh) / 2;
    memset(dst, 0, (size_t)size * size * 4);
    for (int j = 0; j < oh; j++) {
        float sy0 = j * scale, sy1 = sy0 + scale;
        for (int i = 0; i < ow; i++) {
            float sx0 = i * scale, sx1 = sx0 + scale;
            float acc[4] = {0, 0, 0, 0}, wsum = 0;
            for (int sy = (int)sy0; sy < (int)(sy1 + 0.999f) && sy < sh; sy++) {
                float wy = (sy + 1 < sy1 ? sy + 1 : sy1) - (sy > sy0 ? sy : sy0);
                if (wy <= 0) continue;
                for (int sx = (int)sx0; sx < (int)(sx1 + 0.999f) && sx < sw; sx++) {
                    float wx = (sx + 1 < sx1 ? sx + 1 : sx1) - (sx > sx0 ? sx : sx0);
                    if (wx <= 0) continue;
                    uint32_t p = src[(size_t)sy * sw + sx];
                    float w = wx * wy;
                    acc[0] += (p & 255) * w;
                    acc[1] += ((p >> 8) & 255) * w;
                    acc[2] += ((p >> 16) & 255) * w;
                    acc[3] += (p >> 24) * w;
                    wsum += w;
                }
            }
            if (wsum <= 0) continue;
            uint32_t b = (uint32_t)(acc[0] / wsum + .5f), g = (uint32_t)(acc[1] / wsum + .5f);
            uint32_t r = (uint32_t)(acc[2] / wsum + .5f), a = (uint32_t)(acc[3] / wsum + .5f);
            dst[(size_t)(oy + j) * size + ox + i] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

static void fix_alpha(uint32_t *px, size_t n, const uint32_t *mask_px, int assume_straight) {
    int any_alpha = 0, straight = assume_straight ? 1 : 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t a = px[i] >> 24;
        if (a) any_alpha = 1;
        if (!straight && (((px[i] >> 16) & 255) > a + 2 ||
                          ((px[i] >> 8) & 255) > a + 2 ||
                          (px[i] & 255) > a + 2)) {
            straight = 1;
        }
    }
    if (!any_alpha) {
        for (size_t i = 0; i < n; i++) {
            int opaque = mask_px ? ((mask_px[i] & 0xFFFFFF) == 0) : ((px[i] & 0xFFFFFF) != 0);
            px[i] = opaque ? (px[i] | 0xFF000000u) : 0;
        }
        return;
    }
    if (straight) {
        for (size_t i = 0; i < n; i++) {
            uint32_t a = px[i] >> 24;
            uint32_t r = (((px[i] >> 16) & 255) * a + 127) / 255;
            uint32_t g = (((px[i] >> 8) & 255) * a + 127) / 255;
            uint32_t b = ((px[i] & 255) * a + 127) / 255;
            px[i] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    } else {
        for (size_t i = 0; i < n; i++) {
            uint32_t a = px[i] >> 24;
            uint32_t r = (px[i] >> 16) & 255;
            uint32_t g = (px[i] >> 8) & 255;
            uint32_t b = px[i] & 255;
            if (r > a) r = a;
            if (g > a) g = a;
            if (b > a) b = a;
            px[i] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

static uint32_t *bitmap_pixels(HBITMAP hbm, int *w, int *h) {
    BITMAP bm;
    if (!GetObjectW(hbm, sizeof bm, &bm) || bm.bmWidth <= 0 || bm.bmHeight == 0) return NULL;
    int bw = bm.bmWidth, bh = bm.bmHeight < 0 ? -bm.bmHeight : bm.bmHeight;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = bw;
    bi.bmiHeader.biHeight = -bh;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    uint32_t *px = (uint32_t *)malloc((size_t)bw * bh * 4);
    if (!px) return NULL;
    HDC dc = GetDC(NULL);
    int ok = GetDIBits(dc, hbm, 0, (UINT)bh, px, &bi, DIB_RGB_COLORS);
    ReleaseDC(NULL, dc);
    if (!ok) { free(px); return NULL; }
    *w = bw;
    *h = bh;
    return px;
}

static int push_icon_pixels(Buf *icons, uint32_t *px, int w, int h, int size, uint32_t *idx_out) {
    uint32_t *out = (uint32_t *)malloc((size_t)size * size * 4);
    if (!out) return 0;
    if (w == size && h == size) memcpy(out, px, (size_t)size * size * 4);
    else resample(px, w, h, out, size);
    *idx_out = (uint32_t)(icons->len / ((size_t)size * size * 4));
    int ok = buf_push(icons, out, (size_t)size * size * 4);
    free(out);
    return ok;
}

static int push_hicon(Buf *icons, HICON hi, int size, uint32_t *idx_out) {
    ICONINFO ii;
    if (!GetIconInfo(hi, &ii)) return 0;
    int ok = 0, w = 0, h = 0, mw = 0, mh = 0;
    uint32_t *px = ii.hbmColor ? bitmap_pixels(ii.hbmColor, &w, &h) : NULL;
    uint32_t *mask = ii.hbmMask ? bitmap_pixels(ii.hbmMask, &mw, &mh) : NULL;
    if (px) {
        fix_alpha(px, (size_t)w * h, (mask && mw == w && mh >= h) ? mask : NULL, 1);
        ok = push_icon_pixels(icons, px, w, h, size, idx_out);
    } else if (mask && mw > 0 && mh >= 2 && (mh & 1) == 0) {
        w = mw;
        h = mh / 2;
        px = (uint32_t *)malloc((size_t)w * h * 4);
        if (px) {
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    int and_bit = (mask[(size_t)y * w + x] & 0xFFFFFFu) != 0;
                    int xor_bit = (mask[(size_t)(y + h) * w + x] & 0xFFFFFFu) != 0;
                    if (!and_bit) px[(size_t)y * w + x] = xor_bit ? 0xFFFFFFFFu : 0xFF000000u;
                    else px[(size_t)y * w + x] = xor_bit ? 0xFFFFFFFFu : 0u;
                }
            }
            ok = push_icon_pixels(icons, px, w, h, size, idx_out);
        }
    }
    free(px);
    free(mask);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    return ok;
}

static int ends_with_i(const wchar_t *s, const wchar_t *suffix) {
    size_t a = wcslen(s), b = wcslen(suffix);
    return a >= b && _wcsicmp(s + a - b, suffix) == 0;
}

static int starts_with_i(const wchar_t *s, const wchar_t *prefix) {
    return _wcsnicmp(s, prefix, wcslen(prefix)) == 0;
}

static int skip_app(const wchar_t *name, const wchar_t *parse) {
    static const wchar_t *doc_ext[] = {L".txt", L".htm", L".html", L".chm", L".pdf", L".rtf",
                                       L".md", L".ini", L".log", L".xml", L".hlp", L".mht"};
    for (unsigned i = 0; i < sizeof doc_ext / sizeof doc_ext[0]; i++)
        if (ends_with_i(parse, doc_ext[i])) return 1;
    if (starts_with_i(name, L"Uninstall") || starts_with_i(name, L"Readme") ||
        starts_with_i(name, L"Read Me") || starts_with_i(name, L"Release Notes"))
        return 1;
    if (starts_with_i(parse, L"http://") || starts_with_i(parse, L"https://")) return 1;
    if (wcsstr(name, L" FAQ") || wcsstr(name, L" Documentation") || wcsstr(name, L" Help") ||
        wcsstr(name, L" Website") || wcsstr(name, L" Manual"))
        return 1;

    if (parse[0] && parse[1] == L':') {
        DWORD a = GetFileAttributesW(parse);
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return 1;
    }
    return 0;
}

typedef struct { uint32_t name_off, name_len, launch_off, launch_len, icon; } AppRec;
typedef struct { uint32_t ext_off, ext_len, icon; } ExtRec;

static ImgList *pick_image_list(int icon_px) {

    static const int order[] = {1, 0, 2, 4};
    ImgList *best = NULL;
    for (unsigned i = 0; i < 4; i++) {
        ImgList *il = NULL;
        if (FAILED(api.SHGetImageList(order[i], &kIID_IImageList, (void **)&il)) || !il) continue;
        int cx = 0, cy = 0;
        il->lpVtbl->GetIconSize(il, &cx, &cy);
        if (best) best->lpVtbl->Release(best);
        best = il;
        if (cx >= icon_px) break;
    }
    return best;
}

static int ext_icon(Buf *icons, ImgList *il, const wchar_t *probe, DWORD attr, int size, uint32_t *idx) {
    SHFILEINFOW sfi;
    memset(&sfi, 0, sizeof sfi);
    if (!api.SHGetFileInfoW(probe, attr, &sfi, sizeof sfi, SHGFI_USEFILEATTRIBUTES | SHGFI_SYSICONINDEX))
        return 0;
    HICON hi = NULL;
    if (FAILED(il->lpVtbl->GetIcon(il, sfi.iIcon, 0x1 , &hi)) || !hi) return 0;
    int ok = push_hicon(icons, hi, size, idx);
    DestroyIcon(hi);
    return ok;
}

static void enum_shell_folder(const GUID *folder_id, const wchar_t *prefix, int apply_skip,
                              Buf *apps, Buf *pool, Buf *icons, int icon_px, uint32_t *n_apps) {
    IShellItem *folder = NULL;
    IEnumShellItems *en = NULL;
    size_t plen = wcslen(prefix);
    if (SUCCEEDED(api.SHGetKnownFolderItem(folder_id, 0, NULL, &kIID_IShellItem, (void **)&folder)) &&
        SUCCEEDED(IShellItem_BindToHandler(folder, NULL, &kBHID_EnumItems, &kIID_IEnumShellItems, (void **)&en))) {
        IShellItem *it = NULL;
        while (IEnumShellItems_Next(en, 1, &it, NULL) == S_OK) {
            LPWSTR name = NULL, parse = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_NORMALDISPLAY, &name)) &&
                SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_PARENTRELATIVEPARSING, &parse)) &&
                name[0] && parse[0] && (!apply_skip || !skip_app(name, parse))) {
                AppRec r;
                r.icon = NO_ICON;
                int str_ok = str_push(pool, name, &r.name_off, &r.name_len);

                size_t l = wcslen(parse);
                wchar_t *full = str_ok ? (wchar_t *)malloc((plen + l + 1) * sizeof(wchar_t)) : NULL;
                if (str_ok) {
                    if (full) {
                        memcpy(full, prefix, plen * sizeof(wchar_t));
                        memcpy(full + plen, parse, (l + 1) * sizeof(wchar_t));
                        str_ok = str_push(pool, full, &r.launch_off, &r.launch_len);
                        free(full);
                    } else {
                        str_ok = str_push(pool, parse, &r.launch_off, &r.launch_len);
                    }
                }

                if (str_ok) {
                    IShellItemImageFactory *fac = NULL;
                    if (SUCCEEDED(IShellItem_QueryInterface(it, &kIID_IShellItemImageFactory, (void **)&fac))) {
                        SIZE sz = {icon_px, icon_px};
                        HBITMAP hbm = NULL;
                        if (SUCCEEDED(IShellItemImageFactory_GetImage(fac, sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hbm)) && hbm) {
                            int w = 0, h = 0;
                            uint32_t *px = bitmap_pixels(hbm, &w, &h);
                            if (px) {
                                fix_alpha(px, (size_t)w * h, NULL, 0);
                                if (!push_icon_pixels(icons, px, w, h, icon_px, &r.icon)) r.icon = NO_ICON;
                                free(px);
                            }
                            DeleteObject(hbm);
                        }
                        IShellItemImageFactory_Release(fac);
                    }
                    if (buf_push(apps, &r, sizeof r)) (*n_apps)++;
                }
            }
            if (name) api.CoTaskMemFree(name);
            if (parse) api.CoTaskMemFree(parse);
            IShellItem_Release(it);
            it = NULL;
        }
    }
    if (en) IEnumShellItems_Release(en);
    if (folder) IShellItem_Release(folder);
}

int32_t sh_build_apps_cache(const uint16_t *out_path_u, int32_t icon_px, const uint16_t *exts_u) {
    const wchar_t *out_path = (const wchar_t *)out_path_u;
    const wchar_t *exts = (const wchar_t *)exts_u;
    if (icon_px < 8 || icon_px > 256) icon_px = 32;
    if (!load_api() || !api.SHGetKnownFolderItem) return 0;
    if (FAILED(api.CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 0;

    Buf apps = {0}, extrecs = {0}, pool = {0}, icons = {0};
    uint32_t n_apps = 0, n_exts = 0;

    enum_shell_folder(&kFOLDERID_AppsFolder, L"shell:AppsFolder\\", 1, &apps, &pool, &icons, icon_px, &n_apps);

    ImgList *il = (api.SHGetFileInfoW && api.SHGetImageList) ? pick_image_list(icon_px) : NULL;
    if (il) {
        ExtRec e;
        if (ext_icon(&icons, il, L"folder", FILE_ATTRIBUTE_DIRECTORY, icon_px, &e.icon)) {
            if (str_push(&pool, L"/", &e.ext_off, &e.ext_len) && buf_push(&extrecs, &e, sizeof e)) n_exts++;
        }
        if (ext_icon(&icons, il, L"file", FILE_ATTRIBUTE_NORMAL, icon_px, &e.icon)) {
            if (str_push(&pool, L"", &e.ext_off, &e.ext_len) && buf_push(&extrecs, &e, sizeof e)) n_exts++;
        }
        const wchar_t *p = exts ? exts : L"";
        while (*p) {
            const wchar_t *st = p;
            while (*p && *p != L'|') p++;
            size_t n = (size_t)(p - st);
            if (*p) p++;
            if (n == 0 || n > 15) continue;
            wchar_t probe[24] = L"x.";
            memcpy(probe + 2, st, n * 2);
            probe[2 + n] = 0;
            if (ext_icon(&icons, il, probe, FILE_ATTRIBUTE_NORMAL, icon_px, &e.icon)) {
                if (str_push(&pool, probe + 2, &e.ext_off, &e.ext_len) && buf_push(&extrecs, &e, sizeof e)) n_exts++;
            }
        }
        il->lpVtbl->Release(il);
    }

    int pad_ok = 1;
    while (pool.len % 4) {
        if (!buf_push(&pool, "\0", 1)) { pad_ok = 0; break; }
    }

    uint32_t hdr[8];
    uint32_t hdr_size = sizeof hdr;
    uint32_t strings_off = hdr_size + (uint32_t)apps.len + (uint32_t)extrecs.len;
    uint32_t icons_off = strings_off + (uint32_t)pool.len;
    hdr[0] = CACHE_MAGIC;
    hdr[1] = CACHE_VERSION;
    hdr[2] = (uint32_t)icon_px;
    hdr[3] = n_apps;
    hdr[4] = n_exts;
    hdr[5] = strings_off;
    hdr[6] = icons_off;
    hdr[7] = (uint32_t)(icons.len / ((size_t)icon_px * icon_px * 4));

    int ok = 0;
    if (pad_ok && n_apps > 0) {
        HANDLE f = CreateFileW(out_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD wr;
            ok = WriteFile(f, hdr, hdr_size, &wr, NULL) &&
                 (!apps.len || WriteFile(f, apps.p, (DWORD)apps.len, &wr, NULL)) &&
                 (!extrecs.len || WriteFile(f, extrecs.p, (DWORD)extrecs.len, &wr, NULL)) &&
                 (!pool.len || WriteFile(f, pool.p, (DWORD)pool.len, &wr, NULL)) &&
                 (!icons.len || WriteFile(f, icons.p, (DWORD)icons.len, &wr, NULL));
            CloseHandle(f);
            if (!ok) DeleteFileW(out_path);
        }
    }
    free(apps.p);
    free(extrecs.p);
    free(pool.p);
    free(icons.p);
    api.CoUninitialize();
    return ok;
}

int32_t sh_open(const uint16_t *target, const uint16_t *verb) {
    if (!load_api() || !api.ShellExecuteExW) return 0;
    HRESULT co = api.CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW sei;
    memset(&sei, 0, sizeof sei);
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_NOASYNC;
    sei.lpVerb = (verb && verb[0]) ? (LPCWSTR)verb : NULL;
    sei.lpFile = (LPCWSTR)target;
    sei.nShow = SW_SHOWNORMAL;
    BOOL ok = api.ShellExecuteExW(&sei);
    if (SUCCEEDED(co)) api.CoUninitialize();
    return ok ? 1 : 0;
}

int32_t sh_run(const uint16_t *cmdline_u, const uint16_t *verb_u) {
    if (!load_api() || !api.ShellExecuteExW) return 0;
    const wchar_t *raw = (const wchar_t *)cmdline_u;
    int hidden = 0;
    while (*raw == L' ' || *raw == L'\t') raw++;
    if (*raw == L'@') {
        hidden = 1;
        raw++;
        while (*raw == L' ' || *raw == L'\t') raw++;
    }
    if (*raw == L'>') {
        raw++;
        while (*raw == L' ' || *raw == L'\t') raw++;
        if (!*raw) return 0;
        wchar_t params[2064];
        size_t rl = wcslen(raw);
        if (rl > 2040) rl = 2040;
        const wchar_t *flag = hidden ? L"/c \"" : L"/k \"";
        memcpy(params, flag, 4 * sizeof(wchar_t));
        memcpy(params + 4, raw, rl * sizeof(wchar_t));
        params[4 + rl] = L'"';
        params[5 + rl] = 0;
        WBuf cmd_path = {0};
        const wchar_t *cmd_exe = sys_tool_path(L"cmd.exe", &cmd_path) ? (const wchar_t *)cmd_path.data : L"cmd.exe";
        HRESULT co = api.CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHELLEXECUTEINFOW sei;
        memset(&sei, 0, sizeof sei);
        sei.cbSize = sizeof sei;
        sei.fMask = SEE_MASK_NOASYNC;
        sei.lpVerb = (verb_u && verb_u[0]) ? (LPCWSTR)verb_u : NULL;
        sei.lpFile = cmd_exe;
        sei.lpParameters = params;
        sei.nShow = hidden ? SW_HIDE : SW_SHOWNORMAL;
        BOOL ok = api.ShellExecuteExW(&sei);
        if (SUCCEEDED(co)) api.CoUninitialize();
        wb_free(&cmd_path);
        return ok ? 1 : 0;
    }
    wchar_t expanded[2048];
    DWORD n = ExpandEnvironmentStringsW(raw, expanded, 2048);
    const wchar_t *s = (n > 0 && n < 2048) ? expanded : raw;
    while (*s == L' ' || *s == L'\t') s++;
    if (!*s) return 0;

    wchar_t file[2048];
    const wchar_t *params = NULL;
    DWORD attr = GetFileAttributesW(s);
    if (s[0] == L'"') {
        const wchar_t *q = wcschr(s + 1, L'"');
        if (q) {
            size_t len = (size_t)(q - (s + 1));
            if (len >= 2048) len = 2047;
            memcpy(file, s + 1, len * 2);
            file[len] = 0;
            params = q + 1;
            while (*params == L' ' || *params == L'\t') params++;
            if (!*params) params = NULL;
        } else {
            wcsncpy(file, s + 1, 2047);
            file[2047] = 0;
        }
    } else if (attr != INVALID_FILE_ATTRIBUTES) {
        wcsncpy(file, s, 2047);
        file[2047] = 0;
    } else {
        const wchar_t *found_sp = NULL;
        const wchar_t *p = s;
        while (*p) {
            while (*p && *p != L' ' && *p != L'\t') p++;
            if (!*p) break;
            size_t cl = (size_t)(p - s);
            if (cl > 0 && cl < 2048) {
                memcpy(file, s, cl * 2);
                file[cl] = 0;
                DWORD ca = GetFileAttributesW(file);
                if (ca != INVALID_FILE_ATTRIBUTES && (ca & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                    found_sp = p;
                }
            }
            while (*p == L' ' || *p == L'\t') p++;
        }
        const wchar_t *sp = found_sp;
        if (!sp) {
            sp = s;
            while (*sp && *sp != L' ' && *sp != L'\t') sp++;
        }
        size_t len = (size_t)(sp - s);
        if (len >= 2048) len = 2047;
        memcpy(file, s, len * 2);
        file[len] = 0;
        while (*sp == L' ' || *sp == L'\t') sp++;
        if (*sp) params = sp;
    }

    HRESULT co = api.CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW sei;
    memset(&sei, 0, sizeof sei);
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_NOASYNC;
    sei.lpVerb = (verb_u && verb_u[0]) ? (LPCWSTR)verb_u : NULL;
    sei.lpFile = file;
    sei.lpParameters = params;
    sei.nShow = hidden ? SW_HIDE : SW_SHOWNORMAL;
    BOOL ok = api.ShellExecuteExW(&sei);
    if (SUCCEEDED(co)) api.CoUninitialize();
    return ok ? 1 : 0;
}

int32_t sh_run_elevated_wait(const uint16_t *exe_u, const uint16_t *params_u) {
    if (!exe_u || !exe_u[0] || !load_api() || !api.ShellExecuteExW) return 0;
    HRESULT co = api.CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW sei;
    memset(&sei, 0, sizeof sei);
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_NOASYNC | SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = (LPCWSTR)exe_u;
    sei.lpParameters = (params_u && params_u[0]) ? (LPCWSTR)params_u : NULL;
    sei.nShow = SW_HIDE;
    int32_t ok = 0;
    if (api.ShellExecuteExW(&sei)) {
        if (sei.hProcess) {
            WaitForSingleObject(sei.hProcess, INFINITE);
            DWORD code = 1;
            if (GetExitCodeProcess(sei.hProcess, &code) && code == 0) ok = 1;
            CloseHandle(sei.hProcess);
        } else {
            ok = 1;
        }
    }
    if (SUCCEEDED(co)) api.CoUninitialize();
    return ok;
}

int32_t sh_reveal(const uint16_t *target_u) {
    if (!load_api() || !api.ShellExecuteExW) return 0;
    const wchar_t *raw = (const wchar_t *)target_u;
    while (*raw == L' ' || *raw == L'\t') raw++;
    if (*raw == L'@') {
        raw++;
        while (*raw == L' ' || *raw == L'\t') raw++;
    }
    if (*raw == L'>') {
        raw++;
        while (*raw == L' ' || *raw == L'\t') raw++;
    }
    if (!*raw) return 0;

    wchar_t expanded[2048];
    const wchar_t *s = raw;
    if (GetFileAttributesW(raw) == INVALID_FILE_ATTRIBUTES) {
        DWORD n = ExpandEnvironmentStringsW(raw, expanded, 2048);
        if (n > 0 && n < 2048) s = expanded;
        while (*s == L' ' || *s == L'\t') s++;
        if (!*s) return 0;
    }

    HRESULT co = api.CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    wchar_t path[2048];
    path[0] = 0;

    if (starts_with_i(s, L"shell:AppsFolder\\")) {
        if (api.SHCreateItemFromParsingName) {
            IShellItem2 *si2 = NULL;
            if (SUCCEEDED(api.SHCreateItemFromParsingName(s, NULL, &kIID_IShellItem2, (void **)&si2)) && si2) {
                LPWSTR p = NULL;
                if (SUCCEEDED(IShellItem2_GetString(si2, &kPKEY_Link_TargetParsingPath, &p)) && p && p[0]) {
                    wcsncpy(path, p, 2047);
                    path[2047] = 0;
                    api.CoTaskMemFree(p);
                } else {
                    if (p) api.CoTaskMemFree(p);
                    p = NULL;
                    if (SUCCEEDED(IShellItem2_GetString(si2, &kPKEY_AppUserModel_PackageInstallPath, &p)) && p && p[0]) {
                        wcsncpy(path, p, 2047);
                        path[2047] = 0;
                    }
                    if (p) api.CoTaskMemFree(p);
                }
                IShellItem2_Release(si2);
            }
        }
        if (!path[0]) {
            const wchar_t *after = s + 17;
            if (GetFileAttributesW(after) != INVALID_FILE_ATTRIBUTES) {
                wcsncpy(path, after, 2047);
                path[2047] = 0;
            }
        }
    } else if (GetFileAttributesW(s) != INVALID_FILE_ATTRIBUTES) {
        wcsncpy(path, s, 2047);
        path[2047] = 0;
    } else {
        wchar_t tok[2048];
        if (s[0] == L'"') {
            const wchar_t *q = wcschr(s + 1, L'"');
            size_t len = q ? (size_t)(q - (s + 1)) : wcslen(s + 1);
            if (len >= 2048) len = 2047;
            memcpy(tok, s + 1, len * 2);
            tok[len] = 0;
        } else {
            const wchar_t *found_sp = NULL;
            const wchar_t *p = s;
            while (*p) {
                while (*p && *p != L' ' && *p != L'\t') p++;
                if (!*p) break;
                size_t cl = (size_t)(p - s);
                if (cl > 0 && cl < 2048) {
                    memcpy(tok, s, cl * 2);
                    tok[cl] = 0;
                    DWORD ca = GetFileAttributesW(tok);
                    if (ca != INVALID_FILE_ATTRIBUTES && (ca & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                        found_sp = p;
                    }
                }
                while (*p == L' ' || *p == L'\t') p++;
            }
            const wchar_t *sp = found_sp;
            if (!sp) {
                sp = s;
                while (*sp && *sp != L' ' && *sp != L'\t') sp++;
            }
            size_t len = (size_t)(sp - s);
            if (len >= 2048) len = 2047;
            memcpy(tok, s, len * 2);
            tok[len] = 0;
        }
        if (GetFileAttributesW(tok) != INVALID_FILE_ATTRIBUTES) {
            wcsncpy(path, tok, 2047);
            path[2047] = 0;
        } else if (SearchPathW(NULL, tok, L".exe", 2048, path, NULL) == 0) {
            path[0] = 0;
        }
    }

    BOOL ok = FALSE;
    if (path[0] && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
        wchar_t params[2100];
        size_t plen = wcslen(path);
        if (plen < 2040) {
            memcpy(params, L"/select,\"", 9 * 2);
            memcpy(params + 9, path, plen * 2);
            params[9 + plen] = L'"';
            params[10 + plen] = 0;
            wchar_t win_dir[MAX_PATH * 2];
            WBuf exp_path = {0};
            const wchar_t *exp_exe = L"explorer.exe";
            UINT wn = GetWindowsDirectoryW(win_dir, (UINT)(sizeof(win_dir) / sizeof(win_dir[0])));
            if (wn > 0 && wn < sizeof(win_dir) / sizeof(win_dir[0])) {
                while (wn > 0 && win_dir[wn - 1] == L'\\') wn--;
                if (wb_push_slice(&exp_path, (const uint16_t *)win_dir, wn) &&
                    wb_push_wstr(&exp_path, L"\\explorer.exe")) {
                    exp_exe = (const wchar_t *)exp_path.data;
                }
            }
            SHELLEXECUTEINFOW sei;
            memset(&sei, 0, sizeof sei);
            sei.cbSize = sizeof sei;
            sei.fMask = SEE_MASK_NOASYNC;
            sei.lpFile = exp_exe;
            sei.lpParameters = params;
            sei.nShow = SW_SHOWNORMAL;
            ok = api.ShellExecuteExW(&sei);
            wb_free(&exp_path);
        }
    }
    if (SUCCEEDED(co)) api.CoUninitialize();
    return ok ? 1 : 0;
}

int32_t sh_pick_path(int32_t pick_folder, const uint16_t *out_path_u) {
    if (!out_path_u || !load_api() || !api.CoCreateInstance) return 0;
    if (FAILED(api.CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 0;
    int32_t ok = 0;
    IFileOpenDialog *dlg = NULL;
    if (SUCCEEDED(api.CoCreateInstance(&kCLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                       &kIID_IFileOpenDialog, (void **)&dlg)) && dlg) {
        DWORD opts = 0;
        if (SUCCEEDED(IFileOpenDialog_GetOptions(dlg, &opts))) {
            if (pick_folder) {
                opts |= FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
            } else {
                opts |= FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_NODEREFERENCELINKS;
            }
            IFileOpenDialog_SetOptions(dlg, opts);
        }
        IFileOpenDialog_SetTitle(dlg, pick_folder ? L"Select Folder" : L"Select File");
        if (SUCCEEDED(IFileOpenDialog_Show(dlg, NULL))) {
            IShellItem *item = NULL;
            if (SUCCEEDED(IFileOpenDialog_GetResult(dlg, &item)) && item) {
                LPWSTR path = NULL;
                if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path)) && path && path[0]) {
                    HANDLE f = CreateFileW((const wchar_t *)out_path_u, GENERIC_WRITE, 0, NULL,
                                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (f != INVALID_HANDLE_VALUE) {
                        DWORD wr = 0;
                        DWORD bytes = (DWORD)(wcslen(path) * sizeof(wchar_t));
                        if (WriteFile(f, path, bytes, &wr, NULL) && wr == bytes) ok = 1;
                        CloseHandle(f);
                    }
                    api.CoTaskMemFree(path);
                }
                IShellItem_Release(item);
            }
        }
        IFileOpenDialog_Release(dlg);
    }
    api.CoUninitialize();
    return ok;
}

typedef struct Tbl2 Tbl2;
typedef struct {
    HRESULT(STDMETHODCALLTYPE *QueryInterface)(Tbl2 *, REFIID, void **);
    ULONG(STDMETHODCALLTYPE *AddRef)(Tbl2 *);
    ULONG(STDMETHODCALLTYPE *Release)(Tbl2 *);
    HRESULT(STDMETHODCALLTYPE *HrInit)(Tbl2 *);
    HRESULT(STDMETHODCALLTYPE *AddTab)(Tbl2 *, HWND);
    HRESULT(STDMETHODCALLTYPE *DeleteTab)(Tbl2 *, HWND);
    HRESULT(STDMETHODCALLTYPE *ActivateTab)(Tbl2 *, HWND);
    HRESULT(STDMETHODCALLTYPE *SetActiveAlt)(Tbl2 *, HWND);
    HRESULT(STDMETHODCALLTYPE *MarkFullscreenWindow)(Tbl2 *, HWND, BOOL);
} Tbl2Vtbl;
struct Tbl2 { const Tbl2Vtbl *lpVtbl; };

int32_t sh_mark_fullscreen(uint64_t hwnd_val, int32_t is_fs) {
    static const CLSID kCLSID_TaskbarList = {
        0x56fdf344, 0xfd6d, 0x11d0, {0x95, 0x8a, 0x00, 0x60, 0x97, 0xc9, 0xa0, 0x90}
    };
    static const IID kIID_ITaskbarList2 = {
        0x602d4995, 0xb13a, 0x429b, {0xa6, 0x6e, 0x19, 0x35, 0xe4, 0x4f, 0x43, 0x17}
    };
    if (!hwnd_val) return 0;
    HMODULE ole = LoadLibraryW(L"ole32.dll");
    if (!ole) return 0;
    PFN_CoInitializeEx pInit = (PFN_CoInitializeEx)(void *)GetProcAddress(ole, "CoInitializeEx");
    PFN_CoCreateInstance pCreate = (PFN_CoCreateInstance)(void *)GetProcAddress(ole, "CoCreateInstance");
    PFN_CoUninitialize pUninit = (PFN_CoUninitialize)(void *)GetProcAddress(ole, "CoUninitialize");
    if (!pInit || !pCreate || !pUninit) return 0;
    if (FAILED(pInit(NULL, COINIT_APARTMENTTHREADED))) return 0;
    int32_t ok = 0;
    Tbl2 *tbl = NULL;
    if (SUCCEEDED(pCreate(&kCLSID_TaskbarList, NULL, CLSCTX_INPROC_SERVER, &kIID_ITaskbarList2, (void **)&tbl)) && tbl) {
        if (SUCCEEDED(tbl->lpVtbl->HrInit(tbl))) {
            ok = SUCCEEDED(tbl->lpVtbl->MarkFullscreenWindow(tbl, (HWND)(uintptr_t)hwnd_val, is_fs ? TRUE : FALSE)) ? 1 : 0;
        }
        tbl->lpVtbl->Release(tbl);
    }
    pUninit();
    return ok;
}

typedef HRESULT(WINAPI *PFN_InitXamlDiagEx)(PCWSTR, DWORD, PCWSTR, PCWSTR, CLSID, PCWSTR);

int32_t sh_taskbar_start_btn(const uint16_t *dll_path_u, int32_t hide) {
    static const CLSID kCLSID_LyarisTb = {
        0x7a3d8c21, 0x4b6e, 0x4e9f, {0x9a, 0x12, 0x5c, 0x8d, 0x3e, 0x1f, 0x2a, 0x4b}
    };
    const wchar_t *dll_path = (const wchar_t *)dll_path_u;
    if (!dll_path || GetFileAttributesW(dll_path) == INVALID_FILE_ATTRIBUTES) return 0;

    DWORD pid = 0;
    for (int attempt = 0; attempt < 20; attempt++) {
        HWND tray = FindWindowW(L"Shell_TrayWnd", NULL);
        if (tray) {
            GetWindowThreadProcessId(tray, &pid);
            if (pid) break;
        }
        Sleep(200);
    }
    if (!pid) return 0;

    HMODULE xaml = LoadLibraryW(L"Windows.UI.Xaml.dll");
    if (!xaml) return 0;
    PFN_InitXamlDiagEx fn = (PFN_InitXamlDiagEx)(void *)GetProcAddress(xaml, "InitializeXamlDiagnosticsEx");
    if (!fn) {
        FreeLibrary(xaml);
        return 0;
    }

    const wchar_t *init_data = hide ? L"hide" : L"show";
    HRESULT hr = E_FAIL;
    for (int n = 1; n <= 16; n++) {
        wchar_t conn[32];
        static const wchar_t pfx[] = L"VisualDiagConnection";
        memcpy(conn, pfx, sizeof(pfx) - 2);
        int pos = (int)(sizeof(pfx) / sizeof(wchar_t) - 1);
        if (n >= 10) conn[pos++] = (wchar_t)(L'0' + (n / 10));
        conn[pos++] = (wchar_t)(L'0' + (n % 10));
        conn[pos] = 0;

        hr = fn(conn, pid, L"", dll_path, kCLSID_LyarisTb, init_data);
        if (SUCCEEDED(hr) || hr == E_ABORT) { hr = S_OK; break; }
        if (hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
            Sleep(300);
        }
    }
    FreeLibrary(xaml);
    return SUCCEEDED(hr) ? 1 : 0;
}

int helper_taskbar(int argc, wchar_t **argv) {
    int32_t hide = !(argc > 1 && _wcsicmp(argv[1], L"show") == 0);
    WBuf dir = {0};
    if (!local_dir(&dir)) { wb_free(&dir); return 1; }

    uint32_t h = 2166136261u;
    for (size_t i = 0; i < kTaskbarDllRleLen; i++) {
        h ^= kTaskbarDllRle[i];
        h *= 16777619u;
    }
    static const wchar_t kHex[] = L"0123456789abcdef";
    wchar_t fname[32];
    memcpy(fname, L"lyaris_tb_", 10 * sizeof(wchar_t));
    for (int i = 0; i < 8; i++) fname[10 + i] = kHex[(h >> (28 - i * 4)) & 0xFu];
    memcpy(fname + 18, L".dll", 5 * sizeof(wchar_t));

    WBuf pat = {0};
    if (wb_push_slice(&pat, dir.data, dir.len) && wb_push_wstr(&pat, L"\\lyaris_tb*.dll")) {
        WIN32_FIND_DATAW fd;
        HANDLE fh = FindFirstFileW((const wchar_t *)pat.data, &fd);
        if (fh != INVALID_HANDLE_VALUE) {
            do {
                if (_wcsicmp(fd.cFileName, fname) != 0) {
                    WBuf old = {0};
                    if (wb_push_slice(&old, dir.data, dir.len) && wb_push_char(&old, L'\\') && wb_push_wstr(&old, fd.cFileName)) {
                        DeleteFileW((const wchar_t *)old.data);
                    }
                    wb_free(&old);
                }
            } while (FindNextFileW(fh, &fd));
            FindClose(fh);
        }
    }
    wb_free(&pat);

    WBuf dll = {0};
    if (!wb_push_slice(&dll, dir.data, dir.len) || !wb_push_char(&dll, L'\\') || !wb_push_wstr(&dll, fname)) {
        wb_free(&dll);
        wb_free(&dir);
        return 1;
    }
    wb_free(&dir);

    ByteBuf decoded = {0};
    if (!bb_reserve(&decoded, kTaskbarDllLen)) { wb_free(&dll); return 1; }
    for (size_t i = 0; i < kTaskbarDllRleLen; i++) {
        uint8_t b = kTaskbarDllRle[i];
        if (b == 0 && i + 1 < kTaskbarDllRleLen) {
            uint8_t cnt = kTaskbarDllRle[++i];
            for (uint8_t k = 0; k < cnt; k++) bb_push_byte(&decoded, 0);
        } else {
            bb_push_byte(&decoded, b);
        }
    }
    if (decoded.len != kTaskbarDllLen) {
        bb_free(&decoded);
        wb_free(&dll);
        return 1;
    }
    ByteBuf cur = {0};
    bool same = read_file_all((const wchar_t *)dll.data, &cur) &&
                cur.len == decoded.len &&
                memcmp(cur.data, decoded.data, decoded.len) == 0;
    bb_free(&cur);
    if (!same) {
        if (!write_file_atomic((const wchar_t *)dll.data, decoded.data, decoded.len)) {
            ByteBuf cur2 = {0};
            same = read_file_all((const wchar_t *)dll.data, &cur2) &&
                   cur2.len == decoded.len &&
                   memcmp(cur2.data, decoded.data, decoded.len) == 0;
            bb_free(&cur2);
            if (!same) {
                bb_free(&decoded);
                wb_free(&dll);
                return 1;
            }
        }
    }
    bb_free(&decoded);
    int32_t ok = sh_taskbar_start_btn(dll.data, hide);
    wb_free(&dll);
    return ok ? 0 : 1;
}
