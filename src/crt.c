#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stddef.h>
#include <stdint.h>

__asm__(
    ".section .text.___chkstk_ms,\"ax\"\n"
    ".globl ___chkstk_ms\n"
    "___chkstk_ms:\n"
    "  pushq %rcx\n"
    "  pushq %rax\n"
    "  cmpq $0x1000, %rax\n"
    "  leaq 24(%rsp), %rcx\n"
    "  jb 2f\n"
    "1:\n"
    "  subq $0x1000, %rcx\n"
    "  orq $0, (%rcx)\n"
    "  subq $0x1000, %rax\n"
    "  cmpq $0x1000, %rax\n"
    "  ja 1b\n"
    "2:\n"
    "  subq %rax, %rcx\n"
    "  orq $0, (%rcx)\n"
    "  popq %rax\n"
    "  popq %rcx\n"
    "  ret\n"
);

void *malloc(size_t sz) {
    return HeapAlloc(GetProcessHeap(), 0, sz ? sz : 1);
}

void *calloc(size_t n, size_t sz) {
    if (n && sz > SIZE_MAX / n) return NULL;
    size_t total = n * sz;
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, total ? total : 1);
}

void *realloc(void *p, size_t sz) {
    if (!p) return malloc(sz);
    if (sz == 0) {
        HeapFree(GetProcessHeap(), 0, p);
        return NULL;
    }
    return HeapReAlloc(GetProcessHeap(), 0, p, sz);
}

void free(void *p) {
    if (p) HeapFree(GetProcessHeap(), 0, p);
}

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    __asm__ __volatile__("rep movsb" : "+D"(d), "+S"(s), "+c"(n) :: "memory");
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d == s || n == 0) return dst;
    if (d < s || d >= s + n) {
        __asm__ __volatile__("rep movsb" : "+D"(d), "+S"(s), "+c"(n) :: "memory");
    } else {
        d += n - 1;
        s += n - 1;
        __asm__ __volatile__("std; rep movsb; cld" : "+D"(d), "+S"(s), "+c"(n) :: "memory");
    }
    return dst;
}

void *memset(void *dst, int v, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    uint8_t c = (uint8_t)v;
    __asm__ __volatile__("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b;
    for (size_t i = 0; i < n; i++) {
        if (x[i] != y[i]) return (int)x[i] - (int)y[i];
    }
    return 0;
}

void *memchr(const void *s, int c, size_t n) {
    const uint8_t *p = (const uint8_t *)s;
    uint8_t target = (uint8_t)c;
    for (size_t i = 0; i < n; i++) {
        if (p[i] == target) return (void *)(p + i);
    }
    return NULL;
}

size_t strlen(const char *s) {
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

int strncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i] || !a[i]) return (int)(uint8_t)a[i] - (int)(uint8_t)b[i];
    }
    return 0;
}

char *strchr(const char *s, int c) {
    char ch = (char)c;
    for (; *s; s++) if (*s == ch) return (char *)s;
    return ch == 0 ? (char *)s : NULL;
}

char *strrchr(const char *s, int c) {
    char ch = (char)c;
    const char *last = NULL;
    for (; *s; s++) if (*s == ch) last = s;
    return ch == 0 ? (char *)s : (char *)last;
}

char *strstr(const char *hay, const char *ndl) {
    if (!*ndl) return (char *)hay;
    for (; *hay; hay++) {
        const char *h = hay, *n = ndl;
        while (*h && *n && *h == *n) { h++; n++; }
        if (!*n) return (char *)hay;
    }
    return NULL;
}

size_t wcslen(const wchar_t *s) {
    const wchar_t *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

int wcscmp(const wchar_t *a, const wchar_t *b) {
    while (*a && *a == *b) { a++; b++; }
    return (int)(uint16_t)*a - (int)(uint16_t)*b;
}

wchar_t *wcschr(const wchar_t *s, wchar_t c) {
    for (; *s; s++) if (*s == c) return (wchar_t *)s;
    return c == 0 ? (wchar_t *)s : NULL;
}

wchar_t *wcsstr(const wchar_t *hay, const wchar_t *ndl) {
    if (!*ndl) return (wchar_t *)hay;
    for (; *hay; hay++) {
        const wchar_t *h = hay, *n = ndl;
        while (*h && *n && *h == *n) { h++; n++; }
        if (!*n) return (wchar_t *)hay;
    }
    return NULL;
}

wchar_t *wcsncpy(wchar_t *dst, const wchar_t *src, size_t n) {
    size_t i = 0;
    for (; i < n && src[i]; i++) dst[i] = src[i];
    for (; i < n; i++) dst[i] = 0;
    return dst;
}

static inline uint16_t wlo(wchar_t c) {
    uint16_t u = (uint16_t)c;
    return (u >= L'A' && u <= L'Z') ? (uint16_t)(u + 32) : u;
}

int _wcsicmp(const wchar_t *a, const wchar_t *b) {
    while (*a && wlo(*a) == wlo(*b)) { a++; b++; }
    return (int)wlo(*a) - (int)wlo(*b);
}

int _wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        uint16_t ca = wlo(a[i]), cb = wlo(b[i]);
        if (ca != cb || !ca) return (int)ca - (int)cb;
    }
    return 0;
}

static void swap_bytes(uint8_t *a, uint8_t *b, size_t sz) {
    while (sz >= 8) {
        uint64_t t;
        memcpy(&t, a, 8);
        memcpy(a, b, 8);
        memcpy(b, &t, 8);
        a += 8; b += 8; sz -= 8;
    }
    while (sz--) {
        uint8_t t = *a; *a++ = *b; *b++ = t;
    }
}

static void sift_down(uint8_t *base, size_t start, size_t end, size_t sz,
                      int (*cmp)(const void *, const void *)) {
    size_t root = start;
    while (root * 2 + 1 < end) {
        size_t child = root * 2 + 1;
        if (child + 1 < end && cmp(base + child * sz, base + (child + 1) * sz) < 0) child++;
        if (cmp(base + root * sz, base + child * sz) < 0) {
            swap_bytes(base + root * sz, base + child * sz, sz);
            root = child;
        } else {
            return;
        }
    }
}

void qsort(void *base_v, size_t n, size_t sz, int (*cmp)(const void *, const void *)) {
    if (n < 2 || sz == 0) return;
    uint8_t *base = (uint8_t *)base_v;
    for (size_t i = n / 2; i > 0; i--) sift_down(base, i - 1, n, sz, cmp);
    for (size_t end = n - 1; end > 0; end--) {
        swap_bytes(base, base + end * sz, sz);
        sift_down(base, 0, end, sz, cmp);
    }
}
