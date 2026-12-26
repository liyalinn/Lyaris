#include "lyaris.h"
#include <stdlib.h>
#include <string.h>

#define MAX_ROWS 11
#define TOP_K    64

#define GLYPH_SETTINGS 0xE713u
#define GLYPH_POWER    0xE7E8u
#define GLYPH_RESTART  0xE777u
#define GLYPH_SLEEP    0xE708u
#define GLYPH_LOCK     0xE72Eu
#define GLYPH_SIGNOUT  0xE77Bu
#define GLYPH_TRASH    0xE74Du
#define GLYPH_REFRESH  0xE72Cu
#define GLYPH_DISPLAY  0xE7F4u
#define GLYPH_SOUND    0xE767u
#define GLYPH_NET      0xE839u
#define GLYPH_BT       0xE702u
#define GLYPH_BATTERY  0xE945u
#define GLYPH_STORAGE  0xEDA2u
#define GLYPH_SHIELD   0xE83Du
#define GLYPH_PALETTE  0xE790u
#define GLYPH_TOOL     0xE90Fu
#define GLYPH_INFO     0xE946u

static FavKind kind_to_fav(ItemKind k) { return item_to_fav(k); }

void result_list_free(ResultList *rl) {
    for (size_t i = 0; i < rl->len; i++) {
        free(rl->items[i].title);
        free(rl->items[i].target);
    }
    free(rl->items);
    rl->items = NULL;
    rl->len = 0;
    rl->cap = 0;
}

static bool rl_push(ResultList *rl, ResultItem it) {
    if (rl->len == rl->cap) {
        size_t nc = rl->cap ? rl->cap * 2 : 16;
        ResultItem *np = (ResultItem *)realloc(rl->items, nc * sizeof(ResultItem));
        if (!np) { free(it.title); free(it.target); return false; }
        rl->items = np;
        rl->cap = nc;
    }
    rl->items[rl->len++] = it;
    return true;
}

static bool str_ends_ci(const char *s, size_t len, const char *sfx) {
    size_t sl = strlen(sfx);
    return len >= sl && ascii_ieq_n(s + len - sl, sl, sfx);
}

static bool str_starts_ci(const char *s, size_t len, const char *pfx) {
    size_t pl = strlen(pfx);
    return len >= pl && ascii_ieq_n(s, pl, pfx);
}

static uint16_t cmd_glyph(const char *title, const char *target) {
    size_t tl = strlen(target), nl = strlen(title);
    char tbuf[512], nbuf[256];
    size_t tcl = tl < sizeof(tbuf) - 1 ? tl : sizeof(tbuf) - 1;
    size_t ncl = nl < sizeof(nbuf) - 1 ? nl : sizeof(nbuf) - 1;
    ascii_lower_copy(tbuf, target, tcl);
    ascii_lower_copy(nbuf, title, ncl);

    if (strstr(tbuf, "shutdown")) {
        if (strstr(tbuf, "/s")) return GLYPH_POWER;
        if (strstr(tbuf, "/r")) return GLYPH_RESTART;
        if (strstr(tbuf, "/l")) return GLYPH_SIGNOUT;
    }
    if (strcmp(nbuf, "restart") == 0 || strcmp(nbuf, "reboot") == 0) return GLYPH_RESTART;
    if (strncmp(nbuf, "lock", 4) == 0) return GLYPH_LOCK;

    static const uint16_t kG[] = {
        GLYPH_POWER, GLYPH_SLEEP, GLYPH_LOCK, GLYPH_SIGNOUT, GLYPH_TRASH, GLYPH_REFRESH,
        GLYPH_BATTERY, GLYPH_DISPLAY, GLYPH_SOUND, GLYPH_NET, GLYPH_BT, GLYPH_APP,
        GLYPH_STORAGE, GLYPH_SHIELD, GLYPH_PALETTE, GLYPH_INFO, GLYPH_FOLDER, GLYPH_TOOL,
        GLYPH_WEB, GLYPH_SETTINGS
    };
    static const char kRules[] =
        "\x02\x00" "shutdown\0"                 "\x02\x00" "power off\0"
        "\x01\x01" "setsuspendstate\0"          "\x01\x01" "lyaris:sleep\0" "\x02\x01" "sleep\0" "\x02\x01" "suspend\0"
        "\x01\x02" "lockworkstation\0"
        "\x01\x03" "logoff\0"                   "\x02\x03" "sign out\0"
        "\x01\x04" "recyclebin\0"               "\x02\x04" "recycle\0"      "\x02\x04" "trash\0"
        "\x01\x05" "windowsupdate\0"            "\x02\x05" "restart\0"      "\x02\x05" "reload\0"
        "\x01\x06" "poweroptions\0"             "\x01\x06" "powercfg\0"     "\x02\x06" "power\0" "\x02\x06" "battery\0"
        "\x01\x07" "ms-settings:display\0"
        "\x01\x08" "ms-settings:sound\0"        "\x01\x08" "mmsys\0"
        "\x01\x09" "ms-settings:network\0"      "\x01\x09" "ncpa\0"
        "\x01\x0A" "ms-settings:bluetooth\0"
        "\x01\x0B" "ms-settings:appsfeatures\0" "\x01\x0B" "appwiz\0"
        "\x01\x0C" "ms-settings:storage\0"      "\x01\x0C" "diskmgmt\0"
        "\x01\x0D" "windowsdefender\0"          "\x01\x0D" "ms-settings:privacy\0"
        "\x01\x0E" "ms-settings:personalization\0" "\x01\x0E" "ms-settings:colors\0"
        "\x01\x0F" "ms-settings:about\0"        "\x01\x0F" "sysdm\0"
        "\x01\x11" "editenvironmentvariables\0" "\x01\x11" "regedit\0"      "\x01\x11" "resmon\0"
        "\x01\x13" "control.exe\0";

    for (const char *p = kRules; *p; ) {
        uint8_t src = (uint8_t)*p++;
        uint8_t gi = (uint8_t)*p++;
        size_t l = strlen(p);
        if (strstr(src == 1 ? tbuf : nbuf, p)) return kG[gi];
        p += l + 1;
    }
    if (strncmp(tbuf, "shell:", 6) == 0) return GLYPH_FOLDER;
    if (str_ends_ci(tbuf, tcl, ".msc")) return GLYPH_TOOL;
    if (strncmp(tbuf, "http://", 7) == 0 || strncmp(tbuf, "https://", 8) == 0) return GLYPH_WEB;
    if (strncmp(tbuf, "ms-settings:", 12) == 0 || strcmp(tbuf, "lyaris:settings") == 0 ||
        str_ends_ci(tbuf, tcl, "config.ini") || str_ends_ci(tbuf, tcl, ".cpl")) return GLYPH_SETTINGS;
    return GLYPH_RUN;
}

bool detect_url(const char *raw, ByteBuf *out) {
    size_t slen = 0;
    const char *s = trim_ascii_slice(raw, strlen(raw), &slen);
    if (slen == 0) return false;
    for (size_t i = 0; i < slen; i++) {
        uint8_t b = (uint8_t)s[i];
        if (b == ' ' || b == '\t' || b == '\r' || b == '\n' || b == '\f' || b == '\v') return false;
    }
    if (str_starts_ci(s, slen, "http://")) {
        if (slen <= 7) return false;
        bb_push_bytes(out, s, slen);
        return true;
    }
    if (str_starts_ci(s, slen, "https://")) {
        if (slen <= 8) return false;
        bb_push_bytes(out, s, slen);
        return true;
    }

    size_t cut = slen;
    for (size_t i = 0; i < slen; i++) {
        if (s[i] == '/' || s[i] == '?' || s[i] == '#') { cut = i; break; }
    }
    bool has_path = cut < slen;
    char hp[256];
    if (cut == 0 || cut >= sizeof(hp)) return false;
    ascii_lower_copy(hp, s, cut);

    const char *host = hp;
    size_t hlen = cut;
    bool port_ok = false;
    const char *colon = strrchr(hp, ':');
    if (colon) {
        const char *port = colon + 1;
        if (!*port) return false;
        uint32_t pv = 0;
        for (const char *p = port; *p; p++) {
            if (*p < '0' || *p > '9') return false;
            pv = pv * 10u + (uint32_t)(*p - '0');
            if (pv > 65535u) return false;
        }
        if (pv == 0u) return false;
        hlen = (size_t)(colon - hp);
        if (hlen == 0) return false;
        port_ok = true;
    }

    if (hlen == 9 && memcmp(host, "localhost", 9) == 0) {
        if (!port_ok && !has_path) return false;
        bb_push_str(out, "http://");
        bb_push_bytes(out, s, slen);
        return true;
    }

    {
        int octets = 0;
        bool ipv4 = true;
        size_t i = 0;
        while (i < hlen) {
            size_t st = i;
            unsigned val = 0;
            while (i < hlen && host[i] != '.') {
                if (host[i] < '0' || host[i] > '9' || i - st >= 3) { ipv4 = false; break; }
                val = val * 10u + (unsigned)(host[i] - '0');
                i++;
            }
            if (!ipv4 || i == st || val > 255u) { ipv4 = false; break; }
            octets++;
            if (i < hlen) {
                i++;
                if (i == hlen) { ipv4 = false; break; }
            }
        }
        if (ipv4 && octets == 4) {
            bb_push_str(out, "http://");
            bb_push_bytes(out, s, slen);
            return true;
        }
    }

    if (hlen == 0 || host[0] == '.' || host[hlen - 1] == '.') return false;
    const char *last_dot = NULL;
    for (size_t i = 0; i < hlen; i++) {
        char c = host[i];
        if (c == '.') {
            if (i > 0 && host[i - 1] == '.') return false;
            last_dot = host + i;
        } else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            return false;
        }
    }
    if (!last_dot) return false;
    const char *tld = last_dot + 1;
    size_t tld_len = (size_t)(host + hlen - tld);
    if (tld_len < 2 || tld_len > 12) return false;
    for (size_t i = 0; i < tld_len; i++) {
        if (tld[i] < 'a' || tld[i] > 'z') return false;
    }

    static const char kFileExts[] =
        "|txt|ini|log|exe|dll|bat|cmd|ps1|py|js|ts|rs|"
        "cpp|cc|cxx|hh|hpp|hxx|cs|go|sh|zsh|bash|fish|"
        "scss|sass|less|jsx|tsx|vue|svelte|lock|env|"
        "java|kt|kts|rb|php|lua|zig|nim|swift|dart|ex|"
        "exs|hs|ml|clj|jl|pl|pm|cmake|gradle|sln|"
        "csproj|vcxproj|proto|graphql|wasm|obj|lib|so|"
        "dylib|pdb|map|json|xml|yaml|yml|toml|png|jpg|"
        "jpeg|gif|webp|svg|ico|bmp|tif|tiff|avif|heic|"
        "mp3|mp4|mkv|wav|flac|ogg|opus|aac|m4a|mov|avi|"
        "webm|wmv|zip|rar|tar|gz|tgz|bz2|xz|7z|zst|whl|"
        "deb|rpm|dmg|pkg|apk|pdf|doc|docx|xls|xlsx|ppt|"
        "pptx|lnk|cfg|bin|tmp|bak|dat|db|sql|sqlite|csv|"
        "tsv|md|css|html|htm|rtf|odt|ods|odp|epub|tex|"
        "rst|patch|diff|pem|crt|key|pub|sig|sha256|ttf|"
        "otf|woff|woff2|hlsl|glsl|wgsl|asm|msc|cpl|msi|iso|";
    if (!has_path && !port_ok && tld_len <= 12) {
        char probe[16];
        probe[0] = '|';
        memcpy(probe + 1, tld, tld_len);
        probe[1 + tld_len] = '|';
        probe[2 + tld_len] = 0;
        if (strstr(kFileExts, probe)) return false;
    }
    bb_push_str(out, "https://");
    bb_push_bytes(out, s, slen);
    return true;
}

static bool is_env_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '(' || c == ')' || c == '.' || c == '-';
}

bool detect_run(const char *raw, ByteBuf *out) {
    size_t slen = 0;
    const char *s = trim_ascii_slice(raw, strlen(raw), &slen);
    if (slen == 0) return false;

    if (s[0] == '>') {
        size_t rlen = 0;
        const char *r = trim_ascii_slice(s + 1, slen - 1, &rlen);
        if (rlen == 0) return false;
        bb_push_byte(out, '>');
        bb_push_bytes(out, r, rlen);
        return true;
    }
    if (str_starts_ci(s, slen, "http://") || str_starts_ci(s, slen, "https://")) {
        return false;
    }

    const char *tok = s;
    size_t tlen = slen;
    bool quoted = false;
    if (s[0] == '"') {
        quoted = true;
        const char *q = (const char *)memchr(s + 1, '"', slen - 1);
        tok = s + 1;
        tlen = q ? (size_t)(q - (s + 1)) : (slen - 1);
    }

    if (tlen >= 3 && tok[0] == '%') {
        const char *p2 = (const char *)memchr(tok + 1, '%', tlen - 1);
        if (p2 && p2 > tok + 1) {
            bool ok = true;
            for (const char *p = tok + 1; p < p2; p++) {
                if (!is_env_name_char(*p)) { ok = false; break; }
            }
            if (ok) {
                bb_push_bytes(out, s, slen);
                return true;
            }
        }
    }
    if ((tlen >= 2 && ((tok[0] >= 'a' && tok[0] <= 'z') || (tok[0] >= 'A' && tok[0] <= 'Z')) &&
         tok[1] == ':' && (tlen == 2 || tok[2] == '\\' || tok[2] == '/')) ||
        (tlen >= 2 && tok[0] == '\\' && tok[1] == '\\')) {
        bb_push_bytes(out, s, slen);
        return true;
    }
    if (str_starts_ci(s, slen, "shell:") || str_starts_ci(s, slen, "ms-settings:") ||
        str_starts_ci(s, slen, "ms-windows-store:") || str_starts_ci(s, slen, "windowsdefender:")) {
        bb_push_bytes(out, s, slen);
        return true;
    }
    const char *ep = quoted ? tok : s;
    size_t flen = quoted ? tlen : slen;
    if (!quoted) {
        for (size_t i = 0; i < slen; i++) {
            uint8_t b = (uint8_t)s[i];
            if (b == ' ' || b == '\t' || b == '\r' || b == '\n') { flen = i; break; }
        }
    }
    static const char *const kRunExts[] = { ".exe",".msc",".cpl",".bat",".cmd",".ps1",".vbs",".reg",".msi" };
    for (size_t i = 0; i < sizeof(kRunExts) / sizeof(kRunExts[0]); i++) {
        size_t el = strlen(kRunExts[i]);
        if (flen > el && str_ends_ci(ep, flen, kRunExts[i])) {
            bb_push_bytes(out, s, slen);
            return true;
        }
    }
    return false;
}

void url_encode(const char *s, ByteBuf *out) {
    static const char hex[] = "0123456789ABCDEF";
    for (; *s; s++) {
        uint8_t b = (uint8_t)*s;
        if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') ||
            b == '-' || b == '_' || b == '.' || b == '~') {
            bb_push_byte(out, b);
        } else if (b == ' ') {
            bb_push_byte(out, '+');
        } else {
            uint8_t esc[3] = { '%', (uint8_t)hex[b >> 4], (uint8_t)hex[b & 15] };
            bb_push_bytes(out, esc, 3);
        }
    }
}

typedef struct {
    int32_t score;
    size_t idx;
} FileHit;

typedef struct {
    uint8_t name[64];
    uint16_t len;
    uint32_t mask;
} RootMeta;

typedef struct {
    const FileIndex *fi;
    const History *history;
    uint64_t now;
    const uint8_t *q8;
    size_t qlen;
    uint32_t qmask;
    int32_t min_score;
    uint16_t today;
    bool multi;
    const RootMeta *rmeta;
    size_t n_rmeta;
    size_t start;
    size_t end;
    FileHit top[TOP_K + 1];
    size_t n_top;
} ScanTask;

static size_t append_seg(uint8_t *dst, size_t pos, size_t cap, const uint8_t *src, size_t slen) {
    if (slen == 0 || pos >= cap) return pos;
    if (pos > 0 && pos < cap) dst[pos++] = ' ';
    size_t avail = cap - pos;
    if (slen > avail) slen = avail;
    memcpy(dst + pos, src, slen);
    return pos + slen;
}

static void scan_range(ScanTask *t) {
    const FileIndex *fi = t->fi;
    int32_t floor_s = t->min_score;
    size_t nt = 0;
    bool multi = t->multi;
    for (size_t i = t->start; i < t->end; i++) {
        uint32_t emask = fi->entries[i].mask;
        bool base_mask_ok = (emask & t->qmask) == t->qmask;
        uint32_t p1 = fi->entries[i].parent;
        uint32_t p2 = 0x80000000u;
        if (!base_mask_ok) {
            if (!multi) continue;
            uint32_t cm = emask;
            if ((p1 & 0x80000000u) == 0) {
                cm |= fi->entries[p1].mask;
                p2 = fi->entries[p1].parent;
                if ((p2 & 0x80000000u) == 0) {
                    cm |= fi->entries[p2].mask;
                } else {
                    size_t r = (size_t)(p2 & ~0x80000000u);
                    if (r < t->n_rmeta) cm |= t->rmeta[r].mask;
                }
            } else {
                size_t r = (size_t)(p1 & ~0x80000000u);
                if (r < t->n_rmeta) cm |= t->rmeta[r].mask;
            }
            if ((cm & t->qmask) != t->qmask) continue;
        }
        uint16_t nl = 0;
        const uint8_t *nm = fi_name(fi, i, &nl);
        int32_t s = base_mask_ok ? fz_score_query(t->q8, (int32_t)t->qlen, nm, (int32_t)nl, 0) : 0;
        int32_t path_pen = 0;
        if (s < floor_s && multi) {
            uint8_t comb[255];
            size_t cl = 0;
            cl = append_seg(comb, cl, sizeof(comb), nm, nl);
            if ((p1 & 0x80000000u) == 0) {
                uint16_t l1 = 0;
                const uint8_t *n1 = fi_name(fi, p1, &l1);
                cl = append_seg(comb, cl, sizeof(comb), n1, l1);
                uint32_t pp = fi->entries[p1].parent;
                if ((pp & 0x80000000u) == 0) {
                    uint16_t l2 = 0;
                    const uint8_t *n2 = fi_name(fi, pp, &l2);
                    cl = append_seg(comb, cl, sizeof(comb), n2, l2);
                } else {
                    size_t r = (size_t)(pp & ~0x80000000u);
                    if (r < t->n_rmeta) cl = append_seg(comb, cl, sizeof(comb), t->rmeta[r].name, t->rmeta[r].len);
                }
            } else {
                size_t r = (size_t)(p1 & ~0x80000000u);
                if (r < t->n_rmeta) cl = append_seg(comb, cl, sizeof(comb), t->rmeta[r].name, t->rmeta[r].len);
            }
            int32_t ps = fz_score_query(t->q8, (int32_t)t->qlen, comb, (int32_t)cl, 0);
            if (ps > s) { s = ps; path_pen = 150; }
        }
        if (s < floor_s) continue;
        uint16_t days = fi->entries[i].meta & ~DIR_BIT;
        uint16_t age = t->today > days ? (uint16_t)(t->today - days) : 0;
        int32_t rec = age <= 2 ? 300 : (age <= 14 ? 180 : (age <= 90 ? 60 : 0));
        uint32_t d = fi_depth(fi, i);
        uint32_t deep_d = d > 2 ? (d - 2 > 8 ? 8 : d - 2) : 0;
        int32_t hist = 0;
        if (t->history && history_knows_name(t->history, nm, nl)) {
            WBuf fp = {0};
            fi_full_path(fi, i, &fp);
            hist = history_boost(t->history, fp.data, fp.len, t->now);
            wb_free(&fp);
        }
        s = s - path_pen + rec - (int32_t)deep_d * 60 + hist;

        size_t lo = 0, hi = nt;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (t->top[mid].score >= s) lo = mid + 1;
            else hi = mid;
        }
        if (lo < TOP_K) {
            if (lo < nt) memmove(&t->top[lo + 1], &t->top[lo], (nt - lo) * sizeof(FileHit));
            t->top[lo] = (FileHit){ s, i };
            if (nt < TOP_K) nt++;
            else {
                int32_t nf = t->top[TOP_K - 1].score - 300 - 2250;
                if (nf > floor_s) floor_s = nf;
            }
        }
    }
    t->n_top = nt;
}

static DWORD WINAPI scan_worker(LPVOID p) {
    scan_range((ScanTask *)p);
    return 0;
}

static int cmp_file_hit_desc(const void *a, const void *b) {
    const FileHit *fa = (const FileHit *)a, *fb = (const FileHit *)b;
    if (fa->score != fb->score) return fa->score < fb->score ? 1 : -1;
    return fa->idx < fb->idx ? -1 : (fa->idx > fb->idx ? 1 : 0);
}

static size_t scan_files(const FileIndex *fi, const History *history, uint64_t now,
                         const uint8_t *q8, size_t qlen,
                         uint32_t qmask, int32_t min_s, uint16_t today, FileHit *out_hits) {
    size_t n = fi->n_entries;
    if (n == 0) return 0;
    bool multi = memchr(q8, ' ', qlen) != NULL;
    RootMeta rmeta[64];
    size_t n_rmeta = 0;
    if (multi && fi->n_roots > 0) {
        n_rmeta = fi->n_roots < 64 ? fi->n_roots : 64;
        for (size_t r = 0; r < n_rmeta; r++) {
            const wchar_t *rp = fi->roots[r];
            size_t rl = fi->root_lens[r];
            while (rl > 0 && rp[rl - 1] == L'\\') rl--;
            size_t st = rl;
            while (st > 0 && rp[st - 1] != L'\\') st--;
            ByteBuf rb = {0};
            if (rl > st) wtf8_push(&rb, (const uint16_t *)(rp + st), rl - st);
            size_t cl = rb.len < sizeof(rmeta[r].name) ? rb.len : sizeof(rmeta[r].name);
            if (cl > 0) memcpy(rmeta[r].name, rb.data, cl);
            rmeta[r].len = (uint16_t)cl;
            rmeta[r].mask = cl > 0 ? fi_char_mask(rmeta[r].name, cl) : 0u;
            bb_free(&rb);
        }
    }
    size_t n_threads = 1;
    if (n >= 200000) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        n_threads = si.dwNumberOfProcessors;
        if (n_threads < 1) n_threads = 1;
        if (n_threads > 8) n_threads = 8;
    }
    if (n_threads == 1) {
        ScanTask task;
        task.fi = fi; task.history = history; task.now = now;
        task.q8 = q8; task.qlen = qlen; task.qmask = qmask;
        task.min_score = min_s; task.today = today;
        task.multi = multi; task.rmeta = rmeta; task.n_rmeta = n_rmeta;
        task.start = 0; task.end = n; task.n_top = 0;
        scan_range(&task);
        memcpy(out_hits, task.top, task.n_top * sizeof(FileHit));
        return task.n_top;
    }

    ScanTask tasks[8];
    HANDLE threads[8];
    size_t chunk = (n + n_threads - 1) / n_threads;
    for (size_t i = 0; i < n_threads; i++) {
        size_t st = i * chunk;
        size_t en = st + chunk;
        if (en > n) en = n;
        tasks[i] = (ScanTask){ fi, history, now, q8, qlen, qmask, min_s, today, multi, rmeta, n_rmeta, st, en, {{0}}, 0 };
        threads[i] = (i > 0) ? CreateThread(NULL, 256 * 1024, scan_worker, &tasks[i], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL) : NULL;
    }

    scan_range(&tasks[0]);
    for (size_t i = 1; i < n_threads; i++) {
        if (threads[i]) {
            WaitForSingleObject(threads[i], INFINITE);
            CloseHandle(threads[i]);
        } else {
            scan_range(&tasks[i]);
        }
    }

    FileHit merged[8 * TOP_K];
    size_t nm = 0;
    for (size_t i = 0; i < n_threads; i++) {
        memcpy(merged + nm, tasks[i].top, tasks[i].n_top * sizeof(FileHit));
        nm += tasks[i].n_top;
    }
    qsort(merged, nm, sizeof(FileHit), cmp_file_hit_desc);
    if (nm > TOP_K) nm = TOP_K;
    memcpy(out_hits, merged, nm * sizeof(FileHit));
    return nm;
}

static void set_file_icon(const AppsCache *ac, bool dir, const uint8_t *ext, size_t elen, uint32_t *idx, uint16_t *glyph) {
    if (ac && dir && ac->folder_icon != NO_ICON) {
        *idx = ac->folder_icon; *glyph = GLYPH_FOLDER;
    } else if (ac && !dir) {
        uint32_t ei = apps_ext_icon(ac, ext, elen);
        if (ei != NO_ICON) { *idx = ei; *glyph = GLYPH_FILE; return; }
        *idx = NO_ICON; *glyph = GLYPH_FILE;
    } else {
        *idx = NO_ICON; *glyph = dir ? GLYPH_FOLDER : GLYPH_FILE;
    }
}

static int cmp_item_score_desc(const void *a, const void *b) {
    const ResultItem *ra = (const ResultItem *)a, *rb = (const ResultItem *)b;
    if (ra->score != rb->score) return ra->score < rb->score ? 1 : -1;
    int tc = _wcsicmp((const wchar_t *)ra->title, (const wchar_t *)rb->title);
    if (tc != 0) return tc;
    return _wcsicmp((const wchar_t *)ra->target, (const wchar_t *)rb->target);
}

static int cmp_fav_hit_desc(const void *a, const void *b) {
    const ResultItem *ra = (const ResultItem *)a, *rb = (const ResultItem *)b;
    if (ra->score != rb->score) return ra->score < rb->score ? 1 : -1;
    return ra->fav_rank < rb->fav_rank ? -1 : (ra->fav_rank > rb->fav_rank ? 1 : 0);
}

static bool w_eq(const uint16_t *a, size_t al, const uint16_t *b, size_t bl) {
    return al == bl && (al == 0 || memcmp(a, b, al * 2) == 0);
}

static bool w_ieq(const uint16_t *a, size_t al, const uint16_t *b, size_t bl) {
    return al == bl && (al == 0 || _wcsnicmp((const wchar_t *)a, (const wchar_t *)b, al) == 0);
}

static ResultItem make_item_w(ItemKind kind, const uint16_t *title, size_t tlen,
                              const uint16_t *target, size_t tgtlen,
                              uint32_t icon_idx, uint16_t glyph, int fav_rank, int32_t score) {
    ResultItem it;
    it.kind = kind;
    it.title = (uint16_t *)xwcsdup_n(title, tlen);
    it.title_len = tlen;
    it.target = (uint16_t *)xwcsdup_n(target, tgtlen);
    it.target_len = tgtlen;
    it.icon_idx = icon_idx;
    it.glyph = glyph;
    it.favorited = fav_rank >= 0;
    it.fav_rank = fav_rank;
    it.score = score;
    return it;
}

static size_t utf8_cp_count(const uint8_t *s, size_t len) {
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        if ((s[i] & 0xC0u) != 0x80u) n++;
    }
    return n;
}

static const char *strip_http_pfx(const char *s, size_t len, size_t *out_len) {
    if (len >= 8 && strncmp(s, "https://", 8) == 0) { *out_len = len - 8; return s + 8; }
    if (len >= 7 && strncmp(s, "http://", 7) == 0) { *out_len = len - 7; return s + 7; }
    *out_len = len;
    return s;
}

void search_run(const uint16_t *query, size_t qlen, const SearchCtx *cx, ResultList *out) {
    result_list_free(out);
    size_t max_rows = cx->max_rows > 0 ? cx->max_rows : MAX_ROWS;

    size_t qs_a = 0, qs_b = qlen;
    while (qs_a < qs_b && (query[qs_a] == L' ' || query[qs_a] == L'\t')) qs_a++;
    while (qs_b > qs_a && (query[qs_b - 1] == L' ' || query[qs_b - 1] == L'\t')) qs_b--;
    const uint16_t *q16 = query + qs_a;
    size_t q16_len = qs_b - qs_a;

    if (q16_len == 0) {
        const Favorites *favs = cx->favorites;
        for (size_t rank = 0; rank < favs->n_items && out->len < max_rows; rank++) {
            const FavRec *e = &favs->items[rank];
            const uint8_t *raw = favs->pool.data + e->off;
            WBuf target16 = {0};
            wtf8_decode(raw, e->len, &target16);
            if (config_is_hidden_w(cx->cfg, target16.data, target16.len)) {
                wb_free(&target16);
                continue;
            }
            if (e->kind == FAV_APP && cx->apps) {
                for (size_t i = 0; i < cx->apps->n_apps; i++) {
                    uint32_t ll = 0;
                    const uint16_t *l16 = apps_launch16(cx->apps, i, &ll);
                    if (w_eq(l16, ll, target16.data, target16.len)) {
                        uint32_t nl = 0;
                        const uint16_t *n16 = apps_name16(cx->apps, i, &nl);
                        uint32_t ic = cx->apps->apps[i].icon;
                        rl_push(out, make_item_w(KIND_APP, n16, nl, target16.data, target16.len,
                                                 ic, GLYPH_APP, (int)rank, 0));
                        break;
                    }
                }
            } else if (e->kind == FAV_COMMAND) {
                for (size_t i = 0; i < cx->cfg->n_commands; i++) {
                    const CustomCmd *c = &cx->cfg->commands[i];
                    if (strlen(c->target) == e->len && memcmp(c->target, raw, e->len) == 0) {
                        WBuf tw = {0};
                        utf8_to_wbuf(c->title, strlen(c->title), &tw);
                        rl_push(out, make_item_w(KIND_COMMAND, tw.data, tw.len, target16.data, target16.len,
                                                 NO_ICON, cmd_glyph(c->title, c->target), (int)rank, 0));
                        wb_free(&tw);
                        break;
                    }
                }
            } else if (e->kind == FAV_URL) {
                size_t cl = 0;
                const char *clean = strip_http_pfx((const char *)raw, e->len, &cl);
                WBuf tw = {0};
                utf8_to_wbuf(clean, cl, &tw);
                rl_push(out, make_item_w(KIND_URL, tw.data, tw.len, target16.data, target16.len,
                                         NO_ICON, GLYPH_WEB, (int)rank, 0));
                wb_free(&tw);
            } else if (e->kind == FAV_RUN) {
                const uint16_t *tt = target16.data;
                size_t tl = target16.len;
                if (tl > 1 && tt[0] == L'>') { tt++; tl--; }
                rl_push(out, make_item_w(KIND_RUN, tt, tl, target16.data, target16.len,
                                         NO_ICON, GLYPH_RUN, (int)rank, 0));
            } else if (e->kind == FAV_FILE || e->kind == FAV_FOLDER) {
                bool dir = (e->kind == FAV_FOLDER);
                const uint8_t *nb = raw;
                size_t nbl = e->len;
                for (size_t p = e->len; p > 0; p--) {
                    if (raw[p - 1] == '\\') { nb = raw + p; nbl = e->len - p; break; }
                }
                WBuf tw = {0};
                wtf8_decode(nb, nbl, &tw);
                if (tw.len == 0) wb_push_slice(&tw, target16.data, target16.len);
                const uint8_t *ext = NULL;
                size_t elen = 0;
                if (!dir) {
                    for (size_t p = nbl; p > 0; p--) {
                        if (nb[p - 1] == '.') {
                            if (p > 1 && nbl - (p - 1) <= 16) { ext = nb + p; elen = nbl - p; }
                            break;
                        }
                    }
                }
                uint32_t ic = NO_ICON;
                uint16_t gl = GLYPH_FILE;
                set_file_icon(cx->apps, dir, ext, elen, &ic, &gl);
                rl_push(out, make_item_w(dir ? KIND_FOLDER : KIND_FILE, tw.data, tw.len,
                                         target16.data, target16.len, ic, gl, (int)rank, 0));
                wb_free(&tw);
            }
            wb_free(&target16);
        }
        return;
    }

    ByteBuf qs = {0};
    wtf8_push(&qs, q16, q16_len);

    ByteBuf det_run = {0}, det_url = {0};
    bool has_run = detect_run((const char *)qs.data, &det_run);
    bool has_url = !has_run && detect_url((const char *)qs.data, &det_url);

    ByteBuf ql = {0};
    for (size_t i = 0; i < q16_len; ) {
        uint16_t c = q16[i];
        if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') {
            bb_push_byte(&ql, ' ');
            while (i < q16_len && (q16[i] == L' ' || q16[i] == L'\t' || q16[i] == L'\r' || q16[i] == L'\n')) i++;
        } else {
            size_t st = i;
            while (i < q16_len && q16[i] != L' ' && q16[i] != L'\t' && q16[i] != L'\r' && q16[i] != L'\n') i++;
            wtf8_push(&ql, q16 + st, i - st);
        }
    }
    if (ql.data) fz_fold_inplace(ql.data, ql.len);
    const uint8_t *q8 = ql.data;
    size_t q8_len = ql.len;
    uint64_t now = now_secs();

    ResultList apps = {0};
    if (cx->apps) {
        for (size_t i = 0; i < cx->apps->n_apps; i++) {
            uint32_t n8l = 0;
            const uint8_t *n8 = apps_name8(cx->apps, i, &n8l);
            int32_t s = fz_score_query(q8, (int32_t)q8_len, n8, (int32_t)n8l, 1);
            if (s <= 0) continue;
            uint32_t ll = 0;
            const uint16_t *l16 = apps_launch16(cx->apps, i, &ll);
            if (config_is_hidden_w(cx->cfg, l16, ll)) continue;
            int fr = favorites_rank(cx->favorites, FAV_APP, l16, ll);
            int32_t score = s + history_boost(cx->history, l16, ll, now);
            uint32_t nl = 0;
            const uint16_t *n16 = apps_name16(cx->apps, i, &nl);
            rl_push(&apps, make_item_w(KIND_APP, n16, nl, l16, ll, cx->apps->apps[i].icon, GLYPH_APP, fr, score));
        }
        if (apps.len > 1) {
            qsort(apps.items, apps.len, sizeof(ResultItem), cmp_item_score_desc);
            size_t w = 1;
            for (size_t i = 1; i < apps.len; i++) {
                size_t dup_j = w;
                for (size_t j = 0; j < w; j++) {
                    if (w_ieq(apps.items[i].title, apps.items[i].title_len,
                              apps.items[j].title, apps.items[j].title_len)) {
                        dup_j = j;
                        break;
                    }
                }
                if (dup_j < w) {
                    if (apps.items[i].favorited && !apps.items[dup_j].favorited) {
                        free(apps.items[dup_j].title);
                        free(apps.items[dup_j].target);
                        apps.items[dup_j] = apps.items[i];
                    } else {
                        free(apps.items[i].title);
                        free(apps.items[i].target);
                    }
                } else {
                    apps.items[w++] = apps.items[i];
                }
            }
            apps.len = w;
        }
    }

    size_t q_chars = utf8_cp_count(q8, q8_len);
    bool has_space = memchr(q8, ' ', q8_len) != NULL;
    int32_t cmd_min = has_space ? 4000 : 6000;

    ResultList cmds = {0};
    if (q_chars >= 2) {
        bool apps_boosted = false;
        for (size_t i = 0; i < cx->cfg->n_commands; i++) {
            const CustomCmd *c = &cx->cfg->commands[i];
            if (config_is_hidden_str(cx->cfg, c->target)) continue;
            int32_t best = fz_score_query(q8, (int32_t)q8_len, (const uint8_t *)c->title, (int32_t)strlen(c->title), 0);
            for (size_t j = 0; j < c->n_aliases; j++) {
                int32_t s = fz_score_query(q8, (int32_t)q8_len, (const uint8_t *)c->aliases[j], (int32_t)strlen(c->aliases[j]), 0);
                if (s > best) best = s;
            }
            if (best >= cmd_min) {
                WBuf tw = {0}, gw = {0};
                utf8_to_wbuf(c->title, strlen(c->title), &tw);
                utf8_to_wbuf(c->target, strlen(c->target), &gw);
                int fr = favorites_rank(cx->favorites, FAV_COMMAND, gw.data, gw.len);
                bool dup_app = false;
                if (fr < 0) {
                    for (size_t a = 0; a < apps.len; a++) {
                        if (w_ieq(apps.items[a].title, apps.items[a].title_len, tw.data, tw.len)) {
                            if (best > apps.items[a].score) {
                                apps.items[a].score = best;
                                apps_boosted = true;
                            }
                            dup_app = true;
                            break;
                        }
                    }
                }
                if (!dup_app) {
                    int32_t cscore = best + 200 + history_boost(cx->history, gw.data, gw.len, now);
                    rl_push(&cmds, make_item_w(KIND_COMMAND, tw.data, tw.len, gw.data, gw.len,
                                               NO_ICON, cmd_glyph(c->title, c->target), fr, cscore));
                }
                wb_free(&tw);
                wb_free(&gw);
            }
        }
        if (apps_boosted && apps.len > 1) qsort(apps.items, apps.len, sizeof(ResultItem), cmp_item_score_desc);
        if (cmds.len > 1) qsort(cmds.items, cmds.len, sizeof(ResultItem), cmp_item_score_desc);
    }

    size_t app_cap = max_rows <= MAX_ROWS ? 6 : (max_rows * 6 + MAX_ROWS - 1) / MAX_ROWS;
    size_t cmd_cap = max_rows <= MAX_ROWS ? 5 : (max_rows * 5 + MAX_ROWS - 1) / MAX_ROWS;
    size_t file_cap = max_rows <= MAX_ROWS ? 6 : (max_rows * 6 + MAX_ROWS - 1) / MAX_ROWS;

    ResultList files = {0};
    if (cx->files && q_chars >= 2) {
        int32_t min_s = q_chars < 3 ? 7001 : 4000;
        uint16_t today = today_days();
        uint32_t qmask = fi_char_mask(q8, q8_len);
        FileHit hits[TOP_K];
        size_t nh = scan_files(cx->files, cx->history, now, q8, q8_len, qmask, min_s, today, hits);
        size_t flim = file_cap + 1;
        size_t non_fav = 0;
        for (size_t i = 0; i < nh; i++) {
            size_t idx = hits[i].idx;
            bool dir = (cx->files->entries[idx].meta & DIR_BIT) != 0;
            ItemKind kind = dir ? KIND_FOLDER : KIND_FILE;
            WBuf target = {0};
            fi_full_path(cx->files, idx, &target);
            if (config_is_hidden_w(cx->cfg, target.data, target.len)) { wb_free(&target); continue; }
            int fr = favorites_rank(cx->favorites, kind_to_fav(kind), target.data, target.len);
            if (fr < 0 && non_fav >= flim) { wb_free(&target); continue; }
            if (fr < 0) non_fav++;
            WBuf title = {0};
            uint16_t nl = 0;
            const uint8_t *nm = fi_name(cx->files, idx, &nl);
            wtf8_decode(nm, nl, &title);
            size_t elen = 0;
            const uint8_t *ext = fi_ext(cx->files, idx, &elen);
            uint32_t ic = NO_ICON;
            uint16_t gl = GLYPH_FILE;
            set_file_icon(cx->apps, dir, ext, elen, &ic, &gl);
            rl_push(&files, make_item_w(kind, title.data, title.len, target.data, target.len, ic, gl, fr, hits[i].score));
            wb_free(&title);
            wb_free(&target);
        }
        if (cx->favorites && cx->favorites->n_items > 0) {
            const Favorites *favs = cx->favorites;
            for (size_t rank = 0; rank < favs->n_items; rank++) {
                const FavRec *e = &favs->items[rank];
                if (e->kind != FAV_FILE && e->kind != FAV_FOLDER) continue;
                const uint8_t *raw = favs->pool.data + e->off;
                WBuf target16 = {0};
                wtf8_decode(raw, e->len, &target16);
                if (config_is_hidden_w(cx->cfg, target16.data, target16.len)) {
                    wb_free(&target16);
                    continue;
                }
                bool seen = false;
                for (size_t j = 0; j < files.len; j++) {
                    if (w_ieq(files.items[j].target, files.items[j].target_len, target16.data, target16.len)) {
                        seen = true;
                        break;
                    }
                }
                if (seen) { wb_free(&target16); continue; }
                const uint8_t *nb = raw;
                size_t nbl = e->len;
                for (size_t p = e->len; p > 0; p--) {
                    if (raw[p - 1] == '\\' || raw[p - 1] == '/') { nb = raw + p; nbl = e->len - p; break; }
                }
                int32_t sc = fz_score_query(q8, (int32_t)q8_len, nb, (int32_t)nbl, 0);
                if (sc < min_s && has_space && nb > raw) {
                    uint8_t comb[255];
                    size_t cl = append_seg(comb, 0, sizeof(comb), nb, nbl);
                    size_t pe = (size_t)(nb - raw);
                    while (pe > 0 && (raw[pe - 1] == '\\' || raw[pe - 1] == '/')) pe--;
                    for (int lvl = 0; lvl < 2 && pe > 0; lvl++) {
                        size_t ps = pe;
                        while (ps > 0 && raw[ps - 1] != '\\' && raw[ps - 1] != '/') ps--;
                        cl = append_seg(comb, cl, sizeof(comb), raw + ps, pe - ps);
                        pe = ps;
                        while (pe > 0 && (raw[pe - 1] == '\\' || raw[pe - 1] == '/')) pe--;
                    }
                    int32_t ps_sc = fz_score_query(q8, (int32_t)q8_len, comb, (int32_t)cl, 0);
                    if (ps_sc > sc) sc = ps_sc > 150 ? ps_sc - 150 : 0;
                }
                if (sc >= min_s) {
                    bool dir = (e->kind == FAV_FOLDER);
                    WBuf tw = {0};
                    wtf8_decode(nb, nbl, &tw);
                    if (tw.len == 0) wb_push_slice(&tw, target16.data, target16.len);
                    const uint8_t *ext = NULL;
                    size_t elen = 0;
                    if (!dir) {
                        for (size_t p = nbl; p > 0; p--) {
                            if (nb[p - 1] == '.') {
                                if (p > 1 && nbl - (p - 1) <= 16) { ext = nb + p; elen = nbl - p; }
                                break;
                            }
                        }
                    }
                    uint32_t ic = NO_ICON;
                    uint16_t gl = GLYPH_FILE;
                    set_file_icon(cx->apps, dir, ext, elen, &ic, &gl);
                    int32_t fscore = sc + history_boost(cx->history, target16.data, target16.len, now);
                    rl_push(&files, make_item_w(dir ? KIND_FOLDER : KIND_FILE, tw.data, tw.len,
                                                target16.data, target16.len, ic, gl, (int)rank, fscore));
                    wb_free(&tw);
                }
                wb_free(&target16);
            }
        }
        if (files.len > 1) qsort(files.items, files.len, sizeof(ResultItem), cmp_item_score_desc);
    }

    if (has_run && !config_is_hidden_str(cx->cfg, (const char *)det_run.data)) {
        WBuf gw = {0};
        utf8_to_wbuf((const char *)det_run.data, det_run.len, &gw);
        const uint16_t *tt = gw.data;
        size_t tl = gw.len;
        if (tl > 1 && tt[0] == L'>') { tt++; tl--; }
        int fr = favorites_rank(cx->favorites, FAV_RUN, gw.data, gw.len);
        rl_push(out, make_item_w(KIND_RUN, tt, tl, gw.data, gw.len, NO_ICON, GLYPH_RUN, fr, 20000));
        wb_free(&gw);
    } else if (has_url && !config_is_hidden_str(cx->cfg, (const char *)det_url.data)) {
        WBuf gw = {0}, tw = {0};
        utf8_to_wbuf((const char *)det_url.data, det_url.len, &gw);
        size_t dl = 0;
        const char *disp = strip_http_pfx((const char *)det_url.data, det_url.len, &dl);
        utf8_to_wbuf(disp, dl, &tw);
        int fr = favorites_rank(cx->favorites, FAV_URL, gw.data, gw.len);
        rl_push(out, make_item_w(KIND_URL, tw.data, tw.len, gw.data, gw.len, NO_ICON, GLYPH_WEB, fr, 20000));
        wb_free(&tw);
        wb_free(&gw);
    }

    ResultList fav_hits = {0}, r_apps = {0}, r_cmds = {0}, r_files = {0};
    ResultList *srcs[3] = { &apps, &cmds, &files };
    ResultList *rests[3] = { &r_apps, &r_cmds, &r_files };
    int32_t fav_min = has_space ? 4000 : 6000;
    for (int s = 0; s < 3; s++) {
        for (size_t i = 0; i < srcs[s]->len; i++) {
            ResultItem it = srcs[s]->items[i];
            if (it.favorited && it.score >= fav_min) rl_push(&fav_hits, it);
            else rl_push(rests[s], it);
        }
        free(srcs[s]->items);
        srcs[s]->items = NULL; srcs[s]->len = 0; srcs[s]->cap = 0;
    }

    if (fav_hits.len > 1) qsort(fav_hits.items, fav_hits.len, sizeof(ResultItem), cmp_fav_hit_desc);
    for (size_t i = 0; i < fav_hits.len; i++) {
        if (out->len < max_rows) rl_push(out, fav_hits.items[i]);
        else { free(fav_hits.items[i].title); free(fav_hits.items[i].target); }
    }
    free(fav_hits.items);

    size_t a_off = 0, c_off = 0, f_off = 0;
    if (out->len == 0) {
        const int32_t APP_BIAS = 1500;
        int best_k = -1;
        int32_t best_s = INT32_MIN;
        if (r_apps.len > 0 && r_apps.items[0].score + APP_BIAS > best_s) { best_s = r_apps.items[0].score + APP_BIAS; best_k = 0; }
        if (r_cmds.len > 0 && r_cmds.items[0].score + APP_BIAS > best_s) { best_s = r_cmds.items[0].score + APP_BIAS; best_k = 1; }
        if (r_files.len > 0 && r_files.items[0].score > best_s) { best_s = r_files.items[0].score; best_k = 2; }
        if (best_k == 0) { rl_push(out, r_apps.items[0]); a_off = 1; }
        else if (best_k == 1) { rl_push(out, r_cmds.items[0]); c_off = 1; }
        else if (best_k == 2) { rl_push(out, r_files.items[0]); f_off = 1; }
    }

    size_t budget = out->len < max_rows ? max_rows - out->len : 0;
    size_t n_apps = (r_apps.len - a_off) < app_cap ? (r_apps.len - a_off) : app_cap;
    size_t n_cmds = (r_cmds.len - c_off) < cmd_cap ? (r_cmds.len - c_off) : cmd_cap;
    size_t n_files = (r_files.len - f_off) < file_cap ? (r_files.len - f_off) : file_cap;
    while (n_cmds + n_apps + n_files > budget) {
        if (n_files >= n_apps && n_files >= n_cmds && n_files > 0) n_files--;
        else if (n_apps >= n_cmds && n_apps > 0) n_apps--;
        else if (n_cmds > 0) n_cmds--;
        else break;
    }

    for (size_t i = a_off; i < r_apps.len; i++) {
        if (i < a_off + n_apps) rl_push(out, r_apps.items[i]);
        else { free(r_apps.items[i].title); free(r_apps.items[i].target); }
    }
    for (size_t i = c_off; i < r_cmds.len; i++) {
        if (i < c_off + n_cmds) rl_push(out, r_cmds.items[i]);
        else { free(r_cmds.items[i].title); free(r_cmds.items[i].target); }
    }
    for (size_t i = f_off; i < r_files.len; i++) {
        if (i < f_off + n_files) rl_push(out, r_files.items[i]);
        else { free(r_files.items[i].title); free(r_files.items[i].target); }
    }
    free(r_apps.items);
    free(r_cmds.items);
    free(r_files.items);
    bb_free(&ql);
    bb_free(&det_url);
    bb_free(&det_run);
    bb_free(&qs);
}
