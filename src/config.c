#include "lyaris.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    HKEY root;
    const wchar_t *key;
    const wchar_t *name;
    uint32_t val;
} ShellPolicyEntry;

static const ShellPolicyEntry kShellPolicies[] = {
    { HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\CoreUI", L"IsPrelaunchEnabled", 0 },
    { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\ImmersiveShell\\Launcher", L"AllowAutoAppRestartOnCrash", 0 },
    { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\StartMenu", L"PrelaunchOverride", 0 },
    { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows\\Windows Search", L"DisableSearch", 1 },
    { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Search", L"DisableSearch", 1 },
};

void apply_user_search_policy(bool disable) {
    static const wchar_t *const kCuSearch = L"Software\\Microsoft\\Windows\\CurrentVersion\\Search";
    if (disable) reg_set_dword(HKEY_CURRENT_USER, kCuSearch, L"DisableSearch", 1);
    else reg_del_value(HKEY_CURRENT_USER, kCuSearch, L"DisableSearch");
}

static bool shell_policy_has_backup(void) {
    static const wchar_t *const kLyKey = L"SOFTWARE\\Lyaris";
    uint32_t v = 0;
    if (reg_dword(HKEY_LOCAL_MACHINE, kLyKey, L"PrevWSearchStart", &v)) return true;
    if (reg_dword(HKEY_CURRENT_USER, L"Software\\Lyaris", L"PrevWSearchStart", &v)) return true;
    for (size_t i = 0; i < sizeof(kShellPolicies) / sizeof(kShellPolicies[0]); i++) {
        wchar_t en[16] = L"PrevPol0E";
        en[7] = (wchar_t)(L'0' + i);
        if (reg_dword(HKEY_LOCAL_MACHINE, kLyKey, en, &v)) return true;
    }
    return false;
}

bool shell_policy_matches(bool disable) {
    uint32_t ws = 0;
    bool has_ws = reg_dword(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\WSearch", L"Start", &ws);
    if (disable) {
        if (!has_ws || ws != 4) return false;
        for (size_t i = 0; i < sizeof(kShellPolicies) / sizeof(kShellPolicies[0]); i++) {
            uint32_t v = 0;
            if (!reg_dword(kShellPolicies[i].root, kShellPolicies[i].key, kShellPolicies[i].name, &v) ||
                v != kShellPolicies[i].val) {
                return false;
            }
        }
        return true;
    } else {
        if (shell_policy_has_backup()) return false;
        if (has_ws && ws == 4) return false;
        for (size_t i = 0; i < sizeof(kShellPolicies) / sizeof(kShellPolicies[0]); i++) {
            uint32_t v = 0;
            if (reg_dword(kShellPolicies[i].root, kShellPolicies[i].key, kShellPolicies[i].name, &v)) {
                return false;
            }
        }
        return true;
    }
}

bool shell_policy_any_set(void) {
    if (shell_policy_has_backup()) return true;
    for (size_t i = 0; i < sizeof(kShellPolicies) / sizeof(kShellPolicies[0]); i++) {
        uint32_t v = 0;
        if (reg_dword(kShellPolicies[i].root, kShellPolicies[i].key, kShellPolicies[i].name, &v)) {
            return true;
        }
    }
    return false;
}

int helper_shell_policy(int argc, wchar_t **argv) {
    static const wchar_t *const kWsKey = L"SYSTEM\\CurrentControlSet\\Services\\WSearch";
    static const wchar_t *const kLyKey = L"SOFTWARE\\Lyaris";
    bool disable = !(argc > 1 && _wcsicmp(argv[1], L"off") == 0);
    if (disable) {
        uint32_t saved = 0;
        if (!reg_dword(HKEY_LOCAL_MACHINE, kLyKey, L"PrevWSearchStart", &saved)) {
            uint32_t cur_s = 2, cur_d = 0;
            if (reg_dword(HKEY_LOCAL_MACHINE, kWsKey, L"Start", &cur_s)) {
                reg_dword(HKEY_LOCAL_MACHINE, kWsKey, L"DelayedAutostart", &cur_d);
                reg_set_dword(HKEY_LOCAL_MACHINE, kLyKey, L"PrevWSearchStart", cur_s);
                reg_set_dword(HKEY_LOCAL_MACHINE, kLyKey, L"PrevWSearchDelayed", cur_d);
            }
        }
        for (size_t i = 0; i < sizeof(kShellPolicies) / sizeof(kShellPolicies[0]); i++) {
            wchar_t en[16] = L"PrevPol0E", vn[16] = L"PrevPol0V";
            en[7] = (wchar_t)(L'0' + i);
            vn[7] = (wchar_t)(L'0' + i);
            uint32_t already = 0;
            if (!reg_dword(HKEY_LOCAL_MACHINE, kLyKey, en, &already)) {
                uint32_t orig = 0;
                bool existed = reg_dword(kShellPolicies[i].root, kShellPolicies[i].key, kShellPolicies[i].name, &orig);
                reg_set_dword(HKEY_LOCAL_MACHINE, kLyKey, en, existed ? 1u : 0u);
                if (existed) reg_set_dword(HKEY_LOCAL_MACHINE, kLyKey, vn, orig);
            }
            reg_set_dword(kShellPolicies[i].root, kShellPolicies[i].key, kShellPolicies[i].name, kShellPolicies[i].val);
        }
        const wchar_t *a1[] = { L"config", L"WSearch", L"start=", L"disabled" };
        const wchar_t *a2[] = { L"stop", L"WSearch" };
        const wchar_t *a3[] = { L"/F", L"/IM", L"StartMenuExperienceHost.exe", L"/IM", L"SearchHost.exe" };
        run_sys_quiet(L"sc.exe", a1, 4);
        run_sys_quiet(L"sc.exe", a2, 2);
        run_sys_quiet(L"taskkill.exe", a3, 5);
        return shell_policy_matches(true) ? 0 : 1;
    } else {
        bool ok = true;
        for (size_t i = 0; i < sizeof(kShellPolicies) / sizeof(kShellPolicies[0]); i++) {
            wchar_t en[16] = L"PrevPol0E", vn[16] = L"PrevPol0V";
            en[7] = (wchar_t)(L'0' + i);
            vn[7] = (wchar_t)(L'0' + i);
            uint32_t existed = 0, orig = 0;
            bool step_ok;
            if (reg_dword(HKEY_LOCAL_MACHINE, kLyKey, en, &existed) && existed == 1u &&
                reg_dword(HKEY_LOCAL_MACHINE, kLyKey, vn, &orig)) {
                step_ok = reg_set_dword(kShellPolicies[i].root, kShellPolicies[i].key, kShellPolicies[i].name, orig);
            } else {
                uint32_t tmp = 0;
                step_ok = reg_del_value(kShellPolicies[i].root, kShellPolicies[i].key, kShellPolicies[i].name) ||
                          !reg_dword(kShellPolicies[i].root, kShellPolicies[i].key, kShellPolicies[i].name, &tmp);
            }
            if (step_ok) {
                reg_del_value(HKEY_LOCAL_MACHINE, kLyKey, en);
                reg_del_value(HKEY_LOCAL_MACHINE, kLyKey, vn);
            } else {
                ok = false;
            }
        }
        uint32_t prev_s = 2, prev_d = 1;
        if (reg_dword(HKEY_LOCAL_MACHINE, kLyKey, L"PrevWSearchStart", &prev_s)) {
            prev_d = 0;
            reg_dword(HKEY_LOCAL_MACHINE, kLyKey, L"PrevWSearchDelayed", &prev_d);
        } else if (reg_dword(HKEY_CURRENT_USER, L"Software\\Lyaris", L"PrevWSearchStart", &prev_s)) {
            prev_d = 0;
            reg_dword(HKEY_CURRENT_USER, L"Software\\Lyaris", L"PrevWSearchDelayed", &prev_d);
        }
        bool ws_ok = true;
        uint32_t cur_ws = 0;
        if (prev_s != 4 && reg_dword(HKEY_LOCAL_MACHINE, kWsKey, L"Start", &cur_ws)) {
            const wchar_t *mode = prev_s == 3 ? L"demand" : (prev_d ? L"delayed-auto" : L"auto");
            const wchar_t *a1[] = { L"config", L"WSearch", L"start=", mode };
            ws_ok = run_sys_quiet(L"sc.exe", a1, 4);
            if (ws_ok && prev_s == 2) {
                const wchar_t *a2[] = { L"start", L"WSearch" };
                run_sys_quiet(L"sc.exe", a2, 2);
            }
        }
        if (ws_ok) {
            reg_del_value(HKEY_LOCAL_MACHINE, kLyKey, L"PrevWSearchStart");
            reg_del_value(HKEY_LOCAL_MACHINE, kLyKey, L"PrevWSearchDelayed");
        } else {
            ok = false;
        }
        if (ok) {
            RegDeleteKeyW(HKEY_LOCAL_MACHINE, kLyKey);
            RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Lyaris");
        }
        return ok ? 0 : 1;
    }
}

static bool is_none_token(const char *t) {
    return !t[0] || ascii_ieq(t, "none") || ascii_ieq(t, "off") || ascii_ieq(t, "disabled");
}

static bool parse_f_key(const char *s, uint32_t *out_vk) {
    if ((s[0] != 'f' && s[0] != 'F') || !s[1]) return false;
    uint64_t n = 0;
    if (!parse_u64(s + 1, &n) || n < 1 || n > 24) return false;
    *out_vk = (uint32_t)(0x6Fu + n);
    return true;
}

static const char kKeyTable[] =
    "\x0D" "enter\0"     "\x0D" "return\0"
    "\x09" "tab\0"
    "\x20" "space\0"
    "\x1B" "esc\0"       "\x1B" "escape\0"
    "\x08" "backspace\0" "\x08" "back\0"
    "\x2E" "delete\0"    "\x2E" "del\0"
    "\x2D" "insert\0"    "\x2D" "ins\0"
    "\x24" "home\0"
    "\x23" "end\0"
    "\x21" "pageup\0"    "\x21" "pgup\0"
    "\x22" "pagedown\0"  "\x22" "pgdn\0"
    "\x26" "up\0"
    "\x28" "down\0"
    "\x25" "left\0"
    "\x27" "right\0"
    "\xC0" "`\0"         "\xC0" "backtick\0" "\xC0" "grave\0"
    "\xBD" "-\0"         "\xBD" "minus\0"
    "\xBB" "=\0"         "\xBB" "equals\0"
    "\xDB" "[\0"         "\xDD" "]\0"        "\xDC" "\\\0"
    "\xBA" ";\0"         "\xBA" "semicolon\0" "\xDE" "'\0"
    "\xBC" "comma\0"     "\xBC" ",\0"
    "\xBE" ".\0"         "\xBF" "/\0";

static bool parse_key_token(const char *low, uint16_t *vk_out) {
    for (const char *p = kKeyTable; *p; ) {
        uint8_t vk = (uint8_t)*p++;
        size_t l = strlen(p);
        if (strcmp(p, low) == 0) {
            *vk_out = vk;
            return true;
        }
        p += l + 1;
    }
    if (low[0] && !low[1] && ((low[0] >= 'a' && low[0] <= 'z') || (low[0] >= '0' && low[0] <= '9'))) {
        *vk_out = (uint16_t)(uint8_t)((low[0] >= 'a' && low[0] <= 'z') ? (low[0] - 32) : low[0]);
        return true;
    }
    uint32_t fvk = 0;
    if (parse_f_key(low, &fvk)) {
        *vk_out = (uint16_t)fvk;
        return true;
    }
    return false;
}

static bool vk_to_raw_token(uint16_t vk, char out[16]) {
    for (const char *p = kKeyTable; *p; ) {
        uint8_t kv = (uint8_t)*p++;
        size_t l = strlen(p);
        if (kv == vk) {
            memcpy(out, p, l + 1);
            return true;
        }
        p += l + 1;
    }
    if (vk >= 'A' && vk <= 'Z') { out[0] = (char)(vk + 32); out[1] = 0; return true; }
    if (vk >= '0' && vk <= '9') { out[0] = (char)vk; out[1] = 0; return true; }
    if (vk >= 0x70 && vk <= 0x87) {
        out[0] = 'f';
        fmt_u64(out + 1, (uint64_t)(vk - 0x6Fu));
        return true;
    }
    return false;
}

static void append_tok(char *buf, size_t cap, size_t *pos, const char *tok) {
    size_t tl = strlen(tok);
    if (*pos > 0 && *pos + 1 < cap) buf[(*pos)++] = '+';
    if (*pos + tl < cap) {
        memcpy(buf + *pos, tok, tl);
        *pos += tl;
    }
    if (cap > 0) buf[*pos < cap ? *pos : cap - 1] = 0;
}

bool format_keybind_raw(uint8_t mods, uint16_t vk, char *buf, size_t cap) {
    if (cap == 0) return false;
    buf[0] = 0;
    if (vk == 0) { append_tok(buf, cap, &(size_t){0}, "none"); return true; }
    char kt[16];
    if (!vk_to_raw_token(vk, kt)) return false;
    size_t pos = 0;
    if (mods & MOD_BIT_CTRL)  append_tok(buf, cap, &pos, "ctrl");
    if (mods & MOD_BIT_ALT)   append_tok(buf, cap, &pos, "alt");
    if (mods & MOD_BIT_SHIFT) append_tok(buf, cap, &pos, "shift");
    append_tok(buf, cap, &pos, kt);
    return true;
}

bool format_hotkey_raw(uint32_t mods, uint32_t vk, char *buf, size_t cap) {
    if (cap == 0) return false;
    buf[0] = 0;
    if (mods == HK_MOD_WIN && (vk == 0 || vk == VK_LWIN || vk == VK_RWIN)) {
        const char *w = (vk == VK_LWIN) ? "lwin" : ((vk == VK_RWIN) ? "rwin" : "win");
        size_t pos = 0;
        append_tok(buf, cap, &pos, w);
        return true;
    }
    char kt[16];
    if (vk == 0 || vk > 0xFFFFu || !vk_to_raw_token((uint16_t)vk, kt)) return false;
    size_t pos = 0;
    if (mods & HK_MOD_CTRL)  append_tok(buf, cap, &pos, "ctrl");
    if (mods & HK_MOD_ALT)   append_tok(buf, cap, &pos, "alt");
    if (mods & HK_MOD_SHIFT) append_tok(buf, cap, &pos, "shift");
    if (mods & HK_MOD_WIN)   append_tok(buf, cap, &pos, "win");
    append_tok(buf, cap, &pos, kt);
    return true;
}

void format_mods_raw(uint8_t mods, char *buf, size_t cap) {
    if (cap == 0) return;
    buf[0] = 0;
    size_t pos = 0;
    if (mods == 0) { append_tok(buf, cap, &pos, "none"); return; }
    if (mods & MOD_BIT_CTRL)  append_tok(buf, cap, &pos, "ctrl");
    if (mods & MOD_BIT_ALT)   append_tok(buf, cap, &pos, "alt");
    if (mods & MOD_BIT_SHIFT) append_tok(buf, cap, &pos, "shift");
}

static const char *find_hk_sep(const char *p) {
    for (size_t i = 0; p[i]; i++) {
        if (p[i] == ',') {
            size_t k = i;
            while (k > 0 && (p[k - 1] == ' ' || p[k - 1] == '\t')) k--;
            if (k > 0 && p[k - 1] == '+') continue;
            return p + i;
        }
    }
    return NULL;
}

static void format_hk_one_display(const char *raw, size_t rlen_all, char *buf, size_t cap) {
    if (cap == 0) return;
    buf[0] = 0;
    size_t pos = 0;
    const char *p = raw, *end = raw + rlen_all;
    while (p < end) {
        const char *plus = (const char *)memchr(p, '+', (size_t)(end - p));
        size_t rlen = plus ? (size_t)(plus - p) : (size_t)(end - p);
        size_t tlen = 0;
        const char *tok = trim_ascii_slice(p, rlen, &tlen);
        if (tlen > 0) {
            char nice[32];
            size_t cl = tlen < sizeof(nice) - 1 ? tlen : sizeof(nice) - 1;
            ascii_lower_copy(nice, tok, cl);
            if (strcmp(nice, "pageup") == 0) append_tok(buf, cap, &pos, "PageUp");
            else if (strcmp(nice, "pagedown") == 0) append_tok(buf, cap, &pos, "PageDown");
            else if (strcmp(nice, "lwin") == 0) append_tok(buf, cap, &pos, "LWin");
            else if (strcmp(nice, "rwin") == 0) append_tok(buf, cap, &pos, "RWin");
            else if (strcmp(nice, ",") == 0) append_tok(buf, cap, &pos, "Comma");
            else {
                if (nice[0] >= 'a' && nice[0] <= 'z') nice[0] = (char)(nice[0] - 32);
                append_tok(buf, cap, &pos, nice);
            }
        }
        if (!plus) break;
        p = plus + 1;
    }
}

void format_hk_display(const char *raw, char *buf, size_t cap) {
    if (cap == 0) return;
    buf[0] = 0;
    if (!raw || !*raw) { size_t p = 0; append_tok(buf, cap, &p, "None"); return; }
    size_t pos = 0;
    const char *p = raw;
    while (*p) {
        const char *comma = find_hk_sep(p);
        size_t slen = comma ? (size_t)(comma - p) : strlen(p);
        size_t tlen = 0;
        const char *seg = trim_ascii_slice(p, slen, &tlen);
        if (tlen > 0) {
            char one[64];
            format_hk_one_display(seg, tlen, one, sizeof(one));
            if (one[0]) {
                if (pos > 0 && pos + 2 < cap) { buf[pos++] = ','; buf[pos++] = ' '; }
                size_t ol = strlen(one);
                if (pos + ol >= cap) ol = cap - 1 - pos;
                if (ol > 0) { memcpy(buf + pos, one, ol); pos += ol; }
                buf[pos] = 0;
            }
        }
        if (!comma) break;
        p = comma + 1;
    }
    if (buf[0] == 0) { size_t p0 = 0; append_tok(buf, cap, &p0, "None"); }
}

static bool is_fn_vk(uint32_t vk) {
    return vk >= 0x70u && vk <= 0x87u;
}

bool parse_hotkey(const char *s, uint32_t *mods_out, uint32_t *vk_out, char *label_buf, size_t label_cap) {
    uint32_t mods = 0, vk = 0;
    bool has_vk = false, saw_win = false, solo_win = false;
    if (label_buf && label_cap > 0) label_buf[0] = 0;

    const char *p = s;
    while (*p) {
        const char *plus = strchr(p, '+');
        size_t raw_len = plus ? (size_t)(plus - p) : strlen(p);
        size_t tlen = 0;
        const char *tok = trim_ascii_slice(p, raw_len, &tlen);
        char low[32];
        if (tlen == 0 || tlen >= sizeof(low)) return false;
        ascii_lower_copy(low, tok, tlen);

        uint16_t kvk = 0;
        if (strcmp(low, "alt") == 0) mods |= HK_MOD_ALT;
        else if (strcmp(low, "ctrl") == 0 || strcmp(low, "control") == 0) mods |= HK_MOD_CTRL;
        else if (strcmp(low, "shift") == 0) mods |= HK_MOD_SHIFT;
        else if (strcmp(low, "win") == 0 || strcmp(low, "super") == 0 || strcmp(low, "meta") == 0) {
            mods |= HK_MOD_WIN;
            saw_win = true;
        } else if (strcmp(low, "lwin") == 0) {
            if (has_vk || solo_win) return false;
            mods |= HK_MOD_WIN;
            vk = 0x5B;
            has_vk = true;
            solo_win = true;
        } else if (strcmp(low, "rwin") == 0) {
            if (has_vk || solo_win) return false;
            mods |= HK_MOD_WIN;
            vk = 0x5C;
            has_vk = true;
            solo_win = true;
        } else if (parse_key_token(low, &kvk)) {
            if (has_vk) return false;
            vk = kvk;
            has_vk = true;
        } else {
            return false;
        }

        if (!plus) break;
        p = plus + 1;
    }

    if (solo_win && (mods != HK_MOD_WIN || saw_win)) return false;
    if (vk == 0 && mods != HK_MOD_WIN) return false;
    if (vk != 0 && (mods & (HK_MOD_ALT | HK_MOD_CTRL | HK_MOD_WIN)) == 0 && !is_fn_vk(vk)) return false;
    *mods_out = mods;
    *vk_out = vk;
    if (label_buf && label_cap > 0) {
        char raw[64];
        if (format_hotkey_raw(mods, vk, raw, sizeof(raw))) {
            format_hk_display(raw, label_buf, label_cap);
        }
    }
    return true;
}

bool parse_hotkey_list(const char *s, OpenHotkey *out, uint8_t *n_out, char *label_buf, size_t label_cap) {
    uint8_t count = 0;
    if (label_buf && label_cap > 0) label_buf[0] = 0;
    size_t lpos = 0;
    const char *p = s;
    while (p && *p) {
        const char *comma = find_hk_sep(p);
        size_t slen = comma ? (size_t)(comma - p) : strlen(p);
        size_t tlen = 0;
        const char *seg = trim_ascii_slice(p, slen, &tlen);
        if (tlen > 0) {
            char one[64];
            if (tlen >= sizeof(one)) return false;
            memcpy(one, seg, tlen);
            one[tlen] = 0;
            uint32_t m = 0, vk = 0;
            char olbl[64];
            if (!parse_hotkey(one, &m, &vk, olbl, sizeof(olbl))) return false;
            bool dup = false;
            for (uint8_t i = 0; i < count; i++) {
                if (out[i].mods == m && out[i].vk == vk) { dup = true; break; }
            }
            if (!dup && count < MAX_HOTKEYS) {
                out[count++] = (OpenHotkey){ m, vk };
                if (label_buf && label_cap > 0 && olbl[0]) {
                    if (lpos > 0 && lpos + 2 < label_cap) { label_buf[lpos++] = ','; label_buf[lpos++] = ' '; }
                    size_t ol = strlen(olbl);
                    if (lpos + ol >= label_cap) ol = label_cap - 1 - lpos;
                    if (ol > 0) { memcpy(label_buf + lpos, olbl, ol); lpos += ol; }
                    label_buf[lpos] = 0;
                }
            }
        }
        if (!comma) break;
        p = comma + 1;
    }
    if (count == 0) return false;
    *n_out = count;
    return true;
}

bool parse_mods(const char *s, uint8_t *mods_out) {
    size_t slen = 0;
    const char *ts = trim_ascii_slice(s, strlen(s), &slen);
    char full[64];
    if (slen >= sizeof(full)) return false;
    ascii_lower_copy(full, ts, slen);
    if (is_none_token(full)) { *mods_out = 0; return true; }

    uint8_t mods = 0;
    const char *p = full;
    while (*p) {
        const char *plus = strchr(p, '+');
        size_t rlen = plus ? (size_t)(plus - p) : strlen(p);
        size_t tlen = 0;
        const char *tok = trim_ascii_slice(p, rlen, &tlen);
        if (ascii_ieq_n(tok, tlen, "alt")) mods |= MOD_BIT_ALT;
        else if (ascii_ieq_n(tok, tlen, "ctrl") || ascii_ieq_n(tok, tlen, "control")) mods |= MOD_BIT_CTRL;
        else if (ascii_ieq_n(tok, tlen, "shift")) mods |= MOD_BIT_SHIFT;
        else return false;
        if (!plus) break;
        p = plus + 1;
    }
    if (mods == 0) return false;
    *mods_out = mods;
    return true;
}

bool parse_mods_list(const char *s, uint8_t *out, uint8_t *n_out) {
    size_t alen = 0;
    const char *ts = trim_ascii_slice(s ? s : "", s ? strlen(s) : 0, &alen);
    char low[64];
    if (alen < sizeof(low)) {
        ascii_lower_copy(low, ts, alen);
        if (is_none_token(low)) { *n_out = 0; return true; }
    }
    uint8_t count = 0;
    const char *p = s;
    while (p && *p) {
        const char *comma = strchr(p, ',');
        size_t slen = comma ? (size_t)(comma - p) : strlen(p);
        size_t tlen = 0;
        const char *seg = trim_ascii_slice(p, slen, &tlen);
        if (tlen > 0) {
            char one[64];
            if (tlen >= sizeof(one)) return false;
            memcpy(one, seg, tlen);
            one[tlen] = 0;
            uint8_t m = 0;
            if (!parse_mods(one, &m)) return false;
            if (m != 0) {
                bool dup = false;
                for (uint8_t i = 0; i < count; i++) if (out[i] == m) { dup = true; break; }
                if (!dup && count < MAX_HOTKEYS) out[count++] = m;
            }
        }
        if (!comma) break;
        p = comma + 1;
    }
    *n_out = count;
    return true;
}

bool parse_keybind(const char *s, Keybind *kb_out) {
    size_t slen = 0;
    const char *ts = trim_ascii_slice(s, strlen(s), &slen);
    char full[64];
    if (slen >= sizeof(full)) return false;
    ascii_lower_copy(full, ts, slen);
    if (is_none_token(full)) {
        kb_out->mods = 0;
        kb_out->vk = 0;
        return true;
    }

    uint8_t mods = 0;
    uint16_t vk = 0;
    bool has_vk = false;
    const char *p = full;
    while (*p) {
        const char *plus = strchr(p, '+');
        size_t rlen = plus ? (size_t)(plus - p) : strlen(p);
        size_t tlen = 0;
        const char *tok = trim_ascii_slice(p, rlen, &tlen);
        char low[32];
        if (tlen == 0 || tlen >= sizeof(low)) return false;
        ascii_lower_copy(low, tok, tlen);
        if (strcmp(low, "alt") == 0) mods |= MOD_BIT_ALT;
        else if (strcmp(low, "ctrl") == 0 || strcmp(low, "control") == 0) mods |= MOD_BIT_CTRL;
        else if (strcmp(low, "shift") == 0) mods |= MOD_BIT_SHIFT;
        else if (!has_vk && parse_key_token(low, &vk)) has_vk = true;
        else return false;
        if (!plus) break;
        p = plus + 1;
    }
    if (vk == 0) return false;
    if ((mods & (MOD_BIT_ALT | MOD_BIT_CTRL)) == 0 && !is_fn_vk(vk)) return false;
    kb_out->mods = mods;
    kb_out->vk = vk;
    return true;
}

bool parse_keybind_list(const char *s, KeybindList *kl_out) {
    memset(kl_out, 0, sizeof(*kl_out));
    size_t alen = 0;
    const char *ts = trim_ascii_slice(s ? s : "", s ? strlen(s) : 0, &alen);
    char low[64];
    if (alen < sizeof(low)) {
        ascii_lower_copy(low, ts, alen);
        if (is_none_token(low)) return true;
    }
    const char *p = s;
    while (p && *p) {
        const char *comma = find_hk_sep(p);
        size_t slen = comma ? (size_t)(comma - p) : strlen(p);
        size_t tlen = 0;
        const char *seg = trim_ascii_slice(p, slen, &tlen);
        if (tlen > 0) {
            char one[64];
            if (tlen >= sizeof(one)) return false;
            memcpy(one, seg, tlen);
            one[tlen] = 0;
            Keybind kb = {0};
            if (!parse_keybind(one, &kb)) return false;
            if (kb.vk != 0) {
                bool dup = false;
                for (uint8_t i = 0; i < kl_out->count; i++) {
                    if (kl_out->items[i].mods == kb.mods && kl_out->items[i].vk == kb.vk) { dup = true; break; }
                }
                if (!dup && kl_out->count < MAX_HOTKEYS) kl_out->items[kl_out->count++] = kb;
            }
        }
        if (!comma) break;
        p = comma + 1;
    }
    return true;
}

static const char kDefaultCmdsPacked[] =
    "Shutdown\0shut down,power off\0@shutdown.exe /s /t 0\0"
    "Restart\0reboot\0@shutdown.exe /r /t 0\0"
    "Sleep\0suspend\0lyaris:sleep\0"
    "Lock\0lock pc,lock screen\0rundll32.exe user32.dll,LockWorkStation\0"
    "Sign Out\0signout,log off,logoff,logout\0@shutdown.exe /l\0"
    "Empty Recycle Bin\0recycle bin,empty trash,clear bin\0@powershell.exe -NoProfile -Command Clear-RecycleBin -Force -ErrorAction SilentlyContinue\0"
    "Restart Explorer\0reload explorer\0@cmd.exe /c taskkill /f /im explorer.exe & start \"\" explorer.exe\0"
    "Configure\0lyaris settings,lyaris config,config,settings\0lyaris:settings\0"
    "Control Panel\0control\0control.exe\0"
    "Device Manager\0devmgmt\0devmgmt.msc\0"
    "Disk Management\0diskmgmt,partitions\0diskmgmt.msc\0"
    "Services\0services.msc\0services.msc\0"
    "Task Scheduler\0taskschd\0taskschd.msc\0"
    "Event Viewer\0eventvwr,logs\0eventvwr.msc\0"
    "Registry Editor\0regedit\0regedit.exe\0"
    "Resource Monitor\0resmon\0resmon.exe\0"
    "Power Options\0powercfg\0powercfg.cpl\0"
    "Edit Power Plan\0power plan,change plan settings\0control.exe /name Microsoft.PowerOptions /page pagePlanSettings\0"
    "Environment Variables\0edit environment variables,path variables\0rundll32.exe sysdm.cpl,EditEnvironmentVariables\0"
    "Sound (Classic)\0mmsys,playback devices\0mmsys.cpl\0"
    "Network Connections\0ncpa,adapters\0ncpa.cpl\0"
    "Programs & Features\0appwiz\0appwiz.cpl\0"
    "Mouse Properties\0main.cpl\0main.cpl\0"
    "System Properties\0sysdm\0sysdm.cpl\0"
    "Startup Folder\0\0shell:startup\0"
    "Display Settings\0monitor,resolution,refresh rate\0ms-settings:display\0"
    "Sound Settings\0audio settings,volume\0ms-settings:sound\0"
    "Network & Internet\0network settings,internet settings\0ms-settings:network\0"
    "Bluetooth & Devices\0bluetooth,devices settings\0ms-settings:bluetooth\0"
    "Installed Apps\0uninstall apps\0ms-settings:appsfeatures\0"
    "Startup Apps\0startup programs\0ms-settings:startupapps\0"
    "Default Apps\0default browser\0ms-settings:defaultapps\0"
    "Storage Settings\0disk space,storage sense\0ms-settings:storagesense\0"
    "Windows Update\0check for updates\0ms-settings:windowsupdate\0"
    "Windows Security\0windows defender,antivirus\0windowsdefender:\0"
    "Personalization\0wallpaper\0ms-settings:personalization\0"
    "Color Settings\0accent color,dark mode,transparency\0ms-settings:colors\0"
    "Taskbar Settings\0\0ms-settings:taskbar\0"
    "Privacy & Security\0privacy settings,privacy and security\0ms-settings:privacy\0"
    "System About\0about pc,system info,about your pc\0ms-settings:about\0";

static void cmd_free(CustomCmd *cmd) {
    free(cmd->title);
    for (size_t i = 0; i < cmd->n_aliases; i++) free(cmd->aliases[i]);
    free(cmd->aliases);
    free(cmd->target);
}

static void config_clear_commands(Config *c) {
    for (size_t i = 0; i < c->n_commands; i++) cmd_free(&c->commands[i]);
    c->n_commands = 0;
}

static void config_push_cmd(Config *c, const char *title, size_t tlen,
                            const char *alias_csv, size_t alen,
                            const char *target, size_t tgtlen) {
    if (c->n_commands == c->cap_commands) {
        size_t nc = c->cap_commands ? c->cap_commands * 2 : 64;
        CustomCmd *np = (CustomCmd *)realloc(c->commands, nc * sizeof(CustomCmd));
        if (!np) return;
        c->commands = np;
        c->cap_commands = nc;
    }
    CustomCmd *dst = &c->commands[c->n_commands];
    memset(dst, 0, sizeof(*dst));
    dst->title = xstrndup(title, tlen);
    dst->target = xstrndup(target, tgtlen);

    if (alias_csv && alen > 0) {
        size_t cap = 4;
        dst->aliases = (char **)malloc(cap * sizeof(char *));
        if (dst->aliases) {
            const char *p = alias_csv, *end = alias_csv + alen;
            while (p < end) {
                const char *comma = (const char *)memchr(p, ',', (size_t)(end - p));
                size_t rlen = comma ? (size_t)(comma - p) : (size_t)(end - p);
                size_t flen = 0;
                const char *tok = trim_ascii_slice(p, rlen, &flen);
                if (flen > 0) {
                    if (dst->n_aliases == cap) {
                        size_t nc = cap * 2;
                        char **na = (char **)realloc(dst->aliases, nc * sizeof(char *));
                        if (!na) break;
                        dst->aliases = na;
                        cap = nc;
                    }
                    char *s = xstrndup(tok, flen);
                    if (s) {
                        ascii_lower_copy(s, tok, flen);
                        dst->aliases[dst->n_aliases++] = s;
                    }
                }
                if (!comma) break;
                p = comma + 1;
            }
        }
    }
    c->n_commands++;
}

static bool config_insert_hidden_key(Config *c, const char *low_key) {
    size_t lo = 0, hi = c->n_hidden_keys;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int cmp = strcmp(c->hidden_keys[mid], low_key);
        if (cmp == 0) return false;
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    if (c->n_hidden_keys == c->cap_hidden_keys) {
        size_t nc = c->cap_hidden_keys ? c->cap_hidden_keys * 2 : 16;
        char **np = (char **)realloc(c->hidden_keys, nc * sizeof(char *));
        if (!np) return false;
        c->hidden_keys = np;
        c->cap_hidden_keys = nc;
    }
    if (lo < c->n_hidden_keys) {
        memmove(&c->hidden_keys[lo + 1], &c->hidden_keys[lo], (c->n_hidden_keys - lo) * sizeof(char *));
    }
    c->hidden_keys[lo] = xstrdup(low_key);
    c->n_hidden_keys++;
    return true;
}

static void config_push_hidden_pair(Config *c, const char *title, size_t tlen, const char *target, size_t tgtlen) {
    if (c->n_hidden == c->cap_hidden) {
        size_t nc = c->cap_hidden ? c->cap_hidden * 2 : 16;
        HiddenItem *np = (HiddenItem *)realloc(c->hidden, nc * sizeof(HiddenItem));
        if (!np) return;
        c->hidden = np;
        c->cap_hidden = nc;
    }
    c->hidden[c->n_hidden].title = xstrndup(title, tlen);
    c->hidden[c->n_hidden].target = xstrndup(target, tgtlen);
    c->n_hidden++;
}

static KeybindList kl_one(uint8_t mods, uint16_t vk) {
    KeybindList kl;
    memset(&kl, 0, sizeof(kl));
    kl.items[0] = (Keybind){ mods, vk };
    kl.count = 1;
    return kl;
}

void config_init_default(Config *c) {
    memset(c, 0, sizeof(*c));
    c->hotkey_raw = xstrdup("alt+space");
    c->open_hks[0] = (OpenHotkey){ HK_MOD_ALT, 0x20 };
    c->n_open_hks = 1;
    c->hotkey_label = xstrdup("Alt+Space");

    c->hk_favorite_raw = xstrdup("ctrl+f");
    c->hk_favorite = kl_one(MOD_BIT_CTRL, 'F');
    c->hk_hide_raw = xstrdup("ctrl+h");
    c->hk_hide = kl_one(MOD_BIT_CTRL, 'H');
    c->hk_explorer_raw = xstrdup("ctrl+e");
    c->hk_explorer = kl_one(MOD_BIT_CTRL, 'E');
    c->hk_web_search_raw = xstrdup("ctrl+s");
    c->hk_web_search = kl_one(MOD_BIT_CTRL, 'S');
    c->hk_admin_raw = xstrdup("ctrl+shift+enter");
    c->hk_admin = kl_one(MOD_BIT_CTRL | MOD_BIT_SHIFT, 0x0D);
    c->hk_quick_raw = xstrdup("alt");
    c->hk_quick_mods[0] = MOD_BIT_ALT;
    c->n_quick_mods = 1;
    c->hk_new_raw = xstrdup("ctrl+n");
    c->hk_new = kl_one(MOD_BIT_CTRL, 'N');
    c->hk_delete_raw = xstrdup("ctrl+x");
    c->hk_delete = kl_one(MOD_BIT_CTRL, 'X');
    c->hk_back_raw = xstrdup("ctrl+b");
    c->hk_back = kl_one(MOD_BIT_CTRL, 'B');
    c->hk_default_raw = xstrdup("ctrl+d");
    c->hk_default = kl_one(MOD_BIT_CTRL, 'D');

    c->start_at_login = false;
    c->disable_windows_start = false;
    c->show_taskbar = true;
    c->trim_memory = true;
    c->web_search_url = xstrdup(DEFAULT_WEB_SEARCH_URL);

    c->theme = THEME_AUTO;
    c->backdrop = BACKDROP_GLASS;
    c->opacity = 16;
    c->width = 28;
    c->height = 50;
    c->pos_x = 0;
    c->pos_y = -56;
    c->font = xstrdup("Bahnschrift");
    c->placeholder = xstrdup("");

    c->index_user_folders = true;
    c->max_files = 60000;

    config_reset_default_commands(c);
}

void config_free(Config *c) {
    free(c->hotkey_raw);
    free(c->hotkey_label);
    free(c->hk_favorite_raw);
    free(c->hk_hide_raw);
    free(c->hk_explorer_raw);
    free(c->hk_web_search_raw);
    free(c->hk_admin_raw);
    free(c->hk_quick_raw);
    free(c->hk_new_raw);
    free(c->hk_delete_raw);
    free(c->hk_back_raw);
    free(c->hk_default_raw);
    free(c->font);
    free(c->placeholder);
    free(c->web_search_url);
    for (size_t i = 0; i < c->n_extra_roots; i++) free(c->extra_roots[i]);
    free(c->extra_roots);
    config_clear_commands(c);
    free(c->commands);
    for (size_t i = 0; i < c->n_hidden; i++) {
        free(c->hidden[i].title);
        free(c->hidden[i].target);
    }
    free(c->hidden);
    for (size_t i = 0; i < c->n_hidden_keys; i++) free(c->hidden_keys[i]);
    free(c->hidden_keys);
    memset(c, 0, sizeof(*c));
}

bool config_is_hidden_str(const Config *c, const char *target) {
    if (c->n_hidden_keys == 0 || !target) return false;
    size_t len = strlen(target);
    char stack_buf[260];
    char *low = (len < sizeof(stack_buf)) ? stack_buf : (char *)malloc(len + 1);
    if (!low) return false;
    memcpy(low, target, len);
    low[len] = 0;
    fz_fold_inplace((uint8_t *)low, len);
    size_t lo = 0, hi = c->n_hidden_keys;
    bool found = false;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int cmp = strcmp(c->hidden_keys[mid], low);
        if (cmp == 0) { found = true; break; }
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    if (low != stack_buf) free(low);
    return found;
}

bool config_is_hidden_w(const Config *c, const uint16_t *target, size_t len) {
    if (c->n_hidden_keys == 0 || len == 0) return false;
    bool ascii = true;
    for (size_t i = 0; i < len; i++) {
        if (target[i] >= 0x80) { ascii = false; break; }
    }
    if (ascii && len < 260) {
        char buf[260];
        for (size_t i = 0; i < len; i++) {
            uint8_t ch = (uint8_t)target[i];
            buf[i] = (char)((ch >= 'A' && ch <= 'Z') ? (ch + 32) : ch);
        }
        buf[len] = 0;
        size_t lo = 0, hi = c->n_hidden_keys;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            int cmp = strcmp(c->hidden_keys[mid], buf);
            if (cmp == 0) return true;
            if (cmp < 0) lo = mid + 1;
            else hi = mid;
        }
        return false;
    }
    ByteBuf b = {0};
    wtf8_push(&b, target, len);
    bool res = b.data ? config_is_hidden_str(c, (const char *)b.data) : false;
    bb_free(&b);
    return res;
}

static bool is_false_val(const char *v) {
    return ascii_ieq(v, "false") || strcmp(v, "0") == 0 || ascii_ieq(v, "no") || ascii_ieq(v, "off");
}

static const char *strip_inline_comment(const char *v, size_t len, size_t *out_len) {
    size_t tlen = 0;
    const char *t = trim_ascii_slice(v, len, &tlen);
    if (tlen > 0 && t[0] == ';') { *out_len = 0; return t; }
    for (size_t i = 0; i + 1 < tlen; i++) {
        if ((t[i] == ' ' || t[i] == '\t') && t[i + 1] == ';') {
            size_t k = i;
            while (k > 0 && (t[k - 1] == ' ' || t[k - 1] == '\t')) k--;
            if (k > 0 && t[k - 1] == '+') continue;
            return trim_ascii_slice(t, i, out_len);
        }
    }
    *out_len = tlen;
    return t;
}

static void replace_str(char **slot, const char *s, size_t len) {
    free(*slot);
    *slot = xstrndup(s, len);
}

void config_parse(Config *c, const char *text, size_t len) {
    config_free(c);
    config_init_default(c);
    if (len >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF) {
        text += 3;
        len -= 3;
    }
    enum { SEC_SETTINGS = 0, SEC_COMMANDS = 1, SEC_HIDDEN = 2, SEC_ROOTS = 3 } sec = SEC_SETTINGS;
    bool saw_commands = false;
    bool saw_roots = false;

    const char *p = text, *end = text + len;
    while (p < end) {
        const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
        size_t llen = nl ? (size_t)(nl - p) : (size_t)(end - p);
        size_t tlen = 0;
        const char *line = trim_ascii_slice(p, llen, &tlen);
        p = nl ? nl + 1 : end;

        if (tlen == 0) continue;

        const char *eq = (const char *)memchr(line, '=', tlen);
        if ((line[0] == ';' || line[0] == '#') &&
            (sec == SEC_SETTINGS || sec == SEC_ROOTS || !eq)) continue;

        if (line[0] == '[' && line[tlen - 1] == ']' && !eq) {
            size_t nlen = 0;
            const char *name = trim_ascii_slice(line + 1, tlen - 2, &nlen);
            if (ascii_ieq_n(name, nlen, "commands")) {
                if (!saw_commands) { config_clear_commands(c); saw_commands = true; }
                sec = SEC_COMMANDS;
            } else if (ascii_ieq_n(name, nlen, "hidden")) {
                sec = SEC_HIDDEN;
            } else if (ascii_ieq_n(name, nlen, "extra_roots")) {
                if (!saw_roots) { config_clear_extra_roots(c); saw_roots = true; }
                sec = SEC_ROOTS;
            } else {
                sec = SEC_SETTINGS;
            }
            continue;
        }

        if (sec == SEC_ROOTS) {
            WBuf wb = {0};
            wtf8_decode((const uint8_t *)line, tlen, &wb);
            if (wb.len > 0) config_add_extra_root(c, wb.data, wb.len);
            wb_free(&wb);
            continue;
        }

        if (sec == SEC_HIDDEN) {
            const char *title, *target;
            size_t title_len, target_len;
            if (eq) {
                title = trim_ascii_slice(line, (size_t)(eq - line), &title_len);
                target = trim_ascii_slice(eq + 1, (size_t)(line + tlen - (eq + 1)), &target_len);
            } else {
                title = target = line;
                title_len = target_len = tlen;
            }
            if (target_len > 0) {
                char *low = xstrndup(target, target_len);
                if (low) {
                    fz_fold_inplace((uint8_t *)low, target_len);
                    if (config_insert_hidden_key(c, low)) {
                        if (title_len == 0) { title = target; title_len = target_len; }
                        config_push_hidden_pair(c, title, title_len, target, target_len);
                    }
                    free(low);
                }
            }
            continue;
        }

        if (!eq) continue;
        size_t kraw_len = (size_t)(eq - line);
        const char *vraw = eq + 1;
        size_t vraw_len = (size_t)(line + tlen - vraw);

        if (sec == SEC_COMMANDS) {
            size_t tgt_len = 0;
            const char *tgt = trim_ascii_slice(vraw, vraw_len, &tgt_len);
            if (tgt_len == 0) continue;
            const char *bar = (const char *)memchr(line, '|', kraw_len);
            size_t title_len = 0, alias_len = 0;
            const char *title = bar
                ? trim_ascii_slice(line, (size_t)(bar - line), &title_len)
                : trim_ascii_slice(line, kraw_len, &title_len);
            const char *alias = bar ? bar + 1 : NULL;
            if (bar) alias_len = (size_t)(eq - (bar + 1));
            if (title_len > 0) config_push_cmd(c, title, title_len, alias, alias_len, tgt, tgt_len);
            continue;
        }

        size_t klen = 0, vlen = 0;
        const char *ktok = trim_ascii_slice(line, kraw_len, &klen);
        char key[64];
        if (klen == 0 || klen >= sizeof(key)) continue;
        ascii_lower_copy(key, ktok, klen);
        bool keep_raw = (strcmp(key, "placeholder") == 0 || strcmp(key, "font") == 0 ||
                         strcmp(key, "extra_roots") == 0 || strcmp(key, "web_search_url") == 0);
        const char *vtok = keep_raw
            ? trim_ascii_slice(vraw, vraw_len, &vlen)
            : strip_inline_comment(vraw, vraw_len, &vlen);
        char *val = xstrndup(vtok, vlen);
        if (!val) continue;

        if (strcmp(key, "open") == 0 || strcmp(key, "hotkey") == 0) {
            config_set_hotkey(c, val);
        } else if (strcmp(key, "favorite") == 0) {
            config_set_keybind(&c->hk_favorite_raw, &c->hk_favorite, val);
        } else if (strcmp(key, "hide") == 0) {
            config_set_keybind(&c->hk_hide_raw, &c->hk_hide, val);
        } else if (strcmp(key, "open_explorer") == 0) {
            config_set_keybind(&c->hk_explorer_raw, &c->hk_explorer, val);
        } else if (strcmp(key, "web_search") == 0) {
            config_set_keybind(&c->hk_web_search_raw, &c->hk_web_search, val);
        } else if (strcmp(key, "run_as_admin") == 0) {
            config_set_keybind(&c->hk_admin_raw, &c->hk_admin, val);
        } else if (strcmp(key, "quick_launch") == 0) {
            config_set_quick_mods(c, val);
        } else if (strcmp(key, "new_item") == 0) {
            config_set_keybind(&c->hk_new_raw, &c->hk_new, val);
        } else if (strcmp(key, "delete_item") == 0) {
            config_set_keybind(&c->hk_delete_raw, &c->hk_delete, val);
        } else if (strcmp(key, "back") == 0) {
            config_set_keybind(&c->hk_back_raw, &c->hk_back, val);
        } else if (strcmp(key, "reset_default") == 0) {
            config_set_keybind(&c->hk_default_raw, &c->hk_default, val);
        } else if (strcmp(key, "backdrop") == 0) {
            if (ascii_ieq(val, "acrylic")) c->backdrop = BACKDROP_ACRYLIC;
            else if (ascii_ieq(val, "mica")) c->backdrop = BACKDROP_MICA;
            else if (ascii_ieq(val, "solid")) c->backdrop = BACKDROP_SOLID;
            else c->backdrop = BACKDROP_GLASS;
        } else if (strcmp(key, "opacity") == 0) {
            size_t nl2 = vlen;
            while (nl2 > 0 && val[nl2 - 1] == '%') nl2--;
            size_t fl = 0;
            const char *ns = trim_ascii_slice(val, nl2, &fl);
            char nb[32];
            if (fl > 0 && fl < sizeof(nb)) {
                memcpy(nb, ns, fl); nb[fl] = 0;
                int64_t n = 0;
                if (parse_i64(nb, &n)) c->opacity = (uint8_t)(n < 0 ? 0 : (n > 90 ? 90 : n));
            }
        } else if (strcmp(key, "width") == 0 || strcmp(key, "height") == 0) {
            size_t nl2 = vlen;
            while (nl2 > 0 && val[nl2 - 1] == '%') nl2--;
            size_t fl = 0;
            const char *ns = trim_ascii_slice(val, nl2, &fl);
            char nb[32];
            if (fl > 0 && fl < sizeof(nb)) {
                memcpy(nb, ns, fl); nb[fl] = 0;
                int64_t n = 0;
                if (parse_i64(nb, &n)) {
                    uint16_t clamped = (uint16_t)(n < 15 ? 15 : (n > 100 ? 100 : n));
                    if (key[0] == 'w') c->width = clamped; else c->height = clamped;
                }
            }
        } else if (strcmp(key, "pos_x") == 0 || strcmp(key, "pos_y") == 0) {
            int64_t n = 0;
            if (parse_i64(val, &n)) {
                int8_t clamped = (int8_t)(n < -100 ? -100 : (n > 100 ? 100 : n));
                if (key[4] == 'x') c->pos_x = clamped; else c->pos_y = clamped;
            }
        } else if (strcmp(key, "font") == 0 && vlen > 0) {
            replace_str(&c->font, val, vlen);
        } else if (strcmp(key, "placeholder") == 0) {
            replace_str(&c->placeholder, val, vlen);
        } else if (strcmp(key, "web_search_url") == 0) {
            if (vlen > 0) replace_str(&c->web_search_url, val, vlen);
            else replace_str(&c->web_search_url, DEFAULT_WEB_SEARCH_URL, strlen(DEFAULT_WEB_SEARCH_URL));
        } else if (strcmp(key, "extra_roots") == 0) {
            for (size_t i = 0; i < c->n_extra_roots; i++) free(c->extra_roots[i]);
            free(c->extra_roots);
            c->extra_roots = NULL;
            c->n_extra_roots = 0;
            size_t cap = 4;
            c->extra_roots = (wchar_t **)malloc(cap * sizeof(wchar_t *));
            if (c->extra_roots) {
                const char *rp = val;
                while (*rp) {
                    const char *sep = rp;
                    while (*sep && *sep != ',') sep++;
                    size_t rl = 0;
                    const char *rt = trim_ascii_slice(rp, (size_t)(sep - rp), &rl);
                    if (rl > 0) {
                        WBuf wb = {0};
                        utf8_to_wbuf(rt, rl, &wb);
                        if (wb.len > 0) {
                            if (c->n_extra_roots == cap) {
                                size_t nc = cap * 2;
                                wchar_t **nr = (wchar_t **)realloc(c->extra_roots, nc * sizeof(wchar_t *));
                                if (!nr) { wb_free(&wb); break; }
                                c->extra_roots = nr;
                                cap = nc;
                            }
                            wchar_t *dup = xwcsdup_n(wb.data, wb.len);
                            if (dup) c->extra_roots[c->n_extra_roots++] = dup;
                        }
                        wb_free(&wb);
                    }
                    if (!*sep) break;
                    rp = sep + 1;
                }
            }
        } else if (strcmp(key, "index_user_folders") == 0) {
            c->index_user_folders = !is_false_val(val);
        } else if (strcmp(key, "max_files") == 0) {
            uint64_t n = 0;
            if (parse_u64(val, &n)) {
                if (n < 1000) n = 1000;
                if (n > 2000000) n = 2000000;
                c->max_files = (size_t)n;
            }
        } else if (strcmp(key, "theme") == 0) {
            if (ascii_ieq(val, "dark")) c->theme = THEME_DARK;
            else if (ascii_ieq(val, "light")) c->theme = THEME_LIGHT;
            else c->theme = THEME_AUTO;
        } else if (strcmp(key, "start_at_login") == 0) {
            c->start_at_login = !is_false_val(val);
        } else if (strcmp(key, "disable_windows_start") == 0 || strcmp(key, "hide_start_button") == 0) {
            c->disable_windows_start = !is_false_val(val);
        } else if (strcmp(key, "show_taskbar") == 0) {
            c->show_taskbar = !is_false_val(val);
        } else if (strcmp(key, "trim_memory") == 0) {
            c->trim_memory = !is_false_val(val);
        }
        free(val);
    }
}

bool config_path(WBuf *out) {
    return local_dir(out) && wb_push_wstr(out, L"\\config.ini");
}

static bool legacy_ini_path(WBuf *dir_out, WBuf *ini_out) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (n == 0 || n >= sizeof(buf) / sizeof(buf[0])) return false;
    while (n > 0 && buf[n - 1] == L'\\') n--;
    if (!wb_push_slice(dir_out, (const uint16_t *)buf, n) || !wb_push_wstr(dir_out, L"\\Lyaris")) return false;
    return wb_push_slice(ini_out, dir_out->data, dir_out->len) && wb_push_wstr(ini_out, L"\\config.ini");
}

void config_load(Config *c) {
    WBuf path = {0};
    if (!config_path(&path)) { config_init_default(c); return; }
    ByteBuf data = {0};
    if (read_file_all((const wchar_t *)path.data, &data)) {
        config_parse(c, (const char *)data.data, data.len);
    } else {
        WBuf ads = {0}, ldir = {0}, lini = {0};
        if (current_exe_path(&ads) && wb_push_wstr(&ads, L":config") &&
            read_file_all((const wchar_t *)ads.data, &data)) {
            config_parse(c, (const char *)data.data, data.len);
            if (config_save(c)) DeleteFileW((const wchar_t *)ads.data);
        } else if (legacy_ini_path(&ldir, &lini) && read_file_all((const wchar_t *)lini.data, &data)) {
            config_parse(c, (const char *)data.data, data.len);
            if (config_save(c)) {
                DeleteFileW((const wchar_t *)lini.data);
                RemoveDirectoryW((const wchar_t *)ldir.data);
            }
        } else {
            config_init_default(c);
            config_save(c);
        }
        wb_free(&ads);
        wb_free(&ldir);
        wb_free(&lini);
    }
    bb_free(&data);
    wb_free(&path);
}

static void push_kv(ByteBuf *out, const char *key, const char *val) {
    bb_push_str(out, key);
    bb_push_byte(out, '=');
    if (val && val[0]) bb_push_str(out, val);
    bb_push_byte(out, '\n');
}

static const char *theme_str(ThemeMode t) {
    return t == THEME_DARK ? "dark" : (t == THEME_LIGHT ? "light" : "auto");
}
static const char *backdrop_str(BackdropMode b) {
    switch (b) {
        case BACKDROP_ACRYLIC: return "acrylic";
        case BACKDROP_MICA: return "mica";
        case BACKDROP_SOLID: return "solid";
        default: return "glass";
    }
}

bool config_save(const Config *c) {
    ByteBuf body = {0};
    bb_push_str(&body, "[general]\n");
    push_kv(&body, "start_at_login", c->start_at_login ? "true" : "false");
    push_kv(&body, "trim_memory", c->trim_memory ? "true" : "false");
    push_kv(&body, "disable_windows_start", c->disable_windows_start ? "true" : "false");
    push_kv(&body, "web_search_url", (c->web_search_url && c->web_search_url[0]) ? c->web_search_url : DEFAULT_WEB_SEARCH_URL);

    bb_push_str(&body, "[hotkeys]\n");
    push_kv(&body, "open", c->hotkey_raw);
    push_kv(&body, "favorite", c->hk_favorite_raw);
    push_kv(&body, "hide", c->hk_hide_raw);
    push_kv(&body, "open_explorer", c->hk_explorer_raw);
    push_kv(&body, "web_search", c->hk_web_search_raw);
    push_kv(&body, "run_as_admin", c->hk_admin_raw);
    push_kv(&body, "quick_launch", c->hk_quick_raw);
    push_kv(&body, "new_item", c->hk_new_raw);
    push_kv(&body, "delete_item", c->hk_delete_raw);
    push_kv(&body, "back", c->hk_back_raw);
    push_kv(&body, "reset_default", c->hk_default_raw);

    bb_push_str(&body, "[appearance]\n");
    char num[32];
    push_kv(&body, "show_taskbar", c->show_taskbar ? "true" : "false");
    push_kv(&body, "theme", theme_str(c->theme));
    push_kv(&body, "backdrop", backdrop_str(c->backdrop));
    fmt_u64(num, c->opacity);   push_kv(&body, "opacity", num);
    fmt_u64(num, c->width);     push_kv(&body, "width", num);
    fmt_u64(num, c->height);    push_kv(&body, "height", num);
    fmt_i64(num, c->pos_x);     push_kv(&body, "pos_x", num);
    fmt_i64(num, c->pos_y);     push_kv(&body, "pos_y", num);
    push_kv(&body, "font", c->font);
    push_kv(&body, "placeholder", c->placeholder);

    bb_push_str(&body, "[indexing]\n");
    push_kv(&body, "index_user_folders", c->index_user_folders ? "true" : "false");
    fmt_u64(num, c->max_files); push_kv(&body, "max_files", num);

    bb_push_str(&body, "[extra_roots]\n");
    for (size_t i = 0; i < c->n_extra_roots; i++) {
        wtf8_push(&body, (const uint16_t *)c->extra_roots[i], wcslen(c->extra_roots[i]));
        bb_push_byte(&body, '\n');
    }

    bb_push_str(&body, "[commands]\n");
    for (size_t i = 0; i < c->n_commands; i++) {
        config_format_command_line(&c->commands[i], &body);
        bb_push_byte(&body, '\n');
    }

    bb_push_str(&body, "[hidden]\n");
    for (size_t i = 0; i < c->n_hidden; i++) {
        bb_push_str(&body, c->hidden[i].title);
        bb_push_str(&body, " = ");
        bb_push_str(&body, c->hidden[i].target);
        bb_push_byte(&body, '\n');
    }

    WBuf path = {0};
    bool ok = config_path(&path) && write_file_atomic((const wchar_t *)path.data, body.data, body.len);
    wb_free(&path);
    bb_free(&body);
    return ok;
}

bool config_add_hidden(Config *c, const uint16_t *title_w, size_t tlen, const uint16_t *target_w, size_t tgtlen) {
    ByteBuf tb = {0}, gb = {0};
    wtf8_push(&tb, title_w, tlen);
    wtf8_push(&gb, target_w, tgtlen);
    size_t clen = 0;
    const char *ctgt = trim_ascii_slice(gb.data ? (const char *)gb.data : "", gb.len, &clen);
    if (clen == 0) { bb_free(&tb); bb_free(&gb); return false; }

    char *low = xstrndup(ctgt, clen);
    if (!low) { bb_free(&tb); bb_free(&gb); return false; }
    fz_fold_inplace((uint8_t *)low, clen);
    if (!config_insert_hidden_key(c, low)) {
        free(low); bb_free(&tb); bb_free(&gb); return false;
    }
    free(low);

    size_t l_len = 0;
    const char *raw_lbl = trim_ascii_slice(tb.data ? (const char *)tb.data : "", tb.len, &l_len);
    ByteBuf clean_lbl = {0};
    for (size_t i = 0; i < l_len; i++) {
        char ch = raw_lbl[i];
        if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
        else if (ch == '=') ch = '-';
        bb_push_byte(&clean_lbl, (uint8_t)ch);
    }
    if (clean_lbl.len == 0) bb_push_bytes(&clean_lbl, ctgt, clen);
    config_push_hidden_pair(c, (const char *)clean_lbl.data, clean_lbl.len, ctgt, clen);
    config_save(c);

    bb_free(&clean_lbl);
    bb_free(&tb);
    bb_free(&gb);
    return true;
}

static void rebuild_hotkey_strings(Config *c) {
    ByteBuf raw = {0};
    char one[64];
    for (uint8_t i = 0; i < c->n_open_hks; i++) {
        if (format_hotkey_raw(c->open_hks[i].mods, c->open_hks[i].vk, one, sizeof(one))) {
            if (raw.len > 0) bb_push_str(&raw, ", ");
            bb_push_str(&raw, one);
        }
    }
    const char *rs = raw.data ? (const char *)raw.data : "";
    replace_str(&c->hotkey_raw, rs, raw.len);
    char lbl[128];
    format_hk_display(rs, lbl, sizeof(lbl));
    replace_str(&c->hotkey_label, lbl, strlen(lbl));
    bb_free(&raw);
}

static void rebuild_keybind_string(char **raw_slot, const KeybindList *kl) {
    if (kl->count == 0) { replace_str(raw_slot, "none", 4); return; }
    ByteBuf raw = {0};
    char one[64];
    for (uint8_t i = 0; i < kl->count; i++) {
        if (format_keybind_raw(kl->items[i].mods, kl->items[i].vk, one, sizeof(one))) {
            if (raw.len > 0) bb_push_str(&raw, ", ");
            bb_push_str(&raw, one);
        }
    }
    replace_str(raw_slot, raw.data ? (const char *)raw.data : "none", raw.len ? raw.len : 4);
    bb_free(&raw);
}

static void rebuild_quick_string(Config *c) {
    if (c->n_quick_mods == 0) { replace_str(&c->hk_quick_raw, "none", 4); return; }
    ByteBuf raw = {0};
    char one[32];
    for (uint8_t i = 0; i < c->n_quick_mods; i++) {
        format_mods_raw(c->hk_quick_mods[i], one, sizeof(one));
        if (raw.len > 0) bb_push_str(&raw, ", ");
        bb_push_str(&raw, one);
    }
    replace_str(&c->hk_quick_raw, raw.data ? (const char *)raw.data : "none", raw.len ? raw.len : 4);
    bb_free(&raw);
}

bool config_set_hotkey(Config *c, const char *raw) {
    OpenHotkey hks[MAX_HOTKEYS];
    uint8_t n = 0;
    char lbl[128];
    if (!parse_hotkey_list(raw, hks, &n, lbl, sizeof(lbl))) return false;
    memcpy(c->open_hks, hks, n * sizeof(OpenHotkey));
    c->n_open_hks = n;
    rebuild_hotkey_strings(c);
    return true;
}

bool config_add_hotkey(Config *c, const char *single_raw) {
    uint32_t m = 0, vk = 0;
    if (!parse_hotkey(single_raw, &m, &vk, NULL, 0)) return false;
    for (uint8_t i = 0; i < c->n_open_hks; i++) {
        if (c->open_hks[i].mods == m && c->open_hks[i].vk == vk) return true;
    }
    if (c->n_open_hks >= MAX_HOTKEYS) return false;
    c->open_hks[c->n_open_hks++] = (OpenHotkey){ m, vk };
    rebuild_hotkey_strings(c);
    return true;
}

bool config_pop_hotkey(Config *c) {
    if (c->n_open_hks <= 1) return false;
    c->n_open_hks--;
    rebuild_hotkey_strings(c);
    return true;
}

bool config_set_keybind(char **raw_slot, KeybindList *kl_slot, const char *raw) {
    KeybindList kl = {0};
    if (!parse_keybind_list(raw, &kl)) return false;
    *kl_slot = kl;
    rebuild_keybind_string(raw_slot, kl_slot);
    return true;
}

bool config_add_keybind(char **raw_slot, KeybindList *kl_slot, const char *single_raw) {
    Keybind kb = {0};
    if (!parse_keybind(single_raw, &kb) || kb.vk == 0) return false;
    for (uint8_t i = 0; i < kl_slot->count; i++) {
        if (kl_slot->items[i].mods == kb.mods && kl_slot->items[i].vk == kb.vk) return true;
    }
    if (kl_slot->count >= MAX_HOTKEYS) return false;
    kl_slot->items[kl_slot->count++] = kb;
    rebuild_keybind_string(raw_slot, kl_slot);
    return true;
}

bool config_pop_keybind(char **raw_slot, KeybindList *kl_slot) {
    if (kl_slot->count == 0) return false;
    kl_slot->count--;
    rebuild_keybind_string(raw_slot, kl_slot);
    return true;
}

bool config_set_quick_mods(Config *c, const char *raw) {
    uint8_t arr[MAX_HOTKEYS];
    uint8_t n = 0;
    if (!parse_mods_list(raw, arr, &n)) return false;
    memcpy(c->hk_quick_mods, arr, n);
    c->n_quick_mods = n;
    rebuild_quick_string(c);
    return true;
}

bool config_add_quick_mods(Config *c, const char *single_raw) {
    uint8_t m = 0;
    if (!parse_mods(single_raw, &m) || m == 0) return false;
    for (uint8_t i = 0; i < c->n_quick_mods; i++) {
        if (c->hk_quick_mods[i] == m) return true;
    }
    if (c->n_quick_mods >= MAX_HOTKEYS) return false;
    c->hk_quick_mods[c->n_quick_mods++] = m;
    rebuild_quick_string(c);
    return true;
}

bool config_pop_quick_mods(Config *c) {
    if (c->n_quick_mods == 0) return false;
    c->n_quick_mods--;
    rebuild_quick_string(c);
    return true;
}

bool quick_mods_matches(const Config *c, uint8_t mods) {
    if (mods == 0) return false;
    for (uint8_t i = 0; i < c->n_quick_mods; i++) {
        if (c->hk_quick_mods[i] == mods) return true;
    }
    return false;
}

void config_set_str(char **slot, const char *val) {
    replace_str(slot, val ? val : "", val ? strlen(val) : 0);
}

static void derive_title_from_target(const char *tgt, size_t len, bool is_path, ByteBuf *out) {
    size_t sl = 0;
    const char *s = trim_ascii_slice(tgt, len, &sl);
    if (!is_path) {
        if (sl > 0 && s[0] == '@') { s++; sl--; s = trim_ascii_slice(s, sl, &sl); }
        if (sl > 0 && s[0] == '>') { s++; sl--; s = trim_ascii_slice(s, sl, &sl); }
    }
    if (sl >= 8 && ascii_ieq_n(s, 8, "https://")) { s += 8; sl -= 8; }
    else if (sl >= 7 && ascii_ieq_n(s, 7, "http://")) { s += 7; sl -= 7; }

    const char *tok = s;
    size_t tl = sl;
    if (sl > 0 && s[0] == '"') {
        const char *q = (const char *)memchr(s + 1, '"', sl - 1);
        tok = s + 1;
        tl = q ? (size_t)(q - (s + 1)) : sl - 1;
    } else if (!is_path) {
        for (size_t i = 0; i < sl; i++) {
            if (s[i] == ' ' || s[i] == '\t') { tl = i; break; }
        }
    }

    while (tl > 0 && (tok[tl - 1] == '\\' || tok[tl - 1] == '/')) tl--;
    for (size_t i = tl; i > 0; i--) {
        if (tok[i - 1] == '\\' || tok[i - 1] == '/') {
            tok += i;
            tl -= i;
            break;
        }
    }
    if (tl > 4 && (ascii_ieq_n(tok + tl - 4, 4, ".exe") || ascii_ieq_n(tok + tl - 4, 4, ".lnk"))) {
        tl -= 4;
    }
    if (tl == 0) { tok = s; tl = sl; }
    if (tl > 48) tl = 48;
    for (size_t i = 0; i < tl; i++) {
        char ch = tok[i];
        if (ch == '=') ch = '-';
        bb_push_byte(out, (uint8_t)ch);
    }
}

void config_format_command_line(const CustomCmd *cmd, ByteBuf *out) {
    bb_push_str(out, cmd->title);
    if (cmd->n_aliases > 0) {
        bb_push_str(out, " | ");
        for (size_t j = 0; j < cmd->n_aliases; j++) {
            if (j > 0) bb_push_str(out, ", ");
            bb_push_str(out, cmd->aliases[j]);
        }
    }
    bb_push_str(out, " = ");
    bb_push_str(out, cmd->target);
}

void config_reset_default_commands(Config *c) {
    config_clear_commands(c);
    const char *p = kDefaultCmdsPacked;
    while (*p) {
        size_t tl = strlen(p);
        const char *title = p; p += tl + 1;
        size_t al = strlen(p);
        const char *aliases = p; p += al + 1;
        size_t gl = strlen(p);
        const char *target = p; p += gl + 1;
        config_push_cmd(c, title, tl, al ? aliases : NULL, al, target, gl);
    }
}

static bool parse_cmd_line_fields(const char *line, ByteBuf *title_out, ByteBuf *alias_out, ByteBuf *tgt_out) {
    if (!line) return false;
    size_t len = 0;
    const char *s = trim_ascii_slice(line, strlen(line), &len);
    if (len == 0) return false;

    const char *eq = (const char *)memchr(s, '=', len);

    if (eq) {
        size_t ll = 0;
        const char *lhs = trim_ascii_slice(s, (size_t)(eq - s), &ll);
        bool is_url = false;
        for (size_t i = 0; i + 2 < ll; i++) {
            if (lhs[i] == ':' && lhs[i + 1] == '/' && lhs[i + 2] == '/') { is_url = true; break; }
        }
        bool is_path = (ll >= 2 && lhs[1] == ':') ||
                       (ll >= 2 && lhs[0] == '\\' && lhs[1] == '\\') ||
                       (ll >= 1 && (lhs[0] == '"' || lhs[0] == '@' || lhs[0] == '>' || lhs[0] == '-'));
        bool is_proto = (ll >= 6 && ascii_ieq_n(lhs, 6, "shell:")) ||
                        (ll >= 12 && ascii_ieq_n(lhs, 12, "ms-settings:")) ||
                        (ll >= 17 && ascii_ieq_n(lhs, 17, "ms-windows-store:")) ||
                        (ll >= 16 && ascii_ieq_n(lhs, 16, "windowsdefender:"));
        if (ll == 0 || is_url || is_path || is_proto) {
            eq = NULL;
        }
    }

    if (eq) {
        size_t rl = 0;
        const char *rhs = trim_ascii_slice(eq + 1, len - (size_t)(eq - s) - 1, &rl);
        if (rl == 0) return false;
        size_t ll = (size_t)(eq - s);
        const char *bar = (const char *)memchr(s, '|', ll);
        size_t tl = 0, al = 0;
        const char *title = trim_ascii_slice(s, bar ? (size_t)(bar - s) : ll, &tl);
        const char *aliases = bar ? trim_ascii_slice(bar + 1, ll - (size_t)(bar - s) - 1, &al) : NULL;
        if (tl == 0) return false;
        bb_push_bytes(title_out, title, tl);
        if (aliases && al > 0) bb_push_bytes(alias_out, aliases, al);
        bb_push_bytes(tgt_out, rhs, rl);
    } else {
        derive_title_from_target(s, len, false, title_out);
        if (title_out->len == 0) return false;
        bb_push_bytes(tgt_out, s, len);
    }
    return true;
}

bool config_add_command_line(Config *c, const char *line) {
    ByteBuf title = {0}, aliases = {0}, tgt = {0};
    bool ok = parse_cmd_line_fields(line, &title, &aliases, &tgt);
    if (ok) {
        config_push_cmd(c, (const char *)title.data, title.len,
                        aliases.len ? (const char *)aliases.data : NULL, aliases.len,
                        (const char *)tgt.data, tgt.len);
    }
    bb_free(&title); bb_free(&aliases); bb_free(&tgt);
    return ok;
}

bool config_update_command_line(Config *c, size_t idx, const char *line) {
    if (idx >= c->n_commands) return false;
    ByteBuf title = {0}, aliases = {0}, tgt = {0};
    bool ok = parse_cmd_line_fields(line, &title, &aliases, &tgt);
    if (ok) {
        size_t old_n = c->n_commands;
        config_push_cmd(c, (const char *)title.data, title.len,
                        aliases.len ? (const char *)aliases.data : NULL, aliases.len,
                        (const char *)tgt.data, tgt.len);
        if (c->n_commands == old_n + 1) {
            cmd_free(&c->commands[idx]);
            c->commands[idx] = c->commands[old_n];
            c->n_commands = old_n;
        } else {
            ok = false;
        }
    }
    bb_free(&title); bb_free(&aliases); bb_free(&tgt);
    return ok;
}

bool config_remove_command(Config *c, size_t idx) {
    if (idx >= c->n_commands) return false;
    cmd_free(&c->commands[idx]);
    if (idx + 1 < c->n_commands) {
        memmove(&c->commands[idx], &c->commands[idx + 1], (c->n_commands - idx - 1) * sizeof(CustomCmd));
    }
    c->n_commands--;
    return true;
}

static void config_rebuild_hidden_keys(Config *c) {
    for (size_t i = 0; i < c->n_hidden_keys; i++) free(c->hidden_keys[i]);
    c->n_hidden_keys = 0;
    for (size_t i = 0; i < c->n_hidden; i++) {
        size_t tl = strlen(c->hidden[i].target);
        char *low = xstrndup(c->hidden[i].target, tl);
        if (low) {
            fz_fold_inplace((uint8_t *)low, tl);
            config_insert_hidden_key(c, low);
            free(low);
        }
    }
}

static bool parse_hidden_line_fields(const char *line, ByteBuf *title_out, ByteBuf *tgt_out) {
    if (!line) return false;
    size_t len = 0;
    const char *s = trim_ascii_slice(line, strlen(line), &len);
    if (len == 0) return false;

    const char *eq = (const char *)memchr(s, '=', len);
    if (eq) {
        size_t ll = 0;
        const char *lhs = trim_ascii_slice(s, (size_t)(eq - s), &ll);
        if (ll == 0 || memchr(lhs, '/', ll) || memchr(lhs, '\\', ll) || memchr(lhs, '?', ll)) {
            eq = NULL;
        }
    }

    const char *tgt = s;
    size_t tgtlen = len;
    if (eq) {
        size_t tl = 0;
        const char *t = trim_ascii_slice(s, (size_t)(eq - s), &tl);
        tgt = trim_ascii_slice(eq + 1, len - (size_t)(eq - s) - 1, &tgtlen);
        if (tl == 0 || tgtlen == 0) return false;
        bb_push_bytes(title_out, t, tl);
    } else {
        if (tgtlen >= 2 && tgt[0] == '"' && tgt[tgtlen - 1] == '"') { tgt++; tgtlen -= 2; }
        if (tgtlen == 0) return false;
        derive_title_from_target(tgt, tgtlen, true, title_out);
    }
    bb_push_bytes(tgt_out, tgt, tgtlen);
    return title_out->len > 0 && tgt_out->len > 0;
}

bool config_add_hidden_line(Config *c, const char *line) {
    ByteBuf title = {0}, tgt = {0};
    if (!parse_hidden_line_fields(line, &title, &tgt)) { bb_free(&title); bb_free(&tgt); return false; }
    char *low = xstrndup((const char *)tgt.data, tgt.len);
    if (!low) { bb_free(&title); bb_free(&tgt); return false; }
    fz_fold_inplace((uint8_t *)low, tgt.len);
    bool inserted = config_insert_hidden_key(c, low);
    free(low);
    if (!inserted) { bb_free(&title); bb_free(&tgt); return false; }
    config_push_hidden_pair(c, (const char *)title.data, title.len, (const char *)tgt.data, tgt.len);
    bb_free(&title); bb_free(&tgt);
    return true;
}

bool config_update_hidden_line(Config *c, size_t idx, const char *line) {
    if (idx >= c->n_hidden) return false;
    ByteBuf title = {0}, tgt = {0};
    if (!parse_hidden_line_fields(line, &title, &tgt)) { bb_free(&title); bb_free(&tgt); return false; }
    char *low = xstrndup((const char *)tgt.data, tgt.len);
    if (!low) { bb_free(&title); bb_free(&tgt); return false; }
    fz_fold_inplace((uint8_t *)low, tgt.len);
    bool dup = false;
    for (size_t i = 0; i < c->n_hidden; i++) {
        if (i == idx) continue;
        size_t elen = strlen(c->hidden[i].target);
        char *elow = xstrndup(c->hidden[i].target, elen);
        if (elow) {
            fz_fold_inplace((uint8_t *)elow, elen);
            if (strcmp(elow, low) == 0) dup = true;
            free(elow);
        }
        if (dup) break;
    }
    free(low);
    if (dup) { bb_free(&title); bb_free(&tgt); return false; }
    free(c->hidden[idx].title);
    free(c->hidden[idx].target);
    c->hidden[idx].title = xstrndup((const char *)title.data, title.len);
    c->hidden[idx].target = xstrndup((const char *)tgt.data, tgt.len);
    bb_free(&title); bb_free(&tgt);
    config_rebuild_hidden_keys(c);
    return true;
}

bool config_remove_hidden(Config *c, size_t idx) {
    if (idx >= c->n_hidden) return false;
    free(c->hidden[idx].title);
    free(c->hidden[idx].target);
    if (idx + 1 < c->n_hidden) {
        memmove(&c->hidden[idx], &c->hidden[idx + 1], (c->n_hidden - idx - 1) * sizeof(HiddenItem));
    }
    c->n_hidden--;
    config_rebuild_hidden_keys(c);
    return true;
}

void config_clear_hidden(Config *c) {
    for (size_t i = 0; i < c->n_hidden; i++) {
        free(c->hidden[i].title);
        free(c->hidden[i].target);
    }
    c->n_hidden = 0;
    config_rebuild_hidden_keys(c);
}

static wchar_t *clean_extra_root_w(const uint16_t *path_w, size_t len) {
    size_t a = 0, b = len;
    while (a < b && (path_w[a] == L' ' || path_w[a] == L'\t')) a++;
    while (b > a && (path_w[b - 1] == L' ' || path_w[b - 1] == L'\t')) b--;
    if (b - a >= 2 && path_w[a] == L'"' && path_w[b - 1] == L'"') { a++; b--; }
    if (b <= a) return NULL;
    size_t n = b - a;
    wchar_t *out = xwcsdup_n(path_w + a, n);
    if (!out) return NULL;
    for (size_t i = 0; i < n; i++) {
        if (out[i] == L'/') out[i] = L'\\';
    }
    bool is_drive = n >= 2 &&
        ((out[0] >= L'A' && out[0] <= L'Z') || (out[0] >= L'a' && out[0] <= L'z')) &&
        out[1] == L':';
    size_t min_len = is_drive ? 3 : 1;
    while (n > min_len && out[n - 1] == L'\\') n--;
    if (is_drive && n == 3 && out[2] != L'\\') {
        while (n > 2 && out[n - 1] == L'\\') n--;
    }
    out[n] = 0;
    if (n == 0) { free(out); return NULL; }
    return out;
}

bool config_add_extra_root(Config *c, const uint16_t *path_w, size_t len) {
    wchar_t *dup = clean_extra_root_w(path_w, len);
    if (!dup) return false;
    for (size_t i = 0; i < c->n_extra_roots; i++) {
        if (_wcsicmp(c->extra_roots[i], dup) == 0) { free(dup); return false; }
    }
    wchar_t **nr = (wchar_t **)realloc(c->extra_roots, (c->n_extra_roots + 1) * sizeof(wchar_t *));
    if (!nr) { free(dup); return false; }
    c->extra_roots = nr;
    c->extra_roots[c->n_extra_roots++] = dup;
    return true;
}

bool config_update_extra_root(Config *c, size_t idx, const uint16_t *path_w, size_t len) {
    if (idx >= c->n_extra_roots) return false;
    wchar_t *dup = clean_extra_root_w(path_w, len);
    if (!dup) return false;
    for (size_t i = 0; i < c->n_extra_roots; i++) {
        if (i != idx && _wcsicmp(c->extra_roots[i], dup) == 0) { free(dup); return false; }
    }
    free(c->extra_roots[idx]);
    c->extra_roots[idx] = dup;
    return true;
}

bool config_remove_extra_root(Config *c, size_t idx) {
    if (idx >= c->n_extra_roots) return false;
    free(c->extra_roots[idx]);
    if (idx + 1 < c->n_extra_roots) {
        memmove(&c->extra_roots[idx], &c->extra_roots[idx + 1], (c->n_extra_roots - idx - 1) * sizeof(wchar_t *));
    }
    c->n_extra_roots--;
    return true;
}

void config_clear_extra_roots(Config *c) {
    for (size_t i = 0; i < c->n_extra_roots; i++) free(c->extra_roots[i]);
    c->n_extra_roots = 0;
}

typedef struct {
    bool enabled;
    wchar_t *exe;
    HWND notify_hwnd;
} SyncTaskArgs;

static void xml_escape_w(WBuf *out, const wchar_t *s) {
    for (; *s; s++) {
        switch (*s) {
            case L'&': wb_push_wstr(out, L"&amp;"); break;
            case L'<': wb_push_wstr(out, L"&lt;"); break;
            case L'>': wb_push_wstr(out, L"&gt;"); break;
            case L'"': wb_push_wstr(out, L"&quot;"); break;
            case L'\'': wb_push_wstr(out, L"&apos;"); break;
            default: wb_push_char(out, (uint16_t)*s); break;
        }
    }
}

static bool wcs_contains_ci(const uint16_t *hay, size_t hlen, const uint16_t *ndl, size_t nlen) {
    if (nlen == 0 || nlen > hlen) return false;
    for (size_t i = 0; i + nlen <= hlen; i++) {
        if (_wcsnicmp((const wchar_t *)(hay + i), (const wchar_t *)ndl, nlen) == 0) return true;
    }
    return false;
}

static void decode_mb_to_wbuf(UINT cp, const uint8_t *data, size_t len, WBuf *out) {
    out->len = 0;
    if (len == 0) return;
    int need = MultiByteToWideChar(cp, 0, (const char *)data, (int)len, NULL, 0);
    if (need <= 0) return;
    if (!wb_reserve(out, (size_t)need + 1)) return;
    int got = MultiByteToWideChar(cp, 0, (const char *)data, (int)len, (LPWSTR)out->data, need);
    if (got > 0) {
        out->len = (size_t)got;
        out->data[out->len] = 0;
    }
}

static bool task_xml_matches(const WBuf *qxml, const WBuf *want1, const WBuf *want2) {
    static const uint16_t kLvl[] = L"<runlevel>highestavailable</runlevel>";
    bool cmd_ok = wcs_contains_ci(qxml->data, qxml->len, want1->data, want1->len) ||
                  wcs_contains_ci(qxml->data, qxml->len, want2->data, want2->len);
    bool lvl_ok = wcs_contains_ci(qxml->data, qxml->len, kLvl, (sizeof(kLvl) / sizeof(kLvl[0])) - 1);
    return cmd_ok && lvl_ok;
}

static bool create_startup_task_xml(const wchar_t *exe) {
    WBuf exe_esc = {0};
    xml_escape_w(&exe_esc, exe);

    wchar_t dom[128] = {0}, usr[128] = {0};
    DWORD dn = GetEnvironmentVariableW(L"USERDOMAIN", dom, 128);
    DWORD un = GetEnvironmentVariableW(L"USERNAME", usr, 128);
    if (un == 0 || un >= 128) { wb_free(&exe_esc); return false; }
    WBuf full_user = {0};
    if (dn > 0 && dn < 128) { wb_push_slice(&full_user, (const uint16_t *)dom, dn); wb_push_char(&full_user, L'\\'); }
    wb_push_slice(&full_user, (const uint16_t *)usr, un);
    WBuf user_esc = {0};
    xml_escape_w(&user_esc, (const wchar_t *)full_user.data);
    wb_free(&full_user);

    WBuf xml = {0};
    wb_push_char(&xml, 0xFEFFu);
    wb_push_wstr(&xml,
        L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n  "
        L"<RegistrationInfo><Description>Starts Lyaris launcher on sign-in.</Description></RegistrationInfo>\r\n  "
        L"<Triggers><LogonTrigger><Enabled>true</Enabled><UserId>");
    wb_push_slice(&xml, user_esc.data, user_esc.len);
    wb_push_wstr(&xml,
        L"</UserId></LogonTrigger></Triggers>\r\n  "
        L"<Principals><Principal id=\"Author\"><LogonType>InteractiveToken</LogonType>"
        L"<RunLevel>HighestAvailable</RunLevel></Principal></Principals>\r\n  "
        L"<Settings>\r\n    "
        L"<MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\r\n    "
        L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\r\n    "
        L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\r\n    "
        L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\r\n    "
        L"<Priority>4</Priority>\r\n  "
        L"</Settings>\r\n  "
        L"<Actions Context=\"Author\"><Exec><Command>&quot;");
    wb_push_slice(&xml, exe_esc.data, exe_esc.len);
    wb_push_wstr(&xml, L"&quot;</Command><Arguments>--background</Arguments></Exec></Actions>\r\n</Task>\r\n");

    bool ok = false;
    WBuf tmp = {0};
    if (local_dir(&tmp) && wb_push_wstr(&tmp, L"\\lyaris_task.xml")) {
        if (write_file_atomic((const wchar_t *)tmp.data, xml.data, xml.len * sizeof(uint16_t))) {
            const wchar_t *cargs[] = { L"/Create", L"/F", L"/TN", L"Lyaris", L"/XML", (const wchar_t *)tmp.data };
            ok = run_sys_quiet(L"schtasks.exe", cargs, 6);
            DeleteFileW((const wchar_t *)tmp.data);
        }
    }
    wb_free(&tmp);
    wb_free(&xml);
    wb_free(&user_esc);
    wb_free(&exe_esc);
    return ok;
}

int helper_startup(int argc, wchar_t **argv) {
    bool enable = !(argc > 1 && _wcsicmp(argv[1], L"off") == 0);
    if (!enable) {
        const wchar_t *dargs[] = { L"/Delete", L"/F", L"/TN", L"Lyaris" };
        return run_sys_quiet(L"schtasks.exe", dargs, 4) ? 0 : 1;
    }
    WBuf exe = {0};
    bool ok = current_exe_path(&exe) && create_startup_task_xml((const wchar_t *)exe.data);
    wb_free(&exe);
    return ok ? 0 : 1;
}

static DWORD WINAPI sync_task_thread(LPVOID param) {
    SyncTaskArgs *a = (SyncTaskArgs *)param;
    const wchar_t *qargs[] = { L"/Query", L"/TN", L"Lyaris", L"/XML" };
    DWORD code = 1;
    ByteBuf qout = {0};
    bool ran = run_sys_capture_stdout(L"schtasks.exe", qargs, 4, &code, &qout);
    bool exists = ran && code == 0;
    bool need_elev = false;

    if (!a->enabled) {
        if (exists) {
            const wchar_t *dargs[] = { L"/Delete", L"/F", L"/TN", L"Lyaris" };
            if (!run_sys_quiet(L"schtasks.exe", dargs, 4) && !is_elevated()) need_elev = true;
        }
        goto done;
    }

    WBuf exe_esc = {0};
    xml_escape_w(&exe_esc, a->exe);

    if (exists && qout.len > 0) {
        WBuf want1 = {0}, want2 = {0}, qxml = {0};
        wb_push_wstr(&want1, L"<command>\"");
        wb_push_slice(&want1, exe_esc.data, exe_esc.len);
        wb_push_wstr(&want1, L"\"</command>");
        wb_push_wstr(&want2, L"<command>");
        wb_push_slice(&want2, exe_esc.data, exe_esc.len);
        wb_push_wstr(&want2, L"</command>");

        bool matched = false;
        if (qout.len >= 2 && qout.data[0] == 0xFF && qout.data[1] == 0xFE) {
            wb_push_slice(&qxml, (const uint16_t *)(qout.data + 2), (qout.len - 2) / 2);
            matched = task_xml_matches(&qxml, &want1, &want2);
        } else if (qout.len >= 4 && qout.data[1] == 0 && qout.data[3] == 0) {
            wb_push_slice(&qxml, (const uint16_t *)qout.data, qout.len / 2);
            matched = task_xml_matches(&qxml, &want1, &want2);
        } else if (qout.len >= 3 && qout.data[0] == 0xEF && qout.data[1] == 0xBB && qout.data[2] == 0xBF) {
            utf8_to_wbuf((const char *)qout.data + 3, qout.len - 3, &qxml);
            matched = task_xml_matches(&qxml, &want1, &want2);
        } else {
            decode_mb_to_wbuf(CP_OEMCP, qout.data, qout.len, &qxml);
            matched = task_xml_matches(&qxml, &want1, &want2);
            if (!matched && GetACP() != GetOEMCP()) {
                decode_mb_to_wbuf(CP_ACP, qout.data, qout.len, &qxml);
                matched = task_xml_matches(&qxml, &want1, &want2);
            }
        }
        wb_free(&qxml);
        wb_free(&want1);
        wb_free(&want2);
        if (matched) {
            wb_free(&exe_esc);
            goto done;
        }
    }
    wb_free(&exe_esc);

    if (is_elevated()) {
        create_startup_task_xml(a->exe);
    } else {
        need_elev = true;
    }

done:
    bb_free(&qout);
    HWND notify = a->notify_hwnd;
    bool enabled = a->enabled;
    free(a->exe);
    free(a);
    if (notify) {
        if (need_elev) PostMessageW(notify, WM_APP_SYNC_TASK, enabled ? 1u : 0u, 0);
        else PostMessageW(notify, WM_APP_TRIM, 0, 0);
    }
    return 0;
}

void sync_startup_task(bool enabled, const wchar_t *exe, HWND notify_hwnd) {
    SyncTaskArgs *a = (SyncTaskArgs *)malloc(sizeof(SyncTaskArgs));
    if (!a) return;
    a->enabled = enabled;
    a->exe = xwcsdup_n((const uint16_t *)exe, wcslen(exe));
    a->notify_hwnd = notify_hwnd;
    HANDLE h = CreateThread(NULL, 256 * 1024, sync_task_thread, a, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (h) CloseHandle(h);
    else { free(a->exe); free(a); }
}
