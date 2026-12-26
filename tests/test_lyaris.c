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
    CHECK(parse_hotkey("f12", &m, &vk, lbl, sizeof(lbl)));
    CHECK(m == 0 && vk == VK_F12);
    CHECK(parse_hotkey("shift+f5", &m, &vk, lbl, sizeof(lbl)));
    CHECK(m == HK_MOD_SHIFT && vk == VK_F5);
    CHECK(!parse_hotkey("space", &m, &vk, lbl, sizeof(lbl)));
    CHECK(!parse_hotkey("a", &m, &vk, lbl, sizeof(lbl)));
    CHECK(!parse_hotkey("shift+a", &m, &vk, lbl, sizeof(lbl)));
    CHECK(!parse_hotkey("nonsense_key", &m, &vk, lbl, sizeof(lbl)));

    Keybind kb = {0};
    CHECK(parse_keybind("ctrl+shift+enter", &kb));
    CHECK(kb.mods == (MOD_BIT_CTRL | MOD_BIT_SHIFT) && kb.vk == VK_RETURN);
    CHECK(parse_keybind("f2", &kb) && kb.mods == 0 && kb.vk == VK_F2);
    CHECK(parse_keybind("shift+f2", &kb) && kb.mods == MOD_BIT_SHIFT && kb.vk == VK_F2);
    CHECK(!parse_keybind("f", &kb));
    CHECK(!parse_keybind("space", &kb));
    CHECK(!parse_keybind("shift+f", &kb));
    CHECK(parse_keybind("none", &kb));
    CHECK(kb.vk == 0);
}

static void test_config_parse_and_hidden(void) {
    const char *ini =
        "[general]\n"
        "start_at_login = true ; inline comment\n"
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
        "width = 65\n"
        "height = 90\n"
        "pos_x = -100\n"
        "pos_y = 100\n"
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

    CHECK(c.start_at_login == true);
    CHECK(c.disable_windows_start == true);
    CHECK(c.trim_memory == false);
    CHECK(c.n_open_hks == 1 && c.open_hks[0].mods == HK_MOD_ALT && c.open_hks[0].vk == VK_SPACE);
    CHECK(c.hk_favorite.count == 1 && c.hk_favorite.items[0].mods == MOD_BIT_CTRL && c.hk_favorite.items[0].vk == 'D');
    CHECK(c.hk_hide.count == 0);
    CHECK(c.show_taskbar == false);
    CHECK(c.theme == THEME_LIGHT);
    CHECK(c.backdrop == BACKDROP_ACRYLIC);
    CHECK(c.opacity == 42 && c.width == 65 && c.height == 90);
    CHECK(c.pos_x == -100 && c.pos_y == 100);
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
    CHECK(!detect_url("main.go", &b));
    CHECK(!detect_url("deploy.sh", &b));
    CHECK(!detect_url("style.scss", &b));
    CHECK(!detect_url("Cargo.lock", &b));
    CHECK(!detect_url("App.tsx", &b));
    CHECK(!detect_url("hello world", &b));
    b.len = 0;
    CHECK(detect_url("foo.sh/install", &b));
    CHECK(strcmp((const char *)b.data, "https://foo.sh/install") == 0);

    b.len = 0;
    CHECK(detect_run("> whoami", &b));
    CHECK(strcmp((const char *)b.data, ">whoami") == 0);
    b.len = 0;
    CHECK(detect_run("> echo hi && dir", &b));
    CHECK(strcmp((const char *)b.data, ">echo hi && dir") == 0);
    b.len = 0;
    CHECK(detect_run("%appdata%\\Lyaris", &b));
    CHECK(strcmp((const char *)b.data, "%appdata%\\Lyaris") == 0);
    b.len = 0;
    CHECK(detect_run("services.msc", &b));
    CHECK(strcmp((const char *)b.data, "services.msc") == 0);
    b.len = 0;
    CHECK(detect_run("C:\\Windows", &b));
    CHECK(strcmp((const char *)b.data, "C:\\Windows") == 0);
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

    SearchCtx cx = { NULL, NULL, &hist, &favs, &cfg, 0 };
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

    CHECK(c.hk_new.count == 1 && c.hk_new.items[0].mods == MOD_BIT_CTRL && c.hk_new.items[0].vk == 'N');
    CHECK(c.hk_delete.count == 1 && c.hk_delete.items[0].mods == MOD_BIT_CTRL && c.hk_delete.items[0].vk == 'X');
    CHECK(c.hk_back.count == 1 && c.hk_back.items[0].mods == MOD_BIT_CTRL && c.hk_back.items[0].vk == 'B');
    CHECK(c.hk_default.count == 1 && c.hk_default.items[0].mods == MOD_BIT_CTRL && c.hk_default.items[0].vk == 'D');

    char raw[64], disp[128];
    CHECK(format_keybind_raw(MOD_BIT_CTRL | MOD_BIT_SHIFT, VK_RETURN, raw, sizeof(raw)));
    CHECK(strcmp(raw, "ctrl+shift+enter") == 0);
    format_hk_display(raw, disp, sizeof(disp));
    CHECK(strcmp(disp, "Ctrl+Shift+Enter") == 0);
    format_hk_display("lwin, rwin", disp, sizeof(disp));
    CHECK(strcmp(disp, "LWin, RWin") == 0);
    CHECK(config_set_keybind(&c.hk_back_raw, &c.hk_back, "alt+left"));
    CHECK(c.hk_back.count == 1 && c.hk_back.items[0].mods == MOD_BIT_ALT && c.hk_back.items[0].vk == VK_LEFT);
    CHECK(config_add_keybind(&c.hk_back_raw, &c.hk_back, "ctrl+b"));
    CHECK(c.hk_back.count == 2);
    CHECK(keybind_matches(c.hk_back, MOD_BIT_ALT, VK_LEFT));
    CHECK(keybind_matches(c.hk_back, MOD_BIT_CTRL, 'B'));
    CHECK(config_add_keybind(&c.hk_back_raw, &c.hk_back, "ctrl+b") && c.hk_back.count == 2);
    CHECK(config_pop_keybind(&c.hk_back_raw, &c.hk_back));
    CHECK(c.hk_back.count == 1 && keybind_matches(c.hk_back, MOD_BIT_ALT, VK_LEFT));
    CHECK(config_pop_keybind(&c.hk_back_raw, &c.hk_back));
    CHECK(c.hk_back.count == 0 && strcmp(c.hk_back_raw, "none") == 0);
    CHECK(config_set_keybind(&c.hk_default_raw, &c.hk_default, "ctrl+r"));
    CHECK(c.hk_default.count == 1 && c.hk_default.items[0].mods == MOD_BIT_CTRL && c.hk_default.items[0].vk == 'R');

    CHECK(format_hotkey_raw(HK_MOD_WIN, 0, raw, sizeof(raw)) && strcmp(raw, "win") == 0);
    CHECK(format_hotkey_raw(HK_MOD_ALT, VK_SPACE, raw, sizeof(raw)) && strcmp(raw, "alt+space") == 0);
    CHECK(config_set_hotkey(&c, "lwin"));
    CHECK(c.n_open_hks == 1 && c.open_hks[0].mods == HK_MOD_WIN && c.open_hks[0].vk == VK_LWIN);
    CHECK(config_add_hotkey(&c, "rwin"));
    CHECK(c.n_open_hks == 2 && c.open_hks[1].vk == VK_RWIN);
    CHECK(strcmp(c.hotkey_label, "LWin, RWin") == 0);
    CHECK(config_add_hotkey(&c, "rwin") && c.n_open_hks == 2);
    CHECK(config_add_hotkey(&c, "alt+space"));
    CHECK(config_add_hotkey(&c, "ctrl+shift+k"));
    CHECK(c.n_open_hks == MAX_HOTKEYS);
    CHECK(!config_add_hotkey(&c, "ctrl+f1"));
    CHECK(config_pop_hotkey(&c));
    CHECK(c.n_open_hks == 3);
    CHECK(config_set_hotkey(&c, "ctrl+shift+k"));
    CHECK(c.n_open_hks == 1 && c.open_hks[0].mods == (HK_MOD_CTRL | HK_MOD_SHIFT) && c.open_hks[0].vk == 'K');

    format_mods_raw(MOD_BIT_CTRL | MOD_BIT_ALT, raw, sizeof(raw));
    CHECK(strcmp(raw, "ctrl+alt") == 0);
    CHECK(config_set_quick_mods(&c, raw) && c.n_quick_mods == 1 && c.hk_quick_mods[0] == (MOD_BIT_CTRL | MOD_BIT_ALT));
    CHECK(config_add_quick_mods(&c, "shift"));
    CHECK(c.n_quick_mods == 2 && quick_mods_matches(&c, MOD_BIT_CTRL | MOD_BIT_ALT) && quick_mods_matches(&c, MOD_BIT_SHIFT));
    CHECK(config_pop_quick_mods(&c) && c.n_quick_mods == 1 && !quick_mods_matches(&c, MOD_BIT_SHIFT));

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
    CHECK(config_add_command_line(&c, "Play/Pause | pp = @cmd.exe /c echo play"));
    CHECK(c.n_commands == n0 + 3);
    CHECK(strcmp(c.commands[n0 + 2].title, "Play/Pause") == 0);
    CHECK(strcmp(c.commands[n0 + 2].target, "@cmd.exe /c echo play") == 0);
    CHECK(config_add_command_line(&c, "Help? = notepad.exe"));
    CHECK(c.n_commands == n0 + 4);
    CHECK(strcmp(c.commands[n0 + 3].title, "Help?") == 0);
    CHECK(strcmp(c.commands[n0 + 3].target, "notepad.exe") == 0);
    CHECK(config_remove_command(&c, n0));
    CHECK(c.n_commands == n0 + 3);
    config_reset_default_commands(&c);
    CHECK(c.n_commands == n0);

    CHECK(config_add_hidden_line(&c, "\"C:\\Tools\\Noise.exe\""));
    CHECK(c.n_hidden == 1);
    CHECK(strcmp(c.hidden[0].title, "Noise") == 0);
    CHECK(config_is_hidden_str(&c, "c:\\tools\\noise.exe"));
    CHECK(config_add_hidden_line(&c, "Cy = C:\\Docs\\\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82.txt"));
    CHECK(config_is_hidden_str(&c, "C:\\Docs\\\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82.txt"));
    CHECK(config_remove_hidden(&c, 1));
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
    wchar_t tdir[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, tdir);
    CHECK(n > 0 && n < MAX_PATH);
    WBuf p = {0};
    CHECK(wb_push_slice(&p, (const uint16_t *)tdir, n));
    CHECK(wb_push_wstr(&p, L"lyaris_unit_test.ini"));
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

static int32_t score_fold(const char *q, const char *name, bool fuzzy) {
    size_t ql = strlen(q);
    uint8_t *buf = (uint8_t *)malloc(ql + 1);
    memcpy(buf, q, ql + 1);
    fz_fold_inplace(buf, ql);
    int32_t sc = fz_score_query(buf, (int32_t)ql, (const uint8_t *)name, (int32_t)strlen(name), fuzzy ? 1 : 0);
    free(buf);
    return sc;
}

static void test_utf8_cjk_and_unicode_folding(void) {
    CHECK(score_s("\xE4\xB8\xAD", "\xE4\xB8\x80\xE4\xBA\x8C\xE4\xB8\x89", true) == 0);
    CHECK(score_s("\xE4\xB8\xAD\xE6\x96\x87", "\xE4\xB8\x80\xE4\xBA\x8C\xE4\xB8\x89", true) == 0);
    CHECK(score_s("\xE4\xB8\xAD\xE6\x96\x87", "\xE4\xB8\xAD\xE6\x97\xA5\xE6\x96\x87", true) > 0);
    CHECK(score_s("\xE4\xB8\xAD\xE6\x96\x87", "\xE4\xB8\xAD\xE6\x97\xA5\xE6\x96\x87", false) == 0);
    int32_t cjk_mid = score_s("\xE4\xB8\xAD\xE7\xAC\x94",
                              "\xE6\x88\x91\xE7\x9A\x84\xE4\xB8\xAD\xE6\x96\x87\xE7\xAC\x94\xE8\xAE\xB0.txt", true);
    int32_t cjk_start = score_s("\xE4\xB8\xAD\xE7\xAC\x94",
                                "\xE4\xB8\xAD\xE6\x96\x87\xE7\xAC\x94\xE8\xAE\xB0.txt", true);
    CHECK(cjk_mid > 0 && cjk_start > cjk_mid);

    CHECK(score_fold("\xD0\x9F\xD0\xA0\xD0\x98\xD0\x92\xD0\x95\xD0\xA2",
                     "\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82", false) == 10000);
    CHECK(score_fold("\xD0\x81\xD0\x96", "\xD1\x91\xD0\xB6", false) == 10000);
    CHECK(score_fold("\xCE\x91\xCE\xA0\xCE\xA9", "\xCE\xB1\xCF\x80\xCF\x89", false) == 10000);
    CHECK(score_fold("\xC5\x81\xC3\x93\x44\xC5\xB9", "\xC5\x82\xC3\xB3\x64\xC5\xBA", false) == 10000);
    CHECK(score_fold("\xC4\x8C\x45\x53\x4B\xC3\x9D", "\xC4\x8D\x65\x73\x6B\xC3\xBD", false) == 10000);
}

static void test_config_roundtrip_edge_cases(void) {
    const char *ini =
        "[extra_roots]\n"
        "; comment line\n"
        "C:\\Users\\Me\\A, B; C\\Projects\n"
        "D:\\Work, 2026\n"
        "[commands]\n"
        "# comment without equals\n"
        "#quick = @cmd.exe /c echo hi\n"
        ";notes | nt = notepad.exe\n"
        "[hidden]\n"
        "; ignored comment\n"
        "#notes.txt = C:\\Docs\\#notes.txt\n"
        ";tmp = C:\\Docs\\;tmp\n";

    Config c = {0};
    config_parse(&c, ini, strlen(ini));
    CHECK(c.n_extra_roots == 2);
    CHECK(wcscmp(c.extra_roots[0], L"C:\\Users\\Me\\A, B; C\\Projects") == 0);
    CHECK(wcscmp(c.extra_roots[1], L"D:\\Work, 2026") == 0);
    CHECK(c.n_commands == 2);
    CHECK(strcmp(c.commands[0].title, "#quick") == 0);
    CHECK(strcmp(c.commands[1].title, ";notes") == 0);
    CHECK(c.n_hidden == 2);
    CHECK(strcmp(c.hidden[0].title, "#notes.txt") == 0);
    CHECK(config_is_hidden_str(&c, "C:\\Docs\\#notes.txt"));
    CHECK(config_is_hidden_str(&c, "C:\\Docs\\;tmp"));
    config_free(&c);
}

static void test_search_dedup_apps_and_commands(void) {
    Config cfg;
    config_init_default(&cfg);
    History hist = {0};
    Favorites favs = {0};

    WBuf strs = {0};
    AppsCache ac = {0};
    AppItem items[3];
    const wchar_t *names[3] = { L"Registry Editor", L"Recovery Drive", L"registry editor" };
    const wchar_t *launches[3] = { L"app:reg1", L"app:rec1", L"app:reg2" };
    for (int i = 0; i < 3; i++) {
        uint32_t no = (uint32_t)strs.len, nl = (uint32_t)wcslen(names[i]);
        wb_push_slice(&strs, (const uint16_t *)names[i], nl);
        uint32_t lo = (uint32_t)strs.len, ll = (uint32_t)wcslen(launches[i]);
        wb_push_slice(&strs, (const uint16_t *)launches[i], ll);
        uint32_t o8 = (uint32_t)ac.names8.len;
        wtf8_push(&ac.names8, (const uint16_t *)names[i], nl);
        items[i] = (AppItem){ o8, (uint32_t)(ac.names8.len - o8), no, nl, lo, ll, NO_ICON };
    }
    ac.base = (const uint8_t *)strs.data;
    ac.len = strs.len * 2;
    ac.strings_off = 0;
    ac.icons_off = ac.len;
    ac.apps = items;
    ac.n_apps = 3;
    ac.folder_icon = NO_ICON;
    ac.file_icon = NO_ICON;

    history_bump(&hist, (const uint16_t *)L"app:reg1", 8);
    history_bump(&hist, (const uint16_t *)L"app:reg1", 8);
    history_bump(&hist, (const uint16_t *)L"app:rec1", 8);

    SearchCtx cx = { &ac, NULL, &hist, &favs, &cfg, 0 };
    ResultList rl = {0};

    search_run(L"re", 2, &cx, &rl);
    int reg_count = 0;
    bool reg_is_app = false;
    for (size_t i = 0; i < rl.len; i++) {
        if (_wcsicmp((const wchar_t *)rl.items[i].title, L"Registry Editor") == 0) {
            reg_count++;
            if (rl.items[i].kind == KIND_APP) reg_is_app = true;
        }
    }
    CHECK(reg_count == 1);
    CHECK(reg_is_app);

    search_run(L"regedit", 7, &cx, &rl);
    CHECK(rl.len >= 1);
    CHECK(rl.items[0].kind == KIND_APP);
    CHECK(_wcsicmp((const wchar_t *)rl.items[0].title, L"Registry Editor") == 0);
    int reg_alias_count = 0;
    for (size_t i = 0; i < rl.len; i++) {
        if (_wcsicmp((const wchar_t *)rl.items[i].title, L"Registry Editor") == 0) reg_alias_count++;
    }
    CHECK(reg_alias_count == 1);

    result_list_free(&rl);
    bb_free(&ac.names8);
    wb_free(&strs);
    favorites_free(&favs);
    history_free(&hist);
    config_free(&cfg);
}

static void test_command_history_and_drive_root_path(void) {
    Config cfg;
    config_init_default(&cfg);
    History hist = {0};
    Favorites favs = {0};

    CHECK(config_add_command_line(&cfg, "Tool Alpha = @cmd.exe /c echo alpha"));
    CHECK(config_add_command_line(&cfg, "Tool Beta = @cmd.exe /c echo beta"));
    const uint16_t beta_tgt[] = L"@cmd.exe /c echo beta";
    history_bump(&hist, beta_tgt, wcslen((const wchar_t *)beta_tgt));
    history_bump(&hist, beta_tgt, wcslen((const wchar_t *)beta_tgt));

    SearchCtx cx = { NULL, NULL, &hist, &favs, &cfg, 0 };
    ResultList rl = {0};
    search_run(L"tool", 4, &cx, &rl);
    CHECK(rl.len >= 2);
    CHECK(wcscmp((const wchar_t *)rl.items[0].title, L"Tool Beta") == 0);

    FileIndex fi = {0};
    wchar_t *roots[1] = { (wchar_t *)L"D:\\" };
    size_t rlens[1] = { 3 };
    fi.roots = roots;
    fi.root_lens = rlens;
    fi.n_roots = 1;
    bb_push_str(&fi.names, "README.md");
    FileEntry ent = { 0, 0x80000000u, 9, 0, fi_char_mask((const uint8_t *)"README.md", 9) };
    fi.entries = &ent;
    fi.n_entries = 1;
    WBuf fp = {0};
    fi_full_path(&fi, 0, &fp);
    CHECK(wcscmp((const wchar_t *)fp.data, L"D:\\README.md") == 0);
    wb_free(&fp);
    bb_free(&fi.names);

    result_list_free(&rl);
    favorites_free(&favs);
    history_free(&hist);
    config_free(&cfg);
}

static void test_multi_hotkey_ini_and_parent_path_search(void) {
    const char *ini =
        "[hotkeys]\n"
        "open = lwin, rwin, alt+space\n"
        "back = ctrl+b, alt+left\n"
        "quick_launch = alt, ctrl\n";
    Config cfg = {0};
    config_parse(&cfg, ini, strlen(ini));
    CHECK(cfg.n_open_hks == 3);
    CHECK(cfg.open_hks[0].vk == VK_LWIN && cfg.open_hks[1].vk == VK_RWIN && cfg.open_hks[2].vk == VK_SPACE);
    CHECK(strcmp(cfg.hotkey_label, "LWin, RWin, Alt+Space") == 0);
    CHECK(cfg.hk_back.count == 2 && keybind_matches(cfg.hk_back, MOD_BIT_CTRL, 'B') && keybind_matches(cfg.hk_back, MOD_BIT_ALT, VK_LEFT));
    CHECK(cfg.n_quick_mods == 2 && quick_mods_matches(&cfg, MOD_BIT_ALT) && quick_mods_matches(&cfg, MOD_BIT_CTRL));

    History hist = {0};
    Favorites favs = {0};
    FileIndex fi = {0};
    wchar_t *roots[2] = { (wchar_t *)L"C:\\Users\\me\\Desktop", (wchar_t *)L"C:\\Games" };
    size_t rlens[2] = { wcslen(roots[0]), wcslen(roots[1]) };
    fi.roots = roots;
    fi.root_lens = rlens;
    fi.n_roots = 2;

    FileEntry ents[5];
    uint32_t o0 = (uint32_t)fi.names.len; bb_push_str(&fi.names, "Terraria");
    ents[0] = (FileEntry){ o0, 0x80000001u, 8, 1, fi_char_mask((const uint8_t *)"Terraria", 8) };
    uint32_t o1 = (uint32_t)fi.names.len; bb_push_str(&fi.names, "ResourcePacks");
    ents[1] = (FileEntry){ o1, 0, 13, 1, fi_char_mask((const uint8_t *)"ResourcePacks", 13) };
    uint32_t o2 = (uint32_t)fi.names.len; bb_push_str(&fi.names, "Minecraft");
    ents[2] = (FileEntry){ o2, 0x80000001u, 9, 1, fi_char_mask((const uint8_t *)"Minecraft", 9) };
    uint32_t o3 = (uint32_t)fi.names.len; bb_push_str(&fi.names, "ResourcePacks");
    ents[3] = (FileEntry){ o3, 2, 13, 1, fi_char_mask((const uint8_t *)"ResourcePacks", 13) };
    uint32_t o4 = (uint32_t)fi.names.len; bb_push_str(&fi.names, "README.txt");
    ents[4] = (FileEntry){ o4, 0x80000000u, 10, 0, fi_char_mask((const uint8_t *)"README.txt", 10) };
    fi.entries = ents;
    fi.n_entries = 5;

    SearchCtx cx = { NULL, &fi, &hist, &favs, &cfg, 0 };
    ResultList rl = {0};

    search_run(L"terraria resource", 17, &cx, &rl);
    CHECK(rl.len >= 1);
    CHECK(wcscmp((const wchar_t *)rl.items[0].title, L"ResourcePacks") == 0);
    CHECK(wcscmp((const wchar_t *)rl.items[0].target, L"C:\\Games\\Terraria\\ResourcePacks") == 0);

    search_run(L"desktop readme", 14, &cx, &rl);
    CHECK(rl.len >= 1);
    CHECK(wcscmp((const wchar_t *)rl.items[0].title, L"README.txt") == 0);
    CHECK(wcscmp((const wchar_t *)rl.items[0].target, L"C:\\Users\\me\\Desktop\\README.txt") == 0);

    search_run(L"resourcepacks", 13, &cx, &rl);
    CHECK(rl.len >= 2);
    CHECK(wcscmp((const wchar_t *)rl.items[0].target, L"C:\\Games\\Minecraft\\ResourcePacks") == 0);
    CHECK(wcscmp((const wchar_t *)rl.items[1].target, L"C:\\Games\\Terraria\\ResourcePacks") == 0);

    char long_parent[250];
    memset(long_parent, 'x', sizeof(long_parent));
    memcpy(long_parent, "SuperFolder_", 12);
    FileIndex fi2 = {0};
    fi2.roots = roots;
    fi2.root_lens = rlens;
    fi2.n_roots = 2;
    FileEntry ents2[2];
    uint32_t lp_off = (uint32_t)fi2.names.len;
    bb_push_bytes(&fi2.names, long_parent, sizeof(long_parent));
    ents2[0] = (FileEntry){ lp_off, 0x80000001u, (uint16_t)sizeof(long_parent), 1,
                            fi_char_mask((const uint8_t *)long_parent, sizeof(long_parent)) };
    uint32_t fn_off = (uint32_t)fi2.names.len;
    bb_push_str(&fi2.names, "TargetNote.txt");
    ents2[1] = (FileEntry){ fn_off, 0, 14, 0, fi_char_mask((const uint8_t *)"TargetNote.txt", 14) };
    fi2.entries = ents2;
    fi2.n_entries = 2;
    SearchCtx cx2 = { NULL, &fi2, &hist, &favs, &cfg, 0 };
    search_run(L"superfolder targetnote", 22, &cx2, &rl);
    CHECK(rl.len == 1);
    CHECK(wcscmp((const wchar_t *)rl.items[0].title, L"TargetNote.txt") == 0);
    bb_free(&fi2.names);

    char long_utf8[300];
    for (int i = 0; i < 95; i++) {
        long_utf8[i * 3 + 0] = (char)0xE4;
        long_utf8[i * 3 + 1] = (char)0xB8;
        long_utf8[i * 3 + 2] = (char)0xAD;
    }
    long_utf8[95 * 3] = 0;
    CHECK(score_s("\xE4\xB8\xAD\xE4\xB8\xAD", long_utf8, false) > 0);

    result_list_free(&rl);
    bb_free(&fi.names);
    favorites_free(&favs);
    history_free(&hist);
    config_free(&cfg);
}

static void test_web_search_url_and_fav_compact(void) {
    Config c;
    config_init_default(&c);
    CHECK(strcmp(c.web_search_url, DEFAULT_WEB_SEARCH_URL) == 0);

    Favorites favs = {0};
    const uint16_t t1[] = L"cmd:one";
    const uint16_t t2[] = L"lyaris:settings";
    CHECK(favorites_toggle(&favs, FAV_COMMAND, t1, wcslen((const wchar_t *)t1)) == true);
    CHECK(favorites_toggle(&favs, FAV_COMMAND, t2, wcslen((const wchar_t *)t2)) == true);
    size_t p_both = favs.pool.len;
    CHECK(favorites_toggle(&favs, FAV_COMMAND, t1, wcslen((const wchar_t *)t1)) == false);
    CHECK(favs.pool.len < p_both && favs.n_items == 1);
    CHECK(favorites_rank(&favs, FAV_COMMAND, t2, wcslen((const wchar_t *)t2)) == 0);
    CHECK(favorites_toggle(&favs, FAV_COMMAND, t2, wcslen((const wchar_t *)t2)) == false);
    CHECK(favs.pool.len == 0 && favs.n_items == 0);

    const char *ini1 = "[general]\nweb_search_url = https://search.brave.com/search?q=%s&a=1;2\n";
    config_parse(&c, ini1, strlen(ini1));
    CHECK(strcmp(c.web_search_url, "https://search.brave.com/search?q=%s&a=1;2") == 0);

    const char *ini2 = "[general]\nweb_search_url =\n";
    config_parse(&c, ini2, strlen(ini2));
    CHECK(strcmp(c.web_search_url, DEFAULT_WEB_SEARCH_URL) == 0);

    History hist = {0};
    FileIndex fi = {0};
    wchar_t *roots[1] = { (wchar_t *)L"C:\\Docs" };
    size_t rlens[1] = { 7 };
    fi.roots = roots;
    fi.root_lens = rlens;
    fi.n_roots = 1;
    const char *cjk_name = "\xE4\xB8\xAD\xE6\x96\x87\xE7\xAC\x94\xE8\xAE\xB0.txt";
    bb_push_str(&fi.names, cjk_name);
    FileEntry ent = { 0, 0x80000000u, (uint16_t)strlen(cjk_name), 0, fi_char_mask((const uint8_t *)cjk_name, strlen(cjk_name)) };
    fi.entries = &ent;
    fi.n_entries = 1;
    SearchCtx cx = { NULL, &fi, &hist, &favs, &c, 0 };
    ResultList rl = {0};
    const uint16_t one_cjk[2] = { 0x4E2D, 0 };
    search_run(one_cjk, 1, &cx, &rl);
    CHECK(rl.len == 0);
    const uint16_t two_cjk[3] = { 0x4E2D, 0x6587, 0 };
    search_run(two_cjk, 2, &cx, &rl);
    CHECK(rl.len == 1);
    result_list_free(&rl);
    bb_free(&fi.names);
    history_free(&hist);

    favorites_free(&favs);
    config_free(&c);
}

static void test_favorites_ranking_and_sleep_default(void) {
    Config cfg;
    config_init_default(&cfg);
    bool found_sleep = false;
    for (size_t i = 0; i < cfg.n_commands; i++) {
        if (strcmp(cfg.commands[i].title, "Sleep") == 0 &&
            strcmp(cfg.commands[i].target, "lyaris:sleep") == 0) {
            found_sleep = true;
            break;
        }
    }
    CHECK(found_sleep);

    WBuf strs = {0};
    AppsCache ac = {0};
    AppItem items[3];
    const wchar_t *names[3] = { L"Chrome Browser", L"Codex", L"Code" };
    const wchar_t *launches[3] = { L"app:chrome", L"app:codex", L"app:code" };
    for (int i = 0; i < 3; i++) {
        uint32_t no = (uint32_t)strs.len, nl = (uint32_t)wcslen(names[i]);
        wb_push_slice(&strs, (const uint16_t *)names[i], nl);
        uint32_t lo = (uint32_t)strs.len, ll = (uint32_t)wcslen(launches[i]);
        wb_push_slice(&strs, (const uint16_t *)launches[i], ll);
        uint32_t o8 = (uint32_t)ac.names8.len;
        wtf8_push(&ac.names8, (const uint16_t *)names[i], nl);
        items[i] = (AppItem){ o8, (uint32_t)(ac.names8.len - o8), no, nl, lo, ll, NO_ICON };
    }
    ac.base = (const uint8_t *)strs.data;
    ac.len = strs.len * 2;
    ac.strings_off = 0;
    ac.icons_off = ac.len;
    ac.apps = items;
    ac.n_apps = 3;
    ac.folder_icon = NO_ICON;
    ac.file_icon = NO_ICON;

    History hist = {0};
    Favorites favs = {0};
    favorites_toggle(&favs, FAV_APP, (const uint16_t *)L"app:chrome", 10);
    favorites_toggle(&favs, FAV_APP, (const uint16_t *)L"app:codex", 9);
    favorites_toggle(&favs, FAV_APP, (const uint16_t *)L"app:code", 8);

    SearchCtx cx = { &ac, NULL, &hist, &favs, &cfg, 0 };
    ResultList rl = {0};

    search_run(L"", 0, &cx, &rl);
    CHECK(rl.len == 3);
    CHECK(wcscmp((const wchar_t *)rl.items[0].title, L"Chrome Browser") == 0);
    CHECK(wcscmp((const wchar_t *)rl.items[1].title, L"Codex") == 0);
    CHECK(wcscmp((const wchar_t *)rl.items[2].title, L"Code") == 0);

    search_run(L"code", 4, &cx, &rl);
    CHECK(rl.len >= 2);
    CHECK(wcscmp((const wchar_t *)rl.items[0].title, L"Code") == 0);
    CHECK(wcscmp((const wchar_t *)rl.items[1].title, L"Codex") == 0);

    result_list_free(&rl);
    bb_free(&ac.names8);
    wb_free(&strs);
    favorites_free(&favs);
    history_free(&hist);
    config_free(&cfg);
}

static void test_audit_regressions(void) {
    ByteBuf b = {0};
    CHECK(!detect_url(":80", &b));
    CHECK(!detect_url(":3000/test", &b));
    CHECK(!detect_url("localhost:0", &b));
    CHECK(!detect_url("127.0.0.1:999999999", &b));
    CHECK(!detect_url("example.com:65536", &b));
    b.len = 0;
    CHECK(detect_url("localhost:65535", &b));
    CHECK(strcmp((const char *)b.data, "http://localhost:65535") == 0);
    b.len = 0;
    CHECK(detect_url("https://en.wikipedia.org/wiki/C%2B%2B", &b));
    CHECK(strcmp((const char *)b.data, "https://en.wikipedia.org/wiki/C%2B%2B") == 0);

    b.len = 0;
    CHECK(!detect_run("https://en.wikipedia.org/wiki/C%2B%2B", &b));
    CHECK(!detect_run("50% off 20%", &b));
    b.len = 0;
    CHECK(detect_run("\"%APPDATA%\\Lyaris\"", &b));
    b.len = 0;
    CHECK(detect_run("\"C:\\Program Files\\App\\app.exe\" --flag", &b));
    bb_free(&b);

    uint32_t m = 0, vk = 0;
    char lbl[128], raw[64];
    CHECK(!parse_hotkey("ctrl+lwin", &m, &vk, lbl, sizeof(lbl)));
    CHECK(!parse_hotkey("alt+rwin", &m, &vk, lbl, sizeof(lbl)));
    CHECK(!parse_hotkey("win+lwin", &m, &vk, lbl, sizeof(lbl)));
    CHECK(!parse_hotkey("ctrl+a+b", &m, &vk, lbl, sizeof(lbl)));
    CHECK(!parse_hotkey("space+lwin", &m, &vk, lbl, sizeof(lbl)));
    Keybind kb = {0};
    CHECK(!parse_keybind("ctrl+a+b", &kb));

    CHECK(format_keybind_raw(MOD_BIT_CTRL, VK_OEM_COMMA, raw, sizeof(raw)));
    CHECK(strcmp(raw, "ctrl+comma") == 0);
    Config cfg = {0};
    config_init_default(&cfg);
    CHECK(config_set_keybind(&cfg.hk_favorite_raw, &cfg.hk_favorite, "ctrl+,"));
    CHECK(cfg.hk_favorite.count == 1 && cfg.hk_favorite.items[0].vk == VK_OEM_COMMA);
    CHECK(strcmp(cfg.hk_favorite_raw, "ctrl+comma") == 0);
    CHECK(config_set_keybind(&cfg.hk_favorite_raw, &cfg.hk_favorite, "ctrl+f, ctrl+,"));
    CHECK(cfg.hk_favorite.count == 2 && cfg.hk_favorite.items[1].vk == VK_OEM_COMMA);
    format_hk_display(cfg.hk_favorite_raw, lbl, sizeof(lbl));
    CHECK(strcmp(lbl, "Ctrl+F, Ctrl+Comma") == 0);
    CHECK(!config_add_keybind(&cfg.hk_favorite_raw, &cfg.hk_favorite, "none"));
    CHECK(cfg.hk_favorite.count == 2);
    CHECK(!config_add_quick_mods(&cfg, "none"));
    CHECK(cfg.n_quick_mods == 1);

    const char *bom_ini =
        "\xEF\xBB\xBF[hotkeys]\n"
        "open = ctrl + ; ; comment\n"
        "favorite = ctrl+f, ctrl+comma\n"
        "[appearance]\n"
        "opacity = 50%\n";
    config_parse(&cfg, bom_ini, strlen(bom_ini));
    CHECK(cfg.n_open_hks == 1 && cfg.open_hks[0].mods == HK_MOD_CTRL && cfg.open_hks[0].vk == VK_OEM_1);
    CHECK(cfg.hk_favorite.count == 2 && cfg.hk_favorite.items[1].vk == VK_OEM_COMMA);
    CHECK(cfg.opacity == 50);

    CHECK(config_add_hidden_line(&cfg, "\"C:\\Program Files\\My App\\foo.exe\""));
    CHECK(cfg.n_hidden == 1 && strcmp(cfg.hidden[0].title, "foo") == 0);
    CHECK(config_add_hidden_line(&cfg, "\"C:\\Users\\John Doe\\Desktop\\Secret Plan.pdf\""));
    CHECK(cfg.n_hidden == 2 && strcmp(cfg.hidden[1].title, "Secret Plan.pdf") == 0);

    CHECK(config_add_hidden_line(&cfg, "One = C:\\Docs\\\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82.txt"));
    CHECK(config_add_hidden_line(&cfg, "Two = C:\\Docs\\Other.txt"));
    CHECK(!config_update_hidden_line(&cfg, 3, "Dup = C:\\Docs\\\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82.txt"));
    CHECK(cfg.n_hidden == cfg.n_hidden_keys);

    size_t nc0 = cfg.n_commands;
    CHECK(config_add_command_line(&cfg, "\"C:\\Program Files\\App\\app.exe\" --mode=fast"));
    CHECK(strcmp(cfg.commands[nc0].title, "app") == 0);
    CHECK(strcmp(cfg.commands[nc0].target, "\"C:\\Program Files\\App\\app.exe\" --mode=fast") == 0);
    CHECK(config_add_command_line(&cfg, "@powershell.exe -NoProfile -Command $x=1"));
    CHECK(strcmp(cfg.commands[nc0 + 1].title, "powershell") == 0);
    CHECK(strcmp(cfg.commands[nc0 + 1].target, "@powershell.exe -NoProfile -Command $x=1") == 0);
    CHECK(config_add_command_line(&cfg, "ms-settings:privacy?a=1"));
    CHECK(strcmp(cfg.commands[nc0 + 2].target, "ms-settings:privacy?a=1") == 0);

    const uint16_t r1[] = L"C:\\\\\\\\";
    CHECK(config_add_extra_root(&cfg, r1, wcslen((const wchar_t *)r1)));
    CHECK(wcscmp(cfg.extra_roots[0], L"C:\\") == 0);
    const uint16_t r2[] = L"D:/Notes///";
    CHECK(config_add_extra_root(&cfg, r2, wcslen((const wchar_t *)r2)));
    CHECK(wcscmp(cfg.extra_roots[1], L"D:\\Notes") == 0);

    const uint8_t bad1[] = { 'c', 'a', 'f', 0xE9, '!', 'x' };
    WBuf wb = {0};
    wtf8_decode(bad1, sizeof(bad1), &wb);
    CHECK(wb.len == 6 && wb.data[0] == 'c' && wb.data[3] == 0xFFFD && wb.data[4] == '!' && wb.data[5] == 'x');
    wb.len = 0;
    const uint8_t bad2[] = { 0xFF, 0xBF, 0xBF, 0xBF };
    wtf8_decode(bad2, sizeof(bad2), &wb);
    CHECK(wb.len == 4 && wb.data[0] == 0xFFFD && wb.data[1] == 0xFFFD && wb.data[2] == 0xFFFD && wb.data[3] == 0xFFFD);
    wb_free(&wb);

    CHECK(parse_i32_w(L"3000000000") == INT32_MAX);
    CHECK(parse_i32_w(L"-3000000000") == INT32_MIN);

    CHECK(score_s("theme ", "Theme", true) > 0);
    CHECK(score_s(" theme ", "Theme", true) > 0);
    CHECK(score_s("bar", "Caf\xC3\xA9""Bar", false) >= 7001);

    char q65[200], h65[200];
    size_t qp = 0, hp = 0;
    for (int i = 0; i < 64; i++) {
        q65[qp++] = (char)0xE4; q65[qp++] = (char)0xB8; q65[qp++] = (char)0xAD;
        h65[hp++] = (char)0xE4; h65[hp++] = (char)0xB8; h65[hp++] = (char)0xAD;
    }
    q65[qp++] = 'X'; q65[qp] = 0;
    h65[hp++] = 'Y'; h65[hp] = 0;
    CHECK(score_s(q65, h65, true) == 0);

    config_free(&cfg);
    config_init_default(&cfg);
    History hist = {0};
    Favorites favs = {0};
    SearchCtx cx = { NULL, NULL, &hist, &favs, &cfg, 0 };
    ResultList rl = {0};

    const wchar_t *mw_q[] = { L"settings display", L"empty bin", L"win update", L"env var", L"edit plan" };
    const wchar_t *mw_exp[] = { L"Display Settings", L"Empty Recycle Bin", L"Windows Update",
                                L"Environment Variables", L"Edit Power Plan" };
    for (size_t i = 0; i < 5; i++) {
        search_run((const uint16_t *)mw_q[i], wcslen(mw_q[i]), &cx, &rl);
        CHECK(rl.len >= 1 && wcscmp((const wchar_t *)rl.items[0].title, mw_exp[i]) == 0);
    }

    search_run((const uint16_t *)L"https://en.wikipedia.org/wiki/C%2B%2B", 37, &cx, &rl);
    CHECK(rl.len >= 1 && rl.items[0].kind == KIND_URL);

    FileIndex fi = {0};
    wchar_t *roots[1] = { (wchar_t *)L"C:\\Docs" };
    size_t rlens[1] = { 7 };
    fi.roots = roots;
    fi.root_lens = rlens;
    fi.n_roots = 1;
    FileEntry ents[40];
    for (int i = 0; i < 40; i++) {
        char nm[32];
        snprintf(nm, sizeof(nm), "report_%02d.txt", i);
        uint32_t off = (uint32_t)fi.names.len;
        bb_push_str(&fi.names, nm);
        uint16_t meta = (uint16_t)(today_days() > (uint16_t)i ? today_days() - (uint16_t)i : 0);
        ents[i] = (FileEntry){ off, 0x80000000u, (uint16_t)strlen(nm), meta,
                               fi_char_mask((const uint8_t *)nm, strlen(nm)) };
    }
    fi.entries = ents;
    fi.n_entries = 40;
    const uint16_t fav_path[] = L"C:\\Docs\\report_38.txt";
    CHECK(favorites_toggle(&favs, FAV_FILE, fav_path, wcslen((const wchar_t *)fav_path)));
    SearchCtx fcx = { NULL, &fi, &hist, &favs, &cfg, 0 };
    search_run((const uint16_t *)L"report", 6, &fcx, &rl);
    CHECK(rl.len >= 1);
    CHECK(wcscmp((const wchar_t *)rl.items[0].target, (const wchar_t *)fav_path) == 0);
    CHECK(rl.items[0].favorited);

    result_list_free(&rl);
    bb_free(&fi.names);
    favorites_free(&favs);
    history_free(&hist);
    config_free(&cfg);
}

int main(void) {
    printf("Running Lyaris pure-C unit tests...\n");
    RUN(test_match_tiers_ordered);
    RUN(test_fuzzy_needs_word_start);
    RUN(test_multi_word_and_latin1);
    RUN(test_utf8_cjk_and_unicode_folding);
    RUN(test_wtf8_ill_formed_roundtrip);
    RUN(test_cmdline_quote_and_parse_roundtrip);
    RUN(test_parse_hotkey_variants);
    RUN(test_config_parse_and_hidden);
    RUN(test_config_roundtrip_edge_cases);
    RUN(test_detect_url_and_run_and_encode);
    RUN(test_search_commands_and_favorites);
    RUN(test_search_dedup_apps_and_commands);
    RUN(test_command_history_and_drive_root_path);
    RUN(test_multi_hotkey_ini_and_parent_path_search);
    RUN(test_web_search_url_and_fav_compact);
    RUN(test_favorites_ranking_and_sleep_default);
    RUN(test_fmt_and_parse_numbers);
    RUN(test_in_ui_config_mutations_and_hotkeys);
    RUN(test_config_atomic_ini_roundtrip);
    RUN(test_audit_regressions);
    printf("\nResults: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
