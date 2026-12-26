#include "lyaris.h"
#include <stdlib.h>
#include <string.h>

#define VK_NOOP 0xE8u

static volatile LONG_PTR g_hk_target = 0;
static volatile LONG g_hk_mods = 0;
static volatile LONG g_hk_vk = 0;
static volatile LONG g_hk_held = 0;
static volatile LONG g_solo_win_vk = 0;
static volatile LONG g_solo_win_dirty = 0;
static volatile LONG g_hook_tid = 0;
static HANDLE g_hook_thread = NULL;

static inline bool hk_down(int vk) { return GetAsyncKeyState(vk) < 0; }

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
            uint32_t want = (uint32_t)g_hk_mods;
            uint32_t target_vk = (uint32_t)g_hk_vk;
            bool is_down = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
            bool is_up = (wp == WM_KEYUP || wp == WM_SYSKEYUP);

            if (want == HK_MOD_WIN && (target_vk == 0 || target_vk == VK_LWIN || target_vk == VK_RWIN)) {
                bool matches_win = (target_vk == 0)
                    ? (k->vkCode == VK_LWIN || k->vkCode == VK_RWIN)
                    : (k->vkCode == target_vk);
                if (is_down) {
                    if (matches_win) {
                        if (InterlockedCompareExchange(&g_solo_win_vk, 0, 0) == 0) {
                            if (!hk_down(VK_MENU) && !hk_down(VK_CONTROL) && !hk_down(VK_SHIFT)) {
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
                        if (InterlockedExchange(&g_solo_win_dirty, 0) == 0) {
                            release_solo_win((uint16_t)active);
                            PostMessageW((HWND)g_hk_target, WM_HOTKEY, 1, 0);
                            return 1;
                        }
                    }
                }
                return CallNextHookEx(NULL, code, wp, lp);
            }

            if (k->vkCode == target_vk) {
                if (is_down) {
                    uint32_t have = (hk_down(VK_MENU) ? HK_MOD_ALT : 0u) |
                                    (hk_down(VK_CONTROL) ? HK_MOD_CTRL : 0u) |
                                    (hk_down(VK_SHIFT) ? HK_MOD_SHIFT : 0u) |
                                    ((hk_down(VK_LWIN) || hk_down(VK_RWIN)) ? HK_MOD_WIN : 0u);
                    if (have == want) {
                        if (InterlockedExchange(&g_hk_held, 1) == 0) {
                            hotkey_tap_noop();
                            PostMessageW((HWND)g_hk_target, WM_HOTKEY, 1, 0);
                        }
                        return 1;
                    }
                } else if (InterlockedExchange(&g_hk_held, 0) != 0) {
                    return 1;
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
    DWORD tid = GetCurrentThreadId();
    InterlockedExchange(&g_hook_tid, (LONG)tid);
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, hk_ll_proc, GetModuleHandleW(NULL), 0);
    init->ok = (hook != NULL);
    SetEvent(init->ready_evt);
    if (!hook) {
        InterlockedExchange(&g_hook_tid, 0);
        return 0;
    }
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {}
    UnhookWindowsHookEx(hook);
    InterlockedCompareExchange(&g_hook_tid, 0, (LONG)tid);
    return 0;
}

void hotkey_uninstall(HWND hwnd) {
    UnregisterHotKey(hwnd, 1);
    LONG tid = InterlockedExchange(&g_hook_tid, 0);
    if (tid != 0) PostThreadMessageW((DWORD)tid, WM_QUIT, 0, 0);
    if (g_hook_thread) {
        WaitForSingleObject(g_hook_thread, 1500);
        CloseHandle(g_hook_thread);
        g_hook_thread = NULL;
    }
    InterlockedExchange(&g_hk_held, 0);
    InterlockedExchange(&g_solo_win_vk, 0);
    InterlockedExchange(&g_solo_win_dirty, 0);
}

bool hotkey_install(HWND hwnd, uint32_t mods, uint32_t vk) {
    hotkey_uninstall(hwnd);
    if ((mods & HK_MOD_WIN) == 0) {
        return RegisterHotKey(hwnd, 1, mods | MOD_NOREPEAT, vk) != 0;
    }
    g_hk_target = (LONG_PTR)hwnd;
    InterlockedExchange(&g_hk_mods, (LONG)mods);
    InterlockedExchange(&g_hk_vk, (LONG)vk);

    HookInit init = { CreateEventW(NULL, TRUE, FALSE, NULL), false };
    if (!init.ready_evt) return false;
    HANDLE th = CreateThread(NULL, 64 * 1024, hk_thread_proc, &init, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    bool ok = false;
    if (th) {
        WaitForSingleObject(init.ready_evt, INFINITE);
        ok = init.ok;
        if (ok) g_hook_thread = th;
        else CloseHandle(th);
    }
    CloseHandle(init.ready_evt);
    return ok;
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
        } else if (_wcsicmp(sub_argv[0], L"--quit") == 0) {
            ui_signal_running(WM_APP_QUIT);
        } else if (_wcsicmp(sub_argv[0], L"--background") == 0) {
            ui_run(false);
        } else {
            ui_run(true);
        }
    } else {
        ui_run(true);
    }

    free_argv_w(argv, argc);
    ExitProcess((UINT)rc);
}
