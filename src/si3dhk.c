/* si3dhk - Softimage|3D 3.7 on Windows 11.
 * Built as version.dll and placed in 3D\bin: soft.exe (and the other tools)
 * import VERSION.dll, so this loads with them without changing any program file.
 * The three VERSION functions Softimage uses are passed to the real system DLL.
 *
 * See the display / renderer / fopen sections below. */

#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

static HMODULE g_real, g_self;
static int g_w = 1600, g_h = 1200;        /* reported screen */
static int g_rw, g_rh;                     /* real screen */
static char g_dir[MAX_PATH];
static FILE *g_log;
static HWND g_main;

static void lg(const char *fmt, ...) {
    if (!g_log) return;
    va_list a; va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a); fflush(g_log);
}

static int g_seq; static long g_nseq;
#define SEQ(...) do { if (g_seq && g_nseq++ < 400) lg(__VA_ARGS__); } while (0)

/* ---------------- real version.dll ---------------- */
static FARPROC real(const char *name) {
    if (!g_real) {
        char p[MAX_PATH]; GetSystemDirectoryA(p, MAX_PATH); strcat(p, "\\version.dll");
        g_real = LoadLibraryA(p);
    }
    return g_real ? GetProcAddress(g_real, name) : 0;
}
#define FWD(ret, name, params, args) \
    __declspec(dllexport) ret WINAPI name params { \
        typedef ret (WINAPI *fn_t) params; fn_t fp_ = (fn_t)real(#name); \
        if (!fp_) return (ret)0; \
        return fp_ args; }
FWD(BOOL, GetFileVersionInfoA, (LPCSTR f, DWORD h, DWORD l, LPVOID d), (f, h, l, d))
FWD(BOOL, GetFileVersionInfoW, (LPCWSTR f, DWORD h, DWORD l, LPVOID d), (f, h, l, d))
FWD(DWORD, GetFileVersionInfoSizeA, (LPCSTR f, LPDWORD h), (f, h))
FWD(DWORD, GetFileVersionInfoSizeW, (LPCWSTR f, LPDWORD h), (f, h))
FWD(BOOL, VerQueryValueA, (LPCVOID b, LPCSTR s, LPVOID *p, PUINT l), (b, s, p, l))
FWD(BOOL, VerQueryValueW, (LPCVOID b, LPCWSTR s, LPVOID *p, PUINT l), (b, s, p, l))
FWD(DWORD, VerLanguageNameA, (DWORD w, LPSTR s, DWORD n), (w, s, n))
FWD(DWORD, VerLanguageNameW, (DWORD w, LPWSTR s, DWORD n), (w, s, n))

/* ---------------- display ----------------
 * Softimage (through gl4emult) treats its window as the whole screen: it opens it
 * at 0,0 with the screen size, reads the mouse with GetCursorPos (screen coords,
 * Y = screen height - y) and lays out its UI for 1024x768 / 1280x1024 / 1600x1200.
 * We give it a normal Windows window (title bar with minimise / maximise / close)
 * and make its "screen" exactly that window's client area:
 *   - SM_CXSCREEN/SM_CYSCREEN = client size, GetCursorPos/SetCursorPos client-relative;
 *   - the resolution check sees the nearest supported height, then the layout size
 *     (soft.exe globals 0x8cbc80 / 0x8cc378 = max x / max y) is set to the client size.
 * [Display] Mode=fill (default: maximised window, UI fills it) or 1024x768 /
 * 1280x1024 / 1600x1200 (window with exactly that client area, centred). */
static int g_fill = 1;
static DWORD g_style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX |
                       WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
static RECT g_wr;                      /* main window rect (screen) */
static WNDPROC g_mainproc;

static int WINAPI H_GetSystemMetrics(int i) {
    if (i == SM_CXSCREEN) return g_w;
    if (i == SM_CYSCREEN) return g_h;
    return GetSystemMetrics(i);
}
/* Softimage's "screen" = the main window's client area. Every screen-coordinate call
 * made by soft.exe / gl4emult.dll is translated by the client origin (identity when the
 * window sits at 0,0 as on XP). FUN_006cd420 e.g. places toolbar buttons with
 * GetWindowRect(toolbar) and assumes the screen origin is Softimage's corner. */
static POINT origin(void) { POINT o = {0, 0}; if (g_main) ClientToScreen(g_main, &o); return o; }
/* Debug: [Debug] FakeInput=1 (hidden test runs only): mouse messages posted to the main
 * window set the position / buttons Softimage reads with GetCursorPos / GetAsyncKeyState. */
static int g_fake; static POINT g_fpos; static int g_fbtn;   /* bit0 L, bit1 R, bit2 M */
static int g_fctrl;                     /* FakeInput: Ctrl state from posted messages */
static void fake_msg(UINT m, LPARAM l) {
    if (!g_fake || m < WM_MOUSEMOVE || m > WM_MBUTTONUP) return;
    g_fpos.x = (short)LOWORD(l); g_fpos.y = (short)HIWORD(l);
    if (m == WM_LBUTTONDOWN) g_fbtn |= 1; if (m == WM_LBUTTONUP) g_fbtn &= ~1;
    if (m == WM_RBUTTONDOWN) g_fbtn |= 2; if (m == WM_RBUTTONUP) g_fbtn &= ~2;
    if (m == WM_MBUTTONDOWN) g_fbtn |= 4; if (m == WM_MBUTTONUP) g_fbtn &= ~4;
}
static SHORT fake_key(int vk, SHORT real) {
    if (!g_fake) return real;
    if (vk == VK_LBUTTON) return (g_fbtn & 1) ? (SHORT)0x8000 : 0;
    if (vk == VK_RBUTTON) return (g_fbtn & 2) ? (SHORT)0x8000 : 0;
    if (vk == VK_MBUTTON) return (g_fbtn & 4) ? (SHORT)0x8000 : 0;
    if (vk == VK_CONTROL || vk == VK_LCONTROL) return g_fctrl ? (SHORT)0x8000 : 0;
    return real;
}
static SHORT WINAPI H_GetAsyncKeyState(int vk) { return fake_key(vk, GetAsyncKeyState(vk)); }
static SHORT WINAPI H_GetKeyState(int vk) { return fake_key(vk, GetKeyState(vk)); }
static BOOL WINAPI H_GetKeyboardState(BYTE *s) {
    BOOL r = GetKeyboardState(s);
    if (r && g_fake) { BYTE v = g_fctrl ? 0x80 : 0; s[VK_CONTROL] = v; s[VK_LCONTROL] = v; }
    return r;
}

static BOOL WINAPI H_GetCursorPos(POINT *p) {
    if (g_fake && g_main) { *p = g_fpos; return TRUE; }
    BOOL r = GetCursorPos(p);
    if (r && g_main) { POINT o = origin(); p->x -= o.x; p->y -= o.y; }
    return r;
}
static BOOL WINAPI H_SetCursorPos(int x, int y) {
    if (g_fake) { g_fpos.x = x; g_fpos.y = y; lg("SetCursorPos %d,%d (fake)\n", x, y); return TRUE; }
    POINT o = origin();
    return SetCursorPos(x + o.x, y + o.y);
}
static BOOL WINAPI H_GetWindowRect(HWND h, RECT *r) {
    BOOL ok = GetWindowRect(h, r);
    if (ok && g_main) { POINT o = origin(); OffsetRect(r, -o.x, -o.y); }
    return ok;
}
static BOOL WINAPI H_ClientToScreen(HWND h, POINT *p) {
    BOOL ok = ClientToScreen(h, p);
    if (ok && g_main) { POINT o = origin(); p->x -= o.x; p->y -= o.y; }
    return ok;
}
static BOOL WINAPI H_ScreenToClient(HWND h, POINT *p) {
    if (g_main) { POINT o = origin(); p->x += o.x; p->y += o.y; }
    return ScreenToClient(h, p);
}
static BOOL WINAPI H_TrackPopupMenu(HMENU m, UINT f, int x, int y, int res, HWND h, const RECT *rc) {
    POINT o = origin();
    return TrackPopupMenu(m, f, x + o.x, y + o.y, res, h, rc);
}

/* the window stays where we put it: no restore / size / move (Softimage can't re-layout) */
static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    fake_msg(m, l);
    if (m == WM_SYSCOMMAND) {
        UINT c = (UINT)(w & 0xFFF0);
        if (c == SC_SIZE || c == SC_MOVE || c == SC_MAXIMIZE) return 0;
        if (c == SC_RESTORE && !IsIconic(h)) return 0;
    }
    if (m == WM_NCLBUTTONDBLCLK && w == HTCAPTION) return 0;
    /* the XP window had no close button and gl4emult has no WM_CLOSE handling:
       confirm, then end the process (Softimage's own EXIT button saves first) */
    if (m == WM_CLOSE || (m == WM_SYSCOMMAND && (w & 0xFFF0) == SC_CLOSE)) {
        if (MessageBoxA(h, "Close SOFTIMAGE|3D now?\n\nUnsaved work is lost. Use EXIT in Softimage to save first.",
                        "SOFTIMAGE|3D", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES)
            ExitProcess(0);
        return 0;
    }
    return CallWindowProcA(g_mainproc, h, m, w, l);
}

static HWND WINAPI H_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR name, DWORD style, int x, int y,
                                     int w, int h, HWND parent, HMENU menu, HINSTANCE inst, LPVOID p) {
    int is_main = HIWORD((ULONG_PTR)cls) && !strcmp(cls, "gl4_emulation") && !(style & WS_CHILD) && !g_main;
    if (is_main) {
        style = g_style | (style & WS_VISIBLE) | (g_fill ? WS_MAXIMIZE : 0);
        x = g_wr.left; y = g_wr.top; w = g_wr.right - g_wr.left; h = g_wr.bottom - g_wr.top;
    }
    else if (g_main && !(style & WS_CHILD) && x != (int)CW_USEDEFAULT) { POINT o = origin(); x += o.x; y += o.y; }
    HWND r = CreateWindowExA(ex, cls, name, style, x, y, w, h, parent, menu, inst, p);
    if (is_main && r) {
        g_main = r;
        if (g_fill) {                    /* restored size = maximised size */
            WINDOWPLACEMENT wp = {sizeof wp};
            GetWindowPlacement(r, &wp); wp.rcNormalPosition = g_wr; wp.showCmd = SW_SHOWMAXIMIZED;
            SetWindowPlacement(r, &wp);
        }
        RECT c; GetClientRect(r, &c);
        g_w = c.right; g_h = c.bottom;
        g_mainproc = (WNDPROC)SetWindowLongPtrA(r, GWLP_WNDPROC, (LONG_PTR)main_proc);
        lg("main window %ld,%ld %ldx%ld -> client (Softimage screen) %dx%d\n", g_wr.left, g_wr.top,
           g_wr.right - g_wr.left, g_wr.bottom - g_wr.top, g_w, g_h);
    }
    lg("CreateWindowExA [%s] \"%s\" %d,%d %dx%d style %08lx -> %p\n",
       HIWORD((ULONG_PTR)cls) ? cls : "#", name ? name : "", x, y, w, h, style, (void *)r);
    return r;
}
static BOOL WINAPI H_MoveWindow(HWND hw, int x, int y, int w, int h, BOOL rp) {
    if (hw && hw == g_main) { lg("MoveWindow main ignored\n"); return TRUE; }
    { char cn[40] = ""; GetWindowTextA(hw, cn, 40); lg("MoveWindow \"%s\" %d,%d %dx%d from %p\n", cn, x, y, w, h, __builtin_return_address(0)); }
    if (g_main && !(GetWindowLongA(hw, GWL_STYLE) & WS_CHILD)) { POINT o = origin(); x += o.x; y += o.y; }
    return MoveWindow(hw, x, y, w, h, rp);
}
static BOOL WINAPI H_SetWindowPos(HWND hw, HWND after, int x, int y, int w, int h, UINT f) {
    if (hw && hw == g_main) f |= SWP_NOMOVE | SWP_NOSIZE;
    else if (g_main && !(f & SWP_NOMOVE) && !(GetWindowLongA(hw, GWL_STYLE) & WS_CHILD)) { POINT o = origin(); x += o.x; y += o.y; }
    return SetWindowPos(hw, after, x, y, w, h, f);
}

/* soft.exe's resolution check (FUN_00416ed0) and layout size */
#define SOFT_CHECK_LO 0x416ed0
#define SOFT_CHECK_HI 0x417000
static int g_softok;                   /* soft.exe is the build we know */

/* The 1600x1200 layout = 1280x1024 design + 320 / 176 added to right / top anchored
 * edges. The module-file loader (FUN_006c5740) adds them with "add WORD PTR [..],imm16";
 * make those the real extra width / height. */
static const DWORD LOADER_ADDS[] = {0x6c5879, 0x6c587f, 0x6c5885, 0x6c596d, 0x6c5aa3, 0x6c5aa9,
                                    0x6c5aaf, 0x6c5bbe, 0x6c5bc4, 0x6c5e56};
static int patch_add_imm16(DWORD a, WORD expect, WORD val) {
    BYTE *p = (BYTE *)(ULONG_PTR)a;
    if (p[0] != 0x66 || p[1] != 0x81 || (p[2] & 0x38) != 0) return 0;     /* add r/m16, imm16 */
    int mod = p[2] >> 6, rm = p[2] & 7, off = 3;
    if (rm == 4) return 0;                                                 /* no SIB forms here */
    if (mod == 1) off += 1; else if (mod == 2) off += 4; else if (mod != 0 || rm == 5) return 0;
    WORD *imm = (WORD *)(p + off);
    if (*imm != expect) return 0;
    DWORD old; VirtualProtect(imm, 2, PAGE_EXECUTE_READWRITE, &old);
    *imm = val;
    VirtualProtect(imm, 2, old, &old);
    FlushInstructionCache(GetCurrentProcess(), imm, 2);
    return 1;
}
/* Absolute positions in mode-2 blocks that are exactly the 1280 value + 320 (x):
 * set them to the 1280 value + real extra width. Made by tools\abs_patches.py. */
enum { LX0, LY0 };
static const struct { DWORD a; BYTE off, size; WORD v1600, v1280; BYTE kind; } ABS_POS[] = {
    /* FUN_0069b320 (found in the Ghidra export): 1280 value + 320 */
    {0x69b74e, 7, 2, 0x5bd, 0x47d, LX0},  /* ds:0x948f20 */
    {0x69b763, 2, 2, 0x4e3, 0x3a3, LX0},  /* mov bp -> ds:0x948f1c */
    /* hand-tuned 1600 values near the right edge: keep their distance from it (v1280 = v1600 - 320) */
    {0x682190, 7, 2, 0x581, 0x581 - 320, LX0},  /* ds:0x9489d0 */
    {0x6821d9, 7, 2, 0x5a9, 0x5a9 - 320, LX0},  /* ds:0x948ae8 */
    {0x69a568, 7, 2, 0x4dc, 0x4dc - 320, LX0},  /* ds:0x948ee0 */
    {0x69a5a0, 7, 2, 0x4db, 0x4db - 320, LX0},  /* ds:0x948ec8 */
    {0x69a656, 7, 2, 0x4db, 0x4db - 320, LX0},  /* ds:0x948eac */
    {0x6c9a26, 7, 2, 0x4ec, 0x4ec - 320, LX0},  /* ds:0x948bec */
    /* frame panel (site 6a9f70): x positions loaded into registers, then stored */
    {0x6aa49b, 1, 4, 0x5c7, 0x487, LX0},  /* mov esi -> 948c34 949770 949788 949798 */
    {0x6aa503, 1, 4, 0x63d, 0x4fd, LX0},  /* mov eax -> 949784 949794 */
    {0x6aa56f, 1, 4, 0x5ec, 0x4ac, LX0},  /* mov eax -> 94979c 9497a4 */
    {0x6aa5bf, 1, 4, 0x60c, 0x4cc, LX0},  /* mov eax -> 94975c 949760 94971a */
    {0x6aa5cb, 1, 4, 0x620, 0x4e0, LX0},  /* mov ebp -> 949710 949718 */
    {0x682199, 7, 2, 1469, 1149, LX0},   /* site 682049 ds:0x9489d4 */
    {0x69a5fa, 7, 2, 1245, 925, LX0},    /* site 69a1b0 ds:0x948ea8 */
    {0x69a603, 7, 2, 1467, 1147, LX0},   /* site 69a1b0 ds:0x948eb4 */
    {0x69a615, 7, 2, 1249, 929, LX0},    /* site 69a1b0 ds:0x948f00 */
    {0x6aa4ae, 7, 2, 1599, 1279, LX0},   /* site 6a9f70 ds:0x948c38 */
    {0x6aa4cc, 7, 2, 1496, 1176, LX0},   /* site 6a9f70 ds:0x949774 */
    {0x6aa4d5, 7, 2, 1519, 1199, LX0},   /* site 6a9f70 ds:0x949778 */
    {0x6aa4de, 7, 2, 1556, 1236, LX0},   /* site 6a9f70 ds:0x94977c */
    {0x6aa4f3, 7, 2, 1559, 1239, LX0},   /* site 6a9f70 ds:0x949780 */
    {0x6aa529, 7, 2, 1535, 1215, LX0},   /* site 6a9f70 ds:0x94978c */
    {0x6aa53d, 7, 2, 1538, 1218, LX0},   /* site 6a9f70 ds:0x949790 */
    {0x6aa574, 7, 2, 1499, 1179, LX0},   /* site 6a9f70 ds:0x9497a0 */
    {0x6aa59d, 7, 2, 1523, 1203, LX0},   /* site 6a9f70 ds:0x949758 */
    {0x6aa5dd, 7, 2, 1593, 1273, LX0},   /* site 6a9f70 ds:0x949714 */
    {0x6aa695, 7, 2, 1480, 1160, LX0},   /* site 6a9f70 ds:0x949724 */
    {0x6aa69e, 7, 2, 1524, 1204, LX0},   /* site 6a9f70 ds:0x949728 */
    {0x6aa6ad, 7, 2, 1538, 1218, LX0},   /* site 6a9f70 ds:0x949734 */
    {0x6aa6b6, 7, 2, 1586, 1266, LX0},   /* site 6a9f70 ds:0x949738 */
    {0x6aa6cd, 7, 2, 1409, 1089, LX0},   /* site 6a9f70 ds:0x949744 */
    {0x6aa6d6, 7, 2, 1469, 1149, LX0},   /* site 6a9f70 ds:0x94974c */
    {0x6c99bb, 7, 2, 1471, 1151, LX0},   /* site 6c9800 ds:0x94b764 */
    {0x6c99f7, 7, 2, 1408, 1088, LX0},   /* site 6c9800 ds:0x94b770 */
    {0x6c9a14, 7, 2, 1420, 1100, LX0},   /* site 6c9800 ds:0x94b780 */
};
static int patch_word(void *p, WORD expect, WORD val) {
    if (*(WORD *)p != expect) return 0;
    DWORD old; VirtualProtect(p, 2, PAGE_EXECUTE_READWRITE, &old);
    *(WORD *)p = val;
    VirtualProtect(p, 2, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 2);
    return 1;
}

/* FUN_00677290: sets a view's rectangle from Windows.rsrc (1280x1024 design); for
 * 1600x1200 it adds half / full of the extra width (160/320) and height (88/176) per
 * view and layout. Same rules here with the real extra size. cdecl, args as ints. */
static int g_dx, g_dy;
static void __cdecl H_view_rect(char *v, int a2, int a3, int a4, int a5) {
    short x1 = (short)a2, x2 = (short)a3, y1 = (short)a4, y2 = (short)a5;
    short dx = (short)g_dx, dxh = (short)(g_dx / 2), dy = (short)g_dy, dyh = (short)(g_dy / 2);
    int st = *(int *)(v + 0x10);
    switch (*(short *)(v + 4)) {
    case 1000:
        if (st == 0) { x2 += dxh; y2 += dyh; } else if (st == 1) { x2 += dx; y2 += dyh; } else if (st == 2) { x2 += dxh; y2 += dy; }
        break;
    case 1001:
        if (st == 0) { y1 += dyh; x2 += dxh; y2 += dy; } else if (st == 1) { y1 += dyh; x2 += dx; y2 += dy; } else if (st == 2) { x2 += dxh; y2 += dy; }
        break;
    case 1002:
        if (st == 0) { x1 += dxh; x2 += dx; y2 += dyh; } else if (st == 1) { x2 += dx; y2 += dyh; } else if (st == 2) { x1 += dxh; x2 += dx; y2 += dy; }
        break;
    case 1003:
        if (st == 0) { y1 += dyh; x2 += dx; x1 += dxh; y2 += dy; } else if (st == 1) { y1 += dyh; x2 += dx; y2 += dy; } else if (st == 2) { x1 += dxh; x2 += dx; y2 += dy; }
        break;
    }
    short title = *(volatile short *)0x8cbe20;
    *(short *)(v + 0x14) = x1; *(short *)(v + 0x18) = y1; *(short *)(v + 0x16) = x2; *(short *)(v + 0x1a) = y2;
    *(short *)(v + 0x1c) = x1 + 1; *(short *)(v + 0x1e) = x2 - 1; *(short *)(v + 0x20) = y1 + 1;
    y2 -= title;
    *(short *)(v + 0x22) = y2;
    *(short *)(v + 0x24) = x1 + 1; *(short *)(v + 0x28) = y1 + 1; *(short *)(v + 0x26) = x2 - 1; *(short *)(v + 0x2a) = y2;
}
static int jmp_to(DWORD at, void *fn, const BYTE *expect, int n) {
    BYTE *p = (BYTE *)(ULONG_PTR)at;
    if (memcmp(p, expect, n)) return 0;
    DWORD old; VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE9; *(DWORD *)(p + 1) = (DWORD)(ULONG_PTR)fn - (at + 5);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return 1;
}

/* Default perspective camera picture ratio: Softimage picks it per screen mode so the
 * perspective view fills its quarter (1600x1200: 1.28 for a 667x512 view). Same rule for
 * the real view size, else the wide view shows white bars. Stores: 0x407c4b (startup
 * camera), 0x676c09 / 0x676c10 (Windows.rsrc perspective views). */
static void patch_ratio(int dx, int dy) {
    double w = 667 + (dx - 320) / 2.0, h = 512 + (dy - 176) / 2.0;
    float r = (float)(1.28 * (w / h) / (667.0 / 512.0));
    static const DWORD at[] = {0x407c4b + 3, 0x676c09 + 3, 0x676c10 + 3};
    int n = 0;
    for (int i = 0; i < 3; i++) {
        DWORD *p = (DWORD *)(ULONG_PTR)at[i];
        if (*p != 0x3fa3d70a) continue;
        DWORD old; VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old);
        memcpy(p, &r, 4);
        VirtualProtect(p, 4, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 4); n++;
    }
    lg("layout: perspective picture ratio %.3f (%d/3)\n", r, n);
}

static void patch_layout(void) {    int dx = g_w - 1280, dy = g_h - 1024, n = 0;
    g_dx = dx; g_dy = dy;
    patch_ratio(dx, dy);
    static const BYTE VR[] = {0x0F, 0xBF, 0x05, 0xB8, 0xC9, 0x8C, 0x00};   /* movsx eax, word [0x8cc9b8] */
    lg("layout: view rectangles %s\n", jmp_to(0x677290, H_view_rect, VR, sizeof VR) ? "replaced" : "NOT replaced (bytes differ)");
    int m = 0;
    for (unsigned i = 0; i < sizeof ABS_POS / sizeof ABS_POS[0]; i++)
        m += patch_word((BYTE *)(ULONG_PTR)ABS_POS[i].a + ABS_POS[i].off, ABS_POS[i].v1600,
                        (WORD)(ABS_POS[i].v1280 + (ABS_POS[i].kind == LX0 ? dx : dy)));   /* low word; imm32 high word stays 0 */
    lg("layout: %d/%d fixed positions moved\n", m, (int)(sizeof ABS_POS / sizeof ABS_POS[0]));
    for (unsigned i = 0; i < sizeof LOADER_ADDS / sizeof LOADER_ADDS[0]; i++) {
        BYTE *p = (BYTE *)(ULONG_PTR)LOADER_ADDS[i];
        int isx = (p[2] >> 6) == 1 ? (*(WORD *)(p + 4) == 0x140) : (*(WORD *)(p + 3) == 0x140);
        n += patch_add_imm16(LOADER_ADDS[i], isx ? 0x140 : 0xb0, (WORD)(isx ? dx : dy));
    }
    lg("layout: loader offsets +%d x / +%d y patched %d/10\n", dx, dy, n);
}
static int (__cdecl *real_getgdesc)(int);
static int __cdecl H_getgdesc(int what) {
    DWORD ra = (DWORD)(ULONG_PTR)__builtin_return_address(0);
    int in_check = g_softok && ra >= SOFT_CHECK_LO && ra < SOFT_CHECK_HI;
    if (in_check && what == 1) {
        int y = g_h >= 1200 ? 1200 : g_h >= 1024 ? 1024 : 768;
        lg("resolution check: client %dx%d -> UI style for height %d\n", g_w, g_h, y);
        return y;
    }
    int r = real_getgdesc(what);
    if (in_check && what == 0x4c) {    /* called right after the check stored its sizes */
        *(volatile int *)0x8cbc80 = g_w - 1;
        *(volatile int *)0x8cc378 = g_h - 1;
        lg("layout size set to %dx%d\n", g_w, g_h);
        if (g_w >= 1600 && g_h >= 1200) patch_layout();
    }
    return r;
}

/* Debug: [Debug] Trace=1 also logs soft.exe's viewport() calls with their callers */
static void (__cdecl *real_viewport)(short, short, short, short);
static void __cdecl H_viewport(short x1, short x2, short y1, short y2) {
    static struct { void *ra; short a, b, c, d; } seen[200]; static int ns;
    void *ra = __builtin_return_address(0);
    int dup = 0;
    for (int i = 0; i < ns; i++)
        if (seen[i].ra == ra && seen[i].a == x1 && seen[i].b == x2 && seen[i].c == y1 && seen[i].d == y2) { dup = 1; break; }
    if (!dup && ns < 200) {
        seen[ns].ra = ra; seen[ns].a = x1; seen[ns].b = x2; seen[ns].c = y1; seen[ns].d = y2; ns++;
        lg("viewport %d..%d x %d..%d from %p\n", x1, x2, y1, y2, ra);
    }
    real_viewport(x1, x2, y1, y2);
}

/* Renderer: [Display] Renderer=software (default) uses Microsoft's own OpenGL, as the
 * XP machine did. Softimage paints its toolbars with GDI into child windows of the
 * OpenGL window; GPU drivers draw OpenGL over child windows, so they stay black.
 * Renderer=gpu keeps the graphics card's OpenGL. */
static int g_software = 1;
static int pick_software_format(HDC dc, const PIXELFORMATDESCRIPTOR *want) {
    PIXELFORMATDESCRIPTOR pd; int best = 0, bestscore = -1;
    int n = DescribePixelFormat(dc, 1, sizeof pd, &pd);
    DWORD need = want->dwFlags & (PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER | PFD_STEREO);
    for (int i = 1; i <= n; i++) {
        if (!DescribePixelFormat(dc, i, sizeof pd, &pd)) continue;
        if (!(pd.dwFlags & PFD_GENERIC_FORMAT) || (pd.dwFlags & PFD_GENERIC_ACCELERATED)) continue;
        if ((pd.dwFlags & need) != need || pd.iPixelType != want->iPixelType) continue;
        int s = (pd.cColorBits >= 24 ? 100 : pd.cColorBits) + (pd.cDepthBits >= want->cDepthBits ? 50 : 0)
              + pd.cDepthBits / 8 + (pd.cAlphaBits >= want->cAlphaBits ? 5 : 0) + (pd.cStencilBits >= want->cStencilBits ? 5 : 0)
              + (pd.cAccumBits >= want->cAccumBits ? 2 : 0);
        if (s > bestscore) { bestscore = s; best = i; }
    }
    return best;
}

/* Fix 2 (fopen modes): Softimage opens soft.status with "a+r"; XP's msvcrt.dll
 * ignored the extra letter, today's msvcrt.dll fails with EINVAL. Keep only what
 * the old runtime used: the first r/w/a, '+', and b/t. */
static FILE *__cdecl H_fopen(const char *name, const char *mode) {
    char m[8]; int n = 0, kind = 0, plus = 0, bt = 0;
    for (const char *p = mode; p && *p && n < 6; p++) {
        if (!kind && (*p == 'r' || *p == 'w' || *p == 'a')) { m[n++] = *p; kind = 1; }
        else if (*p == '+' && kind && !plus) { m[n++] = '+'; plus = 1; }
        else if ((*p == 'b' || *p == 't') && kind && !bt) { m[n++] = *p; bt = 1; }
    }
    m[n] = 0;
    FILE *f = fopen(name, n ? m : mode);
    if (strcmp(m, mode ? mode : "")) lg("fopen \"%s\" mode \"%s\" -> \"%s\" %s\n", name, mode, m, f ? "ok" : "FAIL");
    return f;
}

/* Fix 3 (toolbars): Softimage draws its three toolbars with GDI (BitBlt) into child
 * windows of the OpenGL window, then gl4emult presents the whole window with
 * SwapBuffers. On XP the swap left child windows alone; on Windows 11 it covers them.
 * Keep a copy of every BitBlt into a toolbar and put it back after each swap /
 * front-buffer flush. */
static struct { HWND h; HDC dc; HBITMAP bm; int w, hh; } g_tb[8];
static int g_ntb;
static int tb_index(HWND h) {
    char c[32];
    if (!h || h == g_main || GetParent(h) != g_main) return -1;
    for (int i = 0; i < g_ntb; i++) if (g_tb[i].h == h) return i;
    if (!GetClassNameA(h, c, 32) || strcmp(c, "Soft_ToolBar") || g_ntb >= 8) return -1;
    g_tb[g_ntb].h = h; return g_ntb++;
}
static HDC tb_shadow(int i) {                 /* memory copy sized like the toolbar */
    RECT r; GetClientRect(g_tb[i].h, &r);
    if (!g_tb[i].dc || r.right != g_tb[i].w || r.bottom != g_tb[i].hh) {
        HDC s = GetDC(0);
        HDC dc = CreateCompatibleDC(s);
        HBITMAP bm = CreateCompatibleBitmap(s, r.right > 0 ? r.right : 1, r.bottom > 0 ? r.bottom : 1);
        ReleaseDC(0, s);
        SelectObject(dc, bm);
        PatBlt(dc, 0, 0, r.right, r.bottom, BLACKNESS);
        if (g_tb[i].dc) {
            BitBlt(dc, 0, 0, g_tb[i].w, g_tb[i].hh, g_tb[i].dc, 0, 0, SRCCOPY);
            DeleteDC(g_tb[i].dc); DeleteObject(g_tb[i].bm);
        }
        g_tb[i].dc = dc; g_tb[i].bm = bm; g_tb[i].w = r.right; g_tb[i].hh = r.bottom;
    }
    return g_tb[i].dc;
}
static void tb_restore(void) {
    for (int i = 0; i < g_ntb; i++) {
        if (!g_tb[i].dc || !IsWindowVisible(g_tb[i].h)) continue;
        HDC d = GetDC(g_tb[i].h);
        BitBlt(d, 0, 0, g_tb[i].w, g_tb[i].hh, g_tb[i].dc, 0, 0, SRCCOPY);
        ReleaseDC(g_tb[i].h, d);
    }
}

/* Debug: [Debug] GLDump=1 -> every ~2 s write what OpenGL shows to 3D\bin\gl_dump.bmp
 * (hidden-desktop screenshots can't see OpenGL output). */
#include <GL/gl.h>
static int g_gldump; static DWORD g_gldump_t;
static void gl_dump(GLenum buf) {
    if (!g_gldump || GetTickCount() - g_gldump_t < 2000) return;
    HWND w = WindowFromDC(wglGetCurrentDC()); RECT r;
    if (!w || !GetClientRect(w, &r)) return;
    int W = r.right, H = r.bottom; if (W <= 0 || H <= 0) return;
    g_gldump_t = GetTickCount();
    GLint oldbuf; glGetIntegerv(GL_READ_BUFFER, &oldbuf);
    glReadBuffer(buf); glPixelStorei(GL_PACK_ALIGNMENT, 4);
    int stride = (W * 3 + 3) & ~3;
    BYTE *px = malloc((size_t)stride * H); if (!px) return;
    glReadPixels(0, 0, W, H, 0x80E0 /* GL_BGR */, GL_UNSIGNED_BYTE, px);
    glReadBuffer(oldbuf);
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\gl_dump.bmp", g_dir);
    FILE *f = fopen(p, "wb");
    if (f) {
        BITMAPFILEHEADER fh = {0}; BITMAPINFOHEADER bi = {0};
        bi.biSize = sizeof bi; bi.biWidth = W; bi.biHeight = H; bi.biPlanes = 1; bi.biBitCount = 24;
        fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof bi; fh.bfSize = fh.bfOffBits + stride * H;
        fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, sizeof bi, 1, f); fwrite(px, 1, (size_t)stride * H, f); fclose(f);
    }
    free(px);
}
static int front_drawn(void) { GLint b = 0; glGetIntegerv(GL_DRAW_BUFFER, &b); return b == GL_FRONT || b == GL_FRONT_AND_BACK; }
static void WINAPI H_glFlush(void) { glFlush(); gl_dump(GL_FRONT); if (g_ntb && front_drawn()) tb_restore(); }
static void WINAPI H_glFinish(void) { glFinish(); gl_dump(GL_FRONT); if (g_ntb && front_drawn()) tb_restore(); }
static int g_seq_fwd;
static BOOL WINAPI H_SwapBuffers(HDC dc) { if (g_seq_fwd) lg("%6lu SwapBuffers from %p\n", GetTickCount() % 1000000, __builtin_return_address(0)); gl_dump(GL_BACK); BOOL r = SwapBuffers(dc); if (g_ntb) tb_restore(); return r; }

/* Debug: [Debug] Trace=1 -> log drawing / GL context calls (first 40 of each) */
static int g_trace;
static const char *wname(HWND h) {
    static char b[4][80]; static int i; char c[40] = "", t[32] = "";
    if (h) { GetClassNameA(h, c, 40); GetWindowTextA(h, t, 32); }
    i = (i + 1) & 3; snprintf(b[i], 80, "%p[%s/%s]", (void *)h, c, t); return b[i];
}
static struct { int fn; HWND h; long n; } g_cnt[64]; static int g_ncnt;
static const char *CNTN[] = {"wglMakeCurrent","wglCreateContext","wglCreateLayerContext","SetPixelFormat","ChoosePixelFormat","BitBlt","StretchDIBits","GetDC","glDrawBuffer"};
static void count(int fn, HWND h) {
    for (int i = 0; i < g_ncnt; i++) if (g_cnt[i].fn == fn && g_cnt[i].h == h) { g_cnt[i].n++; return; }
    if (g_ncnt < 64) { g_cnt[g_ncnt].fn = fn; g_cnt[g_ncnt].h = h; g_cnt[g_ncnt++].n = 1; }
}
#define TR(slot, ...) do { static int n_; if (g_trace) { count(slot, trh_); if (n_++ < 40) lg(__VA_ARGS__); } } while (0)
static BOOL WINAPI H_wglMakeCurrent(HDC dc, HGLRC rc) {
    BOOL r = wglMakeCurrent(dc, rc);
    HWND trh_ = WindowFromDC(dc);
    TR(0, "wglMakeCurrent %s rc %p -> %d\n", wname(WindowFromDC(dc)), (void *)rc, r);
    return r;
}
static HGLRC WINAPI H_wglCreateContext(HDC dc) {
    HGLRC r = wglCreateContext(dc);
    HWND trh_ = WindowFromDC(dc);
    TR(1, "wglCreateContext %s -> %p\n", wname(WindowFromDC(dc)), (void *)r);
    return r;
}
static HGLRC WINAPI H_wglCreateLayerContext(HDC dc, int layer) {
    HGLRC r = wglCreateLayerContext(dc, layer);
    HWND trh_ = WindowFromDC(dc);
    TR(2, "wglCreateLayerContext %s layer %d -> %p (err %lu)\n", wname(WindowFromDC(dc)), layer, (void *)r, GetLastError());
    return r;
}
static BOOL WINAPI H_SetPixelFormat(HDC dc, int fmt, const PIXELFORMATDESCRIPTOR *pfd) {
    BOOL r = SetPixelFormat(dc, fmt, pfd);
    HWND trh_ = WindowFromDC(dc);
    TR(3, "SetPixelFormat %s fmt %d flags %08lx bReserved %02x -> %d\n", wname(WindowFromDC(dc)), fmt,
       pfd ? pfd->dwFlags : 0, pfd ? pfd->bReserved : 0, r);
    return r;
}
static int WINAPI H_ChoosePixelFormat(HDC dc, const PIXELFORMATDESCRIPTOR *pfd) {
    int r = 0;
    if (g_software) r = pick_software_format(dc, pfd);
    if (!r) r = ChoosePixelFormat(dc, pfd);
    HWND trh_ = WindowFromDC(dc);
    TR(4, "ChoosePixelFormat %s flags %08lx color %d depth %d bReserved %02x -> %d\n", wname(WindowFromDC(dc)),
       pfd->dwFlags, pfd->cColorBits, pfd->cDepthBits, pfd->bReserved, r);
    return r;
}
static BOOL WINAPI H_BitBlt(HDC d, int x, int y, int w, int h, HDC s, int sx, int sy, DWORD rop) {
    HWND trh_ = WindowFromDC(d);
    if (trh_ && trh_ != g_main) SEQ("%6lu BitBlt toolbar %s %d,%d %dx%d from %p\n", GetTickCount() % 1000000, wname(trh_), x, y, w, h, __builtin_return_address(0));
    if (g_trace && trh_ && trh_ != g_main) { static int k; if (k++ < 6) lg("BitBlt to %s %d,%d %dx%d caller %p\n", wname(trh_), x, y, w, h, __builtin_return_address(0)); }
    TR(5, "BitBlt %s %d,%d %dx%d from %s rop %08lx\n", wname(WindowFromDC(d)), x, y, w, h, wname(WindowFromDC(s)), rop);
    BOOL r = BitBlt(d, x, y, w, h, s, sx, sy, rop);
    int ti = tb_index(trh_);
    if (ti >= 0) BitBlt(tb_shadow(ti), x, y, w, h, s, sx, sy, rop);
    return r;
}
static int WINAPI H_StretchDIBits(HDC d, int x, int y, int w, int h, int sx, int sy, int sw, int sh,
                                  const void *b, const BITMAPINFO *bi, UINT u, DWORD rop) {
    HWND trh_ = WindowFromDC(d);
    TR(6, "StretchDIBits %s %d,%d %dx%d\n", wname(WindowFromDC(d)), x, y, w, h);
    return StretchDIBits(d, x, y, w, h, sx, sy, sw, sh, b, bi, u, rop);
}
static HDC WINAPI H_GetDC(HWND h) {
    HDC r = GetDC(h);
    HWND trh_ = h;
    TR(7, "GetDC %s -> %p\n", wname(h), (void *)r);
    return r;
}
static void WINAPI H_glDrawBuffer(GLenum m) {
    HWND trh_ = WindowFromDC(wglGetCurrentDC());
    TR(8, "glDrawBuffer %04x on %s\n", m, wname(WindowFromDC(wglGetCurrentDC())));
    glDrawBuffer(m);
}

/* Debug: [Debug] Tree=1 -> log the main window's child tree every 10 s */
static BOOL CALLBACK tree_cb(HWND h, LPARAM depth) {
    char c[64], t[64]; RECT r, pr = {0};
    GetClassNameA(h, c, 64); GetWindowTextA(h, t, 64); GetWindowRect(h, &r);
    if (g_main) GetWindowRect(g_main, &pr);
    HWND par = GetParent(h);
    lg("  %p par %p [%s] \"%s\" %ld,%ld %ldx%ld vis %d style %08lx ex %08lx\n", (void *)h, (void *)par, c, t,
       r.left - pr.left, r.top - pr.top, r.right - r.left, r.bottom - r.top,
       IsWindowVisible(h), GetWindowLongA(h, GWL_STYLE), GetWindowLongA(h, GWL_EXSTYLE));
    (void)depth; return TRUE;
}
static DWORD WINAPI tree_thread(LPVOID p) {
    (void)p;
    for (int n = 0; n < 12; n++) {
        Sleep(10000);
        if (!g_main) continue;
        lg("--- tree %d s\n", (n + 1) * 10);
        tree_cb(g_main, 0);
        EnumChildWindows(g_main, tree_cb, 1);
        for (int i = 0; i < g_ntb; i++) if (g_tb[i].dc) {     /* toolbar copies -> tb_<i>_<n>.bmp */
            BITMAP bmi; GetObject(g_tb[i].bm, sizeof bmi, &bmi);
            lg("  toolbar copy %d: %dx%d bpp %d\n", i, bmi.bmWidth, bmi.bmHeight, bmi.bmBitsPixel);
            int W = g_tb[i].w, H = g_tb[i].hh, stride = (W * 3 + 3) & ~3;
            BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), W, -H, 1, 24}};
            BYTE *px = malloc((size_t)stride * H);
            if (px && GetDIBits(g_tb[i].dc, g_tb[i].bm, 0, H, px, &bi, DIB_RGB_COLORS)) {
                char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\tb_%d_%d.bmp", g_dir, i, (n + 1) * 10);
                FILE *f = fopen(p, "wb");
                if (f) { BITMAPFILEHEADER fh = {0}; fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof bi.bmiHeader;
                    fh.bfSize = fh.bfOffBits + stride * H; bi.bmiHeader.biHeight = -H;
                    fwrite(&fh, sizeof fh, 1, f); fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f); fwrite(px, 1, (size_t)stride * H, f); fclose(f); }
            }
            free(px);
        }
        /* what the main window's DC really holds (children included): client -> tree_<n>.bmp */
        {
            RECT cr; GetClientRect(g_main, &cr);
            int W = cr.right, H = cr.bottom;
            HDC wdc = GetDCEx(g_main, 0, DCX_WINDOW | DCX_CACHE | 0x400 /* DCX_LOCKWINDOWUPDATE-free read */);
            HDC mdc = CreateCompatibleDC(wdc);
            BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), W, -H, 1, 24}};
            void *bits; HBITMAP bm = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, &bits, 0, 0);
            HGDIOBJ o = SelectObject(mdc, bm);
            HDC cdc = GetDC(g_main);          /* client DC, no CLIPCHILDREN effect on reads */
            BitBlt(mdc, 0, 0, W, H, cdc, 0, 0, SRCCOPY);
            ReleaseDC(g_main, cdc);
            SelectObject(mdc, o);
            char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\tree_%d.bmp", g_dir, (n + 1) * 10);
            FILE *f = fopen(p, "wb");
            if (f) {
                int stride = (W * 3 + 3) & ~3;
                BITMAPFILEHEADER fh = {0}; fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof bi.bmiHeader;
                fh.bfSize = fh.bfOffBits + stride * H;
                fwrite(&fh, sizeof fh, 1, f); fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f); fwrite(bits, 1, (size_t)stride * H, f); fclose(f);
            }
            DeleteObject(bm); DeleteDC(mdc); ReleaseDC(g_main, wdc);
        }
        for (int i = 0; i < g_ncnt; i++) lg("  count %s %s = %ld\n", CNTN[g_cnt[i].fn], wname(g_cnt[i].h), g_cnt[i].n);
    }
    return 0;
}

/* Debug: [Debug] Seq=1 -> ordered log of window-wide OpenGL operations and toolbar draws */
static void seq_state(char *b, int n) {
    GLint vp[4] = {0}, sc[4] = {0}, db = 0; GLboolean se = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(GL_SCISSOR_BOX, sc); glGetIntegerv(GL_DRAW_BUFFER, &db);
    snprintf(b, n, "buf %04x vp %d,%d %dx%d scissor %s %d,%d %dx%d", db, vp[0], vp[1], vp[2], vp[3],
             se ? "on" : "off", sc[0], sc[1], sc[2], sc[3]);
}
static void WINAPI H_glClear(GLbitfield m) {
    char b[160]; if (g_seq) { seq_state(b, sizeof b); SEQ("%6lu glClear %x %s from %p\n", GetTickCount() % 1000000, m, b, __builtin_return_address(0)); }
    glClear(m);
}
static void WINAPI H_glDrawPixels(GLsizei w, GLsizei h, GLenum f, GLenum t, const void *p) {
    char b[160]; if (g_seq) { seq_state(b, sizeof b); SEQ("%6lu glDrawPixels %dx%d %s from %p\n", GetTickCount() % 1000000, w, h, b, __builtin_return_address(0)); }
    glDrawPixels(w, h, f, t, p);
}
static void WINAPI H_glCopyPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum t) {
    char b[160]; if (g_seq) { seq_state(b, sizeof b); SEQ("%6lu glCopyPixels %d,%d %dx%d %s from %p\n", GetTickCount() % 1000000, x, y, w, h, b, __builtin_return_address(0)); }
    glCopyPixels(x, y, w, h, t);
}
static BOOL WINAPI H_wglSwapLayerBuffers(HDC dc, UINT pl) {
    SEQ("%6lu wglSwapLayerBuffers %x from %p\n", GetTickCount() % 1000000, pl, __builtin_return_address(0));
    return wglSwapLayerBuffers(dc, pl);
}

/* Clipboard: Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+A / Ctrl+Z in text boxes work with the normal
 * Windows clipboard. A WH_GETMESSAGE hook on every Softimage thread sees the key before
 * Softimage's own keyboard handling, does the standard edit-box command and swallows the key.
 * [Debug] Log=1 records the class of any non-edit window that gets Ctrl+C/V. */
static int is_edit(HWND h) {
    char c[64];
    if (!h || !GetClassNameA(h, c, sizeof c)) return 0;
    for (char *p = c; *p; p++) *p = (char)tolower((unsigned char)*p);
    return strstr(c, "edit") != 0;      /* Edit, RichEdit20A, ... */
}
static LRESULT CALLBACK clip_hook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp == PM_REMOVE) {
        MSG *m = (MSG *)lp;
        if (g_fake && (m->message == WM_KEYDOWN || m->message == WM_KEYUP) && m->wParam == VK_CONTROL)
            g_fctrl = m->message == WM_KEYDOWN;
        int ctrl = g_fake ? g_fctrl : (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (m->message == WM_KEYDOWN && ctrl && !(GetKeyState(VK_MENU) & 0x8000)) {
            UINT k = (UINT)m->wParam, cmd = 0;
            if (k == 'C' || k == VK_INSERT) cmd = WM_COPY;
            else if (k == 'X') cmd = WM_CUT;
            else if (k == 'V') cmd = WM_PASTE;
            else if (k == 'Z') cmd = WM_UNDO;
            else if (k == 'A') cmd = EM_SETSEL;
            if (cmd) {
                HWND f = GetFocus(); if (!f) f = m->hwnd;
                if (is_edit(f)) {
                    if (cmd == EM_SETSEL) SendMessageA(f, EM_SETSEL, 0, -1);
                    else SendMessageA(f, cmd, 0, 0);
                    m->message = WM_NULL;    /* handled: Softimage doesn't see it */
                } else if (g_log) {
                    char c[64] = ""; GetClassNameA(f, c, sizeof c);
                    lg("Ctrl+%c on non-edit window %p class \"%s\"\n", (char)k, (void *)f, c);
                }
            }
        }
    }
    return CallNextHookEx(0, code, wp, lp);
}
/* Softimage's own text fields (dialogs drawn by soft.exe, not Windows edit boxes).
 * FUN_0068c7f0(dialog, device, char, result) types one character into the dialog's active
 * field; with Ctrl held gl4emult delivers Ctrl+C/V/X/A as chars 3/22/24/1, which it ignores.
 * Hooked here:  dialog+0x10 short = active item, dialog+0x14 -> items (0x28 bytes each),
 * item+0x10 -> field: +0 char *text, +6 short length, +0xa cursor, +0xc/+0xe selection.
 * Ctrl+V types the clipboard text through the original function (so all its rules apply). */
typedef unsigned (__cdecl *dlgkey_t)(void *, int, int, void *);
static dlgkey_t real_dlgkey;
static short *dlg_field(void *dlg, int *item_out) {
    short idx = *(short *)((char *)dlg + 0x10);
    if (idx < 0) return 0;
    char *items = *(char **)((char *)dlg + 0x14);
    if (!items) return 0;
    if (item_out) *item_out = (int)(ULONG_PTR)(items + idx * 0x28);
    return *(short **)(items + idx * 0x28 + 0x10);
}
static void clip_set(const char *s, int n) {
    if (!OpenClipboard(0)) return;
    EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n + 1);
    if (g) { char *p = GlobalLock(g); memcpy(p, s, n); p[n] = 0; GlobalUnlock(g); SetClipboardData(CF_TEXT, g); }
    CloseClipboard();
}
static int field_copy(short *f) {
    char *t = *(char **)f; if (!t) return 0;
    int len = (int)strlen(t), a = f[6], b = f[7];      /* +0xc, +0xe */
    if (a > b) { int x = a; a = b; b = x; }
    if (a < 0) a = 0; if (b > len) b = len;
    if (a == b) { a = 0; b = len; }                     /* no selection: whole field */
    clip_set(t + a, b - a);
    return b - a;
}
static unsigned __cdecl H_dlgkey(void *dlg, int dev, int ch, void *out) {
    if (dlg && (ch == 3 || ch == 22 || ch == 24 || ch == 1)) {
        int item = 0; short *f = dlg_field(dlg, &item);
        if (!f) return 0;
        if (ch == 3) { int n = field_copy(f); lg("Ctrl+C: copied %d chars from a Softimage field\n", n); return 0; }
        if (ch == 24) {                                  /* cut = copy + delete selection */
            field_copy(f);
            if (f[6] != f[7]) real_dlgkey(dlg, dev, 0x7f, out);
            return 0;
        }
        if (ch == 1) {                                   /* select all */
            char *t = *(char **)f; short len = (short)(t ? strlen(t) : 0);
            f[6] = 0; f[7] = len; f[5] = len;
            typedef void (__cdecl *redraw_t)(int, int);
            ((redraw_t)0x6b3fe0)(item, 1);
            return 0;
        }
        /* paste: type the clipboard text, first line only, printable chars */
        if (!OpenClipboard(0)) return 0;
        HANDLE h = GetClipboardData(CF_TEXT);
        char *s = h ? GlobalLock(h) : 0;
        int n = 0;
        if (s) {
            char buf[1024]; int k = 0;
            for (const char *p = s; *p && *p != '\r' && *p != '\n' && k < 1023; p++)
                if ((unsigned char)*p >= 32) buf[k++] = *p;
            buf[k] = 0;
            GlobalUnlock(h);
            CloseClipboard();
            for (int i = 0; i < k; i++) { real_dlgkey(dlg, dev, (unsigned char)buf[i], out); n++; }
        } else CloseClipboard();
        lg("Ctrl+V: pasted %d chars into a Softimage field\n", n);
        return 0;
    }
    return real_dlgkey(dlg, dev, ch, out);
}
/* detour 0x68c7f0: first 5 bytes "83 ec 0c 53 56" go to a trampoline */
static void hook_dlgkey(void) {
    static const BYTE head[] = {0x83, 0xEC, 0x0C, 0x53, 0x56};
    BYTE *p = (BYTE *)0x68c7f0;
    if (!g_softok || memcmp(p, head, 5)) { lg("dialog clipboard: soft.exe bytes differ, not hooked\n"); return; }
    BYTE *tr = VirtualAlloc(0, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    memcpy(tr, head, 5);
    tr[5] = 0xE9; *(DWORD *)(tr + 6) = (DWORD)(ULONG_PTR)(p + 5) - (DWORD)(ULONG_PTR)(tr + 10);
    real_dlgkey = (dlgkey_t)tr;
    DWORD old; VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE9; *(DWORD *)(p + 1) = (DWORD)(ULONG_PTR)H_dlgkey - (DWORD)(ULONG_PTR)(p + 5);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    lg("dialog clipboard: hooked\n");
}

static void clip_hook_thread(void) {
    SetWindowsHookExA(WH_GETMESSAGE, clip_hook, 0, GetCurrentThreadId());
}

/* Debug: [Debug] Log=1 also records FLEXlm checkouts (lmgr325a ordinal 34 = lc_checkout):
 * feature name and result only - the result is passed through unchanged. */
typedef int (__cdecl *lc_checkout_t)(void *, const char *, const char *, int, int, void *, int);
static lc_checkout_t real_lc_checkout;
static int __cdecl H_lc_checkout(void *job, const char *feat, const char *ver, int n, int flag, void *code, int dup) {
    int r = real_lc_checkout(job, feat, ver, n, flag, code, dup);
    lg("lc_checkout \"%s\" version \"%s\" -> %d\n", feat ? feat : "", ver ? ver : "", r);
    return r;
}

static HMODULE WINAPI H_LoadLibraryA(LPCSTR n);static HMODULE WINAPI H_LoadLibraryExA(LPCSTR n, HANDLE f, DWORD fl);

/* scope 1 = only soft.exe and gl4emult.dll (Softimage-screen coordinates); 0 = every Softimage module */
static const struct { const char *dll, *name; void *fn; int scope; } HOOKS[] = {
    {"USER32.DLL", "GetSystemMetrics", H_GetSystemMetrics},
    {"USER32.DLL", "CreateWindowExA", H_CreateWindowExA, 1},
    {"USER32.DLL", "MoveWindow", H_MoveWindow, 1},
    {"USER32.DLL", "SetWindowPos", H_SetWindowPos, 1},
    {"USER32.DLL", "GetCursorPos", H_GetCursorPos, 1},
    {"USER32.DLL", "GetWindowRect", H_GetWindowRect, 1},
    {"USER32.DLL", "ClientToScreen", H_ClientToScreen, 1},
    {"USER32.DLL", "ScreenToClient", H_ScreenToClient, 1},
    {"USER32.DLL", "TrackPopupMenu", H_TrackPopupMenu, 1},
    {"USER32.DLL", "SetCursorPos", H_SetCursorPos, 1},
    {"USER32.DLL", "GetAsyncKeyState", H_GetAsyncKeyState, 1},
    {"USER32.DLL", "GetKeyState", H_GetKeyState, 1},
    {"USER32.DLL", "GetKeyboardState", H_GetKeyboardState, 1},
    {"gl4emult.dll", "getgdesc", H_getgdesc},
    {"gl4emult.dll", "viewport", H_viewport},
    {"MSVCRT.DLL", "fopen", H_fopen},
    {"OPENGL32.DLL", "glFlush", H_glFlush},
    {"OPENGL32.DLL", "glFinish", H_glFinish},
    {"GDI32.DLL", "SwapBuffers", H_SwapBuffers},
    {"OPENGL32.DLL", "glClear", H_glClear},
    {"OPENGL32.DLL", "glDrawPixels", H_glDrawPixels},
    {"OPENGL32.DLL", "glCopyPixels", H_glCopyPixels},
    {"OPENGL32.DLL", "wglSwapLayerBuffers", H_wglSwapLayerBuffers},
    {"OPENGL32.DLL", "wglMakeCurrent", H_wglMakeCurrent},
    {"OPENGL32.DLL", "wglCreateContext", H_wglCreateContext},
    {"OPENGL32.DLL", "wglCreateLayerContext", H_wglCreateLayerContext},
    {"OPENGL32.DLL", "glDrawBuffer", H_glDrawBuffer},
    {"GDI32.DLL", "SetPixelFormat", H_SetPixelFormat},
    {"GDI32.DLL", "ChoosePixelFormat", H_ChoosePixelFormat},
    {"GDI32.DLL", "BitBlt", H_BitBlt},
    {"GDI32.DLL", "StretchDIBits", H_StretchDIBits},
    {"USER32.DLL", "GetDC", H_GetDC},
    {"KERNEL32.DLL", "LoadLibraryA", H_LoadLibraryA},
    {"KERNEL32.DLL", "LoadLibraryExA", H_LoadLibraryExA},
};

/* patch the IAT of one module (by name of the imported function) */
static void patch_module(HMODULE m, int softmod) {
    BYTE *b = (BYTE *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd.VirtualAddress) return;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd.VirtualAddress); d->Name; d++) {
        const char *dll = (const char *)(b + d->Name);
        if (!d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA *on = (IMAGE_THUNK_DATA *)(b + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA *ft = (IMAGE_THUNK_DATA *)(b + d->FirstThunk);
        for (; on->u1.AddressOfData; on++, ft++) {
            if (IMAGE_SNAP_BY_ORDINAL(on->u1.Ordinal)) {
                if (g_log && !_stricmp(dll, "LMGR325A.DLL") && IMAGE_ORDINAL(on->u1.Ordinal) == 34) {
                    if (!real_lc_checkout) real_lc_checkout = (lc_checkout_t)ft->u1.Function;
                    if ((void *)ft->u1.Function != (void *)H_lc_checkout) { DWORD old; VirtualProtect(&ft->u1.Function, 4, PAGE_READWRITE, &old); ft->u1.Function = (ULONG_PTR)H_lc_checkout; VirtualProtect(&ft->u1.Function, 4, old, &old); }
                }
                continue;
            }
            const char *fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(b + on->u1.AddressOfData))->Name;
            for (unsigned k = 0; k < sizeof HOOKS / sizeof HOOKS[0]; k++) {
                if (_stricmp(dll, HOOKS[k].dll) || strcmp(fn, HOOKS[k].name)) continue;
                if (HOOKS[k].scope == 1 && !softmod) continue;
                DWORD old;
                VirtualProtect(&ft->u1.Function, 4, PAGE_READWRITE, &old);
                ft->u1.Function = (ULONG_PTR)HOOKS[k].fn;
                VirtualProtect(&ft->u1.Function, 4, old, &old);
            }
        }
    }
}

/* every module that is not part of Windows and not us */
static void patch_all(void) {
    HMODULE mods[1024]; DWORD n = 0;
    char win[MAX_PATH]; GetWindowsDirectoryA(win, MAX_PATH);
    size_t wl = strlen(win);
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &n)) return;
    for (DWORD i = 0; i < n / sizeof(HMODULE); i++) {
        char p[MAX_PATH];
        if (mods[i] == g_self || !GetModuleFileNameA(mods[i], p, MAX_PATH)) continue;
        if (!_strnicmp(p, win, wl)) continue;
        const char *bn = strrchr(p, 92); bn = bn ? bn + 1 : p;
        patch_module(mods[i], !_stricmp(bn, "soft.exe") || !_stricmp(bn, "gl4emult.dll"));
    }
}
static HMODULE WINAPI H_LoadLibraryA(LPCSTR n) {
    HMODULE r = LoadLibraryA(n); if (r) patch_all(); return r;
}
static HMODULE WINAPI H_LoadLibraryExA(LPCSTR n, HANDLE f, DWORD fl) {
    HMODULE r = LoadLibraryExA(n, f, fl);
    if (r && !(fl & (LOAD_LIBRARY_AS_DATAFILE | 0x20 /* AS_IMAGE_RESOURCE */))) patch_all();
    return r;
}

/* ---------------- setup ---------------- */
static void pick_mode(const char *ini) {
    static const int M[3][2] = {{1600, 1200}, {1280, 1024}, {1024, 768}};
    char v[64];
    g_rw = GetSystemMetrics(SM_CXSCREEN); g_rh = GetSystemMetrics(SM_CYSCREEN);
    RECT wa; SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
    GetPrivateProfileStringA("Display", "Renderer", "software", v, sizeof v, ini);
    g_software = _stricmp(v, "gpu") != 0;
    GetPrivateProfileStringA("Display", "Mode", "fill", v, sizeof v, ini);
    int w = 0, h = 0;
    g_fill = 1;
    if (sscanf(v, "%dx%d", &w, &h) == 2)
        for (int i = 0; i < 3; i++) if (M[i][0] == w && M[i][1] == h) g_fill = 0;
    if (g_fill) {
        g_wr = wa;
        RECT c = {0, 0, 0, 0}; AdjustWindowRect(&c, g_style, FALSE);   /* estimate until the window exists */
        g_w = (wa.right - wa.left); g_h = (wa.bottom - wa.top) - (-c.top);
    } else {
        g_w = w; g_h = h;
        RECT c = {0, 0, w, h}; AdjustWindowRect(&c, g_style, FALSE);
        int ww = c.right - c.left, hh = c.bottom - c.top;
        g_wr.left = wa.left + ((wa.right - wa.left) - ww) / 2; g_wr.top = wa.top + ((wa.bottom - wa.top) - hh) / 2;
        if (g_wr.top < wa.top) g_wr.top = wa.top;
        if (g_wr.left < wa.left) g_wr.left = wa.left;
        g_wr.right = g_wr.left + ww; g_wr.bottom = g_wr.top + hh;
    }
}

/* soft.exe 3.7 NT: the build whose addresses we use */
static void check_soft(void) {
    HMODULE m = GetModuleHandleA("soft.exe");
    if (m != (HMODULE)0x400000) return;
    const char *s = (const char *)0x87c0b8;
    if (!IsBadReadPtr(s, 24) && !memcmp(s, "Resolution not supported", 24) &&
        !IsBadReadPtr((void *)0x8cbc80, 4) && !IsBadReadPtr((void *)0x8cc378, 4))
        g_softok = 1;
    HMODULE gl = GetModuleHandleA("gl4emult.dll");
    if (gl) real_getgdesc = (int (__cdecl *)(int))GetProcAddress(gl, "getgdesc");
    if (gl) real_viewport = (void (__cdecl *)(short, short, short, short))GetProcAddress(gl, "viewport");
    if (!real_getgdesc) g_softok = 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) {
    (void)r;
    if (why == DLL_THREAD_ATTACH) { clip_hook_thread(); return TRUE; }   /* clipboard keys on every thread */
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    g_self = h;
    clip_hook_thread();
    GetModuleFileNameA(h, g_dir, MAX_PATH);
    char *s = strrchr(g_dir, '\\'); if (s) *s = 0;
    char lp[MAX_PATH], ini[MAX_PATH];
    snprintf(ini, sizeof ini, "%s\\si3dhk.ini", g_dir);
    if (GetPrivateProfileIntA("Debug", "Log", 0, ini)) {
        snprintf(lp, sizeof lp, "%s\\si3dhk.log", g_dir);
        g_log = fopen(lp, "w");
    }
    g_trace = GetPrivateProfileIntA("Debug", "Trace", 0, ini);
    g_fake = GetPrivateProfileIntA("Debug", "FakeInput", 0, ini);
    g_seq = g_seq_fwd = GetPrivateProfileIntA("Debug", "Seq", 0, ini);
    g_gldump = GetPrivateProfileIntA("Debug", "GLDump", 0, ini);
    if (GetPrivateProfileIntA("Debug", "Tree", 0, ini)) CreateThread(0, 0, tree_thread, 0, 0, 0);
    SetProcessDPIAware();              /* real pixels, no blurry scaling */
    pick_mode(ini);
    check_soft();
    hook_dlgkey();
    char exe[MAX_PATH]; GetModuleFileNameA(0, exe, MAX_PATH);
    lg("si3dhk: %s, screen %dx%d, %s, window %ld,%ld..%ld,%ld, renderer %s, soft.exe known %d\n", exe, g_rw, g_rh,
       g_fill ? "fill" : "fixed", g_wr.left, g_wr.top, g_wr.right, g_wr.bottom, g_software ? "software" : "gpu", g_softok);
    patch_all();
    return TRUE;
}
