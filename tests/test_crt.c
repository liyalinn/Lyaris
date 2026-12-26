#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stddef.h>
#include <stdint.h>

void *malloc(size_t sz);
void *calloc(size_t n, size_t sz);
void *realloc(void *p, size_t sz);
void free(void *p);
void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int v, size_t n);
int memcmp(const void *a, const void *b, size_t n);
void *memchr(const void *s, int c, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
char *strstr(const char *hay, const char *ndl);
size_t wcslen(const wchar_t *s);
int wcscmp(const wchar_t *a, const wchar_t *b);
wchar_t *wcschr(const wchar_t *s, wchar_t c);
wchar_t *wcsstr(const wchar_t *hay, const wchar_t *ndl);
wchar_t *wcsncpy(wchar_t *dst, const wchar_t *src, size_t n);
int _wcsicmp(const wchar_t *a, const wchar_t *b);
int _wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n);
void qsort(void *base_v, size_t n, size_t sz, int (*cmp)(const void *, const void *));

static int g_fail = 0;

static void write_str(const char *s) {
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, (DWORD)strlen(s), &written, NULL);
}

#define CHECK(expr) do { if (!(expr)) { g_fail++; write_str("  FAIL  " #expr "\n"); return; } } while (0)

typedef struct {
    int32_t key;
    uint8_t pad[13];
} BigItem;

static int cmp_i32(const void *a, const void *b) {
    int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;
    return x < y ? -1 : (x > y ? 1 : 0);
}

static int cmp_big(const void *a, const void *b) {
    int32_t x = ((const BigItem *)a)->key, y = ((const BigItem *)b)->key;
    return x < y ? -1 : (x > y ? 1 : 0);
}

static void __attribute__((noinline)) test_chkstk_probe(void) {
    volatile uint8_t big[18432];
    for (size_t i = 0; i < sizeof(big); i += 4096) big[i] = (uint8_t)(i >> 12);
    big[sizeof(big) - 1] = 0x5Au;
    CHECK(big[0] == 0 && big[4096] == 1 && big[16384] == 4 && big[sizeof(big) - 1] == 0x5Au);
}

static void test_heap_and_mem(void) {
    uint8_t *p = (uint8_t *)calloc(32, 1);
    CHECK(p != NULL);
    for (int i = 0; i < 32; i++) CHECK(p[i] == 0);
    memset(p, 0xAB, 16);
    CHECK(p[0] == 0xAB && p[15] == 0xAB && p[16] == 0);
    p = (uint8_t *)realloc(p, 64);
    CHECK(p != NULL && p[15] == 0xAB);
    free(p);
    CHECK(calloc((size_t)-1, 2) == NULL);

    char buf[32];
    memcpy(buf, "abcdefghij", 11);
    memmove(buf + 2, buf, 8);
    CHECK(memcmp(buf, "ababcdefgh", 10) == 0);
    memmove(buf, buf + 2, 8);
    CHECK(memcmp(buf, "abcdefgh", 8) == 0);
    CHECK(memchr(buf, 'e', 8) == buf + 4);
    CHECK(memchr(buf, 'z', 8) == NULL);
}

static void test_strings(void) {
    CHECK(strlen("lyaris") == 6 && strlen("") == 0);
    CHECK(strcmp("abc", "abc") == 0 && strcmp("abc", "abd") < 0 && strcmp("abd", "abc") > 0);
    CHECK(strncmp("abcdef", "abcxyz", 3) == 0 && strncmp("abcdef", "abcxyz", 4) < 0);
    const char *s = "alpha/beta/gamma";
    CHECK(strchr(s, '/') == s + 5 && strrchr(s, '/') == s + 10);
    CHECK(strchr(s, 0) == s + 16 && strrchr(s, 0) == s + 16);
    CHECK(strstr(s, "beta") == s + 6 && strstr(s, "") == s && strstr(s, "delta") == NULL);

    const wchar_t *ws = L"Hello/World/123";
    CHECK(wcslen(ws) == 15);
    CHECK(wcscmp(L"abc", L"abc") == 0 && wcscmp(L"abc", L"abd") < 0);
    CHECK(wcschr(ws, L'/') == ws + 5 && wcschr(ws, L'z') == NULL);
    CHECK(wcsstr(ws, L"World") == ws + 6 && wcsstr(ws, L"Nope") == NULL);
    CHECK(_wcsicmp(L"LyArIs", L"lyaris") == 0 && _wcsicmp(L"abc", L"ABD") < 0);
    CHECK(_wcsnicmp(L"LyArIs", L"lyarXX", 4) == 0 && _wcsnicmp(L"LyArIs", L"lyarXX", 5) < 0);
    wchar_t dst[8];
    wcsncpy(dst, L"hi", 8);
    CHECK(dst[0] == L'h' && dst[1] == L'i' && dst[2] == 0 && dst[7] == 0);
}

static void test_qsort_impl(void) {
    int32_t a[12] = { 9, -3, 4, 4, 0, 100, -50, 2, 7, 1, 9, -1 };
    qsort(a, 12, sizeof(int32_t), cmp_i32);
    for (int i = 1; i < 12; i++) CHECK(a[i - 1] <= a[i]);
    CHECK(a[0] == -50 && a[11] == 100);

    BigItem b[7];
    int32_t ks[7] = { 5, 1, 4, 2, 3, 2, 0 };
    for (int i = 0; i < 7; i++) {
        b[i].key = ks[i];
        memset(b[i].pad, (uint8_t)(ks[i] + 10), sizeof(b[i].pad));
    }
    qsort(b, 7, sizeof(BigItem), cmp_big);
    for (int i = 1; i < 7; i++) CHECK(b[i - 1].key <= b[i].key);
    for (int i = 0; i < 7; i++) CHECK(b[i].pad[12] == (uint8_t)(b[i].key + 10));
}

void WINAPI TestCrtEntry(void) {
    write_str("Running Lyaris CRT-free crt.c unit tests...\n");
    test_chkstk_probe();
    test_heap_and_mem();
    test_strings();
    test_qsort_impl();
    if (g_fail == 0) write_str("  PASS  all crt.c tests\n");
    ExitProcess(g_fail == 0 ? 0u : 1u);
}
