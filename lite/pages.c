/* What each page looks like. Drawing a page also lists what can be clicked on
   it, so the two can't disagree. Nothing here changes any state. */

enum { WIDTH = 380, HEIGHT = 520, SIDE = 22, BAR = 42, SLOTS = 48 };

typedef enum { WEATHER, DETAILS, SETTINGS, LEVELS, ADOPT, NAME, KEY, PLACE } Page;

typedef enum {
    NOTHING, GO_SETTINGS, GO_BACK, GO_DETAILS, GO_WEATHER, GO_NAME, GO_PLACE, GO_KEY, GO_LEVELS, SWITCH_THEME, MINIMISE, CLOSE, REFRESH,
    LOOK_BACK, SET_ALERTS, SET_START, SET_CLOUDS, SET_CYCLE, SET_THEME, LESS, MORE, USUAL, QUIT, CONTINUE, SKIP, OPEN_DASHBOARD, OPEN_CREDIT, PICK,
} Act;

typedef struct { short x, y, w, h; unsigned char act, arg; } Hit;

static Settings settings;
static Record record;
static Attempts attempts;
static Page page;
static bool setting_up, asking, starts_up, by_keyboard, online;
static int looking = -1; /* The reading being looked back at, or -1 for now. */
static CloudHour clouds[CLOUD_HOURS];
static int cloud_count;
static Suggestion found[ROWS];
static int found_count, chosen;
static char message[200];

static Hit hits[40], hover, focus;
static int hit_count;
static uint32_t paper, ink, muted, hairline;

static const char *const problem_text[] = {
    "", "Location not covered", "API key not accepted", "Quota limit reached", "Weather Union is busy", "Station unavailable", "Offline",
    "Check this PC's date and time", "Connection not secure",
};

static bool same_hit(const Hit *a, const Hit *b) { return a->act == b->act && a->arg == b->arg; }

/* Makes an area clickable, and shows if the pointer or the keyboard is on it. */
static bool target(int x, int y, int w, int h, Act act, int arg) {
    Hit hit = { (short)x, (short)y, (short)w, (short)h, (unsigned char)act, (unsigned char)arg };
    if (hit_count < COUNT(hits)) hits[hit_count++] = hit;
    bool over = same_hit(&hit, &hover);
    if (over) rounded((float)x, (float)y, (float)w, (float)h, 8, mix(paper, ink, 20), false);
    if (by_keyboard && same_hit(&hit, &focus)) rounded((float)x, (float)y, (float)w, (float)h, 8, ink, true);
    return over;
}

/* ---- Pictures, on a grid of 24 steps ---- */

static void cloud(void) {
    move_to(7, 15.5f);
    arc_to(4, false, true, 6.6f, 7.5f);
    arc_to(5.5f, false, true, 17.1f, 8.8f);
    arc_to(3.4f, false, true, 17, 15.5f);
    line_to(7, 15.5f);
}

static void picture(Look look, Time at, float x, float y) {
    const float zoom = 4, width = 1.6f;
    if (look == CLEAR_NIGHT) {
        moon(x + 48, y + 48, 30, moon_phase(at), ink, mix(paper, ink, 115));
        draw_line(20.5f, 3, 20.5f, 5.6f), draw_line(19.2f, 4.3f, 21.8f, 4.3f);
    } else if (look == CLEAR_DAY) {
        circle(12, 12, 4);
        for (int i = 0; i < 8; i++) {
            float c = (float)cos(i * 0.78539816), s = (float)sin(i * 0.78539816);
            draw_line(12 + 7.5f * c, 12 + 7.5f * s, 12 + 9.5f * c, 12 + 9.5f * s);
        }
    } else if (look == WINDY) {
        draw_line(3, 9, 13.5f, 9), arc_to(2.75f, true, false, 10.9f, 5.4f);
        draw_line(3, 12.5f, 18.2f, 12.5f), arc_to(2.6f, true, true, 15.7f, 15.9f);
        draw_line(3, 16, 10.6f, 16), arc_to(2.3f, true, true, 8.4f, 19);
    } else if (look == HAZE) {
        move_to(7.8f, 9.5f), arc_to(4.3f, false, true, 16.2f, 9.5f);
        draw_line(4, 13, 20, 13), draw_line(6.5f, 16.5f, 17.5f, 16.5f), draw_line(9, 20, 15, 20);
    } else if (look == DRY) {
        move_to(12, 3.5f), curve_to(15.4f, 7.5f, 17.5f, 10.5f, 17.5f, 13.5f);
        arc_to(5.5f, false, true, 6.5f, 13.5f), curve_to(6.5f, 10.5f, 8.6f, 7.5f, 12, 3.5f);
        move_to(9.3f, 14), arc_to(2.8f, false, false, 11.5f, 16.6f);
    } else {
        cloud();
        int drops = look == RAINY ? 3 : look == POURING ? 4 : 0;
        for (int i = 0; i < drops; i++) {
            float left = drops == 3 ? 9 + 3.8f * (float)i : 7.4f + 3.2f * (float)i;
            draw_line(left, 18.3f, left - (drops == 3 ? 0.7f : 1.2f), drops == 3 ? 20.4f : 21.6f);
        }
    }
    stroke(x, y, zoom, width, ink);
}

static void chevron(float x, float y, float size, float width, uint32_t colour) {
    draw_line(9, 6, 15, 12), line_to(9, 18);
    stroke(x, y, size / 24, width, colour);
}

typedef enum { HALF, DASH, CROSS, ROUND, DOWN, UP, BACK, PLUS } Sign;

/* A small button with a picture on it. */
static void button(int x, int y, Sign sign, Act act, int arg) {
    uint32_t colour = target(x, y, 32, 32, act, arg) ? ink : muted;
    const float left = (float)x + 7.5f, top = (float)y + 7.5f, zoom = 17 / 24.0f;
    if (sign == HALF) {
        /* A circle with its right half filled. */
        moon(left + 8.5f, top + 8.5f, 5.7f, 0.25, colour, colour);
        return;
    }
    if (sign == DASH || sign == PLUS) draw_line(6, 12, 18, 12);
    if (sign == PLUS) draw_line(12, 6, 12, 18);
    if (sign == CROSS) draw_line(7, 7, 17, 17), draw_line(17, 7, 7, 17);
    if (sign == DOWN) draw_line(6, 9.5f, 12, 15.5f), line_to(18, 9.5f);
    if (sign == UP) draw_line(6, 14.5f, 12, 8.5f), line_to(18, 14.5f);
    if (sign == BACK) draw_line(14, 6, 8, 12), line_to(14, 18);
    if (sign == ROUND) {
        move_to(20, 12), arc_to(8, true, true, 17.4f, 6.1f);
        draw_line(20, 4, 20, 8.5f), line_to(15.5f, 8.5f);
    }
    stroke(left, top, zoom, 1.15f, colour);
}

/* A wide button: filled for the main choice, only words for the other one. */
static void wide_button(int y, const char *text, Act act, bool main, bool off) {
    if (main) {
        bool over = target(SIDE, y, WIDTH - 2 * SIDE, 38, act, 0);
        rounded(SIDE, (float)y, WIDTH - 2 * SIDE, 38, 19, mix(paper, ink, off ? 110 : over ? 220 : 256), false);
        if (by_keyboard && focus.act == act) rounded(SIDE - 3, (float)y - 3, WIDTH - 2 * SIDE + 6, 44, 22, ink, true);
    } else target(SIDE, y, WIDTH - 2 * SIDE, 38, act, 0);
    text_at(WIDTH / 2, y + 24, text, 13, STRONG, main ? paper : muted, CENTRE, 0);
}

static void toggle(int y, bool on) {
    const float x = WIDTH - SIDE - 38;
    rounded(x, (float)y, 38, 22, 11, on ? ink : muted, !on);
    rounded(on ? x + 20 : x + 4, (float)y + 4, 14, 14, 7, on ? paper : muted, false);
}

/* ---- The parts pages share ---- */

static void bar(const char *title) {
    if (title) {
        if (!setting_up) button(10, 10, BACK, GO_BACK, 0);
        text_at(setting_up ? SIDE : 44, 31, title, 13, STRONG, ink, LEFT, 220);
    } else {
        const char *name = settings.place.name;
        int width = text_width(name, 13, STRONG);
        if (width > 205) width = 205;
        target(14, 10, width + 46, 32, GO_SETTINGS, 0);
        bool live = record.count && !attempts.problem && unix_now() - record.entry[record.count - 1].at < 45 * MINUTE;
        if (live) rounded(22, 23, 6, 6, 3, ink, false);
        else circle(25, 26, 2.6f), stroke(0, 0, 1, 1.2f, muted);
        text_at(36, 31, name, 13, STRONG, ink, LEFT, 205);
        chevron((float)(40 + width), 19.5f, 13, 1.15f, muted);
        button(274, 10, HALF, SWITCH_THEME, 0);
    }
    button(306, 10, DASH, MINIMISE, 0);
    button(338, 10, CROSS, CLOSE, 0);
}

/* A figure with its name above it, and a note below. */
static void cell(int x, int y, int w, const char *title, const char *value, const char *unit, const char *note, bool word) {
    text_at(x, y + 23, title, 12, PLAIN, muted, LEFT, w);
    text_at(x, y + 49, value, word ? 15 : 22, word ? STRONG : LIGHT, ink, LEFT, w);
    if (*unit) text_at(x + 3 + text_width(value, 22, LIGHT), y + 49, unit, 11, PLAIN, muted, LEFT, 0);
    text_at(x, y + 66, note, 11, PLAIN, muted, LEFT, w);
}

typedef struct { char text[24]; } Short;

static Short number(const Reading *r, int field, float times, int decimals) {
    Short s = { "\u2014" };
    Out out = OUT(s.text);
    if (r && has(r, field)) put_fixed(&out, r->value[field] * times, decimals);
    return s;
}

static Short degrees(bool known, double value) {
    Short s = { "\u2014" };
    Out out = OUT(s.text);
    if (known) put_fixed(&out, value, 0), put(&out, "\u00b0");
    return s;
}

static int hour_of(Time at) {
    SYSTEMTIME local;
    local_time(at, &local);
    return local.wHour;
}

static int cover_at(Time at) {
    const CloudHour *nearest = settings.clouds ? clouds_near(clouds, cloud_count, at) : NULL;
    return nearest ? (int)nearest->cover : -1;
}

static const Entry *latest(void) { return record.count ? &record.entry[record.count - 1] : NULL; }

/* ---- Weather ---- */

/* The latest reading in each half hour of the last day, or -1. */
static void find_slots(short slots[SLOTS], Time now) {
    for (int i = 0; i < SLOTS; i++) slots[i] = -1;
    for (int i = 0; i < record.count; i++) {
        Time ago = record.entry[i].at > now ? 0 : now - record.entry[i].at;
        if (ago < DAY) slots[SLOTS - 1 - ago / (30 * MINUTE)] = (short)i;
    }
}

static void day_strip(Time now) {
    short slots[SLOTS];
    find_slots(slots, now);
    float low = 1e9f, high = -1e9f;
    for (int i = 0; i < SLOTS; i++) {
        const Reading *r = slots[i] < 0 ? NULL : &record.entry[slots[i]].reading;
        if (!r || !has(r, TEMPERATURE)) continue;
        if (r->value[TEMPERATURE] < low) low = r->value[TEMPERATURE];
        if (r->value[TEMPERATURE] > high) high = r->value[TEMPERATURE];
    }
    float spread = high - low < 4 ? 4 : high - low;
    target(SIDE, 420, WIDTH - 2 * SIDE, 38, LOOK_BACK, 0);
    for (int i = 0; i < SLOTS; i++) {
        const Reading *r = slots[i] < 0 ? NULL : &record.entry[slots[i]].reading;
        float height = !r ? 0.08f : has(r, TEMPERATURE) ? 0.3f + 0.7f * (r->value[TEMPERATURE] - low) / spread : 0.2f;
        bool here = looking >= 0 && slots[i] == looking;
        int share = !r ? 31 : has(r, RAIN) && r->value[RAIN] > 0 ? 192 : 77;
        if (here) share = 256;
        else if (looking >= 0) share = share * 2 / 5;
        int tall = (int)(30 * height + 0.5f);
        fill(SIDE + i * 7 + (i ? 2 : 0), 456 - tall, 3, tall, mix(paper, ink, share));
    }
    for (int i = 0; i <= 4; i++) {
        char text[24] = "Now";
        Out out = OUT(text);
        if (i < 4) put_clock(&out, now - (Time)(48 - i * 12) * 30 * MINUTE, false);
        text_at(SIDE + i * 84, 472, text, 10, PLAIN, muted, i == 0 ? LEFT : i == 4 ? RIGHT : CENTRE, 0);
    }
}

static void weather_page(void) {
    Time now = unix_now();
    const Entry *shown = looking >= 0 && looking < record.count ? &record.entry[looking] : latest();
    const Reading *r = shown ? &shown->reading : NULL;
    int alerts[ALERTS], alert_count = looking < 0 ? live_alerts(&settings, &record, now, alerts) : 0;
    int up = alert_count ? 24 : 0;
    bool gauge = r && !has(r, TEMPERATURE);
    bar(NULL);

    int hour = hour_of(now);
    if (settings.name[0]) {
        char hello[140];
        Out out = OUT(hello);
        put(&out, hour < 5 || hour >= 23 ? "Up late" : hour < 12 ? "Good morning" : hour < 17 ? "Good afternoon" : "Good evening");
        put(&out, ", "), put(&out, settings.name);
        text_at(SIDE, 117 - up, hello, 13, PLAIN, muted, LEFT, 236);
    }
    const char *label = asking ? "Loading" : problem_text[attempts.problem];
    if (r) {
        Look look = look_of(r, looking < 0 ? hour : hour_of(shown->at), cover_at(shown->at), &label);
        picture(look, shown->at, 266, 46);
    }
    Short big = number(r, gauge ? TOTAL : TEMPERATURE, 1, 1);
    int width = r ? text_width(big.text, 104, LIGHT) : 0;
    if (r) text_at(17, 216 - up, big.text, 104, LIGHT, ink, LEFT, 0);
    else fill(SIDE, 190, 44, 2, muted);
    if (gauge) text_at(24 + width, 216 - up, "mm today", 16, PLAIN, muted, LEFT, 0);
    else if (r) circle((float)(28 + width), (float)(150 - up), 4.6f), stroke(0, 0, 1, 1.7f, ink);
    text_at(SIDE, 260 - up, label, 20, STRONG, ink, LEFT, 336);
    if (gauge) text_at(SIDE, 280 - up, "This station reports no temperature", 13, PLAIN, muted, LEFT, 336);

    if (alert_count) {
        char detail[32];
        Out out = OUT(detail);
        alert_detail(&out, r, alerts[0]);
        rounded(SIDE, 281, 336, 37, 18.5f, ink, false);
        text_at(38, 304, alert_titles[alerts[0]], 13, STRONG, paper, LEFT, 0);
        text_at(342, 304, detail, 13, PLAIN, paper, RIGHT, 0);
    }

    fill(SIDE, 330, 336, 1, hairline), fill(SIDE, 411, 336, 1, hairline);
    fill(129, 330, 1, 81, hairline), fill(235, 330, 1, 81, hairline);
    cell(SIDE, 330, 100, "Humidity", number(r, HUMIDITY, 1, 0).text, r && has(r, HUMIDITY) ? "%" : "", "", false);
    Short wind = number(r, WIND, 3.6f, 0);
    cell(143, 330, 90, "Wind", wind.text, r && has(r, WIND) ? "km/h" : "", "", false);
    if (r && has(r, WIND) && has(r, FROM)) {
        /* An arrow that points where the wind is going. */
        static const float tip[3][4] = { { 0, 8, 0, -8 }, { -5.5f, -2.5f, 0, -8 }, { 5.5f, -2.5f, 0, -8 } };
        float c = (float)cos((r->value[FROM] + 180) * 0.017453293), s = (float)sin((r->value[FROM] + 180) * 0.017453293);
        for (int i = 0; i < 3; i++) draw_line(tip[i][0] * c - tip[i][1] * s, tip[i][0] * s + tip[i][1] * c, tip[i][2] * c - tip[i][3] * s, tip[i][2] * s + tip[i][3] * c);
        stroke((float)(143 + 42 + text_width(wind.text, 22, LIGHT)), 373, 14 / 24.0f, 1.15f, ink);
    }
    char total[40] = "";
    Out out = OUT(total);
    if (r && has(r, TOTAL)) put_fixed(&out, r->value[TOTAL], 1), put(&out, " mm today");
    cell(250, 330, 108, "Rain", number(r, RAIN, 1, 2).text, r && has(r, RAIN) ? "mm/min" : "", total, false);

    day_strip(now);

    char foot[120] = "";
    out = (Out)OUT(foot);
    if (looking >= 0 && shown) put(&out, "Looking back at "), put_clock(&out, shown->at, true);
    else {
        Problem problem = quota_blocked(&record, now) ? QUOTA : attempts.problem;
        if (r) {
            put(&out, problem_text[problem]);
            if (problem) put(&out, " \u00b7 ");
            put(&out, asking ? "Updating" : "Updated ");
            if (!asking) age(&out, shown->at > now ? 0 : now - shown->at);
        }
    }
    text_at(SIDE, 498, foot, 12, PLAIN, looking >= 0 ? ink : muted, LEFT, 270);
    button(302, 478, DOWN, GO_DETAILS, 0);
    button(336, 478, ROUND, REFRESH, 0);
}

/* ---- Details ---- */

static void details_page(void) {
    Time now = unix_now(), rise, set;
    const Entry *shown = latest();
    const Reading *r = shown ? &shown->reading : NULL;
    double value = 0, latitude, longitude;
    char note[64];
    bar(NULL);
    enum { TOP = 54, TALL = 81, SECOND = 196 };
    int rows = settings.clouds ? 5 : 4;
    for (int i = 0; i <= rows; i++) fill(SIDE, TOP + i * TALL, 336, 1, hairline);
    fill(SECOND - 14, TOP, 1, rows * TALL, hairline);

    bool known = r && feels_like(r, &value);
    cell(SIDE, TOP, 150, "Feels like", degrees(known, value).text, "", "", false);
    known = r && dew_point(r, &value);
    cell(SECOND, TOP, 160, "Dew point", degrees(known, value).text, "", known ? comfort(value) : "", false);

    float low = 1e9f, high = -1e9f;
    for (int i = 0; i < record.count; i++) {
        const Reading *e = &record.entry[i].reading;
        if (!has(e, TEMPERATURE) || now - record.entry[i].at > DAY) continue;
        if (e->value[TEMPERATURE] < low) low = e->value[TEMPERATURE];
        if (e->value[TEMPERATURE] > high) high = e->value[TEMPERATURE];
    }
    Out out = OUT(note);
    put(&out, "Low "), put(&out, degrees(high > -1e9f, low).text);
    cell(SIDE, TOP + TALL, 150, "High, last 24 h", degrees(high > -1e9f, high).text, "", high > -1e9f ? note : "", false);
    out = (Out)OUT(note), *note = 0;
    known = r && has(r, WIND);
    if (known && has(r, FROM) && r->value[WIND] >= 0.5f) put(&out, "from the "), put(&out, compass(r->value[FROM]));
    cell(SECOND, TOP + TALL, 162, "Wind", known ? wind_name(r->value[WIND]) : "\u2014", "", known ? note : "Not reported now", true);

    out = (Out)OUT(note), *note = 0;
    if (r && has(r, PM10)) put_fixed(&out, r->value[PM10], 0), put(&out, " PM10");
    known = r && has(r, PM25);
    cell(SIDE, TOP + 2 * TALL, 150, "Air quality", number(r, PM25, 1, 0).text, known ? "PM2.5" : "", *note || known ? note : "Not measured here", false);
    double phase = moon_phase(now);
    out = (Out)OUT(note);
    put_whole(&out, (unsigned)moon_lit(phase)), put(&out, "% lit");
    cell(SECOND, TOP + 2 * TALL, 162, "Moon", moon_name(phase), "", note, true);
    moon(340, TOP + 2 * TALL + 22, 7, phase, ink, muted);

    char first[24] = "\u2014", last[24] = "\u2014";
    *note = 0;
    if (locate(&settings.place, &latitude, &longitude) && sun_times(latitude, longitude, local_day(now), &rise, &set)) {
        out = (Out)OUT(first), put_clock(&out, rise, true);
        out = (Out)OUT(last), put_clock(&out, set, true);
        out = (Out)OUT(note), put_whole(&out, (set - rise) / HOUR), put(&out, " h "), put_whole(&out, (set - rise) % HOUR / MINUTE), put(&out, " min of daylight");
    }
    cell(SIDE, TOP + 3 * TALL, 150, "Sunrise", first, "", "", false);
    cell(SECOND, TOP + 3 * TALL, 162, "Sunset", last, "", note, false);

    if (settings.clouds) {
        const CloudHour *nearest = clouds_near(clouds, cloud_count, now), *later = clouds_near(clouds, cloud_count, now + 4 * HOUR);
        Short cover = { "\u2014" };
        out = (Out)OUT(cover.text);
        if (nearest) put_fixed(&out, nearest->cover, 0);
        cell(SIDE, TOP + 4 * TALL, 150, "Cloud cover", cover.text, nearest ? "%" : "", nearest ? cloud_height(nearest) : "", false);
        out = (Out)OUT(note), *note = 0;
        if (nearest && later) put(&out, later->cover - nearest->cover > 10 ? "More cloud in 4 h" : later->cover - nearest->cover < -10 ? "Less cloud in 4 h" : "About the same in 4 h");
        cell(SECOND, TOP + 4 * TALL, 162, "Sky", nearest ? cloud_word(nearest->cover) : "\u2014", "", note, true);
        target(SIDE - 6, 482, 160, 24, OPEN_CREDIT, 0);
        text_at(SIDE, 498, "Clouds by Open-Meteo.com", 11, PLAIN, muted, LEFT, 0);
    }
    button(302, 478, UP, GO_WEATHER, 0);
    button(336, 478, ROUND, REFRESH, 0);
}

/* ---- Settings ---- */

static void row(int y, int h, const char *title, const char *value, const char *hint, Act act) {
    if (act) target(12, y, WIDTH - 24, h, act, 0);
    int base = y + (*hint ? 19 : h / 2 + 5);
    text_at(SIDE, base, title, 13, PLAIN, ink, LEFT, 0);
    text_at(SIDE, base + 16, hint, 11, PLAIN, muted, LEFT, 285);
    text_at(WIDTH - SIDE - (act ? 16 : 0), base, value, 13, PLAIN, muted, RIGHT, 215);
    if (act && *value) chevron(WIDTH - SIDE - 11, (float)base - 11, 13, 1.15f, muted);
}

static void settings_page(void) {
    char hint[24], calls[40];
    Out out = OUT(hint);
    key_hint(&settings, &out);
    out = (Out)OUT(calls), put_whole(&out, calls_today(&record, unix_now())), put(&out, " of 1000");
    bar("Settings");
    int y = 50;
    row(y, 34, "Name", settings.name[0] ? settings.name : "None", "", GO_NAME), y += 34;
    row(y, 34, "Place", settings.place.name, "", GO_PLACE), y += 34;
    row(y, 34, "Weather key", hint, "", GO_KEY), y += 34;
    row(y, 34, "Calls today", calls, "", NOTHING), y += 38;
    fill(SIDE, y, 336, 1, hairline), y += 4;
    row(y, 48, "Alerts", "", "Waits by the clock, checks twice an hour", SET_ALERTS), toggle(y + 13, settings.alerts), y += 48;
    row(y, 34, "Alert levels", " ", "", GO_LEVELS), y += 34;
    row(y, 34, "Start with Windows", "", "", SET_START), toggle(y + 6, starts_up), y += 34;
    row(y, 48, "Cloud info", "", "Sends your rough position to Open-Meteo", SET_CLOUDS), toggle(y + 13, settings.clouds), y += 52;
    fill(SIDE, y, 336, 1, hairline), y += 10;
    for (int i = 0; i < THEMES; i++) {
        float x = (float)(SIDE + i * 60);
        target((int)x - 3, y - 3, 42, 42, SET_THEME, i);
        rounded(x, (float)y, 36, 36, 18, themes[i].paper, false);
        rounded(x, (float)y, 36, 36, 18, mix(paper, 0x808080, 150), true);
        float size = i == settings.theme ? 18 : 10;
        rounded(x + 18 - size / 2, (float)y + 18 - size / 2, size, size, size / 2, themes[i].ink, false);
    }
    y += 44;
    row(y, 34, "Top button", settings.cycle ? "All themes" : "Light and dark", "", SET_CYCLE), y += 38;
    fill(SIDE, y, 336, 1, hairline), y += 4;
    row(y, 32, "Quit Subdio Lite", "", "", QUIT);
}

static void levels_page(void) {
    static const char *const names[ALERTS] = { "Heavy rain above", "Rain above", "Heat from", "Cold from", "Wind from" };
    static const char *const units[ALERTS] = { " mm/min", " mm/min", "\u00b0C", "\u00b0C", " km/h" };
    bar("Alert levels");
    for (int i = 0; i < ALERTS; i++) {
        int y = 56 + i * 44;
        char value[32];
        Out out = OUT(value);
        put_fixed(&out, settings.levels.at[i], i < HOT ? 2 : 0), put(&out, units[i]);
        text_at(SIDE, y + 26, names[i], 13, PLAIN, ink, LEFT, 0);
        text_at(282, y + 26, value, 13, PLAIN, ink, RIGHT, 0);
        button(294, y + 6, DASH, LESS, i), button(330, y + 6, PLUS, MORE, i);
        fill(SIDE, y + 44, 336, 1, hairline);
    }
    paragraph(SIDE, 290, 336, "Each kind of alert is sent at most once in three hours.", 12, muted);
    wide_button(330, "Back to the usual levels", USUAL, false, false);
}

/* ---- Name, key and place ---- */

typedef struct { int y, size; } Field; /* Where the text box is, and how big its letters are. */

static Field field_of(Page p) { return p == NAME ? (Field){ 156, 22 } : p == KEY ? (Field){ 262, 14 } : (Field){ 150, 15 }; }

static void underline(void) {
    Field f = field_of(page);
    fill(SIDE, f.y + f.size * 3 / 2 + 6, 336, 1, mix(paper, ink, 120));
}

static void heading(const char *title, const char *hint) {
    text_at(SIDE, 92, title, 26, LIGHT, ink, LEFT, 336);
    paragraph(SIDE, 104, 336, hint, 13, muted);
}

static void adopt_page(void) {
    bar("");
    heading("Already set up?", "The full Subdio is on this PC. Lite can use the same name, key and place.");
    wide_button(170, "Use the same setup", CONTINUE, true, false);
    wide_button(214, "Start fresh", SKIP, false, false);
}

static void name_page(void) {
    bar(setting_up ? "" : "Name");
    heading("What should I call you?", "Only used to say hello. It stays on this PC.");
    underline();
    wide_button(216, setting_up ? "Continue" : "Save", CONTINUE, true, false);
    if (setting_up) wide_button(260, "Skip", SKIP, false, false);
}

static void key_page(void) {
    bar(setting_up ? "" : "Weather key");
    heading(setting_up ? "Add your weather key" : "Change your weather key",
        "Subdio reads live stations through Weather Union, which gives each person their own free key.");
    paragraph(SIDE, 154, 336, "1.  Sign in to the dashboard.\n2.  Click Onboard and finish signing up.\n3.  Copy your API key and paste it below.", 13, muted);
    target(SIDE - 8, 222, 154, 26, OPEN_DASHBOARD, 0);
    text_at(SIDE, 239, "Open the dashboard", 13, STRONG, ink, LEFT, 0);
    fill(SIDE, 242, text_width("Open the dashboard", 13, STRONG), 1, mix(paper, ink, 102));
    underline();
    text_at(SIDE, 314, message, 12, STRONG, ink, LEFT, 336);
    wide_button(330, asking ? "Checking" : setting_up ? "Continue" : "Save", CONTINUE, true, asking);
}

static void place_page(void) {
    bar(setting_up ? "" : "Place");
    heading("Where are you?", "Search for a city, an area or a landmark.");
    underline();
    for (int i = 0; i < found_count; i++) {
        int y = 186 + i * 42;
        if (hit_count < COUNT(hits)) hits[hit_count++] = (Hit){ 12, (short)y, WIDTH - 24, 42, PICK, (unsigned char)i };
        if (i == chosen) rounded(12, (float)y, WIDTH - 24, 42, 10, mix(paper, ink, 23), false);
        text_at(SIDE, y + 18, found[i].title, 13, STRONG, ink, LEFT, found[i].rain_only ? 260 : 330);
        text_at(SIDE, y + 33, found[i].detail, 11, PLAIN, muted, LEFT, found[i].rain_only ? 260 : 330);
        if (found[i].rain_only) text_at(WIDTH - SIDE, y + 25, "Rain only", 11, PLAIN, muted, RIGHT, 0);
    }
    text_at(SIDE, 186 + found_count * 42 + 24, message, 12, STRONG, ink, LEFT, 336);
    if (online) text_at(SIDE, 506, "Some places \u00a9 OpenStreetMap", 11, PLAIN, muted, LEFT, 0);
}

static void draw_page(void) {
    static void (*const pages[])(void) = {
        weather_page, details_page, settings_page, levels_page, adopt_page, name_page, key_page, place_page,
    };
    const Theme *t = &themes[settings.theme];
    paper = t->paper, ink = t->ink, muted = t->muted, hairline = mix(paper, ink, 31);
    hit_count = 0;
    fill(0, 0, WIDTH, HEIGHT, paper);
    pages[page]();
}
