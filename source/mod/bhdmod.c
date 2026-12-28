/*
 * BHD mod - widescreen resolutions, field of view, frame limit and borderless window
 * for Delta Force: Black Hawk Down 1.5.0.5.
 *
 * Loads as d3d8.dll from the game folder and passes everything on to Windows' own d3d8.dll.
 * It changes the running game in memory only; no game file is modified. Every place it touches
 * is found by its code pattern and must match exactly once, otherwise that feature stays off.
 * Written for this project from the game's decompiled code. No code from other mods.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdint.h>
#include <ctype.h>

const char bhdmod_marker[] = "BHDMOD-DLL v2.9";

static int cfg_w, cfg_h, cfg_fov = 80, cfg_fps, cfg_mode; /* mode: 0 fullscreen, 1 borderless */
static char dir[MAX_PATH];
static char runfile[MAX_PATH + 16];
static volatile LONG frames, errors; static int settled;
static int level; /* 0 everything on; goes up after a failed start, see start_level() */
static FILE *logf_;

/* ---- how long starting takes ----
 * Every line in the log starts with the seconds since Windows made the game's process. */
static ULONGLONG born, loaded; /* in 100 ns */
static ULONGLONG now100(void) { FILETIME t; GetSystemTimeAsFileTime(&t); return (ULONGLONG)t.dwHighDateTime << 32 | t.dwLowDateTime; }
void logline(const char *f, ...)
{
    va_list a;
    if (!logf_) return;
    if (born) fprintf(logf_, "[%6.1f] ", (now100() - born) / 1e7);
    va_start(a, f); vfprintf(logf_, f, a); va_end(a);
    fputc('\n', logf_); fflush(logf_);
}

/* ---- pattern search in the game's code ---- */
#define ANY -1
static uint8_t *find_once(const short *pat, int n, const char *what)
{
    uint8_t *base = (uint8_t *)GetModuleHandleA(NULL), *hit = NULL;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nt);
    uint8_t *p = base + s->VirtualAddress, *end = p + s->Misc.VirtualSize - n;
    int count = 0, i;
    for (; p <= end; p++) {
        if (*p != (uint8_t)pat[0]) continue;
        for (i = 1; i < n && (pat[i] == ANY || p[i] == (uint8_t)pat[i]); i++) ;
        if (i == n) { hit = p; count++; }
    }
    if (count == 1) { logline("%s: found at %p", what, hit); return hit; }
    logline("%s: found %d times, feature left off", what, count);
    return NULL;
}

static void write_mem(void *at, const void *data, size_t n)
{
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) { logline("write failed at %p", at); return; }
    memcpy(at, data, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
}

/* ---- resolution: the switch in SetDisplayMode (0x46a650 in dfbhdlc.exe) ----
 * Eight blocks of: mov edi,WIDTH / mov esi,HEIGHT / jmp. All of them get the chosen size, so the
 * game can't fall back to 800x600. */
#define SLOT 0xBF, ANY, ANY, 0, 0, 0xBE, ANY, ANY, 0, 0, 0xEB, ANY /* any size, because another mod (BHD_Asi) may have put its own in already */
static const short pat_modes[] = { SLOT, SLOT, SLOT, SLOT, SLOT, SLOT, SLOT, SLOT };

static void patch_resolution(void)
{
    uint8_t *p; int i;
    if (cfg_w < 640 || cfg_h < 480) return;
    if (!(p = find_once(pat_modes, sizeof pat_modes / sizeof *pat_modes, "resolution table"))) return;
    for (i = 0; i < 8; i++, p += 12) { write_mem(p + 1, &cfg_w, 4); write_mem(p + 6, &cfg_h, 4); }
    logline("resolution set to %dx%d", cfg_w, cfg_h);
}

/* ---- field of view: BuildCamera (0x417fb0) ----
 * Fills a camera from a source block: view rectangle at +24h..+30h, horizontal angle in 16.16
 * degrees at +3Ch. The projection and the visibility planes both come from this one angle. */
typedef struct { int v[9]; int left, top, right, bottom; int pad[2]; int fov; } CamSrc;
typedef void (__cdecl *BuildCamera)(void *dst, const CamSrc *src);
static BuildCamera real_build;
static const short pat_cam[] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x40, 0x02, 0, 0, 0x53, 0x56, 0x8B, 0x75, 0x0C, 0x8B, 0x46, 0x3C, 0x8B, 0x4E, 0x2C, 0xD1, 0xF8, 0x57 };
#define RAD (3.14159265358979 / 180.0)
static int seen[16], nseen;

static void __cdecl my_build(void *dst, const CamSrc *src)
{
    CamSrc c = *src;
    double w = c.right - c.left + 1, h = c.bottom - c.top + 1, deg = c.fov / 65536.0;
    /* only full-width views: small inset views and render-to-texture keep their own angle */
    if (w >= cfg_w - 2 && h > 0 && deg > 1 && deg < 170) {
        double t = tan(deg / 2 * RAD), wide = (w / h) / (4.0 / 3.0), out;
        if (wide > 1) t *= wide; /* show more at the sides instead of cutting off top and bottom */
        if (cfg_fov != 80 && deg > 40) { /* the slider fades out as the player zooms in */
            double k = tan(cfg_fov / 2.0 * RAD) / tan(40 * RAD), f = deg >= 80 ? 1 : (deg - 40) / 40;
            t *= 1 + (k - 1) * f;
        }
        out = 2 * atan(t) / RAD;
        if (out > 150) out = 150;
        c.fov = (int)(out * 65536.0);
        if (nseen < 16) {
            int i; for (i = 0; i < nseen && seen[i] != src->fov; i++) ;
            if (i == nseen) { seen[nseen++] = src->fov; logline("view %.0fx%.0f: angle %.1f -> %.1f", w, h, deg, out); }
        }
    }
    real_build(dst, &c);
}

static void patch_fov(void)
{
    uint8_t *p = find_once(pat_cam, sizeof pat_cam / sizeof *pat_cam, "camera setup"), *t, j[9];
    int32_t rel;
    if (!p || !(t = VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE))) return;
    memcpy(t, p, 9); t[9] = 0xE9; rel = (int32_t)(p + 9 - (t + 14)); memcpy(t + 10, &rel, 4);
    real_build = (BuildCamera)t;
    memset(j, 0x90, 9); j[0] = 0xE9; rel = (int32_t)((uint8_t *)my_build - (p + 5)); memcpy(j + 1, &rel, 4);
    write_mem(p, j, 9);
    logline("field of view set to %d", cfg_fov);
}

/* ---- sharp menu pictures: the picture loader (0x572540 in dfbhdlc.exe) ----
 * The menu draws a picture at its own pixel size on the 800 x 600 grid, and the grid is scaled to the
 * screen. A one-frame picture bigger than 800 x 600 is taken as a full-screen background: its texture keeps
 * every pixel, but it is drawn as 800 x 600, so a 4K picture shows its full detail on a 4K screen.
 * Runs right after the upload, in place of "mov dword [esi+30h],1" (picture loaded). */
static uint8_t *big[64]; static int nbig;
__attribute__((used)) void __cdecl pic_size(uint8_t *img)
{
    int *w = (int *)(img + 0x34), *h = (int *)(img + 0x38), cells = *(int *)(img + 0x40), i;
    if (cells > 1 || (*w <= 800 && *h <= 600)) return;
    for (i = 0; i < nbig && big[i] != img; i++) ;
    if (i == nbig) {
        if (nbig == 64) return;
        big[nbig++] = img;
        logline("menu picture %.16s: %dx%d, drawn as 800x600", (char *)(img + 0x20), *w, *h);
    }
    *w = 800; *h = 600;
}
/* The game frees a picture when its screen closes and loads it again later. It then keeps the old height,
 * so our 600 has to be cleared first or only 600 lines would be read. */
__attribute__((used)) void __cdecl pic_begin(uint8_t *img)
{
    int i;
    if (!img || *(int *)(img + 0x30) || *(int *)(img + 0x34) != 800 || *(int *)(img + 0x38) != 600) return;
    for (i = 0; i < nbig; i++) if (big[i] == img) { *(int *)(img + 0x38) = 0; return; }
}
extern void begin_thunk(void) __asm__("_begin_thunk");
void *begin_back __asm__("_begin_back");
__asm__(".text\n_begin_thunk:\n pushl 4(%esp)\n call _pic_begin\n addl $4,%esp\n subl $0x2c,%esp\n pushl %ebx\n pushl %esi\n jmp *_begin_back\n");
static const short pat_pic_begin[] = { 0x83, 0xEC, 0x2C, 0x53, 0x56, 0x8B, 0x74, 0x24, 0x38, 0x57, 0x85, 0xF6, 0x0F, 0x84, ANY, ANY, ANY, ANY, 0x8B, 0x46, 0x30, 0x85, 0xC0, 0x0F, 0x85, ANY, ANY, ANY, ANY, 0x8D, 0x7E, 0x20, 0x68 };
static int patch_pic_begin(void)
{
    uint8_t *p = find_once(pat_pic_begin, sizeof pat_pic_begin / sizeof *pat_pic_begin, "menu picture loader"), c[5] = { 0xE9 }; int32_t rel;
    if (!p) return 0;
    begin_back = p + 5; rel = (int32_t)((uint8_t *)begin_thunk - (p + 5)); memcpy(c + 1, &rel, 4);
    write_mem(p, c, 5);
    return 1;
}
extern void pic_thunk(void) __asm__("_pic_thunk");
__asm__(".text\n_pic_thunk:\n movl $1,0x30(%esi)\n pushl %esi\n call _pic_size\n addl $4,%esp\n ret\n");
static const short pat_pic_tga[] = { 0x8B, 0x46, 0x48, 0x57, 0x50, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 0x24, 0xC7, 0x46, 0x30, 1, 0, 0, 0 };
static const short pat_pic_pcx[] = { 0x8B, 0x4E, 0x48, 0x57, 0x51, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 0x24, 0xC7, 0x46, 0x30, 1, 0, 0, 0 };
static void patch_pictures(const short *pat, int n, const char *what)
{
    uint8_t *p = find_once(pat, n, what), c[7] = { 0xE8, 0, 0, 0, 0, 0x90, 0x90 }; int32_t rel;
    if (!p) return;
    p += n - 7; rel = (int32_t)((uint8_t *)pic_thunk - (p + 5)); memcpy(c + 1, &rel, 4);
    write_mem(p, c, 7);
}

/* ---- display and frame hooks ----
 * These sit in the game's own code, never in Direct3D itself: overlays such as Steam's hook
 * Direct3D too, and two hooks in the same place can end up calling each other forever. */

/* ---- any size on any screen ----
 * The screen never changes its mode. The game draws in the chosen size and Direct3D enlarges or shrinks
 * that to the screen. The game window always covers the whole screen; if the chosen size has another shape
 * (4:3 on a wide screen), the picture goes in a child window in the middle and the rest stays black.
 * Real fullscreen is only used when the chosen size is the screen's own size, because switching modes made
 * the game lose the screen over and over (WM_ACTIVATEAPP minimizes and restores the window, 0x564860).
 *
 * The mouse then has to be translated from screen to game size. In menus the game uses the position itself.
 * While looking around it puts the mouse back at 320,240 every frame and only uses the distance, so there
 * nothing may be scaled. The two are told apart by the area the game locks the mouse to: 640 x 480 while
 * looking around (0x4625f0), its whole picture in menus (0x4db500). */
static int fitted, looking; /* fitted: our own borderless window is in use */
static HWND game_wnd, view_wnd; static RECT screen_rc, view_rc, clip_rc; static WNDPROC game_proc; static HWND *present_wnd;
typedef BOOL (WINAPI *ClipCursor_t)(const RECT *); typedef BOOL (WINAPI *SetCursorPos_t)(int, int);
typedef BOOL (WINAPI *GetClientRect_t)(HWND, RECT *); typedef BOOL (WINAPI *MoveWindow_t)(HWND, int, int, int, int, BOOL);
static ClipCursor_t real_clip; static SetCursorPos_t real_setpos; static GetClientRect_t real_client; static MoveWindow_t real_move;

static int to_screen(int v, int game, int size) { return (int)(((LONGLONG)v * size + game - 1) / game); }
static int to_game(int v, int game, int size) { v = v <= 0 ? 0 : (int)((LONGLONG)v * game / size); return v >= game ? game - 1 : v; }

static void layout(void)
{
    MONITORINFO m = { sizeof m }; int sw, sh, w, h;
    GetMonitorInfoA(MonitorFromWindow(game_wnd, MONITOR_DEFAULTTOPRIMARY), &m);
    screen_rc = m.rcMonitor; sw = w = screen_rc.right - screen_rc.left; sh = h = screen_rc.bottom - screen_rc.top;
    /* a difference in shape of 1% or less (1366 x 768 against 16:9) is filled instead of showing thin bars */
    if (abs(cfg_w * sh - cfg_h * sw) * 100LL > (LONGLONG)cfg_h * sw) {
        if ((LONGLONG)cfg_w * sh > (LONGLONG)cfg_h * sw) h = (int)((LONGLONG)sw * cfg_h / cfg_w); else w = (int)((LONGLONG)sh * cfg_w / cfg_h);
    }
    view_rc.left = (sw - w) / 2; view_rc.top = (sh - h) / 2; view_rc.right = view_rc.left + w; view_rc.bottom = view_rc.top + h;
}
static void place(void)
{
    SetWindowPos(game_wnd, NULL, screen_rc.left, screen_rc.top, screen_rc.right - screen_rc.left, screen_rc.bottom - screen_rc.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (view_wnd) SetWindowPos(view_wnd, NULL, view_rc.left, view_rc.top, view_rc.right - view_rc.left, view_rc.bottom - view_rc.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void menu_lock(void) { clip_rc = screen_rc; if (fitted) { clip_rc = view_rc; OffsetRect(&clip_rc, screen_rc.left, screen_rc.top); } }

static void gamma_front(int front);
static LRESULT CALLBACK my_proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    static int leaving;
    LRESULT r;
    if (m >= WM_MOUSEMOVE && m <= WM_MBUTTONDBLCLK && !looking)
        b = MAKELPARAM(to_game((short)LOWORD(b) - view_rc.left, cfg_w, view_rc.right - view_rc.left), to_game((short)HIWORD(b) - view_rc.top, cfg_h, view_rc.bottom - view_rc.top));
    if (m == WM_SYSCOMMAND && (a & 0xFFF0) == SC_MINIMIZE && leaving) return 0; /* stay in view when another screen is used */
    if (m == WM_ERASEBKGND) { RECT c; real_client(w, &c); FillRect((HDC)a, &c, GetStockObject(BLACK_BRUSH)); return 1; }
    if (m == WM_ACTIVATEAPP && !a) { gamma_front(0); leaving = 1; r = CallWindowProcA(game_proc, w, m, a, b); leaving = 0; return r; }
    if (m == WM_DISPLAYCHANGE) { layout(); if (!view_wnd) SetRect(&view_rc, 0, 0, screen_rc.right - screen_rc.left, screen_rc.bottom - screen_rc.top); if (!looking) menu_lock(); place(); logline("screen is now %ldx%ld", screen_rc.right - screen_rc.left, screen_rc.bottom - screen_rc.top); }
    return CallWindowProcA(game_proc, w, m, a, b);
}

static BOOL WINAPI my_clip(const RECT *r)
{
    if (!r) { looking = 0; menu_lock(); return real_clip(NULL); } /* end of a mission (0x4b3cd1) */
    clip_rc = *r; looking = r->right == 639 && r->bottom == 479;
    if (fitted) {
        if (!looking) clip_rc = view_rc;
        OffsetRect(&clip_rc, screen_rc.left, screen_rc.top);
    }
    return real_clip(&clip_rc);
}
static BOOL WINAPI my_setpos(int x, int y)
{
    if (fitted && !looking) {
        x = screen_rc.left + view_rc.left + to_screen(x - screen_rc.left, cfg_w, view_rc.right - view_rc.left);
        y = screen_rc.top + view_rc.top + to_screen(y - screen_rc.top, cfg_h, view_rc.bottom - view_rc.top);
    }
    return real_setpos(x, y);
}
static BOOL WINAPI my_client(HWND w, RECT *r)
{
    if (fitted && w == game_wnd && r) { SetRect(r, 0, 0, cfg_w, cfg_h); return TRUE; }
    return real_client(w, r);
}
static BOOL WINAPI my_move(HWND w, int x, int y, int cx, int cy, BOOL paint)
{
    if (fitted && w == game_wnd) { place(); return TRUE; }
    return real_move(w, x, y, cx, cy, paint);
}
/* The game never locks the mouse in its main menu, so there it could slip away to a second screen, and
 * Windows forgets the lock whenever another window comes to the front. So it's put back each frame. */
static void keep_mouse(void)
{
    RECT now;
    if (!game_wnd || GetForegroundWindow() != game_wnd || IsIconic(game_wnd)) return;
    if (GetClipCursor(&now) && !EqualRect(&now, &clip_rc)) real_clip(&clip_rc);
}

/* Swaps one of the Windows functions in the game's import table. */
static void *import_swap(const char *name, void *mine)
{
    uint8_t *base = (uint8_t *)GetModuleHandleA(NULL); IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    void *plain = (void *)GetProcAddress(GetModuleHandleA("user32.dll"), name);
    for (; d->Name; d++) {
        void **slot = (void **)(base + d->FirstThunk); DWORD *nm = d->OriginalFirstThunk ? (DWORD *)(base + d->OriginalFirstThunk) : NULL;
        if (_stricmp((char *)base + d->Name, "user32.dll")) continue;
        for (; *slot; slot++, nm = nm ? nm + 1 : NULL)
            if (*slot == plain || (nm && !(*nm & 0x80000000) && !strcmp((char *)base + *nm + 2, name))) { void *old = *slot; write_mem(slot, &mine, 4); return old; }
    }
    logline("%s: not found, feature left off", name);
    return plain;
}
static int patched_mouse;
static void patch_mouse(void)
{
    real_clip = (ClipCursor_t)import_swap("ClipCursor", my_clip); real_setpos = (SetCursorPos_t)import_swap("SetCursorPos", my_setpos);
    real_client = (GetClientRect_t)import_swap("GetClientRect", my_client); real_move = (MoveWindow_t)import_swap("MoveWindow", my_move);
    patched_mouse = 1;
}
typedef struct { UINT w, h; DWORD fmt; UINT count; DWORD msaa, swap; HWND hwnd; BOOL windowed; BOOL zauto; DWORD zfmt, flags; UINT hz, interval; } Params;
typedef HRESULT (WINAPI *CreateDevice_t)(void *, UINT, DWORD, HWND, DWORD, Params *, void **);

static void adjust(Params *p, HWND focus)
{
    HWND w = p->hwnd ? p->hwnd : focus; DWORD style = WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN; int same;
    logline("display: %ux%u %s, format %lu, refresh %u, interval %x", p->w, p->h, p->windowed ? "windowed" : "fullscreen", p->fmt, p->hz, p->interval);
    if (p->windowed || !w || !patched_mouse) return;
    if ((int)p->w != cfg_w || (int)p->h != cfg_h) { cfg_w = p->w; cfg_h = p->h; }
    game_wnd = w; layout(); menu_lock();
    same = screen_rc.right - screen_rc.left == cfg_w && screen_rc.bottom - screen_rc.top == cfg_h;
    if (cfg_mode != 1 && same) {
        /* the game asks for no particular refresh rate, which often means 60 Hz; keep the desktop's */
        DEVMODEA m; memset(&m, 0, sizeof m); m.dmSize = sizeof m;
        if (!p->hz && EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &m) && m.dmPelsWidth == p->w && m.dmPelsHeight == p->h && m.dmDisplayFrequency > 1) {
            p->hz = m.dmDisplayFrequency; logline("keeping the desktop's %u Hz", p->hz);
        }
        return;
    }
    fitted = 1;
    SetWindowLongA(w, GWL_STYLE, style);
    if (!game_proc) game_proc = (WNDPROC)SetWindowLongA(w, GWL_WNDPROC, (LONG)my_proc);
    if (present_wnd && !view_wnd && (view_rc.left || view_rc.top)) {
        WNDCLASSA c; memset(&c, 0, sizeof c); c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(NULL); c.lpszClassName = "BHDModPicture"; RegisterClassA(&c);
        view_wnd = CreateWindowExA(WS_EX_NOPARENTNOTIFY, "BHDModPicture", "", WS_CHILD | WS_VISIBLE | WS_DISABLED, view_rc.left, view_rc.top, view_rc.right - view_rc.left, view_rc.bottom - view_rc.top, w, NULL, c.hInstance, NULL);
    }
    if (!view_wnd) SetRect(&view_rc, 0, 0, screen_rc.right - screen_rc.left, screen_rc.bottom - screen_rc.top);
    menu_lock(); place(); SetWindowPos(w, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    if (p->fmt == 23 || p->fmt == 24 || p->fmt == 25) { p->fmt = 22; logline("16-bit color changed to 32-bit"); } /* a window has to use the desktop's color depth */
    p->windowed = TRUE; p->hz = 0; p->interval = 0; if (view_wnd) p->hwnd = view_wnd;
    if (view_wnd) RedrawWindow(w, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ERASENOW | RDW_NOCHILDREN); /* black next to a picture of another shape, not what was there before */
    logline("using a borderless window: game %dx%d, screen %ldx%ld, picture %ldx%ld at %ld,%ld", cfg_w, cfg_h, screen_rc.right - screen_rc.left, screen_rc.bottom - screen_rc.top, view_rc.right - view_rc.left, view_rc.bottom - view_rc.top, view_rc.left, view_rc.top);
}

HRESULT WINAPI game_create(void *d3d, UINT ad, DWORD type, HWND w, DWORD fl, Params *p, void **out) __asm__("_game_create");
HRESULT WINAPI game_create(void *d3d, UINT ad, DWORD type, HWND w, DWORD fl, Params *p, void **out)
{
    CreateDevice_t real = (CreateDevice_t)(*(void ***)d3d)[15];
    HRESULT r;
    adjust(p, w);
    r = real(d3d, ad, type, w, fl, p, out);
    if (r != 0 && p->hz) { logline("%u Hz not accepted (%08lx), trying the default", p->hz, r); p->hz = 0; r = real(d3d, ad, type, w, fl, p, out); }
    logline("create device: %08lx", r);
    return r;
}
/* Replaces "call [edx+3Ch] / test eax,eax" in the game, so it has to leave the same flags behind. */
extern void create_thunk(void) __asm__("_create_thunk");
void *thunk_ret __asm__("_thunk_ret");
__asm__(".text\n_create_thunk:\n popl _thunk_ret\n call _game_create\n testl %eax,%eax\n jmp *_thunk_ret\n");

/* D3D8_CreateDevice (0x5ac050) tries mixed vertex processing first, then software. */
static const short pat_create1[] = { 0x68, 0x80, 0, 0, 0, 0x51, 0x8B, 0x0D, ANY, ANY, ANY, ANY, 0x51, 0x55, 0x50, 0xFF, 0x52, 0x3C, 0x85, 0xC0 };
static const short pat_create2[] = { 0x6A, 0x20, 0x51, 0x8B, 0x0D, ANY, ANY, ANY, ANY, 0x51, 0x55, 0x50, 0xFF, 0x52, 0x3C, 0x85, 0xC0 };
static void patch_create(const short *pat, int n, const char *what)
{
    uint8_t *p = find_once(pat, n, what), c[5] = { 0xE8 }; int32_t rel;
    if (!p) return;
    p += n - 5; rel = (int32_t)((uint8_t *)create_thunk - (p + 5)); memcpy(c + 1, &rel, 4);
    write_mem(p, c, 5);
}

static void limit(void)
{
    static LARGE_INTEGER f, next; LARGE_INTEGER now; LONGLONG step, left;
    if (cfg_fps <= 0 || level) return;
    if (!f.QuadPart) { QueryPerformanceFrequency(&f); timeBeginPeriod(1); QueryPerformanceCounter(&next); }
    step = f.QuadPart / cfg_fps; next.QuadPart += step;
    QueryPerformanceCounter(&now);
    if (now.QuadPart - next.QuadPart > step) { next = now; return; } /* running late: start counting again */
    while ((left = next.QuadPart - now.QuadPart) > 0) {
        if (left * 1000 / f.QuadPart > 2) Sleep((DWORD)(left * 1000 / f.QuadPart) - 1); else YieldProcessor();
        QueryPerformanceCounter(&now);
    }
}

/* ---- pause menu ----
 * Escape used to ask "End Mission? (Y/N/R)". The game can show a clickable menu over a running mission (0x4db500, it
 * does so for the armory), so in single player the question is swapped for our own menu file, pause.mnu in exp4.pff.
 * Saving, loading, restarting and quitting go through the game's own functions. If one of them isn't found, or the
 * menu file is missing, the old question simply comes back. */
static const short P_open[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0xA1, ANY, ANY, ANY, ANY, 0x8B, 0x0D, ANY, ANY, ANY, ANY, 0x56, 0x33, 0xF6, 0x50, 0x51, 0x89, 0x35, ANY, ANY, ANY, ANY, 0x89, 0x35, ANY, ANY, ANY, ANY, 0x89, 0x35, ANY, ANY, ANY, ANY, 0x89, 0x35, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x8B, 0x55, 8, 0x52, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 0x0C, 0x85, 0xC0, 0x74, 0x25, 0x68, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0xFF, 0x55, 0x0C, 0x56, 0x68, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 0x0C, 0xC7, 5, ANY, ANY, ANY, ANY, 1, 0, 0, 0 }; /* 0x4db500, a2efd4 at +96 */
static const short P_close[] = { 0x68, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 4, 0xC7, 5, ANY, ANY, ANY, ANY, 0, 0, 0, 0, 0xE8, ANY, ANY, ANY, ANY, 0xE9, ANY, ANY, ANY, ANY }; /* 0x4db590 */
static const short P_push[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x54, 0x8B, 0x15, ANY, ANY, ANY, ANY, 0x83, 0xC9, 0xFF, 0x53, 0x56, 0x57, 0x33, 0xC0, 0x8B, 0xFA, 0xF2, 0xAE }; /* 0x4be7b0 */
static const short P_back[] = { 0x55, 0x8B, 0xEC, 0x8B, 0x0D, ANY, ANY, ANY, ANY, 0x8D, 4, 0xCD, 0, 0, 0, 0, 0x2B, 0xC1, 0x8D, 4, 0x40, 0x8D, 0x0C, 0x85, ANY, ANY, ANY, ANY }; /* 0x4be880 */
static const short P_save[] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0xA0, 0, 0, 0, 0x8B, 0x45, 8, 0x83, 0xF8, 0xFF, 0x75, 0x11, 0xA1, ANY, ANY, ANY, ANY, 0x33, 0xC9 }; /* 0x43bec0 */
static const short P_load[] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 4, 1, 0, 0, 0x8B, 0x4D, 8, 0x8B, 0x15, ANY, ANY, ANY, ANY, 0x56, 0x8D, 0x85, 0xFC, 0xFE, 0xFF, 0xFF, 0x50, 0x51, 0x68, ANY, ANY, ANY, ANY }; /* 0x43c220, 9eb9a2 at +28 */
static const short P_cmd[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x14, 0x8B, 0x0D, ANY, ANY, ANY, ANY, 0x83, 0xF9, 0x20, 0x56, 0x0F, 0x8D, ANY, ANY, ANY, ANY, 0x83, 0x3D, ANY, ANY, ANY, ANY, 1 }; /* 0x45f600 */
static const short P_hud[] = { 0x68, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 0x3C, 0xE8, ANY, ANY, ANY, ANY, 0x85, 0xC0, 0x74, 0x7D, 0x39, 0x35, ANY, ANY, ANY, ANY }; /* 0x4b6da7, aa1c88 at +24 */
static const short P_slot[] = { 0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x0C, 0x85, 0xC0, 0x56, 0x57, 0x75, 0x49, 0x8B, 0x75, 8, 0x8D, 0x86, 0x88, 1, 0, 0, 0x50, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 4, 0x83, 0xF8, 1, 0x0F, 0x85, ANY, ANY, ANY, ANY, 0x83, 0x3D, ANY, ANY, ANY, ANY, 0xFF }; /* 0x4dec00, a2f2c4 at +41 */
static const short P_esc[] = { 0x8B, 0xE5, 0x5D, 0xC3, 0x39, 0x1D, ANY, ANY, ANY, ANY, 0x75, 0x0C, 0x39, 0x1D, ANY, ANY, ANY, ANY, 0x0F, 0x85, ANY, ANY, ANY, ANY, 0x39, 0x1D, ANY, ANY, ANY, ANY, 0x0F, 0x85, ANY, ANY, ANY, ANY, 0x39, 0x1D, ANY, ANY, ANY, ANY, 0x0F, 0x85, ANY, ANY, ANY, ANY, 0x39, 0x1D, ANY, ANY, ANY, ANY, 0x74, 0x0D, 0x5F, 0x5E, 0x89, 0x1D, ANY, ANY, ANY, ANY, 0x5B, 0x8B, 0xE5, 0x5D, 0xC3, 0x39, 0x1D, ANY, ANY, ANY, ANY }; /* 0x4606ec, 9ebbc8 at +6, 9ed150 at +14, 7c0cfc at +26, 7c0d00 at +38, 9ed0e4 at +71 */
static const short P_flush[] = { 0x57, 0xE8, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x33, 0xC0, 0xB9, 1, 1, 0, 0, 0xBF, ANY, ANY, ANY, ANY, 0xC7, 5, ANY, ANY, ANY, ANY, 0, 0, 0, 0 }; /* 0x461f70 */
static const short P_exit[] = { 0x39, 0x3D, ANY, ANY, ANY, ANY, 0x74, 0x11, 0x57, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 4, 0x5F, 0xB8, 1, 0, 0, 0, 0x5E }; /* 0x4b4168, 955530 at +2 */
static const short P_lgi[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x24, 0x53, 0x56, 0x57, 0x68, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x8B, 0xD0, 0x33, 0xC0, 0x33, 0xDB, 0x83, 0xC4, 4, 0x3B, 0xD3, 0xB9, 0xCB, 1, 0, 0, 0xBF, ANY, ANY, ANY, ANY, 0xF3, 0xAB, 0x74, 0x26, 0x39, 0x1D, ANY, ANY, ANY, ANY }; /* 0x4de900, a390c0 at +46 */
typedef struct { char name[32]; void *fn; int click; } Action; /* click: what the function gets when the button is pressed; 0 means "every frame" */
typedef void (__cdecl *fn0)(void); typedef void (__cdecl *fn1)(const void *); typedef int (__cdecl *fn2)(const char *, void *);
typedef void (__cdecl *fnbtn)(uint8_t *, int);
static struct { fn2 open, scr, save; fn1 bind, end, push, back, hud, load; fn0 close, fix, flush; int (__cdecl *cmd)(int, int, int, int, int);
    int *asked, *paused, *stepped, *multi, *over, *exit_, *title, *shown, *slot; char **selected; const char *mission; const Action *table; } P;
static int pause_on, pause_want, pause_wait, pause_do, pause_armed, pause_broken, pause_calm, fresh_mission; static char pause_scr[32]; static uint8_t no_button[2048], fake_mission[2048];
enum { DO_NOTHING, DO_RESUME, DO_SAVE, DO_LOAD, DO_OPTIONS, DO_RESTART, DO_QUIT, DO_EXIT };

static void *after(uint8_t *p, int at) { return p + at + 5 + *(int32_t *)(p + at + 1); } /* where a call goes */
static void *jump_to(uint8_t *p, int n, void *mine) /* our function first; returns a way to the original */
{
    uint8_t *t = VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE), j[16]; int32_t rel;
    memcpy(t, p, n); t[n] = 0xE9; rel = (int32_t)(p + n - (t + n + 5)); memcpy(t + n + 1, &rel, 4);
    memset(j, 0x90, sizeof j); j[0] = 0xE9; rel = (int32_t)((uint8_t *)mine - (p + 5)); memcpy(j + 1, &rel, 4); write_mem(p, j, n);
    return t;
}
static void pause_go(const char *n) { P.end(pause_scr); snprintf(pause_scr, sizeof pause_scr, "%s", n); pause_armed = 0; P.scr(pause_scr, 0); P.fix(); }
static void __cdecl my_push(const char *n) { if (pause_on) pause_go(n); else P.push(n); }
static void __cdecl my_back(const char *n) { if (pause_on) pause_go("Startup"); else P.back(n); }
static void game_action(const char *name) { const Action *a = P.table; for (; a->name[0]; a++) if (!_stricmp(a->name, name)) { ((fnbtn)a->fn)(no_button, 1); return; } }

static void __cdecl act_title(uint8_t *b, int click) { if (!click) strcpy((char *)b + 488, "Game Paused"); }
static void __cdecl act_button(uint8_t *b, int click)
{
    static const char *const text[] = { "", "Resume", "Save Game", "Load Game", "Options", "Restart Mission", "Quit Mission", "Exit Game" };
    int a = atoi((char *)b + 392);
    if (a < DO_RESUME || a > DO_EXIT) return;
    if (!click) { strcpy((char *)b + 488, pause_armed == a ? "Sure? Click Again" : text[a]); return; }
    if (click != 1 || pause_do) return;
    if (a == DO_OPTIONS) { pause_go("OPT_Video"); return; }
    if (a == DO_LOAD) { pause_go("LoadGame_SP"); return; }
    if (a >= DO_RESTART && pause_armed != a) { pause_armed = a; return; } /* these lose your progress, so they ask once */
    pause_do = a;
}
/* Settings that can be changed during a mission if their part of the game was found; otherwise shown greyed. */
static void live_settings(void); static int live_ok(int what); static void live_diff(void);
static void ro(const char *name, int what, uint8_t *b, int click)
{
    const Action *a = P.table; int ok = live_ok(what);
    if (click && !ok) return;
    for (; a->name[0]; a++) if (!_stricmp(a->name, name)) { ((fnbtn)a->fn)(b, click); break; }
    if (!ok) *(int *)(b + 784) = 3;
    else if (click && what == 3) live_diff();
}
static void __cdecl ro_terrain(uint8_t *b, int c) { ro("CB_TerrainDetail", 0, b, c); }
static void __cdecl ro_texture(uint8_t *b, int c) { ro("CB_TextureQuality", 1, b, c); }
static void __cdecl ro_water(uint8_t *b, int c) { ro("CB_WaterQuality", 2, b, c); }
static void __cdecl ro_diff(uint8_t *b, int c) { ro("difficulty", 3, b, c); }
static void sound_hold(int hold);
static void __cdecl act_fixed(uint8_t *b, int click) /* settings that can't change while a mission runs */
{
    if (click) return;
    *(int *)(b + 784) = 3;
    if (!_stricmp((char *)b, "bOPT_RESO")) sprintf((char *)b + 488, "%dx%d", cfg_w, cfg_h); else strcpy((char *)b + 488, _stricmp((char *)b, "bOPT_FSAA") ? "32" : "Off");
}
static void __cdecl act_load(uint8_t *b, int click)
{
    if (!click) { int *st = (int *)(b + 784); if (atoi((char *)b + 392) == 1) { if (*P.slot == -1) *st = 3; else if (*st == 3) *st = 0; } return; }
    if (*P.slot != -1 && !pause_do) pause_do = DO_LOAD;
}
static const Action pause_table[] = { { "pause_title", act_title, 1 }, { "pause_button", act_button, 1 }, { "pause_load", act_load, 1 }, { "pause_fixed", act_fixed, 1 },
    { "ro_terrain", ro_terrain, 1 }, { "ro_texture", ro_texture, 1 }, { "ro_water", ro_water, 1 }, { "ro_diff", ro_diff, 1 }, { "", NULL, 0 } };
static int __cdecl pause_bind(void) { P.bind(pause_table); return 0; }

static void __cdecl my_hud(void *screen)
{
    if (fresh_mission) live_settings(); /* the first picture of a mission */
    if (pause_on) return;
    if (pause_calm) { pause_calm--; if (!*P.multi && !*P.over) *P.asked = 0; } /* the Escape that closed the menu isn't a new question */
    if (*P.asked && !*P.multi && !*P.over && !pause_broken) { *P.asked = 0; pause_want = 1; return; }
    P.hud(screen);
}
static void pause_close(void) { if (strcmp(pause_scr, "Startup")) pause_go("Startup"); live_settings(); sound_hold(0); pause_on = 0; pause_calm = 5; P.close(); P.flush(); P.flush(); *P.paused = 0; } /* forgets waiting keys; the second time also the way the mouse went in the menu */
static void pause_tick(void)
{
    static int down, fresh; int v, was = down, tap = 0;
    if (!P.open) return;
    /* Escape works when it is let go: the game looks at the key too, and would open the menu again while it's down */
    v = GetAsyncKeyState(VK_ESCAPE); if (GetForegroundWindow() != game_wnd) v = 0;
    down = (v & 0x8000) != 0; if (!was && (v & 0x8001)) fresh = 1; if (!down && fresh) { fresh = 0; tap = 1; }
    if (pause_want) {
        pause_want = 0; pause_do = pause_armed = 0; *P.paused = 1; *P.title = 0; strcpy(pause_scr, "Startup"); fresh = 0;
        if (!*P.selected) { memcpy(fake_mission, P.mission, 32); *P.selected = (char *)fake_mission; }
        P.open("pause.mnu", pause_bind);
        if (*P.shown) { pause_on = 1; sound_hold(1); } else { pause_broken = 1; *P.paused = 0; *P.asked = 1; logline("pause.mnu didn't open, using the game's own question"); }
        return;
    }
    if (pause_wait) { /* a moment after the menu is gone, so it isn't in the picture of the saved game */
        if (--pause_wait) return;
        if (pause_do == DO_SAVE) P.save((const char *)-1, "Saved Game");
        else if (pause_do == DO_LOAD) ((void (__cdecl *)(int))P.load)(*P.slot);
        else if (pause_do == DO_RESTART) P.cmd(13, 0, 0, 0, 0);
        else if (pause_do == DO_QUIT) P.cmd(3, 0, 0, 0, 0);
        else if (pause_do == DO_EXIT) *P.exit_ = 1;
        pause_do = 0; return;
    }
    if (!pause_on) return;
    if (!*P.shown) { sound_hold(0); pause_on = 0; *P.paused = 0; return; }
    live_settings();
    if (tap && !pause_do) {
        if (!strcmp(pause_scr, "Startup")) pause_do = DO_RESUME;
        else if (!strcmp(pause_scr, "LoadGame_SP")) pause_go("Startup");
        else if (strcmp(pause_scr, "OPT_Remap")) game_action("menus_Back"); /* while remapping, Escape belongs to that screen */
    }
    if (pause_do) { int slot = *P.slot; pause_close(); *P.slot = slot; if (pause_do == DO_RESUME) pause_do = 0; else pause_wait = pause_do == DO_SAVE ? 4 : 1; }
}
#define FIND(n) uint8_t *n = find_once(P_##n, sizeof P_##n / sizeof *P_##n, "pause menu: " #n)
#define AT(p, o) (*(void **)((p) + (o)))
static void patch_pause(void)
{
    int32_t rel; void *t; FIND(open); FIND(close); FIND(push); FIND(back); FIND(save); FIND(load); FIND(cmd); FIND(hud); FIND(slot); FIND(esc); FIND(exit); FIND(lgi); FIND(flush);
    if (!open || !close || !push || !back || !save || !load || !cmd || !hud || !slot || !esc || !exit || !lgi || !flush) { logline("pause menu left off"); return; }
    P.close = (fn0)close; P.flush = (fn0)flush; P.save = (fn2)save; P.load = (fn1)load; P.cmd = (void *)cmd; P.table = AT(open, 68); P.bind = after(open, 72); P.shown = AT(open, 96);
    P.end = after(back, 29); P.scr = after(back, 75); P.fix = after(back, 83); P.mission = AT(load, 28); P.title = AT(hud, 24); P.slot = AT(slot, 41); P.selected = AT(lgi, 46);
    P.multi = AT(esc, 6); P.over = AT(esc, 14); P.paused = AT(esc, 26); P.stepped = AT(esc, 38); P.asked = AT(esc, 71); P.exit_ = AT(exit, 2); P.hud = after(hud, 5);
    P.push = jump_to(push, 6, my_push); P.back = jump_to(back, 9, my_back);
    rel = (int32_t)((uint8_t *)my_hud - (hud + 10)); write_mem(hud + 6, &rel, 4); t = open; P.open = t;
    logline("pause menu ready");
}

/* ---- new or old weapons ----
 * exp4.pff and exp3.pff are searched before the game's own files, so a weapon file in them wins. Every .dds, .mdt and .3di in there is a
 * new weapon part (the menus use other kinds). For the old weapons their names are changed in the list the game keeps in
 * memory (last letter to '!', which keeps the list in order for the game's binary search, 0x568c10), so the game goes on
 * to its own files. All models are thrown away when a mission loads (0x5147b0), so the choice counts from the next one. */
static const short P_slots[] = { 0x8B, 0x44, 0x24, 4, 0x85, 0xC0, 0x7C, 0x35, 0x83, 0xF8, 0x0F, 0x7F, 0x30, 0x8B, 0x4C, 0x24, 8, 0x89, 0x0C, 0x85, ANY, ANY, ANY, ANY }; /* 0x5610a0, f5ef60 at +20 */
static const short P_bind[] = { 0x56, 0x8B, 0x74, 0x24, 8, 0x56, 0xE8, ANY, ANY, ANY, ANY, 0x56, 0xE8, ANY, ANY, ANY, ANY, 0x56, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 0x0C }; /* 0x56ba40 */
static const short P_pffopen[] = { 0x53, 0x55, 0x8B, 0x6C, 0x24, 0x0C, 0x56, 0x57, 0x55, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 4, 0x85, 0xC0, 0x75, 5, 0x5F, 0x5E, 0x5D, 0x5B, 0xC3, 0x68, ANY, ANY, ANY, ANY, 0x68, 0xBC, 0, 0, 0, 0xE8 }; /* 0x568a50 */
static uint8_t *(__cdecl *pff_open)(const char *); static void (__cdecl *pff_set)(int, void *);
static int lite; /* started by the Lite launcher: the sharp menus, resolution, field of view and frame limit, and nothing else new. The settings of the full version stay in the file for later */
static uint8_t ***pff_slots; static fn1 real_bind; static int weapons_new = 1, hd_on; static char ini_path[MAX_PATH + 16];
static int is_file(const char *e, const char *n) { return !_strnicmp(e + 16, n, 16); } /* 36 bytes each, name of at most 16 at +16 */
/* hd1.pff ... hd9.pff: our own sharper pictures. The game has places for 16 archives and uses 1 to 6. It asks for some of those by their
 * number: the missions come from 5 (localres.pff) and 4 (Team Sabre), the smoke from the first 7. So those keep their places and ours go
 * behind them, the highest number first. The game takes the first file it finds, so only_newest() hides the older ones with that name. */
static void more_archives(void)
{
    static int done; int k, s = 7, n = 0; char name[16];
    if (done || !pff_slots || !pff_open || !hd_on) return; done = 1;
    for (k = 9; k >= 1; k--) {
        uint8_t *a; sprintf(name, "hd%d.pff", k); if (GetFileAttributesA(name) == INVALID_FILE_ATTRIBUTES) continue;
        while (s < 16 && pff_slots[s]) s++; if (s > 15) { logline("no room for %s", name); break; }
        if (!(a = pff_open(name))) { logline("%s could not be opened", name); continue; }
        pff_set(s, a); n++; logline("%s: %d pictures", name, *(int *)(a + 0x8c) - 1);
    }
    if (n) for (k = 0; k < 16; k++) if (pff_slots[k]) logline("archive %d: %.40s", k, (char *)pff_slots[k] + 4);
}
static void only_newest(void)
{
    int h, i, k, s, hidden = 0; static int said = -1;
    for (h = 7; pff_slots && h < 16; h++) {
        uint8_t *a = (uint8_t *)pff_slots[h], *o; char *e, *x, *y; if (!a || !(e = *(char **)(a + 0x98))) continue;
        for (i = 0; i < *(int *)(a + 0x8c); i++) {
            char *dot = memchr(x = e + i * 36 + 16, '.', 13); if (!dot || _strnicmp(dot, ".DDS", 4)) continue;
            for (s = 0; s < 16; s++) if ((s < 7 || s > h) && (o = (uint8_t *)pff_slots[s]) && (y = *(char **)(o + 0x98)))
                for (k = *(int *)(o + 0x8c), y += 16; k > 0; k--, y += 36) if ((*y | 32) == (*x | 32) && !_strnicmp(x, y, 16)) { y[dot - x + 3] = '!'; hidden++; break; }
        }
    }
    if (hidden != said) { said = hidden; logline("older versions of the same picture out of sight: %d", hidden); }
}
static void weapons_apply(void)
{
    static const char kinds[4][5] = { ".DDS", ".MDT", ".3DI", ".TGA" }; int s, i, k, n, count = 0, sharp = 0;
    for (s = 0; pff_slots && s < 16; s++) {
        uint8_t *a = (uint8_t *)pff_slots[s]; char *e;
        if (!a || !(e = *(char **)(a + 0x98)) || (n = *(int *)(a + 0x8c)) <= 0) continue;
        for (i = 0; i < n && !is_file(e + i * 36, "PAUSE.MNU") && !is_file(e + i * 36, "WEAPONS.MNU"); i++) ;
        int on = weapons_new, *c = &count;
        if (i == n) { /* exp2.pff and exp1.pff: the sharper pictures of the world and the ground. They belong to the new graphics, so they come and go with it */
            for (i = 0; i < n && !is_file(e + i * 36, "HDTEX.MNU"); i++) ;
            if (i == n) continue; /* not our file: exp4.pff has the menus, exp3.pff the weapons */
            on = hd_on; c = &sharp;
        }
        for (i = 0; i < n; i++) {
            char *name = e + i * 36 + 16, *dot = memchr(name, '.', 13);
            for (k = 0; dot && k < (c == &sharp ? 4 : 3); k++) if (!_strnicmp(dot, kinds[k], 3) && (dot[3] == '!' || toupper((unsigned char)dot[3]) == kinds[k][3])) { dot[3] = on ? kinds[k][3] : '!'; ++*c; break; }
        }
    }
    if (hd_on) only_newest();
    { static int said = -1; if (sharp && said != hd_on) { said = hd_on; logline("sharper pictures: %s, %d files", hd_on ? "on" : "off", sharp); } }
    { static int said = -1; if (said == weapons_new) return; said = weapons_new; }
    logline("weapons: %s, %d files", weapons_new ? "new" : "old", count);
}
static void __cdecl act_weapons(uint8_t *b, int click)
{
    int *state = (int *)(b + 784);
    if (!click) { if (pause_on || lite) *state = 3; else if (*state == 3) *state = 0; if (!strcmp((char *)b + 392, "0")) strcpy((char *)b + 488, weapons_new ? "New Weapons" : "Nostalgia Weapons"); return; }
    if (click != 1 || pause_on || lite) return; /* can't change while a mission is running */
    weapons_new = !weapons_new; WritePrivateProfileStringA("Weapons", "New", weapons_new ? "1" : "0", ini_path); weapons_apply();
}
static const Action weapons_table[] = { { "bhd_weapons", act_weapons, 1 }, { "", NULL, 0 } };
static void __cdecl my_bind(const void *table)
{
    real_bind(table);
    if (table == weapons_table || table == pause_table) return;
    real_bind(weapons_table); more_archives(); weapons_apply();
}
static void patch_weapons(void)
{
    FIND(slots); FIND(bind); FIND(pffopen);
    if (!slots || !bind) { logline("weapon choice left off"); return; }
    pff_slots = AT(slots, 20); pff_set = (void *)slots; pff_open = (void *)pffopen; real_bind = jump_to(bind, 5, my_bind);
}

/* ---- settings, sound and gamma during a mission ----
 * The game copies its settings when a mission loads (0x4da300) and looks at that copy from then on, so a change in the
 * pause menu did nothing until the next mission. Some also decide what gets built while loading. So a mission is loaded
 * with everything built (shadows, large ground tiles, both kinds of water, sharp textures), and the level that was
 * chosen is set when it starts to play and again after each change. */
static const short P_mixer[] = { 0xA1, ANY, ANY, ANY, ANY, 0x56, 0x33, 0xF6, 0x3B, 0xC6, 0x89, 0x35, ANY, ANY, ANY, ANY, 0x74, 0x17, 0x8B, 8, 0x50, 0xFF, 0x51, 0x48, 0xA1, ANY, ANY, ANY, ANY, 0x8B, 0x10, 0x50, 0xFF, 0x52, 8, 0x89, 0x35, ANY, ANY, ANY, ANY, 0xA1, ANY, ANY, ANY, ANY, 0x3B, 0xC6 }; /* 0x56a020, e8d354 at +1, e8d358 at +12 */
static const short P_copy[] = { 0xB9, 10, 0, 0, 0, 0xBE, ANY, ANY, ANY, ANY, 0xBF, ANY, ANY, ANY, ANY, 0xF3, 0xA5 }; /* 0x4da39b: the ten settings; the code around it differs per version of the game */
static const short P_free[] = { 0x8B, 0x0D, ANY, ANY, ANY, ANY, 0xA1, ANY, ANY, ANY, ANY, 0x53, 0x57, 0x33, 0xFF, 0x33, 0xDB, 0x3B, 0xCF, 0x7E, 0x79, 0x55, 0x56, 0x8D, 0x68, 0x24, 0x8B, 0x75, 0, 0x8B, 0x46, 0x30, 0x83, 0xF8, 1, 0x75, 0x19, 0x39, 0x7E, 0x4C, 0x76, 0x14, 0x8B, 0x46, 0x48, 0x50, 0xE8, ANY, ANY, ANY, ANY }; /* 0x5728c0 */
static const short P_gamma[] = { 0x81, 0xEC, 8, 5, 0, 0, 0xD9, 0x84, 0x24, 0x0C, 5, 0, 0, 0x8B, 0x84, 0x24, 0x0C, 5, 0, 0, 0x56, 0x57, 0x8D, 0x4C, 0x24, 0x10, 0x83, 0xEC, 8, 0xC7, 0x44, 0x24, 0x10, 0, 0, 0, 0, 0xA3, ANY, ANY, ANY, ANY, 0xDD, 0x1C, 0x24, 0x68, ANY, ANY, ANY, ANY, 0x51, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 0x10, 0x8D, 0x54, 0x24, 0x10, 0xB9, ANY, ANY, ANY, ANY, 0x52, 0xE8, ANY, ANY, ANY, ANY, 0x33, 0xF6, 0x8D, 0xBC, 0x24, 0x10, 1, 0, 0, 0x89, 0x74, 0x24, 0x0C, 0xDB, 0x44, 0x24, 0x0C, 0xD9, 0x84, 0x24, 0x14, 5, 0, 0, 0xE8, ANY, ANY, ANY, ANY, 0xD8, 0x54, 0x24, 8, 0xD9, 0x17, 0xDF, 0xE0, 0xF6, 0xC4, 0x41, 0x75, 6, 0xD9, 0x5C, 0x24, 8, 0xEB, 2, 0xDD, 0xD8, 0x46, 0x83, 0xC7, 4, 0x81, 0xFE, 0, 1, 0, 0, 0x89, 0x74, 0x24, 0x0C, 0x7C, 0xCB, 0xD9, 5, ANY, ANY, ANY, ANY, 0xD8, 0x74, 0x24, 8, 0xBE, ANY, ANY, ANY, ANY, 0x8D, 0xBC, 0x24, 0x10, 1, 0, 0, 0xD9, 0xC0, 0xD8, 0x0F, 0xE8, ANY, ANY, ANY, ANY, 0x3D, 0xFF, 0xFF, 0, 0, 0x7E, 5, 0xB8, 0xFF, 0xFF, 0, 0, 0x66, 0x89, 0x86, 0, 0xFE, 0xFF, 0xFF, 0x66, 0x89, 6, 0x66, 0x89, 0x86, 0, 2, 0, 0, 0x83, 0xC6, 2, 0x83, 0xC7, 4, 0x81, 0xFE, ANY, ANY, ANY, ANY, 0x7C, 0xCC, 0xA1, ANY, ANY, ANY, ANY, 0x68, ANY, ANY, ANY, ANY }; /* 0x5a7270, e8e170 at +220 */
static const short P_pcx[] = { 0x55, 0x8B, 0xEC, 0xB8, 0x60, 0x1C, 0, 0, 0xE8, ANY, ANY, ANY, ANY, 0x53, 0x56, 0x8B, 0x75, 0x0C, 0x57, 0x56, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 4, 0x85, 0xC0, 0x75, 0x0C, 0x5F, 0x5E, 0xB8, 1, 0, 0, 0, 0x5B, 0x8B, 0xE5, 0x5D, 0xC3, 0x56, 0xE8, ANY, ANY, ANY, ANY, 0x56, 0x89, 0x45, 0xEC, 0xE8, ANY, ANY, ANY, ANY, 0x8D, 0x45, 0xA0, 0x6A, 0x46, 0x50, 0xE8, ANY, ANY, ANY, ANY, 0x8B, 0x5D, 8, 0x8B, 0x43, 0x28, 0x33, 0xFF, 0x83, 0xC4, 0x10, 0x3B, 0xC7, 0x74, 0x0C, 0x50, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 4, 0x89, 0x7B, 0x28, 0x80, 0x7D, 0xA3, 8, 0x74, 0x11, 0xE8, ANY, ANY, ANY, ANY, 0x5F, 0x5E, 0xB8, 3, 0, 0, 0, 0x5B, 0x8B, 0xE5, 0x5D, 0xC3, 0x8B, 0x55, 0xA4, 0x8B, 0x4D, 0xA8, 0x8B, 0x45, 0xA6, 0x2B, 0xCA, 0x8B, 0x55, 0xAA, 0x2B, 0xD0, 0x8D, 0x42, 1, 0x41, 0x66, 0x89, 0x43, 0x22, 0x66, 0x89, 0x4B, 0x20, 0x0F, 0xBF, 0xC0, 0x0F, 0xBF, 0xC9, 0x0F, 0xAF, 0xC1, 0x57, 0x8D, 0x14, 0x85, 0, 0, 0, 0, 0x6A, 0x20, 0x52, 0x89, 0x43, 0x10, 0x89, 0x7B, 0x14, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 0x0C, 0x3B, 0xC7, 0x89, 0x43, 0x28, 0x75, 0x11, 0xE8, ANY, ANY, ANY, ANY, 0x5F, 0x5E, 0xB8, 2, 0, 0, 0, 0x5B, 0x8B, 0xE5, 0x5D, 0xC3, 0x80, 0x7D, 0xE1, 3, 0x0F, 0x85, ANY, ANY, ANY, ANY, 0x57, 0x68, 0x80, 0, 0, 0, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 8 }; /* 0x4e92c0 */
static const short P_leave[] = { 0x56, 0xE8, ANY, ANY, ANY, ANY, 0xB9, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x68, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY }; /* 0x4b39f0 */
static const short P_terrain[] = { 0x55, 0x8B, 0xEC, 0xD9, 0x45, 8, 0xD8, 0x15, ANY, ANY, ANY, ANY, 0xDF, 0xE0, 0xF6, 0xC4, 1, 0x74, 0x0A, 0xDD, 0xD8, 0xD9, 5, ANY, ANY, ANY, ANY, 0xEB, 0x15, 0xD8, 0x15, ANY, ANY, ANY, ANY, 0xDF, 0xE0, 0xF6, 0xC4, 0x41, 0x75, 8, 0xDD, 0xD8, 0xD9, 5, ANY, ANY, ANY, ANY, 0x8B, 0x45, 0x0C, 0xD9, 0x15, ANY, ANY, ANY, ANY, 0xD8, 0x0D, ANY, ANY, ANY, ANY, 0x8B, 0x4D, 0x14, 0x8B, 0x55, 0x10, 0xA3, ANY, ANY, ANY, ANY, 0xD8, 5, ANY, ANY, ANY, ANY, 0x89, 0x0D, ANY, ANY, ANY, ANY, 0x89, 0x15, ANY, ANY, ANY, ANY, 0xD9, 0x1D, ANY, ANY, ANY, ANY, 0x5D, 0xC3, 0x90, 0x90 }; /* 0x53b220, 64c610 at +90 */
static const short P_tiles[] = { 0xE8, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xCA, 0xFF, 0xB8, ANY, ANY, ANY, ANY, 0x33, 0xC9, 0x89, 0x50, 4, 0x89, 0x10, 0x89, 0x48, 0x10, 0x83, 0xC0, 0x18, 0x3D, ANY, ANY, ANY, ANY, 0x7C, 0xEE, 0xC3 }; /* 0x53b800, e6ecf0 at +14 */
static const short P_spawn[] = { 0x8B, 0x0D, ANY, ANY, ANY, ANY, 0x85, 0xC9, 0x5F, 0x0F, 0x8E, ANY, ANY, ANY, ANY, 0x83, 0x78, 0x38, 3, 0x75, 0x43, 0x66, 0x83, 0xBB, 0x5A, 1, 0, 0, 0 }; /* 0x415b23, 9ebb04 at +2 */
static const short P_texflag[] = { 0x55, 0x8B, 0xEC, 0x8B, 0x45, 8, 0x83, 0xF8, 2, 0x75, 0x0C, 0xC7, 5, ANY, ANY, ANY, ANY, 0, 0, 2, 0, 0x5D, 0xC3, 0x33, 0xC9, 0x83, 0xF8, 1, 0x0F, 0x95, 0xC1 }; /* 0x514780, cffbac at +13 */
static const short P_texlist[] = { 0x53, 0x55, 0x56, 0x57, 0x8B, 0x3D, ANY, ANY, ANY, ANY, 0x85, 0xFF, 0x74, 0x41, 0x8B, 0x6C, 0x24, 0x14, 0x8B, 0xF5, 0x8D, 0x4F, 0x28, 0x8A, 1 }; /* 0x5b48a0, ec70e4 at +6 */
static const short P_water[] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x64, 5, 0, 0, 0x6A, 2, 0xE8, ANY, ANY, ANY, ANY, 0xA3, ANY, ANY, ANY, ANY, 0xA1, ANY, ANY, ANY, ANY }; /* 0x51a770, 9ebb00 at +22 */
static const short P_waterset[] = { 0xA1, ANY, ANY, ANY, ANY, 0x8B, 0x0D, ANY, ANY, ANY, ANY, 0x6A, 7, 0x68, 0x5B, 6, 2, 1, 0x50, 0x51, 0xE8, ANY, ANY, ANY, ANY, 0x8B, 0x15, ANY, ANY, ANY, ANY, 0x6A, 7, 0x68, 0, 6, 2, 1, 0xA3, ANY, ANY, ANY, ANY, 0xA1, ANY, ANY, ANY, ANY, 0x52, 0x50, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 0x20, 0x68, 0x22, 2, 0, 0, 0x6A, 0, 0xA3, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY }; /* 0x51aaf5, d901d4 at +1, d901f8 at +7, d901ec at +39, d901f0 at +66 */
static struct { int *cfg, *now, *cfg_sfx, *sfx, *cfg_dlg, *dlg; } L; static fn0 real_leave, real_water;
enum { S_TERRAIN, S_OBJECT, S_TEXTURE, S_WATER, S_SHADOW, S_PARTICLE, S_AA, S_FOLIAGE, S_ROTORWASH }; /* order from cfg_terrain_detail on */
static struct { void (__cdecl *ground)(float, int, int, int); int *ground_shadow, *tiles; int shadows; /* ground and shadows */
    void *(__cdecl *mat)(void *, void *, int, int); void **a, **b, **t1, **t2, *low[2], *high[2]; int water; /* water: 0 not ready, else the highest level */
    uint8_t **tex; int *tex_flags; int tex_level; int **player, diff_at, *diff; } G;
#define TEX_MARK 0x400000 /* a flag the game doesn't use: marks the textures that Texture Quality is about, not fonts and menus */

__attribute__((used)) static void __cdecl my_copy(void) __asm__("_my_copy");
__attribute__((used)) static void __cdecl my_copy(void)
{
    memcpy(L.now, L.cfg, 40); fresh_mission = 1;
    if (G.shadows && L.now[S_SHADOW] < 1) L.now[S_SHADOW] = 1; /* memory for shadows is only made above 0; 1 to 3 need the same */
    if (G.ground) L.now[S_TERRAIN] = 3;
}
static void __cdecl my_leave(void) /* end of a mission, also before a restart, which doesn't copy the settings again */
{
    if (L.now && G.shadows && L.now[S_SHADOW] < 1) L.now[S_SHADOW] = 1; /* so the game also frees them */
    if (L.now && G.ground) L.now[S_TERRAIN] = 3;
    fresh_mission = 1; G.water = 0; real_leave();
}
/* Level 3 water uses other materials than 1 and 2 (0x51a770). Both pairs are made, and changing swaps them. */
static void __cdecl my_water(void)
{
    L.now[S_WATER] = 3; real_water(); G.water = L.now[S_WATER]; /* the game makes it 2 if the video card can't do 3 */
    G.high[0] = *G.a; G.high[1] = *G.b;
    if (G.water == 3) { G.low[0] = G.mat(*G.t1, *G.t2, 0x102065B, 7); G.low[1] = G.mat(*G.t1, *G.t2, 0x1020600, 7); if (!G.low[0] || !G.low[1]) G.water = 0; }
}
/* Texture Quality used to leave out the sharpest sizes while loading. Direct3D can do the same afterwards with SetLOD. */
static void __cdecl my_texflag(int level) { (void)level; *G.tex_flags = TEX_MARK; }
static void textures(int level)
{
    uint8_t *t; int n = 0;
    for (t = *G.tex; t && n < 50000; t = *(uint8_t **)(t + 0x6c), n++) {
        void **d = *(void ***)(t + 8); DWORD most;
        if (!d || !(*(int *)(t + 0x18) & TEX_MARK)) continue;
        most = ((DWORD (WINAPI *)(void *))(*(void ***)d)[13])(d);
        ((DWORD (WINAPI *)(void *, DWORD))(*(void ***)d)[11])(d, most > (DWORD)level ? (DWORD)level : most ? most - 1 : 0);
    }
    G.tex_level = level;
}
static int within(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void live_settings(void)
{
    int t, s, w, *n = L.now, i;
    if (!n) return;
    n[S_OBJECT] = L.cfg[S_OBJECT]; n[S_PARTICLE] = L.cfg[S_PARTICLE]; n[S_ROTORWASH] = L.cfg[S_ROTORWASH];
    if (L.sfx) { *L.sfx = *L.cfg_sfx; *L.dlg = *L.cfg_dlg; }
    s = G.shadows ? within(L.cfg[S_SHADOW], 0, 3) : n[S_SHADOW]; t = within(L.cfg[S_TERRAIN], 0, 3);
    if (G.ground && (t != n[S_TERRAIN] || s != *G.ground_shadow)) {
        int again = !s != !*G.ground_shadow;
        G.ground((t + 1) * .33f, t >= 2, s, !L.cfg[S_FOLIAGE] ? 0 : t >= 2 ? 2 : 1); n[S_TERRAIN] = t;
        for (i = 0; again && G.tiles && i < 72; i++) { G.tiles[i * 6] = G.tiles[i * 6 + 1] = -1; G.tiles[i * 6 + 4] = 0; } /* shadows of buildings are part of the ground: paint it again (0x53b800) */
    }
    n[S_SHADOW] = s;
    w = within(L.cfg[S_WATER], 1, G.water);
    if (G.water && w != n[S_WATER]) { if (G.water == 3) { *G.a = w == 3 ? G.high[0] : G.low[0]; *G.b = w == 3 ? G.high[1] : G.low[1]; } n[S_WATER] = w; }
    t = within(L.cfg[S_TEXTURE], 0, 2);
    if (G.tex && (t != G.tex_level || fresh_mission || (t && !(frames & 127)))) textures(t); /* the game also loads textures while playing */
    fresh_mission = 0;
}
/* The game mixes every sound itself into one looping DirectSound buffer (0x56a020 closes it). Stopping that buffer holds
 * voices, effects and music exactly where they are. */
static void ***snd_buffer; static int *snd_on, snd_held;
static void sound_hold(int hold)
{
    void **b = snd_buffer ? *snd_buffer : NULL;
    if (!b || hold == snd_held) return;
    if (hold) { if (!*snd_on) return; *snd_on = 0; ((HRESULT (WINAPI *)(void *))(*(void ***)b)[18])(b); }
    else { ((HRESULT (WINAPI *)(void *, DWORD, DWORD, DWORD))(*(void ***)b)[12])(b, 0, 0, 1); *snd_on = 1; }
    snd_held = hold;
}
/* Direct3D only changes gamma in real fullscreen. In our window the same table goes to the screen itself, and the
 * screen gets its own back whenever another window is in front or the game ends. */
typedef void (__cdecl *Gamma_t)(float); static Gamma_t real_gamma; static WORD *gamma_table, gamma_own[768]; static int gamma_want, gamma_set, gamma_have;
static void gamma_to(WORD *t)
{
    MONITORINFOEXA m; HDC d; memset(&m, 0, sizeof m); m.cbSize = sizeof m;
    if (!GetMonitorInfoA(MonitorFromWindow(game_wnd, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&m) || !(d = CreateDCA("DISPLAY", m.szDevice, NULL, NULL))) return;
    if (!gamma_have) { gamma_have = GetDeviceGammaRamp(d, gamma_own) ? 1 : -1; if (gamma_have < 0) logline("this screen doesn't take a gamma setting"); }
    if (gamma_have > 0 && !SetDeviceGammaRamp(d, t) && t != gamma_own) { gamma_have = -1; logline("Windows refused the gamma setting"); }
    DeleteDC(d);
}
static void gamma_front(int front) /* called every frame, only does something when it has to */
{
    if (!fitted || !gamma_table || gamma_have < 0) return;
    if (front && gamma_want && *gamma_table != gamma_table[255]) { gamma_want = 0; gamma_set = 1; gamma_to(gamma_table); }
    else if (!front && gamma_set) { gamma_set = 0; gamma_want = 1; gamma_to(gamma_own); }
}
static void __cdecl my_gamma(float g) { real_gamma(g); gamma_want = 1; }
extern void copy_thunk(void) __asm__("_copy_thunk");
__asm__(".text\n_copy_thunk:\n pushfl\n pushal\n call _my_copy\n popal\n popfl\n ret\n");
static int live_ok(int what) { return L.now && (what == 0 ? G.ground != NULL : what == 1 ? G.tex != NULL : what == 2 ? G.water > 0 : G.diff != NULL); }
static void live_diff(void) { *G.diff = *(int *)((uint8_t *)*G.player + G.diff_at); }
static int uses(const uint8_t *p, int n, const void *v) { for (; n-- > 0; p++) if (*(void *const *)p == v) return 1; return 0; } /* is this address in the code? */
static void patch_live(void)
{
    FIND(mixer); FIND(copy); FIND(gamma); FIND(leave); int32_t rel;
    if (mixer) { snd_buffer = AT(mixer, 1); snd_on = AT(mixer, 12); }
    if (copy && leave) {
        uint8_t c[12] = { 0xE8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
        L.cfg = AT(copy, 6); L.now = AT(copy, 11);
        if (uses(copy, 160, L.cfg + 44) && uses(copy, 160, L.now + 34) && uses(copy, 160, L.cfg + 45) && uses(copy, 160, L.now + 33)) { L.cfg_sfx = L.cfg + 44; L.sfx = L.now + 34; L.cfg_dlg = L.cfg + 45; L.dlg = L.now + 33; }
        { FIND(terrain); FIND(tiles); FIND(spawn); FIND(texflag); FIND(texlist); FIND(water); FIND(waterset); const Action *d = P.table;
          if (spawn && AT(spawn, 2) == (void *)(L.now + S_SHADOW) && spawn[9] == 0x0F && spawn[10] == 0x8E) { write_mem(spawn + 9, "\x90\x90\x90\x90\x90\x90", 6); G.shadows = 1; } /* people who appear while shadows are off still get one, for when they go on */
          if (terrain) { G.ground = (void *)terrain; G.ground_shadow = AT(terrain, 90); if (tiles) G.tiles = AT(tiles, 14); }
          if (texflag && texlist) { G.tex_flags = AT(texflag, 13); G.tex = AT(texlist, 6); jump_to(texflag, 6, my_texflag); }
          if (water && waterset && AT(water, 22) == (void *)(L.now + S_WATER)) { G.t2 = AT(waterset, 1); G.t1 = AT(waterset, 7); G.a = AT(waterset, 39); G.b = AT(waterset, 66); G.mat = after(waterset, 0x14); real_water = jump_to(water, 9, my_water); }
          for (; d && d->name[0]; d++) if (!_stricmp(d->name, "difficulty")) { /* 0x4e2eb0: mov eax,[player] ... lea esi,[eax+23CCh] */
              uint8_t *f = d->fn; if (f[0x12] == 0xA1 && f[0x1F] == 0x8D && f[0x20] == 0xB0 && uses(copy, 0xE00, L.now + 50)) { G.player = AT(f, 0x13); G.diff_at = *(int *)(f + 0x21); G.diff = L.now + 50; }
              break;
          }
          logline("live: ground %d, shadows %d, textures %d, water %d, difficulty %d", G.ground != NULL, G.shadows, G.tex != NULL, G.mat != NULL, G.diff != NULL); }
        logline("live settings ready%s", L.sfx ? "" : ", without the sound levels");
        rel = (int32_t)((uint8_t *)copy_thunk - (copy + 10)); memcpy(c + 1, &rel, 4); write_mem(copy + 5, c, 12); real_leave = after(leave, 1); rel = (int32_t)((uint8_t *)my_leave - (leave + 6)); write_mem(leave + 2, &rel, 4);
    }
    if (gamma) { gamma_table = AT(gamma, 220); real_gamma = jump_to(gamma, 6, my_gamma); }
}

/* ---- loading screens ----
 * The game reads a full-color .pcx one byte per call (0x4e92c0), millions of calls for a big one. This reads it in one go
 * and fills the same picture record. Pictures with 256 colors were never slow and stay with the game. */
static int (__cdecl *real_pcx)(uint8_t *, const char *); static void *pcx_f[8];
extern void plants_mission(const char *file); /* graphics layer: which mission's plants */
const char *mission_name(void) { return P.mission ? P.mission : ""; } /* the mission's file: SPBHD_06.bms */
static int __cdecl my_pcx(uint8_t *im, const char *name)
{
    plants_mission(!_stricmp(name, "loadscrn.pcx") && P.mission ? P.mission : name); /* a mission without a picture of its own (Weapons Range) shows loadscrn.pcx */
    int (__cdecl *exists)(const char *) = pcx_f[0], (__cdecl *size)(const char *) = pcx_f[1], (__cdecl *open)(const char *) = pcx_f[2]; void (__cdecl *rd)(void *, int) = pcx_f[3];
    void (__cdecl *release)(void *) = pcx_f[4]; int (__cdecl *close)(void) = pcx_f[5]; void *(__cdecl *get)(int, int, int) = pcx_f[6];
    uint8_t *f, *p, *end, *line; uint32_t *out; int n, w, h, bpl, x, y; DWORD t = GetTickCount();
    if (!exists(name) || (n = size(name)) < 129 || !(f = malloc(n))) return real_pcx(im, name);
    open(name); rd(f, n); close();
    w = *(uint16_t *)(f + 8) - *(uint16_t *)(f + 4) + 1; h = *(uint16_t *)(f + 10) - *(uint16_t *)(f + 6) + 1; bpl = *(uint16_t *)(f + 66);
    if (f[0] != 10 || f[3] != 8 || f[65] != 3 || w < 1 || h < 1 || w > 8192 || h > 8192 || bpl < w || !(line = malloc(bpl * 3))) { free(f); return real_pcx(im, name); }
    if (*(void **)(im + 0x28)) { release(*(void **)(im + 0x28)); *(void **)(im + 0x28) = NULL; }
    if (!(out = get(w * h * 4, 32, 0))) { free(line); free(f); return 2; }
    for (p = f + 128, end = f + n, y = 0; y < h; y++) {
        for (x = 0; x < bpl * 3 && p < end; ) {
            int c = 1, v = *p++;
            if (v >= 0xC0) { c = v & 63; v = p < end ? *p++ : 0; }
            if (c > bpl * 3 - x) c = bpl * 3 - x;
            memset(line + x, v, c); x += c;
        }
        for (x = 0; x < w; x++) *out++ = 0xFF000000u | line[x] << 16 | line[bpl + x] << 8 | line[2 * bpl + x];
    }
    *(uint16_t *)(im + 0x20) = (uint16_t)w; *(uint16_t *)(im + 0x22) = (uint16_t)h; *(int *)(im + 0x10) = w * h; *(int *)(im + 0x14) = 0; *(void **)(im + 0x28) = out - w * h;
    ((void (__cdecl *)(uint8_t *, const char *))pcx_f[7])(im, name);
    free(line); free(f); logline("picture %s: %dx%d read in %lu ms", name, w, h, GetTickCount() - t);
    return 0;
}
/* When a menu closes, the game only frees pictures that are still in use (0x5728c0). Those of the last screen were just
 * let go, so they stayed in memory for good: 30 MB for each press of Escape with our sharp ones, until nothing could be
 * loaded any more. Without that check every loaded picture is freed. */
static void patch_free(void) { FIND(free); if (free && free[0x28] == 0x76) write_mem(free + 0x28, "\x90\x90", 2); }
static void patch_pcx(void)
{
    static const uint8_t at[7] = { 0x14, 0x2D, 0x36, 0x41, 0x56, 0x67, 0xAE }; int i; FIND(pcx); uint8_t *e;
    if (!pcx) return;
    for (i = 0; i < 7; i++) { if (pcx[at[i]] != 0xE8) { logline("picture reader is different, left alone"); return; } pcx_f[i] = after(pcx, at[i]); }
    for (e = pcx + 0xE0; e < pcx + 0x500 && !(e[0] == 0x56 && e[1] == 0x53 && e[2] == 0xE8); e++) ; /* the call that gives the picture its name: push esi, push ebx */
    if (e == pcx + 0x500) { logline("picture reader is different, left alone"); return; }
    pcx_f[7] = after(e, 2); real_pcx = jump_to(pcx, 8, my_pcx);
}

/* Flip (0x5a5760): called by the game to show each finished frame. */
static const short pat_flip[] = { 0xFF, 0x05, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x8B, 0x15, ANY, ANY, ANY, ANY, 0xA1, ANY, ANY, ANY, ANY, 0x6A, 0, 0x52, 0xC7, 0x05, ANY, ANY, ANY, ANY, 1, 0, 0, 0, 0x8B, 0x08, 0x6A, 0, 0x6A, 0, 0x50, 0xFF, 0x51, 0x3C };
typedef unsigned (__cdecl *Flip_t)(void);
static Flip_t real_flip;
#ifdef TEST_CRASH
static int __attribute__((noinline)) overflow(volatile int n) { volatile char b[2000]; b[n % 2000] = 1; return overflow(n + 1) + b[n % 7]; }
#endif
static unsigned __cdecl my_flip(void)
{
    static DWORD start, n; static int lines; DWORD t = GetTickCount(); unsigned r;
    if (!start) { start = t ? t : 1; logline("first frame"); }
    limit();
    keep_mouse();
    if (view_wnd && present_wnd) *present_wnd = view_wnd;
    r = real_flip();
    pause_tick(); gamma_front(GetForegroundWindow() == game_wnd);
    n++;
#ifdef TEST_CRASH
    if (frames == 5) { if (TEST_CRASH == 1) *(volatile int *)16 = 1; else overflow(1); }
#endif
    if (++frames == 1) logline("first frame shown");
    if (t - start >= 10000) { MEMORYSTATUSEX m = { sizeof m }; GlobalMemoryStatusEx(&m); if (lines++ < 60) logline("%.1f frames per second, %u of %u MB of memory in use", n * 1000.0 / (t - start), (unsigned)((m.ullTotalVirtual - m.ullAvailVirtual) >> 20), (unsigned)(m.ullTotalVirtual >> 20)); start = t; n = 0; }
    return r;
}
static void patch_flip(void)
{
    uint8_t *p = find_once(pat_flip, sizeof pat_flip / sizeof *pat_flip, "frame function"), *t, j[6] = { 0xE9, 0, 0, 0, 0, 0x90 }; int32_t rel;
    if (!p || !(t = VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE))) return;
    memcpy(&present_wnd, p + 13, 4);
    memcpy(t, p, 6); t[6] = 0xE9; rel = (int32_t)(p + 6 - (t + 11)); memcpy(t + 7, &rel, 4);
    real_flip = (Flip_t)t;
    rel = (int32_t)((uint8_t *)my_flip - (p + 5)); memcpy(j + 1, &rel, 4);
    write_mem(p, j, 6);
}

/* ---- processor speed (0x5ab1a0) ----
 * The game measures the processor once, as a 32-bit number of ticks per second. From 4.3 GHz up that number runs over and
 * starts at 0 again, so a new processor is taken for one of a few hundred MHz and a first start gets the lowest settings
 * (0x4678a0). Measuring also blocks the whole PC for a second. It only runs when no speed is known yet, so give it one. */
static const short P_clock[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x5C, 0xA1, ANY, ANY, ANY, ANY, 0x56, 0x33, 0xF6, 0x3B, 0xC6, 0x0F, 0x85, ANY, ANY, ANY, ANY, 0x53, 0x8D, 0x45, 0xCC }; /* 0x5ab1a0, e98780 at +7 */
static void patch_clock(void)
{
    uint8_t *p = find_once(P_clock, sizeof P_clock / sizeof *P_clock, "processor speed"); uint32_t *hz;
    if (!p) return;
    hz = *(uint32_t **)(p + 7); logline("processor speed was %s, using 3000 MHz", *hz ? "already measured" : "not measured yet"); *hz = 3000000000u;
}

/* ---- crash report ---- */
static void where(const void *a, char *out, size_t n)
{
    MEMORY_BASIC_INFORMATION m; char f[MAX_PATH], *b;
    if (VirtualQuery(a, &m, sizeof m) && m.AllocationBase && GetModuleFileNameA((HMODULE)m.AllocationBase, f, sizeof f)) {
        b = strrchr(f, '\\'); snprintf(out, n, "%s+%lx", b ? b + 1 : f, (unsigned long)((const char *)a - (const char *)m.AllocationBase));
    } else snprintf(out, n, "%p", a);
}
static LONG CALLBACK on_exception(EXCEPTION_POINTERS *e)
{
    static int count; static void *known[32]; DWORD c = e->ExceptionRecord->ExceptionCode; CONTEXT *x = e->ContextRecord; char w[MAX_PATH + 32]; MEMORY_BASIC_INFORMATION st; DWORD *sp; int i, k;
    if ((c >> 28) != 0xC || count >= 32) return EXCEPTION_CONTINUE_SEARCH; /* only real errors, not C++ exceptions or debug messages */
    for (i = 0; i < count; i++) if (known[i] == e->ExceptionRecord->ExceptionAddress) return EXCEPTION_CONTINUE_SEARCH; /* each spot once, so a harmless one can't push out the real crash */
    if (gamma_set) gamma_want = 1; /* put it back on the next frame, if there is one */
    known[count++] = e->ExceptionRecord->ExceptionAddress; errors++;
    where(e->ExceptionRecord->ExceptionAddress, w, sizeof w);
    logline("ERROR %08lx at %s (%lx %lx)", c, w, e->ExceptionRecord->NumberParameters > 0 ? (unsigned long)e->ExceptionRecord->ExceptionInformation[0] : 0, e->ExceptionRecord->NumberParameters > 1 ? (unsigned long)e->ExceptionRecord->ExceptionInformation[1] : 0);
    logline("  eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx ebp %08lx esp %08lx", x->Eax, x->Ebx, x->Ecx, x->Edx, x->Esi, x->Edi, x->Ebp, x->Esp);
    for (sp = (DWORD *)x->Esp, i = VirtualQuery((void *)x->Esp, &st, sizeof st) && st.State == MEM_COMMIT ? 0 : 400, k = 0; i < 400 && k < 14 && (char *)(sp + i + 1) <= (char *)st.BaseAddress + st.RegionSize; i++) { /* return addresses still on the stack */
        MEMORY_BASIC_INFORMATION m; DWORD v;
        v = sp[i];
        if (v < 0x10000 || !VirtualQuery((void *)v, &m, sizeof m) || m.State != MEM_COMMIT || !(m.Protect & 0xF0)) continue;
        where((void *)v, w, sizeof w); logline("  from %s", w); k++;
    }
    if (gamma_set) gamma_to(gamma_own); /* if this is a crash, the screen must not stay changed; last, because this can go wrong too */
    return EXCEPTION_CONTINUE_SEARCH;
}

static void settle(void)
{
    FILE *f;
    if (settled) return;
    settled = 1;
    if (!level) DeleteFileA(runfile);
    else if ((f = fopen(runfile, "w"))) { fprintf(f, "%d ok\n", level); fclose(f); }
}
static DWORD WINAPI watch(void *u)
{
    LONG before;
    /* some errors are caught by the game, Windows or an overlay and do no harm, so what counts is that the game keeps going */
    int i; (void)u; Sleep(15000);
    for (i = 0; i < 60 && !settled; i++) { /* loading a mission can hold the picture for a while */
        before = frames; Sleep(1000);
        if (!errors || frames != before) { settle(); logline("still running after 15 seconds, all good"); }
    }
    return 0;
}

/* If a start fails, the next one leaves the riskiest parts out, one step at a time:
 * 1 no display and frame hooks, 2 also no field of view, 3 also no resolution (plain game). */
static char gfx_ini[MAX_PATH + 16];
static void start_level(void)
{
    char t[32] = ""; FILE *f; int ok;
    snprintf(runfile, sizeof runfile, "%s\\bhdmod.run", dir);
    if ((f = fopen(runfile, "r"))) { if (!fgets(t, sizeof t, f)) *t = 0; fclose(f); level = atoi(t); ok = strstr(t, "ok") != NULL;
        if (!ok && !level && !lite && cfg_w > 0 && GetPrivateProfileIntA("Graphics", "Shaders", 1, gfx_ini)) { /* first suspect: the new graphics. Only those go off, and the launcher can turn them on again */
            WritePrivateProfileStringA("Graphics", "Shaders", "0", gfx_ini); logline("the last start failed, so the new graphics are switched off"); }
        else if (!ok) level++;
        if (level > 3) level = 3; }
    if (level) logline("the last start failed or needed this: using step %d", level);
    if ((f = fopen(runfile, "w"))) { fprintf(f, "%d\n", level); fclose(f); }
    CloseHandle(CreateThread(NULL, 0, watch, NULL, 0, NULL));
}

/* ---- more memory for the game itself ----
 * Models, sounds and mission data share one block of 96 MB (0x4692d0). Our finer weapons and Team Sabre's largest mission don't fit in
 * there together: the mission goes back to the menu, or a weapon has no relief (16 MB for one picture) or the pause menu no panel (30 MB).
 * Each time the game writes a list of all that memory to _fastmem.txt. So it gets a second block, at the end of the game's own lists (0x56a590 and on). A small piece in front of it stays
 * in use for good: the game joins free neighbours, and it must never do that across the gap between the two blocks. */
typedef struct Blk { struct Zone *zone; struct Blk *before, *after, *prev, *next; int size; const char *name; unsigned id; } Blk;
typedef struct Zone { uint8_t *base; int size; unsigned id; Blk *first, *last; int blocks; Blk *used, *used_last; int nused, bytes_used; Blk *free, *free_last; int nfree, bytes_free; } Zone;
static const short P_zone[] = { 0x55, 0x8B, 0xEC, 0x8B, 0x4D, 8, 0x56, 0x8B, 0x35, ANY, ANY, ANY, ANY, 0x8B, 0x46, 8, 0x57, 0x50, 0x6A, 0, 0x51, 0x56, 0xE8, ANY, ANY, ANY, ANY, 0x8B, 0xF8, 0x83, 0xC4, 0x10, 0x85, 0xFF, 0x75 }; /* 0x55f9d0, 64f4ac at +9 */
/* Before a mission starts the game wants 12 MB of it free, or it says "Mission is too large" and goes back to the menu (0x4ba568). */
static const short P_large[] = { 0x8B, 0x0D, ANY, ANY, ANY, ANY, 0x2B, 0x4D, ANY, 0x83, 0xC4, 0x0C, 0x81, 0xF9, 0, 0, 0xC0, 0 }; /* f5edb0 at +2 */
/* Each time something doesn't fit, the game writes the whole list of its memory to _fastmem.txt, thousands of lines. One line in our log says more. */
static void __cdecl my_full(Zone *z)
{
    static int said; const int *f = *(int **)__builtin_frame_address(0); /* of the function that was asked for memory: size at +8, or the memory itself and then the size */
    if (++said <= 40) logline("the game asked for %.2f MB of its own memory, there is %.1f MB in %d pieces (asked at %p)", (f[2] == (int)z ? f[3] : f[2]) / 1048576.0, z->bytes_free / 1048576.0, z->nfree, (void *)f[1]);
}
static void more_memory(void)
{
    enum { MORE = 48 << 20 }; FIND(zone); FIND(large); Zone *z = zone ? *(Zone **)AT(zone, 9) : NULL; Blk *g, *f;
    if (!z || !large) return;
    if (!z->base || z->size < (32 << 20) || *(int *)AT(large, 2) != z->size || (uint8_t *)z->first != z->base || !z->last || z->last->after || z->last->zone != z || (z->free_last && (z->free_last->zone != z || z->free_last->next)) || (z->used_last && (z->used_last->zone != z || z->used_last->next))) { logline("the game's memory looks different, left alone"); return; }
    if (!(g = VirtualAlloc(NULL, MORE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) { logline("no extra memory for the game"); return; }
    f = (Blk *)((uint8_t *)g + 64);
    g->zone = f->zone = z; g->before = z->last; g->after = f; f->before = g; f->after = NULL; z->last->after = g; z->last = f; z->blocks += 2;
    g->prev = z->used_last; g->next = NULL; g->size = 32; g->name = "bhdmod"; g->id = 0xFFFFFFFF;
    if (z->used_last) z->used_last->next = g; else z->used = g;
    z->used_last = g; z->nused++; z->bytes_used += g->size;
    f->prev = z->free_last; f->next = NULL; f->size = MORE - 64 - (int)sizeof(Blk); f->name = NULL; f->id = 0;
    if (z->free_last) z->free_last->next = f; else z->free = f;
    z->free_last = f; z->nfree++; z->bytes_free += f->size;
    *(int *)AT(large, 2) += MORE;
    { uint8_t *c = zone + 0x31, *t = c + 5 + *(int32_t *)(c + 1); /* 0x55fa01: call 0x56a760 */ if (*c == 0xE8 && !memcmp(t, "\x81\xEC\0\4\0\0\x55", 7)) { uint8_t j[5] = { 0xE9 }; int32_t rel = (int32_t)((uint8_t *)my_full - (t + 5)); memcpy(j + 1, &rel, 4); write_mem(t, j, 5); } }
    logline("memory for the game itself: %d MB, now %d MB", z->size >> 20, (z->size + MORE) >> 20);
}

/* ---- how far you can see things ----
 * The game keeps up to four versions of every model, each with fewer shapes, and picks one by its size on the screen (0x51dea0, and 0x51d9c0 for the second
 * model of a wreck). It measures that on a picture of 640 wide, as in 2003, so with a wide view nearly half of all things lose their full version within 20 meters.
 * Now everything within WHOLE meters is complete, and what is farther away counts as STRETCH times larger, also for the size at which it isn't drawn at all. */
static const short P_size1[] = { 0xDB, 0x45, 0x0C, 0xD8, 0x0D, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x3D, 0, 0xC0, 0, 0, 0x0F, 0x8E, 0xEC, 1, 0, 0, 0x8B, 0x4E, 0x20, 0x3B, 0xC1, 0x0F, 0x8F }; /* 0x51dfbf, d92ce0 at +5 */
static const short P_size2[] = { 0xDB, 0x45, 0x0C, 0xD8, 0x0D, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x3D, 0, 0xC0, 0, 0, 0x0F, 0x8E, 0xC9, 1, 0, 0, 0x8B, 0x4E, 0x20, 0x3B, 0xC1, 0x0F, 0x8F }; /* 0x51d9f2 */
static const short P_eye[] = { 0xA1, ANY, ANY, ANY, ANY, 0x8B, 0x3D, ANY, ANY, ANY, ANY, 0x8B, 0x35, ANY, ANY, ANY, ANY, 0x89, 0x4D, 0xD4, 3, 3, 0x8B, 0x4B, 4 }; /* 0x50b7af: x, y and z of the camera, 70f374 and on */
static const int *eye[3]; static const float *size_k; static float whole2, stretch;
int __cdecl my_size(const int *o, int size) /* o = the thing: its place at +8; size in 1/65536 of a dot */
{
    float x = (o[2] - *eye[0]) / 65536.f, y = (o[3] - *eye[1]) / 65536.f, z = (o[4] - *eye[2]) / 65536.f, s = size * *size_k * stretch;
    if (s > 0xC000 && x * x + y * y + z * z < whole2) return 0x7FFFFFFF;
    return s > 2e9f ? 0x7FFFFFFF : (int)s;
}
void size_hook(void); /* called from the middle of the game's code: the thing and its size are in that function's own arguments, the answer goes into eax */
__asm__(".globl _size_hook\n_size_hook:\n\tpushl %ecx\n\tpushl %edx\n\tpushl 12(%ebp)\n\tpushl 8(%ebp)\n\tcall _my_size\n\taddl $8, %esp\n\tpopl %edx\n\tpopl %ecx\n\tret\n");
static void patch_far(const char *ini)
{
    int v = lite ? GetPrivateProfileIntA("Lite", "LiteDistance", 0, ini) : GetPrivateProfileIntA("Graphics", "Distance", 2, ini), i; uint8_t *size1, *size2, *e;
    if (v <= 0) { logline("view distance: as in 2003"); return; }
    size1 = find_once(P_size1, sizeof P_size1 / sizeof *P_size1, "view distance 1"); size2 = find_once(P_size2, sizeof P_size2 / sizeof *P_size2, "view distance 2"); e = find_once(P_eye, sizeof P_eye / sizeof *P_eye, "view distance 3");
    if (!size1 || !size2 || !e) { logline("view distance: the game looks different, left alone"); return; }
    memcpy(&eye[0], e + 1, 4); memcpy(&eye[1], e + 7, 4); memcpy(&eye[2], e + 13, 4); memcpy(&size_k, size1 + 5, 4); whole2 = v > 1 ? 200.f * 200.f : 100.f * 100.f; stretch = v > 1 ? 8 : 4;
    for (i = 0; i < 2; i++) { uint8_t *p = i ? size2 : size1, c[14]; int32_t rel = (int32_t)((uint8_t *)size_hook - (p + 5)); memset(c, 0x90, sizeof c); c[0] = 0xE8; memcpy(c + 1, &rel, 4); write_mem(p, c, sizeof c); }
    logline("view distance: everything complete within %d m, farther things count as %d times larger", v > 1 ? 200 : 100, (int)stretch);
}

/* ---- day or night ----
 * Every mission has a file that says what hangs in the sky: a sun (msun), a moon (fmoon1) or nothing (dawn and dusk). 0x50a810 loads it. */
static const short P_sky[] = { 0xA0, ANY, ANY, ANY, ANY, 0x84, 0xC0, 0x74, 0x16, 0x8D, 0x45, 0xFC, 0x50, 0x68, ANY, ANY, ANY, ANY, 0xE8, ANY, ANY, ANY, ANY, 0x83, 0xC4, 8, 0xA3 }; /* 0x50a81d, b5ccf0 at +1 */
static const char *sky_name;
int sky_kind(void) /* 0 = don't know, 1 = sun, 2 = dawn or dusk, 3 = night */
{
    if (!sky_name) return 0;
    if (!*sky_name) return 2;
    return _strnicmp(sky_name, "fmoon", 5) && _strnicmp(sky_name, "moon", 4) ? 1 : 3;
}
static void find_sky(void) { uint8_t *p = find_once(P_sky, sizeof P_sky / sizeof *P_sky, "day or night"); if (p && !memcmp(p + 1, p + 14, 4)) memcpy(&sky_name, p + 1, 4); }

/* ---- the d3d8.dll that the game sees ---- */
static HMODULE sys;
static void *sysfn(const char *n)
{
    if (!sys) {
        char p[MAX_PATH];
        GetSystemDirectoryA(p, MAX_PATH - 12); strcat(p, "\\d3d8.dll");
        sys = LoadLibraryA(p);
        if (!sys) logline("couldn't load %s", p);
    }
    return sys ? (void *)GetProcAddress(sys, n) : NULL;
}

static void setup(void)
{
    char ini[MAX_PATH + 16], log[MAX_PATH + 16], exe[MAX_PATH], *e;
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    strcpy(dir, exe); if ((e = strrchr(dir, '\\'))) *e = 0;
    e = strrchr(exe, '\\'); e = e ? e + 1 : exe;
    snprintf(ini, sizeof ini, "%s\\bhdmod.ini", dir); snprintf(log, sizeof log, "%s\\bhdmod.log", dir);
    if (_stricmp(e, "dfbhd.exe") && _stricmp(e, "dfbhdlc.exe")) return; /* leave the mission editor alone */
    logf_ = fopen(log, "w");
    logline("%s, %s", bhdmod_marker, e);
    { /* the launcher leaves the moment of the click on Play in bhdmod.start */
        char s[MAX_PATH + 16], t[32] = ""; FILE *h; ULONGLONG click;
        snprintf(s, sizeof s, "%s\\bhdmod.start", dir);
        if ((h = fopen(s, "r"))) { if (!fgets(t, sizeof t, h)) *t = 0; fclose(h); DeleteFileA(s); }
        click = _strtoui64(t, NULL, 10);
        if (click && click < born && born - click < 3000000000ull) logline("start-up: %.1f s from Play until Steam started the game", (born - click) / 1e7);
        logline("start-up: %.1f s until Windows and the copy protection loaded us, %.1f s more until the game opened the graphics", (loaded - born) / 1e7, (now100() - loaded) / 1e7);
    }
    if (GetModuleHandleA("BHD_Asi.asi")) logline("another mod is active: BHD_Asi. It changes the resolution too");
    cfg_w = GetPrivateProfileIntA("Display", "Width", 0, ini); cfg_h = GetPrivateProfileIntA("Display", "Height", 0, ini);
    cfg_mode = GetPrivateProfileIntA("Display", "Borderless", 0, ini);
    cfg_fov = GetPrivateProfileIntA("View", "Fov", 80, ini); if (cfg_fov < 60) cfg_fov = 60; if (cfg_fov > 120) cfg_fov = 120;
    cfg_fps = GetPrivateProfileIntA("Frames", "Max", 0, ini); if (cfg_fps && cfg_fps < 30) cfg_fps = 30;
    if (cfg_w <= 0) { logline("no bhdmod.ini settings, doing nothing"); return; }
    { ULONG keep = 64 * 1024; SetThreadStackGuarantee(&keep); } /* so a stack overflow can still be written down */
    AddVectoredExceptionHandler(1, on_exception);
    lite = GetPrivateProfileIntA("Lite", "Lite", 0, ini) != 0; if (lite) logline("lite version: no new graphics, pictures, plants or weapons");
    strcpy(gfx_ini, ini); start_level();
    if (level < 3) patch_clock();
    if (level < 3) patch_resolution();
    if (level < 2) patch_fov();
    if (level < 3 && patch_pic_begin()) {
        patch_pictures(pat_pic_tga, sizeof pat_pic_tga / sizeof *pat_pic_tga, "menu pictures (tga)");
        patch_pictures(pat_pic_pcx, sizeof pat_pic_pcx / sizeof *pat_pic_pcx, "menu pictures (pcx)");
    }
    weapons_new = !lite && GetPrivateProfileIntA("Weapons", "New", 1, ini) != 0; strcpy(ini_path, ini);
    hd_on = !lite && level < 1 && GetPrivateProfileIntA("Graphics", "Shaders", 1, ini) && GetPrivateProfileIntA("Graphics", "Textures", 1, ini);
    if (level < 2) { more_memory(); patch_weapons(); patch_pcx(); patch_free(); }
    if (level < 1) {
        patch_mouse();
        patch_create(pat_create1, sizeof pat_create1 / sizeof *pat_create1, "display setup 1");
        patch_create(pat_create2, sizeof pat_create2 / sizeof *pat_create2, "display setup 2");
        patch_flip();
        patch_pause();
        patch_live();
        patch_far(ini); find_sky();
    }
}

/* the new graphics (gfx/layer.cpp and effects.cpp); with [Graphics] Shaders=0 the game gets Windows' own Direct3D 8 as always */
void *gfx_create(void); void gfx_settings(const char *ini); int gset_on(void);
void *WINAPI Mod_Direct3DCreate8(UINT v)
{
    static int once; void *(WINAPI *f)(UINT) = sysfn("Direct3DCreate8"), *o;
    if (!once) { once = 1; setup(); }
    if (level < 1 && !lite && cfg_w > 0) { gfx_settings(ini_path); if (gset_on()) { o = gfx_create(); if (o) return o; logline("new graphics not possible on this computer, using the old way"); hd_on = 0; weapons_apply(); } }
    if (!f) return NULL;
    o = f(v);
    return o;
}
HRESULT WINAPI Mod_ValidateVertexShader(void *a, void *b, void *c, BOOL d, void **e) { HRESULT (WINAPI *f)(void *, void *, void *, BOOL, void **) = sysfn("ValidateVertexShader"); return f ? f(a, b, c, d, e) : E_FAIL; }
HRESULT WINAPI Mod_ValidatePixelShader(void *a, void *b, BOOL c, void **d) { HRESULT (WINAPI *f)(void *, void *, BOOL, void **) = sysfn("ValidatePixelShader"); return f ? f(a, b, c, d) : E_FAIL; }
void WINAPI Mod_DebugSetMute(void) { }

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *r)
{
    if (why == DLL_PROCESS_ATTACH) {
        BOOL (WINAPI *aware)(void) = (void *)GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDPIAware");
        FILETIME a, b, c, d;
        if (GetProcessTimes(GetCurrentProcess(), &a, &b, &c, &d)) born = (ULONGLONG)a.dwHighDateTime << 32 | a.dwLowDateTime;
        loaded = now100(); DisableThreadLibraryCalls(h);
        if (aware) aware(); /* otherwise Windows scaling blurs the picture and reports the wrong screen size */
    }
    if (why == DLL_PROCESS_DETACH) { if (gamma_set) gamma_to(gamma_own); if (r && cfg_w > 0 && (frames || level)) settle(); /* a crash never gets here: Windows ends the game without this call */ logline("game closed"); }
    return TRUE;
}
