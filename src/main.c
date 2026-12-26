#include "lyaris.h"
#include <stdlib.h>
#include <string.h>

#define VK_NOOP 0xE8u
#define WM_HK_RELEASE_SOLO (WM_APP + 1)
#define WM_HK_TAP_NOOP     (WM_APP + 2)
#define WM_HK_CAP_NOOP     (WM_APP + 3)

static volatile LONG_PTR g_hk_target = 0;
static volatile LONG_PTR g_capture_hwnd = 0;
static volatile LONG g_cap_swallow_vk = 0;
static OpenHotkey g_ll_hks[MAX_HOTKEYS];
static volatile LONG g_n_ll_hks = 0;
static volatile LONG g_ll_held_vk = 0;
static volatile LONG g_ll_held_time = 0;
static volatile LONG g_solo_win_vk = 0;
static volatile LONG g_solo_win_dirty = 0;
static volatile LONG g_hook_tid = 0;
static volatile LONG g_hook_stop = 0;
static HANDLE g_hook_thread = NULL;

static inline bool hk_down(int vk) { return GetAsyncKeyState(vk) < 0; }
static inline bool hk_mouse_down(void) {
    return hk_down(VK_LBUTTON) || hk_down(VK_RBUTTON) || hk_down(VK_MBUTTON);
}
static inline bool hk_is_mod_vk(DWORD vk) {
    return vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
           vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
           vk == VK_LWIN || vk == VK_RWIN;
}

void hotkey_tap_noop(void) {
    INPUT inputs[2];
    memset(inputs, 0, sizeof(inputs));
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_NOOP;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = VK_NOOP;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, (int)sizeof(INPUT));
}

static void release_solo_win(uint16_t win_vk) {
    INPUT inputs[3];
    memset(inputs, 0, sizeof(inputs));
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_NOOP;
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = VK_NOOP;
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    inputs[2].type = INPUT_KEYBOARD;
    inputs[2].ki.wVk = win_vk;
    inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(3, inputs, (int)sizeof(INPUT));
}

static LRESULT CALLBACK hk_ll_proc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        const KBDLLHOOKSTRUCT *k = (const KBDLLHOOKSTRUCT *)lp;
        if ((k->flags & LLKHF_INJECTED) == 0) {
            bool is_down = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
            bool is_up = (wp == WM_KEYUP || wp == WM_SYSKEYUP);

            HWND cap_w = (HWND)InterlockedCompareExchangePointer((PVOID *)&g_capture_hwnd, NULL, NULL);
            if (cap_w != NULL) {
                if (is_up) {
                    LONG sw = InterlockedCompareExchange(&g_cap_swallow_vk, 0, 0);
                    if (sw != 0 && k->vkCode == (DWORD)sw) {
                        InterlockedExchange(&g_cap_swallow_vk, 0);
                        return 1;
                    }
                } else if (is_down && GetForegroundWindow() == cap_w) {
                    if ((hk_down(VK_LWIN) || hk_down(VK_RWIN)) && !hk_is_mod_vk(k->vkCode)) {
                        uint32_t hmods = HK_MOD_WIN |
                                         (hk_down(VK_MENU) ? HK_MOD_ALT : 0u) |
                                         (hk_down(VK_CONTROL) ? HK_MOD_CTRL : 0u) |
                                         (hk_down(VK_SHIFT) ? HK_MOD_SHIFT : 0u);
                        InterlockedExchange(&g_cap_swallow_vk, (LONG)k->vkCode);
                        DWORD tid = (DWORD)InterlockedCompareExchange(&g_hook_tid, 0, 0);
                        if (tid) PostThreadMessageW(tid, WM_HK_CAP_NOOP, 0, 0);
                        PostMessageW(cap_w, WM_APP_CAP_KEY, (WPARAM)k->vkCode, (LPARAM)hmods);
                        return 1;
                    }
                }
                return CallNextHookEx(NULL, code, wp, lp);
            }

            LONG n = InterlockedCompareExchange(&g_n_ll_hks, 0, 0);

            bool has_solo = false;
            bool matches_solo = false;
            for (LONG i = 0; i < n; i++) {
                uint32_t w = g_ll_hks[i].mods, v = g_ll_hks[i].vk;
                if (w == HK_MOD_WIN && (v == 0 || v == VK_LWIN || v == VK_RWIN)) {
                    has_solo = true;
                    if (v == 0 ? (k->vkCode == VK_LWIN || k->vkCode == VK_RWIN) : (k->vkCode == v)) {
                        matches_solo = true;
                    }
                }
            }

            if (has_solo) {
                if (is_down) {
                    if (matches_solo) {
                        LONG active = InterlockedCompareExchange(&g_solo_win_vk, 0, 0);
                        if (active != 0 && !hk_down((int)active)) {
                            InterlockedExchange(&g_solo_win_vk, 0);
                            InterlockedExchange(&g_solo_win_dirty, 0);
                            active = 0;
                        }
                        if (active == 0) {
                            if (!hk_down(VK_MENU) && !hk_down(VK_CONTROL) && !hk_down(VK_SHIFT) && !hk_mouse_down()) {
                                InterlockedExchange(&g_solo_win_dirty, 0);
                                InterlockedExchange(&g_solo_win_vk, (LONG)k->vkCode);
                            }
                        }
                    } else if (InterlockedCompareExchange(&g_solo_win_vk, 0, 0) != 0) {
                        InterlockedExchange(&g_solo_win_dirty, 1);
                    }
                } else if (is_up) {
                    LONG active = InterlockedCompareExchange(&g_solo_win_vk, 0, 0);
                    if (active != 0 && k->vkCode == (DWORD)active) {
                        InterlockedExchange(&g_solo_win_vk, 0);
                        if (InterlockedExchange(&g_solo_win_dirty, 0) == 0 && !hk_mouse_down()) {
                            DWORD tid = (DWORD)InterlockedCompareExchange(&g_hook_tid, 0, 0);
                            if (tid) PostThreadMessageW(tid, WM_HK_RELEASE_SOLO, (WPARAM)active, 0);
                            return 1;
                        }
                    }
                }
            }

            if (is_up) {
                LONG held = InterlockedCompareExchange(&g_ll_held_vk, 0, 0);
                if (held != 0 && k->vkCode == (DWORD)held) {
                    InterlockedExchange(&g_ll_held_vk, 0);
                    return 1;
                }
            } else if (is_down) {
                LONG held = InterlockedCompareExchange(&g_ll_held_vk, 0, 0);
                if (held != 0 && k->vkCode == (DWORD)held) {
                    DWORD prev_t = (DWORD)InterlockedCompareExchange(&g_ll_held_time, 0, 0);
                    if ((k->time - prev_t) <= 1200u) {
                        InterlockedExchange(&g_ll_held_time, (LONG)k->time);
                        return 1;
                    }
                    InterlockedExchange(&g_ll_held_vk, 0);
                }
                for (LONG i = 0; i < n; i++) {
                    uint32_t w = g_ll_hks[i].mods, v = g_ll_hks[i].vk;
                    if (v != 0 && v != VK_LWIN && v != VK_RWIN && k->vkCode == v) {
                        uint32_t have = (hk_down(VK_MENU) ? HK_MOD_ALT : 0u) |
                                        (hk_down(VK_CONTROL) ? HK_MOD_CTRL : 0u) |
                                        (hk_down(VK_SHIFT) ? HK_MOD_SHIFT : 0u) |
                                        ((hk_down(VK_LWIN) || hk_down(VK_RWIN)) ? HK_MOD_WIN : 0u);
                        if (have == w) {
                            InterlockedExchange(&g_ll_held_vk, (LONG)v);
                            InterlockedExchange(&g_ll_held_time, (LONG)k->time);
                            DWORD tid = (DWORD)InterlockedCompareExchange(&g_hook_tid, 0, 0);
                            if (tid) PostThreadMessageW(tid, WM_HK_TAP_NOOP, 0, 0);
                            return 1;
                        }
                    }
                }
            }
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

typedef struct {
    HANDLE ready_evt;
    bool ok;
} HookInit;

static DWORD WINAPI hk_thread_proc(LPVOID p) {
    HookInit *init = (HookInit *)p;
    MSG msg;
    PeekMessageW(&msg, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    DWORD tid = GetCurrentThreadId();
    InterlockedExchange(&g_hook_tid, (LONG)tid);
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, hk_ll_proc, GetModuleHandleW(NULL), 0);
    init->ok = (hook != NULL);
    SetEvent(init->ready_evt);
    if (!hook) {
        InterlockedExchange(&g_hook_tid, 0);
        return 0;
    }
    while (InterlockedCompareExchange(&g_hook_stop, 0, 0) == 0 && GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_HK_RELEASE_SOLO) {
            release_solo_win((uint16_t)msg.wParam);
            PostMessageW((HWND)g_hk_target, WM_HOTKEY, 1, 0);
        } else if (msg.message == WM_HK_TAP_NOOP) {
            hotkey_tap_noop();
            PostMessageW((HWND)g_hk_target, WM_HOTKEY, 1, 0);
        } else if (msg.message == WM_HK_CAP_NOOP) {
            hotkey_tap_noop();
        }
    }
    UnhookWindowsHookEx(hook);
    InterlockedCompareExchange(&g_hook_tid, 0, (LONG)tid);
    return 0;
}

static bool hk_spawn_thread(void) {
    InterlockedExchange(&g_hook_stop, 0);
    HookInit init = { CreateEventW(NULL, TRUE, FALSE, NULL), false };
    if (!init.ready_evt) return false;
    HANDLE th = CreateThread(NULL, 256 * 1024, hk_thread_proc, &init, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    bool hook_ok = false;
    if (th) {
        WaitForSingleObject(init.ready_evt, INFINITE);
        hook_ok = init.ok;
        if (hook_ok) g_hook_thread = th;
        else {
            WaitForSingleObject(th, 1500);
            CloseHandle(th);
        }
    }
    CloseHandle(init.ready_evt);
    return hook_ok;
}

void hotkey_uninstall(HWND hwnd) {
    for (int id = 1; id <= MAX_HOTKEYS; id++) UnregisterHotKey(hwnd, id);
    InterlockedExchangePointer((PVOID *)&g_capture_hwnd, NULL);
    InterlockedExchange(&g_cap_swallow_vk, 0);
    InterlockedExchange(&g_hook_stop, 1);
    LONG tid = InterlockedExchange(&g_hook_tid, 0);
    if (tid != 0) {
        for (int tries = 0; tries < 5; tries++) {
            if (PostThreadMessageW((DWORD)tid, WM_QUIT, 0, 0)) break;
            Sleep(5);
        }
    }
    if (g_hook_thread) {
        WaitForSingleObject(g_hook_thread, 3000);
        CloseHandle(g_hook_thread);
        g_hook_thread = NULL;
    }
    InterlockedExchange(&g_n_ll_hks, 0);
    InterlockedExchange(&g_ll_held_vk, 0);
    InterlockedExchange(&g_solo_win_vk, 0);
    InterlockedExchange(&g_solo_win_dirty, 0);
}

bool hotkey_begin_capture(HWND hwnd) {
    hotkey_uninstall(hwnd);
    InterlockedExchangePointer((PVOID *)&g_capture_hwnd, (PVOID)hwnd);
    InterlockedExchange(&g_cap_swallow_vk, 0);
    return hk_spawn_thread();
}

bool hotkey_install(HWND hwnd, const OpenHotkey *hks, size_t n) {
    hotkey_uninstall(hwnd);
    if (!hks || n == 0) return false;
    if (n > MAX_HOTKEYS) n = MAX_HOTKEYS;

    OpenHotkey ll_list[MAX_HOTKEYS];
    size_t n_ll = 0;
    bool all_ok = true;
    for (size_t i = 0; i < n; i++) {
        if ((hks[i].mods & HK_MOD_WIN) == 0) {
            if (!RegisterHotKey(hwnd, (int)(i + 1), hks[i].mods | MOD_NOREPEAT, hks[i].vk)) {
                all_ok = false;
            }
        } else {
            ll_list[n_ll++] = hks[i];
        }
    }
    if (n_ll == 0) return all_ok;

    g_hk_target = (LONG_PTR)hwnd;
    memcpy(g_ll_hks, ll_list, n_ll * sizeof(OpenHotkey));
    InterlockedExchange(&g_n_ll_hks, (LONG)n_ll);

    return all_ok && hk_spawn_thread();
}

static int helper_apps(int argc, wchar_t **argv) {
    if (argc < 3) return 2;
    int32_t px = parse_i32_w(argv[1]);
    if (px <= 0) px = 32;
    const wchar_t *out = argv[2];
    const wchar_t *exts = (argc >= 4) ? argv[3] : L"";
    WBuf tmp = {0};
    if (!wb_push_wstr(&tmp, out) || !wb_push_wstr(&tmp, L".tmp")) { wb_free(&tmp); return 1; }
    int32_t ok = sh_build_apps_cache(tmp.data, px, (const uint16_t *)exts);
    int rc = 1;
    if (ok && MoveFileExW((const wchar_t *)tmp.data, out, MOVEFILE_REPLACE_EXISTING)) {
        rc = 0;
    } else {
        DeleteFileW((const wchar_t *)tmp.data);
    }
    wb_free(&tmp);
    return rc;
}

static int helper_open(int argc, wchar_t **argv) {
    if (argc < 3) return 2;
    return sh_open((const uint16_t *)argv[2], (const uint16_t *)argv[1]) ? 0 : 1;
}

static int helper_run(int argc, wchar_t **argv) {
    if (argc < 3) return 2;
    return sh_run((const uint16_t *)argv[2], (const uint16_t *)argv[1]) ? 0 : 1;
}

static int helper_elevate(int argc, wchar_t **argv) {
    if (argc < 3) return 2;
    const wchar_t *flag = argv[1];
    const wchar_t *mode = argv[2];
    if (_wcsicmp(flag, L"--startup") != 0 && _wcsicmp(flag, L"--shell-policy") != 0) return 2;
    if (_wcsicmp(mode, L"on") != 0 && _wcsicmp(mode, L"off") != 0) return 2;
    WBuf exe = {0}, params = {0};
    int rc = 1;
    if (current_exe_path(&exe) && wb_push_wstr(&params, flag) &&
        wb_push_char(&params, L' ') && wb_push_wstr(&params, mode)) {
        rc = sh_run_elevated_wait(exe.data, params.data) ? 0 : 1;
    }
    wb_free(&params);
    wb_free(&exe);
    return rc;
}

static int helper_reveal(int argc, wchar_t **argv) {
    if (argc < 2) return 2;
    return sh_reveal((const uint16_t *)argv[1]) ? 0 : 1;
}

static int helper_pick(int argc, wchar_t **argv) {
    if (argc < 3) return 2;
    int32_t folder = (_wcsicmp(argv[1], L"folder") == 0) ? 1 : 0;
    return sh_pick_path(folder, (const uint16_t *)argv[2]) ? 0 : 1;
}

static int helper_fs(int argc, wchar_t **argv) {
    if (argc < 3) return 2;
    uint64_t hv = 0;
    for (const wchar_t *p = argv[1]; *p >= L'0' && *p <= L'9'; p++) {
        hv = hv * 10ULL + (uint64_t)(*p - L'0');
    }
    int32_t is_fs = (_wcsicmp(argv[2], L"0") != 0) ? 1 : 0;
    return sh_mark_fullscreen(hv, is_fs) ? 0 : 1;
}

static bool env_lyaris_nocreate(const wchar_t *var, WBuf *out) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(var, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (n == 0 || n >= sizeof(buf) / sizeof(buf[0])) return false;
    while (n > 0 && buf[n - 1] == L'\\') n--;
    return wb_push_slice(out, (const uint16_t *)buf, n) && wb_push_wstr(out, L"\\Lyaris");
}

static void delete_dir_tree_w(const wchar_t *dir) {
    DWORD a = GetFileAttributesW(dir);
    if (a == INVALID_FILE_ATTRIBUTES) return;
    if ((a & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(dir, FILE_ATTRIBUTE_NORMAL);
        if (!DeleteFileW(dir) && is_elevated()) MoveFileExW(dir, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
        return;
    }
    if ((a & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
        WBuf pat = {0};
        if (wb_push_wstr(&pat, dir) && wb_push_wstr(&pat, L"\\*")) {
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileW((const wchar_t *)pat.data, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if ((fd.cFileName[0] == L'.' && fd.cFileName[1] == 0) ||
                        (fd.cFileName[0] == L'.' && fd.cFileName[1] == L'.' && fd.cFileName[2] == 0)) {
                        continue;
                    }
                    WBuf sub = {0};
                    if (wb_push_wstr(&sub, dir) && wb_push_char(&sub, L'\\') && wb_push_wstr(&sub, fd.cFileName)) {
                        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                            delete_dir_tree_w((const wchar_t *)sub.data);
                        } else {
                            if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY) {
                                SetFileAttributesW((const wchar_t *)sub.data, FILE_ATTRIBUTE_NORMAL);
                            }
                            if (!DeleteFileW((const wchar_t *)sub.data) && is_elevated()) {
                                MoveFileExW((const wchar_t *)sub.data, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
                            }
                        }
                    }
                    wb_free(&sub);
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
        }
        wb_free(&pat);
    }
    if (a & FILE_ATTRIBUTE_READONLY) {
        SetFileAttributesW(dir, a & ~FILE_ATTRIBUTE_READONLY);
    }
    if (!RemoveDirectoryW(dir) && is_elevated()) {
        MoveFileExW(dir, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
}

static int helper_uninstall(void) {
    WBuf exe = {0};
    if (!current_exe_path(&exe)) { wb_free(&exe); return 1; }

    WBuf loc = {0}, roam = {0};
    env_lyaris_nocreate(L"LOCALAPPDATA", &loc);
    env_lyaris_nocreate(L"APPDATA", &roam);

    bool need_policy = shell_policy_any_set();
    bool need_tb = false;
    if (loc.len > 0) {
        WBuf p = {0};
        if (wb_push_slice(&p, loc.data, loc.len) && wb_push_wstr(&p, L"\\config.ini")) {
            ByteBuf raw = {0};
            if (read_file_all((const wchar_t *)p.data, &raw)) {
                Config cfg = {0};
                config_parse(&cfg, (const char *)raw.data, raw.len);
                if (cfg.disable_windows_start) { need_policy = true; need_tb = true; }
                config_free(&cfg);
            }
            bb_free(&raw);
        }
        p.len = 0;
        if (wb_push_slice(&p, loc.data, loc.len) && wb_push_wstr(&p, L"\\lyaris_tb*.dll")) {
            WIN32_FIND_DATAW fd;
            HANDLE fh = FindFirstFileW((const wchar_t *)p.data, &fd);
            if (fh != INVALID_HANDLE_VALUE) {
                need_tb = true;
                FindClose(fh);
            }
        }
        wb_free(&p);
    }

    ui_signal_running(WM_APP_QUIT);
    for (int i = 0; i < 50 && FindWindowW(LYARIS_CLASS, NULL); i++) Sleep(50);
    apply_user_search_policy(false);

    const wchar_t *qargs[] = { L"/Query", L"/TN", L"Lyaris" };
    const wchar_t *dargs[] = { L"/Delete", L"/F", L"/TN", L"Lyaris" };
    bool task_left = false;
    if (run_sys_quiet(L"schtasks.exe", qargs, 3)) {
        if (!run_sys_quiet(L"schtasks.exe", dargs, 4)) task_left = true;
    }

    if (!is_elevated() && (need_policy || task_left)) {
        int32_t ok = sh_run_elevated_wait(exe.data, (const uint16_t *)L"--uninstall");
        wb_free(&loc);
        wb_free(&roam);
        wb_free(&exe);
        return ok ? 0 : 1;
    }

    if (need_tb) {
        if (is_elevated()) {
            const wchar_t *targs[] = { L"--taskbar", L"show" };
            HANDLE h = spawn_unelevated((const wchar_t *)exe.data, targs, 2, CREATE_NO_WINDOW);
            if (h) {
                WaitForSingleObject(h, 4000);
                CloseHandle(h);
            }
        } else {
            wchar_t *targs[2] = { (wchar_t *)L"--taskbar", (wchar_t *)L"show" };
            helper_taskbar(2, targs);
        }
        Sleep(250);
    }

    if (need_policy) {
        wchar_t *pargs[2] = { (wchar_t *)L"--shell-policy", (wchar_t *)L"off" };
        helper_shell_policy(2, pargs);
    }

    if (loc.len > 0) delete_dir_tree_w((const wchar_t *)loc.data);
    if (roam.len > 0) delete_dir_tree_w((const wchar_t *)roam.data);
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Lyaris");

    size_t slash = exe.len;
    while (slash > 0 && exe.data[slash - 1] != L'\\' && exe.data[slash - 1] != L'/') slash--;
    bool rm_parent = false;
    if (slash > 1) {
        size_t p_end = slash - 1;
        size_t p_st = p_end;
        while (p_st > 0 && exe.data[p_st - 1] != L'\\' && exe.data[p_st - 1] != L'/') p_st--;
        if (p_end - p_st == 6 && _wcsnicmp((const wchar_t *)(exe.data + p_st), L"Lyaris", 6) == 0) {
            rm_parent = true;
        }
    }

    SetEnvironmentVariableW(L"LY_EXE", (const wchar_t *)exe.data);
    if (loc.len > 0) SetEnvironmentVariableW(L"LY_LOC", (const wchar_t *)loc.data);
    WBuf cmd_exe = {0};
    WBuf cmd = {0};
    bool has_cmd = sys_tool_path(L"cmd.exe", &cmd_exe);
    if (has_cmd) {
        wb_push_char(&cmd, L'"');
        wb_push_slice(&cmd, cmd_exe.data, cmd_exe.len);
        wb_push_wstr(&cmd, L"\" /d /c \"ping 127.0.0.1 -n 3 >nul & del /f /q \"%LY_EXE%\"");
    } else {
        wb_push_wstr(&cmd, L"cmd.exe /d /c \"ping 127.0.0.1 -n 3 >nul & del /f /q \"%LY_EXE%\"");
    }
    if (loc.len > 0) wb_push_wstr(&cmd, L" & rmdir /s /q \"%LY_LOC%\" 2>nul");
    if (rm_parent) {
        WBuf pdir = {0};
        wb_push_slice(&pdir, exe.data, slash - 1);
        SetEnvironmentVariableW(L"LY_DIR", (const wchar_t *)pdir.data);
        wb_free(&pdir);
        wb_push_wstr(&cmd, L" & rmdir \"%LY_DIR%\" 2>nul");
    }
    wb_push_wstr(&cmd, L"\"");

    wchar_t sys_dir[MAX_PATH * 2];
    UINT sdn = GetSystemDirectoryW(sys_dir, (UINT)(sizeof(sys_dir) / sizeof(sys_dir[0])));
    const wchar_t *cwd = (sdn > 0 && sdn < sizeof(sys_dir) / sizeof(sys_dir[0])) ? sys_dir : NULL;

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof(pi));
    if (CreateProcessW(has_cmd ? (const wchar_t *)cmd_exe.data : NULL, (LPWSTR)cmd.data, NULL, NULL, FALSE,
                       CREATE_NO_WINDOW | DETACHED_PROCESS, NULL, cwd, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }

    wb_free(&cmd_exe);
    wb_free(&cmd);
    wb_free(&loc);
    wb_free(&roam);
    wb_free(&exe);
    return 0;
}

void WINAPI LyarisEntry(void) {
    int argc = 0;
    wchar_t **argv = parse_argv_w(GetCommandLineW(), &argc);
    int rc = 0;

    if (argc >= 2) {
        wchar_t **sub_argv = argv + 1;
        int sub_argc = argc - 1;
        if (_wcsicmp(sub_argv[0], L"--apps") == 0) {
            rc = helper_apps(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--open") == 0) {
            rc = helper_open(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--run") == 0) {
            rc = helper_run(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--reveal") == 0) {
            rc = helper_reveal(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--pick") == 0) {
            rc = helper_pick(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--fs") == 0) {
            rc = helper_fs(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--taskbar") == 0) {
            rc = helper_taskbar(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--shell-policy") == 0) {
            rc = helper_shell_policy(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--startup") == 0) {
            rc = helper_startup(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--elevate") == 0) {
            rc = helper_elevate(sub_argc, sub_argv);
        } else if (_wcsicmp(sub_argv[0], L"--quit") == 0) {
            ui_signal_running(WM_APP_QUIT);
        } else if (_wcsicmp(sub_argv[0], L"--settings") == 0) {
            if (!ui_signal_running(WM_APP_SETTINGS)) ui_run(2);
        } else if (_wcsicmp(sub_argv[0], L"--uninstall") == 0) {
            rc = helper_uninstall();
        } else if (_wcsicmp(sub_argv[0], L"--background") == 0) {
            ui_run(0);
        } else {
            ui_run(1);
        }
    } else {
        ui_run(1);
    }

    free_argv_w(argv, argc);
    ExitProcess((UINT)rc);
}
