#include "lyaris.h"
#include <string.h>

static inline float ly_fabsf(float x) { return x < 0.0f ? -x : x; }
static inline float ly_fminf(float a, float b) { return a < b ? a : b; }
static inline float ly_fmaxf(float a, float b) { return a > b ? a : b; }
static inline float ly_sqrtf(float x) {
    float r;
    __asm__("sqrtss %1, %0" : "=x"(r) : "x"(x));
    return r;
}
static inline float ly_floorf(float x) {
    if (!(x < 8388608.0f && x > -8388608.0f)) return x;
    int32_t i = (int32_t)x;
    float f = (float)i;
    return (x < f) ? (f - 1.0f) : f;
}
static inline float ly_ceilf(float x) {
    if (!(x < 8388608.0f && x > -8388608.0f)) return x;
    int32_t i = (int32_t)x;
    float f = (float)i;
    return (x > f) ? (f + 1.0f) : f;
}

#define MAXN 255
#define NEG (-1000000)

static const uint64_t SEP_MASK[4] = {
    (1ULL << 32) | (1ULL << 38) | (1ULL << 39) | (1ULL << 40) | (1ULL << 41) |
    (1ULL << 43) | (1ULL << 44) | (1ULL << 45) | (1ULL << 46) | (1ULL << 47) |
    (1ULL << 58),
    (1ULL << (91 - 64)) | (1ULL << (92 - 64)) | (1ULL << (93 - 64)) | (1ULL << (95 - 64)),
    0ULL,
    0ULL,
};

static inline int is_sep(uint8_t c) {
    return (int)((SEP_MASK[c >> 6] >> (c & 63)) & 1ULL);
}

static __attribute__((noinline, cold)) void fold_utf8(uint8_t *b, size_t len) {
    for (size_t i = 1; i < len; i++) {
        uint8_t p = b[i - 1], c = b[i];
        if (p == 0xC3) {
            if (c >= 0x80 && c <= 0x9E && c != 0x97) b[i] = (uint8_t)(c + 0x20);
        } else if (p == 0xC4) {
            if ((c >= 0x80 && c <= 0xB7 && (c & 1) == 0 && c != 0xB0) || (c >= 0xB9 && c <= 0xBE && (c & 1) == 1))
                b[i] = (uint8_t)(c + 1);
        } else if (p == 0xC5) {
            if ((c >= 0x81 && c <= 0x88 && (c & 1) == 1) || (c >= 0x8A && c <= 0xB7 && (c & 1) == 0) ||
                (c >= 0xB9 && c <= 0xBE && (c & 1) == 1))
                b[i] = (uint8_t)(c + 1);
            else if (c == 0xB8) { b[i - 1] = 0xC3; b[i] = 0xBF; }
        } else if (p == 0xCE) {
            if (c >= 0x91 && c <= 0x9F) b[i] = (uint8_t)(c + 0x20);
            else if (c >= 0xA0 && c <= 0xAB && c != 0xA2) { b[i - 1] = 0xCF; b[i] = (uint8_t)(c - 0x20); }
        } else if (p == 0xD0) {
            if (c >= 0x90 && c <= 0x9F) b[i] = (uint8_t)(c + 0x20);
            else if (c >= 0xA0 && c <= 0xAF) { b[i - 1] = 0xD1; b[i] = (uint8_t)(c - 0x20); }
            else if (c >= 0x80 && c <= 0x8F) { b[i - 1] = 0xD1; b[i] = (uint8_t)(c + 0x10); }
        }
    }
}

void fz_fold_inplace(uint8_t *b, size_t len) {
    unsigned hi = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t c = b[i];
        b[i] = (uint8_t)(c + (((unsigned)(c - 'A') < 26u) << 5));
        hi |= c;
    }
    if (hi & 0x80) fold_utf8(b, len);
}

static int fold(const uint8_t *s, int slen, uint8_t *b) {
    int n = slen > MAXN ? MAXN : slen;
    if (slen > MAXN) {
        while (n > 0 && (s[n] & 0xC0u) == 0x80u) n--;
    }
    memcpy(b, s, (size_t)n);
    fz_fold_inplace(b, (size_t)n);
    return n;
}

static int utf8_to_cps(const uint8_t *b, int n, uint32_t *out, uint8_t *ws_in, uint8_t *ws_out, int cap) {
    int cnt = 0, i = 0;
    while (i < n && cnt < cap) {
        uint8_t c = b[i];
        uint32_t cp;
        int step;
        if (c < 0x80) { cp = c; step = 1; }
        else if ((c & 0xE0) == 0xC0 && i + 1 < n) {
            cp = ((uint32_t)(c & 0x1F) << 6) | (b[i + 1] & 0x3F);
            step = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < n) {
            cp = ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(b[i + 1] & 0x3F) << 6) | (b[i + 2] & 0x3F);
            step = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < n) {
            cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(b[i + 1] & 0x3F) << 12) |
                 ((uint32_t)(b[i + 2] & 0x3F) << 6) | (b[i + 3] & 0x3F);
            step = 4;
        } else {
            cp = c; step = 1;
        }
        out[cnt] = cp;
        if (ws_out) ws_out[cnt] = ws_in ? ws_in[i] : 1;
        cnt++;
        i += step;
    }
    return cnt;
}

static int fuzzy_dp_u32(const uint32_t *q, int qlen, const uint32_t *b, const uint8_t *ws, int n) {
    static const int BASE = 16, WORD = 30, FIRST = 20, CONSEC = 20, GAP = 2;
    int rowa[MAXN], rowb[MAXN];
    int *prev = rowa, *cur = rowb;

    for (int j = 0; j < n; j++) {
        if (b[j] != q[0] || !ws[j]) { prev[j] = NEG; continue; }
        int lead = j < 10 ? j : 10;
        prev[j] = BASE + (ws[j] ? WORD : 0) + (j == 0 ? FIRST : 0) - lead;
    }
    for (int i = 1; i < qlen; i++) {
        int g = NEG;
        for (int j = 0; j < n; j++) {
            if (j >= 2) {
                int cand = prev[j - 2] > NEG ? prev[j - 2] - GAP : NEG;
                g = (g > NEG ? g - GAP : NEG);
                if (cand > g) g = cand;
            }
            if (b[j] != q[i]) { cur[j] = NEG; continue; }
            int bonus = BASE + (ws[j] ? WORD : 0);
            int best = NEG;
            if (j > 0 && prev[j - 1] > NEG) best = prev[j - 1] + bonus + CONSEC;
            if (g > NEG && g + bonus > best) best = g + bonus;
            cur[j] = best;
        }
        int *t = prev; prev = cur; cur = t;
    }
    int best = NEG;
    for (int j = 0; j < n; j++) if (prev[j] > best) best = prev[j];
    return best;
}

static inline int word_start(const uint8_t *s, int i) {
    if (i == 0) return 1;
    uint8_t c = s[i], p = s[i - 1];
    if ((c & 0xC0) == 0x80) return 0;
    if (is_sep(p)) return !is_sep(c);
    int pl = p >= 'a' && p <= 'z', pu = p >= 'A' && p <= 'Z';
    if (c >= 'A' && c <= 'Z' && (pl || p >= 0x80)) return 1;
    if (c >= '0' && c <= '9' && (pl || pu)) return 1;
    return 0;
}

static inline int is_cjk_cp(uint32_t cp) {
    return (cp >= 0x3040u && cp <= 0x30FFu) ||
           (cp >= 0x3400u && cp <= 0x4DBFu) ||
           (cp >= 0x4E00u && cp <= 0x9FFFu) ||
           (cp >= 0xAC00u && cp <= 0xD7AFu);
}

static __attribute__((noinline, cold)) int32_t fz_fuzzy_utf8(const uint8_t *q, int qlen, const uint8_t *b, const uint8_t *s, int n, int lenpen) {
    uint32_t qc[MAXN], bc[MAXN];
    uint8_t ws_b[MAXN], ws_c[MAXN];
    int qcn = utf8_to_cps(q, qlen, qc, NULL, NULL, MAXN);
    if (qcn < 2) return 0;
    for (int i = 0; i < n; i++) ws_b[i] = (uint8_t)word_start(s, i);
    int bcn = utf8_to_cps(b, n, bc, ws_b, ws_c, MAXN);
    for (int i = 0; i < bcn; i++) {
        if (is_cjk_cp(bc[i])) ws_c[i] = 1;
        else if (i > 0 && is_cjk_cp(bc[i - 1])) ws_c[i] = 1;
    }
    int qi = 0;
    for (int i = 0; i < bcn && qi < qcn; i++) if (bc[i] == qc[qi]) qi++;
    if (qi < qcn) return 0;
    int qn = qcn > 64 ? 64 : qcn;
    int raw = fuzzy_dp_u32(qc, qn, bc, ws_c, bcn);
    if (raw < qn * 22) return 0;
    int maxraw = qn * 66 + 20;
    int sc = 1000 + (raw * 3000) / maxraw - lenpen * 3;
    if (sc > 4999) sc = 4999;
    return sc < 1 ? 1 : sc;
}

static int fuzzy_dp(const uint8_t *q, int qlen, const uint8_t *b, const uint8_t *ws, int n) {
    static const int BASE = 16, WORD = 30, FIRST = 20, CONSEC = 20, GAP = 2;
    int rowa[MAXN], rowb[MAXN];
    int *prev = rowa, *cur = rowb;

    for (int j = 0; j < n; j++) {
        if (b[j] != q[0] || !ws[j]) { prev[j] = NEG; continue; }
        int lead = j < 10 ? j : 10;
        prev[j] = BASE + (ws[j] ? WORD : 0) + (j == 0 ? FIRST : 0) - lead;
    }
    for (int i = 1; i < qlen; i++) {
        int g = NEG;
        for (int j = 0; j < n; j++) {
            if (j >= 2) {
                int cand = prev[j - 2] > NEG ? prev[j - 2] - GAP : NEG;
                g = (g > NEG ? g - GAP : NEG);
                if (cand > g) g = cand;
            }
            if (b[j] != q[i]) { cur[j] = NEG; continue; }
            int bonus = BASE + (ws[j] ? WORD : 0);
            int best = NEG;
            if (j > 0 && prev[j - 1] > NEG) best = prev[j - 1] + bonus + CONSEC;
            if (g > NEG && g + bonus > best) best = g + bonus;
            cur[j] = best;
        }
        int *t = prev; prev = cur; cur = t;
    }
    int best = NEG;
    for (int j = 0; j < n; j++) if (prev[j] > best) best = prev[j];
    return best;
}

#if defined(__GNUC__) && !defined(__clang__)
#define LY_HOT __attribute__((optimize("O3")))
#else
#define LY_HOT
#endif

LY_HOT int32_t fz_score(const uint8_t *q, int32_t qlen, const uint8_t *s, int32_t slen, int32_t allow_fuzzy) {
    uint8_t b[MAXN];
    if (qlen <= 0 || slen <= 0) return 0;
    int n = fold(s, slen, b);
    if (qlen > n) return 0;

    int lenpen = n - qlen;
    if (lenpen > 60) lenpen = 60;

    if (n == qlen && memcmp(b, q, (size_t)n) == 0) return 10000;

    int first_sub = -1, first_ws = -1;
    const uint8_t q0 = q[0];
    const uint8_t *p = b, *end = b + n - qlen + 1;
    while (p < end && (p = memchr(p, q0, (size_t)(end - p))) != NULL) {
        int i = (int)(p - b);
        if (memcmp(p, q, (size_t)qlen) == 0) {
            if (first_sub < 0) first_sub = i;
            if (word_start(s, i)) { first_ws = i; break; }
        }
        p++;
    }
    if (first_ws == 0) return 9000 - lenpen * 10;
    if (first_ws > 0) {
        int sc = 8000 - first_ws * 15 - lenpen * 5;
        return sc < 7001 ? 7001 : sc;
    }

    if (qlen >= 2) {
        int qi = 0;
        for (int i = 0; i < n && qi < qlen; i++)
            if (b[i] == q[qi] && word_start(s, i)) qi++;
        if (qi == qlen) {
            int sc = 7000 - lenpen * 5;
            return sc < 6001 ? 6001 : sc;
        }
    }

    if (first_sub >= 0) {
        int sc = 6000 - first_sub * 15 - lenpen * 5;
        return sc < 5001 ? 5001 : sc;
    }

    if (!allow_fuzzy || qlen < 2) return 0;

    unsigned qhi = 0;
    for (int i = 0; i < qlen; i++) qhi |= q[i];

    if (qhi & 0x80) return fz_fuzzy_utf8(q, qlen, b, s, n, lenpen);

    {
        int qi = 0;
        for (int i = 0; i < n && qi < qlen; i++) if (b[i] == q[qi]) qi++;
        if (qi < qlen) return 0;
    }
    uint8_t ws[MAXN];
    for (int i = 0; i < n; i++) ws[i] = (uint8_t)word_start(s, i);
    int qn = qlen > 64 ? 64 : qlen;
    int raw = fuzzy_dp(q, qn, b, ws, n);
    if (raw < qn * 22) return 0;
    int maxraw = qn * 66 + 20;
    int sc = 1000 + (raw * 3000) / maxraw - lenpen * 3;
    if (sc > 4999) sc = 4999;
    return sc < 1 ? 1 : sc;
}

int32_t fz_score_query(const uint8_t *q, int32_t qlen, const uint8_t *s, int32_t slen, int32_t allow_fuzzy) {
    while (qlen > 0 && *q == ' ') { q++; qlen--; }
    while (qlen > 0 && q[qlen - 1] == ' ') qlen--;
    if (qlen <= 0) return 0;
    int32_t whole = fz_score(q, qlen, s, slen, allow_fuzzy);
    if (whole >= 5001) return whole;

    int terms = 0, sum = 0, minv = 1 << 30;
    int i = 0;
    while (i < qlen) {
        while (i < qlen && q[i] == ' ') i++;
        int st = i;
        while (i < qlen && q[i] != ' ') i++;
        if (i > st) {
            int sc = fz_score(q + st, i - st, s, slen, 0);
            if (sc < 5001) return whole;
            terms++;
            sum += sc;
            if (sc < minv) minv = sc;
        }
    }
    if (terms < 2) return whole;
    int sc = 4000 + (minv - 5000) / 5 + (sum / terms - 5000) / 10;
    if (sc > 5000) sc = 5000;
    return sc > whole ? sc : whole;
}

static inline uint32_t premul(uint32_t argb, uint32_t cov) {
    uint32_t a = ((argb >> 24) * cov + 127) / 255;
    uint32_t r = (((argb >> 16) & 255) * a + 127) / 255;
    uint32_t g = (((argb >> 8) & 255) * a + 127) / 255;
    uint32_t b = ((argb & 255) * a + 127) / 255;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static inline uint32_t over(uint32_t d, uint32_t s) {
    uint32_t sa = s >> 24;
    if (sa == 255) return s;
    if (sa == 0 && (s & 0xFFFFFF) == 0) return d;
    uint32_t ia = 255 - sa;
    uint32_t rb = (d & 0x00FF00FF) * ia + 0x00800080;
    uint32_t ag = ((d >> 8) & 0x00FF00FF) * ia + 0x00800080;
    rb = ((rb + ((rb >> 8) & 0x00FF00FF)) >> 8) & 0x00FF00FF;
    ag = ((ag + ((ag >> 8) & 0x00FF00FF))) & 0xFF00FF00;
    return s + (rb | ag);
}

void rs_clear(rs_surface *s, uint32_t argb) {
    uint32_t p = premul(argb, 255);
    if (s->stride == s->w) {
        size_t total = (size_t)s->w * (size_t)s->h;
        uint32_t *px = s->px;
        for (size_t i = 0; i < total; i++) px[i] = p;
        return;
    }
    for (int y = 0; y < s->h; y++) {
        uint32_t *row = s->px + (size_t)y * s->stride;
        for (int x = 0; x < s->w; x++) row[x] = p;
    }
}

static inline int clip(const rs_surface *s, int *x, int *y, int *w, int *h) {
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*x + *w > s->w) *w = s->w - *x;
    if (*y + *h > s->h) *h = s->h - *y;
    return *w > 0 && *h > 0;
}

void rs_zero_rect(rs_surface *s, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!clip(s, &x, &y, &w, &h)) return;
    size_t row_bytes = (size_t)w * sizeof(uint32_t);
    for (int j = 0; j < h; j++) {
        memset(s->px + (size_t)(y + j) * s->stride + x, 0, row_bytes);
    }
}

void rs_fill_rect(rs_surface *s, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t argb) {
    if (!clip(s, &x, &y, &w, &h)) return;
    uint32_t p = premul(argb, 255);
    if ((p >> 24) == 255) {
        for (int j = 0; j < h; j++) {
            uint32_t *row = s->px + (size_t)(y + j) * s->stride + x;
            for (int i = 0; i < w; i++) row[i] = p;
        }
        return;
    }
    for (int j = 0; j < h; j++) {
        uint32_t *row = s->px + (size_t)(y + j) * s->stride + x;
        for (int i = 0; i < w; i++) row[i] = over(row[i], p);
    }
}

void rs_fill_round(rs_surface *s, float fx, float fy, float fw, float fh, float r, uint32_t argb) {
    int x0 = (int)ly_floorf(fx), y0 = (int)ly_floorf(fy);
    int x1 = (int)ly_ceilf(fx + fw), y1 = (int)ly_ceilf(fy + fh);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;
    float cx = fx + fw * 0.5f, cy = fy + fh * 0.5f;
    float hx = fw * 0.5f - r, hy = fh * 0.5f - r;
    uint32_t solid = premul(argb, 255);
    int ix0 = (int)ly_ceilf(fx + r + 0.5f);
    int ix1 = (int)ly_floorf(fx + fw - r - 0.5f);
    if (ix0 < x0) ix0 = x0;
    if (ix1 > x1) ix1 = x1;
    for (int y = y0; y < y1; y++) {
        uint32_t *row = s->px + (size_t)y * s->stride;
        float py = ly_fabsf(y + 0.5f - cy) - hy;
        if (py <= 0.0f && (y + 0.5f >= fy + 0.5f) && (y + 0.5f <= fy + fh - 0.5f) && ix0 < ix1) {
            for (int x = x0; x < ix0; x++) {
                float px = ly_fabsf(x + 0.5f - cx) - hx;
                float d = (px <= 0.0f) ? (px > py ? px : py) - r : px - r;
                float cov = 0.5f - d;
                if (cov <= 0.0f) continue;
                row[x] = over(row[x], cov >= 1.0f ? solid : premul(argb, (uint32_t)(cov * 255.0f + 0.5f)));
            }
            for (int x = ix0; x < ix1; x++) row[x] = over(row[x], solid);
            for (int x = ix1; x < x1; x++) {
                float px = ly_fabsf(x + 0.5f - cx) - hx;
                float d = (px <= 0.0f) ? (px > py ? px : py) - r : px - r;
                float cov = 0.5f - d;
                if (cov <= 0.0f) continue;
                row[x] = over(row[x], cov >= 1.0f ? solid : premul(argb, (uint32_t)(cov * 255.0f + 0.5f)));
            }
            continue;
        }
        for (int x = x0; x < x1; x++) {
            float px = ly_fabsf(x + 0.5f - cx) - hx;
            float d;
            if (px <= 0.0f && py <= 0.0f) d = (px > py ? px : py) - r;
            else {
                float ax = px > 0.0f ? px : 0.0f, ay = py > 0.0f ? py : 0.0f;
                d = ly_sqrtf(ax * ax + ay * ay) - r;
            }
            float cov = 0.5f - d;
            if (cov <= 0.0f) continue;
            row[x] = over(row[x], cov >= 1.0f ? solid : premul(argb, (uint32_t)(cov * 255.0f + 0.5f)));
        }
    }
}

void rs_stroke_round(rs_surface *s, float fx, float fy, float fw, float fh, float r, float thickness, uint32_t argb) {
    int x0 = (int)ly_floorf(fx), y0 = (int)ly_floorf(fy);
    int x1 = (int)ly_ceilf(fx + fw), y1 = (int)ly_ceilf(fy + fh);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;
    float cx = fx + fw * 0.5f, cy = fy + fh * 0.5f;
    float hx = fw * 0.5f - r, hy = fh * 0.5f - r;
    float half_t = thickness * 0.5f;
    float inset = r + thickness + 1.5f;
    int ix0 = (int)ly_ceilf(fx + inset), ix1 = (int)ly_floorf(fx + fw - inset);
    int iy0 = (int)ly_ceilf(fy + inset), iy1 = (int)ly_floorf(fy + fh - inset);
    for (int y = y0; y < y1; y++) {
        uint32_t *row = s->px + (size_t)y * s->stride;
        float py = ly_fabsf(y + 0.5f - cy) - hy;
        int skip_mid = (y >= iy0 && y < iy1 && ix0 < ix1);
        for (int x = x0; x < x1; x++) {
            if (skip_mid && x == ix0) { x = ix1 - 1; continue; }
            float px = ly_fabsf(x + 0.5f - cx) - hx;
            float d;
            if (px <= 0.0f && py <= 0.0f) d = (px > py ? px : py) - r;
            else {
                float ax = px > 0.0f ? px : 0.0f, ay = py > 0.0f ? py : 0.0f;
                d = ly_sqrtf(ax * ax + ay * ay) - r;
            }

            float sd = ly_fabsf(d + half_t) - half_t;
            float cov = 0.5f - sd;
            if (cov <= 0.0f) continue;
            if (cov > 1.0f) cov = 1.0f;
            row[x] = over(row[x], premul(argb, (uint32_t)(cov * 255.0f + 0.5f)));
        }
    }
}

static const uint8_t G_LUT[256] = {
      0,   3,   6,   8,  10,  12,  14,  15,  17,  19,  20,  22,  24,  25,  27,  28,
     29,  31,  32,  34,  35,  36,  38,  39,  40,  42,  43,  44,  46,  47,  48,  49,
     51,  52,  53,  54,  55,  57,  58,  59,  60,  61,  62,  64,  65,  66,  67,  68,
     69,  70,  72,  73,  74,  75,  76,  77,  78,  79,  80,  81,  82,  84,  85,  86,
     87,  88,  89,  90,  91,  92,  93,  94,  95,  96,  97,  98,  99, 100, 101, 102,
    103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118,
    119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 130, 131, 132, 133,
    134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 143, 144, 145, 146, 147, 148,
    149, 150, 151, 152, 153, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 162,
    163, 164, 165, 166, 167, 168, 169, 169, 170, 171, 172, 173, 174, 175, 176, 176,
    177, 178, 179, 180, 181, 182, 182, 183, 184, 185, 186, 187, 188, 188, 189, 190,
    191, 192, 193, 193, 194, 195, 196, 197, 198, 199, 199, 200, 201, 202, 203, 204,
    204, 205, 206, 207, 208, 209, 209, 210, 211, 212, 213, 213, 214, 215, 216, 217,
    218, 218, 219, 220, 221, 222, 222, 223, 224, 225, 226, 226, 227, 228, 229, 230,
    230, 231, 232, 233, 234, 234, 235, 236, 237, 238, 238, 239, 240, 241, 242, 242,
    243, 244, 245, 246, 246, 247, 248, 249, 250, 250, 251, 252, 253, 253, 254, 255,
};

LY_HOT void rs_mask_blend(rs_surface *dst, const rs_surface *mask, int32_t x, int32_t y,
                   int32_t w, int32_t h, uint32_t argb) {
    if (!clip(dst, &x, &y, &w, &h)) return;
    if (x + w > mask->w) w = mask->w - x;
    if (y + h > mask->h) h = mask->h - y;
    for (int j = 0; j < h; j++) {
        uint32_t *d = dst->px + (size_t)(y + j) * dst->stride + x;
        const uint32_t *m = mask->px + (size_t)(y + j) * mask->stride + x;
        for (int i = 0; i < w; i++) {
            uint32_t mv = m[i] & 0x00FFFFFFu;
            if (!mv) continue;
            uint32_t r = mv >> 16, g = (mv >> 8) & 255, b = mv & 255;
            uint32_t c = r > g ? r : g;
            if (b > c) c = b;
            d[i] = over(d[i], premul(argb, G_LUT[c]));
        }
    }
}

void rs_blit_icon(rs_surface *dst, int32_t dx, int32_t dy, int32_t dsize,
                  const uint32_t *src, int32_t ssize) {
    if (!src || dsize <= 0 || ssize <= 0) return;
    if (dsize == ssize) {
        int j0 = dy < 0 ? -dy : 0;
        int j1 = dy + dsize > dst->h ? dst->h - dy : dsize;
        int i0 = dx < 0 ? -dx : 0;
        int i1 = dx + dsize > dst->w ? dst->w - dx : dsize;
        for (int j = j0; j < j1; j++) {
            uint32_t *d = dst->px + (size_t)(dy + j) * dst->stride + dx;
            const uint32_t *s = src + (size_t)j * ssize;
            for (int i = i0; i < i1; i++) d[i] = over(d[i], s[i]);
        }
        return;
    }
    float scale = (float)ssize / (float)dsize;
    for (int j = 0; j < dsize; j++) {
        int y = dy + j;
        if (y < 0 || y >= dst->h) continue;
        float sy0 = j * scale, sy1 = sy0 + scale;
        uint32_t *d = dst->px + (size_t)y * dst->stride;
        for (int i = 0; i < dsize; i++) {
            int x = dx + i;
            if (x < 0 || x >= dst->w) continue;
            float sx0 = i * scale, sx1 = sx0 + scale;
            float acc[4] = {0, 0, 0, 0}, wsum = 0;
            int iy0 = (int)sy0, iy1 = (int)ly_ceilf(sy1);
            int ix0 = (int)sx0, ix1 = (int)ly_ceilf(sx1);
            if (iy1 > ssize) iy1 = ssize;
            if (ix1 > ssize) ix1 = ssize;
            for (int sy = iy0; sy < iy1; sy++) {
                float wy = ly_fminf(sy + 1.0f, sy1) - ly_fmaxf((float)sy, sy0);
                if (wy <= 0) continue;
                for (int sx = ix0; sx < ix1; sx++) {
                    float wx = ly_fminf(sx + 1.0f, sx1) - ly_fmaxf((float)sx, sx0);
                    if (wx <= 0) continue;
                    float wgt = wx * wy;
                    uint32_t p = src[(size_t)sy * ssize + sx];
                    acc[0] += (p & 255) * wgt;
                    acc[1] += ((p >> 8) & 255) * wgt;
                    acc[2] += ((p >> 16) & 255) * wgt;
                    acc[3] += (p >> 24) * wgt;
                    wsum += wgt;
                }
            }
            if (wsum <= 0) continue;
            uint32_t b = (uint32_t)(acc[0] / wsum + 0.5f), g = (uint32_t)(acc[1] / wsum + 0.5f);
            uint32_t r = (uint32_t)(acc[2] / wsum + 0.5f), a = (uint32_t)(acc[3] / wsum + 0.5f);
            d[x] = over(d[x], (a << 24) | (r << 16) | (g << 8) | b);
        }
    }
}
