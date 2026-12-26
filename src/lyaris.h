#ifndef LYARIS_H
#define LYARIS_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WM_APP_SHOW       (WM_APP + 1)
#define WM_APP_INDEXED    (WM_APP + 2)
#define WM_APP_APPS_READY (WM_APP + 3)
#define WM_APP_QUIT       (WM_APP + 4)
#define WM_APP_TRIM       (WM_APP + 5)
#define WM_APP_PICK_DONE  (WM_APP + 6)
#define WM_APP_SYNC_TASK    (WM_APP + 7)
#define WM_APP_SETTINGS     (WM_APP + 8)
#define WM_APP_STARTUP_DONE (WM_APP + 9)
#define WM_APP_POLICY_DONE  (WM_APP + 10)
#define WM_APP_CAP_KEY      (WM_APP + 11)

#define LYARIS_CLASS L"LyarisSpotlight"

#define NO_ICON 0xFFFFFFFFu
#define DIR_BIT 0x8000u

#define MOD_BIT_ALT   1u
#define MOD_BIT_CTRL  2u
#define MOD_BIT_SHIFT 4u

#define HK_MOD_ALT   0x1u
#define HK_MOD_CTRL  0x2u
#define HK_MOD_SHIFT 0x4u
#define HK_MOD_WIN   0x8u

#define GLYPH_APP      0xE71Du
#define GLYPH_FILE     0xE8A5u
#define GLYPH_FOLDER   0xE8B7u
#define GLYPH_WEB      0xE774u
#define GLYPH_RUN      0xE756u
#define GLYPH_SEARCH   0xE721u
#define GLYPH_STAR     0xE735u

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} ByteBuf;

typedef struct {
    uint16_t *data;
    size_t len;
    size_t cap;
} WBuf;

bool bb_reserve(ByteBuf *b, size_t extra);
bool bb_push_bytes(ByteBuf *b, const void *src, size_t n);
bool bb_push_byte(ByteBuf *b, uint8_t c);
bool bb_push_str(ByteBuf *b, const char *s);
void bb_shrink(ByteBuf *b);
void bb_free(ByteBuf *b);

bool wb_reserve(WBuf *b, size_t extra);
bool wb_push_slice(WBuf *b, const uint16_t *src, size_t n);
bool wb_push_char(WBuf *b, uint16_t c);
bool wb_push_wstr(WBuf *b, const wchar_t *s);
bool wb_terminate(WBuf *b);
void wb_free(WBuf *b);

typedef struct {
    uint32_t *px;
    int32_t w;
    int32_t h;
    int32_t stride;
} rs_surface;

void fz_fold_inplace(uint8_t *b, size_t len);
int32_t fz_score(const uint8_t *q, int32_t qlen, const uint8_t *s, int32_t slen, int32_t allow_fuzzy);
int32_t fz_score_query(const uint8_t *q, int32_t qlen, const uint8_t *s, int32_t slen, int32_t allow_fuzzy);

void rs_clear(rs_surface *s, uint32_t argb);
void rs_fill_rect(rs_surface *s, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t argb);
void rs_fill_round(rs_surface *s, float x, float y, float w, float h, float r, uint32_t argb);
void rs_stroke_round(rs_surface *s, float x, float y, float w, float h, float r, float thickness, uint32_t argb);
void rs_zero_rect(rs_surface *s, int32_t x, int32_t y, int32_t w, int32_t h);
void rs_mask_blend(rs_surface *dst, const rs_surface *mask, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t argb);
void rs_blit_icon(rs_surface *dst, int32_t dx, int32_t dy, int32_t dsize, const uint32_t *src, int32_t ssize);

char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);
wchar_t *xwcsdup_n(const uint16_t *s, size_t n);
bool ascii_ieq(const char *a, const char *b);
bool ascii_ieq_n(const char *a, size_t alen, const char *b);
void ascii_lower_copy(char *dst, const char *src, size_t n);
const char *trim_ascii_slice(const char *s, size_t len, size_t *out_len);
size_t fmt_u64(char *buf, uint64_t v);
size_t fmt_i64(char *buf, int64_t v);
size_t fmt_u64_w(wchar_t *buf, uint64_t v, size_t min_width);
bool parse_u64(const char *s, uint64_t *out);
bool parse_i64(const char *s, int64_t *out);
int32_t parse_i32_w(const wchar_t *s);

void wtf8_push(ByteBuf *out, const uint16_t *w, size_t wlen);
void wtf8_decode(const uint8_t *b, size_t blen, WBuf *out);
void utf8_to_wbuf(const char *s, size_t slen, WBuf *out);

bool reg_dword(HKEY root, const wchar_t *key, const wchar_t *val, uint32_t *out);
bool reg_set_dword(HKEY root, const wchar_t *key, const wchar_t *val, uint32_t data);
bool reg_del_value(HKEY root, const wchar_t *key, const wchar_t *val);
bool reg_string(HKEY root, const wchar_t *key, const wchar_t *val, WBuf *out);

bool local_dir(WBuf *out);
bool current_exe_path(WBuf *out);
bool read_file_all(const wchar_t *path, ByteBuf *out);
bool write_file_direct(const wchar_t *path, const void *data, size_t len);
bool write_file_atomic(const wchar_t *path, const void *data, size_t len);
bool file_mtime_secs(const wchar_t *path, uint64_t *out_secs);

uint64_t now_secs(void);
uint16_t today_days(void);
bool is_elevated(void);

bool build_cmdline(const wchar_t *prog, const wchar_t *const *args, size_t nargs, WBuf *out);
wchar_t **parse_argv_w(const wchar_t *cmdline, int *argc_out);
void free_argv_w(wchar_t **argv, int argc);
HANDLE spawn_process(const wchar_t *exe, const wchar_t *prog, const wchar_t *const *args, size_t nargs, DWORD flags);
HANDLE spawn_unelevated(const wchar_t *exe, const wchar_t *const *args, size_t nargs, DWORD flags);
bool sys_tool_path(const wchar_t *tool, WBuf *out);
bool run_quiet(const wchar_t *prog, const wchar_t *const *args, size_t nargs);
bool run_sys_quiet(const wchar_t *tool, const wchar_t *const *args, size_t nargs);
bool run_capture_stdout(const wchar_t *prog, const wchar_t *const *args, size_t nargs, DWORD *exit_code, ByteBuf *out);
bool run_sys_capture_stdout(const wchar_t *tool, const wchar_t *const *args, size_t nargs, DWORD *exit_code, ByteBuf *out);

typedef enum { THEME_AUTO = 0, THEME_DARK = 1, THEME_LIGHT = 2 } ThemeMode;
typedef enum { BACKDROP_GLASS = 0, BACKDROP_ACRYLIC = 1, BACKDROP_MICA = 2, BACKDROP_SOLID = 3 } BackdropMode;

#define MAX_HOTKEYS 4

typedef struct {
    uint32_t mods;
    uint32_t vk;
} OpenHotkey;

typedef struct {
    uint8_t mods;
    uint16_t vk;
} Keybind;

typedef struct {
    Keybind items[MAX_HOTKEYS];
    uint8_t count;
} KeybindList;

static inline bool keybind_matches(KeybindList kl, uint8_t mods, uint16_t vk) {
    for (uint8_t i = 0; i < kl.count; i++) {
        if (kl.items[i].vk != 0 && kl.items[i].vk == vk && kl.items[i].mods == mods) return true;
    }
    return false;
}

typedef struct {
    char *title;
    char **aliases;
    size_t n_aliases;
    char *target;
} CustomCmd;

typedef struct {
    char *title;
    char *target;
} HiddenItem;

#define DEFAULT_WEB_SEARCH_URL "https://www.google.com/search?q="

typedef struct {
    char *hotkey_raw;
    OpenHotkey open_hks[MAX_HOTKEYS];
    uint8_t n_open_hks;
    char *hotkey_label;

    char *hk_favorite_raw;
    KeybindList hk_favorite;
    char *hk_hide_raw;
    KeybindList hk_hide;
    char *hk_explorer_raw;
    KeybindList hk_explorer;
    char *hk_web_search_raw;
    KeybindList hk_web_search;
    char *hk_admin_raw;
    KeybindList hk_admin;
    char *hk_quick_raw;
    uint8_t hk_quick_mods[MAX_HOTKEYS];
    uint8_t n_quick_mods;
    char *hk_new_raw;
    KeybindList hk_new;
    char *hk_delete_raw;
    KeybindList hk_delete;
    char *hk_back_raw;
    KeybindList hk_back;
    char *hk_default_raw;
    KeybindList hk_default;

    bool start_at_login;
    bool disable_windows_start;
    bool show_taskbar;
    bool trim_memory;
    char *web_search_url;

    ThemeMode theme;
    BackdropMode backdrop;
    uint8_t opacity;
    uint16_t width;
    uint16_t height;
    int8_t pos_x;
    int8_t pos_y;
    char *font;
    char *placeholder;

    wchar_t **extra_roots;
    size_t n_extra_roots;
    bool index_user_folders;
    size_t max_files;

    CustomCmd *commands;
    size_t n_commands;
    size_t cap_commands;

    HiddenItem *hidden;
    size_t n_hidden;
    size_t cap_hidden;

    char **hidden_keys;
    size_t n_hidden_keys;
    size_t cap_hidden_keys;
} Config;

void config_init_default(Config *c);
void config_free(Config *c);
void config_parse(Config *c, const char *text, size_t len);
bool config_path(WBuf *out);
void config_load(Config *c);
bool config_save(const Config *c);
bool config_is_hidden_str(const Config *c, const char *target);
bool config_is_hidden_w(const Config *c, const uint16_t *target, size_t len);
bool config_add_hidden(Config *c, const uint16_t *title, size_t tlen, const uint16_t *target, size_t tgtlen);
bool config_set_hotkey(Config *c, const char *raw);
bool config_add_hotkey(Config *c, const char *single_raw);
bool config_pop_hotkey(Config *c);
bool config_set_keybind(char **raw_slot, KeybindList *kl_slot, const char *raw);
bool config_add_keybind(char **raw_slot, KeybindList *kl_slot, const char *single_raw);
bool config_pop_keybind(char **raw_slot, KeybindList *kl_slot);
bool config_set_quick_mods(Config *c, const char *raw);
bool config_add_quick_mods(Config *c, const char *single_raw);
bool config_pop_quick_mods(Config *c);
bool quick_mods_matches(const Config *c, uint8_t mods);
void config_set_str(char **slot, const char *val);
bool config_add_command_line(Config *c, const char *line);
bool config_update_command_line(Config *c, size_t idx, const char *line);
bool config_remove_command(Config *c, size_t idx);
void config_format_command_line(const CustomCmd *cmd, ByteBuf *out);
void config_reset_default_commands(Config *c);
bool config_add_hidden_line(Config *c, const char *line);
bool config_update_hidden_line(Config *c, size_t idx, const char *line);
bool config_remove_hidden(Config *c, size_t idx);
void config_clear_hidden(Config *c);
bool config_add_extra_root(Config *c, const uint16_t *path_w, size_t len);
bool config_update_extra_root(Config *c, size_t idx, const uint16_t *path_w, size_t len);
bool config_remove_extra_root(Config *c, size_t idx);
void config_clear_extra_roots(Config *c);

bool parse_hotkey(const char *s, uint32_t *mods, uint32_t *vk, char *label_buf, size_t label_cap);
bool parse_hotkey_list(const char *s, OpenHotkey *out, uint8_t *n_out, char *label_buf, size_t label_cap);
bool parse_mods(const char *s, uint8_t *mods);
bool parse_mods_list(const char *s, uint8_t *out, uint8_t *n_out);
bool parse_keybind(const char *s, Keybind *kb);
bool parse_keybind_list(const char *s, KeybindList *kl);
bool format_keybind_raw(uint8_t mods, uint16_t vk, char *buf, size_t cap);
bool format_hotkey_raw(uint32_t mods, uint32_t vk, char *buf, size_t cap);
void format_mods_raw(uint8_t mods, char *buf, size_t cap);
void format_hk_display(const char *raw, char *buf, size_t cap);

void sync_startup_task(bool enabled, const wchar_t *exe, HWND notify_hwnd);
int helper_startup(int argc, wchar_t **argv);
void apply_user_search_policy(bool disable);
bool shell_policy_matches(bool disable);
bool shell_policy_any_set(void);
int helper_shell_policy(int argc, wchar_t **argv);

typedef struct {
    uint32_t name8_off, name8_len;
    uint32_t name16_off, name16_len;
    uint32_t launch16_off, launch16_len;
    uint32_t icon;
} AppItem;

typedef struct {
    uint8_t len;
    uint8_t buf[16];
    uint32_t icon;
} ExtIconEntry;

typedef struct {
    const uint8_t *base;
    size_t len;
    wchar_t *path;
    uint32_t icon_px;
    AppItem *apps;
    size_t n_apps;
    ByteBuf names8;
    ExtIconEntry *exts;
    size_t n_exts;
    uint32_t folder_icon;
    uint32_t file_icon;
    size_t strings_off;
    size_t icons_off;
    uint32_t n_icons;
} AppsCache;

AppsCache *apps_cache_open(const wchar_t *path);
void apps_cache_free(AppsCache *ac);
const uint16_t *apps_name16(const AppsCache *ac, size_t i, uint32_t *len);
const uint8_t *apps_name8(const AppsCache *ac, size_t i, uint32_t *len);
const uint16_t *apps_launch16(const AppsCache *ac, size_t i, uint32_t *len);
const uint32_t *apps_icon(const AppsCache *ac, uint32_t idx);
uint32_t apps_ext_icon(const AppsCache *ac, const uint8_t *ext, size_t elen);
bool apps_newest_cache(WBuf *out);
void apps_prune_caches(const wchar_t *keep);
struct FileIndex;
bool apps_new_cache_path(WBuf *out);
void apps_build_exts_arg(const struct FileIndex *fi, WBuf *out);

typedef struct {
    uint32_t name_off;
    uint32_t parent;
    uint16_t name_len;
    uint16_t meta;
    uint32_t mask;
} FileEntry;

typedef struct FileIndex {
    volatile LONG refcount;
    ByteBuf names;
    FileEntry *entries;
    size_t n_entries;
    wchar_t **roots;
    size_t *root_lens;
    size_t n_roots;
} FileIndex;

uint32_t fi_char_mask(const uint8_t *s, size_t len);
void fi_release(FileIndex *fi);
const uint8_t *fi_name(const FileIndex *fi, size_t i, uint16_t *len);
uint32_t fi_depth(const FileIndex *fi, size_t i);
void fi_full_path(const FileIndex *fi, size_t i, WBuf *out);
const uint8_t *fi_ext(const FileIndex *fi, size_t i, size_t *elen);

typedef struct {
    SRWLOCK lock;
    FileIndex *current;
    volatile LONG dirty;
    volatile LONG apps_dirty;
    volatile LONG scanning;
    volatile LONG stop;
    HANDLE rescan_evt;
    HANDLE stop_evt;
    HANDLE thread;
} Indexer;

Indexer *indexer_spawn(HWND notify_hwnd, const Config *cfg);
void indexer_poke(Indexer *ix);
FileIndex *indexer_get(Indexer *ix);
void indexer_destroy(Indexer *ix);

typedef struct {
    uint32_t off;
    uint16_t len;
    uint32_t count;
    uint64_t last;
} HistRec;

typedef struct {
    ByteBuf pool;
    HistRec *recs;
    size_t n_recs;
    size_t cap_recs;
    ByteBuf name_pool;
    uint32_t *name_offs;
    uint16_t *name_lens;
    size_t n_names;
    wchar_t *path;
} History;

void history_load(History *h);
void history_free(History *h);
bool history_knows_name(const History *h, const uint8_t *name, size_t len);
int32_t history_boost(const History *h, const uint16_t *target, size_t len, uint64_t now);
void history_bump(History *h, const uint16_t *target, size_t len);

typedef enum {
    FAV_APP = 0,
    FAV_COMMAND = 1,
    FAV_FILE = 2,
    FAV_FOLDER = 3,
    FAV_URL = 4,
    FAV_RUN = 5
} FavKind;

typedef struct {
    FavKind kind;
    uint32_t off;
    uint32_t len;
} FavRec;

typedef struct {
    ByteBuf pool;
    FavRec *items;
    size_t n_items;
    size_t cap_items;
    wchar_t *path;
} Favorites;

void favorites_load(Favorites *f);
void favorites_free(Favorites *f);
int favorites_rank(const Favorites *f, FavKind kind, const uint16_t *target, size_t len);
bool favorites_toggle(Favorites *f, FavKind kind, const uint16_t *target, size_t len);

typedef enum {
    KIND_APP = 0,
    KIND_FILE = 1,
    KIND_FOLDER = 2,
    KIND_COMMAND = 3,
    KIND_URL = 4,
    KIND_RUN = 5
} ItemKind;

static inline FavKind item_to_fav(ItemKind k) {
    switch (k) {
        case KIND_APP: return FAV_APP;
        case KIND_COMMAND: return FAV_COMMAND;
        case KIND_FILE: return FAV_FILE;
        case KIND_FOLDER: return FAV_FOLDER;
        case KIND_URL: return FAV_URL;
        case KIND_RUN: return FAV_RUN;
    }
    return FAV_APP;
}

typedef struct {
    ItemKind kind;
    uint16_t *title;
    size_t title_len;
    uint16_t *target;
    size_t target_len;
    uint32_t icon_idx;
    uint16_t glyph;
    bool favorited;
    int fav_rank;
    int32_t score;
} ResultItem;

typedef struct {
    ResultItem *items;
    size_t len;
    size_t cap;
} ResultList;

void result_list_free(ResultList *rl);
bool detect_url(const char *raw, ByteBuf *out);
bool detect_run(const char *raw, ByteBuf *out);
void url_encode(const char *s, ByteBuf *out);

typedef struct {
    const AppsCache *apps;
    const FileIndex *files;
    const History *history;
    const Favorites *favorites;
    const Config *cfg;
    size_t max_rows;
} SearchCtx;

void search_run(const uint16_t *query, size_t qlen, const SearchCtx *cx, ResultList *out);

void hotkey_tap_noop(void);
void hotkey_uninstall(HWND hwnd);
bool hotkey_install(HWND hwnd, const OpenHotkey *hks, size_t n);
bool hotkey_begin_capture(HWND hwnd);

bool ui_signal_running(UINT msg);
void ui_run(int start_mode);

int32_t sh_build_apps_cache(const uint16_t *out_path, int32_t icon_px, const uint16_t *exts);
int32_t sh_open(const uint16_t *target, const uint16_t *verb);
int32_t sh_run(const uint16_t *cmdline, const uint16_t *verb);
int32_t sh_run_elevated_wait(const uint16_t *exe, const uint16_t *params);
int32_t sh_reveal(const uint16_t *target);
int32_t sh_pick_path(int32_t pick_folder, const uint16_t *out_path);
int32_t sh_mark_fullscreen(uint64_t hwnd_val, int32_t is_fs);
int32_t sh_taskbar_start_btn(const uint16_t *dll_path, int32_t hide);
int helper_taskbar(int argc, wchar_t **argv);

#endif
