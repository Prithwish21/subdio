/* The window of Subdio's setup, for both versions and for removing them. The script in
   setup.nsi does the work and calls this as a plug-in; the more is done, the higher the sun.
   It draws everything itself, needs no libraries, and runs on Windows 2000 and later. */

#define _WIN32_WINNT 0x0500
#define WIN32_LEAN_AND_MEAN
#include <stdbool.h>
#include <stdint.h>
#include <windows.h>

#define COUNT(array) ((int)(sizeof(array) / sizeof((array)[0])))
double cos(double), sin(double), atan2(double, double), exp(double);

static void widen(const char *text, wchar_t *to, int size) {
    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, to, size)) *to = 0;
}

#include "../lite/paint.c"

/* In units of 1/96 inch. EDGE is the room for the shadow, all around the window. */
enum { WIDE = 380, HIGH = 512, EDGE = 28, SIDE = 28, HORIZON = 250, OPTION_AT = 404, BUTTON_AT = 440, CORNER = 12 };
enum { GROUND = 0x161618, INK = 0xf2f2f4, MUTED = 0xa6a6ac };
enum { NOWHERE, BUTTON, OPTION, CLOSE };
enum { WM_PAGE = WM_APP + 1, WM_PERCENT, WM_LEAVE };

/* Without a button a page shows how away the work is. */
typedef struct { char title[96], text[240], option[80], button[48]; bool on; } Page;

/* Moves to where it should be without overshooting, from wherever it is and at its own speed. */
typedef struct { float at, speed, to; } Spring;

static HINSTANCE self;
static HANDLE thread, ready, answered;
static HWND window;
static Page page, next;
static Spring seen, dawn, percent, turn, knob, press;
static int sky_from, sky_to, over, down, focus = BUTTON;
static bool turning, by_keyboard, calm, agreed, gone;
static HBITMAP picture;
static HRESULT (WINAPI *next_frame)(void);

/* ---- Movement ---- */

static void step(Spring *s, float response, float time) {
    float w = 6.2832f / response, off = s->at - s->to, k = s->speed + w * off, e = (float)exp(-w * time);
    s->at = s->to + (off + k * time) * e;
    s->speed = (s->speed - w * k * time) * e;
    off = s->at - s->to;
    if (calm || (off < 0.002f && off > -0.002f && s->speed < 0.02f && s->speed > -0.02f)) s->at = s->to, s->speed = 0;
}

static bool moves(const Spring *s) { return s->at != s->to || s->speed != 0; }

static bool moving(void) {
    return turning || moves(&seen) || moves(&dawn) || moves(&percent) || moves(&turn) || moves(&knob) || moves(&press);
}

/* ---- Picture ---- */

static float distance(float x, float y, float w, float h, float r) {
    float dx = x - w / 2, dy = y - h / 2;
    dx = (dx < 0 ? -dx : dx) - w / 2 + r, dy = (dy < 0 ? -dy : dy) - h / 2 + r;
    return (dx > 0 && dy > 0 ? __builtin_sqrtf(dx * dx + dy * dy) : dx > dy ? dx : dy) - r;
}

/* How dark the shadow is at a pixel, from 0 to 255. */
static uint32_t shade(int x, int y) {
    float away = distance((float)x + 0.5f, (float)(y - px(6)) + 0.5f, (float)px(WIDE), (float)px(HIGH), (float)px(CORNER)) / (float)px(EDGE - 6);
    return away >= 1 ? 0 : away <= 0 ? 96 : (uint32_t)(96 * (1 - away) * (1 - away));
}

/* The part of a disc that is above the horizon. */
static void disc(float cy, float r, uint32_t colour) {
    float z = (float)dpi / 96, cx = WIDE * z / 2;
    cy *= z, r *= z;
    int first = (int)(cy - r) - 1, last = px(HORIZON), right = px(WIDE);
    for (int y = first < 0 ? 0 : first; y < last; y++) {
        float dy = (float)y + 0.5f - cy, out = (r + 0.5f) * (r + 0.5f) - dy * dy, in = (r - 0.5f) * (r - 0.5f) - dy * dy;
        if (out <= 0) continue;
        float away = __builtin_sqrtf(out), inner = in > 0 ? __builtin_sqrtf(in) : 0;
        int x = (int)(cx - away), end = (int)(cx + away) + 1, from = (int)(cx - inner) + 1, to = (int)(cx + inner);
        if (x < 0) x = 0;
        if (end > right) end = right;
        for (; x < end; x++) {
            if (in > 0 && x >= from && x < to) {
                uint32_t *p = canvas.pixels + (y - canvas.top) * canvas.width - canvas.left;
                for (int stop = to < end ? to : end; x < stop; x++) p[x] = colour;
                if (x >= end) break;
            }
            float dx = (float)x + 0.5f - cx;
            dot(x, y, colour, r + 0.5f - __builtin_sqrtf(dx * dx + dy * dy));
        }
    }
}

/* The colours of the icon: rings around the sun, and a sky that gets lighter as it rises. */
static void draw_sky(void) {
    static const struct { short r; uint32_t colour; } rings[] = { { 234, 0x29292c }, { 174, 0x404044 }, { 117, 0x66666b }, { 63, 0xb4b4ba } };
    float rise = ((float)sky_from + (float)(sky_to - sky_from) * percent.at / 100) / 100 - (1 - dawn.at) * 0.3f;
    int light = (int)(rise * 256), last = px(HORIZON), right = px(WIDE);
    light = light < 0 ? 0 : light > 256 ? 256 : light;
    uint32_t top = mix(0x080809, 0x0f0f10, light), low = mix(0x0e0e10, 0x19191b, light);
    for (int y = 0; y < last; y++) {
        uint32_t colour = mix(top, low, y * 256 / last), *p = canvas.pixels + (y - canvas.top) * canvas.width - canvas.left;
        for (int x = 0; x < right; x++) p[x] = colour;
    }
    for (int i = 0; i < COUNT(rings); i++) disc(HORIZON + (1 - rise) * 236, rings[i].r, rings[i].colour);
}

static void draw_page(void) {
    int shown = (int)(turn.at * 256), slide = (int)((1 - turn.at) * 8);
    uint32_t ink = mix(GROUND, INK, shown), muted = mix(GROUND, MUTED, shown);
    if (!*page.button) {
        char number[4];
        int n = (int)(percent.at + 0.5f), i = 0;
        if (n >= 100) number[i++] = '1', n -= 100, number[i++] = '0';
        else if (n >= 10) number[i++] = (char)('0' + n / 10);
        number[i++] = (char)('0' + n % 10), number[i] = 0;
        text_at(SIDE - 4, 336 + slide, number, 76, LIGHT, ink, LEFT, 0);
        text_at(SIDE + 2 + text_width(number, 76, LIGHT), 304 + slide, "%", 24, LIGHT, ink, LEFT, 0);
        paragraph(SIDE, 356 + slide, WIDE - 2 * SIDE, page.text, 17, ink);
        return;
    }
    text_at(SIDE - 1, 306 + slide, page.title, 30, LIGHT, ink, LEFT, WIDE - 2 * SIDE);
    paragraph(SIDE, 320 + slide, WIDE - 2 * SIDE, page.text, 14, muted);
    if (*page.option) {
        uint32_t line = mix(muted, ink, (int)(knob.at * 256));
        text_at(SIDE, OPTION_AT + 5, page.option, 14, PLAIN, ink, LEFT, WIDE - 2 * SIDE - 50);
        rounded(WIDE - SIDE - 38, OPTION_AT - 11, 38, 22, 11, mix(GROUND, line, (int)(knob.at * 256)), false);
        rounded(WIDE - SIDE - 38, OPTION_AT - 11, 38, 22, 11, line, true);
        rounded(WIDE - SIDE - 34 + 16 * knob.at, OPTION_AT - 7, 14, 14, 7, mix(line, GROUND, (int)(knob.at * 256)), false);
        if (by_keyboard && focus == OPTION) rounded(SIDE - 10, OPTION_AT - 18, WIDE - 2 * SIDE + 20, 36, 10, ink, true);
    }
    float in = press.at * 2; /* A pressed button gives way a little. */
    rounded(SIDE + in, BUTTON_AT + in / 2, WIDE - 2 * SIDE - 2 * in, 44 - in, 22 - in / 2, mix(GROUND, INK, shown * (256 - (int)(press.at * 40) - (over == BUTTON ? 16 : 0)) / 256), false);
    text_at(WIDE / 2, BUTTON_AT + 27, page.button, 15, STRONG, GROUND, CENTRE, 0);
    if (by_keyboard && focus == BUTTON) rounded(SIDE - 4, BUTTON_AT - 4, WIDE - 2 * SIDE + 8, 52, 26, ink, true);
    uint32_t cross = mix(canvas.pixels[(px(26) - canvas.top) * canvas.width + px(WIDE - 26) - canvas.left], over == CLOSE ? 0xffffff : INK, over == CLOSE ? shown : shown * 3 / 4);
    draw_line(-5, -5, 5, 5), draw_line(5, -5, -5, 5);
    stroke(WIDE - 26, 26, 1, 1.5f, cross);
    if (by_keyboard && focus == CLOSE) rounded(WIDE - 42, 10, 32, 32, 8, cross, true);
}

static void draw(void) {
    int right = px(WIDE), bottom = px(HIGH), corner = px(CORNER) + 1;
    draw_sky();
    for (int y = px(HORIZON); y < bottom; y++) {
        uint32_t *p = canvas.pixels + (y - canvas.top) * canvas.width - canvas.left;
        for (int x = 0; x < right; x++) p[x] = GROUND;
    }
    draw_page();
    GdiFlush();
    /* Text leaves holes in the fourth channel, and the corners are round. */
    for (int y = 0; y < bottom; y++) {
        uint32_t *p = canvas.pixels + (y - canvas.top) * canvas.width - canvas.left;
        for (int x = 0; x < right; x++) p[x] |= 0xff000000;
        if (y >= corner && y < bottom - corner) continue;
        for (int x = 0; x < right; x = x == corner ? right - corner : x + 1) {
            float cover = 0.5f - distance((float)x + 0.5f, (float)y + 0.5f, (float)right, (float)bottom, (float)px(CORNER));
            if (cover >= 1) continue;
            int share = cover <= 0 ? 0 : (int)(cover * 256);
            uint32_t dark = shade(x, y), rgb = mix(0, p[x] & 0xffffff, share);
            p[x] = rgb | (dark + (255 - dark) * (uint32_t)share / 256) << 24;
        }
    }
    POINT from = { 0, 0 };
    SIZE size = { canvas.width, canvas.height };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, (BYTE)(seen.at <= 0 ? 0 : seen.at >= 1 ? 255 : seen.at * 255), AC_SRC_ALPHA };
    UpdateLayeredWindow(window, NULL, NULL, &size, canvas.dc, &from, 0, &blend, ULW_ALPHA);
}

static bool make_canvas(void) {
    HDC screen = GetDC(NULL);
    RECT desk;
    dpi = GetDeviceCaps(screen, LOGPIXELSY);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &desk, 0);
    while (dpi > 72 && px(HIGH) > desk.bottom - desk.top) dpi -= 12;
    canvas.left = canvas.top = -px(EDGE);
    canvas.width = px(WIDE) + 2 * px(EDGE), canvas.height = px(HIGH) + 2 * px(EDGE);
    BITMAPINFO info = { .bmiHeader = { sizeof info.bmiHeader, canvas.width, -canvas.height, 1, 32, BI_RGB } };
    canvas.dc = CreateCompatibleDC(screen);
    ReleaseDC(NULL, screen);
    picture = CreateDIBSection(canvas.dc, &info, DIB_RGB_COLORS, (void **)&canvas.pixels, NULL, 0);
    if (!picture) return false;
    SelectObject(canvas.dc, picture);
    SetViewportOrgEx(canvas.dc, -canvas.left, -canvas.top, NULL);
    SetBkMode(canvas.dc, TRANSPARENT);
    for (int y = 0; y < canvas.height; y++) for (int x = 0; x < canvas.width; x++) canvas.pixels[y * canvas.width + x] = shade(x + canvas.left, y + canvas.top) << 24;
    SetWindowPos(window, NULL, (desk.left + desk.right - canvas.width) / 2, (desk.top + desk.bottom - canvas.height) / 2, canvas.width, canvas.height, SWP_NOZORDER | SWP_NOACTIVATE);
    return true;
}

/* ---- Window ---- */

static void answer(bool yes) {
    if (agreed || gone) return;
    agreed = yes, gone = !yes;
    SetEvent(answered);
}

static int place(LPARAM at) {
    int x = ((short)LOWORD(at) + canvas.left) * 96 / dpi, y = ((short)HIWORD(at) + canvas.top) * 96 / dpi;
    if (!*page.button || turning) return NOWHERE;
    if (x >= WIDE - 46 && x < WIDE - 6 && y >= 6 && y < 46) return CLOSE;
    if (x < SIDE - 8 || x >= WIDE - SIDE + 8) return NOWHERE;
    if (y >= BUTTON_AT && y < BUTTON_AT + 44) return BUTTON;
    return *page.option && y >= OPTION_AT - 17 && y < OPTION_AT + 17 ? OPTION : NOWHERE;
}

static void act(int what) {
    if (!*page.button || turning) return;
    if (what == OPTION && *page.option) knob.to = page.on = !page.on;
    if (what == BUTTON) answer(true);
    if (what == CLOSE) answer(false);
}

static void frame(void) {
    static LARGE_INTEGER before, second;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!second.QuadPart) QueryPerformanceFrequency(&second);
    float time = (float)(now.QuadPart - before.QuadPart) / (float)second.QuadPart;
    before = now;
    if (time > 0.04f) time = 0.016f; /* After a rest it goes on from where it was. */
    step(&seen, 0.35f, time), step(&dawn, 1.1f, time), step(&percent, 0.7f, time);
    step(&turn, 0.3f, time), step(&knob, 0.25f, time), step(&press, 0.18f, time);
    /* The next page waits until the sun has arrived, then until this one has gone. */
    if (turning && (*page.button || percent.to < 100 || percent.at >= 99.5f)) {
        turn.to = 0;
        if (turn.at < 0.04f) page = next, turning = false, turn.to = 1, over = down = NOWHERE, focus = BUTTON, knob = (Spring){ page.on, 0, page.on };
    }
    draw();
}

static LRESULT CALLBACK on_message(HWND w, UINT message, WPARAM a, LPARAM b) {
    switch (message) {
    case WM_NCHITTEST: {
        POINT p = { (short)LOWORD(b), (short)HIWORD(b) };
        ScreenToClient(w, &p);
        return place(MAKELPARAM(p.x, p.y)) ? HTCLIENT : HTCAPTION; /* Move it from anywhere. */
    }
    case WM_MOUSEMOVE: case WM_MOUSELEAVE: case WM_NCMOUSEMOVE: {
        int now = message == WM_MOUSEMOVE ? place(b) : NOWHERE;
        if (now && !over) TrackMouseEvent(&(TRACKMOUSEEVENT){ sizeof(TRACKMOUSEEVENT), TME_LEAVE, w, 0 });
        press.to = down == BUTTON && now == BUTTON;
        if (now != over) over = now, draw();
        break;
    }
    case WM_LBUTTONDOWN:
        down = place(b), by_keyboard = false, press.to = down == BUTTON;
        SetCapture(w);
        return 0;
    case WM_LBUTTONUP: {
        int was = down;
        down = NOWHERE, press.to = 0;
        ReleaseCapture();
        if (was && place(b) == was) act(was);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(b) != HTCLIENT || !over) break;
        SetCursor(LoadCursorW(NULL, (LPCWSTR)32649)); /* The hand. */
        return TRUE;
    case WM_KEYDOWN:
        if (a == VK_TAB) {
            int by = GetKeyState(VK_SHIFT) < 0 ? 2 : 1;
            do focus = (focus - 1 + by) % 3 + 1; while (focus == OPTION && !*page.option);
            by_keyboard = true, draw();
        }
        if (a == VK_SPACE) act(focus);
        if (a == VK_RETURN) act(focus == CLOSE ? CLOSE : BUTTON);
        if (a == VK_ESCAPE) act(CLOSE);
        return 0;
    case WM_CLOSE: act(CLOSE); return 0;
    case WM_ENTERSIZEMOVE: SetTimer(w, 1, 10, NULL); return 0; /* Windows has its own loop while it moves a window. */
    case WM_EXITSIZEMOVE: KillTimer(w, 1); return 0;
    case WM_TIMER: if (moving()) frame(); return 0;
    case WM_PAGE: {
        wchar_t name[120];
        if (turning) return FALSE; /* One after the other. */
        next = *(Page *)b, turning = true, agreed = false;
        widen(*next.button ? next.title : next.text, name, COUNT(name));
        SetWindowTextW(w, name); /* This is what a screen reader says. */
        return TRUE;
    }
    case WM_PERCENT: percent.to = (float)a; if (!a) percent = (Spring){ 0 }; return 0;
    case WM_LEAVE: seen.to = 0; return 0;
    }
    return DefWindowProcW(w, message, a, b);
}

static DWORD WINAPI run(void *caption) {
    WNDCLASSW class = { .lpfnWndProc = on_message, .hInstance = self, .lpszClassName = L"SubdioSetup", .hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(103)), .hCursor = LoadCursorW(NULL, (LPCWSTR)32512) };
    BOOL animate = TRUE;
    MSG m;
    RegisterClassW(&class);
    window = CreateWindowExW(WS_EX_LAYERED | WS_EX_APPWINDOW, class.lpszClassName, caption, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX, 0, 0, 1, 1, NULL, NULL, self, NULL);
    if (window && !make_canvas()) DestroyWindow(window), window = NULL;
    SetEvent(ready);
    if (!window) return 0;
    if (SystemParametersInfoW(0x1042, 0, &animate, 0)) calm = !animate; /* "Animation effects", since Vista. */
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    next_frame = dwm ? (void *)GetProcAddress(dwm, "DwmFlush") : NULL;
    seen.to = dawn.to = 1;
    draw();
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    while (seen.to > 0 || seen.at > 0) {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageW(&m);
        if (!moving()) { WaitMessage(); continue; }
        frame();
        if (!next_frame || next_frame() < 0) Sleep(15);
    }
    DestroyWindow(window);
    window = NULL;
    UnregisterClassW(class.lpszClassName, self);
    drop_fonts();
    DeleteDC(canvas.dc);
    DeleteObject(picture);
    return 0;
}

/* ---- What the script calls ---- */

typedef struct Stack { struct Stack *next; wchar_t text[1]; } Stack;
typedef struct { void *flags; int (WINAPI *execute)(int, HWND); void (WINAPI *check_name)(wchar_t *); int (WINAPI *stay)(HMODULE, UINT_PTR (*)(int)); } Extra;
#define CALL(name) __declspec(dllexport) void name(HWND parent, int size, wchar_t *variables, Stack **stack, Extra *extra)
#define UNUSED (void)parent, (void)size, (void)variables, (void)stack, (void)extra

static void pop(Stack **stack, wchar_t *to, int size) {
    Stack *top = *stack;
    *to = 0;
    if (!top) return;
    lstrcpynW(to, top->text, size);
    *stack = top->next;
    GlobalFree(top);
}

static void pop_text(Stack **stack, char *to, int size) {
    wchar_t wide[300];
    pop(stack, wide, COUNT(wide));
    if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, to, size, NULL, NULL)) *to = 0;
}

static int pop_number(Stack **stack) {
    wchar_t text[16], *c = text;
    int n = 0;
    for (pop(stack, text, COUNT(text)); *c >= '0' && *c <= '9'; c++) n = n * 10 + *c - '0';
    return n;
}

static void push(Stack **stack, int size, const wchar_t *text) {
    Stack *top = GlobalAlloc(GPTR, sizeof *top + (SIZE_T)size * sizeof(wchar_t));
    if (!top) return;
    lstrcpynW(top->text, text, size);
    top->next = *stack, *stack = top;
}

static UINT_PTR on_event(int event) { (void)event; return 0; }

static void show(Page *p) {
    while (window && !SendMessageW(window, WM_PAGE, 0, (LPARAM)p)) Sleep(10);
}

/* open CAPTION FROM TO: opens the window. The sun goes from one height to the other, in percent. */
CALL(open) {
    static wchar_t caption[80];
    UNUSED;
    extra->stay(self, on_event); /* Or it would be unloaded after every call. */
    pop(stack, caption, COUNT(caption));
    sky_from = pop_number(stack), sky_to = pop_number(stack);
    ready = CreateEventW(NULL, FALSE, FALSE, NULL), answered = CreateEventW(NULL, FALSE, FALSE, NULL);
    thread = CreateThread(NULL, 0, run, caption, 0, NULL);
    if (thread) WaitForSingleObject(ready, INFINITE);
}

/* ask TITLE TEXT OPTION ON BUTTON: shows a page and waits. Leaves "closed", or 1 or 0 for the option. */
CALL(ask) {
    Page p;
    UNUSED;
    pop_text(stack, p.title, sizeof p.title), pop_text(stack, p.text, sizeof p.text), pop_text(stack, p.option, sizeof p.option);
    p.on = pop_number(stack) == 1;
    pop_text(stack, p.button, sizeof p.button);
    show(&p);
    if (window) WaitForSingleObject(answered, INFINITE);
    push(stack, size, !window || gone ? L"closed" : page.on ? L"1" : L"0");
}

/* work TEXT: shows how away the work is. */
CALL(work) {
    Page p = { .title = "" };
    UNUSED;
    pop_text(stack, p.text, sizeof p.text);
    show(&p);
}

/* progress PERCENT */
CALL(progress) {
    UNUSED;
    int n = pop_number(stack);
    if (window) SendMessageW(window, WM_PERCENT, (WPARAM)n, 0);
}

/* close: fades the window out. */
CALL(close) {
    UNUSED;
    if (!window) return;
    PostMessageW(window, WM_LEAVE, 0, 0);
    WaitForSingleObject(thread, 3000);
}

/* ---- Ending a program that is about to be replaced ---- */

typedef struct { wchar_t path[MAX_PATH]; HANDLE process; BOOL (WINAPI *name_of)(HANDLE, DWORD, wchar_t *, DWORD *); } Target;

static BOOL CALLBACK look_at(HWND w, LPARAM b) {
    Target *t = (Target *)b;
    wchar_t path[MAX_PATH];
    DWORD id, length = COUNT(path), owner = GetWindowThreadProcessId(w, &id);
    HANDLE process = OpenProcess(0x1000 | SYNCHRONIZE | PROCESS_TERMINATE, FALSE, id);
    if (!process) return TRUE;
    if (t->name_of(process, 0, path, &length) && !lstrcmpiW(path, t->path)) {
        PostThreadMessageW(owner, WM_QUIT, 0, 0); /* It ends its loop, and tidies up behind itself. */
        if (!t->process) t->process = process, process = NULL;
    }
    if (process) CloseHandle(process);
    return TRUE;
}

/* quit PATH: ends the program in that file if it is running. Needs Windows Vista or later. */
CALL(quit) {
    Target t = { .process = NULL };
    UNUSED;
    pop(stack, t.path, COUNT(t.path));
    t.name_of = (void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "QueryFullProcessImageNameW");
    if (!t.name_of) return;
    EnumWindows(look_at, (LPARAM)&t);
    if (!t.process) return;
    if (WaitForSingleObject(t.process, 4000)) TerminateProcess(t.process, 0), WaitForSingleObject(t.process, 2000);
    CloseHandle(t.process);
}

/* fetch ADDRESS FILE: downloads a file. Leaves "ok" or "failed". */
CALL(fetch) {
    wchar_t address[200], file[MAX_PATH];
    UNUSED;
    pop(stack, address, COUNT(address)), pop(stack, file, COUNT(file));
    HMODULE library = LoadLibraryW(L"urlmon.dll");
    HRESULT (WINAPI *get)(void *, const wchar_t *, const wchar_t *, DWORD, void *) = library ? (void *)GetProcAddress(library, "URLDownloadToFileW") : NULL;
    push(stack, size, get && !get(NULL, address, file, 0, NULL) ? L"ok" : L"failed");
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) self = instance;
    return TRUE;
}
