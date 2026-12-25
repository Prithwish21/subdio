#include "logic.h"

/* From msvcrt.dll, which every Windows has. */
double acos(double), asin(double), atan2(double, double), cos(double), exp(double), floor(double), log(double), sin(double);
size_t strlen(const char *);
void *memmove(void *, const void *, size_t);

#define PI 3.14159265358979323846

/* ------------------------------------------------------------------ Text */

void put(Out *out, const char *text) {
    char *start = out->at;
    while (*text && out->at < out->end) *out->at++ = *text++;
    /* Out of room inside a character: take back the part of it that was written. */
    if ((*text & 0xc0) == 0x80) {
        while (out->at > start && (out->at[-1] & 0xc0) == 0x80) out->at--;
        if (out->at > start) out->at--;
    }
    *out->at = 0;
}

void put_whole(Out *out, unsigned value) {
    char digits[12];
    int at = sizeof digits;
    digits[--at] = 0;
    do digits[--at] = (char)('0' + value % 10);
    while (value /= 10);
    put(out, digits + at);
}

void put_fixed(Out *out, double value, int decimals) {
    unsigned scale = 1;
    for (int i = 0; i < decimals; i++) scale *= 10;
    double size = value < 0 ? -value : value;
    if (!(size * scale < 4e9)) size = 0; /* Too big, or not a number. */
    unsigned whole = (unsigned)(size * scale + 0.5);
    if (value < 0 && whole) put(out, "-");
    put_whole(out, whole / scale);
    if (!decimals) return;
    put(out, ".");
    for (scale /= 10; scale; scale /= 10) {
        char digit[2] = { (char)('0' + whole / scale % 10), 0 };
        put(out, digit);
    }
}

void copy(char *to, size_t size, const char *from) {
    Out out = { to, to + size - 1 };
    put(&out, from);
}

bool same(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static bool is_digit(char c) { return c >= '0' && c <= '9'; }

/* The text after `prefix`, or NULL if it doesn't start with it. */
static const char *after(const char *text, const char *prefix) {
    while (*prefix) if (*text++ != *prefix++) return NULL;
    return text;
}

bool contains(const char *text, const char *words) {
    for (; *text; text++) {
        const char *a = text, *b = words;
        while (*b && lower(*a) == *b) a++, b++;
        if (!*b) return true;
    }
    return false;
}

const char *read_number(const char *p, double *value) {
    bool negative = *p == '-', point = false, seen = false;
    if (*p == '-' || *p == '+') p++;
    double number = 0;
    int power = 0, digits = 0;
    for (;; p++) {
        if (is_digit(*p)) {
            seen = true;
            /* A double holds 15 digits exactly; the rest only move the point. */
            if (digits < 15) {
                number = number * 10 + (*p - '0');
                digits += number > 0;
                power -= point;
            } else power += !point;
        } else if (*p == '.' && !point) point = true;
        else break;
    }
    if (!seen) return NULL;
    if ((*p == 'e' || *p == 'E') && (is_digit(p[1]) || ((p[1] == '-' || p[1] == '+') && is_digit(p[2])))) {
        bool down = *++p == '-';
        if (!is_digit(*p)) p++;
        int exponent = 0;
        for (; is_digit(*p); p++) if (exponent < 1000) exponent = exponent * 10 + (*p - '0');
        power += down ? -exponent : exponent;
    }
    if (power > 300 || power < -300) return NULL;
    double scale = 1;
    for (int i = power < 0 ? -power : power; i > 0; i--) scale *= 10;
    number = power < 0 ? number / scale : number * scale;
    if (number > 1e300) return NULL;
    *value = negative ? -number : number;
    return p;
}

void age(Out *out, Time seconds) {
    if (seconds < MINUTE) put(out, "just now");
    else if (seconds < HOUR) put_whole(out, seconds / MINUTE), put(out, " min ago");
    else if (seconds < DAY) put_whole(out, seconds / HOUR), put(out, " h ago");
    else put(out, "over a day ago");
}

/* ------------------------------------------------------------------ JSON */

static const char *space(const char *p) {
    while (*p == ' ' || (*p >= '\t' && *p <= '\r')) p++;
    return p;
}

/* From an opening quote to just after the closing one. */
static const char *skip_string(const char *p) {
    for (p++; *p != '"'; p++) {
        if (!*p) return NULL;
        if (*p == '\\' && !*++p) return NULL;
    }
    return p + 1;
}

static const char *skip(const char *p) {
    int depth = 0;
    do {
        p = space(p);
        if (*p == '"') {
            if (!(p = skip_string(p))) return NULL;
        } else if (*p == '{' || *p == '[') depth++, p++;
        else if (*p == '}' || *p == ']') {
            if (--depth < 0) return NULL;
            p++;
        } else if (*p == ',' || *p == ':') {
            if (!depth) return NULL;
            p++;
        } else {
            const char *start = p;
            while ((*p >= '0' && *p <= '9') || (lower(*p) >= 'a' && lower(*p) <= 'z') || *p == '-' || *p == '+' || *p == '.') p++;
            if (p == start) return NULL;
        }
    } while (depth);
    return p;
}

const char *json_get(const char *p, const char *key) {
    if (!p || *(p = space(p)) != '{') return NULL;
    p = space(p + 1);
    while (*p == '"') {
        const char *rest = after(p + 1, key);
        bool found = rest && *rest == '"';
        if (!(p = skip_string(p)) || *(p = space(p)) != ':') return NULL;
        p = space(p + 1);
        if (found) return p;
        if (!(p = skip(p)) || *(p = space(p)) != ',') return NULL;
        p = space(p + 1);
    }
    return NULL;
}

const char *json_first(const char *p) {
    if (!p || *(p = space(p)) != '[') return NULL;
    p = space(p + 1);
    return *p == ']' || !*p ? NULL : p;
}

const char *json_after(const char *p) {
    if (!p || !(p = skip(p)) || *(p = space(p)) != ',') return NULL;
    return space(p + 1);
}

bool json_number(const char *p, double *number) {
    return p && (is_digit(*p) || *p == '-') && read_number(p, number);
}

static int hex4(const char *p) {
    int value = 0;
    for (int i = 0; i < 4; i++) {
        char c = lower(p[i]);
        int digit = is_digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0) return -1;
        value = value * 16 + digit;
    }
    return value;
}

bool json_text(const char *p, char *to, size_t size) {
    *to = 0;
    if (!p || *p != '"' || !skip_string(p)) return false;
    Out out = { to, to + size - 1 };
    for (p++; *p != '"';) {
        char piece[5] = { 0 };
        if (*p != '\\') {
            /* One whole character, however many bytes it has. */
            int n = 0;
            do piece[n++] = *p++;
            while (n < 4 && (*p & 0xc0) == 0x80);
        } else {
            char c = p[1];
            p += 2;
            int code = c == 'u' ? hex4(p) : -1;
            if (c != 'u') piece[0] = c == 'n' || c == 't' || c == 'r' || c == 'b' || c == 'f' ? ' ' : c;
            else if (code < 0) return false;
            else {
                p += 4;
                if (code >= 0xd800 && code < 0xdc00 && p[0] == '\\' && p[1] == 'u') {
                    int second = hex4(p + 2);
                    if (second >= 0xdc00 && second < 0xe000) code = 0x10000 + ((code - 0xd800) << 10) + second - 0xdc00, p += 6;
                }
                if (code < 0x80) piece[0] = (char)(code < ' ' ? ' ' : code);
                else if (code < 0x800) piece[0] = (char)(0xc0 | code >> 6), piece[1] = (char)(0x80 | (code & 63));
                else if (code < 0x10000) {
                    if (code >= 0xd800 && code < 0xe000) code = 0xfffd;
                    piece[0] = (char)(0xe0 | code >> 12), piece[1] = (char)(0x80 | (code >> 6 & 63)), piece[2] = (char)(0x80 | (code & 63));
                } else {
                    piece[0] = (char)(0xf0 | code >> 18), piece[1] = (char)(0x80 | (code >> 12 & 63));
                    piece[2] = (char)(0x80 | (code >> 6 & 63)), piece[3] = (char)(0x80 | (code & 63));
                }
            }
        }
        put(&out, piece);
    }
    return true;
}

/* ------------------------------------------------------------------ HTTP */

/* If `line` is the header `name`, the text of its value. */
static const char *header(const char *line, const char *name) {
    while (*name && lower(*line) == *name) line++, name++;
    if (*name || *line != ':') return NULL;
    do line++;
    while (*line == ' ' || *line == '\t');
    return line;
}

int http_answer(char *text, size_t length, bool ended, char **body) {
    char *end = text + length, *p = text;
    const char *rest = after(text, "HTTP/1.");
    if (!rest || !rest[0] || rest[1] != ' ' || !is_digit(rest[2]) || !is_digit(rest[3]) || !is_digit(rest[4])) return 0;
    int status = (rest[2] - '0') * 100 + (rest[3] - '0') * 10 + rest[4] - '0';

    bool chunked = false;
    double size = -1;
    for (;;) {
        while (*p && *p != '\n') p++;
        if (!*p) return 0;
        p++;
        if (p[0] == '\r' && p[1] == '\n') break;
        const char *value;
        if ((value = header(p, "content-length")) && !read_number(value, &size)) return 0;
        if ((value = header(p, "transfer-encoding"))) chunked = lower(*value) == 'c';
    }
    p += 2;
    *body = p;
    if (!chunked) {
        if (size < 0) return ended ? status : 0;
        if (size > (double)(end - p)) return 0;
        p[(size_t)size] = 0;
        return status;
    }
    /* First see whether every chunk is here, then join them in place. */
    for (int joining = 0; joining < 2; joining++) {
        char *from = p, *to = p;
        for (;;) {
            size_t chunk = 0;
            int digits = 0;
            for (;; from++, digits++) {
                char c = lower(*from);
                if (is_digit(c)) chunk = chunk * 16 + (size_t)(c - '0');
                else if (c >= 'a' && c <= 'f') chunk = chunk * 16 + (size_t)(c - 'a') + 10;
                else break;
            }
            while (*from && *from != '\n') from++;
            if (!digits || digits > 6 || !*from) return 0;
            from++;
            if (!chunk) break;
            if ((size_t)(end - from) < chunk + 2) return 0;
            if (joining) memmove(to, from, chunk);
            to += chunk;
            from += chunk + 2;
        }
        if (joining) *to = 0;
    }
    return status;
}

/* --------------------------------------------------------------- Weather */

Problem read_weather(int status, const char *body, Reading *reading) {
    /* The firewall answers with a web page, the service itself with JSON. It
       turns a PC away before the key is looked at, so that says nothing about the key. */
    if (status == 403 && *space(body) == '<') return REFUSED;
    if (status == 401 || status == 403) return BAD_KEY;
    if (status == 429) return QUOTA;
    if (status == 400 || status == 404) return UNSUPPORTED;
    if (status != 200) return UNAVAILABLE;

    /* "Not supported" comes with zeros in place of data, so look at the message first. */
    char message[160];
    json_text(json_get(body, "message"), message, sizeof message);
    if (contains(message, "not supported")) return UNSUPPORTED;
    if (contains(message, "temporarily unavailable")) return UNAVAILABLE;

    static const char *const names[FIELDS] = {
        "temperature", "humidity", "wind_speed", "wind_direction",
        "rain_intensity", "rain_accumulation", "aqi_pm_2_point_5", "aqi_pm_10",
    };
    const char *data = json_get(body, "locality_weather_data");
    Reading found = { .has = 0 };
    for (int i = 0; i < FIELDS; i++) {
        double value;
        if (!json_number(json_get(data, names[i]), &value)) continue;
        found.value[i] = (float)value;
        found.has |= 1u << i;
    }
    if (!(found.has & ((1u << PM25) - 1))) return UNAVAILABLE;
    *reading = found;
    return FINE;
}

Look look_of(const Reading *r, int hour, int cover, const char **label) {
    float rain = has(r, RAIN) ? r->value[RAIN] : 0;
    if (rain > 0.25f) return *label = "Heavy rain", POURING;
    if (rain > 0) return *label = "Rain", RAINY;
    if (has(r, WIND) && r->value[WIND] >= 8) return *label = "Windy", WINDY;
    if (has(r, HUMIDITY) && r->value[HUMIDITY] >= 85) return *label = "Humid haze", HAZE;
    /* With no humidity sensor all we know is that it isn't raining. */
    if (!has(r, HUMIDITY)) return *label = "No rain", DRY;
    bool day = hour >= 6 && hour < 18;
    /* The stations can't see clouds, so "clear" only means that it is dry. */
    if (cover >= 65) return *label = "Cloudy", CLOUDY;
    *label = cover >= 35 ? "Partly cloudy" : day ? "Clear" : "Clear night";
    return day ? CLEAR_DAY : CLEAR_NIGHT;
}

const Levels usual_levels = { { 0.25f, 0.05f, 38, 8, 36 } };
const char *const alert_titles[ALERTS] = { "Heavy rain", "Rain starting", "Extreme heat", "Cold wave", "High wind" };

int find_alerts(const Reading *r, const Levels *levels, int found[ALERTS]) {
    int count = 0;
    if (has(r, RAIN)) {
        if (r->value[RAIN] > levels->at[HEAVY]) found[count++] = HEAVY;
        else if (r->value[RAIN] > levels->at[WET]) found[count++] = WET;
    }
    if (has(r, TEMPERATURE)) {
        if (r->value[TEMPERATURE] >= levels->at[HOT]) found[count++] = HOT;
        else if (r->value[TEMPERATURE] <= levels->at[COLD]) found[count++] = COLD;
    }
    /* A hair of room, because old processors calculate with more digits than they store. */
    if (has(r, WIND) && r->value[WIND] * 3.6 > levels->at[GUST] - 0.01) found[count++] = GUST;
    return count;
}

void alert_detail(Out *out, const Reading *r, int alert) {
    if (alert == HEAVY || alert == WET) put_fixed(out, r->value[RAIN], 2), put(out, " mm/min");
    else if (alert == GUST) put_fixed(out, r->value[WIND] * 3.6, 0), put(out, " km/h");
    else put_fixed(out, r->value[TEMPERATURE], 1), put(out, "\u00b0C");
}

void nudge(Levels *levels, int alert, int steps) {
    static const struct { float step, low, high; } range[ALERTS] = {
        { 0.05f, 0.05f, 5 }, { 0.05f, 0, 5 }, { 1, -10, 60 }, { 1, -30, 50 }, { 2, 2, 200 },
    };
    float *at = levels->at;
    /* Work in whole steps, so that adding 0.05 many times stays exact. */
    float now = (float)floor(at[alert] / range[alert].step + 0.5) + (float)steps;
    now *= range[alert].step;
    if (now < range[alert].low) now = range[alert].low;
    if (now > range[alert].high) now = range[alert].high;
    if (alert == HEAVY && now < at[WET]) now = at[WET];
    if (alert == WET && now > at[HEAVY]) now = at[HEAVY];
    if (alert == HOT && now <= at[COLD]) now = at[COLD] + 1;
    if (alert == COLD && now >= at[HOT]) now = at[HOT] - 1;
    at[alert] = now;
}

/* -------------------------------------------------------------- Settings */

/* The same six themes as the full Subdio, in the same order. */
const Theme themes[THEMES] = {
    { "Black", 0x000000, 0x0a0a0a, 0xffffff, 0x888888, true },
    { "White", 0xffffff, 0xf7f7f7, 0x000000, 0x666666, false },
    { "Monsoon", 0x12303a, 0x173843, 0xe4f3f2, 0x95b8ba, true },
    { "Indigo", 0x20205a, 0x282866, 0xecebff, 0xaeade0, true },
    { "Marigold", 0xf6b11f, 0xf9bc3a, 0x241500, 0x5c3d00, false },
    { "Lotus", 0xf6ccd6, 0xf9d8e0, 0x43091f, 0x7d3b56, false },
};

void settings_default(Settings *s) {
    *s = (Settings){ .light = 1, .alerts = true, .levels = usual_levels };
}

void set_theme(Settings *s, int theme) {
    s->theme = theme;
    /* Remembered so the light/dark button returns to the pair you like. */
    *(themes[theme].dark ? &s->dark : &s->light) = theme;
}

int next_theme(const Settings *s) {
    if (s->cycle) return (s->theme + 1) % THEMES;
    return themes[s->theme].dark ? s->light : s->dark;
}

void key_hint(const Settings *s, Out *out) {
    size_t length = strlen(s->key);
    if (!length) return;
    if (length < 12) {
        put(out, "\u2022\u2022\u2022\u2022");
        return;
    }
    char start[5] = { s->key[0], s->key[1], s->key[2], s->key[3], 0 };
    put(out, start);
    put(out, "\u2026");
    put(out, s->key + length - 4);
}

bool same_spot(const Place *a, const Place *b) {
    if (a->station[0] || b->station[0]) return same(a->station, b->station);
    return a->latitude == b->latitude && a->longitude == b->longitude;
}

/* A station ID, or a point with 4 decimals, which is about 10 metres. */
void spot(Out *out, const Place *place) {
    if (place->station[0]) {
        put(out, place->station);
        return;
    }
    put_fixed(out, place->latitude, 4);
    put(out, ",");
    put_fixed(out, place->longitude, 4);
}

/* Finds `key=` at the start of a line and copies the rest of that line. */
static bool field(const char *text, const char *key, char *to, size_t size) {
    *to = 0;
    for (const char *line = text; *line;) {
        const char *value = after(line, key);
        if (value && *value == '=') {
            Out out = { to, to + size - 1 };
            for (value++; *value && *value != '\r' && *value != '\n';) {
                char piece[5] = { 0 };
                int n = 0;
                do piece[n++] = *value++;
                while (n < 4 && (*value & 0xc0) == 0x80);
                put(&out, piece);
            }
            return true;
        }
        while (*line && *line != '\n') line++;
        if (*line) line++;
    }
    return false;
}

static int whole_field(const char *text, const char *key, int missing, int limit) {
    char value[24];
    double number;
    if (!field(text, key, value, sizeof value) || !read_number(value, &number)) return missing;
    return number >= 0 && number < limit ? (int)number : missing;
}

static void put_field(Out *out, const char *key, const char *value) {
    put(out, key);
    put(out, "=");
    put(out, value);
    put(out, "\n");
}

static void put_whole_field(Out *out, const char *key, unsigned value) {
    char digits[12];
    Out o = OUT(digits);
    put_whole(&o, value);
    put_field(out, key, digits);
}

static const char *const level_names[ALERTS] = { "heavy", "rain", "heat", "cold", "wind" };

void settings_write(const Settings *s, Out *out) {
    char text[48];
    if (s->named) put_field(out, "name", s->name);
    if (s->key[0]) put_field(out, "key", s->key);
    if (s->placed) {
        Out o = OUT(text);
        spot(&o, &s->place);
        put_field(out, "place", s->place.name);
        put_field(out, "spot", text);
    }
    put_whole_field(out, "theme", (unsigned)s->theme);
    put_whole_field(out, "light", (unsigned)s->light);
    put_whole_field(out, "dark", (unsigned)s->dark);
    put_whole_field(out, "cycle", s->cycle);
    put_whole_field(out, "alerts", s->alerts);
    put_whole_field(out, "clouds", s->clouds);
    for (int i = 0; i < ALERTS; i++) {
        Out o = OUT(text);
        put_fixed(&o, s->levels.at[i], 2);
        put_field(out, level_names[i], text);
    }
}

/* Any damaged or missing line keeps its default: the app must always start. */
void settings_read(Settings *s, const char *text) {
    char value[96];
    settings_default(s);
    s->named = field(text, "name", s->name, sizeof s->name);
    field(text, "key", s->key, sizeof s->key);
    field(text, "place", s->place.name, sizeof s->place.name);
    if (field(text, "spot", value, sizeof value)) {
        Suggestion found;
        if (read_spot(value, &found)) {
            s->placed = true;
            char name[sizeof s->place.name];
            copy(name, sizeof name, s->place.name);
            s->place = found.places[0];
            if (name[0]) copy(s->place.name, sizeof s->place.name, name);
        }
    }
    s->theme = whole_field(text, "theme", 0, THEMES);
    s->light = whole_field(text, "light", 1, THEMES);
    s->dark = whole_field(text, "dark", 0, THEMES);
    if (themes[s->light].dark) s->light = 1;
    if (!themes[s->dark].dark) s->dark = 0;
    s->cycle = whole_field(text, "cycle", 0, 2);
    s->alerts = whole_field(text, "alerts", 1, 2);
    s->clouds = whole_field(text, "clouds", 0, 2);
    for (int i = 0; i < ALERTS; i++) {
        double number;
        if (field(text, level_names[i], value, sizeof value) && read_number(value, &number)) s->levels.at[i] = (float)number;
        nudge(&s->levels, i, 0);
    }
}

bool settings_adopt(Settings *s, const char *json) {
    Settings found;
    settings_default(&found);
    char text[96];
    double value;
    if (!json_text(json_get(json, "api_key"), found.key, sizeof found.key) || !found.key[0]) return false;
    found.named = json_text(json_get(json, "name"), found.name, sizeof found.name);

    const char *location = json_get(json, "location");
    Place *place = &found.place;
    json_text(json_get(location, "name"), place->name, sizeof place->name);
    if (json_text(json_get(location, "id"), text, sizeof text) && strlen(text) < sizeof place->station) {
        copy(place->station, sizeof place->station, text);
        found.placed = place->station[0] != 0;
    } else {
        found.placed = json_number(json_get(location, "latitude"), &place->latitude)
            && json_number(json_get(location, "longitude"), &place->longitude);
    }

    json_text(json_get(json, "theme"), text, sizeof text);
    for (int i = 0; i < THEMES; i++) if (contains(themes[i].name, text) && text[0]) set_theme(&found, i);
    const char *cycle = json_get(json, "cycle_themes"), *alerts = json_get(json, "notifications");
    found.cycle = cycle && *cycle == 't';
    found.alerts = !alerts || *alerts == 't';

    static const char *const names[ALERTS] = { "heavy_rain", "rain", "heat", "cold", "wind" };
    const char *levels = json_get(json, "thresholds");
    for (int i = 0; i < ALERTS; i++) {
        if (json_number(json_get(levels, names[i]), &value)) found.levels.at[i] = (float)(i == GUST ? value * 3.6 : value);
    }
    for (int i = 0; i < ALERTS; i++) nudge(&found.levels, i, 0);
    *s = found;
    return true;
}

/* ---------------------------------------------- What has been measured */

/* Seconds since `then`. A time in the future means the clock was moved back, so
   it counts as very old rather than blocking updates. */
static Time since(Time now, Time then) { return then > now ? 0xffffffff : now - then; }

static unsigned india_day(Time now) { return (now + 5 * HOUR + 30 * MINUTE) / DAY; }

static void roll(Record *r, Time now) {
    if (r->day == india_day(now)) return;
    r->day = india_day(now);
    r->used = 0;
    r->spent = false;
}

void record_call(Record *r, Time now) {
    roll(r, now);
    r->used++;
}

unsigned calls_today(const Record *r, Time now) { return r->day == india_day(now) ? r->used : 0; }

bool quota_blocked(const Record *r, Time now) {
    return r->day == india_day(now) && (r->spent || r->used >= DAILY_LIMIT);
}

bool may_tell(Record *r, int alert, Time now) {
    if (r->told[alert] && since(now, r->told[alert]) < 3 * HOUR) return false;
    r->told[alert] = now;
    return true;
}

void record_add(Record *r, const Reading *reading, Time now) {
    int kept = 0;
    for (int i = 0; i < r->count; i++) if (since(now, r->entry[i].at) < DAY) r->entry[kept++] = r->entry[i];
    r->count = kept;
    /* The newest reading always shows; it stays only if it is far enough from the one before. */
    if (kept >= 2 && r->entry[kept - 1].at - r->entry[kept - 2].at < 9 * MINUTE) r->count--;
    if (r->count == HISTORY) {
        memmove(r->entry, r->entry + 1, sizeof(Entry) * (HISTORY - 1));
        r->count--;
    }
    r->entry[r->count++] = (Entry){ now, *reading };
}

void record_write(const Record *r, const Place *place, Out *out) {
    char text[48];
    Out o = OUT(text);
    spot(&o, place);
    put_field(out, "spot", text);
    put_whole_field(out, "day", r->day);
    put_whole_field(out, "used", r->used);
    put_whole_field(out, "spent", r->spent);
    put(out, "told=");
    for (int i = 0; i < ALERTS; i++) put_whole(out, r->told[i]), put(out, " ");
    put(out, "\n");
    /* One line for each reading: when, then each value, or - if it is missing. */
    for (int i = 0; i < r->count; i++) {
        put(out, "@");
        put_whole(out, r->entry[i].at);
        for (int f = 0; f < FIELDS; f++) {
            put(out, " ");
            if (has(&r->entry[i].reading, f)) put_fixed(out, r->entry[i].reading.value[f], 3);
            else put(out, "-");
        }
        put(out, "\n");
    }
}

void record_read(Record *r, const Place *place, const char *text) {
    char value[96], wanted[48];
    double number;
    *r = (Record){ .count = 0 };
    if (field(text, "day", value, sizeof value) && read_number(value, &number) && number >= 0 && number < 100000) r->day = (unsigned)number;
    r->used = (unsigned)whole_field(text, "used", 0, 1000000);
    r->spent = whole_field(text, "spent", 0, 2);
    field(text, "told", value, sizeof value);
    const char *p = value;
    for (int i = 0; i < ALERTS && (p = read_number(space(p), &number)); i++) {
        if (number >= 0 && number < 4e9) r->told[i] = (Time)number;
    }
    /* The readings belong to one place. After a change of place they are of no use. */
    Out o = OUT(wanted);
    spot(&o, place);
    if (!field(text, "spot", value, sizeof value) || !same(value, wanted)) return;
    for (p = text; *p && r->count < HISTORY;) {
        if (*p == '@') {
            Entry entry = { .at = 0 };
            const char *at = read_number(p + 1, &number);
            if (at && number >= 0 && number < 4e9) {
                entry.at = (Time)number;
                for (int f = 0; f < FIELDS && *at == ' '; f++) {
                    const char *next = read_number(++at, &number);
                    if (next) entry.reading.value[f] = (float)number, entry.reading.has |= 1u << f, at = next;
                    else if (*at == '-') at++;
                }
                bool later = !r->count || entry.at > r->entry[r->count - 1].at;
                if (entry.reading.has && later) r->entry[r->count++] = entry;
            }
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
}

/* -------------------------------------------------- When to ask again */

/* Older readings no longer count as "it is raining now" or as a live alert. */
#define ALERT_AGE (45 * MINUTE)

int live_alerts(const Settings *s, const Record *r, Time now, int found[ALERTS]) {
    if (!r->count || since(now, r->entry[r->count - 1].at) > ALERT_AGE) return 0;
    return find_alerts(&r->entry[r->count - 1].reading, &s->levels, found);
}

static int left(Time whole, Time gone) { return gone >= whole ? 0 : (int)(whole - gone); }

int due(const Settings *s, const Record *r, const Attempts *a, Trigger trigger, bool hidden, Time now, int hour) {
    if (!s->placed || !s->key[0]) return NEVER;
    if (quota_blocked(r, now)) return DAY - (int)((now + 5 * HOUR + 30 * MINUTE) % DAY);
    const Entry *entry = r->count ? &r->entry[r->count - 1] : NULL;
    Time success = entry ? since(now, entry->at) : 0xffffffff;
    Time attempt = a->last ? since(now, a->last) : 0xffffffff;
    if (trigger == MANUAL) return left(2 * MINUTE, success < attempt ? success : attempt);
    /* Asking again can't fix a wrong key or an uncovered place. */
    if (a->problem == BAD_KEY || a->problem == UNSUPPORTED) return NEVER;
    if (a->failures > 0) {
        static const short wait[] = { 2, 5, 15, 30 };
        int i = a->failures > COUNT(wait) ? COUNT(wait) - 1 : a->failures - 1;
        return left((Time)wait[i] * MINUTE, attempt);
    }
    int found[ALERTS];
    bool raining = entry && success <= ALERT_AGE && has(&entry->reading, RAIN) && entry->reading.value[RAIN] > 0;
    Time every = 15 * MINUTE;
    if (raining) every = 5 * MINUTE;
    else if (hidden || hour < 6) every = 30 * MINUTE;
    else if (live_alerts(s, r, now, found)) every = 5 * MINUTE;
    if (trigger == OPENED && every > 15 * MINUTE) every = 15 * MINUTE;
    return left(every, success);
}

void attempt_done(Attempts *a, Record *r, Problem problem, Time now) {
    a->last = now;
    a->problem = problem;
    if (problem == QUOTA) roll(r, now), r->spent = true;
    else if (problem == FINE) a->failures = 0;
    else a->failures++;
}

/* ------------------------------------------------------------------- Sky */

/* Apparent temperature in the shade, as Australia's Bureau of Meteorology defines it. */
bool feels_like(const Reading *r, double *degrees) {
    if (!has(r, TEMPERATURE) || !has(r, HUMIDITY)) return false;
    double t = r->value[TEMPERATURE];
    double vapour = r->value[HUMIDITY] / 100 * 6.105 * exp(17.27 * t / (237.7 + t));
    *degrees = t + 0.33 * vapour - 0.7 * (has(r, WIND) ? r->value[WIND] : 0) - 4;
    return true;
}

/* The temperature at which this air would start to form dew (Magnus formula). */
bool dew_point(const Reading *r, double *degrees) {
    if (!has(r, TEMPERATURE) || !has(r, HUMIDITY) || r->value[HUMIDITY] <= 0) return false;
    double t = r->value[TEMPERATURE];
    double gamma = log(r->value[HUMIDITY] / 100) + 17.62 * t / (243.12 + t);
    *degrees = 243.12 * gamma / (17.62 - gamma);
    return true;
}

typedef struct { float below; const char *word; } Step;

/* The first word whose limit is above the value, or the last one. */
static const char *word_for(double value, const Step *steps, int count) {
    for (int i = 0; i < count - 1; i++) if (value < steps[i].below) return steps[i].word;
    return steps[count - 1].word;
}

const char *comfort(double dew) {
    static const Step steps[] = { { 10, "Dry" }, { 16, "Comfortable" }, { 20, "Humid" }, { 24, "Muggy" }, { 0, "Oppressive" } };
    return word_for(dew, steps, COUNT(steps));
}

/* The Beaufort scale. */
const char *wind_name(double speed) {
    static const Step steps[] = {
        { 0.5f, "Calm" }, { 1.6f, "Light air" }, { 3.4f, "Light breeze" }, { 5.5f, "Gentle breeze" },
        { 8, "Moderate breeze" }, { 10.8f, "Fresh breeze" }, { 13.9f, "Strong breeze" }, { 17.2f, "Near gale" },
        { 20.8f, "Gale" }, { 24.5f, "Strong gale" }, { 0, "Storm" },
    };
    return word_for(speed, steps, COUNT(steps));
}

const char *compass(double degrees) {
    static const char *const points[] = {
        "north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west",
    };
    return points[(unsigned)(int)floor(degrees / 45 + 0.5) & 7];
}

/* The moon's age as a fraction of its cycle: 0 is new, 0.5 is full. */
double moon_phase(Time at) {
    double cycles = ((double)at - 947182440.0) / (29.530588853 * DAY); /* Since the new moon of 6 January 2000. */
    return cycles - floor(cycles);
}

const char *moon_name(double phase) {
    static const char *const names[] = {
        "New moon", "Waxing crescent", "First quarter", "Waxing gibbous",
        "Full moon", "Waning gibbous", "Last quarter", "Waning crescent",
    };
    return names[(int)floor(phase * 8 + 0.5) & 7];
}

int moon_lit(double phase) { return (int)floor((1 - cos(phase * 2 * PI)) * 50 + 0.5); }

bool sun_times(double latitude, double longitude, int day, Time *rise, Time *set) {
    const double rad = PI / 180;
    double noon = day - 10957 - longitude / 360; /* In days since 1 January 2000. */
    double anomaly = (357.5291 + 0.98560028 * noon) * rad;
    double centre = 1.9148 * sin(anomaly) + 0.02 * sin(2 * anomaly) + 0.0003 * sin(3 * anomaly);
    double ecliptic = anomaly + (centre + 180 + 102.9372) * rad;
    double transit = noon + 0.0053 * sin(anomaly) - 0.0069 * sin(2 * ecliptic);
    double declination = asin(sin(ecliptic) * sin(23.4397 * rad));
    /* The sun's edge shows when its centre is still 0.833 degrees below the horizon. */
    double cosine = (sin(-0.833 * rad) - sin(latitude * rad) * sin(declination)) / (cos(latitude * rad) * cos(declination));
    if (!(cosine >= -1 && cosine <= 1)) return false;
    double half = acos(cosine) / (2 * PI);
    *rise = (Time)((transit - half + 10957.5) * DAY);
    *set = (Time)((transit + half + 10957.5) * DAY);
    return true;
}

int read_clouds(const char *body, CloudHour hours[CLOUD_HOURS]) {
    const char *hourly = json_get(body, "hourly");
    const char *at[5] = {
        json_first(json_get(hourly, "time")), json_first(json_get(hourly, "cloud_cover")),
        json_first(json_get(hourly, "cloud_cover_low")), json_first(json_get(hourly, "cloud_cover_mid")),
        json_first(json_get(hourly, "cloud_cover_high")),
    };
    int count = 0;
    while (at[0] && count < CLOUD_HOURS) {
        double value[5];
        bool whole = true;
        for (int i = 0; i < 5; i++) {
            whole &= json_number(at[i], &value[i]);
            at[i] = json_after(at[i]);
        }
        if (!whole || value[0] < 0 || value[0] > 4e9) continue;
        hours[count++] = (CloudHour){ (Time)value[0], (float)value[1], (float)value[2], (float)value[3], (float)value[4] };
    }
    return count;
}

/* The hour closest to a moment, or NULL if none is within 90 minutes. */
const CloudHour *clouds_near(const CloudHour *hours, int count, Time at) {
    const CloudHour *best = NULL;
    Time gap = 90 * MINUTE + 1;
    for (int i = 0; i < count; i++) {
        Time away = hours[i].at > at ? hours[i].at - at : at - hours[i].at;
        if (away < gap) gap = away, best = &hours[i];
    }
    return best;
}

const char *cloud_word(double cover) {
    static const Step steps[] = {
        { 10, "Clear" }, { 35, "Mostly clear" }, { 65, "Partly cloudy" }, { 90, "Mostly cloudy" }, { 0, "Overcast" },
    };
    return word_for(cover, steps, COUNT(steps));
}

/* Which height has the most cloud. */
const char *cloud_height(const CloudHour *h) {
    if (h->cover < 10) return "Hardly any cloud";
    if (h->low >= h->middle && h->low >= h->high) return "Low, below 3 km";
    return h->middle >= h->high ? "Middle, 3 to 8 km" : "High, above 8 km";
}
