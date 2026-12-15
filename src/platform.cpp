#include "platform.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <mmsystem.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>  // dylibs must not touch environ directly
#define environ (*_NSGetEnviron())
#else
extern char** environ;
#endif
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fs = std::filesystem;

namespace plat {

#ifdef _WIN32
static std::wstring widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
static std::string narrow(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
#endif

std::string to_utf8(const fs::path& p) {
#ifdef _WIN32
    return narrow(p.wstring());
#else
    return p.string();
#endif
}

fs::path from_utf8(const std::string& s) {
#ifdef _WIN32
    return fs::path(widen(s));
#else
    return fs::path(s);
#endif
}

#ifndef _WIN32
static fs::path home_dir() {
    const char* h = std::getenv("HOME");
    return fs::path(h && *h ? h : ".");
}
#endif

fs::path documents_dir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH] = {0};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, buf))) return fs::path(buf);
    return fs::path(L".");
#else
    return home_dir() / "Documents";
#endif
}

fs::path game_user_dir(const std::string& game_folder) {
#ifdef _WIN32
    return documents_dir() / widen(game_folder);
#elif defined(__APPLE__)
    return home_dir() / "Library" / "Application Support" / game_folder;
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    fs::path base = (xdg && *xdg) ? fs::path(xdg) : home_dir() / ".local" / "share";
    return base / game_folder;
#endif
}

static fs::path env_dir() {
    const char* env = std::getenv("RUNSHEET_DATA_DIR");
    if (env && *env) return from_utf8(env);
    return fs::path();
}

// v1.3.1 renamed the data folders. Move the old one across once; if that fails (in use), keep using it.
static fs::path migrate_dir(const fs::path& old_dir, const fs::path& new_dir) {
    std::error_code ec;
    if (old_dir.empty() || fs::exists(new_dir, ec) || !fs::is_directory(old_dir, ec)) return new_dir;
    fs::rename(old_dir, new_dir, ec);
    return ec ? old_dir : new_dir;
}

fs::path data_dir(const std::string& game_folder) {
    fs::path base = env_dir();
    if (base.empty()) base = migrate_dir(game_user_dir(game_folder) / "RunSheets", game_user_dir(game_folder) / "Tacho and More");
    std::error_code ec;
    fs::create_directories(base / "runs", ec);
    return base;
}

fs::path app_data_dir(const std::string& name, const std::string& old_name) {
    fs::path base = env_dir();
    if (base.empty()) base = migrate_dir(old_name.empty() ? fs::path() : documents_dir() / from_utf8(old_name), documents_dir() / from_utf8(name));
    std::error_code ec;
    fs::create_directories(base / "runs", ec);
    return base;
}

static std::tm local_now() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

std::string now_local_iso() {
    std::tm tm = local_now();
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &tm);
    return b;
}

std::string now_stamp() {
    std::tm tm = local_now();
    char b[32];
    std::strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tm);
    return b;
}

bool read_file(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool write_file_atomic(const fs::path& p, const std::string& data) {
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), (std::streamsize)data.size());
        if (!f) return false;
    }
#ifdef _WIN32
    return MoveFileExW(tmp.wstring().c_str(), p.wstring().c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code ec;
    fs::rename(tmp, p, ec);
    return !ec;
#endif
}

bool append_file(const fs::path& p, const std::string& data) {
    std::ofstream f(p, std::ios::binary | std::ios::app);
    if (!f) return false;
    f.write(data.data(), (std::streamsize)data.size());
    return (bool)f;
}

long long unix_seconds() { return (long long)std::time(nullptr); }

long long local_minutes() {
    std::tm tm = local_now();
    // days since 1970-01-01 for the local calendar date (proleptic Gregorian)
    long long y = tm.tm_year + 1900, m = tm.tm_mon + 1, d = tm.tm_mday;
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    long long yoe = y - era * 400;
    long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long long days = era * 146097 + doe - 719468;
    return (days - 4) * 1440 + tm.tm_hour * 60 + tm.tm_min;  // 1970-01-05 was a Monday
}

static bool no_launch() {
    const char* e = std::getenv("RUNSHEET_NO_LAUNCH");
    return e && *e && *e != '0';
}

#ifndef _WIN32
static std::string sh_quote(const std::string& s) {
    std::string o = "'";
    for (char c : s) {
        if (c == '\'') o += "'\\''";
        else o += c;
    }
    return o + "'";
}
// Runs a shell command detached: /bin/sh returns at once, the program carries on in the background.
// LD_LIBRARY_PATH / LD_PRELOAD from the game's runtime are dropped so browsers start cleanly.
static void run_detached(const std::string& cmd) {
    std::string full = "unset LD_LIBRARY_PATH LD_PRELOAD DYLD_INSERT_LIBRARIES; (" + cmd + ") </dev/null >/dev/null 2>&1 &";
    const char* argv[] = {"/bin/sh", "-c", full.c_str(), nullptr};
    pid_t pid = 0;
    if (posix_spawn(&pid, "/bin/sh", nullptr, nullptr, const_cast<char* const*>(argv), environ) == 0) waitpid(pid, nullptr, 0);
}
#endif

void open_url(const std::string& url, const std::string& mode) {
    if (mode != "app" && mode != "browser") return;
    std::fprintf(stderr, "[tacho-and-more] open %s (%s)\n", url.c_str(), mode.c_str());
    if (no_launch()) return;
#ifdef _WIN32
    // ShellExecute wants COM initialised on the calling thread.
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    std::wstring wurl = widen(url);
    bool ok = false;
    if (mode == "app") {
        std::wstring args = L"--app=" + wurl + L" --window-size=1360,960 --autoplay-policy=no-user-gesture-required";
        HINSTANCE h = ShellExecuteW(nullptr, L"open", L"msedge.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        ok = (INT_PTR)h > 32;
    }
    if (!ok) ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (SUCCEEDED(co)) CoUninitialize();
#elif defined(__APPLE__)
    std::string q = sh_quote(url);
    if (mode == "app")
        run_detached("if [ -d '/Applications/Google Chrome.app' ]; then open -na 'Google Chrome' --args --app=" + q +
                     " --window-size=1360,960; elif [ -d '/Applications/Microsoft Edge.app' ]; then open -na 'Microsoft Edge' --args --app=" + q +
                     " --window-size=1360,960; else open " + q + "; fi");
    else
        run_detached("open " + q);
#else
    std::string q = sh_quote(url);
    if (mode == "app")
        run_detached("for b in microsoft-edge microsoft-edge-stable google-chrome google-chrome-stable chromium chromium-browser brave-browser; do "
                     "if command -v \"$b\" >/dev/null 2>&1; then exec \"$b\" --app=" + q + " --window-size=1360,960; fi; done; exec xdg-open " + q);
    else
        run_detached("exec xdg-open " + q);
#endif
}

void open_uri(const std::string& uri) {
    std::fprintf(stderr, "[tacho-and-more] open uri %s\n", uri.c_str());
    if (no_launch()) return;
#ifdef _WIN32
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    ShellExecuteW(nullptr, L"open", widen(uri).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (SUCCEEDED(co)) CoUninitialize();
#elif defined(__APPLE__)
    run_detached("open " + sh_quote(uri));
#else
    run_detached("exec xdg-open " + sh_quote(uri));
#endif
}

// --------------------------------------------------------------- chime
static std::vector<unsigned char> make_chime_wav() {
    const int rate = 22050;
    struct Tone { double f, dur; };
    const Tone tones[] = {{880.0, 0.32}, {0, 0.06}, {659.25, 0.42}, {0, 0.25}, {880.0, 0.32}, {0, 0.06}, {659.25, 0.5}};
    std::vector<int16_t> pcm;
    for (const Tone& t : tones) {
        int n = (int)(t.dur * rate);
        for (int i = 0; i < n; ++i) {
            double v = 0;
            if (t.f > 0) {
                double env = std::min(1.0, i / (rate * 0.01)) * std::exp(-3.0 * i / (double)n);
                v = env * (std::sin(2 * 3.14159265358979 * t.f * i / rate) + 0.3 * std::sin(4 * 3.14159265358979 * t.f * i / rate));
            }
            pcm.push_back((int16_t)(v * 0.45 * 32767));
        }
    }
    uint32_t data_bytes = (uint32_t)(pcm.size() * 2);
    std::vector<unsigned char> w;
    auto put32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) w.push_back((unsigned char)(v >> (8 * i))); };
    auto put16 = [&](uint16_t v) { w.push_back((unsigned char)v); w.push_back((unsigned char)(v >> 8)); };
    auto tag = [&](const char* t) { w.insert(w.end(), t, t + 4); };
    tag("RIFF"); put32(36 + data_bytes); tag("WAVE");
    tag("fmt "); put32(16); put16(1); put16(1); put32(rate); put32(rate * 2); put16(2); put16(16);
    tag("data"); put32(data_bytes);
    for (int16_t s : pcm) put16((uint16_t)s);
    return w;
}

void play_chime() {
    static const std::vector<unsigned char> wav = make_chime_wav();
    std::fprintf(stderr, "[tacho-and-more] *chime* (%zu bytes)\n", wav.size());
    if (no_launch()) return;
#ifdef _WIN32
    PlaySoundW(reinterpret_cast<LPCWSTR>(wav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
#else
    static std::string file;
    if (file.empty()) {
        fs::path p = fs::temp_directory_path() / ("tacho_and_more_chime_" + std::to_string((long long)getuid()) + ".wav");
        if (!write_file_atomic(p, std::string(wav.begin(), wav.end()))) return;
        file = p.string();
    }
#ifdef __APPLE__
    run_detached("exec afplay " + sh_quote(file));
#else
    std::string q = sh_quote(file);
    run_detached("paplay " + q + " || pw-play " + q + " || aplay -q " + q);
#endif
#endif
}

// ------------------------------------------------------------- hotkeys
bool hotkeys_supported() {
#ifdef _WIN32
    return true;
#else
    return false;
#endif
}

static std::string upper(std::string s) {
    for (auto& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

bool parse_hotkey(const std::string& combo, unsigned& mods, unsigned& vk, std::string& error) {
    mods = 0;
    vk = 0;
    error.clear();
    std::vector<std::string> parts;
    std::string cur;
    for (char c : combo) {
        if (c == '+') {
            parts.push_back(cur);
            cur.clear();
        } else if (c != ' ') {
            cur += c;
        }
    }
    parts.push_back(cur);
    if (parts.size() == 1 && parts[0].empty()) return false;  // no binding
    std::string key;
    for (size_t i = 0; i < parts.size(); ++i) {
        std::string u = upper(parts[i]);
        if (u == "CTRL" || u == "CONTROL") mods |= 0x0002;
        else if (u == "SHIFT") mods |= 0x0004;
        else if (u == "ALT") mods |= 0x0001;
        else if (u == "WIN" || u == "META" || u == "CMD") mods |= 0x0008;
        else if (i + 1 == parts.size()) key = u;
        else { error = "unknown modifier " + parts[i]; return false; }
    }
    if (key.empty()) { error = "no key"; return false; }
    static const struct { const char* n; unsigned vk; } named[] = {
        {"INSERT", 0x2D}, {"DELETE", 0x2E}, {"HOME", 0x24}, {"END", 0x23}, {"PAGEUP", 0x21}, {"PAGEDOWN", 0x22},
        {"LEFT", 0x25}, {"UP", 0x26}, {"RIGHT", 0x27}, {"DOWN", 0x28}, {"PAUSE", 0x13}, {"SCROLLLOCK", 0x91},
        {"SPACE", 0x20}, {"TAB", 0x09}, {"NUMMUL", 0x6A}, {"NUMADD", 0x6B}, {"NUMSUB", 0x6D}, {"NUMDEC", 0x6E},
        {"NUMDIV", 0x6F}, {"BACKQUOTE", 0xC0}, {"MINUS", 0xBD}, {"EQUAL", 0xBB}, {"BRACKETLEFT", 0xDB},
        {"BRACKETRIGHT", 0xDD}, {"BACKSLASH", 0xDC}, {"SEMICOLON", 0xBA}, {"QUOTE", 0xDE}, {"COMMA", 0xBC},
        {"PERIOD", 0xBE}, {"SLASH", 0xBF}};
    bool bare_ok = false;  // keys that don't type anything can be used without a modifier
    if (key.size() >= 2 && key[0] == 'F' && std::isdigit((unsigned char)key[1])) {
        int n = std::atoi(key.c_str() + 1);
        if (n < 1 || n > 24) { error = "no such key " + key; return false; }
        vk = 0x70 + (unsigned)(n - 1);
        bare_ok = n >= 13;  // F13-F24: made for macro pads like the Stream Deck
    } else if (key.size() == 1 && key[0] >= 'A' && key[0] <= 'Z') {
        vk = (unsigned)key[0];
    } else if (key.size() == 1 && key[0] >= '0' && key[0] <= '9') {
        vk = (unsigned)key[0];
    } else if (key.size() == 4 && key.rfind("NUM", 0) == 0 && std::isdigit((unsigned char)key[3])) {
        vk = 0x60 + (unsigned)(key[3] - '0');
        bare_ok = true;
    } else {
        for (auto& n : named)
            if (key == n.n) vk = n.vk;
        if (!vk) { error = "unknown key " + key; return false; }
        bare_ok = vk == 0x13 || vk == 0x91 || (vk >= 0x6A && vk <= 0x6F);
    }
    if (!mods && !bare_ok) { error = "add Ctrl, Shift or Alt (or use F13-F24)"; return false; }
    return true;
}

#ifdef _WIN32
static std::function<void(int)> g_hk_cb;
static HANDLE g_hk_thread = nullptr;
static DWORD g_hk_tid = 0;
static HANDLE g_hk_ready = nullptr;
static std::vector<Hotkey>* g_hk_keys = nullptr;
static std::vector<int> g_hk_registered;

static DWORD WINAPI hotkey_proc(LPVOID) {
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // create the message queue
    g_hk_registered.clear();
    for (Hotkey& k : *g_hk_keys) {
        unsigned mods = 0, vk = 0;
        k.ok = false;
        if (!parse_hotkey(k.combo, mods, vk, k.error)) continue;
        if (RegisterHotKey(nullptr, k.id, mods | 0x4000 /*MOD_NOREPEAT*/, vk)) {
            k.ok = true;
            g_hk_registered.push_back(k.id);
        } else {
            k.error = "in use by another program";
        }
    }
    SetEvent(g_hk_ready);
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_HOTKEY && g_hk_cb) g_hk_cb((int)msg.wParam);
    }
    for (int id : g_hk_registered) UnregisterHotKey(nullptr, id);
    return 0;
}
#endif

bool start_hotkeys(std::vector<Hotkey>& keys, std::function<void(int)> cb) {
#ifdef _WIN32
    stop_hotkeys();
    g_hk_cb = std::move(cb);
    g_hk_keys = &keys;
    g_hk_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_hk_thread = CreateThread(nullptr, 0, hotkey_proc, nullptr, 0, &g_hk_tid);
    if (!g_hk_thread) return false;
    WaitForSingleObject(g_hk_ready, 2000);
    g_hk_keys = nullptr;
    bool any = false;
    for (auto& k : keys) any = any || k.ok;
    return any;
#else
    (void)cb;
    for (auto& k : keys) {
        unsigned m, v;
        k.ok = false;
        if (parse_hotkey(k.combo, m, v, k.error)) k.error = "global hotkeys are Windows-only - use the page or Stream Deck web links";
    }
    return false;
#endif
}

void stop_hotkeys() {
#ifdef _WIN32
    if (!g_hk_thread) return;
    PostThreadMessageW(g_hk_tid, WM_QUIT, 0, 0);
    WaitForSingleObject(g_hk_thread, 3000);
    CloseHandle(g_hk_thread);
    if (g_hk_ready) CloseHandle(g_hk_ready);
    g_hk_thread = nullptr;
    g_hk_ready = nullptr;
    g_hk_cb = nullptr;
#endif
}

}  // namespace plat
