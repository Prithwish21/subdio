/* Draws into a picture in memory: text with GDI, and shapes pixel by pixel, so
   their edges are smooth without loading a graphics library. All positions are
   in units of 1/96 inch, whatever the screen's scale. */

static int dpi = 96;
static struct { HDC dc; uint32_t *pixels; int left, top, width, height; } canvas;

static int px(int units) { return units >= 0 ? (units * dpi + 48) / 96 : -((-units * dpi + 48) / 96); }

/* `over` on top of `under`, from 0 (none of it) to 256 (nothing else). */
static uint32_t mix(uint32_t under, uint32_t over, int share) {
    uint32_t rb = (under & 0xff00ff) * (uint32_t)(256 - share) + (over & 0xff00ff) * (uint32_t)share;
    uint32_t g = (under & 0x00ff00) * (uint32_t)(256 - share) + (over & 0x00ff00) * (uint32_t)share;
    return (rb >> 8 & 0xff00ff) | (g >> 8 & 0x00ff00);
}

static COLORREF gdi(uint32_t c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

static void dot(int x, int y, uint32_t colour, float cover) {
    x -= canvas.left, y -= canvas.top;
    if (cover <= 0 || x < 0 || y < 0 || x >= canvas.width || y >= canvas.height) return;
    uint32_t *p = canvas.pixels + y * canvas.width + x;
    *p = cover >= 1 ? colour : mix(*p, colour, (int)(cover * 256));
}

/* Sharp edges, on whole pixels. */
static void fill(int x, int y, int w, int h, uint32_t colour) {
    int left = px(x), right = px(x + w), top = px(y), bottom = px(y + h);
    if (right == left) right++;
    if (bottom == top) bottom++;
    if (left < canvas.left) left = canvas.left;
    if (top < canvas.top) top = canvas.top;
    if (right > canvas.left + canvas.width) right = canvas.left + canvas.width;
    if (bottom > canvas.top + canvas.height) bottom = canvas.top + canvas.height;
    for (y = top; y < bottom; y++) {
        uint32_t *p = canvas.pixels + (y - canvas.top) * canvas.width - canvas.left;
        for (x = left; x < right; x++) p[x] = colour;
    }
}

/* A box with round corners: filled, or only its outline. */
static void rounded(float x, float y, float w, float h, float r, uint32_t colour, bool outline) {
    float z = (float)dpi / 96;
    x *= z, y *= z, w *= z, h *= z, r *= z;
    float cx = x + w / 2, cy = y + h / 2;
    int top = (int)y - 1, bottom = (int)(y + h) + 2;
    if (top < canvas.top) top = canvas.top;
    if (bottom > canvas.top + canvas.height) bottom = canvas.top + canvas.height;
    for (int j = top; j < bottom; j++) {
        for (int i = (int)x - 1; i < (int)(x + w) + 2; i++) {
            float dx = (float)i + 0.5f - cx, dy = (float)j + 0.5f - cy;
            dx = (dx < 0 ? -dx : dx) - w / 2 + r, dy = (dy < 0 ? -dy : dy) - h / 2 + r;
            float out = dx > 0 && dy > 0 ? __builtin_sqrtf(dx * dx + dy * dy) : dx > dy ? dx : dy;
            float edge = out - r; /* How far outside the box this pixel is. */
            if (outline) dot(i, j, colour, edge < -0.5f ? edge + 1.5f : 0.5f - edge);
            else dot(i, j, colour, 0.5f - edge);
        }
    }
}

/* ---- Lines and curves, collected first and drawn together ---- */

static float pen_x, pen_y, lines[180][4];
static int line_count;

static void move_to(float x, float y) { pen_x = x, pen_y = y; }

static void line_to(float x, float y) {
    if (line_count < COUNT(lines)) {
        float *l = lines[line_count++];
        l[0] = pen_x, l[1] = pen_y, l[2] = x, l[3] = y;
    }
    move_to(x, y);
}

static void draw_line(float x1, float y1, float x2, float y2) { move_to(x1, y1), line_to(x2, y2); }

/* Part of a circle around (cx, cy), from the pen on, by `turn` radians. */
static void turn_around(float cx, float cy, float turn) {
    int steps = (int)((turn < 0 ? -turn : turn) * 7) + 1;
    float c = (float)cos(turn / (float)steps), s = (float)sin(turn / (float)steps);
    float x = pen_x - cx, y = pen_y - cy;
    while (steps--) {
        float next = x * c - y * s;
        y = x * s + y * c, x = next;
        line_to(cx + x, cy + y);
    }
}

static void circle(float cx, float cy, float r) { move_to(cx + r, cy), turn_around(cx, cy, 6.2831853f); }

/* The same as "a r r 0 large sweep x y" in an SVG path, but to a fixed point. */
static void arc_to(float r, bool large, bool sweep, float x, float y) {
    float dx = (pen_x - x) / 2, dy = (pen_y - y) / 2, d = dx * dx + dy * dy;
    float k = r * r > d ? __builtin_sqrtf((r * r - d) / d) : 0;
    if (large == sweep) k = -k;
    float cx = (pen_x + x) / 2 + k * dy, cy = (pen_y + y) / 2 - k * dx;
    float turn = (float)(atan2(y - cy, x - cx) - atan2(pen_y - cy, pen_x - cx));
    if (sweep && turn < 0) turn += 6.2831853f;
    if (!sweep && turn > 0) turn -= 6.2831853f;
    turn_around(cx, cy, turn);
    move_to(x, y);
}

static void curve_to(float x1, float y1, float x2, float y2, float x3, float y3) {
    float x0 = pen_x, y0 = pen_y;
    for (int i = 1; i <= 10; i++) {
        float t = (float)i / 10, u = 1 - t, a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
        line_to(a * x0 + b * x1 + c * x2 + d * x3, a * y0 + b * y1 + c * y2 + d * y3);
    }
}

/* Draws the collected lines with round ends. `zoom` is how many units one step of
   the drawing takes, and `width` is in units. */
static void stroke(float left, float top, float zoom, float width, uint32_t colour) {
    static unsigned char row[800]; /* How much of each pixel in one row is covered. */
    float z = (float)dpi / 96, r = width * z / 2;
    if (r < 0.5f) r = 0.5f;
    float low = 1e9f, high = -1e9f, from = 1e9f, to = -1e9f;
    for (int i = 0; i < line_count; i++) {
        float *l = lines[i];
        for (int k = 0; k < 4; k++) l[k] = ((k & 1 ? top : left) + l[k] * zoom) * z;
        for (int k = 0; k < 4; k += 2) {
            if (l[k] < from) from = l[k];
            if (l[k] > to) to = l[k];
            if (l[k + 1] < low) low = l[k + 1];
            if (l[k + 1] > high) high = l[k + 1];
        }
    }
    int start = (int)(from - r) - 2, end = (int)(to + r) + 2;
    int first = (int)(low - r) - 1, last = (int)(high + r) + 1;
    if (end - start > (int)sizeof row) end = start + (int)sizeof row;
    if (first < canvas.top) first = canvas.top;
    if (last >= canvas.top + canvas.height) last = canvas.top + canvas.height - 1;
    for (int y = first; line_count && y <= last; y++) {
        memset(row, 0, (size_t)(end - start));
        float py = (float)y + 0.5f;
        for (int i = 0; i < line_count; i++) {
            const float *l = lines[i];
            float dx = l[2] - l[0], dy = l[3] - l[1], length = dx * dx + dy * dy;
            if (py < (dy < 0 ? l[3] : l[1]) - r - 1 || py > (dy < 0 ? l[1] : l[3]) + r + 1) continue;
            int x = (int)((dx < 0 ? l[2] : l[0]) - r) - 1, stop = (int)((dx < 0 ? l[0] : l[2]) + r) + 2;
            if (x < start) x = start;
            if (stop > end) stop = end;
            for (; x < stop; x++) {
                float px_ = (float)x + 0.5f - l[0], t = length > 0 ? (px_ * dx + (py - l[1]) * dy) / length : 0;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                float ex = px_ - t * dx, ey = py - l[1] - t * dy;
                float cover = r + 0.5f - __builtin_sqrtf(ex * ex + ey * ey);
                if (cover <= 0) continue;
                unsigned char amount = cover >= 1 ? 255 : (unsigned char)(cover * 255);
                if (amount > row[x - start]) row[x - start] = amount;
            }
        }
        for (int x = start; x < end; x++) if (row[x - start]) dot(x, y, colour, (float)row[x - start] / 255);
    }
    line_count = 0;
}

/* The moon with its lit side filled, as seen from the northern hemisphere. */
static void moon(float cx, float cy, float r, double phase, uint32_t lit, uint32_t rim) {
    circle(cx, cy, r);
    stroke(0, 0, 1, 1.5f, rim);
    float z = (float)dpi / 96, edge = (float)cos(phase * 6.283185307);
    bool waxing = phase < 0.5;
    cx *= z, cy *= z, r *= z;
    for (int y = (int)(cy - r) - 1; y <= (int)(cy + r) + 1; y++) {
        for (int x = (int)(cx - r) - 1; x <= (int)(cx + r) + 1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, inside = r - __builtin_sqrtf(dx * dx + dy * dy) + 0.5f;
            if (inside <= 0) continue;
            float half = r * r > dy * dy ? __builtin_sqrtf(r * r - dy * dy) : 0;
            float side = (waxing ? dx : -dx) - edge * half + 0.5f;
            if (side <= 0) continue;
            if (inside > 1) inside = 1;
            dot(x, y, lit, side < 1 ? side * inside : inside);
        }
    }
}

/* ---- Text ---- */

enum { LIGHT = 300, PLAIN = 400, STRONG = 600 };
enum { LEFT, CENTRE, RIGHT };

static struct { short size, weight; HFONT font; } fonts[14];

static HFONT make_font(int size, int weight) {
    /* Older versions of Windows have fewer faces, so take the first that is there. */
    static const wchar_t *const faces[] = { L"Segoe UI Light", L"Segoe UI Semibold", L"Segoe UI", L"Tahoma" };
    LOGFONTW f = { .lfHeight = -px(size), .lfCharSet = DEFAULT_CHARSET, .lfQuality = size > 40 ? ANTIALIASED_QUALITY : DEFAULT_QUALITY };
    HDC dc = GetDC(NULL);
    HFONT font = NULL;
    for (int i = weight == LIGHT ? 0 : weight == STRONG ? 1 : 2; i < COUNT(faces); i == 0 ? i = 2 : i++) {
        wchar_t got[LF_FACESIZE];
        f.lfWeight = weight == STRONG && i > 1 ? FW_BOLD : i == 1 ? FW_SEMIBOLD : FW_NORMAL;
        lstrcpynW(f.lfFaceName, faces[i], LF_FACESIZE);
        font = CreateFontIndirectW(&f);
        HGDIOBJ before = SelectObject(dc, font);
        GetTextFaceW(dc, LF_FACESIZE, got);
        SelectObject(dc, before);
        if (!lstrcmpiW(got, faces[i]) || i == COUNT(faces) - 1) break;
        DeleteObject(font);
    }
    ReleaseDC(NULL, dc);
    return font;
}

static HFONT font_for(int size, int weight) {
    int i = 0;
    while (i < COUNT(fonts) - 1 && fonts[i].font && (fonts[i].size != size || fonts[i].weight != weight)) i++;
    if (fonts[i].font && fonts[i].size == size && fonts[i].weight == weight) return fonts[i].font;
    if (fonts[i].font) DeleteObject(fonts[i].font);
    fonts[i].size = (short)size, fonts[i].weight = (short)weight;
    return fonts[i].font = make_font(size, weight);
}

static void drop_fonts(void) {
    for (int i = 0; i < COUNT(fonts); i++) {
        if (fonts[i].font) DeleteObject(fonts[i].font);
        fonts[i].font = NULL;
    }
}

/* How wide a line is. Measuring takes longer than drawing, so only ask when it matters. */
static int text_width(const char *text, int size, int weight) {
    wchar_t wide[200];
    SIZE s = { 0, 0 };
    widen(text, wide, COUNT(wide));
    HGDIOBJ before = SelectObject(canvas.dc, font_for(size, weight));
    SetTextCharacterExtra(canvas.dc, size > 40 ? -px(size) / 28 : 0);
    GetTextExtentPoint32W(canvas.dc, wide, lstrlenW(wide), &s);
    SelectObject(canvas.dc, before);
    return (s.cx * 96 + dpi / 2) / dpi;
}

/* Writes one line with its letters standing on `y`, shortened to fit `most`
   units if that is above 0. */
static void text_at(int x, int y, const char *text, int size, int weight, uint32_t colour, int align, int most) {
    static const UINT sides[] = { TA_LEFT, TA_CENTER, TA_RIGHT };
    wchar_t wide[200];
    int base = px(y), high = px(size), fit;
    if (!*text || base <= canvas.top || base - high - high / 4 >= canvas.top + canvas.height) return;
    widen(text, wide, COUNT(wide) - 1);
    int length = lstrlenW(wide);
    HGDIOBJ before = SelectObject(canvas.dc, font_for(size, weight));
    SetTextCharacterExtra(canvas.dc, size > 40 ? -high / 28 : 0);
    /* No letter is wider than the font is high, so short lines fit for certain. */
    SIZE s;
    if (most > 0 && length * size > most && GetTextExtentExPointW(canvas.dc, wide, length, px(most), &fit, NULL, &s) && fit < length) {
        GetTextExtentExPointW(canvas.dc, wide, length, px(most) - high * 3 / 4, &fit, NULL, &s);
        while (fit > 0 && wide[fit - 1] == ' ') fit--;
        wide[fit] = 0x2026, wide[fit + 1] = 0;
        length = fit + 1;
    }
    SetTextAlign(canvas.dc, TA_BASELINE | sides[align]);
    SetTextColor(canvas.dc, gdi(colour));
    TextOutW(canvas.dc, px(x), base, wide, length);
    GdiFlush();
    SelectObject(canvas.dc, before);
}

/* Writes a paragraph below `y` and returns where it ends. */
static int paragraph(int x, int y, int w, const char *text, int size, uint32_t colour) {
    wchar_t wide[500];
    widen(text, wide, COUNT(wide));
    RECT r = { px(x), px(y), px(x + w), px(y) + 4000 };
    HGDIOBJ before = SelectObject(canvas.dc, font_for(size, PLAIN));
    SetTextAlign(canvas.dc, TA_LEFT | TA_TOP);
    SetTextCharacterExtra(canvas.dc, 0);
    SetTextColor(canvas.dc, gdi(colour));
    int height = DrawTextW(canvas.dc, wide, -1, &r, DT_WORDBREAK | DT_NOPREFIX);
    GdiFlush();
    SelectObject(canvas.dc, before);
    return y + height * 96 / dpi;
}
