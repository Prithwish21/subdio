/* Everything in Subdio Lite that doesn't touch Windows, so tests can run it alone.
   Nothing here allocates memory: buffers have fixed sizes, and every write to
   one goes through Out, which stops at its end. */

#ifndef LOGIC_H
#define LOGIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint32_t Time; /* Unix seconds. Good until 2106. */

#define MINUTE 60
#define HOUR 3600
#define DAY 86400
#define COUNT(array) ((int)(sizeof(array) / sizeof((array)[0])))

/* ---- Text ---- */

/* Appends to a buffer, always ends it with a zero, and never cuts a character in half. */
typedef struct { char *at, *end; } Out;
#define OUT(buffer) { (buffer), (buffer) + sizeof(buffer) - 1 }

void put(Out *out, const char *text);
void put_whole(Out *out, unsigned value);
void put_fixed(Out *out, double value, int decimals);
void copy(char *to, size_t size, const char *from);
bool same(const char *a, const char *b);
bool contains(const char *text, const char *lower_case_words);
const char *read_number(const char *text, double *value);
void age(Out *out, Time seconds);

/* ---- JSON ----
   A pointer to a value inside a text stands for that value; NULL for none. */

const char *json_get(const char *object, const char *key);
const char *json_first(const char *list);
const char *json_after(const char *item);
bool json_number(const char *value, double *number);
bool json_text(const char *value, char *to, size_t size);

/* ---- HTTP ---- */

/* The status once the answer is complete, or 0. Leaves the body, ending in zero, at `*body`.
   `text` must have a zero after its `length` bytes. */
int http_answer(char *text, size_t length, bool ended, char **body);

/* ---- Weather ---- */

enum { TEMPERATURE, HUMIDITY, WIND, FROM, RAIN, TOTAL, PM25, PM10, FIELDS };

/* Any field can be missing: rain gauges only measure rain, and stations drop sensors. */
typedef struct { float value[FIELDS]; unsigned has; } Reading;

static inline bool has(const Reading *r, int field) { return r->has >> field & 1; }

typedef enum { FINE, UNSUPPORTED, BAD_KEY, QUOTA, REFUSED, UNAVAILABLE, OFFLINE, CLOCK, UNTRUSTED } Problem;

Problem read_weather(int status, const char *body, Reading *reading);

typedef enum { CLEAR_DAY, CLEAR_NIGHT, CLOUDY, RAINY, POURING, WINDY, HAZE, DRY } Look;

/* What to call and how to draw a moment. `cover` is the cloud cover in percent, or -1. */
Look look_of(const Reading *r, int hour, int cover, const char **label);

enum { HEAVY, WET, HOT, COLD, GUST, ALERTS };

/* In mm/min, mm/min, degrees, degrees and km/h. */
typedef struct { float at[ALERTS]; } Levels;

extern const Levels usual_levels;
extern const char *const alert_titles[ALERTS];

int find_alerts(const Reading *r, const Levels *levels, int found[ALERTS]);
void alert_detail(Out *out, const Reading *r, int alert);
/* Moves one level by one step and keeps all of them sensible. */
void nudge(Levels *levels, int alert, int steps);

/* ---- Settings ---- */

typedef struct {
    char name[96];
    char station[16]; /* Empty when the place is a point. */
    double latitude, longitude;
} Place;

enum { THEMES = 6 };
typedef struct { const char *name; uint32_t paper, raised, ink, muted; bool dark; } Theme;
extern const Theme themes[THEMES];

typedef struct {
    bool named; /* Whether the name was ever asked. */
    char name[96];
    char key[80];
    bool placed;
    Place place;
    int theme, light, dark;
    bool cycle, alerts, clouds;
    Levels levels;
} Settings;

void settings_default(Settings *s);
void settings_write(const Settings *s, Out *out);
void settings_read(Settings *s, const char *text);
/* Takes over the name, key, place, theme and alert levels of the full Subdio. */
bool settings_adopt(Settings *s, const char *json);
void set_theme(Settings *s, int theme);
int next_theme(const Settings *s);
void key_hint(const Settings *s, Out *out);
bool same_spot(const Place *a, const Place *b);
void spot(Out *out, const Place *place);

/* ---- What has been measured ---- */

enum { HISTORY = 164, DAILY_LIMIT = 1000 };

typedef struct { Time at; Reading reading; } Entry;

typedef struct {
    Entry entry[HISTORY]; /* The last day at one place, oldest first. The last one is current. */
    int count;
    unsigned day, used; /* Calls since midnight in India, when the quota starts again. */
    bool spent;
    Time told[ALERTS]; /* When each kind of alert was last sent. */
} Record;

void record_write(const Record *r, const Place *place, Out *out);
void record_read(Record *r, const Place *place, const char *text);
void record_add(Record *r, const Reading *reading, Time now);
void record_call(Record *r, Time now);
unsigned calls_today(const Record *r, Time now);
bool quota_blocked(const Record *r, Time now);
bool may_tell(Record *r, int alert, Time now);

/* ---- When to ask again ---- */

typedef enum { POLL, OPENED, MANUAL } Trigger;
typedef struct { Time last; int failures; Problem problem; } Attempts;

enum { NEVER = 0x7fffffff };

/* Seconds until the next request is due: 0 for now, NEVER if only the user can help. */
int due(const Settings *s, const Record *r, const Attempts *a, Trigger trigger, bool hidden, Time now, int hour);
int live_alerts(const Settings *s, const Record *r, Time now, int found[ALERTS]);
void attempt_done(Attempts *a, Record *r, Problem problem, Time now);

/* ---- Sky ---- */

bool feels_like(const Reading *r, double *degrees);
bool dew_point(const Reading *r, double *degrees);
const char *comfort(double dew);
const char *wind_name(double metres_per_second);
const char *compass(double degrees);
double moon_phase(Time at);
const char *moon_name(double phase);
int moon_lit(double phase);
/* `day` counts local days since 1970. False when the sun doesn't rise or set. */
bool sun_times(double latitude, double longitude, int day, Time *rise, Time *set);

typedef struct { Time at; float cover, low, middle, high; } CloudHour;
enum { CLOUD_HOURS = 34 };
int read_clouds(const char *body, CloudHour hours[CLOUD_HOURS]);
const CloudHour *clouds_near(const CloudHour *hours, int count, Time at);
const char *cloud_word(double cover);
const char *cloud_height(const CloudHour *hour);

/* ---- Finding places ---- */

enum { ROWS = 6, SPARES = 4 };

typedef struct {
    char title[96], detail[128];
    bool rain_only;
    int count;
    Place places[SPARES]; /* The stations that can answer for it, best first. */
} Suggestion;

int search(const char *typed, Suggestion found[ROWS]);
/* Adds places from the online search's answer that have a station close by. */
int add_online(const char *body, Suggestion found[ROWS], int count);
int nearby(const Place *place, Suggestion found[ROWS]);
/* Reads "22.57, 88.36" or a station ID. */
bool read_spot(const char *typed, Suggestion *found);
/* False when a station ID is not in the list. */
bool locate(const Place *place, double *latitude, double *longitude);

#endif
