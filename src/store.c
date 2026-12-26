#include "lyaris.h"
#include <stdlib.h>
#include <string.h>

#define APPS_MAGIC   0x41584449u
#define APPS_VERSION 3u

static inline bool read_u32(const uint8_t *base, size_t len, size_t off, uint32_t *out) {
    if (off + 4 > len) return false;
    memcpy(out, base + off, 4);
    return true;
}

static int cmp_ext_entry(const void *a, const void *b) {
    const ExtIconEntry *ea = (const ExtIconEntry *)a;
    const ExtIconEntry *eb = (const ExtIconEntry *)b;
    size_t ml = ea->len < eb->len ? ea->len : eb->len;
    int r = memcmp(ea->buf, eb->buf, ml);
    if (r != 0) return r;
    return (int)ea->len - (int)eb->len;
}

const uint16_t *apps_str16(const AppsCache *ac, uint32_t off, uint32_t len, uint32_t *out_len) {
    size_t start = ac->strings_off + (size_t)off * 2;
    size_t end = start + (size_t)len * 2;
    if (end > ac->icons_off || end > ac->len) {
        *out_len = 0;
        return (const uint16_t *)L"";
    }
    *out_len = len;
    return (const uint16_t *)(ac->base + start);
}

const uint16_t *apps_name16(const AppsCache *ac, size_t i, uint32_t *len) {
    return apps_str16(ac, ac->apps[i].name16_off, ac->apps[i].name16_len, len);
}

const uint8_t *apps_name8(const AppsCache *ac, size_t i, uint32_t *len) {
    *len = ac->apps[i].name8_len;
    return ac->names8.data + ac->apps[i].name8_off;
}

const uint16_t *apps_launch16(const AppsCache *ac, size_t i, uint32_t *len) {
    return apps_str16(ac, ac->apps[i].launch16_off, ac->apps[i].launch16_len, len);
}

const uint32_t *apps_icon(const AppsCache *ac, uint32_t idx) {
    if (idx >= ac->n_icons) return NULL;
    size_t sz = (size_t)ac->icon_px * (size_t)ac->icon_px;
    size_t start = ac->icons_off + (size_t)idx * sz * 4;
    if (start + sz * 4 > ac->len) return NULL;
    return (const uint32_t *)(ac->base + start);
}

uint32_t apps_ext_icon(const AppsCache *ac, const uint8_t *ext, size_t elen) {
    if (!ac || elen == 0) return ac ? ac->file_icon : NO_ICON;
    ExtIconEntry key;
    key.len = (uint8_t)(elen > 16 ? 16 : elen);
    for (uint8_t i = 0; i < key.len; i++) {
        uint8_t b = ext[i];
        key.buf[i] = (b >= 'A' && b <= 'Z') ? (uint8_t)(b + 32) : b;
    }
    size_t lo = 0, hi = ac->n_exts;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int cmp = cmp_ext_entry(&ac->exts[mid], &key);
        if (cmp == 0) return ac->exts[mid].icon;
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return ac->file_icon;
}

AppsCache *apps_cache_open(const wchar_t *path) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 32) {
        CloseHandle(file);
        return NULL;
    }
    HANDLE mapping = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!mapping) { CloseHandle(file); return NULL; }
    const uint8_t *base = (const uint8_t *)MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);

    CloseHandle(mapping);
    CloseHandle(file);
    if (!base) return NULL;

    size_t len = (size_t)size.QuadPart;
    uint32_t h[8];
    for (size_t i = 0; i < 8; i++) {
        if (!read_u32(base, len, i * 4, &h[i])) { UnmapViewOfFile(base); return NULL; }
    }
    uint32_t icon_px = h[2], n_apps = h[3], n_exts = h[4];
    size_t strings_off = h[5], icons_off = h[6];
    uint32_t n_icons = h[7];
    if (h[0] != APPS_MAGIC || h[1] != APPS_VERSION || icon_px == 0 || icon_px > 256 ||
        strings_off > icons_off || icons_off > len ||
        32ULL + (uint64_t)n_apps * 20ULL + (uint64_t)n_exts * 12ULL > strings_off ||
        (uint64_t)icons_off + (uint64_t)n_icons * ((uint64_t)icon_px * icon_px * 4ULL) > len) {
        UnmapViewOfFile(base);
        return NULL;
    }

    AppsCache *ac = (AppsCache *)calloc(1, sizeof(AppsCache));
    if (!ac) { UnmapViewOfFile(base); return NULL; }
    ac->base = base;
    ac->len = len;
    ac->path = xwcsdup_n((const uint16_t *)path, wcslen(path));
    ac->icon_px = icon_px;
    ac->folder_icon = NO_ICON;
    ac->file_icon = NO_ICON;
    ac->strings_off = strings_off;
    ac->icons_off = icons_off;
    ac->n_icons = n_icons;

    if (n_apps > 0) {
        ac->apps = (AppItem *)malloc(n_apps * sizeof(AppItem));
        if (!ac->apps) { apps_cache_free(ac); return NULL; }
        bb_reserve(&ac->names8, (size_t)n_apps * 20);
        for (uint32_t i = 0; i < n_apps; i++) {
            size_t o = 32 + (size_t)i * 20;
            uint32_t no = 0, nl = 0, lo = 0, ll = 0, icon = NO_ICON;
            read_u32(base, len, o, &no);
            read_u32(base, len, o + 4, &nl);
            read_u32(base, len, o + 8, &lo);
            read_u32(base, len, o + 12, &ll);
            read_u32(base, len, o + 16, &icon);
            uint32_t s16len = 0;
            const uint16_t *s16 = apps_str16(ac, no, nl, &s16len);
            uint32_t off8 = (uint32_t)ac->names8.len;
            wtf8_push(&ac->names8, s16, s16len);
            ac->apps[i] = (AppItem){ off8, (uint32_t)(ac->names8.len - off8), no, nl, lo, ll, icon };
        }
        ac->n_apps = n_apps;
        bb_shrink(&ac->names8);
    }

    if (n_exts > 0) {
        ac->exts = (ExtIconEntry *)malloc(n_exts * sizeof(ExtIconEntry));
        if (!ac->exts) { apps_cache_free(ac); return NULL; }
        size_t out_n = 0;
        for (uint32_t i = 0; i < n_exts; i++) {
            size_t o = 32 + (size_t)n_apps * 20 + (size_t)i * 12;
            uint32_t eo = 0, el = 0, icon = NO_ICON;
            read_u32(base, len, o, &eo);
            read_u32(base, len, o + 4, &el);
            read_u32(base, len, o + 8, &icon);
            uint32_t rlen = 0;
            const uint16_t *raw = apps_str16(ac, eo, el, &rlen);
            if (rlen == 1 && raw[0] == L'/') {
                ac->folder_icon = icon;
            } else if (rlen == 0) {
                ac->file_icon = icon;
            } else {
                ExtIconEntry e;
                e.len = (uint8_t)(rlen > 16 ? 16 : rlen);
                for (uint8_t k = 0; k < e.len; k++) {
                    uint8_t b = (uint8_t)raw[k];
                    e.buf[k] = (b >= 'A' && b <= 'Z') ? (uint8_t)(b + 32) : b;
                }
                e.icon = icon;
                ac->exts[out_n++] = e;
            }
        }
        if (out_n > 1) {
            qsort(ac->exts, out_n, sizeof(ExtIconEntry), cmp_ext_entry);
            size_t w = 1;
            for (size_t i = 1; i < out_n; i++) {
                if (cmp_ext_entry(&ac->exts[i], &ac->exts[w - 1]) != 0) {
                    ac->exts[w++] = ac->exts[i];
                }
            }
            out_n = w;
        }
        ac->n_exts = out_n;
        if (out_n > 0) {
            ExtIconEntry *sh = (ExtIconEntry *)realloc(ac->exts, out_n * sizeof(ExtIconEntry));
            if (sh) ac->exts = sh;
        } else {
            free(ac->exts);
            ac->exts = NULL;
        }
    }
    return ac;
}

void apps_cache_free(AppsCache *ac) {
    if (!ac) return;
    if (ac->base) UnmapViewOfFile(ac->base);
    free(ac->path);
    free(ac->apps);
    bb_free(&ac->names8);
    free(ac->exts);
    free(ac);
}

bool apps_newest_cache(WBuf *out) {
    WBuf dir = {0}, pat = {0};
    if (!local_dir(&dir)) return false;
    wb_push_slice(&pat, dir.data, dir.len);
    wb_push_wstr(&pat, L"\\apps-*.bin");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((const wchar_t *)pat.data, &fd);
    wchar_t best[MAX_PATH] = {0};
    uint64_t best_mt = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            uint64_t mt = ((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
            if (!best[0] || mt > best_mt || (mt == best_mt && wcscmp(fd.cFileName, best) > 0)) {
                best_mt = mt;
                wcsncpy(best, fd.cFileName, MAX_PATH - 1);
                best[MAX_PATH - 1] = 0;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    wb_free(&pat);
    bool ok = false;
    if (best[0]) {
        wb_push_slice(out, dir.data, dir.len);
        wb_push_char(out, L'\\');
        wb_push_wstr(out, best);
        ok = true;
    }
    wb_free(&dir);
    return ok;
}

void apps_prune_caches(const wchar_t *keep) {
    WBuf dir = {0}, pat = {0};
    if (!local_dir(&dir)) return;
    wb_push_slice(&pat, dir.data, dir.len);
    wb_push_wstr(&pat, L"\\apps-*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((const wchar_t *)pat.data, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            size_t n = wcslen(fd.cFileName);
            bool match = (n > 4 && (_wcsicmp(fd.cFileName + n - 4, L".bin") == 0 ||
                                    _wcsicmp(fd.cFileName + n - 4, L".tmp") == 0));
            if (match) {
                WBuf full = {0};
                wb_push_slice(&full, dir.data, dir.len);
                wb_push_char(&full, L'\\');
                wb_push_wstr(&full, fd.cFileName);
                if (_wcsicmp((const wchar_t *)full.data, keep) != 0) {
                    DeleteFileW((const wchar_t *)full.data);
                }
                wb_free(&full);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    wb_free(&pat);
    wb_free(&dir);
}

bool apps_new_cache_path(WBuf *out) {
    WBuf dir = {0};
    if (!local_dir(&dir)) return false;
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    uint64_t ticks = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    static uint64_t last_ticks = 0;
    if (ticks <= last_ticks) ticks = last_ticks + 1ULL;
    last_ticks = ticks;
    wchar_t num[24];
    fmt_u64_w(num, ticks, 20);
    bool ok = wb_push_slice(out, dir.data, dir.len) &&
              wb_push_wstr(out, L"\\apps-") &&
              wb_push_wstr(out, num) &&
              wb_push_wstr(out, L".bin");
    wb_free(&dir);
    return ok;
}

static const char kBaseExts[] =
    "|txt|pdf|doc|docx|xls|xlsx|ppt|pptx|csv|rtf|md|json|xml|"
    "html|htm|png|jpg|jpeg|gif|bmp|svg|webp|heic|ico|mp3|wav|"
    "flac|m4a|ogg|mp4|mkv|mov|avi|webm|zip|rar|7z|tar|gz|"
    "exe|msi|lnk|url|bat|cmd|ps1|py|js|ts|rs|c|h|cpp|"
    "cs|java|go|css|iso|psd|ai|blend|epub|torrent|ttf|otf|";

typedef struct { uint8_t b[10]; uint8_t len; } ShortExt;
typedef struct { uint32_t count; ShortExt ext; } ExtCount;

static int cmp_short_ext(const void *a, const void *b) {
    const ShortExt *ea = (const ShortExt *)a, *eb = (const ShortExt *)b;
    size_t ml = ea->len < eb->len ? ea->len : eb->len;
    int r = memcmp(ea->b, eb->b, ml);
    return r != 0 ? r : (int)ea->len - (int)eb->len;
}

static int cmp_ext_count_desc(const void *a, const void *b) {
    const ExtCount *ea = (const ExtCount *)a, *eb = (const ExtCount *)b;
    return (ea->count < eb->count) ? 1 : (ea->count > eb->count ? -1 : 0);
}

void apps_build_exts_arg(const FileIndex *fi, WBuf *out) {
    ByteBuf joined = {0};
    bb_push_bytes(&joined, kBaseExts + 1, sizeof(kBaseExts) - 3);
    if (fi && fi->n_entries > 0) {
        size_t cap = fi->n_entries < 256 ? 256 : fi->n_entries;
        ShortExt *arr = (ShortExt *)malloc(cap * sizeof(ShortExt));
        size_t n = 0;
        if (arr) {
            for (size_t i = 0; i < fi->n_entries; i++) {
                size_t el = 0;
                const uint8_t *e = fi_ext(fi, i, &el);
                if (el == 0 || el > 10) continue;
                bool ok = true;
                ShortExt se;
                se.len = (uint8_t)el;
                for (size_t k = 0; k < el; k++) {
                    uint8_t c = e[k];
                    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) se.b[k] = c;
                    else if (c >= 'A' && c <= 'Z') se.b[k] = (uint8_t)(c + 32);
                    else { ok = false; break; }
                }
                if (ok) arr[n++] = se;
            }
            if (n > 0) {
                qsort(arr, n, sizeof(ShortExt), cmp_short_ext);
                ExtCount *counts = (ExtCount *)malloc(n * sizeof(ExtCount));
                size_t nc = 0;
                if (counts) {
                    size_t i = 0;
                    while (i < n) {
                        size_t j = i + 1;
                        while (j < n && cmp_short_ext(&arr[j], &arr[i]) == 0) j++;
                        counts[nc++] = (ExtCount){ (uint32_t)(j - i), arr[i] };
                        i = j;
                    }
                    qsort(counts, nc, sizeof(ExtCount), cmp_ext_count_desc);
                    size_t take = nc > 160 ? 160 : nc;
                    for (size_t k = 0; k < take; k++) {
                        char probe[14];
                        probe[0] = '|';
                        memcpy(probe + 1, counts[k].ext.b, counts[k].ext.len);
                        probe[1 + counts[k].ext.len] = '|';
                        probe[2 + counts[k].ext.len] = 0;
                        if (!strstr(kBaseExts, probe)) {
                            bb_push_byte(&joined, '|');
                            bb_push_bytes(&joined, counts[k].ext.b, counts[k].ext.len);
                        }
                    }
                    free(counts);
                }
            }
            free(arr);
        }
    }
    utf8_to_wbuf((const char *)joined.data, joined.len, out);
    bb_free(&joined);
}

#define ROOT_BIT  0x80000000u
#define MAX_DEPTH 10u
#define MAX_CHAIN (MAX_DEPTH + 2u)
#ifndef IO_REPARSE_TAG_MOUNT_POINT
#define IO_REPARSE_TAG_MOUNT_POINT 0xA0000003u
#endif
#ifndef IO_REPARSE_TAG_SYMLINK
#define IO_REPARSE_TAG_SYMLINK 0xA000000Cu
#endif
#ifndef IO_REPARSE_TAG_GLOBAL_REPARSE
#define IO_REPARSE_TAG_GLOBAL_REPARSE 0xA0000019u
#endif

uint32_t fi_char_mask(const uint8_t *s, size_t len) {
    uint32_t m = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = s[i];
        if (b >= 'a' && b <= 'z') m |= 1u << (b - 'a');
        else if (b >= 'A' && b <= 'Z') m |= 1u << (b - 'A');
        else if (b >= '0' && b <= '9') m |= 1u << 26;
        else if (b == '.') m |= 1u << 27;
        else if (b == ' ') {  }
        else if (b < 0x80) m |= 1u << 28;
        else m |= 1u << 29;
    }
    return m;
}

void fi_release(FileIndex *fi) {
    if (!fi) return;
    if (InterlockedDecrement(&fi->refcount) == 0) {
        bb_free(&fi->names);
        free(fi->entries);
        for (size_t i = 0; i < fi->n_roots; i++) free(fi->roots[i]);
        free(fi->roots);
        free(fi->root_lens);
        free(fi);
    }
}

const uint8_t *fi_name(const FileIndex *fi, size_t i, uint16_t *len) {
    *len = fi->entries[i].name_len;
    return fi->names.data + fi->entries[i].name_off;
}

uint32_t fi_depth(const FileIndex *fi, size_t i) {
    uint32_t d = 0;
    uint32_t p = fi->entries[i].parent;
    while ((p & ROOT_BIT) == 0) {
        d++;
        p = fi->entries[p].parent;
    }
    return d;
}

void fi_full_path(const FileIndex *fi, size_t i, WBuf *out) {
    size_t chain[MAX_CHAIN];
    chain[0] = i;
    size_t len = 1;
    uint32_t p = fi->entries[i].parent;
    while ((p & ROOT_BIT) == 0 && len < MAX_CHAIN) {
        chain[len++] = p;
        p = fi->entries[p].parent;
    }
    if ((p & ROOT_BIT) != 0) {
        size_t root = (size_t)(p & ~ROOT_BIT);
        if (root < fi->n_roots) {
            wb_push_slice(out, (const uint16_t *)fi->roots[root], fi->root_lens[root]);
        }
    }
    for (size_t k = len; k > 0; k--) {
        if (out->len == 0 || out->data[out->len - 1] != L'\\') wb_push_char(out, L'\\');
        uint16_t nl = 0;
        const uint8_t *nm = fi_name(fi, chain[k - 1], &nl);
        wtf8_decode(nm, nl, out);
    }
}

const uint8_t *fi_ext(const FileIndex *fi, size_t i, size_t *elen) {
    if (fi->entries[i].meta & DIR_BIT) { *elen = 0; return NULL; }
    uint16_t nl = 0;
    const uint8_t *n = fi_name(fi, i, &nl);
    for (size_t p = nl; p > 0; p--) {
        if (n[p - 1] == '.') {
            if (p > 1 && nl - (p - 1) <= 16) {
                *elen = nl - p;
                return n + p;
            }
            break;
        }
    }
    *elen = 0;
    return NULL;
}

static bool skip_dir_w(const wchar_t *name, size_t n) {
    static const char *const kSkip[] = {
        "node_modules", "__pycache__", "target", "site-packages", "bower_components",
        "$recycle.bin", "appdata", "venv", "obj"
    };
    if (n > 16) return false;
    char buf[18];
    for (size_t i = 0; i < n; i++) {
        if (name[i] >= 0x80) return false;
        uint8_t c = (uint8_t)name[i];
        buf[i] = (char)((c >= 'A' && c <= 'Z') ? (c + 32) : c);
    }
    buf[n] = 0;
    for (size_t i = 0; i < sizeof(kSkip) / sizeof(kSkip[0]); i++) {
        if (strcmp(buf, kSkip[i]) == 0) return true;
    }
    return false;
}

static uint16_t filetime_days(FILETIME ft) {
    uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    uint64_t d = t / 864000000000ULL;
    d = d > 145731ULL ? d - 145731ULL : 0;
    return (uint16_t)(d > 0x7FFFULL ? 0x7FFFULL : d);
}

typedef struct {
    uint32_t parent;
    wchar_t *dir;
    size_t dir_len;
    uint8_t depth;
} ScanJob;

static FileIndex *fi_scan(wchar_t *const *roots, const size_t *root_lens, size_t n_roots, size_t max_files, const volatile LONG *stop) {
    FileIndex *fi = (FileIndex *)calloc(1, sizeof(FileIndex));
    if (!fi) return NULL;
    fi->refcount = 1;
    if (n_roots > 0) {
        fi->roots = (wchar_t **)calloc(n_roots, sizeof(wchar_t *));
        fi->root_lens = (size_t *)calloc(n_roots, sizeof(size_t));
        if (!fi->roots || !fi->root_lens) { fi_release(fi); return NULL; }
        fi->n_roots = n_roots;
        for (size_t i = 0; i < n_roots; i++) {
            fi->roots[i] = xwcsdup_n((const uint16_t *)roots[i], root_lens[i]);
            fi->root_lens[i] = fi->roots[i] ? root_lens[i] : 0;
        }
    }

    bb_reserve(&fi->names, 64 * 1024);
    size_t ecap = max_files < 4096 ? max_files : 4096;
    if (ecap == 0) ecap = 1;
    fi->entries = (FileEntry *)malloc(ecap * sizeof(FileEntry));
    if (!fi->entries) { fi_release(fi); return NULL; }

    size_t qcap = n_roots + 64, qhead = 0, qtail = 0;
    ScanJob *queue = (ScanJob *)malloc(qcap * sizeof(ScanJob));
    if (!queue) { fi_release(fi); return NULL; }
    for (size_t i = 0; i < n_roots; i++) {
        wchar_t *d = xwcsdup_n((const uint16_t *)roots[i], root_lens[i]);
        if (d) queue[qtail++] = (ScanJob){ ROOT_BIT | (uint32_t)i, d, root_lens[i], 0 };
    }

    WIN32_FIND_DATAW fd;
    WBuf pat = {0};
    bool hit_max = false;
    bool aborted = false;

    while (qhead < qtail && !hit_max) {
        if (stop && *stop) { aborted = true; break; }
        ScanJob job = queue[qhead++];
        pat.len = 0;
        bool has_ext = (job.dir_len >= 4 && job.dir[0] == L'\\' && job.dir[1] == L'\\' &&
                        job.dir[2] == L'?' && job.dir[3] == L'\\');
        if (job.dir_len >= 240 && !has_ext) {
            if (job.dir_len >= 2 && job.dir[0] == L'\\' && job.dir[1] == L'\\') {
                wb_push_wstr(&pat, L"\\\\?\\UNC\\");
                wb_push_slice(&pat, (const uint16_t *)(job.dir + 2), job.dir_len - 2);
            } else if (job.dir_len >= 2 && job.dir[1] == L':') {
                wb_push_wstr(&pat, L"\\\\?\\");
                wb_push_slice(&pat, (const uint16_t *)job.dir, job.dir_len);
            } else {
                wb_push_slice(&pat, (const uint16_t *)job.dir, job.dir_len);
            }
            for (size_t i = 0; i < pat.len; i++) if (pat.data[i] == L'/') pat.data[i] = L'\\';
        } else {
            wb_push_slice(&pat, (const uint16_t *)job.dir, job.dir_len);
        }
        bool trailing_bs = (pat.len > 0 && pat.data[pat.len - 1] == L'\\');
        wb_push_wstr(&pat, trailing_bs ? L"*" : L"\\*");
        HANDLE h = FindFirstFileExW((const wchar_t *)pat.data, FindExInfoBasic, &fd,
                                    FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (stop && *stop) { aborted = true; break; }
                size_t n = wcslen(fd.cFileName);
                DWORD attr = fd.dwFileAttributes;
                bool dot = (n > 0 && fd.cFileName[0] == L'.');
                bool office_tmp = (n >= 2 && fd.cFileName[0] == L'~' && fd.cFileName[1] == L'$');
                bool hidden = (attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
                bool is_dir = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
                if (!dot && !office_tmp && !hidden && n > 0 && !(is_dir && skip_dir_w(fd.cFileName, n))) {
                    size_t off = fi->names.len;
                    wtf8_push(&fi->names, (const uint16_t *)fd.cFileName, n);
                    size_t len = fi->names.len - off;
                    if (len > 0xFFFFu) len = 0xFFFFu;
                    if (fi->n_entries == ecap) {
                        size_t nec = ecap * 2;
                        if (nec > max_files) nec = max_files;
                        FileEntry *ne = (FileEntry *)realloc(fi->entries, nec * sizeof(FileEntry));
                        if (!ne) { hit_max = true; break; }
                        fi->entries = ne;
                        ecap = nec;
                    }
                    uint32_t idx = (uint32_t)fi->n_entries;
                    fi->entries[fi->n_entries++] = (FileEntry){
                        (uint32_t)off,
                        job.parent,
                        (uint16_t)len,
                        (uint16_t)(filetime_days(fd.ftLastWriteTime) | (is_dir ? DIR_BIT : 0)),
                        fi_char_mask(fi->names.data + off, len)
                    };
                    bool skip_reparse = (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0 &&
                                        (fd.dwReserved0 == IO_REPARSE_TAG_SYMLINK ||
                                         fd.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT ||
                                         fd.dwReserved0 == IO_REPARSE_TAG_GLOBAL_REPARSE);
                    if (is_dir && job.depth < MAX_DEPTH && !skip_reparse) {
                        if (qtail == qcap) {

                            if (qhead > qcap / 2) {
                                size_t rem = qtail - qhead;
                                memmove(queue, queue + qhead, rem * sizeof(ScanJob));
                                qhead = 0;
                                qtail = rem;
                            } else {
                                size_t ncap = qcap * 2;
                                ScanJob *nq = (ScanJob *)realloc(queue, ncap * sizeof(ScanJob));
                                if (nq) { queue = nq; qcap = ncap; }
                            }
                        }
                        if (qtail < qcap) {
                            bool need_bs = (job.dir_len == 0 || job.dir[job.dir_len - 1] != L'\\');
                            size_t slen = job.dir_len + (need_bs ? 1 : 0) + n;
                            wchar_t *sub = (wchar_t *)malloc((slen + 1) * sizeof(wchar_t));
                            if (sub) {
                                memcpy(sub, job.dir, job.dir_len * sizeof(wchar_t));
                                size_t coff = job.dir_len;
                                if (need_bs) sub[coff++] = L'\\';
                                memcpy(sub + coff, fd.cFileName, n * sizeof(wchar_t));
                                sub[slen] = 0;
                                queue[qtail++] = (ScanJob){ idx, sub, slen, (uint8_t)(job.depth + 1) };
                            }
                        }
                    }
                    if (fi->n_entries >= max_files) { hit_max = true; break; }
                }
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        free(job.dir);
        if (aborted) break;
    }

    while (qhead < qtail) free(queue[qhead++].dir);
    free(queue);
    wb_free(&pat);

    if (aborted) {
        fi_release(fi);
        return NULL;
    }

    bb_shrink(&fi->names);
    if (fi->n_entries > 0) {
        FileEntry *sh = (FileEntry *)realloc(fi->entries, fi->n_entries * sizeof(FileEntry));
        if (sh) fi->entries = sh;
    } else {
        free(fi->entries);
        fi->entries = NULL;
    }
    return fi;
}

typedef struct {
    Indexer *ix;
    HWND notify_hwnd;
    wchar_t **extra_roots;
    size_t n_extra;
    bool user_folders;
    size_t max_files;
} IndexerInit;

static bool is_dir_w(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

static bool wcs_prefix_dir_ci(const wchar_t *s, size_t slen, const wchar_t *pfx, size_t plen) {
    if (slen < plen) return false;
    if (_wcsnicmp(s, pfx, plen) != 0) return false;
    return slen == plen || (plen > 0 && pfx[plen - 1] == L'\\') || s[plen] == L'\\';
}

static void add_root_dedup(wchar_t ***roots, size_t **lens, size_t *n, size_t *cap, const uint16_t *p, size_t plen) {
    while (plen > 0 && p[plen - 1] == L'\\' && !(plen == 3 && p[1] == L':')) plen--;
    if (plen == 0) return;
    wchar_t *dup = xwcsdup_n(p, plen);
    if (!dup || !is_dir_w(dup)) { free(dup); return; }
    for (size_t i = 0; i < *n; i++) {
        if (wcs_prefix_dir_ci(dup, plen, (*roots)[i], (*lens)[i])) {
            free(dup);
            return;
        }
    }

    size_t w = 0;
    for (size_t i = 0; i < *n; i++) {
        if (wcs_prefix_dir_ci((*roots)[i], (*lens)[i], dup, plen)) {
            free((*roots)[i]);
        } else {
            (*roots)[w] = (*roots)[i];
            (*lens)[w] = (*lens)[i];
            w++;
        }
    }
    *n = w;
    if (*n == *cap) {
        size_t ncap = *cap ? *cap * 2 : 16;
        wchar_t **nr = (wchar_t **)realloc(*roots, ncap * sizeof(wchar_t *));
        if (!nr) { free(dup); return; }
        *roots = nr;
        size_t *nl = (size_t *)realloc(*lens, ncap * sizeof(size_t));
        if (!nl) { free(dup); return; }
        *lens = nl;
        *cap = ncap;
    }
    (*roots)[*n] = dup;
    (*lens)[*n] = plen;
    (*n)++;
}

static void rearm_watch(HANDLE *h, size_t *tag) {
    for (int d = 0; d < 4 && *h && WaitForSingleObject(*h, 0) == WAIT_OBJECT_0; d++) {
        if (!FindNextChangeNotification(*h)) {
            FindCloseChangeNotification(*h);
            *h = NULL;
            *tag = 99;
            return;
        }
    }
}

static DWORD WINAPI indexer_thread(LPVOID param) {
    IndexerInit *init = (IndexerInit *)param;
    Indexer *ix = init->ix;
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);

    static const wchar_t *const kShellVals[] = {
        L"Desktop", L"Personal", L"{374DE290-123F-4565-9164-39C4925E467B}",
        L"My Pictures", L"My Music", L"My Video"
    };
    wchar_t **roots = NULL;
    size_t *root_lens = NULL;
    size_t n_roots = 0, cap_roots = 0;

    if (init->user_folders) {
        const wchar_t *key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders";
        for (size_t i = 0; i < sizeof(kShellVals) / sizeof(kShellVals[0]); i++) {
            WBuf wb = {0};
            if (reg_string(HKEY_CURRENT_USER, key, kShellVals[i], &wb)) {
                add_root_dedup(&roots, &root_lens, &n_roots, &cap_roots, wb.data, wb.len);
            }
            wb_free(&wb);
        }
    }
    for (size_t i = 0; i < init->n_extra; i++) {
        add_root_dedup(&roots, &root_lens, &n_roots, &cap_roots,
                       (const uint16_t *)init->extra_roots[i], wcslen(init->extra_roots[i]));
        free(init->extra_roots[i]);
    }
    free(init->extra_roots);

    wchar_t *menus[2] = { NULL, NULL };
    size_t n_menus = 0;
    const wchar_t *vars[2] = { L"APPDATA", L"ProgramData" };
    for (size_t i = 0; i < 2; i++) {
        wchar_t base[MAX_PATH * 2];
        DWORD n = GetEnvironmentVariableW(vars[i], base, MAX_PATH * 2);
        if (n > 0 && n < MAX_PATH * 2) {
            WBuf mb = {0};
            wb_push_slice(&mb, (const uint16_t *)base, n);
            wb_push_wstr(&mb, L"\\Microsoft\\Windows\\Start Menu\\Programs");
            if (is_dir_w((const wchar_t *)mb.data)) {
                menus[n_menus++] = xwcsdup_n(mb.data, mb.len);
            }
            wb_free(&mb);
        }
    }

    size_t max_h = 2 + n_roots + n_menus;
    if (max_h > MAXIMUM_WAIT_OBJECTS) max_h = MAXIMUM_WAIT_OBJECTS;
    HANDLE *wait_h = (HANDLE *)malloc(max_h * sizeof(HANDLE));
    size_t *wait_tag = (size_t *)malloc(max_h * sizeof(size_t));
    size_t n_wait = 0;
    size_t max_files = init->max_files;
    HWND notify_hwnd = init->notify_hwnd;
    free(init);
    if (!wait_h || !wait_tag) goto exit_thread;
    wait_h[n_wait] = ix->stop_evt;   wait_tag[n_wait++] = 0;
    wait_h[n_wait] = ix->rescan_evt; wait_tag[n_wait++] = 1;

    DWORD filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME;
    for (size_t i = 0; i < n_roots && n_wait < max_h; i++) {
        HANDLE h = FindFirstChangeNotificationW(roots[i], TRUE, filter);
        if (h != INVALID_HANDLE_VALUE) { wait_h[n_wait] = h; wait_tag[n_wait++] = 2; }
    }
    for (size_t i = 0; i < n_menus && n_wait < max_h; i++) {
        HANDLE h = FindFirstChangeNotificationW(menus[i], TRUE, filter);
        if (h != INVALID_HANDLE_VALUE) { wait_h[n_wait] = h; wait_tag[n_wait++] = 3; }
    }

    for (;;) {
        if (ix->stop) goto exit_thread;
        InterlockedExchange(&ix->scanning, 1);
        InterlockedExchange(&ix->dirty, 0);
        for (size_t i = 2; i < n_wait; i++) {
            if (wait_tag[i] == 2) rearm_watch(&wait_h[i], &wait_tag[i]);
        }
        FileIndex *idx = fi_scan(roots, root_lens, n_roots, max_files, &ix->stop);
        if (ix->stop || !idx) {
            fi_release(idx);
            InterlockedExchange(&ix->scanning, 0);
            goto exit_thread;
        }
        AcquireSRWLockExclusive(&ix->lock);
        FileIndex *old = ix->current;
        ix->current = idx;
        ReleaseSRWLockExclusive(&ix->lock);
        fi_release(old);
        InterlockedExchange(&ix->scanning, 0);
        PostMessageW(notify_hwnd, WM_APP_INDEXED, 0, 0);

        bool do_rescan = false;
        while (!do_rescan) {
            bool files_dirty = InterlockedCompareExchange(&ix->dirty, 0, 0) != 0;
            bool apps_dirty = InterlockedCompareExchange(&ix->apps_dirty, 0, 0) != 0;
            if (!apps_dirty) {
                for (size_t i = 2; i < n_wait; i++) {
                    if (wait_tag[i] == 3) rearm_watch(&wait_h[i], &wait_tag[i]);
                }
            }
            HANDLE active_h[MAXIMUM_WAIT_OBJECTS];
            size_t active_map[MAXIMUM_WAIT_OBJECTS];
            DWORD n_active = 0;
            active_h[n_active] = wait_h[0]; active_map[n_active++] = 0;
            active_h[n_active] = wait_h[1]; active_map[n_active++] = 1;
            for (size_t i = 2; i < n_wait && n_active < MAXIMUM_WAIT_OBJECTS; i++) {
                if (!wait_h[i]) continue;
                if (wait_tag[i] == 2 && !files_dirty) {
                    active_h[n_active] = wait_h[i];
                    active_map[n_active++] = i;
                } else if (wait_tag[i] == 3 && !apps_dirty) {
                    active_h[n_active] = wait_h[i];
                    active_map[n_active++] = i;
                }
            }
            DWORD r = WaitForMultipleObjects(n_active, active_h, FALSE, INFINITE);
            if (r >= WAIT_OBJECT_0 + n_active) {
                Sleep(500);
                continue;
            }
            size_t k = active_map[r - WAIT_OBJECT_0];
            if (wait_tag[k] == 0) goto exit_thread;
            if (wait_tag[k] == 1) {
                if (InterlockedCompareExchange(&ix->dirty, 0, 0) != 0) do_rescan = true;
            } else if (wait_tag[k] == 2) {
                InterlockedExchange(&ix->dirty, 1);
            } else if (wait_tag[k] == 3) {
                InterlockedExchange(&ix->apps_dirty, 1);
            }
        }
    }

exit_thread:
    for (size_t i = 2; i < n_wait; i++) {
        if (wait_h[i]) FindCloseChangeNotification(wait_h[i]);
    }
    free(wait_h);
    free(wait_tag);
    for (size_t i = 0; i < n_roots; i++) free(roots[i]);
    free(roots);
    free(root_lens);
    for (size_t i = 0; i < n_menus; i++) free(menus[i]);
    return 0;
}

Indexer *indexer_spawn(HWND notify_hwnd, const Config *cfg) {
    Indexer *ix = (Indexer *)calloc(1, sizeof(Indexer));
    if (!ix) return NULL;
    InitializeSRWLock(&ix->lock);
    ix->dirty = 1;
    ix->rescan_evt = CreateEventW(NULL, FALSE, FALSE, NULL);
    ix->stop_evt = CreateEventW(NULL, TRUE, FALSE, NULL);
    IndexerInit *init = (IndexerInit *)calloc(1, sizeof(IndexerInit));
    if (!ix->rescan_evt || !ix->stop_evt || !init) {
        free(init);
        if (ix->rescan_evt) CloseHandle(ix->rescan_evt);
        if (ix->stop_evt) CloseHandle(ix->stop_evt);
        free(ix);
        return NULL;
    }
    init->ix = ix;
    init->notify_hwnd = notify_hwnd;
    init->user_folders = cfg->index_user_folders;
    init->max_files = cfg->max_files;
    if (cfg->n_extra_roots > 0) {
        init->extra_roots = (wchar_t **)malloc(cfg->n_extra_roots * sizeof(wchar_t *));
        if (init->extra_roots) {
            for (size_t i = 0; i < cfg->n_extra_roots; i++) {
                wchar_t *d = xwcsdup_n((const uint16_t *)cfg->extra_roots[i], wcslen(cfg->extra_roots[i]));
                if (d) init->extra_roots[init->n_extra++] = d;
            }
        }
    }
    ix->thread = CreateThread(NULL, 256 * 1024, indexer_thread, init, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!ix->thread) {
        for (size_t i = 0; i < init->n_extra; i++) free(init->extra_roots[i]);
        free(init->extra_roots);
        free(init);
        CloseHandle(ix->rescan_evt);
        CloseHandle(ix->stop_evt);
        free(ix);
        return NULL;
    }
    return ix;
}

void indexer_poke(Indexer *ix) {
    if (!ix) return;
    if (InterlockedCompareExchange(&ix->dirty, 0, 0) != 0 &&
        InterlockedCompareExchange(&ix->scanning, 0, 0) == 0) {
        SetEvent(ix->rescan_evt);
    }
}

FileIndex *indexer_get(Indexer *ix) {
    if (!ix) return NULL;
    AcquireSRWLockShared(&ix->lock);
    FileIndex *fi = ix->current;
    if (fi) InterlockedIncrement(&fi->refcount);
    ReleaseSRWLockShared(&ix->lock);
    return fi;
}

void indexer_destroy(Indexer *ix) {
    if (!ix) return;
    InterlockedExchange(&ix->stop, 1);
    SetEvent(ix->stop_evt);
    if (ix->thread) {
        WaitForSingleObject(ix->thread, INFINITE);
        CloseHandle(ix->thread);
    }
    CloseHandle(ix->rescan_evt);
    CloseHandle(ix->stop_evt);
    fi_release(ix->current);
    free(ix);
}

#define HIST_MAX_ENTRIES 800

static const ByteBuf *g_hist_sort_pool = NULL;

static int cmp_bytes(const uint8_t *a, size_t alen, const uint8_t *b, size_t blen) {
    size_t ml = alen < blen ? alen : blen;
    int r = ml ? memcmp(a, b, ml) : 0;
    if (r != 0) return r;
    return alen < blen ? -1 : (alen > blen ? 1 : 0);
}

static int cmp_hist_rec(const void *a, const void *b) {
    const HistRec *ra = (const HistRec *)a, *rb = (const HistRec *)b;
    return cmp_bytes(g_hist_sort_pool->data + ra->off, ra->len,
                     g_hist_sort_pool->data + rb->off, rb->len);
}

typedef struct { uint32_t off; uint16_t len; } NameSlice;
static const ByteBuf *g_name_sort_pool = NULL;

static int cmp_name_slice(const void *a, const void *b) {
    const NameSlice *na = (const NameSlice *)a, *nb = (const NameSlice *)b;
    return cmp_bytes(g_name_sort_pool->data + na->off, na->len,
                     g_name_sort_pool->data + nb->off, nb->len);
}

static const uint8_t *last_component(const uint8_t *k, size_t len, size_t *out_len) {
    for (size_t i = len; i > 0; i--) {
        if (k[i - 1] == '\\') {
            *out_len = len - i;
            return k + i;
        }
    }
    *out_len = len;
    return k;
}

static void history_rebuild_names(History *h) {
    bb_free(&h->name_pool);
    free(h->name_offs); h->name_offs = NULL;
    free(h->name_lens); h->name_lens = NULL;
    h->n_names = 0;
    if (h->n_recs == 0) return;

    NameSlice *tmp = (NameSlice *)malloc(h->n_recs * sizeof(NameSlice));
    if (!tmp) return;
    size_t nt = 0;
    for (size_t i = 0; i < h->n_recs; i++) {
        size_t nlen = 0;
        const uint8_t *nm = last_component(h->pool.data + h->recs[i].off, h->recs[i].len, &nlen);
        uint32_t off = (uint32_t)h->name_pool.len;
        if (!bb_push_bytes(&h->name_pool, nm, nlen)) break;
        tmp[nt++] = (NameSlice){ off, (uint16_t)nlen };
    }
    if (nt == 0) { free(tmp); return; }
    g_name_sort_pool = &h->name_pool;
    qsort(tmp, nt, sizeof(NameSlice), cmp_name_slice);
    size_t u = 1;
    for (size_t i = 1; i < nt; i++) {
        if (cmp_name_slice(&tmp[i], &tmp[u - 1]) != 0) tmp[u++] = tmp[i];
    }
    h->name_offs = (uint32_t *)malloc(u * sizeof(uint32_t));
    h->name_lens = (uint16_t *)malloc(u * sizeof(uint16_t));
    if (!h->name_offs || !h->name_lens) {
        free(h->name_offs); h->name_offs = NULL;
        free(h->name_lens); h->name_lens = NULL;
        free(tmp);
        return;
    }
    for (size_t i = 0; i < u; i++) {
        h->name_offs[i] = tmp[i].off;
        h->name_lens[i] = tmp[i].len;
    }
    h->n_names = u;
    free(tmp);
    bb_shrink(&h->name_pool);
}

void history_load(History *h) {
    memset(h, 0, sizeof(*h));
    WBuf path = {0};
    if (!local_dir(&path) || !wb_push_wstr(&path, L"\\history.txt")) { wb_free(&path); return; }
    h->path = xwcsdup_n(path.data, path.len);
    wb_free(&path);

    ByteBuf data = {0};
    if (read_file_all(h->path, &data)) {
        const uint8_t *p = data.data, *end = data.data + data.len;
        while (p < end) {
            const uint8_t *nl = (const uint8_t *)memchr(p, '\n', (size_t)(end - p));
            size_t llen = nl ? (size_t)(nl - p) : (size_t)(end - p);
            if (llen > 0 && p[llen - 1] == '\r') llen--;
            const uint8_t *t1 = (const uint8_t *)memchr(p, '\t', llen);
            const uint8_t *t2 = t1 ? (const uint8_t *)memchr(t1 + 1, '\t', (size_t)(p + llen - (t1 + 1))) : NULL;
            if (t1 && t2) {
                char cbuf[32], tbuf[32];
                size_t cl = (size_t)(t1 - p), tl = (size_t)(t2 - (t1 + 1));
                size_t kl = (size_t)(p + llen - (t2 + 1));
                if (cl > 0 && cl < sizeof(cbuf) && tl > 0 && tl < sizeof(tbuf) && kl > 0 && kl <= 0xFFFFu) {
                    memcpy(cbuf, p, cl); cbuf[cl] = 0;
                    memcpy(tbuf, t1 + 1, tl); tbuf[tl] = 0;
                    uint64_t cnt64 = 0, ts = 0;
                    if (parse_u64(cbuf, &cnt64) && parse_u64(tbuf, &ts) && cnt64 > 0) {
                        uint32_t cnt = cnt64 > 0xFFFFFFFFULL ? 0xFFFFFFFFu : (uint32_t)cnt64;
                        if (h->n_recs == h->cap_recs) {
                            size_t nc = h->cap_recs ? h->cap_recs * 2 : 32;
                            HistRec *nr = (HistRec *)realloc(h->recs, nc * sizeof(HistRec));
                            if (!nr) break;
                            h->recs = nr;
                            h->cap_recs = nc;
                        }
                        uint32_t off = (uint32_t)h->pool.len;
                        if (!bb_push_bytes(&h->pool, t2 + 1, kl)) break;
                        h->recs[h->n_recs++] = (HistRec){ off, (uint16_t)kl, cnt, ts };
                    }
                }
            }
            p = nl ? nl + 1 : end;
        }
        if (h->n_recs > 1) {
            g_hist_sort_pool = &h->pool;
            qsort(h->recs, h->n_recs, sizeof(HistRec), cmp_hist_rec);
            size_t w = 1;
            for (size_t i = 1; i < h->n_recs; i++) {
                if (cmp_hist_rec(&h->recs[i], &h->recs[w - 1]) == 0) {
                    if (h->recs[i].count > h->recs[w - 1].count) h->recs[w - 1].count = h->recs[i].count;
                    if (h->recs[i].last > h->recs[w - 1].last) h->recs[w - 1].last = h->recs[i].last;
                } else {
                    h->recs[w++] = h->recs[i];
                }
            }
            h->n_recs = w;
        }
        bb_shrink(&h->pool);
        if (h->n_recs > 0 && h->cap_recs > h->n_recs) {
            HistRec *sh = (HistRec *)realloc(h->recs, h->n_recs * sizeof(HistRec));
            if (sh) { h->recs = sh; h->cap_recs = h->n_recs; }
        }
        history_rebuild_names(h);
    }
    bb_free(&data);
}

void history_free(History *h) {
    bb_free(&h->pool);
    free(h->recs);
    bb_free(&h->name_pool);
    free(h->name_offs);
    free(h->name_lens);
    free(h->path);
    memset(h, 0, sizeof(*h));
}

bool history_knows_name(const History *h, const uint8_t *name, size_t len) {
    size_t lo = 0, hi = h->n_names;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int cmp = cmp_bytes(h->name_pool.data + h->name_offs[mid], h->name_lens[mid], name, len);
        if (cmp == 0) return true;
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return false;
}

static bool history_find(const History *h, const uint8_t *key, size_t klen, size_t *out_idx) {
    size_t lo = 0, hi = h->n_recs;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int cmp = cmp_bytes(h->pool.data + h->recs[mid].off, h->recs[mid].len, key, klen);
        if (cmp == 0) { *out_idx = mid; return true; }
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    *out_idx = lo;
    return false;
}

int32_t history_boost(const History *h, const uint16_t *target, size_t len, uint64_t now) {
    if (h->n_recs == 0 || len == 0) return 0;
    bool ascii = len <= 256;
    uint8_t sbuf[256];
    for (size_t i = 0; ascii && i < len; i++) {
        if (target[i] >= 0x80) ascii = false;
        else sbuf[i] = (uint8_t)target[i];
    }
    size_t idx = 0;
    bool found;
    if (ascii) {
        found = history_find(h, sbuf, len, &idx);
    } else {
        ByteBuf kb = {0};
        wtf8_push(&kb, target, len);
        found = history_find(h, kb.data, kb.len, &idx);
        bb_free(&kb);
    }
    if (!found) return 0;
    uint32_t count = h->recs[idx].count;
    uint64_t last = h->recs[idx].last;
    uint64_t age_days = (now > last ? now - last : 0) / 86400ULL;
    int32_t recency = age_days == 0 ? 450 : (age_days <= 6 ? 300 : (age_days <= 29 ? 120 : 0));
    return (int32_t)(count > 30 ? 30 : count) * 60 + recency;
}

static void history_save(const History *h) {
    if (!h->path) return;
    ByteBuf out = {0};
    bb_reserve(&out, h->n_recs * 64);
    for (size_t i = 0; i < h->n_recs; i++) {
        char num[24];
        size_t n = fmt_u64(num, h->recs[i].count);
        bb_push_bytes(&out, num, n);
        bb_push_byte(&out, '\t');
        n = fmt_u64(num, h->recs[i].last);
        bb_push_bytes(&out, num, n);
        bb_push_byte(&out, '\t');
        bb_push_bytes(&out, h->pool.data + h->recs[i].off, h->recs[i].len);
        bb_push_byte(&out, '\n');
    }
    write_file_atomic(h->path, out.data, out.len);
    bb_free(&out);
}

typedef struct { uint64_t score; size_t idx; } EvictItem;
static int cmp_evict_asc(const void *a, const void *b) {
    uint64_t sa = ((const EvictItem *)a)->score, sb = ((const EvictItem *)b)->score;
    return sa < sb ? -1 : (sa > sb ? 1 : 0);
}

void history_bump(History *h, const uint16_t *target, size_t len) {
    uint64_t now = now_secs();
    ByteBuf kb = {0};
    wtf8_push(&kb, target, len);
    if (kb.len == 0 || kb.len > 0xFFFFu) { bb_free(&kb); return; }

    size_t idx = 0;
    if (history_find(h, kb.data, kb.len, &idx)) {
        if (h->recs[idx].count < UINT32_MAX) h->recs[idx].count++;
        h->recs[idx].last = now;
    } else {
        if (h->n_recs == h->cap_recs) {
            size_t nc = h->cap_recs ? h->cap_recs * 2 : 32;
            HistRec *nr = (HistRec *)realloc(h->recs, nc * sizeof(HistRec));
            if (!nr) { bb_free(&kb); return; }
            h->recs = nr;
            h->cap_recs = nc;
        }
        uint32_t off = (uint32_t)h->pool.len;
        if (!bb_push_bytes(&h->pool, kb.data, kb.len)) { bb_free(&kb); return; }
        if (idx < h->n_recs) {
            memmove(&h->recs[idx + 1], &h->recs[idx], (h->n_recs - idx) * sizeof(HistRec));
        }
        h->recs[idx] = (HistRec){ off, (uint16_t)kb.len, 1, now };
        h->n_recs++;
        history_rebuild_names(h);
    }
    bb_free(&kb);

    if (h->n_recs > HIST_MAX_ENTRIES) {
        EvictItem *ev = (EvictItem *)malloc(h->n_recs * sizeof(EvictItem));
        bool *drop = (bool *)calloc(h->n_recs, sizeof(bool));
        if (ev && drop) {
            for (size_t i = 0; i < h->n_recs; i++) {
                ev[i] = (EvictItem){ (uint64_t)h->recs[i].count * 86400ULL * 7ULL + h->recs[i].last, i };
            }
            qsort(ev, h->n_recs, sizeof(EvictItem), cmp_evict_asc);
            size_t dn = h->n_recs - HIST_MAX_ENTRIES;
            for (size_t i = 0; i < dn; i++) drop[ev[i].idx] = true;
            ByteBuf new_pool = {0};
            size_t w = 0;
            bool ok_ev = true;
            for (size_t i = 0; i < h->n_recs; i++) {
                if (!drop[i]) {
                    uint32_t off = (uint32_t)new_pool.len;
                    if (!bb_push_bytes(&new_pool, h->pool.data + h->recs[i].off, h->recs[i].len)) {
                        ok_ev = false;
                        break;
                    }
                    h->recs[w] = h->recs[i];
                    h->recs[w].off = off;
                    w++;
                }
            }
            if (ok_ev) {
                h->n_recs = w;
                bb_free(&h->pool);
                h->pool = new_pool;
                history_rebuild_names(h);
            } else {
                bb_free(&new_pool);
            }
        }
        free(ev);
        free(drop);
    }
    history_save(h);
}

static uint8_t fav_tag(FavKind k) {
    static const uint8_t tags[6] = { 'A', 'C', 'F', 'D', 'U', 'R' };
    return (k >= 0 && k < 6) ? tags[k] : 'A';
}

static bool fav_from_tag(uint8_t b, FavKind *out) {
    switch (b) {
        case 'A': *out = FAV_APP; return true;
        case 'C': *out = FAV_COMMAND; return true;
        case 'F': *out = FAV_FILE; return true;
        case 'D': *out = FAV_FOLDER; return true;
        case 'U': *out = FAV_URL; return true;
        case 'R': *out = FAV_RUN; return true;
        default: return false;
    }
}

static void favorites_save(const Favorites *f) {
    if (!f->path) return;
    ByteBuf out = {0};
    bb_reserve(&out, f->n_items * 52);
    for (size_t i = 0; i < f->n_items; i++) {
        bb_push_byte(&out, fav_tag(f->items[i].kind));
        bb_push_byte(&out, '\t');
        bb_push_bytes(&out, f->pool.data + f->items[i].off, f->items[i].len);
        bb_push_byte(&out, '\n');
    }
    write_file_atomic(f->path, out.data, out.len);
    bb_free(&out);
}

static void favorites_push_raw(Favorites *f, FavKind kind, const uint8_t *raw, size_t rlen) {
    if (rlen == 0) return;
    for (size_t i = 0; i < f->n_items; i++) {
        if (f->items[i].kind == kind && f->items[i].len == rlen &&
            memcmp(f->pool.data + f->items[i].off, raw, rlen) == 0) {
            return;
        }
    }
    if (f->n_items == f->cap_items) {
        size_t nc = f->cap_items ? f->cap_items * 2 : 16;
        FavRec *nf = (FavRec *)realloc(f->items, nc * sizeof(FavRec));
        if (!nf) return;
        f->items = nf;
        f->cap_items = nc;
    }
    uint32_t off = (uint32_t)f->pool.len;
    if (!bb_push_bytes(&f->pool, raw, rlen)) return;
    f->items[f->n_items++] = (FavRec){ kind, off, (uint32_t)rlen };
}

void favorites_load(Favorites *f) {
    memset(f, 0, sizeof(*f));
    WBuf path = {0};
    if (!local_dir(&path) || !wb_push_wstr(&path, L"\\favorites.txt")) { wb_free(&path); return; }
    f->path = xwcsdup_n(path.data, path.len);
    wb_free(&path);

    ByteBuf data = {0};
    if (read_file_all(f->path, &data)) {
        const uint8_t *p = data.data, *end = data.data + data.len;
        while (p < end) {
            const uint8_t *nl = (const uint8_t *)memchr(p, '\n', (size_t)(end - p));
            size_t llen = nl ? (size_t)(nl - p) : (size_t)(end - p);
            if (llen > 0 && p[llen - 1] == '\r') llen--;
            if (llen > 0) {
                FavKind k = FAV_APP;
                const uint8_t *raw = p;
                size_t rlen = llen;
                if (llen > 2 && p[1] == '\t') {
                    if (!fav_from_tag(p[0], &k)) { p = nl ? nl + 1 : end; continue; }
                    raw = p + 2;
                    rlen = llen - 2;
                }
                favorites_push_raw(f, k, raw, rlen);
            }
            p = nl ? nl + 1 : end;
        }
    } else {

        const char *cfg = "lyaris:settings";
        favorites_push_raw(f, FAV_COMMAND, (const uint8_t *)cfg, strlen(cfg));
        favorites_save(f);
    }
    bb_shrink(&f->pool);
    if (f->n_items > 0 && f->cap_items > f->n_items) {
        FavRec *sh = (FavRec *)realloc(f->items, f->n_items * sizeof(FavRec));
        if (sh) { f->items = sh; f->cap_items = f->n_items; }
    }
    bb_free(&data);
}

void favorites_free(Favorites *f) {
    bb_free(&f->pool);
    free(f->items);
    free(f->path);
    memset(f, 0, sizeof(*f));
}

int favorites_rank(const Favorites *f, FavKind kind, const uint16_t *target, size_t len) {
    if (f->n_items == 0 || len == 0) return -1;
    bool ascii = len <= 256;
    uint8_t sbuf[256];
    for (size_t i = 0; ascii && i < len; i++) {
        if (target[i] >= 0x80) ascii = false;
        else sbuf[i] = (uint8_t)target[i];
    }
    const uint8_t *key;
    size_t klen;
    ByteBuf kb = {0};
    if (ascii) {
        key = sbuf; klen = len;
    } else {
        wtf8_push(&kb, target, len);
        key = kb.data; klen = kb.len;
    }
    int rank = -1;
    for (size_t i = 0; i < f->n_items; i++) {
        if (f->items[i].kind == kind && f->items[i].len == klen &&
            memcmp(f->pool.data + f->items[i].off, key, klen) == 0) {
            rank = (int)i;
            break;
        }
    }
    bb_free(&kb);
    return rank;
}

bool favorites_toggle(Favorites *f, FavKind kind, const uint16_t *target, size_t len) {
    ByteBuf kb = {0};
    wtf8_push(&kb, target, len);
    if (kb.len == 0) { bb_free(&kb); return false; }

    int found = -1;
    for (size_t i = 0; i < f->n_items; i++) {
        if (f->items[i].kind == kind && f->items[i].len == kb.len &&
            memcmp(f->pool.data + f->items[i].off, kb.data, kb.len) == 0) {
            found = (int)i;
            break;
        }
    }
    bool added;
    if (found >= 0) {
        size_t pos = (size_t)found;
        if (pos + 1 < f->n_items) {
            memmove(&f->items[pos], &f->items[pos + 1], (f->n_items - pos - 1) * sizeof(FavRec));
        }
        f->n_items--;
        ByteBuf np = {0};
        for (size_t i = 0; i < f->n_items; i++) {
            uint32_t noff = (uint32_t)np.len;
            bb_push_bytes(&np, f->pool.data + f->items[i].off, f->items[i].len);
            f->items[i].off = noff;
        }
        bb_free(&f->pool);
        f->pool = np;
        added = false;
    } else {
        favorites_push_raw(f, kind, kb.data, kb.len);
        added = true;
    }
    bb_free(&kb);
    favorites_save(f);
    return added;
}
