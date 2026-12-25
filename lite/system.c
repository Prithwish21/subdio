/* Files, time and the few parts of Windows that are only loaded when needed. */

#define CLASS_NAME L"SubdioLite"
#define DATA_FOLDER L"\\app.subdio.lite"

static Time unix_now(void) {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return (Time)((f.dwHighDateTime * 4294967296.0 + f.dwLowDateTime) / 1e7 - 11644473600.0);
}

static void local_time(Time at, SYSTEMTIME *local) {
    uint64_t ticks = ((uint64_t)at + 11644473600u) * 10000000u;
    FILETIME f = { (DWORD)ticks, (DWORD)(ticks >> 32) };
    SYSTEMTIME utc;
    FileTimeToSystemTime(&f, &utc);
    if (!SystemTimeToTzSpecificLocalTime(NULL, &utc, local)) *local = utc;
}

/* Local days since 1970. */
static int local_day(Time at) {
    SYSTEMTIME local;
    FILETIME f;
    local_time(at, &local);
    local.wHour = 12;
    SystemTimeToFileTime(&local, &f);
    return (int)(((f.dwHighDateTime * 4294967296.0 + f.dwLowDateTime) / 1e7 - 11644473600.0) / DAY);
}

static void widen(const char *text, wchar_t *to, int size) {
    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, to, size)) *to = 0;
}

static void narrow(const wchar_t *text, char *to, int size) {
    if (!WideCharToMultiByte(CP_UTF8, 0, text, -1, to, size, NULL, NULL)) *to = 0;
}

/* A time of day the way this PC shows it: "4:30 PM", or "4 PM" without minutes. */
static void put_clock(Out *out, Time at, bool minutes) {
    SYSTEMTIME local;
    wchar_t wide[24];
    char text[48];
    local_time(at, &local);
    if (!GetTimeFormatW(LOCALE_USER_DEFAULT, minutes ? TIME_NOSECONDS : TIME_NOMINUTESORSECONDS, &local, NULL, wide, COUNT(wide))) return;
    narrow(wide, text, sizeof text);
    put(out, text);
}

/* ---- Files ---- */

/* Settings and readings, as text, in %APPDATA%. */
static bool data_path(wchar_t to[MAX_PATH * 2], const wchar_t *folder, const wchar_t *file) {
    DWORD length = GetEnvironmentVariableW(L"APPDATA", to, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    lstrcatW(to, folder);
    lstrcatW(to, file);
    return true;
}

static char *read_file(const wchar_t *folder, const wchar_t *file) {
    wchar_t path[MAX_PATH * 2];
    if (!data_path(path, folder, file)) return NULL;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD size = GetFileSize(f, NULL), got = 0;
    char *text = size < 200000 ? take(size + 1) : NULL;
    if (text && !ReadFile(f, text, size, &got, NULL)) got = 0;
    if (text) text[got] = 0;
    CloseHandle(f);
    return text;
}

/* Writes beside the file and then renames, so a power cut can't leave half of it. */
static void write_file(const wchar_t *file, const char *text) {
    wchar_t path[MAX_PATH * 2], spare[MAX_PATH * 2];
    if (!data_path(path, DATA_FOLDER, L"")) return;
    CreateDirectoryW(path, NULL);
    data_path(path, DATA_FOLDER, file);
    data_path(spare, DATA_FOLDER, L"\\new.tmp");
    HANDLE f = CreateFileW(spare, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD length = (DWORD)strlen(text), written = 0;
    bool whole = WriteFile(f, text, length, &written, NULL) && written == length && FlushFileBuffers(f);
    CloseHandle(f);
    if (whole) MoveFileExW(spare, path, MOVEFILE_REPLACE_EXISTING);
}

/* ---- Starting with Windows ---- */

enum { ASK = -1 };

/* Turns starting at sign-in on or off, or asks whether it is on. */
static bool startup(int set) {
    static const wchar_t key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", name[] = L"Subdio Lite";
    HMODULE dll = LoadLibraryW(L"advapi32.dll");
    if (!dll) return false;
    LONG (WINAPI *open)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY) = (void *)GetProcAddress(dll, "RegOpenKeyExW");
    LONG (WINAPI *read)(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD) = (void *)GetProcAddress(dll, "RegQueryValueExW");
    LONG (WINAPI *write)(HKEY, LPCWSTR, DWORD, DWORD, const BYTE *, DWORD) = (void *)GetProcAddress(dll, "RegSetValueExW");
    LONG (WINAPI *erase)(HKEY, LPCWSTR) = (void *)GetProcAddress(dll, "RegDeleteValueW");
    LONG (WINAPI *close)(HKEY) = (void *)GetProcAddress(dll, "RegCloseKey");
    HKEY run;
    bool on = false;
    if (open && read && write && erase && close && !open(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &run)) {
        if (set == true) {
            wchar_t command[MAX_PATH + 16] = L"\"";
            DWORD length = GetModuleFileNameW(NULL, command + 1, MAX_PATH);
            if (length && length < MAX_PATH) {
                lstrcatW(command, L"\" --tray");
                write(run, name, 0, REG_SZ, (const BYTE *)command, (DWORD)(lstrlenW(command) + 1) * 2);
            }
        } else if (set == false) erase(run, name);
        on = !read(run, name, NULL, NULL, NULL, NULL);
        close(run);
    }
    FreeLibrary(dll);
    return on;
}

static void open_page(const wchar_t *address) {
    HMODULE dll = LoadLibraryW(L"shell32.dll");
    HINSTANCE (WINAPI *open)(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, INT) = dll ? (void *)GetProcAddress(dll, "ShellExecuteW") : NULL;
    if (open) open(NULL, NULL, address, NULL, NULL, SW_SHOWNORMAL);
    /* Left loaded: the browser may still be starting. */
}

/* Hands back all memory that is not in use right now. */
static void trim(void) { SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }
