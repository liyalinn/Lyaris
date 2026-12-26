#include "lyaris.h"
#include <dwmapi.h>
#include <stdlib.h>
#include <string.h>

#define TIMER_CARET     1u
#define STRIP_ROWS      1
#define MAX_TEXT        512
#define SEARCH_HIST_MAX 32

#define GLYPH_SETTINGS  0xE713u
#define GLYPH_PALETTE   0xE790u
#define GLYPH_KEYBOARD  0xE765u
#define GLYPH_HIDE      0xED1Au
#define GLYPH_SHIELD    0xE83Du
#define GLYPH_LAYOUT    0xE8A1u
#define GLYPH_FONT      0xE8D2u
#define GLYPH_TASKBAR   0xE7F4u
#define GLYPH_POWER     0xE7E8u
#define GLYPH_MEM       0xE950u
#define GLYPH_EXIT      0xE8BBu

#define LY_DWMWA_TRANSITIONS_FORCEDISABLED 3u
#define LY_DWMWA_USE_IMMERSIVE_DARK_MODE   20u
#define LY_DWMWA_WINDOW_CORNER_PREFERENCE  33u
#define LY_DWMWA_SYSTEMBACKDROP_TYPE       38u
#define LY_DWMWCP_ROUND                    2
#define LY_DWMSBT_NONE                     1
#define LY_DWMSBT_MAINWINDOW               2
#define LY_DWMSBT_TRANSIENTWINDOW          3
#define LY_DPI_CTX_PM_V2                   ((HANDLE)(intptr_t)-4)
#define LY_GCS_COMPSTR                     0x0008u
#define LY_GCS_RESULTSTR                   0x0800u
#define LY_CFS_POINT                       0x0002u
#define LY_CFS_EXCLUDE                     0x0080u
#define LY_NI_COMPOSITIONSTR               0x0015u
#define LY_CPS_CANCEL                      0x0004u
#define MAX_IME_COMP                       128

typedef struct {
    float s;
    int32_t w;
    int32_t input_h;
    int32_t row_h;
    int32_t pad_top;
    int32_t pad_bottom;
    int32_t side;
    int32_t icon;
    int32_t text_x;
    size_t max_rows;
} Metrics;

static inline int32_t m_round(float v) {
    return (int32_t)(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

static inline int32_t m_px(const Metrics *m, float v) {
    return m_round(v * m->s);
}

static Metrics metrics_new(RECT wa, uint32_t dpi, uint16_t width_pct, uint16_t height_pct) {
    int32_t ww = wa.right - wa.left;
    int32_t wh = wa.bottom - wa.top;
    if (ww < 640) ww = 1920;
    if (wh < 480) wh = 1032;
    if (dpi < 96) dpi = 96;
    float s = (float)dpi / 96.0f;
    Metrics m;
    m.s = s;
    m.w = m_round((float)ww * ((float)width_pct / 100.0f));
    int32_t min_w = m_round(260.0f * s);
    if (m.w < min_w) m.w = min_w;
    if (m.w > ww) m.w = ww;
    m.input_h = m_round(58.0f * s);
    m.row_h = m_round(40.0f * s);
    m.pad_top = m_round(6.0f * s);
    m.pad_bottom = m_round(8.0f * s);
    m.side = m_round(8.0f * s);
    m.icon = m_round(28.0f * s);
    m.text_x = m_round(52.0f * s);
    int32_t target_h = m_round((float)wh * ((float)height_pct / 100.0f));
    int32_t avail_h = target_h - m.input_h - m.pad_top - m.pad_bottom;
    int32_t rows = m.row_h > 0 ? avail_h / m.row_h : 1;
    if (rows < 1) rows = 1;
    if (rows > 64) rows = 64;
    m.max_rows = (size_t)rows;
    return m;
}

typedef struct {
    uint32_t bg;
    uint32_t border;
    uint32_t text;
    uint32_t sep;
    uint32_t placeholder;
    uint32_t glyph;
    uint32_t glyph_bg;
    uint32_t accent;
    uint32_t on_accent;
    uint32_t text_sel;
} Colors;

typedef struct {
    uint32_t accent_state;
    uint32_t accent_flags;
    uint32_t gradient_color;
    uint32_t animation_id;
} AccentPolicy;

typedef struct {
    uint32_t attrib;
    AccentPolicy *pv_data;
    size_t cb_data;
} WindowCompositionAttribData;

typedef BOOL(WINAPI *PFN_Swca)(HWND, WindowCompositionAttribData *);
typedef BOOL(WINAPI *PFN_SetDpiCtx)(HANDLE);
typedef UINT(WINAPI *PFN_GetDpiForWin)(HWND);
typedef HRESULT(WINAPI *PFN_GetDpiForMon)(HMONITOR, int, UINT *, UINT *);
typedef BOOLEAN(WINAPI *PFN_SetSuspendState)(BOOLEAN, BOOLEAN, BOOLEAN);

typedef struct {
    DWORD dwStyle;
    POINT ptCurrentPos;
    RECT rcArea;
} LyCompForm;

typedef struct {
    DWORD dwIndex;
    DWORD dwStyle;
    POINT ptCurrentPos;
    RECT rcArea;
} LyCandForm;

typedef HANDLE(WINAPI *PFN_ImmGetCtx)(HWND);
typedef BOOL(WINAPI *PFN_ImmRelCtx)(HWND, HANDLE);
typedef LONG(WINAPI *PFN_ImmGetCompStrW)(HANDLE, DWORD, LPVOID, DWORD);
typedef BOOL(WINAPI *PFN_ImmSetCompWin)(HANDLE, LyCompForm *);
typedef BOOL(WINAPI *PFN_ImmSetCandWin)(HANDLE, LyCandForm *);
typedef BOOL(WINAPI *PFN_ImmNotifyIme)(HANDLE, DWORD, DWORD, DWORD);

static struct {
    bool tried;
    PFN_ImmGetCtx get_ctx;
    PFN_ImmRelCtx rel_ctx;
    PFN_ImmGetCompStrW get_comp;
    PFN_ImmSetCompWin set_comp_win;
    PFN_ImmSetCandWin set_cand_win;
    PFN_ImmNotifyIme notify;
} g_ime;

static bool ime_load(void) {
    if (!g_ime.tried) {
        g_ime.tried = true;
        HMODULE m = LoadLibraryW(L"imm32.dll");
        if (m) {
            g_ime.get_ctx = (PFN_ImmGetCtx)(void *)GetProcAddress(m, "ImmGetContext");
            g_ime.rel_ctx = (PFN_ImmRelCtx)(void *)GetProcAddress(m, "ImmReleaseContext");
            g_ime.get_comp = (PFN_ImmGetCompStrW)(void *)GetProcAddress(m, "ImmGetCompositionStringW");
            g_ime.set_comp_win = (PFN_ImmSetCompWin)(void *)GetProcAddress(m, "ImmSetCompositionWindow");
            g_ime.set_cand_win = (PFN_ImmSetCandWin)(void *)GetProcAddress(m, "ImmSetCandidateWindow");
            g_ime.notify = (PFN_ImmNotifyIme)(void *)GetProcAddress(m, "ImmNotifyIME");
        }
    }
    return g_ime.get_ctx && g_ime.rel_ctx && g_ime.get_comp;
}

static bool set_acrylic_glass(HWND hwnd, bool enable, uint32_t abgr_tint) {
    static PFN_Swca swca = NULL;
    static bool resolved = false;
    if (!resolved) {
        resolved = true;
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) swca = (PFN_Swca)(void *)GetProcAddress(u32, "SetWindowCompositionAttribute");
    }
    if (!swca) return false;
    AccentPolicy policy = { enable ? 4u : 0u, enable ? 2u : 0u, abgr_tint, 0u };
    WindowCompositionAttribData data = { 19u, &policy, sizeof(policy) };
    return swca(hwnd, &data) != 0;
}

static uint32_t get_window_dpi(HWND hwnd) {
    static PFN_GetDpiForWin fn = NULL;
    static bool resolved = false;
    if (!resolved) {
        resolved = true;
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) fn = (PFN_GetDpiForWin)(void *)GetProcAddress(u32, "GetDpiForWindow");
    }
    if (fn) {
        UINT d = fn(hwnd);
        if (d >= 96) return (uint32_t)d;
    }
    return 96u;
}

static uint32_t get_monitor_dpi(HMONITOR mon, HWND fallback_hwnd) {
    static PFN_GetDpiForMon fn = NULL;
    static bool resolved = false;
    if (!resolved) {
        resolved = true;
        HMODULE sc = LoadLibraryW(L"shcore.dll");
        if (sc) fn = (PFN_GetDpiForMon)(void *)GetProcAddress(sc, "GetDpiForMonitor");
    }
    if (fn && mon) {
        UINT dx = 0, dy = 0;
        if (SUCCEEDED(fn(mon, 0, &dx, &dy)) && dx >= 96) return (uint32_t)dx;
    }
    return get_window_dpi(fallback_hwnd);
}

static bool system_dark(void) {
    uint32_t v = 1;
    return reg_dword(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", &v) && v == 0;
}

static uint32_t accent_color(void) {
    uint32_t v = 0;
    if (reg_dword(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", &v)) {
        return 0xFF000000u | ((v & 0xFFu) << 16) | (v & 0xFF00u) | ((v >> 16) & 0xFFu);
    }
    return 0xFF0A84FFu;
}

static Colors compute_colors(bool dark, BackdropMode mode, bool has_backdrop) {
    uint32_t accent = accent_color();
    float r = (float)((accent >> 16) & 255u);
    float g = (float)((accent >> 8) & 255u);
    float b = (float)(accent & 255u);
    float lum = (0.2126f * r + 0.7152f * g + 0.0722f * b) / 255.0f;

    Colors c;
    c.accent = accent;
    c.on_accent = lum > 0.62f ? 0xFF101010u : 0xFFFFFFFFu;
    c.text_sel = (accent & 0x00FFFFFFu) | 0x66000000u;
    if (dark) {
        if (!has_backdrop || mode == BACKDROP_SOLID) c.bg = 0xF51E1E22u;
        else c.bg = 0x01101014u;
        c.border = 0x30FFFFFFu;
        c.text = 0xFFF8F8FAu;
        c.sep = 0x26FFFFFFu;
        c.placeholder = 0x70EBEBF5u;
        c.glyph = 0xD8EBEBF5u;
        c.glyph_bg = 0x26FFFFFFu;
    } else {
        if (!has_backdrop || mode == BACKDROP_SOLID) c.bg = 0xF7F6F6F8u;
        else c.bg = 0x01F4F4F6u;
        c.border = 0x24000000u;
        c.text = 0xFF1A1A1Du;
        c.sep = 0x1C000000u;
        c.placeholder = 0x603C3C43u;
        c.glyph = 0xC03C3C43u;
        c.glyph_bg = 0x16000000u;
    }
    return c;
}

typedef struct {
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ old;
    uint32_t *bits;
    int32_t w;
    int32_t h;
} Surface;

static bool surface_init(Surface *s, int32_t w, int32_t h) {
    memset(s, 0, sizeof(*s));
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HBITMAP bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        return false;
    }
    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) { DeleteObject(bmp); return false; }
    HGDIOBJ old = SelectObject(dc, bmp);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, 0x00FFFFFFu);
    s->dc = dc;
    s->bmp = bmp;
    s->old = old;
    s->bits = (uint32_t *)bits;
    s->w = w;
    s->h = h;
    return true;
}

static void surface_free(Surface *s) {
    if (s->dc) {
        SelectObject(s->dc, s->old);
        DeleteObject(s->bmp);
        DeleteDC(s->dc);
    }
    memset(s, 0, sizeof(*s));
}

static inline rs_surface surface_rs(const Surface *s, int32_t h) {
    rs_surface r = { s->bits, s->w, h < s->h ? h : s->h, s->w };
    return r;
}

typedef struct {
    HFONT input;
    HFONT title;
    HFONT glyph;
    HFONT glyph_big;
} Fonts;

static HFONT make_font(HDC mdc, int32_t px, int32_t weight, const char *const *faces, size_t nfaces) {
    for (size_t k = 0; k < nfaces; k++) {
        WBuf wf = {0};
        utf8_to_wbuf(faces[k], strlen(faces[k]), &wf);
        HFONT f = CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                              ANTIALIASED_QUALITY, DEFAULT_PITCH, (const wchar_t *)wf.data);
        if (k + 1 == nfaces || !f) {
            wb_free(&wf);
            return f;
        }
        wchar_t got[64] = {0};
        HGDIOBJ old = SelectObject(mdc, f);
        int n = GetTextFaceW(mdc, 64, got);
        SelectObject(mdc, old);
        bool match = (n > 1 && _wcsicmp(got, (const wchar_t *)wf.data) == 0);
        wb_free(&wf);
        if (match) return f;
        DeleteObject(f);
    }
    return NULL;
}

typedef enum {
    PAGE_SEARCH = 0,
    PAGE_SETTINGS = 1,
    PAGE_COMMANDS = 2,
    PAGE_HIDDEN = 3,
    PAGE_ROOTS = 4
} UiPage;

typedef enum {
    SET_START_LOGIN = 0,
    SET_DISABLE_WIN_START,
    SET_TRIM_MEMORY,
    SET_SHOW_TASKBAR,
    SET_THEME,
    SET_BACKDROP,
    SET_OPACITY,
    SET_WIDTH,
    SET_HEIGHT,
    SET_POS_X,
    SET_POS_Y,
    SET_FONT,
    SET_PLACEHOLDER,
    SET_WEB_SEARCH_URL,
    SET_INDEX_USER,
    SET_MAX_FILES,
    SET_HK_OPEN,
    SET_HK_FAV,
    SET_HK_HIDE,
    SET_HK_EXPLORER,
    SET_HK_WEB,
    SET_HK_ADMIN,
    SET_HK_QUICK,
    SET_HK_NEW,
    SET_HK_DELETE,
    SET_HK_BACK,
    SET_HK_DEFAULT,
    SET_SUB_ROOTS,
    SET_SUB_COMMANDS,
    SET_SUB_HIDDEN,
    SET_EXIT,
    SET_COUNT
} SettingId;

typedef struct {
    uint16_t *label;
    size_t label_len;
    uint16_t *value;
    size_t value_len;
    uint16_t glyph;
    int32_t tag;
    bool accent_val;
} CfgRow;

typedef struct {
    uint16_t *entries[SEARCH_HIST_MAX];
    size_t lens[SEARCH_HIST_MAX];
    size_t count;
    size_t cursor;
} SearchHist;

static void search_hist_free(SearchHist *sh) {
    for (size_t i = 0; i < sh->count; i++) free(sh->entries[i]);
    memset(sh, 0, sizeof(*sh));
}

static void search_hist_push(SearchHist *sh, const uint16_t *s, size_t len) {
    size_t a = 0, b = len;
    while (a < b && (s[a] == L' ' || s[a] == L'\t')) a++;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t')) b--;
    len = b - a;
    if (len == 0) return;
    s += a;
    if (sh->count > 0 && sh->lens[sh->count - 1] == len &&
        memcmp(sh->entries[sh->count - 1], s, len * sizeof(uint16_t)) == 0) {
        sh->cursor = sh->count;
        return;
    }
    if (sh->count == SEARCH_HIST_MAX) {
        free(sh->entries[0]);
        memmove(&sh->entries[0], &sh->entries[1], (SEARCH_HIST_MAX - 1) * sizeof(uint16_t *));
        memmove(&sh->lens[0], &sh->lens[1], (SEARCH_HIST_MAX - 1) * sizeof(size_t));
        sh->count--;
    }
    uint16_t *dup = (uint16_t *)xwcsdup_n(s, len);
    if (!dup) return;
    sh->entries[sh->count] = dup;
    sh->lens[sh->count] = len;
    sh->count++;
    sh->cursor = sh->count;
}

typedef struct {
    HWND hwnd;
    UINT wm_taskbar_created;
    Config cfg;
    WBuf placeholder_u16;
    wchar_t *exe;
    HDC mdc;
    uint32_t dpi;
    Metrics m;
    RECT mon_work;

    bool has_fonts;
    Fonts fonts;
    bool has_surfaces;
    Surface strip;
    Surface mask;

    bool dark;
    bool backdrop;
    bool applied_dark;
    BackdropMode applied_backdrop;
    bool theme_applied;
    Colors c;

    uint16_t text[MAX_TEXT + 1];
    size_t text_len;
    uint16_t ime_comp[MAX_IME_COMP + 1];
    size_t ime_comp_len;
    int32_t ime_comp_w;
    int32_t stops[MAX_TEXT + 1];
    size_t caret;
    size_t anchor;
    int32_t scroll;
    bool caret_on;

    UiPage page;
    ResultList items;
    CfgRow *cfg_rows;
    size_t n_cfg_rows;
    size_t cap_cfg_rows;
    size_t sel;
    size_t scroll_top;
    size_t saved_settings_sel;
    size_t saved_settings_scroll;

    bool adding_item;
    int32_t editing_setting;
    int32_t edit_sub_idx;
    bool capturing_hk;
    bool cap_append;
    bool applying_theme;
    bool picker_open;
    UiPage picker_page;
    int32_t picker_edit_idx;
    SettingId cap_setting;
    uint16_t cap_win_vk;
    uint8_t cap_mods;
    SearchHist search_hist;
    uint16_t peak_q[MAX_TEXT + 1];
    size_t peak_len;

    int32_t win_h;
    int32_t win_x;
    int32_t win_y;
    bool visible;
    bool showing;
    HWND fs_win;
    HWND last_fs_hwnd;
    HANDLE fs_proc;
    uint64_t shown_tick;
    uint64_t hidden_tick;

    int32_t last_mx;
    int32_t last_my;
    bool drag_text;
    bool row_captured;
    int32_t press_row;
    bool suppress_char;

    AppsCache *apps;
    wchar_t *pending_apps_path;
    Indexer *indexer;
    History history;
    Favorites favorites;
    bool helper_running;
    bool startup_pending;
    bool policy_pending;
    uint64_t apps_refreshed;
    bool indexed_once;
} Ui;

static Ui *g_ui = NULL;

static inline bool is_hi(uint16_t c) { return c >= 0xD800u && c < 0xDC00u; }
static inline bool is_lo(uint16_t c) { return c >= 0xDC00u && c < 0xE000u; }
static inline int32_t iabs32(int32_t x) { return x < 0 ? -x : x; }

static inline bool is_ascii_punct(uint8_t c) {
    return (c >= 33 && c <= 47) || (c >= 58 && c <= 64) ||
           (c >= 91 && c <= 96) || (c >= 123 && c <= 126);
}

static inline bool is_word_u16(uint16_t c) {
    if (c == L' ' || c == L'\t') return false;
    if (c < 0x80u && is_ascii_punct((uint8_t)c)) return false;
    return true;
}

static inline bool key_down(int vk) { return GetKeyState(vk) < 0; }

static inline bool is_subpage(UiPage p) {
    return p == PAGE_COMMANDS || p == PAGE_HIDDEN || p == PAGE_ROOTS;
}

static inline bool is_modifier_vk(uint16_t vk) {
    return vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
           vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
           vk == VK_LWIN || vk == VK_RWIN;
}

static void set_clipboard(HWND hwnd, const uint16_t *s, size_t len) {
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (len + 1) * sizeof(uint16_t));
    if (h) {
        uint16_t *p = (uint16_t *)GlobalLock(h);
        if (p) {
            if (len > 0) memcpy(p, s, len * sizeof(uint16_t));
            p[len] = 0;
            GlobalUnlock(h);
            if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
        } else {
            GlobalFree(h);
        }
    }
    CloseClipboard();
}

static bool get_clipboard(HWND hwnd, WBuf *out) {
    if (!OpenClipboard(hwnd)) return false;
    bool ok = false;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const uint16_t *p = (const uint16_t *)GlobalLock(h);
        if (p) {
            size_t n = 0;
            while (n < 4096 && p[n] != 0) n++;
            ok = wb_push_slice(out, p, n);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return ok;
}

static bool is_fullscreen_on(HWND hwnd, const RECT *mon) {
    if (!hwnd || !IsWindowVisible(hwnd) || IsIconic(hwnd)) return false;
    if (hwnd == GetShellWindow() || hwnd == GetDesktopWindow()) return false;
    wchar_t cls[32] = {0};
    int n = GetClassNameW(hwnd, cls, 32);
    if (n > 0) {
        if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
            wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
            return false;
        }
    }
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if ((style & WS_CAPTION) == WS_CAPTION && IsZoomed(hwnd)) return false;
    RECT r;
    if (!GetWindowRect(hwnd, &r)) return false;
    return r.left <= mon->left && r.top <= mon->top && r.right >= mon->right && r.bottom >= mon->bottom;
}

static void cfg_rows_free(Ui *u) {
    for (size_t i = 0; i < u->n_cfg_rows; i++) {
        free(u->cfg_rows[i].label);
        free(u->cfg_rows[i].value);
    }
    free(u->cfg_rows);
    u->cfg_rows = NULL;
    u->n_cfg_rows = 0;
    u->cap_cfg_rows = 0;
}

static void cfg_rows_clear(Ui *u) {
    for (size_t i = 0; i < u->n_cfg_rows; i++) {
        free(u->cfg_rows[i].label);
        free(u->cfg_rows[i].value);
    }
    u->n_cfg_rows = 0;
}

static void cfg_rows_push_u8(Ui *u, const char *label, const char *val, uint16_t glyph, int32_t tag, bool accent_val) {
    if (u->n_cfg_rows == u->cap_cfg_rows) {
        size_t nc = u->cap_cfg_rows ? u->cap_cfg_rows * 2 : 32;
        CfgRow *np = (CfgRow *)realloc(u->cfg_rows, nc * sizeof(CfgRow));
        if (!np) return;
        u->cfg_rows = np;
        u->cap_cfg_rows = nc;
    }
    WBuf lw = {0}, vw = {0};
    utf8_to_wbuf(label ? label : "", label ? strlen(label) : 0, &lw);
    if (val && *val) utf8_to_wbuf(val, strlen(val), &vw);
    CfgRow *r = &u->cfg_rows[u->n_cfg_rows++];
    r->label = lw.data ? (uint16_t *)xwcsdup_n(lw.data, lw.len) : NULL;
    r->label_len = lw.len;
    r->value = vw.len > 0 ? (uint16_t *)xwcsdup_n(vw.data, vw.len) : NULL;
    r->value_len = vw.len;
    r->glyph = glyph;
    r->tag = tag;
    r->accent_val = accent_val;
    wb_free(&lw);
    wb_free(&vw);
}

static void cfg_rows_push_w(Ui *u, const wchar_t *label, const char *val, uint16_t glyph, int32_t tag, bool accent_val) {
    if (u->n_cfg_rows == u->cap_cfg_rows) {
        size_t nc = u->cap_cfg_rows ? u->cap_cfg_rows * 2 : 32;
        CfgRow *np = (CfgRow *)realloc(u->cfg_rows, nc * sizeof(CfgRow));
        if (!np) return;
        u->cfg_rows = np;
        u->cap_cfg_rows = nc;
    }
    size_t ll = label ? wcslen(label) : 0;
    WBuf vw = {0};
    if (val && *val) utf8_to_wbuf(val, strlen(val), &vw);
    CfgRow *r = &u->cfg_rows[u->n_cfg_rows++];
    r->label = (uint16_t *)xwcsdup_n((const uint16_t *)label, ll);
    r->label_len = ll;
    r->value = vw.len > 0 ? (uint16_t *)xwcsdup_n(vw.data, vw.len) : NULL;
    r->value_len = vw.len;
    r->glyph = glyph;
    r->tag = tag;
    r->accent_val = accent_val;
    wb_free(&vw);
}

static void ui_fonts_free(Ui *u) {
    if (u->has_fonts) {
        if (u->fonts.input) DeleteObject(u->fonts.input);
        if (u->fonts.title) DeleteObject(u->fonts.title);
        if (u->fonts.glyph) DeleteObject(u->fonts.glyph);
        if (u->fonts.glyph_big) DeleteObject(u->fonts.glyph_big);
        memset(&u->fonts, 0, sizeof(u->fonts));
        u->has_fonts = false;
    }
    if (u->mdc) {
        DeleteDC(u->mdc);
        u->mdc = NULL;
    }
}

static void ui_surfaces_free(Ui *u) {
    if (!u->has_surfaces) return;
    surface_free(&u->strip);
    surface_free(&u->mask);
    u->has_surfaces = false;
}

static void ui_update_stops(Ui *u) {
    u->stops[0] = 0;
    if (u->text_len == 0 || !u->has_fonts || !u->mdc) return;
    HGDIOBJ old = SelectObject(u->mdc, u->fonts.input);
    INT fit = 0;
    SIZE sz = {0, 0};
    GetTextExtentExPointW(u->mdc, (LPCWSTR)u->text, (int)u->text_len, INT_MAX, &fit, &u->stops[1], &sz);
    SelectObject(u->mdc, old);
}

static void ui_rebuild_fonts(Ui *u) {
    ui_fonts_free(u);
    if (!u->mdc) u->mdc = CreateCompatibleDC(NULL);
    const char *primary = u->cfg.font ? u->cfg.font : "Segoe UI";
    const char *text_faces[4] = { primary, "Bahnschrift", "Segoe UI Variable Text", "Segoe UI" };
    const char *disp_faces[4] = { primary, "Bahnschrift", "Segoe UI Variable Display", "Segoe UI" };
    const char *icon_faces[2] = { "Segoe Fluent Icons", "Segoe MDL2 Assets" };
    u->fonts.input = make_font(u->mdc, m_px(&u->m, 23.5f), 500, disp_faces, 4);
    u->fonts.title = make_font(u->mdc, m_px(&u->m, 15.0f), 500, text_faces, 4);
    u->fonts.glyph = make_font(u->mdc, m_px(&u->m, 16.0f), 400, icon_faces, 2);
    u->fonts.glyph_big = make_font(u->mdc, m_px(&u->m, 19.0f), 400, icon_faces, 2);
    u->has_fonts = true;
    ui_update_stops(u);
}

static void ui_set_monitor_metrics(Ui *u, RECT wa, uint32_t dpi) {
    bool sz_changed = (wa.right - wa.left) != (u->mon_work.right - u->mon_work.left) ||
                      (wa.bottom - wa.top) != (u->mon_work.bottom - u->mon_work.top);
    u->mon_work = wa;
    if (!sz_changed && dpi == u->dpi) return;
    bool dpi_changed = (dpi != u->dpi);
    u->dpi = dpi;
    u->m = metrics_new(u->mon_work, u->dpi, u->cfg.width, u->cfg.height);
    if (dpi_changed) ui_fonts_free(u);
    ui_surfaces_free(u);
    u->win_h = 0;
}

static void ui_apply_theme(Ui *u) {
    if (u->cfg.theme == THEME_DARK) u->dark = true;
    else if (u->cfg.theme == THEME_LIGHT) u->dark = false;
    else u->dark = system_dark();

    bool theme_changed = !u->theme_applied || u->dark != u->applied_dark ||
                         u->cfg.backdrop != u->applied_backdrop;
    bool need_rebind = u->visible && theme_changed;
    if (need_rebind) {
        u->applying_theme = true;
        ShowWindow(u->hwnd, SW_HIDE);
    }

    int32_t none_bd = LY_DWMSBT_NONE;
    if (theme_changed) {
        set_acrylic_glass(u->hwnd, false, 0);
        DwmSetWindowAttribute(u->hwnd, LY_DWMWA_SYSTEMBACKDROP_TYPE, &none_bd, sizeof(none_bd));
        int32_t v = u->dark ? 1 : 0;
        DwmSetWindowAttribute(u->hwnd, LY_DWMWA_USE_IMMERSIVE_DARK_MODE, &v, sizeof(v));
        MARGINS margins = { -1, -1, -1, -1 };
        DwmExtendFrameIntoClientArea(u->hwnd, &margins);
    }

    if (u->cfg.backdrop == BACKDROP_GLASS) {
        uint32_t a = ((uint32_t)u->cfg.opacity * 255u) / 100u;
        if (a < 1u) a = 1u;
        if (a > 235u) a = 235u;
        uint32_t rgb = u->dark ? 0x00141210u : 0x00F6F4F2u;
        u->backdrop = set_acrylic_glass(u->hwnd, true, (a << 24) | rgb);
    } else if (u->cfg.backdrop == BACKDROP_ACRYLIC) {
        int32_t bd = LY_DWMSBT_TRANSIENTWINDOW;
        u->backdrop = SUCCEEDED(DwmSetWindowAttribute(u->hwnd, LY_DWMWA_SYSTEMBACKDROP_TYPE, &bd, sizeof(bd)));
    } else if (u->cfg.backdrop == BACKDROP_MICA) {
        int32_t bd = LY_DWMSBT_MAINWINDOW;
        u->backdrop = SUCCEEDED(DwmSetWindowAttribute(u->hwnd, LY_DWMWA_SYSTEMBACKDROP_TYPE, &bd, sizeof(bd)));
    } else {
        u->backdrop = false;
    }
    u->c = compute_colors(u->dark, u->cfg.backdrop, u->backdrop);
    u->applied_dark = u->dark;
    u->applied_backdrop = u->cfg.backdrop;
    u->theme_applied = true;

    if (need_rebind) {
        SetWindowPos(u->hwnd, HWND_TOPMOST, u->win_x, u->win_y, u->m.w, u->win_h,
                     SWP_NOACTIVATE | SWP_FRAMECHANGED);
        ShowWindow(u->hwnd, SW_SHOW);
        SetForegroundWindow(u->hwnd);
        SetFocus(u->hwnd);
        u->applying_theme = false;
    }
}

static HANDLE ui_spawn_helper(const Ui *u, const wchar_t *const *args, size_t nargs, DWORD flags, bool keep_elevated) {
    if (!keep_elevated && is_elevated()) {
        return spawn_unelevated(u->exe, args, nargs, flags);
    }
    return spawn_process(u->exe, u->exe, args, nargs, flags);
}

static void ui_spawn_open(const Ui *u, const uint16_t *target, size_t len, bool as_admin) {
    AllowSetForegroundWindow(ASFW_ANY);
    const wchar_t *verb = as_admin ? L"runas" : L"";
    wchar_t *tw = xwcsdup_n(target, len);
    if (!tw) return;
    const wchar_t *args[3] = { L"--open", verb, tw };
    HANDLE h = ui_spawn_helper(u, args, 3, CREATE_NO_WINDOW, as_admin);
    if (h) CloseHandle(h);
    else if (!as_admin && is_elevated()) MessageBeep(MB_ICONWARNING);
    free(tw);
}

static void ui_spawn_run(const Ui *u, const uint16_t *cmdline, size_t len, bool as_admin) {
    AllowSetForegroundWindow(ASFW_ANY);
    const wchar_t *verb = as_admin ? L"runas" : L"";
    wchar_t *cw = xwcsdup_n(cmdline, len);
    if (!cw) return;
    const wchar_t *args[3] = { L"--run", verb, cw };
    HANDLE h = ui_spawn_helper(u, args, 3, CREATE_NO_WINDOW, as_admin);
    if (h) CloseHandle(h);
    else if (!as_admin && is_elevated()) MessageBeep(MB_ICONWARNING);
    free(cw);
}

static void ui_spawn_reveal(const Ui *u, const uint16_t *target, size_t len) {
    AllowSetForegroundWindow(ASFW_ANY);
    wchar_t *tw = xwcsdup_n(target, len);
    if (!tw) return;
    const wchar_t *args[2] = { L"--reveal", tw };
    HANDLE h = ui_spawn_helper(u, args, 2, CREATE_NO_WINDOW, false);
    if (h) CloseHandle(h);
    else if (is_elevated()) MessageBeep(MB_ICONWARNING);
    free(tw);
}

static void ui_spawn_taskbar(const Ui *u, bool hide) {
    const wchar_t *args[2] = { L"--taskbar", hide ? L"hide" : L"show" };
    HANDLE h = ui_spawn_helper(u, args, 2, CREATE_NO_WINDOW, false);
    if (h) CloseHandle(h);
}

static void ui_spawn_fs(Ui *u, HWND fs_hwnd, bool is_fs) {
    if (!fs_hwnd) return;
    if (u->fs_proc) {
        WaitForSingleObject(u->fs_proc, 120);
        CloseHandle(u->fs_proc);
        u->fs_proc = NULL;
    }
    wchar_t hbuf[24];
    fmt_u64_w(hbuf, (uint64_t)(uintptr_t)fs_hwnd, 1);
    const wchar_t *args[3] = { L"--fs", hbuf, is_fs ? L"1" : L"0" };
    u->fs_proc = ui_spawn_helper(u, args, 3, CREATE_NO_WINDOW, false);
}

typedef struct {
    HANDLE proc;
    HWND hwnd;
    UINT msg;
    LPARAM lp;
} ChildWaitCtx;

static DWORD WINAPI child_wait_thread(LPVOID p) {
    ChildWaitCtx *ctx = (ChildWaitCtx *)p;
    WaitForSingleObject(ctx->proc, INFINITE);
    DWORD code = 1;
    bool ok = GetExitCodeProcess(ctx->proc, &code) && code == 0;
    CloseHandle(ctx->proc);
    PostMessageW(ctx->hwnd, ctx->msg, ok ? 1u : 0u, ctx->lp);
    free(ctx);
    return 0;
}

static void ui_spawn_elev_op(Ui *u, const wchar_t *flag, bool want, UINT done_msg, bool *pending_flag) {
    if (*pending_flag) return;
    const wchar_t *mode = want ? L"on" : L"off";
    HANDLE child = NULL;
    if (is_elevated()) {
        const wchar_t *args[2] = { flag, mode };
        child = ui_spawn_helper(u, args, 2, CREATE_NO_WINDOW, true);
    } else {
        const wchar_t *args[3] = { L"--elevate", flag, mode };
        child = ui_spawn_helper(u, args, 3, CREATE_NO_WINDOW, false);
    }
    if (!child) {
        PostMessageW(u->hwnd, done_msg, 0, want ? 1 : 0);
        return;
    }
    ChildWaitCtx *ctx = (ChildWaitCtx *)malloc(sizeof(ChildWaitCtx));
    if (!ctx) {
        CloseHandle(child);
        PostMessageW(u->hwnd, done_msg, 0, want ? 1 : 0);
        return;
    }
    ctx->proc = child;
    ctx->hwnd = u->hwnd;
    ctx->msg = done_msg;
    ctx->lp = want ? 1 : 0;
    HANDLE th = CreateThread(NULL, 256 * 1024, child_wait_thread, ctx, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (th) {
        CloseHandle(th);
        *pending_flag = true;
    } else {
        CloseHandle(child);
        free(ctx);
        PostMessageW(u->hwnd, done_msg, 0, want ? 1 : 0);
    }
}

static void ui_apply_windows_start(Ui *u, bool disable) {
    if (shell_policy_matches(disable)) {
        apply_user_search_policy(disable);
        ui_spawn_taskbar(u, disable);
        return;
    }
    ui_spawn_elev_op(u, L"--shell-policy", disable, WM_APP_POLICY_DONE, &u->policy_pending);
}

static void ui_save_config(Ui *u) {
    config_save(&u->cfg);
}

static void ui_restart_indexer(Ui *u) {
    indexer_destroy(u->indexer);
    u->indexer = indexer_spawn(u->hwnd, &u->cfg);
}

static void ui_reposition(Ui *u) {
    RECT wa = u->mon_work;
    int32_t ax = wa.right - wa.left - u->m.w;
    int32_t ay = wa.bottom - wa.top - u->m.input_h;
    if (ax < 0) ax = 0;
    if (ay < 0) ay = 0;
    float fx = 0.5f + ((float)u->cfg.pos_x / 200.0f);
    float fy = 0.5f + ((float)u->cfg.pos_y / 200.0f);
    u->win_x = wa.left + m_round((float)ax * fx);
    u->win_y = wa.top + m_round((float)ay * fy);
    if (u->win_y + u->win_h > wa.bottom) u->win_y = wa.bottom - u->win_h;
    if (u->win_y < wa.top) u->win_y = wa.top;
    if (u->visible) {
        SetWindowPos(u->hwnd, NULL, u->win_x, u->win_y, u->m.w, u->win_h,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
    }
}

static bool filter_matches_u8(const uint8_t *q8, size_t qlen, const char *a, const char *b) {
    if (qlen == 0) return true;
    if (a && *a && fz_score_query(q8, (int32_t)qlen, (const uint8_t *)a, (int32_t)strlen(a), 1) > 0) return true;
    if (b && *b && fz_score_query(q8, (int32_t)qlen, (const uint8_t *)b, (int32_t)strlen(b), 0) > 0) return true;
    return false;
}

static void ui_build_filter_q8(const Ui *u, ByteBuf *out) {
    if (u->adding_item || u->editing_setting >= 0 || u->edit_sub_idx >= 0 || u->text_len == 0) return;
    size_t a = 0, b = u->text_len;
    while (a < b && (u->text[a] == L' ' || u->text[a] == L'\t' || u->text[a] == L'\r' || u->text[a] == L'\n')) a++;
    while (b > a && (u->text[b - 1] == L' ' || u->text[b - 1] == L'\t' || u->text[b - 1] == L'\r' || u->text[b - 1] == L'\n')) b--;
    for (size_t i = a; i < b; ) {
        uint16_t c = u->text[i];
        if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') {
            bb_push_byte(out, ' ');
            while (i < b && (u->text[i] == L' ' || u->text[i] == L'\t' || u->text[i] == L'\r' || u->text[i] == L'\n')) i++;
        } else {
            size_t st = i;
            while (i < b && u->text[i] != L' ' && u->text[i] != L'\t' && u->text[i] != L'\r' && u->text[i] != L'\n') i++;
            wtf8_push(out, u->text + st, i - st);
        }
    }
    if (out->data) fz_fold_inplace(out->data, out->len);
}

static void fmt_count_chev(char buf[32], size_t n) {
    size_t k = fmt_u64(buf, (uint64_t)n);
    buf[k++] = ' ';
    buf[k++] = ' ';

    buf[k++] = (char)0xE2;
    buf[k++] = (char)0x80;
    buf[k++] = (char)0xBA;
    buf[k] = 0;
}

static void ui_build_settings_rows(Ui *u) {
    cfg_rows_clear(u);
    ByteBuf fq = {0};
    ui_build_filter_q8(u, &fq);
    const uint8_t *q8 = fq.data;
    size_t qlen = fq.len;
    const Config *c = &u->cfg;

    if (u->page == PAGE_SETTINGS) {
        char val[128];
        for (int sid = 0; sid < SET_COUNT; sid++) {
            const char *lbl = "";
            const char *v = val;
            uint16_t gl = GLYPH_SETTINGS;
            bool acc = false;
            val[0] = 0;

            switch ((SettingId)sid) {
                case SET_START_LOGIN:
                    lbl = "Start at Login"; v = c->start_at_login ? "On" : "Off";
                    gl = GLYPH_POWER; acc = c->start_at_login; break;
                case SET_DISABLE_WIN_START:
                    lbl = "Disable Windows Start"; v = c->disable_windows_start ? "On" : "Off";
                    gl = GLYPH_SHIELD; acc = c->disable_windows_start; break;
                case SET_TRIM_MEMORY:
                    lbl = "Trim Memory"; v = c->trim_memory ? "On" : "Off";
                    gl = GLYPH_MEM; acc = c->trim_memory; break;
                case SET_SHOW_TASKBAR:
                    lbl = "Show Taskbar"; v = c->show_taskbar ? "On" : "Off";
                    gl = GLYPH_TASKBAR; acc = c->show_taskbar; break;
                case SET_THEME:
                    lbl = "Theme";
                    v = (c->theme == THEME_DARK) ? "Dark" : (c->theme == THEME_LIGHT ? "Light" : "Auto");
                    gl = GLYPH_PALETTE; break;
                case SET_BACKDROP:
                    lbl = "Backdrop";
                    v = (c->backdrop == BACKDROP_ACRYLIC) ? "Acrylic" :
                        (c->backdrop == BACKDROP_MICA ? "Mica" :
                        (c->backdrop == BACKDROP_SOLID ? "Solid" : "Glass"));
                    gl = GLYPH_PALETTE; break;
                case SET_OPACITY: {
                    if (c->backdrop != BACKDROP_GLASS) continue;
                    lbl = "Opacity"; gl = GLYPH_PALETTE;
                    size_t n = fmt_u64(val, c->opacity); val[n++] = '%'; val[n] = 0; break;
                }
                case SET_WIDTH: {
                    lbl = "Width"; gl = GLYPH_LAYOUT;
                    size_t n = fmt_u64(val, c->width); val[n++] = '%'; val[n] = 0; break;
                }
                case SET_HEIGHT: {
                    lbl = "Height"; gl = GLYPH_LAYOUT;
                    size_t n = fmt_u64(val, c->height); val[n++] = '%'; val[n] = 0; break;
                }
                case SET_POS_X:
                    lbl = "Position X"; gl = GLYPH_LAYOUT; fmt_i64(val, c->pos_x); break;
                case SET_POS_Y:
                    lbl = "Position Y"; gl = GLYPH_LAYOUT; fmt_i64(val, c->pos_y); break;
                case SET_FONT:
                    lbl = "Font"; v = c->font; gl = GLYPH_FONT; break;
                case SET_PLACEHOLDER:
                    lbl = "Placeholder";
                    v = (c->placeholder && c->placeholder[0]) ? c->placeholder : "(blank)";
                    gl = GLYPH_FONT; break;
                case SET_WEB_SEARCH_URL:
                    lbl = "Web Search URL";
                    v = (c->web_search_url && c->web_search_url[0]) ? c->web_search_url : DEFAULT_WEB_SEARCH_URL;
                    gl = GLYPH_WEB; break;
                case SET_INDEX_USER:
                    lbl = "Index User Folders"; v = c->index_user_folders ? "On" : "Off";
                    gl = GLYPH_FOLDER; acc = c->index_user_folders; break;
                case SET_MAX_FILES:
                    lbl = "Max Files"; gl = GLYPH_FILE; fmt_u64(val, c->max_files); break;
                case SET_HK_OPEN:
                    lbl = "Open"; format_hk_display(c->hotkey_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; acc = true; break;
                case SET_HK_FAV:
                    lbl = "Favorite"; format_hk_display(c->hk_favorite_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_HK_HIDE:
                    lbl = "Hide"; format_hk_display(c->hk_hide_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_HK_EXPLORER:
                    lbl = "Open Explorer"; format_hk_display(c->hk_explorer_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_HK_WEB:
                    lbl = "Web Search"; format_hk_display(c->hk_web_search_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_HK_ADMIN:
                    lbl = "Run as Admin"; format_hk_display(c->hk_admin_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_HK_QUICK:
                    lbl = "Quick Launch"; format_hk_display(c->hk_quick_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_HK_NEW:
                    lbl = "New Item"; format_hk_display(c->hk_new_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_HK_DELETE:
                    lbl = "Delete Item"; format_hk_display(c->hk_delete_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_HK_BACK:
                    lbl = "Back"; format_hk_display(c->hk_back_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_HK_DEFAULT:
                    lbl = "Reset Default"; format_hk_display(c->hk_default_raw, val, sizeof(val));
                    gl = GLYPH_KEYBOARD; break;
                case SET_SUB_ROOTS:
                    lbl = "Extra Folders"; fmt_count_chev(val, c->n_extra_roots);
                    gl = GLYPH_FOLDER; acc = true; break;
                case SET_SUB_COMMANDS:
                    lbl = "Custom Commands"; fmt_count_chev(val, c->n_commands);
                    gl = GLYPH_RUN; acc = true; break;
                case SET_SUB_HIDDEN:
                    lbl = "Hidden Items"; fmt_count_chev(val, c->n_hidden);
                    gl = GLYPH_HIDE; acc = true; break;
                case SET_EXIT:
                    lbl = "Quit"; v = "";
                    gl = GLYPH_EXIT; break;
                default: break;
            }

            bool is_cap = u->capturing_hk && u->cap_setting == (SettingId)sid;
            if (is_cap) {
                if (u->cap_append && val[0] && !ascii_ieq(val, "none")) {
                    size_t vl = strlen(val);
                    if (vl + 5 < sizeof(val)) memcpy(val + vl, ", ...", 6);
                    v = val;
                } else {
                    v = "";
                }
            }
            if (is_cap || filter_matches_u8(q8, qlen, lbl, v) ||
                ((SettingId)sid == SET_EXIT && filter_matches_u8(q8, qlen, "exit", NULL))) {
                cfg_rows_push_u8(u, lbl, v, gl, sid, acc);
            }
        }
    } else if (u->page == PAGE_COMMANDS) {
        for (size_t i = 0; i < c->n_commands; i++) {
            const CustomCmd *cmd = &c->commands[i];
            if (filter_matches_u8(q8, qlen, cmd->title, cmd->target)) {
                cfg_rows_push_u8(u, cmd->title, cmd->target, GLYPH_RUN, (int32_t)i, false);
            }
        }
    } else if (u->page == PAGE_HIDDEN) {
        for (size_t i = 0; i < c->n_hidden; i++) {
            const HiddenItem *hi = &c->hidden[i];
            if (filter_matches_u8(q8, qlen, hi->title, hi->target)) {
                cfg_rows_push_u8(u, hi->title, hi->target, GLYPH_HIDE, (int32_t)i, false);
            }
        }
    } else if (u->page == PAGE_ROOTS) {
        for (size_t i = 0; i < c->n_extra_roots; i++) {
            ByteBuf rb = {0};
            wtf8_push(&rb, (const uint16_t *)c->extra_roots[i], wcslen(c->extra_roots[i]));
            if (filter_matches_u8(q8, qlen, rb.data ? (const char *)rb.data : "", NULL)) {
                cfg_rows_push_w(u, c->extra_roots[i], NULL, GLYPH_FOLDER, (int32_t)i, false);
            }
            bb_free(&rb);
        }
    }
    bb_free(&fq);
}

static inline size_t ui_total_logical_rows(const Ui *u) {
    return u->page == PAGE_SEARCH ? u->items.len : u->n_cfg_rows;
}

static inline size_t ui_visible_rows(const Ui *u) {
    size_t cap = u->m.max_rows > 0 ? u->m.max_rows : 11;
    if (u->page == PAGE_SEARCH) return u->items.len < cap ? u->items.len : cap;
    return u->n_cfg_rows < cap ? u->n_cfg_rows : cap;
}

static void ui_clamp_scroll(Ui *u) {
    if (u->page == PAGE_SEARCH) { u->scroll_top = 0; return; }
    size_t cap = u->m.max_rows > 0 ? u->m.max_rows : 11;
    size_t n_items = u->n_cfg_rows;
    if (n_items <= cap) {
        u->scroll_top = 0;
        return;
    }
    size_t max_top = n_items - cap;
    if (u->scroll_top > max_top) u->scroll_top = max_top;
    if (u->sel < n_items) {
        if (u->sel < u->scroll_top) u->scroll_top = u->sel;
        else if (u->sel >= u->scroll_top + cap) u->scroll_top = u->sel - cap + 1;
    }
}

static inline int32_t ui_row_y(const Ui *u, size_t vis_idx) {
    return u->m.input_h + u->m.pad_top + (int32_t)vis_idx * u->m.row_h;
}

static void ui_layout(Ui *u) {
    size_t vis = ui_visible_rows(u);
    int32_t y = vis == 0
        ? u->m.input_h
        : u->m.input_h + u->m.pad_top + (int32_t)vis * u->m.row_h + u->m.pad_bottom;
    if (y != u->win_h) {
        u->win_h = y;
        ui_reposition(u);
    }
}

static void ui_refresh(Ui *u, bool reset_sel) {
    if (u->page == PAGE_SEARCH) {
        FileIndex *fi = indexer_get(u->indexer);
        SearchCtx cx = { u->apps, fi, &u->history, &u->favorites, &u->cfg, u->m.max_rows };
        search_run(u->text, u->text_len, &cx, &u->items);
        if (fi) fi_release(fi);
        u->scroll_top = 0;
    } else {
        ui_build_settings_rows(u);
    }
    size_t tot = ui_total_logical_rows(u);
    if (reset_sel || tot == 0) {
        u->sel = 0;
        u->scroll_top = 0;
    } else if (u->sel >= tot) {
        u->sel = tot - 1;
    }
    ui_clamp_scroll(u);
    ui_layout(u);
}

static bool ui_ensure_surfaces(Ui *u) {
    int32_t w = u->m.w;
    int32_t h = (u->m.input_h > u->m.row_h ? u->m.input_h : u->m.row_h) * STRIP_ROWS;
    if (!u->has_surfaces || u->strip.w != w || u->strip.h != h) {
        ui_surfaces_free(u);
        if (!surface_init(&u->strip, w, h) || !surface_init(&u->mask, w, h)) {
            ui_surfaces_free(u);
            return false;
        }
        u->has_surfaces = true;
    }
    return true;
}

static void ui_draw_text(const Ui *u, rs_surface *dst, int32_t off, HFONT font,
                         const uint16_t *s, size_t slen, int32_t x, int32_t y,
                         int32_t w, int32_t h, uint32_t color, UINT flags,
                         bool has_clip, int32_t cx0, int32_t cx1) {
    int32_t ty = y - off;
    if (slen == 0 || w <= 0 || ty >= dst->h || ty + h <= 0) return;
    rs_surface mrs = surface_rs(&u->mask, dst->h);
    rs_zero_rect(&mrs, x, ty, w, h);
    HGDIOBJ old = SelectObject(u->mask.dc, font);
    RECT rc = { x, ty, x + w, ty + h };
    DrawTextW(u->mask.dc, (LPCWSTR)s, (int)slen, &rc, flags | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(u->mask.dc, old);
    GdiFlush();
    int32_t bx0 = has_clip && cx0 > x ? cx0 : x;
    int32_t bx1 = has_clip && cx1 < x + w ? cx1 : x + w;
    if (bx1 > bx0) rs_mask_blend(dst, &mrs, bx0, ty, bx1 - bx0, h, color);
}

static const wchar_t *ui_active_placeholder(const Ui *u, size_t *len_out) {
    const wchar_t *s = L"";
    if (u->page == PAGE_SEARCH) {
        *len_out = u->placeholder_u16.len;
        return (const wchar_t *)u->placeholder_u16.data;
    }
    if (u->editing_setting >= 0) {
        switch ((SettingId)u->editing_setting) {
            case SET_OPACITY:   s = L"0 - 90"; break;
            case SET_WIDTH:
            case SET_HEIGHT:    s = L"15 - 100"; break;
            case SET_POS_X:
            case SET_POS_Y:     s = L"-100 - 100"; break;
            case SET_MAX_FILES: s = L"1000 - 2000000"; break;
            case SET_WEB_SEARCH_URL: s = L"https://www.google.com/search?q="; break;
            default:            s = L""; break;
        }
    } else if (u->edit_sub_idx >= 0) {
        s = L"";
    } else if (u->adding_item) {
        s = (u->page == PAGE_COMMANDS) ? L"Name = command" : L"";
    } else if (u->page == PAGE_SETTINGS) {
        s = L"Settings";
    } else if (u->page == PAGE_COMMANDS) {
        s = L"Custom Commands";
    } else {

        s = L"";
    }
    *len_out = wcslen(s);
    return s;
}

static uint16_t ui_header_glyph(const Ui *u) {
    if (u->page == PAGE_SEARCH) return GLYPH_SEARCH;
    if (u->page == PAGE_SETTINGS) return GLYPH_SETTINGS;
    if (u->page == PAGE_COMMANDS) return GLYPH_RUN;
    if (u->page == PAGE_HIDDEN) return GLYPH_HIDE;
    return GLYPH_FOLDER;
}

static const uint16_t *file_parent_label(const uint16_t *path, size_t plen, size_t *out_len) {
    size_t slash = plen;
    while (slash > 0 && path[slash - 1] != L'\\' && path[slash - 1] != L'/') slash--;
    if (slash == 0) { *out_len = 0; return NULL; }
    size_t dir_len = slash - 1;
    if (dir_len == 2 && path[1] == L':') { *out_len = 3; return path; }
    if (dir_len == 0) { *out_len = 0; return NULL; }

    static wchar_t uprof[MAX_PATH];
    static size_t uprof_len = 0;
    static bool uprof_init = false;
    if (!uprof_init) {
        uprof_init = true;
        DWORD n = GetEnvironmentVariableW(L"USERPROFILE", uprof, MAX_PATH);
        while (n > 0 && (uprof[n - 1] == L'\\' || uprof[n - 1] == L'/')) n--;
        uprof_len = (n > 0 && n < MAX_PATH) ? (size_t)n : 0;
    }

    const uint16_t *start = path;
    size_t len = dir_len;
    if (uprof_len > 0 && dir_len > uprof_len + 1 &&
        (path[uprof_len] == L'\\' || path[uprof_len] == L'/') &&
        _wcsnicmp((const wchar_t *)path, uprof, uprof_len) == 0) {
        start = path + uprof_len + 1;
        len = dir_len - uprof_len - 1;
    }

    int seps = 0;
    for (size_t i = len; i > 0; i--) {
        if (start[i - 1] == L'\\' || start[i - 1] == L'/') {
            seps++;
            if (seps == 2) {
                start += i;
                len -= i;
                break;
            }
        }
    }
    *out_len = len;
    return start;
}

static void ui_draw(const Ui *u, rs_surface *dst, int32_t off, int32_t bh) {
    const Metrics *m = &u->m;
    const Colors *c = &u->c;
    const Fonts *f = &u->fonts;

    if (m->input_h > off && 0 < off + bh) {
        uint16_t hg = ui_header_glyph(u);
        ui_draw_text(u, dst, off, f->glyph_big, &hg, 1,
                     m_px(m, 14.0f), 0, m_px(m, 28.0f), m->input_h, c->accent, DT_CENTER, false, 0, 0);
        int32_t tx = m->text_x;
        int32_t right = m->w - m_px(m, 18.0f);
        if (u->text_len == 0 && u->ime_comp_len == 0) {
            size_t plen = 0;
            const wchar_t *ph = ui_active_placeholder(u, &plen);
            if (plen > 0) {
                ui_draw_text(u, dst, off, f->input, (const uint16_t *)ph, plen,
                             tx, 0, right - tx, m->input_h, c->placeholder, DT_END_ELLIPSIS, false, 0, 0);
            }
            if (u->caret_on && !u->capturing_hk) {
                int32_t line_h = m_px(m, 28.0f);
                int32_t ly = (m->input_h - line_h) / 2;
                int32_t cw = m_round(1.5f * m->s);
                if (cw < 1) cw = 1;
                rs_fill_rect(dst, tx, ly - off, cw, line_h, c->accent);
            }
        } else if (u->ime_comp_len > 0) {
            int32_t line_h = m_px(m, 30.0f);
            int32_t ly = (m->input_h - line_h) / 2;
            int32_t cx = tx + u->stops[u->caret] - u->scroll;
            if (u->caret > 0) {
                ui_draw_text(u, dst, off, f->input, u->text, u->caret,
                             tx - u->scroll, 0, u->stops[u->caret] + m_px(m, 4.0f), m->input_h, c->text, 0, true, tx, right);
            }
            ui_draw_text(u, dst, off, f->input, u->ime_comp, u->ime_comp_len,
                         cx, 0, u->ime_comp_w + m_px(m, 8.0f), m->input_h, c->text, 0, true, tx, right);
            int32_t ux0 = cx < tx ? tx : cx;
            int32_t ux1 = (cx + u->ime_comp_w) > right ? right : (cx + u->ime_comp_w);
            if (ux1 > ux0) {
                int32_t uh = m_round(1.5f * m->s);
                if (uh < 1) uh = 1;
                rs_fill_rect(dst, ux0, ly + line_h - off, ux1 - ux0, uh, c->accent);
            }
            if (u->caret < u->text_len) {
                int32_t tail_w = u->stops[u->text_len] - u->stops[u->caret];
                ui_draw_text(u, dst, off, f->input, u->text + u->caret, u->text_len - u->caret,
                             cx + u->ime_comp_w, 0, tail_w + m_px(m, 8.0f), m->input_h, c->text, 0, true, tx, right);
            }
            if (u->caret_on && !u->capturing_hk) {
                int32_t ccx = cx + u->ime_comp_w;
                if (ccx >= tx && ccx <= right) {
                    int32_t cw = m_round(1.5f * m->s);
                    if (cw < 1) cw = 1;
                    rs_fill_rect(dst, ccx, ly - off, cw, line_h, c->accent);
                }
            }
        } else {
            int32_t tw = u->stops[u->text_len];
            int32_t line_h = m_px(m, 30.0f);
            int32_t ly = (m->input_h - line_h) / 2;
            if (u->caret != u->anchor) {
                size_t a = u->caret < u->anchor ? u->caret : u->anchor;
                size_t b = u->caret > u->anchor ? u->caret : u->anchor;
                int32_t x0 = tx + u->stops[a] - u->scroll;
                int32_t x1 = tx + u->stops[b] - u->scroll;
                if (x0 < tx) x0 = tx;
                if (x1 > right) x1 = right;
                if (x1 > x0) rs_fill_rect(dst, x0, ly - off, x1 - x0, line_h, c->text_sel);
            }
            ui_draw_text(u, dst, off, f->input, u->text, u->text_len,
                         tx - u->scroll, 0, tw + m_px(m, 8.0f), m->input_h, c->text, 0, true, tx, right);
            if (u->caret_on && u->caret == u->anchor && !u->capturing_hk) {
                int32_t cx = tx + u->stops[u->caret] - u->scroll;
                int32_t cw = m_round(1.5f * m->s);
                if (cw < 1) cw = 1;
                rs_fill_rect(dst, cx, ly - off, cw, line_h, c->accent);
            }
        }
    }

    float border_r = 8.0f * m->s;
    float border_t = 1.0f * m->s;
    if (border_t < 1.0f) border_t = 1.0f;

    size_t vis_count = ui_visible_rows(u);
    if (vis_count == 0) {
        rs_stroke_round(dst, 0.0f, (float)(-off), (float)m->w, (float)u->win_h, border_r, border_t, c->border);
        return;
    }

    if (m->input_h + 1 > off && m->input_h < off + bh) {
        int32_t sh = m_round(m->s);
        if (sh < 1) sh = 1;
        rs_fill_rect(dst, 0, m->input_h - off, m->w, sh, c->sep);
    }

    int32_t x0 = m->side;
    int32_t x1 = m->w - m->side;

    if (u->page == PAGE_SEARCH) {
        for (size_t fi = 0; fi < vis_count; fi++) {
            int32_t ry = ui_row_y(u, fi);
            if (ry + m->row_h <= off || ry >= off + bh) continue;
            const ResultItem *it = &u->items.items[fi];
            bool selected = (fi == u->sel);
            if (selected) {
                rs_fill_round(dst, (float)x0, (float)(ry - off) + 1.0f,
                              (float)(x1 - x0), (float)m->row_h - 2.0f, 7.0f * m->s, c->accent);
            }
            int32_t ix = x0 + m_px(m, 8.0f);
            int32_t iy = ry + (m->row_h - m->icon) / 2;
            if (it->icon_idx != NO_ICON && u->apps) {
                const uint32_t *px = apps_icon(u->apps, it->icon_idx);
                if (px) rs_blit_icon(dst, ix, iy - off, m->icon, px, (int32_t)u->apps->icon_px);
            } else {
                uint32_t bg = selected ? 0x33FFFFFFu : c->glyph_bg;
                rs_fill_round(dst, (float)ix, (float)(iy - off), (float)m->icon, (float)m->icon, 6.5f * m->s, bg);
                uint32_t col = selected ? c->on_accent : c->glyph;
                uint16_t gl = it->glyph;
                ui_draw_text(u, dst, off, f->glyph, &gl, 1, ix, iy, m->icon, m->icon, col, DT_CENTER, false, 0, 0);
            }
            int32_t tx = ix + m->icon + m_px(m, 10.0f);
            int32_t rx = x1 - m_px(m, 12.0f);
            uint32_t tc = selected ? c->on_accent : c->text;

            if (it->favorited) {
                int32_t sw = m_px(m, 16.0f);
                uint32_t sc = selected ? c->on_accent : c->accent;
                uint16_t star = GLYPH_STAR;
                ui_draw_text(u, dst, off, f->glyph, &star, 1, rx - sw, ry + m_px(m, 1.0f), sw, m->row_h, sc, DT_CENTER, false, 0, 0);
                rx -= sw + m_px(m, 8.0f);
            }
            if ((it->kind == KIND_FILE || it->kind == KIND_FOLDER) && it->target && it->target_len > 0) {
                size_t slen = 0;
                const uint16_t *sub = file_parent_label(it->target, it->target_len, &slen);
                int32_t avail = rx - tx;
                if (sub && slen > 0 && avail > m_px(m, 140.0f)) {
                    int32_t max_sw = (avail * 44) / 100;
                    SIZE sz = { 0, 0 };
                    HGDIOBJ old = SelectObject(u->mask.dc, f->title);
                    GetTextExtentPoint32W(u->mask.dc, (LPCWSTR)sub, (int)slen, &sz);
                    SelectObject(u->mask.dc, old);
                    int32_t sw = sz.cx + m_px(m, 4.0f);
                    if (sw > max_sw) sw = max_sw;
                    int32_t sx = rx - sw;
                    uint32_t sc = selected ? ((c->on_accent & 0x00FFFFFFu) | 0xCC000000u) : c->placeholder;
                    ui_draw_text(u, dst, off, f->title, sub, slen,
                                 sx, ry, sw, m->row_h, sc, DT_RIGHT | DT_END_ELLIPSIS, false, 0, 0);
                    rx = sx - m_px(m, 12.0f);
                }
            }
            ui_draw_text(u, dst, off, f->title, it->title, it->title_len, tx, ry, rx - tx, m->row_h, tc, DT_END_ELLIPSIS, false, 0, 0);
        }
    } else {
        for (size_t vi = 0; vi < vis_count; vi++) {
            int32_t ry = ui_row_y(u, vi);
            if (ry + m->row_h <= off || ry >= off + bh) continue;

            size_t idx = u->scroll_top + vi;
            if (idx >= u->n_cfg_rows) continue;
            const CfgRow *row = &u->cfg_rows[idx];
            bool selected = (idx == u->sel);
            if (selected) {
                rs_fill_round(dst, (float)x0, (float)(ry - off) + 1.0f,
                              (float)(x1 - x0), (float)m->row_h - 2.0f, 7.0f * m->s, c->accent);
            }
            int32_t ix = x0 + m_px(m, 8.0f);
            int32_t iy = ry + (m->row_h - m->icon) / 2;
            uint32_t bg = selected ? 0x33FFFFFFu : c->glyph_bg;
            rs_fill_round(dst, (float)ix, (float)(iy - off), (float)m->icon, (float)m->icon, 6.5f * m->s, bg);
            uint32_t col = selected ? c->on_accent : c->glyph;
            uint16_t gl = row->glyph;
            ui_draw_text(u, dst, off, f->glyph, &gl, 1, ix, iy, m->icon, m->icon, col, DT_CENTER, false, 0, 0);

            int32_t tx = ix + m->icon + m_px(m, 10.0f);
            int32_t rx = x1 - m_px(m, 14.0f);
            uint32_t tc = selected ? c->on_accent : c->text;

            if (row->value && row->value_len > 0) {
                int32_t avail = rx - tx;
                int32_t max_val_w = (avail * 48) / 100;
                int32_t val_x = rx - max_val_w;
                uint32_t vc = selected ? c->on_accent : (row->accent_val ? c->accent : c->glyph);
                ui_draw_text(u, dst, off, f->title, row->value, row->value_len,
                             val_x, ry, max_val_w, m->row_h, vc, DT_RIGHT | DT_END_ELLIPSIS, false, 0, 0);
                int32_t lbl_w = val_x - tx - m_px(m, 10.0f);
                if (lbl_w > 0) {
                    ui_draw_text(u, dst, off, f->title, row->label, row->label_len,
                                 tx, ry, lbl_w, m->row_h, tc, DT_END_ELLIPSIS, false, 0, 0);
                }
            } else {
                ui_draw_text(u, dst, off, f->title, row->label, row->label_len,
                             tx, ry, rx - tx, m->row_h, tc, DT_END_ELLIPSIS, false, 0, 0);
            }
        }

        if (u->n_cfg_rows > u->m.max_rows && vis_count > 0) {
            int32_t track_y = ui_row_y(u, 0) + m_px(m, 4.0f);
            int32_t track_h = (int32_t)vis_count * m->row_h - m_px(m, 8.0f);
            int32_t thumb_h = (int32_t)((track_h * (int64_t)vis_count) / (int64_t)u->n_cfg_rows);
            if (thumb_h < m_px(m, 18.0f)) thumb_h = m_px(m, 18.0f);
            size_t max_top = u->n_cfg_rows - vis_count;
            int32_t thumb_y = track_y + (int32_t)(((track_h - thumb_h) * (int64_t)u->scroll_top) / (int64_t)max_top);
            if (thumb_y + thumb_h > off && thumb_y < off + bh) {
                float tw = 2.5f * m->s;
                if (tw < 2.0f) tw = 2.0f;
                rs_fill_round(dst, (float)(m->w - m_px(m, 4.5f)), (float)(thumb_y - off),
                              tw, (float)thumb_h, tw * 0.5f, c->placeholder);
            }
        }
    }

    rs_stroke_round(dst, 0.0f, (float)(-off), (float)m->w, (float)u->win_h, border_r, border_t, c->border);
}

static void ui_paint(Ui *u, HDC dc, int32_t y0, int32_t y1) {
    if (!u->has_fonts || !ui_ensure_surfaces(u)) return;
    int32_t band = u->strip.h;
    int32_t total = u->win_h;
    int32_t y = (y0 > 0 ? y0 / band : 0) * band;
    while (y < total && y < y1) {
        int32_t bh = (total - y < band) ? (total - y) : band;
        rs_surface rs = surface_rs(&u->strip, bh);
        rs_clear(&rs, u->c.bg);
        ui_draw(u, &rs, y, bh);
        BitBlt(dc, 0, y, u->m.w, bh, u->strip.dc, 0, 0, SRCCOPY);
        y += bh;
    }
}

static void ui_redraw_range(Ui *u, int32_t y0, int32_t y1) {
    if (!u->visible) return;
    HDC dc = GetDC(u->hwnd);
    if (dc) {
        ui_paint(u, dc, y0, y1);
        ReleaseDC(u->hwnd, dc);
    }
}

static void ui_redraw(Ui *u) { ui_redraw_range(u, 0, INT_MAX); }

static void ui_redraw_sel_change(Ui *u, size_t old_sel, size_t new_sel, size_t old_scroll) {
    if (old_scroll != u->scroll_top || old_sel < u->scroll_top || new_sel < u->scroll_top) {
        ui_redraw(u);
        return;
    }
    size_t oa = old_sel - u->scroll_top;
    size_t nb = new_sel - u->scroll_top;
    size_t vis = ui_visible_rows(u);
    if (oa >= vis || nb >= vis) {
        ui_redraw(u);
        return;
    }
    size_t a = oa < nb ? oa : nb;
    size_t b = oa > nb ? oa : nb;
    ui_redraw_range(u, ui_row_y(u, a), ui_row_y(u, b) + u->m.row_h);
}

static void ui_trim(Ui *u) {
    if (u->visible) return;
    HeapCompact(GetProcessHeap(), 0);
    SetProcessWorkingSetSizeEx(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1, 0);
}

static bool pick_temp_path(WBuf *out) {
    return local_dir(out) && wb_push_wstr(out, L"\\pick.tmp");
}

static void ui_launch_picker(Ui *u, bool folder, int32_t edit_idx) {
    if (u->picker_open) return;
    WBuf out = {0};
    if (!pick_temp_path(&out)) return;
    DeleteFileW((const wchar_t *)out.data);

    const wchar_t *args[3] = { L"--pick", folder ? L"folder" : L"file", (const wchar_t *)out.data };
    AllowSetForegroundWindow(ASFW_ANY);
    HANDLE child = ui_spawn_helper(u, args, 3, CREATE_NO_WINDOW, false);
    wb_free(&out);
    if (!child) return;

    ChildWaitCtx *ctx = (ChildWaitCtx *)malloc(sizeof(ChildWaitCtx));
    if (!ctx) { CloseHandle(child); return; }
    ctx->proc = child;
    ctx->hwnd = u->hwnd;
    ctx->msg = WM_APP_PICK_DONE;
    ctx->lp = 0;
    HANDLE th = CreateThread(NULL, 256 * 1024, child_wait_thread, ctx, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!th) { CloseHandle(child); free(ctx); return; }
    CloseHandle(th);

    u->picker_open = true;
    u->picker_page = u->page;
    u->picker_edit_idx = edit_idx;

    SetWindowPos(u->hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void ui_enter_page(Ui *u, UiPage pg, size_t initial_sel, size_t initial_scroll);

static void ui_finish_picker(Ui *u, bool ok) {
    u->picker_open = false;
    SetWindowPos(u->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    WBuf ppath = {0};
    bool changed = false;
    if (pick_temp_path(&ppath)) {
        if (ok) {
            ByteBuf raw = {0};
            if (read_file_all((const wchar_t *)ppath.data, &raw) && raw.len >= 2) {
                const uint16_t *w = (const uint16_t *)raw.data;
                size_t wlen = raw.len / 2;
                if (u->picker_page == PAGE_ROOTS) {
                    if (u->picker_edit_idx >= 0) changed = config_update_extra_root(&u->cfg, (size_t)u->picker_edit_idx, w, wlen);
                    else changed = config_add_extra_root(&u->cfg, w, wlen);
                    if (changed) { ui_save_config(u); ui_restart_indexer(u); }
                } else if (u->picker_page == PAGE_HIDDEN) {
                    ByteBuf utf8 = {0};
                    wtf8_push(&utf8, w, wlen);
                    if (utf8.data && utf8.len > 0) {
                        if (u->picker_edit_idx >= 0) changed = config_update_hidden_line(&u->cfg, (size_t)u->picker_edit_idx, (const char *)utf8.data);
                        else changed = config_add_hidden_line(&u->cfg, (const char *)utf8.data);
                        if (changed) ui_save_config(u);
                    }
                    bb_free(&utf8);
                }
            }
            bb_free(&raw);
        }
        DeleteFileW((const wchar_t *)ppath.data);
        wb_free(&ppath);
    }

    if (u->visible) {
        AllowSetForegroundWindow(ASFW_ANY);
        hotkey_tap_noop();
        SetForegroundWindow(u->hwnd);
        SetFocus(u->hwnd);
        ui_refresh(u, false);
        if (is_subpage(u->page) && u->n_cfg_rows == 0) {
            ui_enter_page(u, PAGE_SETTINGS, u->saved_settings_sel, u->saved_settings_scroll);
            return;
        }
        if (changed && u->picker_edit_idx < 0 && u->n_cfg_rows > 0) {
            u->sel = u->n_cfg_rows - 1;
            ui_clamp_scroll(u);
        }
        ui_redraw(u);
    }
}

static void ui_maybe_refresh_apps(Ui *u, bool force) {
    uint64_t now = now_secs();
    bool stale = (u->apps_refreshed > 0 && now > u->apps_refreshed && now - u->apps_refreshed > 3600ULL);
    uint32_t need_px = (uint32_t)u->m.icon;
    uint32_t want_px = (u->apps && u->apps->icon_px > need_px) ? u->apps->icon_px : need_px;
    bool wrong_size = (!u->apps || u->apps->icon_px < need_px);
    bool dirty = u->indexer && InterlockedCompareExchange(&u->indexer->apps_dirty, 0, 0) != 0;
    if (!(force || stale || wrong_size || dirty) || u->helper_running) return;

    FileIndex *fi = u->indexer ? indexer_get(u->indexer) : NULL;
    WBuf exts = {0};
    apps_build_exts_arg(fi, &exts);
    if (fi) fi_release(fi);

    WBuf out = {0};
    if (!apps_new_cache_path(&out)) { wb_free(&exts); return; }

    wchar_t px_str[24];
    fmt_u64_w(px_str, want_px, 1);
    const wchar_t *args[4] = {
        L"--apps", px_str, (const wchar_t *)out.data,
        exts.data ? (const wchar_t *)exts.data : L""
    };
    HANDLE child = ui_spawn_helper(u, args, 4, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, false);
    wb_free(&exts);
    if (!child) { wb_free(&out); return; }

    ChildWaitCtx *ctx = (ChildWaitCtx *)malloc(sizeof(ChildWaitCtx));
    if (!ctx) { CloseHandle(child); wb_free(&out); return; }
    ctx->proc = child;
    ctx->hwnd = u->hwnd;
    ctx->msg = WM_APP_APPS_READY;
    ctx->lp = 0;
    HANDLE th = CreateThread(NULL, 256 * 1024, child_wait_thread, ctx, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (th) {
        CloseHandle(th);
        free(u->pending_apps_path);
        u->pending_apps_path = xwcsdup_n(out.data, out.len);
        u->helper_running = true;
        u->apps_refreshed = now;
        if (u->indexer) {
            InterlockedExchange(&u->indexer->apps_dirty, 0);
            SetEvent(u->indexer->rescan_evt);
        }
    } else {
        CloseHandle(child);
        free(ctx);
    }
    wb_free(&out);
}

static void ui_load_apps_path(Ui *u, const wchar_t *path, bool use_now) {
    if (!path || !*path) return;
    if (u->apps && u->apps->path && wcscmp(u->apps->path, path) == 0) return;
    AppsCache *ac = apps_cache_open(path);
    if (ac) {
        uint64_t now = now_secs();
        uint64_t mt = 0;
        if (use_now) {
            u->apps_refreshed = now;
        } else {
            u->apps_refreshed = file_mtime_secs(path, &mt) ? (mt > now ? now : mt) : now;
        }
        apps_cache_free(u->apps);
        u->apps = ac;
        apps_prune_caches(path);
    }
}

static void ui_load_newest_apps(Ui *u) {
    WBuf p = {0};
    if (!apps_newest_cache(&p)) return;
    ui_load_apps_path(u, (const wchar_t *)p.data, false);
    wb_free(&p);
}

static UINT caret_blink_ms(void) {
    UINT t = GetCaretBlinkTime();
    if (t < 200u) t = 200u;
    if (t > 2000u) t = 2000u;
    return t;
}

static void ime_cancel(Ui *u) {
    if (u->ime_comp_len == 0 && !g_ime.tried) return;
    u->ime_comp_len = 0;
    u->ime_comp[0] = 0;
    u->ime_comp_w = 0;
    if (g_ime.get_ctx && g_ime.rel_ctx && g_ime.notify) {
        HANDLE himc = g_ime.get_ctx(u->hwnd);
        if (himc) {
            g_ime.notify(himc, LY_NI_COMPOSITIONSTR, LY_CPS_CANCEL, 0);
            g_ime.rel_ctx(u->hwnd, himc);
        }
    }
}

static void ime_position(Ui *u) {
    if (!ime_load()) return;
    HANDLE himc = g_ime.get_ctx(u->hwnd);
    if (!himc) return;
    int32_t right = u->m.w - m_px(&u->m, 18.0f);
    int32_t cx = u->m.text_x + u->stops[u->caret] - u->scroll + u->ime_comp_w;
    if (cx < u->m.text_x) cx = u->m.text_x;
    if (cx > right) cx = right;
    if (g_ime.set_comp_win) {
        LyCompForm cf;
        memset(&cf, 0, sizeof(cf));
        cf.dwStyle = LY_CFS_POINT;
        cf.ptCurrentPos.x = cx;
        cf.ptCurrentPos.y = u->m.input_h;
        g_ime.set_comp_win(himc, &cf);
    }
    if (g_ime.set_cand_win) {
        LyCandForm cand;
        memset(&cand, 0, sizeof(cand));
        cand.dwIndex = 0;
        cand.dwStyle = LY_CFS_EXCLUDE;
        cand.ptCurrentPos.x = cx;
        cand.ptCurrentPos.y = u->m.input_h;
        cand.rcArea.left = cx;
        cand.rcArea.top = 0;
        cand.rcArea.right = cx + 2;
        cand.rcArea.bottom = u->m.input_h;
        g_ime.set_cand_win(himc, &cand);
    }
    g_ime.rel_ctx(u->hwnd, himc);
}

static void ui_clear_input(Ui *u) {
    u->text_len = 0;
    u->text[0] = 0;
    u->ime_comp_len = 0;
    u->ime_comp[0] = 0;
    u->ime_comp_w = 0;
    u->stops[0] = 0;
    u->caret = 0;
    u->anchor = 0;
    u->scroll = 0;
    u->peak_len = 0;
}

static void ui_cancel_capture(Ui *u) {
    if (!u->capturing_hk) return;
    SettingId was = u->cap_setting;
    u->capturing_hk = false;
    u->cap_append = false;
    u->cap_win_vk = 0;
    u->cap_mods = 0;
    if (was == SET_HK_OPEN) {
        hotkey_install(u->hwnd, u->cfg.open_hks, u->cfg.n_open_hks);
    }
}

static void ui_force_foreground(HWND hwnd, bool focus) {
    SetForegroundWindow(hwnd);
    if (GetForegroundWindow() == hwnd) {
        if (focus) SetFocus(hwnd);
        return;
    }
    hotkey_tap_noop();
    SetForegroundWindow(hwnd);
    if (GetForegroundWindow() == hwnd) {
        if (focus) SetFocus(hwnd);
        return;
    }
    HWND fg = GetForegroundWindow();
    DWORD cur_tid = GetCurrentThreadId();
    DWORD fg_tid = fg ? GetWindowThreadProcessId(fg, NULL) : 0;
    if (fg_tid && fg_tid != cur_tid) {
        AttachThreadInput(cur_tid, fg_tid, TRUE);
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        if (focus) SetFocus(hwnd);
        AttachThreadInput(cur_tid, fg_tid, FALSE);
    } else {
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        if (focus) SetFocus(hwnd);
    }
}

static bool any_mouse_down(void) {
    return GetAsyncKeyState(VK_LBUTTON) < 0 ||
           GetAsyncKeyState(VK_RBUTTON) < 0 ||
           GetAsyncKeyState(VK_MBUTTON) < 0;
}

static void ui_show(Ui *u) {
    if (u->visible) {
        ui_force_foreground(u->hwnd, true);
        return;
    }
    HWND prev_fg = GetForegroundWindow();

    POINT pt = {0, 0};
    GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    ui_set_monitor_metrics(u, mi.rcWork, get_monitor_dpi(mon, u->hwnd));
    if (!u->has_fonts) ui_rebuild_fonts(u);
    ui_apply_theme(u);

    u->page = PAGE_SEARCH;
    u->adding_item = false;
    u->editing_setting = -1;
    u->edit_sub_idx = -1;
    u->capturing_hk = false;
    u->anchor = 0;
    u->caret = u->text_len;
    u->scroll = 0;
    u->caret_on = true;
    u->search_hist.cursor = u->search_hist.count;
    ui_refresh(u, true);

    u->fs_win = NULL;
    if (u->cfg.show_taskbar) {
        HWND fs_cand = prev_fg;
        if ((!fs_cand || fs_cand == u->hwnd) &&
            u->last_fs_hwnd && (GetTickCount64() - u->hidden_tick) < 1000ULL &&
            is_fullscreen_on(u->last_fs_hwnd, &mi.rcMonitor)) {
            fs_cand = u->last_fs_hwnd;
        }
        if (fs_cand && fs_cand != u->hwnd && is_fullscreen_on(fs_cand, &mi.rcMonitor)) {
            u->fs_win = fs_cand;
            u->last_fs_hwnd = fs_cand;
            ui_spawn_fs(u, fs_cand, false);
        }
    }

    ui_reposition(u);
    int32_t x = u->win_x;
    int32_t y = u->win_y;

    u->showing = true;
    SetWindowPos(u->hwnd, HWND_TOPMOST, x, y, u->m.w, u->win_h, SWP_NOACTIVATE);
    u->visible = true;
    u->shown_tick = GetTickCount64();
    ShowWindow(u->hwnd, SW_SHOW);
    ui_force_foreground(u->hwnd, true);
    ui_redraw(u);
    u->showing = false;
    SetTimer(u->hwnd, TIMER_CARET, caret_blink_ms(), NULL);
    POINT cur = {0, 0};
    GetCursorPos(&cur);
    u->last_mx = cur.x - x;
    u->last_my = cur.y - y;

    indexer_poke(u->indexer);
    ui_maybe_refresh_apps(u, false);
}

static void ui_hide_with(Ui *u, bool restore_prev, HWND next_fg) {
    (void)next_fg;
    if (!u->visible) return;
    if (u->page == PAGE_SEARCH && u->text_len > 0) {
        search_hist_push(&u->search_hist, u->text, u->text_len);
    }
    ui_cancel_capture(u);
    ime_cancel(u);
    u->visible = false;
    u->showing = false;
    u->hidden_tick = GetTickCount64();
    u->page = PAGE_SEARCH;
    u->adding_item = false;
    u->editing_setting = -1;
    u->edit_sub_idx = -1;

    HWND fs_win = u->fs_win;
    u->fs_win = NULL;

    ShowWindow(u->hwnd, SW_HIDE);
    KillTimer(u->hwnd, TIMER_CARET);
    u->press_row = -1;
    if (u->drag_text || u->row_captured) {
        u->drag_text = false;
        u->row_captured = false;
        ReleaseCapture();
    }
    if (fs_win) {
        if (restore_prev && IsWindow(fs_win) && IsWindowVisible(fs_win)) {
            SetForegroundWindow(fs_win);
        }
        ui_spawn_fs(u, fs_win, true);
    }

    ui_fonts_free(u);
    ui_surfaces_free(u);
    ui_clear_input(u);
    result_list_free(&u->items);
    cfg_rows_free(u);
    if (u->cfg.trim_memory) ui_trim(u);
}

static void ui_hide(Ui *u) { ui_hide_with(u, false, NULL); }

static void ui_quit(Ui *u) {
    if (u->visible) ui_hide(u);
    if (u->fs_proc) {
        WaitForSingleObject(u->fs_proc, 1000);
        CloseHandle(u->fs_proc);
        u->fs_proc = NULL;
    }
    hotkey_uninstall(u->hwnd);
    DestroyWindow(u->hwnd);
}

static void ui_enter_page(Ui *u, UiPage pg, size_t initial_sel, size_t initial_scroll) {
    ui_cancel_capture(u);
    u->page = pg;
    u->press_row = -1;
    u->adding_item = false;
    u->editing_setting = -1;
    u->edit_sub_idx = -1;
    ui_clear_input(u);
    u->caret_on = true;
    SetTimer(u->hwnd, TIMER_CARET, caret_blink_ms(), NULL);
    ui_refresh(u, true);
    size_t tot = ui_total_logical_rows(u);
    if (tot > 0) {
        u->sel = initial_sel < tot ? initial_sel : tot - 1;
        u->scroll_top = initial_scroll;
        ui_clamp_scroll(u);
    }
    ui_redraw(u);
}

static int32_t cycle_i32(const int32_t *vals, size_t n, int32_t cur, int dir) {
    if (dir >= 0) {
        for (size_t i = 0; i < n; i++) {
            if (vals[i] > cur) return vals[i];
        }
        return vals[0];
    } else {
        for (size_t i = n; i > 0; i--) {
            if (vals[i - 1] < cur) return vals[i - 1];
        }
        return vals[n - 1];
    }
}

static void ui_start_add_item(Ui *u) {
    if (!is_subpage(u->page)) return;
    if (u->page == PAGE_ROOTS) { ui_launch_picker(u, true, -1); return; }
    if (u->page == PAGE_HIDDEN) { ui_launch_picker(u, false, -1); return; }
    u->edit_sub_idx = -1;
    u->adding_item = true;
    ui_clear_input(u);
    u->caret_on = true;
    SetTimer(u->hwnd, TIMER_CARET, caret_blink_ms(), NULL);
    ui_refresh(u, false);
    ui_redraw(u);
}

static void ui_fix_scroll(Ui *u);

static void ui_start_edit_subitem(Ui *u, size_t cfg_idx) {
    if (!is_subpage(u->page)) return;
    if (u->page == PAGE_ROOTS) {
        if (cfg_idx < u->cfg.n_extra_roots) ui_launch_picker(u, true, (int32_t)cfg_idx);
        return;
    }
    if (u->page == PAGE_HIDDEN) {
        if (cfg_idx < u->cfg.n_hidden) ui_launch_picker(u, false, (int32_t)cfg_idx);
        return;
    }
    WBuf w = {0};
    if (cfg_idx >= u->cfg.n_commands) return;
    ByteBuf b = {0};
    config_format_command_line(&u->cfg.commands[cfg_idx], &b);
    wtf8_decode(b.data, b.len, &w);
    bb_free(&b);
    u->adding_item = false;
    u->edit_sub_idx = (int32_t)cfg_idx;
    ui_clear_input(u);
    size_t cl = w.len < MAX_TEXT ? w.len : MAX_TEXT;
    if (cl > 0) memcpy(u->text, w.data, cl * sizeof(uint16_t));
    u->text_len = cl;
    u->text[cl] = 0;
    u->anchor = 0;
    u->caret = cl;
    wb_free(&w);
    u->caret_on = true;
    SetTimer(u->hwnd, TIMER_CARET, caret_blink_ms(), NULL);
    ui_update_stops(u);
    ui_fix_scroll(u);
    ui_redraw(u);
}

#define FX_THEME   1u
#define FX_METRICS 2u
#define FX_FONTS   4u
#define FX_POS     8u
#define FX_INDEX   16u

static bool is_hotkey_setting(SettingId sid) {
    return sid >= SET_HK_OPEN && sid <= SET_HK_DEFAULT;
}

static bool ui_keybind_slot(Config *c, SettingId sid, char ***raw_out, KeybindList **kl_out, const char **def_out) {
    switch (sid) {
        case SET_HK_FAV:      *raw_out = &c->hk_favorite_raw;   *kl_out = &c->hk_favorite;   *def_out = "ctrl+f"; return true;
        case SET_HK_HIDE:     *raw_out = &c->hk_hide_raw;       *kl_out = &c->hk_hide;       *def_out = "ctrl+h"; return true;
        case SET_HK_EXPLORER: *raw_out = &c->hk_explorer_raw;   *kl_out = &c->hk_explorer;   *def_out = "ctrl+e"; return true;
        case SET_HK_WEB:      *raw_out = &c->hk_web_search_raw; *kl_out = &c->hk_web_search; *def_out = "ctrl+s"; return true;
        case SET_HK_ADMIN:    *raw_out = &c->hk_admin_raw;      *kl_out = &c->hk_admin;      *def_out = "ctrl+shift+enter"; return true;
        case SET_HK_NEW:      *raw_out = &c->hk_new_raw;        *kl_out = &c->hk_new;        *def_out = "ctrl+n"; return true;
        case SET_HK_DELETE:   *raw_out = &c->hk_delete_raw;     *kl_out = &c->hk_delete;     *def_out = "ctrl+x"; return true;
        case SET_HK_BACK:     *raw_out = &c->hk_back_raw;       *kl_out = &c->hk_back;       *def_out = "ctrl+b"; return true;
        case SET_HK_DEFAULT:  *raw_out = &c->hk_default_raw;    *kl_out = &c->hk_default;    *def_out = "ctrl+d"; return true;
        default: return false;
    }
}

static void ui_start_hk_capture(Ui *u, SettingId sid, bool append) {
    if (!is_hotkey_setting(sid)) return;
    if (append) {
        char **rs = NULL;
        KeybindList *kl = NULL;
        const char *dv = NULL;
        if (sid == SET_HK_OPEN && u->cfg.n_open_hks >= MAX_HOTKEYS) return;
        if (sid == SET_HK_QUICK && u->cfg.n_quick_mods >= MAX_HOTKEYS) return;
        if (ui_keybind_slot(&u->cfg, sid, &rs, &kl, &dv) && kl->count >= MAX_HOTKEYS) return;
    }
    u->capturing_hk = true;
    u->cap_append = append;
    u->cap_setting = sid;
    u->cap_win_vk = 0;
    u->cap_mods = 0;
    if (sid == SET_HK_OPEN) hotkey_begin_capture(u->hwnd);
    ui_refresh(u, false);
    ui_redraw(u);
}

static void ui_apply_setting_effects(Ui *u, uint32_t fx) {
    ui_save_config(u);
    if (fx & FX_METRICS) {
        u->m = metrics_new(u->mon_work, u->dpi, u->cfg.width, u->cfg.height);
        ui_surfaces_free(u);
        u->win_h = 0;
    }
    if (fx & FX_FONTS) ui_rebuild_fonts(u);
    if (fx & FX_THEME) ui_apply_theme(u);
    if (fx & FX_INDEX) ui_restart_indexer(u);
    ui_refresh(u, false);
    if (fx & (FX_METRICS | FX_POS)) ui_reposition(u);
    if (fx & FX_METRICS) ui_maybe_refresh_apps(u, false);
    ui_redraw(u);
}

static void ui_pop_selected_hotkey(Ui *u, SettingId sid) {
    Config *c = &u->cfg;
    bool ok = false;
    char **raw_slot = NULL;
    KeybindList *kl_slot = NULL;
    const char *def_val = NULL;
    if (sid == SET_HK_OPEN) {
        ok = config_pop_hotkey(c);
        if (ok) hotkey_install(u->hwnd, c->open_hks, c->n_open_hks);
    } else if (sid == SET_HK_QUICK) {
        ok = config_pop_quick_mods(c);
    } else if (ui_keybind_slot(c, sid, &raw_slot, &kl_slot, &def_val)) {
        ok = config_pop_keybind(raw_slot, kl_slot);
    }
    if (ok) ui_apply_setting_effects(u, 0);
}

static void ui_start_edit_setting(Ui *u, SettingId sid) {
    u->editing_setting = (int32_t)sid;
    ui_clear_input(u);
    if (sid == SET_PLACEHOLDER) {
        if (u->placeholder_u16.len > 0) {
            size_t cl = u->placeholder_u16.len < MAX_TEXT ? u->placeholder_u16.len : MAX_TEXT;
            memcpy(u->text, u->placeholder_u16.data, cl * sizeof(uint16_t));
            u->text_len = cl;
            u->text[cl] = 0;
        }
    } else if (sid == SET_WEB_SEARCH_URL) {
        const char *ws = (u->cfg.web_search_url && u->cfg.web_search_url[0]) ? u->cfg.web_search_url : DEFAULT_WEB_SEARCH_URL;
        WBuf w = {0};
        utf8_to_wbuf(ws, strlen(ws), &w);
        size_t cl = w.len < MAX_TEXT ? w.len : MAX_TEXT;
        if (cl > 0) memcpy(u->text, w.data, cl * sizeof(uint16_t));
        u->text_len = cl;
        u->text[cl] = 0;
        wb_free(&w);
    } else {
        char buf[32];
        buf[0] = 0;
        switch (sid) {
            case SET_OPACITY:   fmt_u64(buf, u->cfg.opacity); break;
            case SET_WIDTH:     fmt_u64(buf, u->cfg.width); break;
            case SET_HEIGHT:    fmt_u64(buf, u->cfg.height); break;
            case SET_POS_X:     fmt_i64(buf, u->cfg.pos_x); break;
            case SET_POS_Y:     fmt_i64(buf, u->cfg.pos_y); break;
            case SET_MAX_FILES: fmt_u64(buf, u->cfg.max_files); break;
            default: break;
        }
        size_t n = strlen(buf);
        for (size_t i = 0; i < n && i < MAX_TEXT; i++) u->text[i] = (uint16_t)(uint8_t)buf[i];
        u->text_len = n;
        u->text[n] = 0;
    }
    u->anchor = 0;
    u->caret = u->text_len;
    u->caret_on = true;
    SetTimer(u->hwnd, TIMER_CARET, caret_blink_ms(), NULL);
    ui_update_stops(u);
    ui_fix_scroll(u);
    ui_redraw(u);
}

static void ui_cycle_setting(Ui *u, SettingId sid, int dir) {
    Config *c = &u->cfg;
    uint32_t fx = 0;

    switch (sid) {
        case SET_START_LOGIN:
            ui_spawn_elev_op(u, L"--startup", !c->start_at_login, WM_APP_STARTUP_DONE, &u->startup_pending);
            return;
        case SET_DISABLE_WIN_START: {
            bool want = !c->disable_windows_start;
            if (shell_policy_matches(want)) {
                c->disable_windows_start = want;
                apply_user_search_policy(want);
                ui_spawn_taskbar(u, want);
                break;
            }
            ui_spawn_elev_op(u, L"--shell-policy", want, WM_APP_POLICY_DONE, &u->policy_pending);
            return;
        }
        case SET_TRIM_MEMORY:
            c->trim_memory = !c->trim_memory;
            break;
        case SET_SHOW_TASKBAR:
            c->show_taskbar = !c->show_taskbar;
            break;
        case SET_THEME:
            c->theme = (ThemeMode)(((int)c->theme + (dir >= 0 ? 1 : 2)) % 3);
            fx |= FX_THEME;
            break;
        case SET_BACKDROP:
            c->backdrop = (BackdropMode)(((int)c->backdrop + (dir >= 0 ? 1 : 3)) % 4);
            fx |= FX_THEME;
            break;
        case SET_OPACITY: {
            if (dir == 2) { ui_start_edit_setting(u, sid); return; }
            static const int32_t kOp[] = { 0, 8, 16, 24, 35, 50, 65, 80, 90 };
            c->opacity = (uint8_t)cycle_i32(kOp, sizeof(kOp) / sizeof(kOp[0]), c->opacity, dir);
            if (c->backdrop == BACKDROP_GLASS) fx |= FX_THEME;
            break;
        }
        case SET_WIDTH: {
            if (dir == 2) { ui_start_edit_setting(u, sid); return; }
            static const int32_t kW[] = { 15, 20, 25, 28, 35, 45, 60, 75, 90, 100 };
            c->width = (uint16_t)cycle_i32(kW, sizeof(kW) / sizeof(kW[0]), c->width, dir);
            fx |= FX_METRICS | FX_POS;
            break;
        }
        case SET_HEIGHT: {
            if (dir == 2) { ui_start_edit_setting(u, sid); return; }
            static const int32_t kH[] = { 15, 25, 35, 50, 65, 80, 100 };
            c->height = (uint16_t)cycle_i32(kH, sizeof(kH) / sizeof(kH[0]), c->height, dir);
            fx |= FX_METRICS | FX_POS;
            break;
        }
        case SET_POS_X: {
            if (dir == 2) { ui_start_edit_setting(u, sid); return; }
            static const int32_t kPx[] = { -100, -75, -50, -25, 0, 25, 50, 75, 100 };
            c->pos_x = (int8_t)cycle_i32(kPx, sizeof(kPx) / sizeof(kPx[0]), c->pos_x, dir);
            fx |= FX_POS;
            break;
        }
        case SET_POS_Y: {
            if (dir == 2) { ui_start_edit_setting(u, sid); return; }
            static const int32_t kPy[] = { -100, -75, -56, -40, -20, 0, 25, 50, 75, 100 };
            c->pos_y = (int8_t)cycle_i32(kPy, sizeof(kPy) / sizeof(kPy[0]), c->pos_y, dir);
            fx |= FX_POS;
            break;
        }
        case SET_FONT: {
            static const char *const kFonts[] = {
                "Bahnschrift", "Segoe UI Variable Display", "Segoe UI",
                "Cascadia Mono", "Consolas", "Calibri", "Arial", "Verdana"
            };
            size_t nf = sizeof(kFonts) / sizeof(kFonts[0]);
            size_t cur = 0;
            bool found = false;
            for (size_t i = 0; i < nf; i++) {
                if (ascii_ieq(c->font, kFonts[i])) { cur = i; found = true; break; }
            }
            size_t next = found ? (dir >= 0 ? (cur + 1) % nf : (cur + nf - 1) % nf) : 0;
            config_set_str(&c->font, kFonts[next]);
            fx |= FX_FONTS;
            break;
        }
        case SET_PLACEHOLDER:
        case SET_WEB_SEARCH_URL:
            if (dir != 2) return;
            ui_start_edit_setting(u, sid);
            return;
        case SET_INDEX_USER:
            c->index_user_folders = !c->index_user_folders;
            fx |= FX_INDEX;
            break;
        case SET_MAX_FILES: {
            if (dir == 2) { ui_start_edit_setting(u, sid); return; }
            static const int32_t kMf[] = { 10000, 25000, 60000, 100000, 200000, 500000 };
            c->max_files = (size_t)cycle_i32(kMf, sizeof(kMf) / sizeof(kMf[0]), (int32_t)c->max_files, dir);
            fx |= FX_INDEX;
            break;
        }
        case SET_HK_OPEN:
        case SET_HK_FAV:
        case SET_HK_HIDE:
        case SET_HK_EXPLORER:
        case SET_HK_WEB:
        case SET_HK_ADMIN:
        case SET_HK_QUICK:
        case SET_HK_NEW:
        case SET_HK_DELETE:
        case SET_HK_BACK:
        case SET_HK_DEFAULT:
            if (dir != 2) return;
            ui_start_hk_capture(u, sid, false);
            return;
        case SET_SUB_ROOTS:
        case SET_SUB_COMMANDS:
        case SET_SUB_HIDDEN: {
            if (dir != 2) return;
            u->saved_settings_sel = u->sel;
            u->saved_settings_scroll = u->scroll_top;
            UiPage pg = sid == SET_SUB_COMMANDS ? PAGE_COMMANDS :
                        (sid == SET_SUB_HIDDEN ? PAGE_HIDDEN : PAGE_ROOTS);
            ui_enter_page(u, pg, 0, 0);
            if (u->n_cfg_rows == 0) ui_start_add_item(u);
            return;
        }
        case SET_EXIT:
            if (dir != 2) return;
            ui_quit(u);
            return;
        default:
            return;
    }
    ui_apply_setting_effects(u, fx);
}

static bool ui_commit_hotkey_capture(Ui *u, const char *raw) {
    Config *c = &u->cfg;
    bool ok = false;
    bool app = u->cap_append;
    char **raw_slot = NULL;
    KeybindList *kl_slot = NULL;
    const char *def_val = NULL;
    if (u->cap_setting == SET_HK_OPEN) {
        char *prev_raw = xstrdup(c->hotkey_raw ? c->hotkey_raw : "alt+space");
        ok = app ? config_add_hotkey(c, raw) : config_set_hotkey(c, raw);
        if (ok && !hotkey_install(u->hwnd, c->open_hks, c->n_open_hks)) {
            if (prev_raw) config_set_hotkey(c, prev_raw);
            hotkey_install(u->hwnd, c->open_hks, c->n_open_hks);
            MessageBeep(MB_ICONWARNING);
            u->capturing_hk = false;
            u->cap_append = false;
            u->cap_win_vk = 0;
            u->cap_mods = 0;
            ui_refresh(u, false);
            ui_redraw(u);
            free(prev_raw);
            return false;
        }
        free(prev_raw);
    } else if (u->cap_setting == SET_HK_QUICK) {
        ok = app ? config_add_quick_mods(c, raw) : config_set_quick_mods(c, raw);
    } else if (ui_keybind_slot(c, u->cap_setting, &raw_slot, &kl_slot, &def_val)) {
        ok = app ? config_add_keybind(raw_slot, kl_slot, raw) : config_set_keybind(raw_slot, kl_slot, raw);
    }
    if (ok) {
        u->capturing_hk = false;
        u->cap_append = false;
        u->cap_win_vk = 0;
        u->cap_mods = 0;
        ui_save_config(u);
        ui_refresh(u, false);
        ui_redraw(u);
    }
    return ok;
}

static bool ui_handle_capture_keydown(Ui *u, uint16_t vk) {
    u->suppress_char = true;
    bool alt = key_down(VK_MENU);
    bool ctrl = key_down(VK_CONTROL);
    bool shift = key_down(VK_SHIFT);
    uint8_t mods = (uint8_t)((alt ? MOD_BIT_ALT : 0) | (ctrl ? MOD_BIT_CTRL : 0) | (shift ? MOD_BIT_SHIFT : 0));

    if (vk == VK_ESCAPE && mods == 0) {
        ui_cancel_capture(u);
        ui_refresh(u, false);
        ui_redraw(u);
        return true;
    }

    if (u->cap_setting == SET_HK_QUICK) {
        if ((vk == VK_BACK || vk == VK_DELETE) && mods == 0) {
            if (u->cap_append) {
                ui_cancel_capture(u);
                ui_refresh(u, false);
                ui_redraw(u);
            } else {
                ui_commit_hotkey_capture(u, "none");
            }
            return true;
        }
        if (vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU) u->cap_mods |= MOD_BIT_ALT;
        if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL) u->cap_mods |= MOD_BIT_CTRL;
        if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) u->cap_mods |= MOD_BIT_SHIFT;
        return true;
    }

    if (u->cap_setting == SET_HK_OPEN) {
        if (vk == VK_LWIN || vk == VK_RWIN) {
            u->cap_win_vk = vk;
            hotkey_tap_noop();
            return true;
        }
        if (is_modifier_vk(vk)) return true;
        bool win_down = (u->cap_win_vk != 0 || key_down(VK_LWIN) || key_down(VK_RWIN));
        u->cap_win_vk = 0;
        uint32_t hmods = (alt ? HK_MOD_ALT : 0u) | (ctrl ? HK_MOD_CTRL : 0u) | (shift ? HK_MOD_SHIFT : 0u) |
                         (win_down ? HK_MOD_WIN : 0u);
        if ((hmods & (HK_MOD_ALT | HK_MOD_CTRL | HK_MOD_WIN)) == 0 && !(vk >= VK_F1 && vk <= VK_F24)) {
            MessageBeep(MB_ICONWARNING);
            return true;
        }
        char raw[64];
        if (format_hotkey_raw(hmods, vk, raw, sizeof(raw))) {
            ui_commit_hotkey_capture(u, raw);
        } else {
            MessageBeep(MB_ICONWARNING);
        }
        return true;
    }

    if (is_modifier_vk(vk)) return true;
    if ((vk == VK_BACK || vk == VK_DELETE) && mods == 0) {
        if (u->cap_append) {
            ui_cancel_capture(u);
            ui_refresh(u, false);
            ui_redraw(u);
        } else {
            ui_commit_hotkey_capture(u, "none");
        }
        return true;
    }
    if ((mods & (MOD_BIT_ALT | MOD_BIT_CTRL)) == 0 && !(vk >= VK_F1 && vk <= VK_F24)) {
        MessageBeep(MB_ICONWARNING);
        return true;
    }
    char raw[64];
    if (format_keybind_raw(mods, vk, raw, sizeof(raw))) {
        ui_commit_hotkey_capture(u, raw);
    }
    return true;
}

static void ui_handle_capture_keyup(Ui *u, uint16_t vk) {
    if (!u->capturing_hk) return;
    if (u->cap_setting == SET_HK_OPEN && u->cap_win_vk != 0 && (vk == VK_LWIN || vk == VK_RWIN)) {
        ui_commit_hotkey_capture(u, u->cap_win_vk == VK_RWIN ? "rwin" : "lwin");
        return;
    }
    if (u->cap_setting == SET_HK_QUICK && u->cap_mods != 0 &&
        (vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
         vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
         vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT)) {
        char raw[32];
        format_mods_raw(u->cap_mods, raw, sizeof(raw));
        ui_commit_hotkey_capture(u, raw);
    }
}

static void ui_reset_selected_default(Ui *u) {
    if (u->page != PAGE_SETTINGS || u->sel >= u->n_cfg_rows) return;
    SettingId sid = (SettingId)u->cfg_rows[u->sel].tag;
    Config *c = &u->cfg;
    uint32_t fx = 0;
    char **raw_slot = NULL;
    KeybindList *kl_slot = NULL;
    const char *def_val = NULL;

    if (ui_keybind_slot(c, sid, &raw_slot, &kl_slot, &def_val)) {
        config_set_keybind(raw_slot, kl_slot, def_val);
        ui_apply_setting_effects(u, 0);
        return;
    }

    switch (sid) {
        case SET_START_LOGIN:
            if (c->start_at_login) {
                ui_spawn_elev_op(u, L"--startup", false, WM_APP_STARTUP_DONE, &u->startup_pending);
                return;
            }
            break;
        case SET_DISABLE_WIN_START:
            if (c->disable_windows_start) {
                if (shell_policy_matches(false)) {
                    c->disable_windows_start = false;
                    apply_user_search_policy(false);
                    ui_spawn_taskbar(u, false);
                    break;
                }
                ui_spawn_elev_op(u, L"--shell-policy", false, WM_APP_POLICY_DONE, &u->policy_pending);
                return;
            }
            break;
        case SET_TRIM_MEMORY:   c->trim_memory = true; break;
        case SET_SHOW_TASKBAR:  c->show_taskbar = true; break;
        case SET_THEME:         c->theme = THEME_AUTO; fx |= FX_THEME; break;
        case SET_BACKDROP:      c->backdrop = BACKDROP_GLASS; fx |= FX_THEME; break;
        case SET_OPACITY:       c->opacity = 16; if (c->backdrop == BACKDROP_GLASS) fx |= FX_THEME; break;
        case SET_WIDTH:         c->width = 28; fx |= FX_METRICS | FX_POS; break;
        case SET_HEIGHT:        c->height = 50; fx |= FX_METRICS | FX_POS; break;
        case SET_POS_X:         c->pos_x = 0; fx |= FX_POS; break;
        case SET_POS_Y:         c->pos_y = -56; fx |= FX_POS; break;
        case SET_FONT:          config_set_str(&c->font, "Bahnschrift"); fx |= FX_FONTS; break;
        case SET_PLACEHOLDER:
            config_set_str(&c->placeholder, "");
            u->placeholder_u16.len = 0;
            if (u->placeholder_u16.data) u->placeholder_u16.data[0] = 0;
            break;
        case SET_WEB_SEARCH_URL:
            config_set_str(&c->web_search_url, DEFAULT_WEB_SEARCH_URL);
            break;
        case SET_INDEX_USER:    c->index_user_folders = true; fx |= FX_INDEX; break;
        case SET_MAX_FILES:     c->max_files = 60000; fx |= FX_INDEX; break;
        case SET_HK_OPEN: {
            char *prev_raw = xstrdup(c->hotkey_raw ? c->hotkey_raw : "alt+space");
            config_set_hotkey(c, "alt+space");
            if (!hotkey_install(u->hwnd, c->open_hks, c->n_open_hks)) {
                if (prev_raw) config_set_hotkey(c, prev_raw);
                hotkey_install(u->hwnd, c->open_hks, c->n_open_hks);
                MessageBeep(MB_ICONWARNING);
                free(prev_raw);
                return;
            }
            free(prev_raw);
            break;
        }
        case SET_HK_QUICK:      config_set_quick_mods(c, "alt"); break;
        case SET_SUB_ROOTS:     config_clear_extra_roots(c); fx |= FX_INDEX; break;
        case SET_SUB_COMMANDS:  config_reset_default_commands(c); break;
        case SET_SUB_HIDDEN:    config_clear_hidden(c); break;
        default: return;
    }
    ui_apply_setting_effects(u, fx);
}

static bool ui_commit_inline_edit(Ui *u) {
    if (u->editing_setting >= 0) {
        SettingId sid = (SettingId)u->editing_setting;
        u->editing_setting = -1;
        ByteBuf pb = {0};
        wtf8_push(&pb, u->text, u->text_len);
        ui_clear_input(u);
        if (sid == SET_PLACEHOLDER) {
            config_set_str(&u->cfg.placeholder, pb.data ? (const char *)pb.data : "");
            u->placeholder_u16.len = 0;
            utf8_to_wbuf(u->cfg.placeholder, strlen(u->cfg.placeholder), &u->placeholder_u16);
            bb_free(&pb);
            ui_save_config(u);
            ui_refresh(u, false);
            ui_redraw(u);
            return true;
        }
        if (sid == SET_WEB_SEARCH_URL) {
            size_t slen = 0;
            const char *s = trim_ascii_slice(pb.data ? (const char *)pb.data : "", pb.len, &slen);
            if (slen > 0) {
                char *tmp = xstrndup(s, slen);
                if (tmp) { config_set_str(&u->cfg.web_search_url, tmp); free(tmp); }
            } else {
                config_set_str(&u->cfg.web_search_url, DEFAULT_WEB_SEARCH_URL);
            }
            bb_free(&pb);
            ui_save_config(u);
            ui_refresh(u, false);
            ui_redraw(u);
            return true;
        }
        size_t slen = 0;
        const char *s = trim_ascii_slice(pb.data ? (const char *)pb.data : "", pb.len, &slen);
        while (slen > 0 && s[slen - 1] == '%') slen--;
        s = trim_ascii_slice(s, slen, &slen);
        char nb[32];
        bool ok = false;
        int64_t val = 0;
        if (slen > 0 && slen < sizeof(nb)) {
            memcpy(nb, s, slen);
            nb[slen] = 0;
            ok = parse_i64(nb, &val);
        }
        bb_free(&pb);
        if (!ok) {
            ui_refresh(u, false);
            ui_redraw(u);
            return true;
        }
        Config *c = &u->cfg;
        uint32_t fx = 0;
        switch (sid) {
            case SET_OPACITY:
                c->opacity = (uint8_t)(val < 0 ? 0 : (val > 90 ? 90 : val));
                if (c->backdrop == BACKDROP_GLASS) fx |= FX_THEME;
                break;
            case SET_WIDTH:
                c->width = (uint16_t)(val < 15 ? 15 : (val > 100 ? 100 : val));
                fx |= FX_METRICS | FX_POS;
                break;
            case SET_HEIGHT:
                c->height = (uint16_t)(val < 15 ? 15 : (val > 100 ? 100 : val));
                fx |= FX_METRICS | FX_POS;
                break;
            case SET_POS_X:
                c->pos_x = (int8_t)(val < -100 ? -100 : (val > 100 ? 100 : val));
                fx |= FX_POS;
                break;
            case SET_POS_Y:
                c->pos_y = (int8_t)(val < -100 ? -100 : (val > 100 ? 100 : val));
                fx |= FX_POS;
                break;
            case SET_MAX_FILES:
                c->max_files = (size_t)(val < 1000 ? 1000 : (val > 2000000 ? 2000000 : val));
                fx |= FX_INDEX;
                break;
            default:
                break;
        }
        ui_apply_setting_effects(u, fx);
        return true;
    }
    if (u->edit_sub_idx >= 0) {
        size_t idx = (size_t)u->edit_sub_idx;
        bool updated = false;
        if (u->page == PAGE_COMMANDS) {
            bool was_cfg = false;
            if (idx < u->cfg.n_commands) {
                const char *ot = u->cfg.commands[idx].target;
                was_cfg = ascii_ieq(ot, "lyaris:settings") || ascii_ieq(ot, "%APPDATA%\\Lyaris\\config.ini") ||
                          ascii_ieq(ot, "%LOCALAPPDATA%\\Lyaris\\config.ini");
            }
            ByteBuf b = {0};
            wtf8_push(&b, u->text, u->text_len);
            updated = config_update_command_line(&u->cfg, idx, b.data ? (const char *)b.data : "");
            bb_free(&b);
            if (updated && was_cfg && idx < u->cfg.n_commands) {
                const char *nt = u->cfg.commands[idx].target;
                if (!ascii_ieq(nt, "lyaris:settings") && !ascii_ieq(nt, "%APPDATA%\\Lyaris\\config.ini") &&
                    !ascii_ieq(nt, "%LOCALAPPDATA%\\Lyaris\\config.ini")) {
                    config_set_str(&u->cfg.commands[idx].target, "lyaris:settings");
                }
            }
        }
        u->edit_sub_idx = -1;
        ui_clear_input(u);
        if (updated) ui_save_config(u);
        ui_refresh(u, false);
        ui_redraw(u);
        return true;
    }
    if (u->adding_item) {
        bool added = false;
        if (u->page == PAGE_COMMANDS) {
            ByteBuf b = {0};
            wtf8_push(&b, u->text, u->text_len);
            added = config_add_command_line(&u->cfg, b.data ? (const char *)b.data : "");
            bb_free(&b);
        }
        u->adding_item = false;
        ui_clear_input(u);
        if (added) ui_save_config(u);
        ui_refresh(u, false);
        if (is_subpage(u->page) && u->n_cfg_rows == 0) {
            ui_enter_page(u, PAGE_SETTINGS, u->saved_settings_sel, u->saved_settings_scroll);
            return true;
        }
        if (added && u->n_cfg_rows > 0) {
            u->sel = u->n_cfg_rows - 1;
            ui_clamp_scroll(u);
        }
        ui_redraw(u);
        return true;
    }
    return false;
}

static void ui_delete_selected_subitem(Ui *u) {
    if (!is_subpage(u->page) || u->sel >= u->n_cfg_rows) return;
    size_t cfg_idx = (size_t)u->cfg_rows[u->sel].tag;
    bool ok = false;
    if (u->page == PAGE_COMMANDS) {
        if (cfg_idx < u->cfg.n_commands) {
            const char *t = u->cfg.commands[cfg_idx].target;
            if (ascii_ieq(t, "lyaris:settings") || ascii_ieq(t, "%APPDATA%\\Lyaris\\config.ini") ||
                ascii_ieq(t, "%LOCALAPPDATA%\\Lyaris\\config.ini")) return;
        }
        ok = config_remove_command(&u->cfg, cfg_idx);
    } else if (u->page == PAGE_HIDDEN) ok = config_remove_hidden(&u->cfg, cfg_idx);
    else if (u->page == PAGE_ROOTS) ok = config_remove_extra_root(&u->cfg, cfg_idx);
    if (ok) {
        ui_save_config(u);
        if (u->page == PAGE_ROOTS) ui_restart_indexer(u);
        size_t rem = u->page == PAGE_COMMANDS ? u->cfg.n_commands :
                     (u->page == PAGE_HIDDEN ? u->cfg.n_hidden : u->cfg.n_extra_roots);
        if (rem == 0) {
            ui_enter_page(u, PAGE_SETTINGS, u->saved_settings_sel, u->saved_settings_scroll);
            return;
        }
        ui_refresh(u, false);
        ui_redraw(u);
    }
}

static bool is_configure_target(const uint16_t *t, size_t len) {
    static const wchar_t kNew[] = L"lyaris:settings";
    static const wchar_t kOld[] = L"%APPDATA%\\Lyaris\\config.ini";
    static const wchar_t kLoc[] = L"%LOCALAPPDATA%\\Lyaris\\config.ini";
    size_t nl = (sizeof(kNew) / sizeof(wchar_t)) - 1;
    size_t ol = (sizeof(kOld) / sizeof(wchar_t)) - 1;
    size_t ll = (sizeof(kLoc) / sizeof(wchar_t)) - 1;
    return (len == nl && _wcsnicmp((const wchar_t *)t, kNew, nl) == 0) ||
           (len == ol && _wcsnicmp((const wchar_t *)t, kOld, ol) == 0) ||
           (len == ll && _wcsnicmp((const wchar_t *)t, kLoc, ll) == 0);
}

static bool is_sleep_target(const uint16_t *t, size_t len) {
    static const wchar_t kNew[] = L"lyaris:sleep";
    static const wchar_t kOld[] = L"rundll32.exe powrprof.dll,SetSuspendState 0,1,0";
    size_t nl = (sizeof(kNew) / sizeof(wchar_t)) - 1;
    size_t ol = (sizeof(kOld) / sizeof(wchar_t)) - 1;
    return (len == nl && _wcsnicmp((const wchar_t *)t, kNew, nl) == 0) ||
           (len == ol && _wcsnicmp((const wchar_t *)t, kOld, ol) == 0);
}

static void ui_trigger_sleep(void) {
    HMODULE pp = LoadLibraryW(L"powrprof.dll");
    if (!pp) return;
    PFN_SetSuspendState fn = (PFN_SetSuspendState)(void *)GetProcAddress(pp, "SetSuspendState");
    if (fn) fn(FALSE, FALSE, FALSE);
    FreeLibrary(pp);
}

static void ui_activate(Ui *u, size_t idx, bool as_admin) {
    if (u->page != PAGE_SEARCH) {
        if (u->editing_setting >= 0 || u->adding_item || u->edit_sub_idx >= 0) {
            ui_commit_inline_edit(u);
            return;
        }
        if (is_subpage(u->page)) {
            if (idx < u->n_cfg_rows) {
                ui_start_edit_subitem(u, (size_t)u->cfg_rows[idx].tag);
            }
            return;
        }
        if (u->page == PAGE_SETTINGS && idx < u->n_cfg_rows) {
            ui_cycle_setting(u, (SettingId)u->cfg_rows[idx].tag, 2);
        }
        return;
    }

    if (idx >= u->items.len) return;
    ItemKind kind = u->items.items[idx].kind;
    size_t tlen = u->items.items[idx].target_len;
    if (kind == KIND_COMMAND && is_configure_target(u->items.items[idx].target, tlen)) {
        ui_enter_page(u, PAGE_SETTINGS, 0, 0);
        return;
    }
    if (kind == KIND_COMMAND && is_sleep_target(u->items.items[idx].target, tlen)) {
        if (u->text_len > 0) search_hist_push(&u->search_hist, u->text, u->text_len);
        uint16_t *target = (uint16_t *)xwcsdup_n(u->items.items[idx].target, tlen);
        ui_hide(u);
        if (target) {
            history_bump(&u->history, target, tlen);
            free(target);
        }
        if (u->cfg.trim_memory) ui_trim(u);
        ui_trigger_sleep();
        return;
    }

    if (u->text_len > 0) search_hist_push(&u->search_hist, u->text, u->text_len);
    uint16_t *target = (uint16_t *)xwcsdup_n(u->items.items[idx].target, tlen);
    if (!target) return;

    if (kind == KIND_URL) {
        ui_spawn_open(u, target, tlen, false);
        ui_hide(u);
    } else if (kind == KIND_COMMAND || kind == KIND_RUN) {
        ui_spawn_run(u, target, tlen, as_admin);
        ui_hide(u);
        if (kind == KIND_COMMAND) {
            history_bump(&u->history, target, tlen);
            if (u->cfg.trim_memory) ui_trim(u);
        }
    } else {
        ui_spawn_open(u, target, tlen, as_admin);
        ui_hide(u);
        history_bump(&u->history, target, tlen);
        if (u->cfg.trim_memory) ui_trim(u);
    }
    free(target);
}

static void ui_fix_scroll(Ui *u) {
    int32_t avail = u->m.w - m_px(&u->m, 18.0f) - u->m.text_x - m_px(&u->m, 4.0f);
    int32_t cx = u->stops[u->caret] + u->ime_comp_w;
    int32_t tw = u->stops[u->text_len] + u->ime_comp_w;
    if (cx - u->scroll > avail) u->scroll = cx - avail;
    if (u->stops[u->caret] < u->scroll) u->scroll = u->stops[u->caret];
    if (tw - u->scroll < avail) u->scroll = (tw - avail) > 0 ? (tw - avail) : 0;
}

static void ui_text_changed_impl(Ui *u, bool reset_hist_cursor) {
    u->caret_on = true;
    SetTimer(u->hwnd, TIMER_CARET, caret_blink_ms(), NULL);
    if (reset_hist_cursor && u->page == PAGE_SEARCH) {
        u->search_hist.cursor = u->search_hist.count;
    }
    ui_update_stops(u);
    if (!u->adding_item && u->editing_setting < 0 && u->edit_sub_idx < 0) {
        ui_refresh(u, true);
    }
    ui_fix_scroll(u);
    ui_redraw(u);
}

static void ui_text_changed(Ui *u) { ui_text_changed_impl(u, true); }

static void ui_caret_moved(Ui *u) {
    u->caret_on = true;
    SetTimer(u->hwnd, TIMER_CARET, caret_blink_ms(), NULL);
    ui_fix_scroll(u);
    ui_redraw_range(u, 0, u->m.input_h);
}

static void ui_text_drain(Ui *u, size_t a, size_t b) {
    if (a >= b || b > u->text_len) return;
    memmove(&u->text[a], &u->text[b], (u->text_len - b) * sizeof(uint16_t));
    u->text_len -= (b - a);
    u->text[u->text_len] = 0;
}

static bool ui_delete_sel(Ui *u) {
    size_t a = u->caret < u->anchor ? u->caret : u->anchor;
    size_t b = u->caret > u->anchor ? u->caret : u->anchor;
    if (a == b) return false;
    if (u->page == PAGE_SEARCH && a == 0 && b == u->text_len && u->text_len > 0) {
        search_hist_push(&u->search_hist, u->text, u->text_len);
    }
    ui_text_drain(u, a, b);
    u->caret = a;
    u->anchor = a;
    return true;
}

static void ui_insert(Ui *u, const uint16_t *s, size_t slen) {
    ui_delete_sel(u);
    size_t room = MAX_TEXT - u->text_len;
    if (slen > room) slen = room;
    if (slen > 0) {
        memmove(&u->text[u->caret + slen], &u->text[u->caret], (u->text_len - u->caret) * sizeof(uint16_t));
        memcpy(&u->text[u->caret], s, slen * sizeof(uint16_t));
        u->text_len += slen;
        u->text[u->text_len] = 0;
        u->caret += slen;
    }
    u->anchor = u->caret;
    if (u->page == PAGE_SEARCH && u->text_len > 0) {
        memcpy(u->peak_q, u->text, (u->text_len + 1) * sizeof(uint16_t));
        u->peak_len = u->text_len;
    }
    ui_text_changed(u);
}

static size_t ui_prev_pos(const Ui *u, size_t p) {
    if (p >= 2 && is_lo(u->text[p - 1]) && is_hi(u->text[p - 2])) return p - 2;
    return p > 0 ? p - 1 : 0;
}

static size_t ui_next_pos(const Ui *u, size_t p) {
    if (p + 2 <= u->text_len && is_hi(u->text[p]) && is_lo(u->text[p + 1])) return p + 2;
    return p < u->text_len ? p + 1 : u->text_len;
}

static size_t ui_word_left(const Ui *u, size_t p) {
    while (p > 0 && !is_word_u16(u->text[p - 1])) p--;
    while (p > 0 && is_word_u16(u->text[p - 1])) p--;
    return p;
}

static size_t ui_word_right(const Ui *u, size_t p) {
    while (p < u->text_len && is_word_u16(u->text[p])) p++;
    while (p < u->text_len && !is_word_u16(u->text[p])) p++;
    return p;
}

static void ui_move_caret(Ui *u, size_t to, bool extend) {
    u->caret = to < u->text_len ? to : u->text_len;
    if (!extend) u->anchor = u->caret;
    ui_caret_moved(u);
}

static void ui_move_sel(Ui *u, int32_t d, bool wrap) {
    size_t tot = ui_total_logical_rows(u);
    if (tot == 0) return;
    int32_t n = (int32_t)tot;
    int32_t s = (int32_t)u->sel + d;
    if (wrap) {
        s = ((s % n) + n) % n;
    } else {
        if (s < 0) s = 0;
        if (s >= n) s = n - 1;
    }
    if ((size_t)s != u->sel) {
        size_t old = u->sel;
        size_t old_scroll = u->scroll_top;
        u->sel = (size_t)s;
        ui_clamp_scroll(u);
        ui_redraw_sel_change(u, old, u->sel, old_scroll);
    }
}

static void ui_go_back(Ui *u) {
    if (u->capturing_hk) {
        ui_cancel_capture(u);
        ui_refresh(u, false);
        ui_redraw(u);
        return;
    }
    if (u->editing_setting >= 0 || u->adding_item || u->edit_sub_idx >= 0) {
        u->editing_setting = -1;
        u->adding_item = false;
        u->edit_sub_idx = -1;
        ui_clear_input(u);
        ui_refresh(u, false);
        if (is_subpage(u->page) && u->n_cfg_rows == 0) {
            ui_enter_page(u, PAGE_SETTINGS, u->saved_settings_sel, u->saved_settings_scroll);
            return;
        }
        ui_redraw(u);
        return;
    }
    if (is_subpage(u->page)) {
        ui_enter_page(u, PAGE_SETTINGS, u->saved_settings_sel, u->saved_settings_scroll);
        return;
    }
    if (u->page == PAGE_SETTINGS) {
        ui_enter_page(u, PAGE_SEARCH, 0, 0);
        return;
    }

    SearchHist *sh = &u->search_hist;
    while (sh->cursor > 0) {
        sh->cursor--;
        size_t el = sh->lens[sh->cursor];
        const uint16_t *e = sh->entries[sh->cursor];
        if (el == u->text_len && memcmp(e, u->text, el * sizeof(uint16_t)) == 0 && sh->cursor > 0) {
            continue;
        }
        size_t cl = el < MAX_TEXT ? el : MAX_TEXT;
        memcpy(u->text, e, cl * sizeof(uint16_t));
        u->text_len = cl;
        u->text[cl] = 0;
        u->caret = cl;
        u->anchor = cl;
        ui_text_changed_impl(u, false);
        return;
    }
}

static bool ui_on_key(Ui *u, uint16_t vk) {
    if (u->capturing_hk) return ui_handle_capture_keydown(u, vk);

    bool ctrl = key_down(VK_CONTROL);
    bool shift = key_down(VK_SHIFT);
    bool alt = key_down(VK_MENU);
    bool ctrl_only = ctrl && !alt;
    uint8_t mods = (uint8_t)((alt ? MOD_BIT_ALT : 0) | (ctrl ? MOD_BIT_CTRL : 0) | (shift ? MOD_BIT_SHIFT : 0));
    bool has_sel = (u->caret != u->anchor);
    bool inline_edit = u->adding_item || u->editing_setting >= 0 || u->edit_sub_idx >= 0;

    if (keybind_matches(u->cfg.hk_back, mods, vk)) {
        u->suppress_char = true;
        ui_go_back(u);
        return true;
    }

    if (!inline_edit && u->page == PAGE_SETTINGS && keybind_matches(u->cfg.hk_default, mods, vk)) {
        u->suppress_char = true;
        ui_reset_selected_default(u);
        return true;
    }

    if (!inline_edit && u->page == PAGE_SETTINGS && u->sel < u->n_cfg_rows &&
        keybind_matches(u->cfg.hk_new, mods, vk)) {
        SettingId sid = (SettingId)u->cfg_rows[u->sel].tag;
        if (is_hotkey_setting(sid)) {
            u->suppress_char = true;
            ui_start_hk_capture(u, sid, true);
            return true;
        }
    }

    if (!inline_edit && !has_sel && u->page == PAGE_SETTINGS && u->sel < u->n_cfg_rows &&
        keybind_matches(u->cfg.hk_delete, mods, vk)) {
        SettingId sid = (SettingId)u->cfg_rows[u->sel].tag;
        if (is_hotkey_setting(sid)) {
            u->suppress_char = true;
            ui_pop_selected_hotkey(u, sid);
            return true;
        }
    }

    if (!inline_edit && is_subpage(u->page) && keybind_matches(u->cfg.hk_new, mods, vk)) {
        u->suppress_char = true;
        ui_start_add_item(u);
        return true;
    }

    if (!inline_edit && !has_sel && is_subpage(u->page) && keybind_matches(u->cfg.hk_delete, mods, vk)) {
        u->suppress_char = true;
        ui_delete_selected_subitem(u);
        return true;
    }

    if (u->page == PAGE_SEARCH) {
        if (quick_mods_matches(&u->cfg, mods) && vk >= '1' && vk <= '9') {
            size_t idx = (size_t)(vk - '1');
            if (idx < u->items.len) {
                u->suppress_char = true;
                ui_activate(u, idx, false);
                return true;
            }
        }
        if (keybind_matches(u->cfg.hk_favorite, mods, vk)) {
            u->suppress_char = true;
            if (u->sel < u->items.len) {
                const ResultItem *it = &u->items.items[u->sel];
                favorites_toggle(&u->favorites, item_to_fav(it->kind), it->target, it->target_len);
                ui_refresh(u, false);
                ui_redraw(u);
            }
            return true;
        }
        if (keybind_matches(u->cfg.hk_explorer, mods, vk)) {
            u->suppress_char = true;
            if (u->sel < u->items.len && u->items.items[u->sel].kind != KIND_URL) {
                const ResultItem *it = &u->items.items[u->sel];
                if (u->text_len > 0) search_hist_push(&u->search_hist, u->text, u->text_len);
                ui_spawn_reveal(u, it->target, it->target_len);
                ui_hide(u);
            }
            return true;
        }
        if (keybind_matches(u->cfg.hk_hide, mods, vk)) {
            u->suppress_char = true;
            if (u->sel < u->items.len) {
                const ResultItem *it = &u->items.items[u->sel];
                if (it->kind == KIND_COMMAND && is_configure_target(it->target, it->target_len)) return true;
                config_add_hidden(&u->cfg, it->title, it->title_len, it->target, it->target_len);
                ui_refresh(u, false);
                ui_redraw(u);
            }
            return true;
        }
        if (keybind_matches(u->cfg.hk_web_search, mods, vk)) {
            u->suppress_char = true;
            ByteBuf qs = {0};
            wtf8_push(&qs, u->text, u->text_len);
            size_t qlen = 0;
            const char *q = trim_ascii_slice(qs.data ? (const char *)qs.data : "", qs.len, &qlen);
            if (qlen > 0) {
                search_hist_push(&u->search_hist, u->text, u->text_len);
                char *qstr = xstrndup(q, qlen);
                if (qstr) {
                    ByteBuf url = {0};
                    if (!detect_url(qstr, &url)) {
                        const char *tmpl = (u->cfg.web_search_url && u->cfg.web_search_url[0])
                            ? u->cfg.web_search_url : DEFAULT_WEB_SEARCH_URL;
                        const char *ph = strstr(tmpl, "%s");
                        if (ph) {
                            bb_push_bytes(&url, tmpl, (size_t)(ph - tmpl));
                            url_encode(qstr, &url);
                            bb_push_str(&url, ph + 2);
                        } else {
                            bb_push_str(&url, tmpl);
                            url_encode(qstr, &url);
                        }
                    }
                    WBuf uw = {0};
                    utf8_to_wbuf((const char *)url.data, url.len, &uw);
                    ui_spawn_open(u, uw.data, uw.len, false);
                    wb_free(&uw);
                    bb_free(&url);
                    free(qstr);
                    ui_hide(u);
                }
            }
            bb_free(&qs);
            return true;
        }
        if (keybind_matches(u->cfg.hk_admin, mods, vk)) {
            u->suppress_char = true;
            ui_activate(u, u->sel, true);
            return true;
        }
    }

    switch (vk) {
        case VK_ESCAPE:
            if (inline_edit) {
                ui_go_back(u);
            } else if (u->text_len > 0) {
                if (u->page == PAGE_SEARCH) search_hist_push(&u->search_hist, u->text, u->text_len);
                ui_clear_input(u);
                ui_text_changed(u);
            } else if (u->page != PAGE_SEARCH) {
                ui_go_back(u);
            } else {
                ui_hide_with(u, true, NULL);
            }
            return true;
        case VK_RETURN:
            ui_activate(u, u->sel, false);
            return true;
        case VK_UP:    if (!inline_edit) ui_move_sel(u, -1, false); return true;
        case VK_DOWN:  if (!inline_edit) ui_move_sel(u, 1, false); return true;
        case VK_TAB:   if (!inline_edit) ui_move_sel(u, shift ? -1 : 1, true); return true;
        case VK_PRIOR: if (!inline_edit) ui_move_sel(u, -(int32_t)(u->m.max_rows > 1 ? u->m.max_rows - 1 : 1), false); return true;
        case VK_NEXT:  if (!inline_edit) ui_move_sel(u, (int32_t)(u->m.max_rows > 1 ? u->m.max_rows - 1 : 1), false); return true;
        case VK_LEFT:
            if (u->page == PAGE_SETTINGS && !inline_edit && u->text_len == 0 && u->sel < u->n_cfg_rows) {
                ui_cycle_setting(u, (SettingId)u->cfg_rows[u->sel].tag, -1);
                return true;
            }
            {
                size_t lo = u->caret < u->anchor ? u->caret : u->anchor;
                size_t to = (has_sel && !shift) ? lo : (ctrl_only ? ui_word_left(u, u->caret) : ui_prev_pos(u, u->caret));
                ui_move_caret(u, to, shift);
            }
            return true;
        case VK_RIGHT:
            if (u->page == PAGE_SETTINGS && !inline_edit && u->text_len == 0 && u->sel < u->n_cfg_rows) {
                ui_cycle_setting(u, (SettingId)u->cfg_rows[u->sel].tag, 1);
                return true;
            }
            {
                size_t hi = u->caret > u->anchor ? u->caret : u->anchor;
                size_t to = (has_sel && !shift) ? hi : (ctrl_only ? ui_word_right(u, u->caret) : ui_next_pos(u, u->caret));
                ui_move_caret(u, to, shift);
            }
            return true;
        case VK_HOME: ui_move_caret(u, 0, shift); return true;
        case VK_END:  ui_move_caret(u, u->text_len, shift); return true;
        case VK_BACK:
            if (!ui_delete_sel(u)) {
                if (u->caret == 0) return true;
                size_t from = ctrl_only ? ui_word_left(u, u->caret) : ui_prev_pos(u, u->caret);
                ui_text_drain(u, from, u->caret);
                u->caret = from;
                u->anchor = from;
            }
            if (u->page == PAGE_SEARCH && u->text_len == 0 && u->peak_len >= 2) {
                search_hist_push(&u->search_hist, u->peak_q, u->peak_len);
                u->peak_len = 0;
            }
            ui_text_changed(u);
            return true;
        case VK_DELETE:
            if (!ui_delete_sel(u)) {
                if (u->caret >= u->text_len) return true;
                size_t to = ctrl_only ? ui_word_right(u, u->caret) : ui_next_pos(u, u->caret);
                ui_text_drain(u, u->caret, to);
                u->anchor = u->caret;
            }
            if (u->page == PAGE_SEARCH && u->text_len == 0 && u->peak_len >= 2) {
                search_hist_push(&u->search_hist, u->peak_q, u->peak_len);
                u->peak_len = 0;
            }
            ui_text_changed(u);
            return true;
        default:
            break;
    }

    if (ctrl_only && !shift && vk == 'A') {
        u->anchor = 0;
        u->caret = u->text_len;
        ui_caret_moved(u);
        return true;
    }
    if (ctrl_only && !shift && (vk == 'C' || vk == 'X')) {
        if (has_sel) {
            size_t a = u->caret < u->anchor ? u->caret : u->anchor;
            size_t b = u->caret > u->anchor ? u->caret : u->anchor;
            set_clipboard(u->hwnd, &u->text[a], b - a);
            if (vk == 'X') {
                ui_delete_sel(u);
                ui_text_changed(u);
            }
        } else if (vk == 'C' && u->page == PAGE_SEARCH && u->sel < u->items.len) {
            const ResultItem *it = &u->items.items[u->sel];
            if (it->kind == KIND_FILE || it->kind == KIND_FOLDER || it->kind == KIND_URL) {
                set_clipboard(u->hwnd, it->target, it->target_len);
            } else if (it->kind == KIND_RUN) {
                set_clipboard(u->hwnd, it->title, it->title_len);
            }
        }
        return true;
    }
    if (ctrl_only && !shift && vk == 'V') {
        WBuf clip = {0};
        if (get_clipboard(u->hwnd, &clip)) {
            for (size_t i = 0; i < clip.len; i++) {
                if (clip.data[i] < 0x20u) clip.data[i] = L' ';
            }
            ui_insert(u, clip.data, clip.len);
        }
        wb_free(&clip);
        return true;
    }
    return false;
}

static int32_t ui_logical_row_at(const Ui *u, int32_t y) {
    int32_t start = u->m.input_h + u->m.pad_top;
    size_t vis = ui_visible_rows(u);
    if (y < start || vis == 0) return -1;
    int32_t vi = (y - start) / u->m.row_h;
    if (vi < 0 || (size_t)vi >= vis) return -1;
    if (u->page == PAGE_SEARCH) return vi;
    size_t idx = u->scroll_top + (size_t)vi;
    return idx < u->n_cfg_rows ? (int32_t)idx : -1;
}

static size_t ui_caret_from_x(const Ui *u, int32_t x) {
    int32_t rel = x - u->m.text_x + u->scroll;
    size_t best = 0;
    int32_t best_d = iabs32(u->stops[0] - rel);
    for (size_t i = 1; i <= u->text_len; i++) {
        if (i < u->text_len && is_hi(u->text[i - 1]) && is_lo(u->text[i])) continue;
        int32_t d = iabs32(u->stops[i] - rel);
        if (d < best_d) { best = i; best_d = d; }
    }
    return best;
}

static LRESULT CALLBACK ui_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Ui *u = g_ui;
    if (!u) return DefWindowProcW(hwnd, msg, wp, lp);

    if (msg != 0 && msg == u->wm_taskbar_created) {
        if (u->cfg.disable_windows_start) {
            ui_spawn_taskbar(u, true);
            if (!u->visible && u->cfg.trim_memory) ui_trim(u);
        }
        return 0;
    }

    switch (msg) {
        case WM_HOTKEY:
            if (u->picker_open) return 0;
            if (u->visible) ui_hide_with(u, true, NULL);
            else ui_show(u);
            return 0;
        case WM_APP_SHOW:
            if (!u->picker_open) ui_show(u);
            return 0;
        case WM_APP_SETTINGS:
            if (!u->picker_open) {
                ui_show(u);
                ui_enter_page(u, PAGE_SETTINGS, 0, 0);
            }
            return 0;
        case WM_APP_QUIT:
            ui_quit(u);
            return 0;
        case WM_APP_CAP_KEY:
            if (u->capturing_hk && u->cap_setting == SET_HK_OPEN) {
                u->cap_win_vk = 0;
                char raw[64];
                if (format_hotkey_raw((uint32_t)lp, (uint32_t)wp, raw, sizeof(raw))) {
                    ui_commit_hotkey_capture(u, raw);
                } else {
                    MessageBeep(MB_ICONWARNING);
                }
            }
            return 0;
        case WM_APP_INDEXED:
            if (!u->indexed_once) {
                u->indexed_once = true;
                ui_maybe_refresh_apps(u, false);
            }
            if (u->visible && u->page == PAGE_SEARCH) {
                size_t keep = u->sel;
                ui_refresh(u, false);
                if (u->items.len > 0) u->sel = keep < u->items.len ? keep : u->items.len - 1;
                ui_redraw(u);
            } else if (!u->visible && u->cfg.trim_memory) {
                ui_trim(u);
            }
            return 0;
        case WM_APP_TRIM:
            if (!u->visible && u->cfg.trim_memory) ui_trim(u);
            return 0;
        case WM_APP_APPS_READY:
            u->helper_running = false;
            if (wp != 0) {
                if (u->pending_apps_path) ui_load_apps_path(u, u->pending_apps_path, true);
                else ui_load_newest_apps(u);
                if (u->visible && u->page == PAGE_SEARCH) {
                    ui_refresh(u, false);
                    ui_redraw(u);
                }
            }
            free(u->pending_apps_path);
            u->pending_apps_path = NULL;
            if (!u->visible && u->cfg.trim_memory) ui_trim(u);
            return 0;
        case WM_APP_PICK_DONE:
            ui_finish_picker(u, wp != 0);
            return 0;
        case WM_APP_SYNC_TASK:
            ui_spawn_elev_op(u, L"--startup", wp != 0, WM_APP_STARTUP_DONE, &u->startup_pending);
            return 0;
        case WM_APP_STARTUP_DONE: {
            u->startup_pending = false;
            bool want = (lp != 0);
            bool ok = (wp != 0);
            u->cfg.start_at_login = ok ? want : !want;
            ui_save_config(u);
            if (!ok) MessageBeep(MB_ICONWARNING);
            if (u->visible) { ui_refresh(u, false); ui_redraw(u); }
            else if (u->cfg.trim_memory) ui_trim(u);
            return 0;
        }
        case WM_APP_POLICY_DONE: {
            u->policy_pending = false;
            bool want = (lp != 0);
            bool ok = (wp != 0);
            if (ok) {
                u->cfg.disable_windows_start = want;
                apply_user_search_policy(want);
                ui_spawn_taskbar(u, want);
            } else {
                u->cfg.disable_windows_start = !want;
                MessageBeep(MB_ICONWARNING);
            }
            ui_save_config(u);
            if (u->visible) { ui_refresh(u, false); ui_redraw(u); }
            else if (u->cfg.trim_memory) ui_trim(u);
            return 0;
        }
        case WM_ACTIVATE:
            if ((wp & 0xFFFFu) == WA_INACTIVE && u->visible) {
                if (u->picker_open || u->applying_theme || u->showing) return 0;
                bool recent = (GetTickCount64() - u->shown_tick) < 200ULL;
                if (recent && !any_mouse_down() && !(GetAsyncKeyState(VK_MENU) < 0 && GetAsyncKeyState(VK_TAB) < 0)) {
                    u->showing = true;
                    ui_force_foreground(hwnd, true);
                    u->showing = false;
                    return 0;
                }
                ui_hide_with(u, false, (HWND)lp);
            }
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (u->picker_open) return 0;
            u->suppress_char = false;
            if (ui_on_key(u, (uint16_t)wp)) return 0;
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (u->picker_open) return 0;
            if (u->capturing_hk) {
                ui_handle_capture_keyup(u, (uint16_t)wp);
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_CHAR:
            if (u->picker_open || u->suppress_char || u->capturing_hk) {
                u->suppress_char = false;
                return 0;
            }
            {
                uint16_t ch = (uint16_t)wp;
                if (ch >= 0x20u && ch != 0x7Fu) ui_insert(u, &ch, 1);
            }
            return 0;
        case WM_IME_STARTCOMPOSITION:
            if (u->picker_open || u->capturing_hk) {
                ime_cancel(u);
                return 0;
            }
            if (ui_delete_sel(u)) ui_text_changed(u);
            ime_position(u);
            return 0;
        case WM_IME_COMPOSITION:
            if (u->picker_open || u->capturing_hk || !ime_load()) return 0;
            {
                HANDLE himc = g_ime.get_ctx(hwnd);
                if (himc) {
                    if ((lp & LY_GCS_RESULTSTR) != 0) {
                        bool had_comp = (u->ime_comp_len > 0);
                        bool inserted = false;
                        u->ime_comp_len = 0;
                        u->ime_comp[0] = 0;
                        u->ime_comp_w = 0;
                        LONG bytes = g_ime.get_comp(himc, LY_GCS_RESULTSTR, NULL, 0);
                        if (bytes > 0) {
                            uint16_t *buf = (uint16_t *)malloc((size_t)bytes + 2);
                            if (buf) {
                                LONG got = g_ime.get_comp(himc, LY_GCS_RESULTSTR, buf, (DWORD)bytes);
                                if (got > 0) {
                                    ui_insert(u, buf, (size_t)got / 2);
                                    inserted = true;
                                }
                                free(buf);
                            }
                        }
                        if (had_comp && !inserted && (lp & LY_GCS_COMPSTR) == 0) {
                            ui_fix_scroll(u);
                            ui_redraw_range(u, 0, u->m.input_h);
                        }
                    }
                    if ((lp & LY_GCS_COMPSTR) != 0) {
                        LONG bytes = g_ime.get_comp(himc, LY_GCS_COMPSTR, NULL, 0);
                        u->ime_comp_len = 0;
                        u->ime_comp[0] = 0;
                        u->ime_comp_w = 0;
                        if (bytes > 0) {
                            DWORD cap_bytes = (DWORD)(MAX_IME_COMP * sizeof(uint16_t));
                            DWORD ask = (DWORD)bytes < cap_bytes ? (DWORD)bytes : cap_bytes;
                            LONG got = g_ime.get_comp(himc, LY_GCS_COMPSTR, u->ime_comp, ask);
                            if (got > 0) {
                                u->ime_comp_len = (size_t)got / 2;
                                u->ime_comp[u->ime_comp_len] = 0;
                                if (u->has_fonts && u->mdc) {
                                    HGDIOBJ old = SelectObject(u->mdc, u->fonts.input);
                                    SIZE sz = {0, 0};
                                    GetTextExtentPoint32W(u->mdc, (LPCWSTR)u->ime_comp, (int)u->ime_comp_len, &sz);
                                    SelectObject(u->mdc, old);
                                    u->ime_comp_w = sz.cx;
                                }
                            }
                        }
                        ui_fix_scroll(u);
                        ime_position(u);
                        ui_redraw_range(u, 0, u->m.input_h);
                    }
                    g_ime.rel_ctx(hwnd, himc);
                }
            }
            return 0;
        case WM_IME_ENDCOMPOSITION:
            if (u->ime_comp_len > 0) {
                u->ime_comp_len = 0;
                u->ime_comp[0] = 0;
                u->ime_comp_w = 0;
                ui_fix_scroll(u);
                ui_redraw_range(u, 0, u->m.input_h);
            }
            return 0;
        case WM_SYSCHAR:
            return 0;
        case WM_SYSCOMMAND:
            if (((uint32_t)wp & 0xFFF0u) == SC_KEYMENU) return 0;
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_MOUSEWHEEL:
            if (u->page != PAGE_SEARCH && !u->capturing_hk) {
                int16_t delta = (int16_t)((wp >> 16) & 0xFFFF);
                int step = delta > 0 ? -3 : 3;
                size_t cap = u->m.max_rows > 0 ? u->m.max_rows : 11;
                if (u->n_cfg_rows > cap) {
                    int32_t nt = (int32_t)u->scroll_top + step;
                    int32_t max_top = (int32_t)(u->n_cfg_rows - cap);
                    if (nt < 0) nt = 0;
                    if (nt > max_top) nt = max_top;
                    if ((size_t)nt != u->scroll_top) {
                        u->scroll_top = (size_t)nt;
                        if (u->sel < u->n_cfg_rows) {
                            if (u->sel < u->scroll_top) u->sel = u->scroll_top;
                            else if (u->sel >= u->scroll_top + cap) u->sel = u->scroll_top + cap - 1;
                        }
                        ui_redraw(u);
                    }
                }
            }
            return 0;
        case WM_MOUSEMOVE: {
            int32_t x = (int32_t)(int16_t)(lp & 0xFFFF);
            int32_t y = (int32_t)(int16_t)((lp >> 16) & 0xFFFF);
            if (u->drag_text) {
                size_t p = ui_caret_from_x(u, x);
                if (p != u->caret) {
                    u->caret = p;
                    ui_caret_moved(u);
                }
            } else if ((x != u->last_mx || y != u->last_my) && !u->capturing_hk && !u->adding_item && u->editing_setting < 0 && u->edit_sub_idx < 0) {
                int32_t i = ui_logical_row_at(u, y);
                if (i >= 0 && (size_t)i != u->sel) {
                    size_t old = u->sel;
                    u->sel = (size_t)i;
                    ui_redraw_sel_change(u, old, u->sel, u->scroll_top);
                }
            }
            u->last_mx = x;
            u->last_my = y;
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (u->picker_open) return 0;
            int32_t x = (int32_t)(int16_t)(lp & 0xFFFF);
            int32_t y = (int32_t)(int16_t)((lp >> 16) & 0xFFFF);
            if (u->capturing_hk) {
                ui_cancel_capture(u);
                ui_refresh(u, false);
                ui_redraw(u);
                return 0;
            }
            if (y < u->m.input_h) {
                if (u->ime_comp_len > 0) ime_cancel(u);
                size_t p = ui_caret_from_x(u, x);
                ui_move_caret(u, p, key_down(VK_SHIFT));
                u->drag_text = true;
                SetCapture(hwnd);
            } else {
                int32_t i = ui_logical_row_at(u, y);
                if (i >= 0) {
                    size_t old = u->sel;
                    u->sel = (size_t)i;
                    u->press_row = i;
                    u->row_captured = true;
                    SetCapture(hwnd);
                    ui_redraw_sel_change(u, old, u->sel, u->scroll_top);
                }
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            int32_t y = (int32_t)(int16_t)((lp >> 16) & 0xFFFF);
            int32_t p = u->press_row;
            u->press_row = -1;
            if (u->drag_text || u->row_captured) {
                u->drag_text = false;
                u->row_captured = false;
                ReleaseCapture();
            }
            int32_t i = ui_logical_row_at(u, y);
            if (p >= 0 && p == i) ui_activate(u, (size_t)i, false);
            return 0;
        }
        case WM_CAPTURECHANGED:
            u->drag_text = false;
            u->row_captured = false;
            u->press_row = -1;
            return 0;
        case WM_TIMER:
            if (wp == TIMER_CARET) {
                u->caret_on = !u->caret_on;
                ui_redraw_range(u, 0, u->m.input_h);
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            if (u->visible) ui_paint(u, dc, ps.rcPaint.top, ps.rcPaint.bottom);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_DPICHANGED: {
            HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            RECT wa = GetMonitorInfoW(mon, &mi) ? mi.rcWork : u->mon_work;
            ui_set_monitor_metrics(u, wa, (uint32_t)(wp & 0xFFFFu));
            if (u->visible) {
                if (!u->has_fonts) ui_rebuild_fonts(u);
                ui_refresh(u, false);
                ui_reposition(u);
                ui_redraw(u);
            }
            return 0;
        }
        case WM_CLOSE:
            if (!u->picker_open) ui_hide_with(u, true, NULL);
            return 0;
        case WM_DESTROY:
            hotkey_uninstall(hwnd);
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

bool ui_signal_running(UINT msg) {
    HWND h = FindWindowW(LYARIS_CLASS, NULL);
    if (!h) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    AllowSetForegroundWindow(pid);
    PostMessageW(h, msg, 0, 0);
    if (msg == WM_APP_QUIT && pid != 0) {
        HANDLE ph = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (ph) {
            WaitForSingleObject(ph, 3000);
            CloseHandle(ph);
        }
    }
    return true;
}

void ui_run(int start_mode) {
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        PFN_SetDpiCtx fn = (PFN_SetDpiCtx)(void *)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (fn) fn(LY_DPI_CTX_PM_V2);
    }

    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Local\\Lyaris.Spotlight.Instance");
    DWORD err = GetLastError();
    if (err == ERROR_ALREADY_EXISTS || (!mutex && err == ERROR_ACCESS_DENIED)) {
        if (start_mode == 1) ui_signal_running(WM_APP_SHOW);
        else if (start_mode == 2) ui_signal_running(WM_APP_SETTINGS);
        if (mutex) CloseHandle(mutex);
        return;
    }

    Ui *u = (Ui *)calloc(1, sizeof(Ui));
    if (!u) { if (mutex) CloseHandle(mutex); return; }
    config_load(&u->cfg);

    HINSTANCE hinst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ui_wndproc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = LYARIS_CLASS;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, LYARIS_CLASS, L"Lyaris",
                                WS_POPUP, 0, 0, 680, 58, NULL, NULL, hinst, NULL);
    if (!hwnd) {
        config_free(&u->cfg);
        free(u);
        if (mutex) CloseHandle(mutex);
        return;
    }

    int32_t round_pref = LY_DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, LY_DWMWA_WINDOW_CORNER_PREFERENCE, &round_pref, sizeof(round_pref));
    int32_t no_anim = 1;
    DwmSetWindowAttribute(hwnd, LY_DWMWA_TRANSITIONS_FORCEDISABLED, &no_anim, sizeof(no_anim));
    MARGINS margins = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    UINT wm_tc = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(hwnd, WM_APP_SHOW, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(hwnd, WM_APP_QUIT, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(hwnd, WM_APP_SETTINGS, MSGFLT_ALLOW, NULL);
    if (wm_tc != 0) ChangeWindowMessageFilterEx(hwnd, wm_tc, MSGFLT_ALLOW, NULL);

    u->hwnd = hwnd;
    u->wm_taskbar_created = wm_tc;
    utf8_to_wbuf(u->cfg.placeholder, strlen(u->cfg.placeholder), &u->placeholder_u16);
    WBuf exe_buf = {0};
    if (current_exe_path(&exe_buf)) u->exe = xwcsdup_n(exe_buf.data, exe_buf.len);
    else u->exe = xwcsdup_n((const uint16_t *)L"lyaris.exe", 10);
    wb_free(&exe_buf);

    u->mdc = NULL;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &u->mon_work, 0)) {
        u->mon_work = (RECT){ 0, 0, 1920, 1032 };
    }
    u->dpi = get_window_dpi(hwnd);
    u->m = metrics_new(u->mon_work, u->dpi, u->cfg.width, u->cfg.height);
    u->dark = true;
    u->backdrop = true;
    u->c = compute_colors(true, u->cfg.backdrop, true);
    u->caret_on = true;
    u->last_mx = -1;
    u->last_my = -1;
    u->press_row = -1;
    u->editing_setting = -1;
    u->edit_sub_idx = -1;
    u->indexer = indexer_spawn(hwnd, &u->cfg);
    history_load(&u->history);
    favorites_load(&u->favorites);

    g_ui = u;
    ui_load_newest_apps(u);
    if (!u->apps) ui_maybe_refresh_apps(u, true);
    sync_startup_task(u->cfg.start_at_login, u->exe, hwnd);
    if (u->cfg.disable_windows_start) ui_apply_windows_start(u, true);

    if (!hotkey_install(hwnd, u->cfg.open_hks, u->cfg.n_open_hks)) {
        WBuf msg = {0};
        wb_push_wstr(&msg, L"Lyaris couldn't register ");
        utf8_to_wbuf(u->cfg.hotkey_label, strlen(u->cfg.hotkey_label), &msg);
        wb_push_wstr(&msg, L" (another app is using it).\n\nOpen Lyaris and go to Configure to change it.");
        MessageBoxW(NULL, (const wchar_t *)msg.data, L"Lyaris", MB_ICONWARNING | MB_OK);
        wb_free(&msg);
    }

    if (start_mode == 1) ui_show(u);
    else if (start_mode == 2) { ui_show(u); ui_enter_page(u, PAGE_SETTINGS, 0, 0); }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    hotkey_uninstall(hwnd);
    g_ui = NULL;
    if (u->fs_proc) CloseHandle(u->fs_proc);
    ui_fonts_free(u);
    ui_surfaces_free(u);
    indexer_destroy(u->indexer);
    apps_cache_free(u->apps);
    free(u->pending_apps_path);
    history_free(&u->history);
    favorites_free(&u->favorites);
    result_list_free(&u->items);
    cfg_rows_free(u);
    search_hist_free(&u->search_hist);
    config_free(&u->cfg);
    wb_free(&u->placeholder_u16);
    free(u->exe);
    free(u);
    if (mutex) CloseHandle(mutex);
}
