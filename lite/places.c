/* Finds places by name. The list is the full Subdio's src/stations.txt, built
   into the program as it is: "# City", then name|id|latitude|longitude|kind for
   each of its stations. A search reads through it from the start, which takes
   less than a millisecond, so nothing is ever unpacked into memory. */

#include "logic.h"

double cos(double);

#define TEXT_(x) #x
#define TEXT(x) TEXT_(x)
#define SYMBOL TEXT(__USER_LABEL_PREFIX__) "stations"
__asm__(".section .rdata,\"dr\"\n.globl " SYMBOL "\n" SYMBOL ":\n.incbin \"../src/stations.txt\"\n.byte 0\n.text\n");
extern const char stations[];

typedef struct { const char *name; double latitude, longitude; const char *others; } City;

/* The middle of each city, and other names people know it by, in the order of the list. */
static const City cities[] = {
    { "Delhi", 28.6315, 77.2167, "new delhi ncr" },
    { "Faridabad", 28.4089, 77.3178, "ncr" },
    { "Noida", 28.5708, 77.3261, "ncr" },
    { "Gurugram", 28.4595, 77.0266, "gurgaon ncr" },
    { "Ghaziabad", 28.6692, 77.4538, "ncr" },
    { "Kolkata", 22.5448, 88.3553, "calcutta" },
    { "Mumbai", 19.076, 72.8777, "bombay" },
    { "Navi Mumbai", 19.033, 73.0297, "new bombay" },
    { "Thane", 19.2183, 72.9781, "thana" },
    { "Bengaluru", 12.9716, 77.5946, "bangalore" },
    { "Pune", 18.5204, 73.8567, "poona" },
    { "Hyderabad", 17.4065, 78.4772, "secunderabad" },
    { "Chennai", 13.0604, 80.2496, "madras" },
    { "Lucknow", 26.8467, 80.9462, "" },
    { "Kochi", 9.9816, 76.2999, "cochin" },
    { "Jaipur", 26.9124, 75.7873, "" },
    { "Ahmedabad", 23.0225, 72.5714, "amdavad gandhinagar" },
    { "Chandigarh", 30.7333, 76.7794, "" },
    { "Goa", 15.4909, 73.8278, "panaji panjim" },
    { "Ludhiana", 30.901, 75.8573, "" },
    { "Guwahati", 26.1445, 91.7362, "gauhati" },
    { "Amritsar", 31.634, 74.8723, "" },
    { "Bhopal", 23.2599, 77.4126, "" },
    { "Visakhapatnam", 17.6868, 83.2185, "vizag" },
    { "Bhubaneswar", 20.2961, 85.8245, "bhubaneshwar" },
    { "Coimbatore", 11.0168, 76.9558, "kovai" },
    { "Mangaluru", 12.9141, 74.856, "mangalore" },
    { "Vadodara", 22.3072, 73.1812, "baroda" },
    { "Nagpur", 21.1458, 79.0882, "" },
    { "Mysuru", 12.2958, 76.6394, "mysore" },
    { "Surat", 21.1702, 72.8311, "" },
    { "Thiruvananthapuram", 8.5241, 76.9366, "trivandrum" },
    { "Vijayawada", 16.5062, 80.648, "bezawada" },
    { "Jalandhar", 31.326, 75.5762, "" },
    { "Jammu", 32.7266, 74.857, "" },
    { "Raipur", 21.2514, 81.6296, "" },
};

/* A line of the list. A city's own line has no ID. */
typedef struct {
    char name[48], id[16];
    double latitude, longitude;
    char kind; /* f for everything, p for no temperature, r for only rain. */
    int city;
} Line;

typedef struct { const char *at; int city; } Walk;
#define START { stations, -1 }

static bool next(Walk *walk, Line *line) {
    const char *p = walk->at;
    while (*p == '\r' || *p == '\n') p++;
    walk->at = p;
    if (!*p) return false;
    bool heading = *p == '#';
    if (heading) p += 2;
    char *to = line->name;
    for (; *p && *p != '|' && *p != '\r' && *p != '\n'; p++) if (to < line->name + sizeof line->name - 1) *to++ = *p;
    *to = line->id[0] = 0;
    if (heading) {
        if (walk->city + 1 < COUNT(cities)) walk->city++;
        line->latitude = cities[walk->city].latitude;
        line->longitude = cities[walk->city].longitude;
        line->kind = 'f';
    } else {
        to = line->id;
        for (p++; *p && *p != '|'; p++) if (to < line->id + sizeof line->id - 1) *to++ = *p;
        *to = 0;
        if (!*p || !(p = read_number(p + 1, &line->latitude))) return false;
        if (*p != '|' || !(p = read_number(p + 1, &line->longitude)) || *p != '|') return false;
        line->kind = p[1];
    }
    line->city = walk->city;
    while (*p && *p != '\n') p++;
    walk->at = p;
    return true;
}

static double kilometres(double lat1, double lon1, double lat2, double lon2) {
    /* Flat-earth maths is exact enough within a city. */
    double up = lat1 - lat2, across = (lon1 - lon2) * cos((lat1 + lat2) / 2 * 0.017453292519943295);
    return __builtin_sqrt(up * up + across * across) * 111.2;
}

/* Lower-case letters and digits, with one space between words. */
static void fold(const char *text, char *to, size_t size) {
    char *start = to, *end = to + size - 1;
    for (; *text; text++) {
        char c = *text;
        if (c == '\'') continue;
        if (c == '\xe2' && text[1] == '\x80' && text[2] == '\x99') { /* The curly apostrophe. */
            text += 2;
            continue;
        }
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        bool plain = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (!plain && (to == start || to[-1] == ' ')) continue;
        if (to < end) *to++ = plain ? c : ' ';
    }
    while (to > start && to[-1] == ' ') to--;
    *to = 0;
}

enum { WORDS = 12 };
typedef struct { char text[96]; const char *word[WORDS]; int count; } Words;

static void split(const char *folded, Words *w) {
    copy(w->text, sizeof w->text, folded);
    w->count = 0;
    for (char *p = w->text; *p && w->count < WORDS;) {
        w->word[w->count++] = p;
        while (*p && *p != ' ') p++;
        if (*p) *p++ = 0;
    }
}

static int length(const char *text) {
    int n = 0;
    while (text[n]) n++;
    return n;
}

/* True if `word` starts with `typed`, allowing for a slip or two: a wrong,
   missing, extra or swapped letter. */
static bool nearly(const char *typed, const char *word) {
    int n = length(typed), m = length(word);
    int allowed = n >= 8 ? 2 : n >= 4 ? 1 : 0;
    if (!allowed || n > 30 || m > 30 || typed[0] != word[0]) return false;
    unsigned char rows[3][32];
    unsigned char *before = rows[0], *last = rows[1], *row = rows[2];
    for (int j = 0; j <= m; j++) last[j] = (unsigned char)j;
    for (int i = 1; i <= n; i++) {
        if (typed[i - 1] >= '0' && typed[i - 1] <= '9') return false;
        row[0] = (unsigned char)i;
        for (int j = 1; j <= m; j++) {
            int cost = last[j - 1] + (typed[i - 1] != word[j - 1]);
            if (last[j] + 1 < cost) cost = last[j] + 1;
            if (row[j - 1] + 1 < cost) cost = row[j - 1] + 1;
            if (i > 1 && j > 1 && typed[i - 1] == word[j - 2] && typed[i - 2] == word[j - 1] && before[j - 2] + 1 < cost) cost = before[j - 2] + 1;
            row[j] = (unsigned char)cost;
        }
        unsigned char *spare = before;
        before = last, last = row, row = spare;
    }
    for (int j = 0; j <= m; j++) if (last[j] <= allowed) return true;
    return false;
}

static bool starts(const char *text, const char *with) {
    while (*with) if (*text++ != *with++) return false;
    return true;
}

/* 0 when some typed word fits nowhere. */
static double score_of(const Line *line, const char *query, const Words *typed, const Words *city, const Words *others, bool forgiving) {
    char folded[64];
    Words own;
    fold(line->name, folded, sizeof folded);
    split(folded, &own);
    double score = 0;
    bool by_name = false;
    for (int t = 0; t < typed->count; t++) {
        const char *token = typed->word[t];
        int best = 0;
        for (int i = 0; i < own.count; i++) {
            int fit = same(own.word[i], token) ? 10 : starts(own.word[i], token) ? 8 : 0;
            if (fit && i == 0) fit++;
            if (!fit && forgiving && nearly(token, own.word[i])) fit = 4;
            if (fit > best) best = fit;
        }
        if (best) by_name = true;
        /* Other words that lead here: old names, and the city of a station. */
        for (int list = line->id[0] ? 0 : 1; list < 2; list++) {
            const Words *extra = list ? others : city;
            for (int i = 0; i < extra->count; i++) {
                int fit = same(extra->word[i], token) ? 6 : starts(extra->word[i], token) ? 5 : 0;
                if (!fit && forgiving && nearly(token, extra->word[i])) fit = 3;
                if (fit > best) best = fit;
            }
        }
        if (!best) return 0;
        score += best;
    }
    score /= typed->count;
    if (same(folded, query)) score += 6;
    else if (starts(folded, query)) score += 3;
    if (!line->id[0]) return score + 4;
    if (line->kind != 'r') score += 1;
    /* Among areas found only through their city, the central ones come first. */
    double out = kilometres(line->latitude, line->longitude, cities[line->city].latitude, cities[line->city].longitude);
    if (out > 40) out = 40;
    return score - out * (by_name ? 0.01 : 0.05);
}

static void place_of(Place *place, const Line *line) {
    copy(place->name, sizeof place->name, line->name);
    copy(place->station, sizeof place->station, line->id);
    place->latitude = line->latitude;
    place->longitude = line->longitude;
}

/* Stations that can speak for a point: two full ones first, with a rain gauge as
   the last resort. Returns the distance to the first, or -1 if there are none. */
static double around(double latitude, double longitude, double reach, Suggestion *s, char *nearest, size_t size) {
    Line best[SPARES], line;
    double away[SPARES] = { 1e9, 1e9, 1e9, 1e9 };
    Walk walk = START;
    while (next(&walk, &line)) {
        if (!line.id[0]) continue;
        double km = kilometres(latitude, longitude, line.latitude, line.longitude);
        if (km > reach) continue;
        int slot = line.kind == 'f' ? 0 : line.kind == 'p' ? 2 : 3;
        if (slot == 0 && km < away[0]) best[1] = best[0], away[1] = away[0];
        else if (slot == 0) slot = 1;
        if (km < away[slot]) best[slot] = line, away[slot] = km;
    }
    double first = -1;
    s->count = 0;
    for (int i = 0; i < SPARES; i++) {
        if (away[i] > reach) continue;
        if (first < 0) {
            first = away[i];
            s->rain_only = best[i].kind == 'r';
            if (nearest) copy(nearest, size, best[i].name);
        }
        place_of(&s->places[s->count], &best[i]);
        copy(s->places[s->count++].name, sizeof s->places[0].name, s->title);
    }
    return first;
}

static void suggest(Suggestion *s, const Line *line) {
    copy(s->title, sizeof s->title, line->name);
    Out detail = OUT(s->detail);
    if (line->id[0]) {
        put(&detail, cities[line->city].name);
        s->rain_only = line->kind == 'r';
        s->count = 1;
        place_of(&s->places[0], line);
        return;
    }
    Line other;
    Walk walk = START;
    unsigned count = 0;
    while (next(&walk, &other)) count += other.id[0] && other.city == line->city;
    if (count == 1) put(&detail, "1 station");
    else put(&detail, "City, "), put_whole(&detail, count), put(&detail, " stations");
    around(line->latitude, line->longitude, 15, s, NULL, 0);
}

static bool comes_first(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return *a < *b;
}

int search(const char *typed, Suggestion found[ROWS]) {
    char query[96];
    Words tokens, city = { .count = 0 }, others = { .count = 0 };
    fold(typed, query, sizeof query);
    split(query, &tokens);
    if (!tokens.count) return 0;
    Line best[ROWS], line;
    double scores[ROWS];
    int count = 0;
    /* Guess at typos only when nothing fits as it was typed. */
    for (int forgiving = 0; forgiving < 2 && !count; forgiving++) {
        Walk walk = START;
        while (next(&walk, &line)) {
            if (!line.id[0]) {
                char folded[48];
                fold(line.name, folded, sizeof folded);
                split(folded, &city);
                split(cities[line.city].others, &others);
            }
            double score = score_of(&line, query, &tokens, &city, &others, forgiving);
            if (score <= 0) continue;
            int at = count;
            while (at > 0 && (score > scores[at - 1] || (score == scores[at - 1] && comes_first(line.name, best[at - 1].name)))) at--;
            if (at == ROWS) continue;
            if (count < ROWS) count++;
            for (int i = count - 1; i > at; i--) best[i] = best[i - 1], scores[i] = scores[i - 1];
            best[at] = line, scores[at] = score;
        }
    }
    for (int i = 0; i < count; i++) suggest(&found[i], &best[i]);
    return count;
}

int add_online(const char *body, Suggestion found[ROWS], int count) {
    int known = count;
    for (const char *f = json_first(json_get(body, "features")); f && count < ROWS; f = json_after(f)) {
        const char *about = json_get(f, "properties"), *point = json_first(json_get(json_get(f, "geometry"), "coordinates"));
        char text[128], context[96], a[96], b[96];
        double latitude, longitude;
        if (!json_text(json_get(about, "countrycode"), text, sizeof text) || !same(text, "IN")) continue;
        if (!json_number(point, &longitude) || !json_number(json_after(point), &latitude)) continue;
        Suggestion *s = &found[count];
        if (!json_text(json_get(about, "name"), s->title, sizeof s->title) || !s->title[0]) continue;
        fold(s->title, a, sizeof a);
        /* One landmark is often mapped several times: the gate, its station, its bus stop. */
        bool twin = false;
        for (int i = 0; i < count; i++) {
            fold(found[i].title, b, sizeof b);
            const Place *p = &found[i].places[0];
            twin |= same(a, b) && (i < known || kilometres(latitude, longitude, p->latitude, p->longitude) < 5 + 8);
        }
        if (twin) continue;
        if (!json_text(json_get(about, "city"), context, sizeof context)
            && !json_text(json_get(about, "county"), context, sizeof context)) json_text(json_get(about, "state"), context, sizeof context);
        double km = around(latitude, longitude, 8, s, text, sizeof text);
        if (km < 0) continue;
        fold(context, b, sizeof b);
        Out detail = OUT(s->detail);
        if (context[0] && !same(a, b)) put(&detail, context), put(&detail, " \u00b7 ");
        put(&detail, text);
        put(&detail, " station, ");
        put_fixed(&detail, km, 1);
        put(&detail, " km");
        count++;
    }
    return count;
}

int nearby(const Place *place, Suggestion found[ROWS]) {
    double latitude, longitude, away[ROWS];
    if (!locate(place, &latitude, &longitude)) return 0;
    Line line;
    Walk walk = START;
    int count = 0;
    while (next(&walk, &line)) {
        if (!line.id[0]) continue;
        double km = kilometres(latitude, longitude, line.latitude, line.longitude);
        if (km <= 0.05 || km >= 25) continue;
        int at = count;
        while (at > 0 && km < away[at - 1]) at--;
        if (at == ROWS) continue;
        if (count < ROWS) count++;
        for (int i = count - 1; i > at; i--) found[i] = found[i - 1], away[i] = away[i - 1];
        away[at] = km;
        suggest(&found[at], &line);
        Out detail = OUT(found[at].detail);
        put(&detail, cities[line.city].name);
        put(&detail, ", ");
        put_fixed(&detail, km, 1);
        put(&detail, " km away");
    }
    return count;
}

static bool find_station(const char *id, Line *line) {
    Walk walk = START;
    while (next(&walk, line)) if (line->id[0] && same(line->id, id)) return true;
    return false;
}

bool locate(const Place *place, double *latitude, double *longitude) {
    Line line;
    *latitude = place->latitude, *longitude = place->longitude;
    if (!place->station[0]) return true;
    if (!find_station(place->station, &line)) return false;
    *latitude = line.latitude, *longitude = line.longitude;
    return true;
}

static const char *blank(const char *p) {
    while (*p == ' ') p++;
    return p;
}

bool read_spot(const char *typed, Suggestion *s) {
    Place *place = &s->places[0];
    *s = (Suggestion){ .count = 1 };
    typed = blank(typed);
    const char *p = read_number(typed, &place->latitude);
    if (p) {
        p = blank(p);
        if (*p == ',') p = blank(p + 1);
        if (!(p = read_number(p, &place->longitude)) || *blank(p)) return false;
        if (place->latitude < -90 || place->latitude > 90 || place->longitude < -180 || place->longitude > 180) return false;
        Out name = OUT(place->name);
        spot(&name, place);
        copy(s->title, sizeof s->title, place->name);
        copy(s->detail, sizeof s->detail, "The closest station will answer");
        return true;
    }
    Out id = OUT(place->station);
    for (p = typed; *p && *p != ' '; p++) {
        char c[2] = { *p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p, 0 };
        if (!((c[0] >= 'A' && c[0] <= 'Z') || (c[0] >= '0' && c[0] <= '9')) || id.at == id.end) return false;
        put(&id, c);
    }
    /* Every ID so far is ZWL and six digits. */
    if (*blank(p) || !starts(place->station, "ZWL") || length(place->station) != 9) return false;
    Line line;
    if (find_station(place->station, &line)) {
        suggest(s, &line);
        return true;
    }
    copy(place->name, sizeof place->name, place->station);
    copy(s->title, sizeof s->title, place->station);
    copy(s->detail, sizeof s->detail, "A station that is not in the list yet");
    return true;
}
