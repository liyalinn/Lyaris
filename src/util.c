#include "lyaris.h"
#include <stdlib.h>
#include <string.h>

bool bb_reserve(ByteBuf *b, size_t extra) {
    if (extra > SIZE_MAX - b->len - 1) return false;
    size_t need = b->len + extra + 1;
    if (need <= b->cap) return true;
    size_t nc = b->cap ? b->cap : 64;
    while (nc < need) {
        if (nc > SIZE_MAX / 2) { nc = need; break; }
        nc *= 2;
    }
    uint8_t *np = (uint8_t *)realloc(b->data, nc);
    if (!np) return false;
    b->data = np;
    b->cap = nc;
    return true;
}

bool bb_push_bytes(ByteBuf *b, const void *src, size_t n) {
    if (n == 0) return bb_reserve(b, 0) ? (b->data[b->len] = 0, true) : false;
    if (!bb_reserve(b, n)) return false;
    memcpy(b->data + b->len, src, n);
    b->len += n;
    b->data[b->len] = 0;
    return true;
}

bool bb_push_byte(ByteBuf *b, uint8_t c) {
    if (!bb_reserve(b, 1)) return false;
    b->data[b->len++] = c;
    b->data[b->len] = 0;
    return true;
}

bool bb_push_str(ByteBuf *b, const char *s) {
    return s ? bb_push_bytes(b, s, strlen(s)) : true;
}

void bb_shrink(ByteBuf *b) {
    if (!b->data) return;
    if (b->len == 0) {
        free(b->data);
        b->data = NULL;
        b->cap = 0;
        return;
    }
    if (b->cap > b->len + 1) {
        uint8_t *np = (uint8_t *)realloc(b->data, b->len + 1);
        if (np) { b->data = np; b->cap = b->len + 1; }
    }
}

void bb_free(ByteBuf *b) {
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

bool wb_reserve(WBuf *b, size_t extra) {
    if (extra > (SIZE_MAX / sizeof(uint16_t)) - b->len - 1) return false;
    size_t need = b->len + extra + 1;
    if (need <= b->cap) return true;
    size_t nc = b->cap ? b->cap : 64;
    while (nc < need) {
        if (nc > (SIZE_MAX / sizeof(uint16_t)) / 2) { nc = need; break; }
        nc *= 2;
    }
    uint16_t *np = (uint16_t *)realloc(b->data, nc * sizeof(uint16_t));
    if (!np) return false;
    b->data = np;
    b->cap = nc;
    return true;
}

bool wb_push_slice(WBuf *b, const uint16_t *src, size_t n) {
    if (!wb_reserve(b, n)) return false;
    if (n > 0) memcpy(b->data + b->len, src, n * sizeof(uint16_t));
    b->len += n;
    b->data[b->len] = 0;
    return true;
}

bool wb_push_char(WBuf *b, uint16_t c) {
    if (!wb_reserve(b, 1)) return false;
    b->data[b->len++] = c;
    b->data[b->len] = 0;
    return true;
}

bool wb_push_wstr(WBuf *b, const wchar_t *s) {
    return s ? wb_push_slice(b, (const uint16_t *)s, wcslen(s)) : true;
}

bool wb_terminate(WBuf *b) {
    if (!wb_reserve(b, 0)) return false;
    b->data[b->len] = 0;
    return true;
}

void wb_free(WBuf *b) {
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

char *xstrndup(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n > 0) memcpy(p, s, n);
    p[n] = 0;
    return p;
}

char *xstrdup(const char *s) {
    return s ? xstrndup(s, strlen(s)) : xstrndup("", 0);
}

wchar_t *xwcsdup_n(const uint16_t *s, size_t n) {
    wchar_t *p = (wchar_t *)malloc((n + 1) * sizeof(wchar_t));
    if (!p) return NULL;
    if (n > 0) memcpy(p, s, n * sizeof(wchar_t));
    p[n] = 0;
    return p;
}

static inline char ascii_lo(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

bool ascii_ieq(const char *a, const char *b) {
    while (*a && *b) {
        if (ascii_lo(*a++) != ascii_lo(*b++)) return false;
    }
    return *a == *b;
}

bool ascii_ieq_n(const char *a, size_t alen, const char *b) {
    size_t blen = strlen(b);
    if (alen != blen) return false;
    for (size_t i = 0; i < alen; i++) {
        if (ascii_lo(a[i]) != ascii_lo(b[i])) return false;
    }
    return true;
}

void ascii_lower_copy(char *dst, const char *src, size_t n) {
    for (size_t i = 0; i < n; i++) dst[i] = ascii_lo(src[i]);
    dst[n] = 0;
}

static inline bool is_ascii_ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

const char *trim_ascii_slice(const char *s, size_t len, size_t *out_len) {
    size_t a = 0;
    while (a < len && is_ascii_ws(s[a])) a++;
    size_t b = len;
    while (b > a && is_ascii_ws(s[b - 1])) b--;
    *out_len = b - a;
    return s + a;
}

size_t fmt_u64(char *buf, uint64_t v) {
    char tmp[24];
    size_t n = 0;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v > 0);
    for (size_t i = 0; i < n; i++) buf[i] = tmp[n - 1 - i];
    buf[n] = 0;
    return n;
}

size_t fmt_i64(char *buf, int64_t v) {
    if (v < 0) {
        buf[0] = '-';
        uint64_t u = (uint64_t)(-(v + 1)) + 1u;
        return 1 + fmt_u64(buf + 1, u);
    }
    return fmt_u64(buf, (uint64_t)v);
}

size_t fmt_u64_w(wchar_t *buf, uint64_t v, size_t min_width) {
    wchar_t tmp[24];
    size_t n = 0;
    do { tmp[n++] = (wchar_t)(L'0' + (v % 10u)); v /= 10u; } while (v > 0);
    while (n < min_width && n < 23) tmp[n++] = L'0';
    for (size_t i = 0; i < n; i++) buf[i] = tmp[n - 1 - i];
    buf[n] = 0;
    return n;
}

bool parse_u64(const char *s, uint64_t *out) {
    if (!s || !*s) return false;
    uint64_t v = 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9') return false;
        uint64_t d = (uint64_t)(*s - '0');
        if (v > (UINT64_MAX - d) / 10u) return false;
        v = v * 10u + d;
    }
    *out = v;
    return true;
}

bool parse_i64(const char *s, int64_t *out) {
    if (!s || !*s) return false;
    bool neg = false;
    if (*s == '-') { neg = true; s++; }
    else if (*s == '+') { s++; }
    uint64_t u = 0;
    if (!parse_u64(s, &u)) return false;
    if (neg) {
        if (u > (uint64_t)INT64_MAX + 1u) return false;
        *out = (u == (uint64_t)INT64_MAX + 1u) ? INT64_MIN : -(int64_t)u;
    } else {
        if (u > (uint64_t)INT64_MAX) return false;
        *out = (int64_t)u;
    }
    return true;
}

int32_t parse_i32_w(const wchar_t *s) {
    if (!s) return 0;
    while (*s == L' ' || *s == L'\t') s++;
    bool neg = false;
    if (*s == L'-') { neg = true; s++; }
    else if (*s == L'+') { s++; }
    uint64_t limit = neg ? ((uint64_t)INT32_MAX + 1ULL) : (uint64_t)INT32_MAX;
    uint64_t v = 0;
    while (*s >= L'0' && *s <= L'9') {
        uint64_t d = (uint64_t)(*s - L'0');
        if (v > (limit - d) / 10ULL) {
            return neg ? INT32_MIN : INT32_MAX;
        }
        v = v * 10ULL + d;
        s++;
    }
    if (neg) return v == (uint64_t)INT32_MAX + 1ULL ? INT32_MIN : -(int32_t)v;
    return (int32_t)v;
}

void wtf8_push(ByteBuf *out, const uint16_t *w, size_t wlen) {
    bb_reserve(out, wlen);
    size_t i = 0;
    while (i < wlen) {
        uint32_t c = w[i++];
        uint32_t cp = c;
        if (c >= 0xD800u && c < 0xDC00u && i < wlen && w[i] >= 0xDC00u && w[i] < 0xE000u) {
            uint32_t lo = w[i++];
            cp = 0x10000u + ((c - 0xD800u) << 10) + (lo - 0xDC00u);
        }
        if (cp < 0x80u) {
            bb_push_byte(out, (uint8_t)cp);
        } else if (cp < 0x800u) {
            uint8_t tmp[2] = { (uint8_t)(0xC0u | (cp >> 6)), (uint8_t)(0x80u | (cp & 0x3Fu)) };
            bb_push_bytes(out, tmp, 2);
        } else if (cp < 0x10000u) {
            uint8_t tmp[3] = {
                (uint8_t)(0xE0u | (cp >> 12)),
                (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu)),
                (uint8_t)(0x80u | (cp & 0x3Fu))
            };
            bb_push_bytes(out, tmp, 3);
        } else {
            uint8_t tmp[4] = {
                (uint8_t)(0xF0u | (cp >> 18)),
                (uint8_t)(0x80u | ((cp >> 12) & 0x3Fu)),
                (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu)),
                (uint8_t)(0x80u | (cp & 0x3Fu))
            };
            bb_push_bytes(out, tmp, 4);
        }
    }
}

void wtf8_decode(const uint8_t *b, size_t blen, WBuf *out) {
    wb_reserve(out, blen);
    size_t i = 0;
    while (i < blen) {
        uint32_t c = b[i];
        uint32_t cp = 0xFFFDu;
        size_t n = 1;
        if (c < 0x80u) {
            cp = c;
            n = 1;
        } else if (c >= 0xC2u && c <= 0xDFu && i + 1 < blen && (b[i + 1] & 0xC0u) == 0x80u) {
            cp = ((c & 0x1Fu) << 6) | ((uint32_t)b[i + 1] & 0x3Fu);
            n = 2;
        } else if (c >= 0xE0u && c <= 0xEFu && i + 2 < blen &&
                   (b[i + 1] & 0xC0u) == 0x80u && (b[i + 2] & 0xC0u) == 0x80u) {
            uint32_t cand = ((c & 0xFu) << 12) | (((uint32_t)b[i + 1] & 0x3Fu) << 6) |
                            ((uint32_t)b[i + 2] & 0x3Fu);
            if (cand >= 0x800u) { cp = cand; n = 3; }
        } else if (c >= 0xF0u && c <= 0xF4u && i + 3 < blen &&
                   (b[i + 1] & 0xC0u) == 0x80u && (b[i + 2] & 0xC0u) == 0x80u &&
                   (b[i + 3] & 0xC0u) == 0x80u) {
            uint32_t cand = ((c & 7u) << 18) | (((uint32_t)b[i + 1] & 0x3Fu) << 12) |
                            (((uint32_t)b[i + 2] & 0x3Fu) << 6) | ((uint32_t)b[i + 3] & 0x3Fu);
            if (cand >= 0x10000u && cand <= 0x10FFFFu) { cp = cand; n = 4; }
        }
        i += n;
        if (cp >= 0x10000u) {
            uint32_t v = cp - 0x10000u;
            wb_push_char(out, (uint16_t)(0xD800u + (v >> 10)));
            wb_push_char(out, (uint16_t)(0xDC00u + (v & 0x3FFu)));
        } else {
            wb_push_char(out, (uint16_t)cp);
        }
    }
    wb_terminate(out);
}

void utf8_to_wbuf(const char *s, size_t slen, WBuf *out) {
    wtf8_decode((const uint8_t *)s, slen, out);
}

bool reg_dword(HKEY root, const wchar_t *key, const wchar_t *val, uint32_t *out) {
    DWORD data = 0, size = sizeof(DWORD);
    LSTATUS r = RegGetValueW(root, key, val, RRF_RT_REG_DWORD, NULL, &data, &size);
    if (r != ERROR_SUCCESS) return false;
    *out = (uint32_t)data;
    return true;
}

bool reg_set_dword(HKEY root, const wchar_t *key, const wchar_t *val, uint32_t data) {
    HKEY hk = NULL;
    if (RegCreateKeyExW(root, key, 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_SET_VALUE | KEY_WOW64_64KEY, NULL, &hk, NULL) != ERROR_SUCCESS) {
        return false;
    }
    DWORD d = data;
    LSTATUS r = RegSetValueExW(hk, val, 0, REG_DWORD, (const BYTE *)&d, sizeof(d));
    RegCloseKey(hk);
    return r == ERROR_SUCCESS;
}

bool reg_del_value(HKEY root, const wchar_t *key, const wchar_t *val) {
    HKEY hk = NULL;
    if (RegOpenKeyExW(root, key, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &hk) != ERROR_SUCCESS) {
        return false;
    }
    LSTATUS r = RegDeleteValueW(hk, val);
    RegCloseKey(hk);
    return r == ERROR_SUCCESS;
}

bool reg_string(HKEY root, const wchar_t *key, const wchar_t *val, WBuf *out) {
    DWORD size = 0;
    LSTATUS r = RegGetValueW(root, key, val, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, NULL, &size);
    if (r != ERROR_SUCCESS || size < 2) return false;
    size_t n_u16 = size / 2;
    if (!wb_reserve(out, n_u16)) return false;
    r = RegGetValueW(root, key, val, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, NULL, out->data + out->len, &size);
    if (r != ERROR_SUCCESS) return false;
    size_t actual = 0;
    while (actual < size / 2 && out->data[out->len + actual] != 0) actual++;
    out->len += actual;
    out->data[out->len] = 0;
    return true;
}

static bool env_lyaris_dir(const wchar_t *var, WBuf *out) {
    wchar_t buf[MAX_PATH * 2];
    DWORD cap = (DWORD)(sizeof(buf) / sizeof(buf[0]));
    DWORD n = GetEnvironmentVariableW(var, buf, cap);
    if (n == 0 || n >= cap) {
        n = GetTempPathW(cap, buf);
        if (n == 0 || n >= cap) return false;
    }
    while (n > 0 && buf[n - 1] == L'\\') n--;
    if (n == 0) return false;
    if (!wb_push_slice(out, (const uint16_t *)buf, n)) return false;
    if (!wb_push_wstr(out, L"\\Lyaris")) return false;
    CreateDirectoryW((const wchar_t *)out->data, NULL);
    return true;
}

bool local_dir(WBuf *out) { return env_lyaris_dir(L"LOCALAPPDATA", out); }

bool current_exe_path(WBuf *out) {
    wchar_t buf[2048];
    DWORD n = GetModuleFileNameW(NULL, buf, 2048);
    if (n == 0 || n >= 2048) return false;
    return wb_push_slice(out, (const uint16_t *)buf, n);
}

bool read_file_all(const wchar_t *path, ByteBuf *out) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart < 0 || sz.QuadPart > 64 * 1024 * 1024) {
        CloseHandle(f);
        return false;
    }
    size_t len = (size_t)sz.QuadPart;
    if (!bb_reserve(out, len)) { CloseHandle(f); return false; }
    size_t start_len = out->len;
    size_t got = 0;
    while (got < len) {
        DWORD chunk = (DWORD)((len - got) > 0x40000000u ? 0x40000000u : (len - got));
        DWORD rd = 0;
        if (!ReadFile(f, out->data + start_len + got, chunk, &rd, NULL) || rd == 0) break;
        got += rd;
    }
    CloseHandle(f);
    if (got != len) {
        out->len = start_len;
        if (out->data) out->data[start_len] = 0;
        return false;
    }
    out->len = start_len + got;
    out->data[out->len] = 0;
    return true;
}

bool write_file_direct(const wchar_t *path, const void *data, size_t len) {
    HANDLE f = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    const uint8_t *p = (const uint8_t *)data;
    size_t sent = 0;
    bool ok = true;
    while (sent < len) {
        DWORD chunk = (DWORD)((len - sent) > 0x40000000u ? 0x40000000u : (len - sent));
        DWORD wr = 0;
        if (!WriteFile(f, p + sent, chunk, &wr, NULL) || wr == 0) { ok = false; break; }
        sent += wr;
    }
    CloseHandle(f);
    return ok;
}

bool write_file_atomic(const wchar_t *path, const void *data, size_t len) {
    WBuf tmp = {0};
    wchar_t pid_buf[24];
    fmt_u64_w(pid_buf, (uint64_t)GetCurrentProcessId(), 1);
    if (!wb_push_wstr(&tmp, path) || !wb_push_char(&tmp, L'.') ||
        !wb_push_wstr(&tmp, pid_buf) || !wb_push_wstr(&tmp, L".tmp")) {
        wb_free(&tmp);
        return false;
    }
    bool ok = write_file_direct((const wchar_t *)tmp.data, data, len);
    if (ok) {
        ok = MoveFileExW((const wchar_t *)tmp.data, path, MOVEFILE_REPLACE_EXISTING) != 0;
    }
    if (!ok) DeleteFileW((const wchar_t *)tmp.data);
    wb_free(&tmp);
    return ok;
}

static uint64_t ft_to_unix_secs(FILETIME ft) {
    uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    const uint64_t epoch = 116444736000000000ULL;
    return t > epoch ? (t - epoch) / 10000000ULL : 0;
}

bool file_mtime_secs(const wchar_t *path, uint64_t *out_secs) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fad)) return false;
    *out_secs = ft_to_unix_secs(fad.ftLastWriteTime);
    return true;
}

uint64_t now_secs(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return ft_to_unix_secs(ft);
}

uint16_t today_days(void) {
    uint64_t d = now_secs() / 86400ULL;
    d = d > 10957ULL ? d - 10957ULL : 0;
    return (uint16_t)(d > 32767ULL ? 32767ULL : d);
}

bool is_elevated(void) {
    static volatile LONG cached = 0;
    LONG v = InterlockedCompareExchange(&cached, 0, 0);
    if (v != 0) return v == 2;
    LONG res = 1;
    HANDLE tok = NULL;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        TOKEN_ELEVATION elev;
        elev.TokenIsElevated = 0;
        DWORD len = 0;
        if (GetTokenInformation(tok, TokenElevation, &elev, sizeof(elev), &len) && elev.TokenIsElevated) {
            res = 2;
        }
        CloseHandle(tok);
    }
    InterlockedExchange(&cached, res);
    return res == 2;
}

static void push_win_arg(WBuf *out, const wchar_t *arg) {
    size_t len = wcslen(arg);
    bool quote = (len == 0);
    for (size_t i = 0; i < len && !quote; i++) {
        if (arg[i] == L' ' || arg[i] == L'\t' || arg[i] == L'"') quote = true;
    }
    if (!quote) {
        wb_push_slice(out, (const uint16_t *)arg, len);
        return;
    }
    wb_push_char(out, L'"');
    size_t bs = 0;
    for (size_t i = 0; i < len; i++) {
        wchar_t c = arg[i];
        if (c == L'\\') {
            bs++;
        } else if (c == L'"') {
            for (size_t k = 0; k < bs * 2 + 1; k++) wb_push_char(out, L'\\');
            wb_push_char(out, L'"');
            bs = 0;
        } else {
            for (size_t k = 0; k < bs; k++) wb_push_char(out, L'\\');
            bs = 0;
            wb_push_char(out, (uint16_t)c);
        }
    }
    for (size_t k = 0; k < bs * 2; k++) wb_push_char(out, L'\\');
    wb_push_char(out, L'"');
}

bool build_cmdline(const wchar_t *prog, const wchar_t *const *args, size_t nargs, WBuf *out) {
    push_win_arg(out, prog);
    for (size_t i = 0; i < nargs; i++) {
        wb_push_char(out, L' ');
        push_win_arg(out, args[i]);
    }
    return wb_terminate(out);
}

wchar_t **parse_argv_w(const wchar_t *cmdline, int *argc_out) {
    *argc_out = 0;
    if (!cmdline) return NULL;
    size_t cap = 8, count = 0;
    wchar_t **argv = (wchar_t **)malloc(cap * sizeof(wchar_t *));
    if (!argv) return NULL;

    const wchar_t *p = cmdline;
    while (*p == L' ' || *p == L'\t') p++;
    if (!*p) { free(argv); return NULL; }

    WBuf cur = {0};
    if (*p == L'"') {
        p++;
        while (*p && *p != L'"') wb_push_char(&cur, (uint16_t)*p++);
        if (*p == L'"') p++;
    } else {
        while (*p && *p != L' ' && *p != L'\t') wb_push_char(&cur, (uint16_t)*p++);
    }
    wb_terminate(&cur);
    argv[count++] = xwcsdup_n(cur.data, cur.len);

    while (*p) {
        while (*p == L' ' || *p == L'\t') p++;
        if (!*p) break;
        cur.len = 0;
        bool in_quote = false;
        while (*p) {
            size_t bs = 0;
            while (*p == L'\\') { bs++; p++; }
            if (*p == L'"') {
                for (size_t i = 0; i < bs / 2; i++) wb_push_char(&cur, L'\\');
                if ((bs & 1u) != 0) {
                    wb_push_char(&cur, L'"');
                    p++;
                } else {
                    if (in_quote && p[1] == L'"') {
                        wb_push_char(&cur, L'"');
                        p += 2;
                    } else {
                        in_quote = !in_quote;
                        p++;
                    }
                }
            } else {
                for (size_t i = 0; i < bs; i++) wb_push_char(&cur, L'\\');
                if (!*p || (!in_quote && (*p == L' ' || *p == L'\t'))) break;
                wb_push_char(&cur, (uint16_t)*p++);
            }
        }
        wb_terminate(&cur);
        if (count == cap) {
            cap *= 2;
            wchar_t **na = (wchar_t **)realloc(argv, cap * sizeof(wchar_t *));
            if (!na) break;
            argv = na;
        }
        argv[count++] = xwcsdup_n(cur.data, cur.len);
    }
    wb_free(&cur);
    *argc_out = (int)count;
    return argv;
}

void free_argv_w(wchar_t **argv, int argc) {
    if (!argv) return;
    for (int i = 0; i < argc; i++) free(argv[i]);
    free(argv);
}

HANDLE spawn_process(const wchar_t *exe, const wchar_t *prog, const wchar_t *const *args, size_t nargs, DWORD flags) {
    WBuf cmd = {0};
    if (!build_cmdline(prog, args, nargs, &cmd)) { wb_free(&cmd); return NULL; }
    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));
    HANDLE proc = NULL;
    if (CreateProcessW(exe, (LPWSTR)cmd.data, NULL, NULL, FALSE, flags, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        proc = pi.hProcess;
    }
    wb_free(&cmd);
    return proc;
}

HANDLE spawn_unelevated(const wchar_t *exe, const wchar_t *const *args, size_t nargs, DWORD flags) {
    HWND shell = GetShellWindow();
    if (!shell) shell = FindWindowW(L"Shell_TrayWnd", NULL);
    if (!shell) return NULL;
    DWORD pid = 0;
    GetWindowThreadProcessId(shell, &pid);
    if (!pid) return NULL;
    HANDLE parent = OpenProcess(PROCESS_CREATE_PROCESS, FALSE, pid);
    if (!parent) return NULL;

    SIZE_T attr_size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &attr_size);
    if (attr_size == 0) { CloseHandle(parent); return NULL; }
    LPPROC_THREAD_ATTRIBUTE_LIST attr_list = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(attr_size);
    if (!attr_list) { CloseHandle(parent); return NULL; }

    HANDLE proc = NULL;
    if (InitializeProcThreadAttributeList(attr_list, 1, 0, &attr_size)) {
        if (UpdateProcThreadAttribute(attr_list, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS,
                                      &parent, sizeof(HANDLE), NULL, NULL)) {
            WBuf cmd = {0};
            if (build_cmdline(exe, args, nargs, &cmd)) {
                STARTUPINFOEXW si;
                memset(&si, 0, sizeof(si));
                si.StartupInfo.cb = sizeof(si);
                si.lpAttributeList = attr_list;
                PROCESS_INFORMATION pi;
                memset(&pi, 0, sizeof(pi));
                if (CreateProcessW(exe, (LPWSTR)cmd.data, NULL, NULL, FALSE,
                                   flags | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &si.StartupInfo, &pi)) {
                    CloseHandle(pi.hThread);
                    proc = pi.hProcess;
                }
            }
            wb_free(&cmd);
        }
        DeleteProcThreadAttributeList(attr_list);
    }
    free(attr_list);
    CloseHandle(parent);
    return proc;
}

bool sys_tool_path(const wchar_t *tool, WBuf *out) {
    wchar_t dir[MAX_PATH * 2];
    UINT cap = (UINT)(sizeof(dir) / sizeof(dir[0]));
    UINT n = GetSystemDirectoryW(dir, cap);
    if (n == 0 || n >= cap) return false;
    while (n > 0 && dir[n - 1] == L'\\') n--;
    if (n == 0) return false;
    return wb_push_slice(out, (const uint16_t *)dir, n) &&
           wb_push_char(out, L'\\') &&
           wb_push_wstr(out, tool);
}

static bool run_quiet_impl(const wchar_t *exe, const wchar_t *prog, const wchar_t *const *args, size_t nargs) {
    HANDLE h = spawn_process(exe, prog, args, nargs, CREATE_NO_WINDOW);
    if (!h) return false;
    WaitForSingleObject(h, 15000);
    DWORD code = 1;
    bool ok = GetExitCodeProcess(h, &code) && code == 0;
    CloseHandle(h);
    return ok;
}

bool run_quiet(const wchar_t *prog, const wchar_t *const *args, size_t nargs) {
    return run_quiet_impl(NULL, prog, args, nargs);
}

bool run_sys_quiet(const wchar_t *tool, const wchar_t *const *args, size_t nargs) {
    WBuf path = {0};
    bool ok = sys_tool_path(tool, &path) &&
              run_quiet_impl((const wchar_t *)path.data, (const wchar_t *)path.data, args, nargs);
    wb_free(&path);
    return ok;
}

static bool run_capture_stdout_impl(const wchar_t *exe, const wchar_t *prog, const wchar_t *const *args,
                                    size_t nargs, DWORD *exit_code, ByteBuf *out) {
    WBuf cmd = {0};
    if (!build_cmdline(prog, args, nargs, &cmd)) { wb_free(&cmd); return false; }

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;
    HANDLE h_read = NULL, h_write = NULL;
    if (!CreatePipe(&h_read, &h_write, &sa, 0)) { wb_free(&cmd); return false; }
    SetHandleInformation(h_read, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = h_write;
    si.hStdError = h_write;

    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));
    BOOL ok = CreateProcessW(exe, (LPWSTR)cmd.data, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    wb_free(&cmd);
    CloseHandle(h_write);
    if (!ok) {
        CloseHandle(h_read);
        return false;
    }
    CloseHandle(pi.hThread);

    uint8_t buf[4096];
    DWORD n = 0;
    while (ReadFile(h_read, buf, sizeof(buf), &n, NULL) && n > 0) {
        bb_push_bytes(out, buf, n);
    }
    CloseHandle(h_read);
    WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    if (exit_code) *exit_code = code;
    return true;
}

bool run_capture_stdout(const wchar_t *prog, const wchar_t *const *args, size_t nargs, DWORD *exit_code, ByteBuf *out) {
    return run_capture_stdout_impl(NULL, prog, args, nargs, exit_code, out);
}

bool run_sys_capture_stdout(const wchar_t *tool, const wchar_t *const *args, size_t nargs, DWORD *exit_code, ByteBuf *out) {
    WBuf path = {0};
    bool ok = sys_tool_path(tool, &path) &&
              run_capture_stdout_impl((const wchar_t *)path.data, (const wchar_t *)path.data, args, nargs, exit_code, out);
    wb_free(&path);
    return ok;
}
