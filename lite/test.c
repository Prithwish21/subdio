/* Checks for logic.c and places.c. Run with: mingw32-make test */

#include "logic.c"
#include "places.c"

int printf(const char *, ...);
int strcmp(const char *, const char *);
int sprintf(char *, const char *, ...);
int rand(void);
void *memcpy(void *, const void *, size_t);

static int checks, failures;
#define check(what) (checks++, (what) ? 0 : (failures++, printf("%s:%d: %s\n", __FILE__, __LINE__, #what)))
#define is(ours, expected) is_(__LINE__, ours, expected)
static void is_(int line, const char *ours, const char *expected) {
    checks++;
    if (strcmp(ours, expected)) failures++, printf("line %d: \"%s\" should be \"%s\"\n", line, ours, expected);
}

static char text[40000];
#define WRITTEN(...) ({ Out o = OUT(text); Out *out = &o; *text = 0; __VA_ARGS__; text; })

static void numbers(void) {
    is(WRITTEN(put_fixed(out, 19.15f, 1)), "19.1");
    is(WRITTEN(put_fixed(out, 27.36, 1)), "27.4");
    is(WRITTEN(put_fixed(out, -0.04, 1)), "0.0");
    is(WRITTEN(put_fixed(out, -3.56, 1)), "-3.6");
    is(WRITTEN(put_fixed(out, 0.05, 2)), "0.05");
    is(WRITTEN(put_fixed(out, 99.96, 0)), "100");
    is(WRITTEN(put_fixed(out, 88.363, 4)), "88.3630");
    is(WRITTEN(put_whole(out, 4294967295u)), "4294967295");
    double n;
    static const struct { const char *text; double value; } good[] = {
        { "0", 0 }, { "-12.5", -12.5 }, { "28.6845", 28.6845 }, { "1e-05", 1e-05 }, { "4.2E+3", 4200 }, { ".5", 0.5 },
        { "5.", 5 }, { "1712345678", 1712345678 }, { "0.1234567890123456789", 0.1234567890123456789 }, { "1000000000000000000000", 1e21 },
    };
    for (int i = 0; i < COUNT(good); i++) {
        const char *end = read_number(good[i].text, &n);
        check(end && !*end);
        double gap = n - good[i].value, size = n < 0 ? -n : n;
        check(gap <= size * 1e-14 && -gap <= size * 1e-14);
    }
    check(!read_number("", &n) && !read_number("-", &n) && !read_number(".", &n) && !read_number("abc", &n) && !read_number("1e999", &n));

    char small[6];
    copy(small, sizeof small, "a\u00e9\u20b9z");
    is(small, "a\u00e9");
    copy(small, sizeof small, "abc\u20b9");
    is(small, "abc");
    is(WRITTEN(age(out, 5); put(out, "|"); age(out, 61); put(out, "|"); age(out, 7300); put(out, "|"); age(out, 90000)),
        "just now|1 min ago|2 h ago|over a day ago");
}

static void json(void) {
    const char *j = " {\"a\": [1, -2.5, null, true, {\"x\": [\"}\"]}, 9], \"b\": {\"c\": \"x\\\"\\u00e9\\ud83c\\udf27\\n.\"}, \"d\": [], \"e\\\\\": 1, \"f\" : 7}";
    double n;
    const char *item = json_first(json_get(j, "a"));
    check(json_number(item, &n) && n == 1);
    item = json_after(item);
    check(json_number(item, &n) && n == -2.5);
    item = json_after(item);
    check(item && !json_number(item, &n) && *item == 'n');
    item = json_after(json_after(json_after(item)));
    check(json_number(item, &n) && n == 9 && !json_after(item));
    check(json_text(json_get(json_get(j, "b"), "c"), text, 100));
    is(text, "x\"\u00e9\U0001f327 .");
    check(!json_first(json_get(j, "d")) && !json_get(j, "nothing") && !json_get(json_get(j, "nothing"), "x"));
    check(json_number(json_get(j, "f"), &n) && n == 7);
    static const char *const broken[] = { "", "{", "{\"f\"", "{\"f\":", "{\"g\":[1,", "{\"g\":\"open", "{\"g\":\"\\", "<html>", "{\"g\" 1}", "{,}" };
    for (int i = 0; i < COUNT(broken); i++) check(!json_number(json_get(broken[i], "f"), &n));
}

static const char *answered(const char *bytes, size_t length, bool ended, int status) {
    static char copy_of[400];
    memcpy(copy_of, bytes, length);
    copy_of[length] = 0;
    char *body = "none";
    int got = http_answer(copy_of, length, ended, &body);
    checks++;
    if (got != status) failures++, printf("status %d should be %d for %.*s\n", got, status, (int)length, bytes);
    return got ? body : "none";
}

static void http(void) {
    const char *whole = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nA: b\r\n\r\nhello";
    for (size_t cut = 0; cut < strlen(whole); cut++) answered(whole, cut, true, 0);
    is(answered(whole, strlen(whole), false, 200), "hello");
    const char *chunks = "HTTP/1.1 403 Forbidden\r\ntransfer-encoding: Chunked\r\n\r\n4;x=y\r\nwet \r\nA\r\nand windy.\r\n0\r\n\r\n";
    is(answered(chunks, strlen(chunks), false, 403), "wet and windy.");
    answered(chunks, strlen(chunks) - 9, true, 0);
    const char *huge = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nffffffffffffffff\r\nx";
    answered(huge, strlen(huge), true, 0);
    const char *open = "HTTP/1.1 200 OK\r\n\r\n{}";
    answered(open, strlen(open), false, 0);
    is(answered(open, strlen(open), true, 200), "{}");
    answered("SSH-2.0-x\r\n\r\n", 13, true, 0);
}

/* Answers captured from the live service on 2026-12-23. */
#define DATA(t, h, w) "{\"status\":\"200\",\"message\":\"\",\"device_type\":1,\"locality_weather_data\":{\"temperature\":" t ",\"humidity\":" h ",\"wind_speed\":" w ",\"wind_direction\":270,\"rain_intensity\":0,\"rain_accumulation\":0.2,\"aqi_pm_10\":80,\"aqi_pm_2_point_5\":null}}"
static const char station[] = DATA("19.15", "90.87", "null");
static const char gauge[] = "{\"status\":\"200\",\"message\":\"\",\"device_type\":2,\"locality_weather_data\":{\"temperature\":null,\"humidity\":null,\"wind_speed\":null,\"wind_direction\":null,\"rain_intensity\":0,\"rain_accumulation\":0.2,\"aqi_pm_10\":null,\"aqi_pm_2_point_5\":null}}";
static const char unsupported[] = "{\"status\":\"400\",\"message\":\"latitude longitude not supported. refer to the api doc for supported areas\",\"device_type\":0,\"locality_weather_data\":{\"temperature\":null,\"humidity\":0,\"wind_speed\":0,\"wind_direction\":0,\"rain_intensity\":0,\"rain_accumulation\":0,\"aqi_pm_10\":0,\"aqi_pm_2_point_5\":0}}";
static const char down[] = "{\"status\":\"200\",\"message\":\"Temporarily unavailable\",\"device_type\":1,\"locality_weather_data\":{\"temperature\":null,\"humidity\":null}}";

static Reading reading(float rain, float wind, float humidity) {
    Reading r = { .has = 1u << RAIN | 1u << WIND | 1u << HUMIDITY };
    r.value[RAIN] = rain, r.value[WIND] = wind, r.value[HUMIDITY] = humidity;
    return r;
}

static Reading degrees(float t) {
    Reading r = { .has = 1u << TEMPERATURE };
    r.value[TEMPERATURE] = t;
    return r;
}

static void weather(void) {
    Reading r;
    const char *label;
    check(read_weather(200, station, &r) == FINE);
    check(has(&r, TEMPERATURE) && r.value[TEMPERATURE] == 19.15f && !has(&r, WIND) && r.value[PM10] == 80 && !has(&r, PM25));
    check(read_weather(200, gauge, &r) == FINE && !has(&r, TEMPERATURE) && r.value[TOTAL] == 0.2f);
    look_of(&r, 12, -1, &label);
    is(label, "No rain");
    check(read_weather(400, unsupported, &r) == UNSUPPORTED && read_weather(200, unsupported, &r) == UNSUPPORTED);
    check(read_weather(200, down, &r) == UNAVAILABLE && read_weather(500, "oops", &r) == UNAVAILABLE);
    check(read_weather(403, "{}", &r) == BAD_KEY && read_weather(403, " <HTML><HEAD>", &r) == REFUSED);
    check(read_weather(429, "", &r) == QUOTA && read_weather(200, "<html>", &r) == UNAVAILABLE && read_weather(200, "", &r) == UNAVAILABLE);

    static const struct { float rain, wind, humidity; int hour, cover; Look look; } looks[] = {
        { 0.3f, 20, 99, 12, -1, POURING }, { 0.01f, 20, 99, 12, -1, RAINY }, { 0, 9, 99, 12, -1, WINDY }, { 0, 1, 90, 12, -1, HAZE },
        { 0, 1, 50, 12, -1, CLEAR_DAY }, { 0, 1, 50, 23, 40, CLEAR_NIGHT }, { 0, 1, 50, 12, 80, CLOUDY },
    };
    for (int i = 0; i < COUNT(looks); i++) {
        r = reading(looks[i].rain, looks[i].wind, looks[i].humidity);
        check(look_of(&r, looks[i].hour, looks[i].cover, &label) == looks[i].look);
    }

    int found[ALERTS];
    r = reading(0.05f, 9.9f, 50), check(find_alerts(&r, &usual_levels, found) == 0);
    r = reading(0.06f, 10, 50), check(find_alerts(&r, &usual_levels, found) == 2 && found[0] == WET && found[1] == GUST);
    r = reading(0.25f, 0, 50), check(find_alerts(&r, &usual_levels, found) == 1 && found[0] == WET);
    r = reading(0.26f, 0, 50), check(find_alerts(&r, &usual_levels, found) == 1 && found[0] == HEAVY);
    r = degrees(38), check(find_alerts(&r, &usual_levels, found) == 1 && found[0] == HOT);
    r = degrees(8), check(find_alerts(&r, &usual_levels, found) == 1 && found[0] == COLD);
    r = degrees(37.9f), check(find_alerts(&r, &usual_levels, found) == 0);
    is(WRITTEN(r = reading(0.62f, 12.4f, 1); alert_detail(out, &r, HEAVY); put(out, ", "); alert_detail(out, &r, GUST)), "0.62 mm/min, 45 km/h");

    Levels l = usual_levels;
    for (int i = 0; i < 200; i++) nudge(&l, WET, 1);
    check(l.at[WET] == l.at[HEAVY]);
    for (int i = 0; i < 200; i++) nudge(&l, HEAVY, -1), nudge(&l, HOT, -1);
    check(l.at[HEAVY] == l.at[WET] && l.at[HOT] == l.at[COLD] + 1);
    for (int i = 0; i < 200; i++) nudge(&l, WET, -1);
    check(l.at[WET] == 0);
    l = usual_levels;
    for (int i = 0; i < ALERTS; i++) nudge(&l, i, 0);
    for (int i = 0; i < ALERTS; i++) check(l.at[i] == usual_levels.at[i]);
}

static void settings(void) {
    Settings s, back;
    settings_default(&s);
    s.named = s.placed = s.cycle = s.clouds = true;
    s.alerts = false;
    copy(s.name, sizeof s.name, "\u0985\u09ae\u09bf\u09a4 = x");
    copy(s.key, sizeof s.key, "0123456789abcdef");
    copy(s.place.name, sizeof s.place.name, "Kolkata");
    s.place.latitude = 22.5448, s.place.longitude = -88.3553;
    set_theme(&s, 4), set_theme(&s, 3);
    s.levels.at[HOT] = 41, s.levels.at[WET] = 0.1f;
    settings_read(&back, WRITTEN(settings_write(&s, out)));
    is(back.name, s.name), is(back.key, s.key), is(back.place.name, "Kolkata");
    check(same_spot(&back.place, &s.place) && back.placed && back.named && back.cycle && back.clouds && !back.alerts);
    check(back.theme == 3 && back.dark == 3 && back.light == 4 && back.levels.at[HOT] == 41 && back.levels.at[WET] == 0.1f);
    back.cycle = false;
    check(next_theme(&back) == 4 && next_theme(&s) == 4);
    is(WRITTEN(key_hint(&s, out)), "0123\u2026cdef");

    copy(s.place.station, sizeof s.place.station, "ZWL005764");
    settings_read(&back, WRITTEN(settings_write(&s, out)));
    check(same_spot(&back.place, &s.place)), is(back.place.name, "Kolkata");

    settings_read(&back, "theme=9\nheat=banana\nspot=1,2,3\nkey");
    check(!back.placed && !back.named && !back.key[0] && back.theme == 0 && back.alerts && back.levels.at[HOT] == 38);

    check(!settings_adopt(&back, "{\"name\":\"A\",\"api_key\":\"\"}") && !settings_adopt(&back, "nonsense"));
    check(settings_adopt(&back, "{\"name\":\"Alex\",\"api_key\":\"k-e-y\",\"theme\":\"lotus\",\"motion\":\"smooth\",\"cycle_themes\":true,\"extras\":{\"details\":true,\"map\":false},"
        "\"location\":{\"kind\":\"locality\",\"name\":\"Salt Lake\",\"id\":\"ZWL005764\"},\"notifications\":false,\"thresholds\":{\"rain\":0.1,\"heavy_rain\":0.5,\"heat\":40.0,\"cold\":5.0,\"wind\":10.0}}"));
    is(back.name, "Alex"), is(back.key, "k-e-y"), is(back.place.station, "ZWL005764"), is(back.place.name, "Salt Lake");
    check(back.theme == 5 && back.light == 5 && back.cycle && !back.alerts && back.placed && back.levels.at[GUST] == 36 && back.levels.at[HEAVY] == 0.5f);
    check(settings_adopt(&back, "{\"name\":null,\"api_key\":\"k\",\"location\":{\"kind\":\"coords\",\"name\":\"X\",\"latitude\":22.5,\"longitude\":88.25}}"));
    check(!back.named && back.placed && back.place.latitude == 22.5 && back.alerts);
}

#define NOW 1798000000u

static void records(void) {
    static Record r, back;
    Place here = { .name = "Here", .latitude = 1, .longitude = 2 }, there = { .station = "ZWL005764" };
    Reading warm = degrees(20.25f);
    r = (Record){ .count = 0 };
    for (int i = 0; i < 400; i++) record_add(&r, &warm, NOW + (Time)i * 5 * MINUTE);
    Time end = NOW + 399 * 5 * MINUTE;
    check(r.count > 90 && r.count <= HISTORY && r.entry[r.count - 1].at == end && end - r.entry[0].at < DAY);
    for (int i = 1; i < r.count - 1; i++) check(r.entry[i].at - r.entry[i - 1].at >= 9 * MINUTE);

    record_call(&r, end), record_call(&r, end);
    check(may_tell(&r, HOT, end) && !may_tell(&r, HOT, end + HOUR) && may_tell(&r, WET, end) && may_tell(&r, HOT, end + 3 * HOUR));
    record_read(&back, &here, WRITTEN(record_write(&r, &here, out)));
    check(back.count == r.count && calls_today(&back, end) == 2 && back.told[HOT] == r.told[HOT]);
    check(back.entry[5].at == r.entry[5].at && back.entry[5].reading.value[TEMPERATURE] == 20.25f && back.entry[5].reading.has == warm.has);
    record_read(&back, &there, text);
    check(back.count == 0 && calls_today(&back, end) == 2);
    check(calls_today(&back, end + DAY) == 0 && !quota_blocked(&back, end));
    back.used = DAILY_LIMIT;
    check(quota_blocked(&back, end) && !quota_blocked(&back, end + DAY));
    /* Midnight in India is 18:30 in London. */
    check(india_day(1766601000 - 1) + 1 == india_day(1766601000));
    record_read(&back, &here, "@\n@x 1\n@5\n@9 - - -\nspot=1.0000,2.0000\n@12 1.5 - 3\n@11 1");
    check(back.count == 1 && back.entry[0].at == 12 && back.entry[0].reading.has == 5);
}

static void timing(void) {
    static Record r;
    Settings s;
    Attempts a = { 0 };
    r = (Record){ .count = 0 };
    settings_default(&s);
    check(due(&s, &r, &a, POLL, false, NOW, 12) == NEVER);
    s.placed = true, s.key[0] = 'k';
    check(due(&s, &r, &a, POLL, false, NOW, 12) == 0);
    Reading dry = reading(0, 1, 50), wet = reading(0.1f, 1, 50);
    record_add(&r, &dry, NOW);
    attempt_done(&a, &r, FINE, NOW);
    check(due(&s, &r, &a, POLL, false, NOW + 60, 12) == 14 * MINUTE);
    check(due(&s, &r, &a, POLL, true, NOW, 12) == 30 * MINUTE && due(&s, &r, &a, POLL, false, NOW, 3) == 30 * MINUTE);
    check(due(&s, &r, &a, OPENED, true, NOW, 3) == 15 * MINUTE && due(&s, &r, &a, MANUAL, false, NOW + 30, 12) == 90);
    check(due(&s, &r, &a, POLL, true, NOW - 99, 12) == 0); /* The clock went back. */
    record_add(&r, &wet, NOW);
    check(due(&s, &r, &a, POLL, true, NOW, 12) == 5 * MINUTE);

    attempt_done(&a, &r, OFFLINE, NOW);
    check(due(&s, &r, &a, POLL, false, NOW, 12) == 2 * MINUTE);
    for (int i = 0; i < 9; i++) attempt_done(&a, &r, OFFLINE, NOW);
    check(due(&s, &r, &a, POLL, false, NOW, 12) == 30 * MINUTE);
    attempt_done(&a, &r, BAD_KEY, NOW);
    check(due(&s, &r, &a, POLL, false, NOW + DAY, 12) == NEVER && due(&s, &r, &a, MANUAL, false, NOW + DAY, 12) == 0);
    attempt_done(&a, &r, QUOTA, NOW);
    int until = due(&s, &r, &a, POLL, false, NOW, 12);
    check(until > 0 && until <= DAY && india_day(NOW + (Time)until) == india_day(NOW) + 1);
}

static void sky(void) {
    double v;
    Reading r = degrees(27.4f);
    check(!feels_like(&r, &v) && !dew_point(&r, &v));
    r.has |= 1u << HUMIDITY, r.value[HUMIDITY] = 48;
    check(dew_point(&r, &v) && v > 15.3 && v < 15.6);
    is(comfort(v), "Comfortable");
    check(feels_like(&r, &v) && v > 28.7 && v < 29.3);
    is(wind_name(0), "Calm"), is(wind_name(12.4), "Strong breeze"), is(wind_name(40), "Storm");
    is(compass(0), "north"), is(compass(359), "north"), is(compass(200), "south"), is(compass(-90), "west");
    /* Full moon on 24 December 2026, 01:28 UTC; new on 9 December, 00:52. */
    is(moon_name(moon_phase(1798075680)), "Full moon"), is(moon_name(moon_phase(1796777520)), "New moon");
    check(moon_lit(0) == 0 && moon_lit(0.5) == 100 && moon_lit(0.25) == 50);
    /* Kolkata on 25 December 2026: 6:13 to 16:58 in India. */
    Time rise, set;
    check(sun_times(22.5448, 88.3553, 20812, &rise, &set));
    Time midnight = 20812u * DAY - 5 * HOUR - 30 * MINUTE;
    check(rise > midnight + 6 * HOUR + 10 * MINUTE && rise < midnight + 6 * HOUR + 16 * MINUTE);
    check(set > midnight + 16 * HOUR + 55 * MINUTE && set < midnight + 17 * HOUR + 2 * MINUTE);
    check(!sun_times(80, 20, 20812, &rise, &set));

    CloudHour hours[CLOUD_HOURS], none[CLOUD_HOURS];
    int n = read_clouds("{\"hourly\":{\"time\":[3600,7200,10800],\"cloud_cover\":[98,null,4],\"cloud_cover_low\":[90,1,4],\"cloud_cover_mid\":[20,2,0],\"cloud_cover_high\":[98,3,0]}}", hours);
    check(n == 2 && hours[1].at == 10800 && read_clouds("{}", none) == 0);
    is(cloud_word(98), "Overcast"), is(cloud_word(20), "Mostly clear"), is(cloud_height(hours), "High, above 8 km"), is(cloud_height(hours + 1), "Hardly any cloud");
    check(clouds_near(hours, n, 5000) == hours && clouds_near(hours, n, 12600) == hours + 1 && !clouds_near(hours, n, 20000));
}

static Suggestion found[ROWS];
static const char *first(const char *typed) { return search(typed, found) ? found[0].title : "nothing"; }

static void finding(void) {
    Walk walk = START;
    Line line;
    int count = 0;
    while (next(&walk, &line)) {
        is(line.id[0] ? cities[line.city].name : line.name, cities[line.city].name);
        if (!line.id[0]) continue;
        count++;
        check(starts(line.id, "ZWL") && strlen(line.id) == 9 && (line.kind == 'f' || line.kind == 'p' || line.kind == 'r'));
        check(kilometres(line.latitude, line.longitude, cities[line.city].latitude, cities[line.city].longitude) < 100);
    }
    check(count == 580 && walk.city == COUNT(cities) - 1 && !*walk.at);

    is(first("kolkata"), "Kolkata");
    for (int i = 1; i < ROWS; i++) is(found[i].detail, "Kolkata");
    static const char *const pairs[][2] = {
        { "kol", "Kolkata" }, { "beng", "Bengaluru" }, { "kora", "Koramangala" }, { "bandra", "Bandra West" }, { "hauz", "Hauz Khas" },
        { "calcutta", "Kolkata" }, { "bombay", "Mumbai" }, { "bangalore", "Bengaluru" }, { "madras", "Chennai" }, { "gurgaon", "Gurugram" },
        { "vizag", "Visakhapatnam" }, { "trivandrum", "Thiruvananthapuram" }, { "cochin", "Kochi" }, { "new delhi", "Delhi" }, { "baroda", "Vadodara" },
        { "mysore", "Mysuru" }, { "kolkatta", "Kolkata" }, { "banglore", "Bengaluru" }, { "koramangla", "Koramangala" }, { "hydrabad", "Hyderabad" },
        { "mumabi", "Mumbai" }, { "zzzzqq", "nothing" }, { "  ,. ", "nothing" }, { "\u0915\u094b\u0932\u0915\u093e\u0924\u093e", "nothing" },
    };
    for (int i = 0; i < COUNT(pairs); i++) is(first(pairs[i][0]), pairs[i][1]);
    is(first("sector 18 noida"), "Sector 18"), is(found[0].detail, "Noida");
    is(first("sector 18 gurgaon"), "Sector 18"), is(found[0].detail, "Gurugram");
    is(first("mg road"), "MG Road"), is(found[0].detail, "Bengaluru");
    check(!nearly("goa", "gota") && !nearly("sector5", "sector6"));
    first("jaipur");
    check(found[0].rain_only && found[0].count == 1), is(found[0].detail, "City, 14 stations");
    first("pune");
    check(!found[0].rain_only && found[0].count > 1), is(found[0].places[1].name, "Pune");

    const char *photon = "{\"features\":["
        "{\"geometry\":{\"coordinates\":[77.2295,28.6129],\"type\":\"Point\"},\"properties\":{\"countrycode\":\"IN\",\"name\":\"India Gate\",\"city\":\"New Delhi\"}},"
        "{\"geometry\":{\"coordinates\":[77.2295,28.614]},\"properties\":{\"countrycode\":\"IN\",\"name\":\"India Gate\"}},"
        "{\"geometry\":{\"coordinates\":[77.5771,34.1526]},\"properties\":{\"countrycode\":\"IN\",\"name\":\"Leh\"}},"
        "{\"geometry\":{\"coordinates\":[77.23,28.61]},\"properties\":{\"countrycode\":\"NP\",\"name\":\"Elsewhere\"}},"
        "{\"properties\":{\"countrycode\":\"IN\",\"name\":\"Nowhere\"}}]}";
    check(add_online(photon, found, 0) == 1);
    is(found[0].title, "India Gate"), is(found[0].places[0].name, "India Gate");
    check(starts(found[0].detail, "New Delhi \u00b7 ") && found[0].count >= 1);
    check(add_online("<html>", found, 0) == 0);

    Suggestion s;
    check(read_spot(" 22.57 , 88.36", &s)), is(s.title, "22.5700,88.3600");
    check(read_spot("zwl005764", &s) && s.places[0].latitude > 20), is(s.places[0].station, "ZWL005764");
    check(read_spot("ZWL999999", &s)), is(s.title, "ZWL999999");
    check(!read_spot("91, 88", &s) && !read_spot("22.5", &s) && !read_spot("kolkata", &s) && !read_spot("ZWL00576", &s) && !read_spot("", &s));
    check(nearby(&s.places[0], found) == 0);
    Place middle = { .latitude = 22.5448, .longitude = 88.3553 };
    check(nearby(&middle, found) == ROWS && contains(found[0].detail, "km away"));
}

/* Damaged text must never lead outside its buffer or go on for ever. The text
   sits right before memory that can't be read, so that a single byte too far crashes. */
__attribute__((dllimport, stdcall)) void *VirtualAlloc(void *, size_t, unsigned long, unsigned long);
__attribute__((dllimport, stdcall)) int VirtualFree(void *, size_t, unsigned long);

static void damage(void) {
    static const char *const samples[] = {
        station, unsupported, "{\"features\":[{\"geometry\":{\"coordinates\":[77.2295,28.6129]},\"properties\":{\"countrycode\":\"IN\",\"name\":\"India \\u0047ate\"}}]}",
        "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 12\r\n\r\n5\r\nhello\r\nA\r\n0123456789\r\n0\r\n\r\n",
        "name=\u0985\nkey=abc\nspot=22.5,88.3\nspent=1\ntold=1 2 3\n@17 1.5 - 3 4\n@18 - 5\nheat=40\n",
        "{\"hourly\":{\"time\":[3600,7200],\"cloud_cover\":[98,1],\"cloud_cover_low\":[90,1],\"cloud_cover_mid\":[20,2],\"cloud_cover_high\":[98,3]}}",
    };
    static Record record;
    char *pages = VirtualAlloc(NULL, 8192, 0x2000, 1); /* Reserve two pages, and use the first. */
    char *page = VirtualAlloc(pages, 4096, 0x1000, 4);
    for (int round = 0; round < 60000; round++) {
        const char *sample = samples[round % COUNT(samples)];
        size_t length = strlen(sample);
        if (rand() % 3 == 0) length = (size_t)rand() % (length + 1);
        char *copy_of = page + 4096 - length - 1;
        memcpy(copy_of, sample, length);
        copy_of[length] = 0;
        for (int i = rand() % 6; i > 0 && length; i--) {
            static const char odd[] = "\"\\{}[]:,-0u\n\r=@ .e9\xe0\xff<";
            copy_of[(size_t)rand() % length] = odd[rand() % (int)(sizeof odd - 1)];
        }
        Reading r;
        Settings s;
        CloudHour hours[CLOUD_HOURS];
        Place place = { .latitude = 22.5, .longitude = 88.3 };
        read_weather(200, copy_of, &r);
        settings_adopt(&s, copy_of), settings_read(&s, copy_of), record_read(&record, &place, copy_of);
        read_clouds(copy_of, hours);
        if (round % 20 == 2) add_online(copy_of, found, 0);
        if (round % 50 == 0) search(copy_of, found), read_spot(copy_of, found);
        char *body = copy_of;
        if (http_answer(copy_of, length, rand() % 2, &body)) check(body >= copy_of && body + strlen(body) <= page + 4095);
    }
    VirtualFree(pages, 0, 0x8000);
    checks++;
}

int main(void) {
    numbers(), json(), http(), weather(), settings(), records(), timing(), sky(), finding(), damage();
    printf(failures ? "%d checks, %d failed\n" : "%d checks passed\n", checks, failures);
    return failures > 0;
}
