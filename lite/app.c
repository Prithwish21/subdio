/* Subdio Lite: the Subdio weather app for very old and slow PCs.

   One small program for Windows 2000 up to 11, with no runtime and no libraries
   to install. It is a single unit of C: this file includes all the others.

   While the window is closed it only keeps an icon by the clock and one timer.
   With alerts turned off it doesn't stay at all. */

#include "logic.c"
#include "places.c"

static Time unix_now(void);

#include "net.c"
#include "system.c"
#include "paint.c"
#include "pages.c"

enum { WM_DONE = WM_APP + 1, WM_TRAY, WM_SHOW_ME, WM_LEAVE_NOW };
enum { CHECK = 1, TICK, SEARCH };

static HWND window, box; /* `box` is the text box, on the pages that have one. */
static HFONT box_font;
static HBRUSH box_brush;
static WNDPROC box_proc;
static HMODULE shell;
static UINT taskbar_created;
static bool in_tray, visible, has_full, mouse_looks;
static Time clouds_at;
static unsigned search_number;

static void act(Act act, int arg);
static void go(Page to);

static void repaint(void) { InvalidateRect(window, NULL, FALSE); }

static void save_settings(void) {
    char text[1200];
    Out out = OUT(text);
    settings_write(&settings, &out);
    write_file(L"\\settings.txt", text);
}

static void save_record(void) {
    enum { SIZE = 20000 };
    char *text = take(SIZE);
    if (!text) return;
    Out out = { text, text + SIZE - 1 };
    record_write(&record, &settings.place, &out);
    write_file(L"\\readings.txt", text);
    give(text);
}

/* ---- The icon by the clock ---- */

static void now_in_words(Out *out) {
    const char *label = "";
    const Entry *e = latest();
    put(out, settings.place.name);
    if (!e) return;
    look_of(&e->reading, hour_of(unix_now()), cover_at(e->at), &label);
    if (has(&e->reading, TEMPERATURE)) put(out, " "), put_fixed(out, e->reading.value[TEMPERATURE], 1), put(out, "\u00b0");
    put(out, " "), put(out, label);
}

/* Adds, updates or removes the icon, and shows a notification if there is a title. */
static void tray(DWORD what, const char *title, const char *text) {
    static BOOL (WINAPI *notify)(DWORD, NOTIFYICONDATAW *);
    if (what == NIM_ADD && !shell) {
        shell = LoadLibraryW(L"shell32.dll");
        notify = shell ? (void *)GetProcAddress(shell, "Shell_NotifyIconW") : NULL;
    }
    if (!notify || (what != NIM_ADD && !in_tray)) return;
    /* The size Windows 2000 knows; newer versions accept it too. */
    NOTIFYICONDATAW n = { .cbSize = offsetof(NOTIFYICONDATAW, guidItem), .hWnd = window, .uID = 1, .uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE, .uCallbackMessage = WM_TRAY };
    n.hIcon = LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    char tip[120];
    Out out = OUT(tip);
    now_in_words(&out);
    widen(tip[0] ? tip : "Subdio Lite", n.szTip, 127);
    if (title) {
        n.uFlags |= NIF_INFO;
        n.dwInfoFlags = (GetVersion() & 255) < 6 ? 1 : 4; /* With the app's own icon, which older versions don't do. */
        widen(title, n.szInfoTitle, COUNT(n.szInfoTitle));
        widen(text, n.szInfo, COUNT(n.szInfo));
    }
    BOOL done = notify(what, &n);
    if (what == NIM_ADD) in_tray = done;
    if (what == NIM_DELETE) in_tray = false;
}

static void retitle(void) {
    char text[160];
    wchar_t wide[160];
    Out out = OUT(text);
    now_in_words(&out);
    if (text[0]) put(&out, " \u2013 ");
    put(&out, "Subdio Lite");
    widen(text, wide, COUNT(wide));
    SetWindowTextW(window, wide);
    if (in_tray) tray(NIM_MODIFY, NULL, NULL);
}

/* ---- Requests, each on a thread of its own so the window never waits ---- */

typedef enum { ASK_WEATHER, TRY_KEY, TRY_PLACES, FIND_PLACES, ASK_CLOUDS } JobKind;

typedef struct {
    JobKind kind;
    unsigned number;
    char key[80], words[96];
    Place places[SPARES];
    int count, chosen, calls;
    Problem problem;
    Reading reading;
    Answer answer;
} Job;

static void ask_station(Job *job, const Place *place, Problem *problem, Reading *reading) {
    char path[160];
    Out out = OUT(path);
    put(&out, "/gw/weather/external/v0/");
    if (place->station[0]) put(&out, "get_locality_weather_data?locality_id="), put(&out, place->station);
    else {
        put(&out, "get_weather_data?latitude="), put_fixed(&out, place->latitude, 5);
        put(&out, "&longitude="), put_fixed(&out, place->longitude, 5);
    }
    Answer a = fetch("www.weatherunion.com", path, job->key);
    *problem = a.status ? read_weather(a.status, a.body, reading) : a.problem;
    if (a.status) job->calls++;
    give(a.memory);
}

/* How much an answer is worth when choosing between stations. */
static int worth(Problem problem, const Reading *r) {
    return problem == FINE ? has(r, TEMPERATURE) ? 3 : 2 : problem == UNSUPPORTED ? 0 : 1;
}

/* Asks the stations of a place in turn until one reports a temperature, since any
   of them can be down or have lost its thermometer. */
static void try_places(Job *job) {
    int best = -1;
    for (int i = 0; i < job->count; i++) {
        Problem problem;
        Reading reading = { .has = 0 };
        ask_station(job, &job->places[i], &problem, &reading);
        if (worth(problem, &reading) > best) {
            best = worth(problem, &reading);
            job->chosen = i, job->problem = problem, job->reading = reading;
        }
        /* Asking another station can't help with these. */
        if (best == 3 || problem == BAD_KEY || problem == QUOTA || problem == REFUSED || problem >= OFFLINE) break;
    }
}

static void put_encoded(Out *out, const char *text) {
    for (; *text; text++) {
        unsigned char c = (unsigned char)*text;
        char piece[4] = { (char)c, 0 };
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
            piece[0] = '%', piece[1] = "0123456789ABCDEF"[c >> 4], piece[2] = "0123456789ABCDEF"[c & 15];
        }
        put(out, piece);
    }
}

static DWORD WINAPI work(void *context) {
    Job *job = context;
    char path[640];
    Out out = OUT(path);
    if (job->kind == FIND_PLACES) {
        put(&out, "/api/?q="), put_encoded(&out, job->words);
        /* India, the only country Weather Union covers. */
        put(&out, "&limit=10&lang=en&bbox=68,6,98,37&layer=city&layer=district&layer=locality&layer=house");
        job->answer = fetch("photon.komoot.io", path, NULL);
    } else if (job->kind == ASK_CLOUDS) {
        /* Two decimals are about a kilometre, which is finer than the models are. */
        put(&out, "/v1/forecast?latitude="), put_fixed(&out, job->places[0].latitude, 2);
        put(&out, "&longitude="), put_fixed(&out, job->places[0].longitude, 2);
        put(&out, "&hourly=cloud_cover,cloud_cover_low,cloud_cover_mid,cloud_cover_high&past_hours=25&forecast_hours=6&timeformat=unixtime");
        job->answer = fetch("api.open-meteo.com", path, NULL);
    } else try_places(job);
    if (!PostMessageW(window, WM_DONE, 0, (LPARAM)job)) give(job->answer.memory), give(job);
    return 0;
}

static Job *new_job(JobKind kind) {
    Job *job = take(sizeof *job);
    if (!job) return NULL;
    job->kind = kind;
    copy(job->key, sizeof job->key, settings.key);
    job->places[0] = settings.place;
    job->count = 1;
    return job;
}

static bool begin(Job *job) {
    /* The last flag makes the size a limit rather than memory taken at once. */
    HANDLE thread = job ? CreateThread(NULL, 256 * 1024, work, job, 0x10000, NULL) : NULL;
    if (!thread) {
        give(job);
        return false;
    }
    CloseHandle(thread);
    return true;
}

static void schedule(void) {
    Time now = unix_now();
    int wait = due(&settings, &record, &attempts, POLL, !visible, now, hour_of(now));
    if (setting_up || asking || wait == NEVER) KillTimer(window, CHECK);
    /* Never longer than half an hour, in case the clock is changed. */
    else SetTimer(window, CHECK, (UINT)(wait < 1 ? 1 : wait > 30 * MINUTE ? 30 * MINUTE : wait) * 1000, NULL);
}

static void ask_weather(Trigger trigger) {
    Time now = unix_now();
    if (asking || setting_up || due(&settings, &record, &attempts, trigger, !visible, now, hour_of(now))) return;
    asking = begin(new_job(ASK_WEATHER));
    if (visible) repaint();
}

static void ask_clouds(void) {
    Time now = unix_now();
    double latitude, longitude;
    if (!settings.clouds || setting_up || !visible || (clouds_at && now - clouds_at < 30 * MINUTE)) return;
    if (!locate(&settings.place, &latitude, &longitude)) return;
    Job *job = new_job(ASK_CLOUDS);
    if (job) job->places[0].latitude = latitude, job->places[0].longitude = longitude;
    if (begin(job)) clouds_at = now;
}

/* A reading arrived, or didn't. */
static void took(Problem problem, const Reading *reading, int calls) {
    Time now = unix_now();
    while (calls--) record_call(&record, now);
    attempt_done(&attempts, &record, problem, now);
    if (problem == FINE) {
        record_add(&record, reading, now);
        looking = -1;
        int alerts[ALERTS], count = settings.alerts ? find_alerts(reading, &settings.levels, alerts) : 0;
        for (int i = 0; i < count; i++) {
            if (!may_tell(&record, alerts[i], now)) continue;
            char text[160];
            Out out = OUT(text);
            alert_detail(&out, reading, alerts[i]), put(&out, " in "), put(&out, settings.place.name);
            tray(NIM_MODIFY, alert_titles[alerts[i]], text);
            break; /* Windows shows one at a time; the most urgent is first. */
        }
    }
    save_record();
    retitle();
}

static void done(Job *job) {
    if (job->kind == FIND_PLACES) {
        if (job->number == search_number && page == PLACE) {
            int before = found_count;
            if (job->answer.status == 200) found_count = add_online(job->answer.body, found, found_count);
            online = found_count > before;
            if (!found_count) copy(message, sizeof message, job->answer.status == 200 ? "No station near there." : "Nothing found. The online search didn't answer.");
        }
    } else if (job->kind == ASK_CLOUDS) {
        if (job->answer.status == 200) cloud_count = read_clouds(job->answer.body, clouds);
        else clouds_at = unix_now() - 25 * MINUTE; /* Try again in five minutes. */
        retitle();
    } else {
        asking = false;
        if (job->kind == ASK_WEATHER) {
            /* The place may have been changed in the meantime. */
            if (same_spot(&job->places[0], &settings.place)) took(job->problem, &job->reading, job->calls);
        } else if (job->kind == TRY_KEY && job->problem == BAD_KEY) {
            copy(message, sizeof message, "Weather Union didn't accept this key.");
        } else if (job->kind == TRY_KEY) {
            /* Each key has its own quota, so the count starts again. */
            copy(settings.key, sizeof settings.key, job->key);
            record.used = 0, record.spent = false, attempts = (Attempts){ 0 };
            save_settings();
            if (settings.placed) took(job->problem, &job->reading, job->calls);
            if (page == KEY) go(setting_up ? PLACE : SETTINGS);
        } else if (job->problem == UNSUPPORTED) {
            Time now = unix_now();
            while (job->calls--) record_call(&record, now);
            copy(message, sizeof message, "Weather Union has no station there. Try a nearby point.");
        } else {
            settings.place = job->places[job->chosen];
            settings.placed = true, setting_up = false;
            record.count = 0, looking = -1, cloud_count = 0, clouds_at = 0, attempts = (Attempts){ 0 };
            save_settings();
            took(job->problem, &job->reading, job->calls);
            go(WEATHER);
            if (settings.alerts) tray(NIM_ADD, NULL, NULL);
            ask_clouds();
        }
    }
    give(job->answer.memory);
    give(job);
    schedule();
    if (visible) repaint();
    else trim();
}

/* ---- Pages with a text box ---- */

static void typed(char *to, int size) {
    wchar_t wide[200];
    GetWindowTextW(box, wide, COUNT(wide));
    narrow(wide, to, size);
}

static void search_now(void) {
    char text[96];
    typed(text, sizeof text);
    search_number++; /* Any answer still on its way is for older words. */
    KillTimer(window, SEARCH);
    message[0] = 0, chosen = 0, online = false;
    if (read_spot(text, &found[0])) found_count = 1;
    else if (!text[0]) found_count = settings.placed ? nearby(&settings.place, found) : 0;
    else {
        found_count = search(text, found);
        /* With a few good matches in the list there is no need to ask online. */
        if (found_count < 3 && strlen(text) >= 3) SetTimer(window, SEARCH, 400, NULL);
        else if (!found_count) copy(message, sizeof message, "Keep typing to search.");
    }
    repaint();
}

static void search_online(void) {
    KillTimer(window, SEARCH);
    Job *job = new_job(FIND_PLACES);
    if (job) typed(job->words, sizeof job->words), job->number = search_number;
    begin(job);
}

static LRESULT CALLBACK on_box(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_KEYDOWN) {
        if (wp == VK_RETURN) return act(page == PLACE ? PICK : CONTINUE, chosen), 0;
        if (wp == VK_ESCAPE) return act(GO_BACK, 0), 0;
        if (page == PLACE && found_count && (wp == VK_DOWN || wp == VK_UP)) {
            chosen = (chosen + (wp == VK_DOWN ? 1 : found_count - 1)) % found_count;
            return repaint(), 0;
        }
        if (wp == VK_TAB) {
            SetFocus(window);
            return SendMessageW(window, m, wp, lp);
        }
    }
    /* These would only make the text box beep. */
    if (m == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) return 0;
    if (m == WM_CHAR && wp == 1) return SendMessageW(w, EM_SETSEL, 0, -1), 0; /* Ctrl+A */
    return CallWindowProcW(box_proc, w, m, wp, lp);
}

static void drop_box(void) {
    HWND old = box;
    box = NULL; /* First, so that messages from its end are ignored. */
    if (old) DestroyWindow(old);
    if (box_font) DeleteObject(box_font);
    if (box_brush) DeleteObject(box_brush);
    box_font = NULL, box_brush = NULL;
}

static void place_box(void) {
    if (!box) return;
    Field f = field_of(page);
    if (box_font) DeleteObject(box_font);
    box_font = make_font(f.size, f.size > 20 ? LIGHT : PLAIN);
    SendMessageW(box, WM_SETFONT, (WPARAM)box_font, FALSE);
    SendMessageW(box, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    SetWindowPos(box, NULL, px(SIDE), px(f.y), px(WIDTH - 2 * SIDE), px(f.size * 3 / 2 + 2), SWP_NOZORDER | SWP_NOACTIVATE);
}

static void go(Page to) {
    drop_box();
    page = to, message[0] = 0, by_keyboard = false, looking = -1;
    hover = focus = (Hit){ 0 };
    found_count = 0, online = false;
    if (to == SETTINGS) starts_up = startup(ASK);
    if (to >= NAME) {
        wchar_t text[96] = L"";
        if (to == NAME) widen(settings.name, text, COUNT(text));
        box_brush = CreateSolidBrush(gdi(themes[settings.theme].paper));
        HWND made = CreateWindowExW(0, L"EDIT", text, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | (to == KEY ? ES_PASSWORD : 0), 0, 0, 10, 10, window, NULL, GetModuleHandleW(NULL), NULL);
        SendMessageW(made, EM_LIMITTEXT, to == NAME ? 40 : 79, 0);
        if (to == KEY) SendMessageW(made, EM_SETPASSWORDCHAR, 0x2022, 0); /* Round dots. */
        box_proc = (WNDPROC)SetWindowLongW(made, GWL_WNDPROC, (LONG)on_box);
        box = made;
        place_box();
        SetFocus(box);
        if (to == PLACE) search_now();
    } else if (visible) SetFocus(window);
    repaint();
}

/* The first question that has not been answered yet. */
static Page first_page(void) {
    if (has_full && !settings.named && !settings.key[0]) return ADOPT;
    return !settings.named ? NAME : !settings.key[0] ? KEY : !settings.placed ? PLACE : WEATHER;
}

/* ---- Opening and closing ---- */

static void open_window(void) {
    bool was = visible;
    visible = true;
    if (!was) go(setting_up ? first_page() : WEATHER), retitle();
    ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(window);
    if (box) SetFocus(box);
    UpdateWindow(window);
    SetTimer(window, TICK, 30000, NULL);
    ask_weather(OPENED);
    ask_clouds();
    schedule();
}

static void close_window(void) {
    if (setting_up || !settings.alerts) {
        DestroyWindow(window);
        return;
    }
    ShowWindow(window, SW_HIDE);
    visible = false;
    KillTimer(window, TICK);
    drop_box();
    drop_fonts();
    schedule();
    trim();
}

static void tray_menu(void) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, GO_WEATHER, L"Open Subdio Lite");
    AppendMenuW(menu, MF_STRING, REFRESH, L"Refresh");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, QUIT, L"Quit");
    SetMenuDefaultItem(menu, GO_WEATHER, FALSE);
    POINT at;
    GetCursorPos(&at);
    SetForegroundWindow(window); /* So that a click elsewhere closes the menu. */
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, window, NULL);
    DestroyMenu(menu);
    if (choice == GO_WEATHER) open_window();
    if (choice == REFRESH) ask_weather(MANUAL);
    if (choice == QUIT) DestroyWindow(window);
}

/* Moves to the reading closest to `wanted`, a half hour of the day strip. */
static void look_at(int wanted) {
    short slots[SLOTS];
    find_slots(slots, unix_now());
    int best = -1, gap = SLOTS;
    for (int i = 0; i < SLOTS && wanted >= 0; i++) {
        int away = i > wanted ? i - wanted : wanted - i;
        if (slots[i] >= 0 && away < gap) best = slots[i], gap = away;
    }
    if (best == record.count - 1) best = -1;
    if (best == looking) return;
    looking = best;
    repaint();
}

/* The pointer left the day strip. A look back with the arrow keys stays. */
static void stop_looking(void) {
    if (mouse_looks && page == WEATHER) look_at(-1);
    mouse_looks = false;
}

static void step_back(int step) {
    int to = looking < 0 ? record.count - 1 + step : looking + step;
    if (to < 0 || (looking < 0 && step > 0)) return;
    looking = to >= record.count - 1 ? -1 : to;
    repaint();
}

static void act(Act act, int arg) {
    switch (act) {
    case GO_SETTINGS: go(SETTINGS); break;
    case GO_DETAILS: go(DETAILS); ask_clouds(); break;
    case GO_WEATHER: go(WEATHER); break;
    case GO_NAME: go(NAME); break;
    case GO_PLACE: go(PLACE); break;
    case GO_KEY: go(KEY); break;
    case GO_LEVELS: go(LEVELS); break;
    case GO_BACK:
        if (setting_up) break;
        if (page == LEVELS || page >= NAME) go(SETTINGS);
        else if (page != WEATHER) go(WEATHER);
        else if (looking >= 0) look_at(-1);
        break;
    case MINIMISE: ShowWindow(window, SW_MINIMIZE); break;
    case CLOSE: close_window(); break;
    case QUIT: DestroyWindow(window); break;
    case REFRESH: ask_weather(MANUAL); break;
    case SWITCH_THEME: set_theme(&settings, next_theme(&settings)); save_settings(); break;
    case SET_THEME: set_theme(&settings, arg); save_settings(); break;
    case SET_CYCLE: settings.cycle ^= true; save_settings(); break;
    case SET_CLOUDS:
        settings.clouds ^= true;
        save_settings();
        ask_clouds();
        break;
    case SET_ALERTS:
        settings.alerts ^= true;
        save_settings();
        tray(settings.alerts ? NIM_ADD : NIM_DELETE, NULL, NULL);
        /* Without alerts there is nothing to wait for, so nothing to start early. */
        if (!settings.alerts && starts_up) starts_up = startup(false);
        break;
    case SET_START:
        starts_up = startup(!starts_up);
        if (starts_up && !settings.alerts) {
            settings.alerts = true;
            save_settings();
            tray(NIM_ADD, NULL, NULL);
        }
        break;
    case LESS: case MORE:
        nudge(&settings.levels, arg, act == MORE ? 1 : -1);
        save_settings();
        break;
    case USUAL: settings.levels = usual_levels; save_settings(); break;
    case OPEN_DASHBOARD: open_page(L"https://www.weatherunion.com/dashboard/"); break;
    case OPEN_CREDIT: open_page(L"https://open-meteo.com/"); break;
    case SKIP:
        if (page == ADOPT) has_full = false;
        else settings.named = true, settings.name[0] = 0, save_settings();
        go(first_page());
        break;
    case CONTINUE:
        if (page == ADOPT) {
            char *json = read_file(L"\\app.subdio.desktop", L"\\config.json");
            has_full = false;
            if (json && settings_adopt(&settings, json)) {
                settings.named = true;
                save_settings();
            }
            give(json);
            setting_up = first_page() != WEATHER;
            if (settings.alerts && !setting_up) tray(NIM_ADD, NULL, NULL);
            go(first_page());
            ask_weather(OPENED);
        } else if (page == NAME) {
            char text[96];
            typed(text, sizeof text);
            copy(settings.name, sizeof settings.name, text);
            settings.named = true;
            save_settings();
            go(setting_up ? first_page() : SETTINGS);
        } else if (page == KEY && !asking) {
            char text[80], *from = text, *to = text;
            typed(text, sizeof text);
            bool plain = true;
            /* A key has no spaces inside; copying one often brings some along. */
            for (; *from; from++) if (*from > ' ' && *from < 127) *to++ = *from; else plain &= *from == ' ';
            *to = 0;
            if (!text[0] || !plain) copy(message, sizeof message, "Paste the key from your Weather Union dashboard.");
            else {
                Job *job = new_job(TRY_KEY);
                if (job) {
                    copy(job->key, sizeof job->key, text);
                    /* On first start there is no place yet; any covered point will do. */
                    if (!settings.placed) job->places[0] = (Place){ .latitude = 12.9784, .longitude = 77.6408 };
                }
                message[0] = 0;
                asking = begin(job);
            }
        }
        break;
    case PICK:
        if (asking || arg >= found_count) break;
        Job *job = new_job(TRY_PLACES);
        if (job) {
            job->count = found[arg].count;
            for (int i = 0; i < job->count; i++) job->places[i] = found[arg].places[i];
        }
        asking = begin(job);
        copy(message, sizeof message, "Checking the station");
        chosen = arg;
        break;
    default: break;
    }
    if (visible) repaint();
}

/* ---- The frame ---- */

/* Whether Windows draws every window by itself first and then puts them together.
   Always so since Windows 8, never before Vista, and on a slow PC with Windows 7
   it is often turned off. */
static bool composed(void) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    HRESULT (WINAPI *ask)(BOOL *) = dwm ? (void *)GetProcAddress(dwm, "DwmIsCompositionEnabled") : NULL;
    BOOL on = FALSE;
    if (ask && ask(&on)) on = FALSE;
    if (dwm) FreeLibrary(dwm);
    return on;
}

/* With a title bar in its style a window gets a shadow and opens smoothly, and
   nothing of the bar is seen. Without composition Windows would draw it. */
static DWORD window_style(void) {
    return WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | (composed() ? WS_CAPTION : 0);
}

static void frame_window(void) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    HRESULT (WINAPI *set)(HWND, DWORD, const void *, DWORD) = dwm ? (void *)GetProcAddress(dwm, "DwmSetWindowAttribute") : NULL;
    HRESULT (WINAPI *extend)(HWND, const int[4]) = dwm ? (void *)GetProcAddress(dwm, "DwmExtendFrameIntoClientArea") : NULL;
    static const DWORD none = 0xfffffffe;
    static const int shadow[4] = { 0, 0, 1, 0 };
    if (extend) extend(window, shadow);
    if (set) set(window, 34, &none, sizeof none); /* No line around it on Windows 11. */
    if (dwm) FreeLibrary(dwm);
    SetWindowPos(window, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

/* ---- Messages ---- */

static void paint(void) {
    PAINTSTRUCT ps;
    HDC screen = BeginPaint(window, &ps);
    int w = ps.rcPaint.right - ps.rcPaint.left, h = ps.rcPaint.bottom - ps.rcPaint.top;
    BITMAPINFO info = { .bmiHeader = { .biSize = sizeof info.bmiHeader, .biWidth = w, .biHeight = -h, .biPlanes = 1, .biBitCount = 32 } };
    void *pixels = NULL;
    HBITMAP picture_ = w > 0 && h > 0 ? CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, NULL, 0) : NULL;
    if (picture_) {
        HDC dc = CreateCompatibleDC(screen);
        HGDIOBJ before = SelectObject(dc, picture_);
        SetViewportOrgEx(dc, -ps.rcPaint.left, -ps.rcPaint.top, NULL);
        SetBkMode(dc, TRANSPARENT);
        SetTextAlign(dc, TA_LEFT | TA_BASELINE);
        canvas.dc = dc, canvas.pixels = pixels;
        canvas.left = ps.rcPaint.left, canvas.top = ps.rcPaint.top, canvas.width = w, canvas.height = h;
        draw_page();
        GdiFlush();
        BitBlt(screen, ps.rcPaint.left, ps.rcPaint.top, w, h, dc, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
        SelectObject(dc, before);
        DeleteDC(dc);
        DeleteObject(picture_);
    }
    EndPaint(window, &ps);
}

static Hit hit_at(int x, int y) {
    x = MulDiv(x, 96, dpi), y = MulDiv(y, 96, dpi);
    for (int i = hit_count - 1; i >= 0; i--) {
        const Hit *h = &hits[i];
        if (x >= h->x && y >= h->y && x < h->x + h->w && y < h->y + h->h) return *h;
    }
    return (Hit){ 0 };
}

static void redraw_hit(const Hit *h) {
    RECT r = { px(h->x) - 4, px(h->y) - 4, px(h->x + h->w) + 4, px(h->y + h->h) + 4 };
    if (h->act) InvalidateRect(window, &r, FALSE);
}

static void set_hover(Hit to) {
    if (page == PLACE && to.act == PICK && chosen != to.arg) chosen = to.arg, repaint();
    if (same_hit(&to, &hover)) return;
    if (to.act != PICK && to.act != LOOK_BACK) redraw_hit(&to);
    if (hover.act != PICK && hover.act != LOOK_BACK) redraw_hit(&hover);
    hover = to.act == PICK || to.act == LOOK_BACK ? (Hit){ 0 } : to;
}

static void move_focus(int step) {
    int now = -1;
    for (int i = 0; i < hit_count; i++) if (same_hit(&hits[i], &focus)) now = i;
    if (!hit_count) return;
    now = now < 0 ? (step > 0 ? 0 : hit_count - 1) : (now + step + hit_count) % hit_count;
    focus = hits[now], by_keyboard = true;
    repaint();
}

static bool on_key(WPARAM key) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if (key == VK_TAB) return move_focus(shift ? -1 : 1), true;
    if (key == VK_ESCAPE) return act(GO_BACK, 0), true;
    if (key == VK_F5 || (ctrl && key == 'R')) return act(REFRESH, 0), true;
    if (setting_up && !by_keyboard) return false;
    if (ctrl && key == VK_OEM_COMMA) return act(page == WEATHER || page == DETAILS ? GO_SETTINGS : GO_BACK, 0), true;
    if (page == WEATHER && (key == VK_LEFT || key == VK_RIGHT)) return step_back(key == VK_LEFT ? -1 : 1), true;
    if (page == WEATHER && (key == VK_DOWN || key == VK_NEXT)) return act(GO_DETAILS, 0), true;
    if (page == DETAILS && (key == VK_UP || key == VK_PRIOR)) return act(GO_WEATHER, 0), true;
    if (by_keyboard && focus.act && (key == VK_RETURN || key == VK_SPACE)) {
        Hit f = focus;
        act(f.act, f.arg);
        return true;
    }
    return false;
}

static LRESULT CALLBACK on_message(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    switch (m) {
    case WM_PAINT: return paint(), 0;
    case WM_ERASEBKGND: return 1;
    case WM_NCCALCSIZE: return 0; /* The page covers the whole window: no title bar, no border. */
    case WM_NCACTIVATE: return DefWindowProcW(w, m, wp, -1); /* And none is drawn over it when the focus changes. */
    case WM_NCHITTEST: {
        POINT at = { x, y };
        ScreenToClient(w, &at);
        return at.y < px(BAR) && !hit_at(at.x, at.y).act ? HTCAPTION : HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        Hit h = hit_at(x, y);
        TRACKMOUSEEVENT leave = { sizeof leave, TME_LEAVE, w, 0 };
        TrackMouseEvent(&leave);
        set_hover(h);
        if (h.act == LOOK_BACK) look_at((MulDiv(x, 96, dpi) - SIDE) / 7), mouse_looks = true;
        else stop_looking();
        return 0;
    }
    case WM_MOUSELEAVE:
        set_hover((Hit){ 0 });
        stop_looking();
        return 0;
    case WM_LBUTTONDOWN: {
        Hit h = hit_at(x, y);
        by_keyboard = false;
        focus = h;
        if (h.act != LOOK_BACK) act(h.act, h.arg);
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (page == WEATHER && (short)HIWORD(wp) < 0) act(GO_DETAILS, 0);
        if (page == DETAILS && (short)HIWORD(wp) > 0) act(GO_WEATHER, 0);
        return 0;
    case WM_KEYDOWN: if (on_key(wp)) return 0; break;
    case WM_SETFOCUS: if (box && !by_keyboard) SetFocus(box); return 0;
    case WM_COMMAND: if ((HWND)lp == box && box && HIWORD(wp) == EN_CHANGE && page == PLACE) search_now(); return 0;
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp, gdi(themes[settings.theme].ink));
        SetBkColor((HDC)wp, gdi(themes[settings.theme].paper));
        return (LRESULT)box_brush;
    case WM_TIMER:
        if (wp == CHECK) ask_weather(POLL), schedule();
        if (wp == SEARCH) search_online();
        if (wp == TICK && !IsIconic(w)) {
            /* Mostly only the line at the bottom has changed. */
            static unsigned ticks;
            RECT foot = { 0, px(478), px(WIDTH), px(HEIGHT) };
            InvalidateRect(w, ++ticks % 10 ? &foot : NULL, FALSE);
            ask_clouds();
        }
        return 0;
    case WM_DONE: return done((Job *)lp), 0;
    case WM_TRAY:
        if (lp == WM_LBUTTONUP || lp == WM_USER + 5) { /* Or a click on a notification. */
            if (visible && GetForegroundWindow() == w) close_window();
            else open_window();
        }
        if (lp == WM_RBUTTONUP) tray_menu();
        return 0;
    case WM_SHOW_ME: return open_window(), 0;
    case WM_LEAVE_NOW: return DestroyWindow(w), 0;
    case WM_CLOSE: return close_window(), 0;
    case WM_SIZE: if (wp == SIZE_MINIMIZED) trim(); break;
    case WM_POWERBROADCAST:
        /* After sleep, give the network a moment to come back. */
        if ((wp == PBT_APMRESUMESUSPEND || wp == 18) && !setting_up) SetTimer(w, CHECK, 20000, NULL);
        return TRUE;
    case 0x031e: /* WM_DWMCOMPOSITIONCHANGED */
        SetWindowLongW(w, GWL_STYLE, (LONG)window_style() | (visible ? WS_VISIBLE : 0));
        frame_window();
        repaint();
        return 0;
    case 0x02e0: { /* WM_DPICHANGED */
        const RECT *r = (const RECT *)lp;
        dpi = LOWORD(wp);
        drop_fonts();
        SetWindowPos(w, NULL, r->left, r->top, px(WIDTH), px(HEIGHT), SWP_NOZORDER | SWP_NOACTIVATE);
        place_box();
        repaint();
        return 0;
    }
    case WM_DESTROY:
        tray(NIM_DELETE, NULL, NULL);
        window = NULL;
        PostQuitMessage(0);
        return 0;
    }
    if (m == taskbar_created && m && in_tray) tray(NIM_ADD, NULL, NULL);
    return DefWindowProcW(w, m, wp, lp);
}

/* ---- Start ---- */

/* The scale of the screen the window is on. The manifest tells Windows not to
   stretch the window itself. */
static int screen_scale(void) {
    UINT (WINAPI *exact)(HWND) = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"); /* Since Windows 10. */
    if (exact && window) return (int)exact(window);
    HDC screen = GetDC(NULL);
    int scale = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(NULL, screen);
    return scale;
}

static bool said(const wchar_t *flag) {
    const wchar_t *line = GetCommandLineW();
    int length = lstrlenW(flag);
    for (; *line; line++) {
        int i = 0;
        while (i < length && line[i] == flag[i]) i++;
        if (i == length) return true;
    }
    return false;
}

static int run(void) {
    HWND other = FindWindowW(CLASS_NAME, NULL);
    if (said(L"--quit")) {
        if (other) PostMessageW(other, WM_LEAVE_NOW, 0, 0);
        for (int i = 0; i < 50 && FindWindowW(CLASS_NAME, NULL); i++) Sleep(100);
        return 0;
    }
    if (other) {
        /* Already running: bring that one to the front. */
        DWORD process;
        GetWindowThreadProcessId(other, &process);
        AllowSetForegroundWindow(process);
        PostMessageW(other, WM_SHOW_ME, 0, 0);
        return 0;
    }

    char *text = read_file(DATA_FOLDER, L"\\settings.txt");
    settings_read(&settings, text ? text : "");
    give(text);
    text = read_file(DATA_FOLDER, L"\\readings.txt");
    record_read(&record, &settings.place, text ? text : "");
    give(text);
    bool quiet = said(L"--tray");
    if (!settings.key[0]) {
        text = read_file(L"\\app.subdio.desktop", L"\\config.json");
        Settings full;
        has_full = text && settings_adopt(&full, text);
        give(text);
    }
    setting_up = first_page() != WEATHER;
    if (quiet && (setting_up || !settings.alerts)) return 0;

    dpi = screen_scale();
    HINSTANCE self = GetModuleHandleW(NULL);
    WNDCLASSW c = { .lpfnWndProc = on_message, .hInstance = self, .lpszClassName = CLASS_NAME };
    c.hIcon = LoadIconW(self, MAKEINTRESOURCEW(1));
    c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    if (!RegisterClassW(&c)) return 1;
    RECT area;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    /* On a very small screen everything gets smaller, so that it still fits. */
    if (px(HEIGHT) > area.bottom - area.top) dpi = (area.bottom - area.top) * 96 / HEIGHT;
    int w = px(WIDTH), h = px(HEIGHT);
    window = CreateWindowExW(0, CLASS_NAME, L"Subdio Lite", window_style(),
        area.left + (area.right - area.left - w) / 2, area.top + (area.bottom - area.top - h) / 2, w, h, NULL, NULL, self, NULL);
    if (!window) return 1;
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    frame_window();
    if (settings.alerts && !setting_up) tray(NIM_ADD, NULL, NULL);
    if (quiet) ask_weather(POLL), schedule(), trim();
    else open_window();

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}

__attribute__((force_align_arg_pointer)) void __stdcall start(void) { ExitProcess((UINT)run()); }
