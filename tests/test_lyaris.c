#include "../src/lyaris.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #expr); \
        g_fail++; \
        return; \
    } \
} while (0)

#define RUN(fn) do { \
    int before = g_fail; \
    fn(); \
    if (g_fail == before) { g_pass++; printf("  PASS  %s\n", #fn); } \
    else { printf("  FAIL  %s\n", #fn); } \
} while (0)

static int32_t score_s(const char *q, const char *name, bool fuzzy) {
    return fz_score_query((const uint8_t *)q, (int32_t)strlen(q),
                          (const uint8_t *)name, (int32_t)strlen(name), fuzzy ? 1 : 0);
}

static void test_match_tiers_ordered(void) {
    int32_t exact = score_s("code", "Code", false);
    int32_t prefix = score_s("code", "Codex", false);
    int32_t word = score_s("code", "Visual Studio Code", false);
    int32_t acronym = score_s("vsc", "Visual Studio Code", false);
    int32_t sub = score_s("ode", "Encoder", false);
    CHECK(exact > prefix && prefix > word && word > acronym && acronym > sub && sub > 0);
}

static void test_fuzzy_needs_word_start(void) {
    CHECK(score_s("code", "Sound Recorder", true) == 0);
    CHECK(score_s("chrme", "Google Chrome", true) > 0);
    CHECK(score_s("chrme", "Google Chrome", false) == 0);
}

static void test_multi_word_and_latin1(void) {
    CHECK(score_s("vis code", "Visual Studio Code", false) > 0);

    const char *q = "\xC3\xA9t\xC3\xA9";
    const char *up = "\xC3\x89t\xC3\xA9 2024.pdf";
    const char *lo = "\xC3\xA9t\xC3\xA9 2024.pdf";
    int32_t s_up = score_s(q, up, false);
    CHECK(s_up > 8000);
    CHECK(s_up == score_s(q, lo, false));
}

static void test_wtf8_ill_formed_roundtrip(void) {
    const uint16_t raw[] = { 'a', 0xD800, 'b', 0xD83D, 0xDE00, 0xDC00, 'z' };
    ByteBuf b = {0};
    wtf8_push(&b, raw, sizeof(raw) / sizeof(raw[0]));
    WBuf back = {0};
    wtf8_decode(b.data, b.len, &back);
    CHECK(back.len == sizeof(raw) / sizeof(raw[0]));
    CHECK(memcmp(back.data, raw, sizeof(raw)) == 0);
    bb_free(&b);
    wb_free(&back);
}

static void test_cmdline_quote_and_parse_roundtrip(void) {
    const wchar_t *prog = L"C:\\Program Files\\Lyaris\\lyaris.exe";
    const wchar_t *args[] = { L"--run", L"", L"cmd /c echo \"hi\" C:\\dir\\" };
    WBuf cmd = {0};
    CHECK(build_cmdline(prog, args, 3, &cmd));
    const wchar_t *expected =
        L"\"C:\\Program Files\\Lyaris\\lyaris.exe\" --run \"\" \"cmd /c echo \\\"hi\\\" C:\\dir\\\\\"";
    CHECK(wcscmp((const wchar_t *)cmd.data, expected) == 0);

    int argc = 0;
    wchar_t **argv = parse_argv_w((const wchar_t *)cmd.data, &argc);
    CHECK(argc == 4);
    CHECK(wcscmp(argv[0], prog) == 0);
    CHECK(wcscmp(argv[1], args[0]) == 0);
    CHECK(wcscmp(argv[2], args[1]) == 0);
    CHECK(wcscmp(argv[3], args[2]) == 0);
    free_argv_w(argv, argc);
    wb_free(&cmd);
}

static void test_parse_hotkey_variants(void) {
    uint32_t m = 0, vk = 0;
    char lbl[64];
    CHECK(parse_hotkey("win", &m, &vk, lbl, sizeof(lbl)));
    CHECK(m == HK_MOD_WIN && vk == 0 && strcmp(lbl, "Win") == 0);
    CHECK(parse_hotkey("lwin", &m, &vk, lbl, sizeof(lbl)));
    CHECK(m == HK_MOD_WIN && vk == VK_LWIN && strcmp(lbl, "LWin") == 0);
    CHECK(parse_hotkey("alt+space", &m, &vk, lbl, sizeof(lbl)));
    CHECK(m == HK_MOD_ALT && vk == VK_SPACE && strcmp(lbl, "Alt+Space") == 0);
    CHECK(parse_hotkey("ctrl+shift+f12", &m, &vk, lbl, sizeof(lbl)));
    CHECK(m == (HK_MOD_CTRL | HK_MOD_SHIFT) && vk == VK_F12 && strcmp(lbl, "Ctrl+Shift+F12") == 0);
    CHECK(!parse_hotkey("nonsense_key", &m, &vk, lbl, sizeof(lbl)));

    Keybind kb = {0};
    CHECK(parse_keybind("ctrl+shift+enter", &kb));
    CHECK(kb.mods == (MOD_BIT_CTRL | MOD_BIT_SHIFT) && kb.vk == VK_RETURN);
    CHECK(parse_keybind("none", &kb));
    CHECK(kb.vk == 0);
}

static void test_config_parse_and_hidden(void) {
    const char *ini =
        "[general]\n"
        "start_at_login = false ; inline comment\n"
        "disable_windows_start = true\n"
        "trim_memory = false\n"
        "[hotkeys]\n"
        "open = alt+space\n"
        "favorite = ctrl+d\n"
        "hide = none\n"
        "[appearance]\n"
        "show_taskbar = false\n"
        "theme = light\n"
        "backdrop = acrylic\n"
        "opacity = 42\n"
        "width = 120\n"
        "height = 90\n"
        "pos_x = -20\n"
        "pos_y = 35\n"
        "placeholder = Hello ; not a comment?\n"
        "[indexing]\n"
        "extra_roots = C:\\A ; B, D:\\Notes\n"
        "[commands]\n"
        "My Tool | mt, tool = @cmd.exe /c echo hi\n"
        "[hidden]\n"
        "Edge = shell:AppsFolder\\MSEdge\n"
        "Web = https://example.com/?q=1\n"
        "Junk = C:\\Temp\\junk.txt\n";

    Config c;
    config_init_default(&c);
    config_parse(&c, ini, strlen(ini));

    CHECK(c.start_at_login == false);
    CHECK(c.disable_windows_start == true);
    CHECK(c.trim_memory == false);
    CHECK(c.hotkey_mods == HK_MOD_ALT && c.hotkey_vk == VK_SPACE);
    CHECK(c.hk_favorite.mods == MOD_BIT_CTRL && c.hk_favorite.vk == 'D');
    CHECK(c.hk_hide.vk == 0);
    CHECK(c.show_taskbar == false);
    CHECK(c.theme == THEME_LIGHT);
    CHECK(c.backdrop == BACKDROP_ACRYLIC);
    CHECK(c.opacity == 42 && c.width == 120 && c.height == 90);
    CHECK(c.pos_x == -20 && c.pos_y == 35);
    CHECK(strcmp(c.placeholder, "Hello ; not a comment?") == 0);
    CHECK(c.n_extra_roots == 2);
    CHECK(wcscmp(c.extra_roots[0], L"C:\\A ; B") == 0);
    CHECK(wcscmp(c.extra_roots[1], L"D:\\Notes") == 0);
    CHECK(c.n_commands == 1);
    CHECK(strcmp(c.commands[0].title, "My Tool") == 0);
    CHECK(c.commands[0].n_aliases == 2);
    CHECK(strcmp(c.commands[0].aliases[0], "mt") == 0);
    CHECK(strcmp(c.commands[0].target, "@cmd.exe /c echo hi") == 0);

    CHECK(config_is_hidden_str(&c, "SHELL:APPSFOLDER\\msedge"));
    CHECK(config_is_hidden_str(&c, "https://example.com/?q=1"));
    CHECK(config_is_hidden_str(&c, "c:\\temp\\junk.txt"));
    CHECK(!config_is_hidden_str(&c, "C:\\Temp\\keep.txt"));

    config_free(&c);
}

static void test_detect_url_and_run_and_encode(void) {
    ByteBuf b = {0};
    CHECK(detect_url("github.com/liyalinn/Lyaris", &b));
    CHECK(strcmp((const char *)b.data, "https://github.com/liyalinn/Lyaris") == 0);
    b.len = 0;
    CHECK(detect_url("localhost:3000", &b));
    CHECK(strcmp((const char *)b.data, "http://localhost:3000") == 0);
    b.len = 0;
    CHECK(detect_url("192.168.1.1/status", &b));
    CHECK(strcmp((const char *)b.data, "http://192.168.1.1/status") == 0);
    b.len = 0;
    CHECK(!detect_url("config.ini", &b));
    CHECK(!detect_url("notes.txt", &b));
    CHECK(!detect_url("hello world", &b));

    b.len = 0;
    CHECK(detect_run("> whoami", &b));
    CHECK(strcmp((const char *)b.data, "whoami") == 0);
    b.len = 0;
    CHECK(detect_run("%appdata%\\Lyaris", &b));
    CHECK(strcmp((const char *)b.data, "%appdata%\\Lyaris") == 0);
    b.len = 0;
    CHECK(detect_run("services.msc", &b));
    b.len = 0;
    CHECK(detect_run("C:\\Windows", &b));
    b.len = 0;
    CHECK(!detect_run("notepad", &b));

    b.len = 0;
    url_encode("hello world & c++", &b);
    CHECK(strcmp((const char *)b.data, "hello+world+%26+c%2B%2B") == 0);
    bb_free(&b);
}

static void test_search_commands_and_favorites(void) {
    Config cfg;
    config_init_default(&cfg);
    History hist = {0};
    Favorites favs = {0};

    const uint16_t cfg_tgt[] = L"lyaris:settings";
    size_t cfg_tgt_len = wcslen((const wchar_t *)cfg_tgt);
    CHECK(favorites_toggle(&favs, FAV_COMMAND, cfg_tgt, cfg_tgt_len) == true);
    CHECK(favorites_rank(&favs, FAV_COMMAND, cfg_tgt, cfg_tgt_len) == 0);

    SearchCtx cx = { NULL, NULL, &hist, &favs, &cfg };
    ResultList rl = {0};

    search_run(L"", 0, &cx, &rl);
    CHECK(rl.len == 1);
    CHECK(rl.items[0].kind == KIND_COMMAND);
    CHECK(rl.items[0].favorited == true);

    const uint16_t q[] = L"shutdown";
    search_run(q, 8, &cx, &rl);
    CHECK(rl.len >= 1);
    CHECK(rl.items[0].kind == KIND_COMMAND);

    CHECK(favorites_toggle(&favs, FAV_COMMAND, cfg_tgt, cfg_tgt_len) == false);
    CHECK(favorites_rank(&favs, FAV_COMMAND, cfg_tgt, cfg_tgt_len) == -1);

    result_list_free(&rl);
    favorites_free(&favs);
    history_free(&hist);
    config_free(&cfg);
}

static void test_fmt_and_parse_numbers(void) {
    char buf[32];
    CHECK(fmt_u64(buf, 0) == 1 && strcmp(buf, "0") == 0);
    CHECK(fmt_u64(buf, 18446744073709551615ULL) == 20 && strcmp(buf, "18446744073709551615") == 0);
    CHECK(fmt_i64(buf, -100) == 4 && strcmp(buf, "-100") == 0);
    CHECK(fmt_i64(buf, INT64_MIN) == 20 && strcmp(buf, "-9223372036854775808") == 0);

    wchar_t wbuf[32];
    CHECK(fmt_u64_w(wbuf, 42, 1) == 2 && wcscmp(wbuf, L"42") == 0);
    CHECK(fmt_u64_w(wbuf, 42, 20) == 20 && wcscmp(wbuf, L"00000000000000000042") == 0);

    uint64_t u = 0;
    int64_t s = 0;
    CHECK(parse_u64("60000", &u) && u == 60000);
    CHECK(!parse_u64("12a", &u));
    CHECK(!parse_u64("", &u));
    CHECK(parse_i64("-20", &s) && s == -20);
    CHECK(parse_i64("+42", &s) && s == 42);
    CHECK(parse_i32_w(L"  32") == 32);
}

static void test_in_ui_config_mutations_and_hotkeys(void) {
    Config c;
    config_init_default(&c);

    CHECK(c.hk_new.mods == MOD_BIT_CTRL && c.hk_new.vk == 'N');
    CHECK(c.hk_delete.mods == MOD_BIT_CTRL && c.hk_delete.vk == 'X');
    CHECK(c.hk_back.mods == MOD_BIT_CTRL && c.hk_back.vk == 'B');
    CHECK(c.hk_default.mods == MOD_BIT_CTRL && c.hk_default.vk == 'D');

    char raw[64], disp[64];
    CHECK(format_keybind_raw(MOD_BIT_CTRL | MOD_BIT_SHIFT, VK_RETURN, raw, sizeof(raw)));
    CHECK(strcmp(raw, "ctrl+shift+enter") == 0);
    format_hk_display(raw, disp, sizeof(disp));
    CHECK(strcmp(disp, "Ctrl+Shift+Enter") == 0);
    CHECK(config_set_keybind(&c.hk_back_raw, &c.hk_back, "alt+left"));
    CHECK(c.hk_back.mods == MOD_BIT_ALT && c.hk_back.vk == VK_LEFT);
    CHECK(config_set_keybind(&c.hk_default_raw, &c.hk_default, "ctrl+r"));
    CHECK(c.hk_default.mods == MOD_BIT_CTRL && c.hk_default.vk == 'R');

    CHECK(format_hotkey_raw(HK_MOD_WIN, 0, raw, sizeof(raw)) && strcmp(raw, "win") == 0);
    CHECK(format_hotkey_raw(HK_MOD_ALT, VK_SPACE, raw, sizeof(raw)) && strcmp(raw, "alt+space") == 0);
    CHECK(config_set_hotkey(&c, "ctrl+shift+k"));
    CHECK(c.hotkey_mods == (HK_MOD_CTRL | HK_MOD_SHIFT) && c.hotkey_vk == 'K');

    format_mods_raw(MOD_BIT_CTRL | MOD_BIT_ALT, raw, sizeof(raw));
    CHECK(strcmp(raw, "ctrl+alt") == 0);
    CHECK(config_set_quick_mods(&c, raw) && c.hk_quick_mods == (MOD_BIT_CTRL | MOD_BIT_ALT));

    size_t n0 = c.n_commands;
    CHECK(config_add_command_line(&c, "Build App | ba = @cmd.exe /c echo ok"));
    CHECK(c.n_commands == n0 + 1);
    CHECK(strcmp(c.commands[n0].title, "Build App") == 0);
    CHECK(c.commands[n0].n_aliases == 1 && strcmp(c.commands[n0].aliases[0], "ba") == 0);
    ByteBuf fmt = {0};
    config_format_command_line(&c.commands[n0], &fmt);
    CHECK(strcmp((const char *)fmt.data, "Build App | ba = @cmd.exe /c echo ok") == 0);
    bb_free(&fmt);
    CHECK(config_update_command_line(&c, n0, "Deploy | dp = @cmd.exe /c echo deploy"));
    CHECK(c.n_commands == n0 + 1 && strcmp(c.commands[n0].title, "Deploy") == 0);
    CHECK(config_add_command_line(&c, "https://example.com/search?q=1"));
    CHECK(c.n_commands == n0 + 2);
    CHECK(strcmp(c.commands[n0 + 1].target, "https://example.com/search?q=1") == 0);
    CHECK(config_remove_command(&c, n0));
    CHECK(c.n_commands == n0 + 1);
    config_reset_default_commands(&c);
    CHECK(c.n_commands == n0);

    CHECK(config_add_hidden_line(&c, "\"C:\\Tools\\Noise.exe\""));
    CHECK(c.n_hidden == 1);
    CHECK(strcmp(c.hidden[0].title, "Noise") == 0);
    CHECK(config_is_hidden_str(&c, "c:\\tools\\noise.exe"));
    CHECK(config_update_hidden_line(&c, 0, "Quiet = C:\\Tools\\Other.exe"));
    CHECK(!config_is_hidden_str(&c, "c:\\tools\\noise.exe"));
    CHECK(config_is_hidden_str(&c, "c:\\tools\\other.exe"));
    CHECK(config_remove_hidden(&c, 0));
    CHECK(c.n_hidden == 0);
    CHECK(!config_is_hidden_str(&c, "c:\\tools\\other.exe"));

    const uint16_t p1[] = L" \"E:\\Projects\\\" ";
    CHECK(config_add_extra_root(&c, p1, wcslen((const wchar_t *)p1)));
    CHECK(c.n_extra_roots == 1 && wcscmp(c.extra_roots[0], L"E:\\Projects") == 0);
    const uint16_t p2[] = L"e:\\projects";
    CHECK(!config_add_extra_root(&c, p2, wcslen((const wchar_t *)p2)));
    const uint16_t p3[] = L"D:\\Notes\\";
    CHECK(config_update_extra_root(&c, 0, p3, wcslen((const wchar_t *)p3)));
    CHECK(wcscmp(c.extra_roots[0], L"D:\\Notes") == 0);
    CHECK(config_remove_extra_root(&c, 0) && c.n_extra_roots == 0);

    config_free(&c);
}

static void test_config_atomic_ini_roundtrip(void) {
    WBuf p = {0};
    CHECK(local_dir(&p));
    CHECK(wb_push_wstr(&p, L"\\lyaris_unit_test.ini"));
    const char *payload = "[general]\ntrim_memory=false\n[appearance]\nbackdrop=mica\n";
    CHECK(write_file_atomic((const wchar_t *)p.data, payload, strlen(payload)));
    ByteBuf read = {0};
    CHECK(read_file_all((const wchar_t *)p.data, &read));
    CHECK(read.len == strlen(payload) && memcmp(read.data, payload, read.len) == 0);
    Config c = {0};
    config_parse(&c, (const char *)read.data, read.len);
    CHECK(c.trim_memory == false && c.backdrop == BACKDROP_MICA);
    config_free(&c);
    DeleteFileW((const wchar_t *)p.data);
    bb_free(&read);
    wb_free(&p);
}

int main(void) {
    printf("Running Lyaris pure-C unit tests...\n");
    RUN(test_match_tiers_ordered);
    RUN(test_fuzzy_needs_word_start);
    RUN(test_multi_word_and_latin1);
    RUN(test_wtf8_ill_formed_roundtrip);
    RUN(test_cmdline_quote_and_parse_roundtrip);
    RUN(test_parse_hotkey_variants);
    RUN(test_config_parse_and_hidden);
    RUN(test_detect_url_and_run_and_encode);
    RUN(test_search_commands_and_favorites);
    RUN(test_fmt_and_parse_numbers);
    RUN(test_in_ui_config_mutations_and_hotkeys);
    RUN(test_config_atomic_ini_roundtrip);
    printf("\nResults: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
