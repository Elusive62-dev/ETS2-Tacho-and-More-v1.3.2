// ETS2 Tacho and More app: hosts the run sheet core without the game.
//
//   Launcher (APP_KIND=1, "ETS2 Tacho and More Launcher")
//     - ETS2 already running with the plugin -> opens its sheet and exits.
//     - otherwise serves a read-only view of your ETS2 sheets (history, editing filed sheets,
//       Driver Score) and hands over to the game's own sheet as soon as ETS2 starts.
//     --ats                 American Truck Simulator instead of ETS2
//     --ets2-rest disable|restore|status
//                           switch the game's Rest State / Mandatory Break off (or back) in every
//                           profile's config.cfg - used by install.sh on macOS and Linux
//
//   Standalone (APP_KIND=2, "ETS2 Tacho and More Standalone") - the duplicate for FiveM / other truck games:
//     every cell is typed by the driver; the tachograph runs on the PC clock and is switched
//     by the page, hotkeys or Stream Deck web links.
//
//   Common: --no-open (don't open a browser window)
#include <atomic>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "scssdk_telemetry.h"
#include "core_api.h"
#include "http_server.h"
#include "model.h"
#include "platform.h"

#ifndef APP_KIND
#define APP_KIND 2
#endif

namespace fs = std::filesystem;

// ------------------------------------------------------------ fake SDK host
static std::map<scs_event_t, std::pair<scs_telemetry_event_callback_t, scs_context_t>> g_events;
static std::atomic<bool> g_stop{false};

static SCSAPI_VOID h_log(const scs_log_type_t, const scs_string_t msg) { std::printf("  %s\n", msg); std::fflush(stdout); }
static SCSAPI_RESULT h_reg_event(const scs_event_t e, const scs_telemetry_event_callback_t cb, const scs_context_t ctx) {
    g_events[e] = {cb, ctx};
    return SCS_RESULT_ok;
}
static SCSAPI_RESULT h_unreg_event(const scs_event_t e) {
    g_events.erase(e);
    return SCS_RESULT_ok;
}
static SCSAPI_RESULT h_reg_chan(const scs_string_t, const scs_u32_t, const scs_value_type_t, const scs_u32_t,
                                const scs_telemetry_channel_callback_t, const scs_context_t) {
    return SCS_RESULT_ok;  // no telemetry outside the game
}
static SCSAPI_RESULT h_unreg_chan(const scs_string_t, const scs_u32_t, const scs_value_type_t) { return SCS_RESULT_ok; }

[[maybe_unused]] static void frame() {
    auto it = g_events.find(SCS_TELEMETRY_EVENT_frame_end);
    if (it != g_events.end()) it->second.first(SCS_TELEMETRY_EVENT_frame_end, nullptr, it->second.second);
}

static bool start_core(const char* game_id, const char* game_name) {
    scs_telemetry_init_params_v101_t params{};
    params.common.log = h_log;
    params.common.game_name = game_name;
    params.common.game_id = game_id;
    params.common.game_version = SCS_U32_NIL;
    params.register_for_event = h_reg_event;
    params.unregister_from_event = h_unreg_event;
    params.register_for_channel = h_reg_chan;
    params.unregister_from_channel = h_unreg_chan;
    return scs_telemetry_init(SCS_TELEMETRY_VERSION_1_01, &params) == SCS_RESULT_ok;
}

#ifdef _WIN32
static BOOL WINAPI on_console(DWORD) {
    g_stop = true;
    Sleep(2500);  // give main() time to save before Windows ends the process
    return TRUE;
}
#else
static void on_signal(int) { g_stop = true; }
#endif

static void install_stop_handlers() {
#ifdef _WIN32
    SetConsoleCtrlHandler(on_console, TRUE);
#else
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGHUP, on_signal);
#endif
}

static void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// --------------------------------------------------------- game settings tool
// Same rules as Install-RunSheet.ps1 (Windows): any g_* variable whose name contains one of these words.
static bool rest_var(const std::string& name) {
    if (name.rfind("g_", 0) != 0) return false;
    if (name.find("fatigue") != std::string::npos) return true;
    static const char* words[] = {"fatigue", "rest", "reststate", "mandatory", "break", "breaks", "sleep", "sleeping", "tiredness"};
    std::string tok;
    for (size_t i = 2; i <= name.size(); ++i) {
        if (i == name.size() || name[i] == '_') {
            for (const char* w : words)
                if (tok == w) return true;
            tok.clear();
        } else {
            tok += (char)std::tolower((unsigned char)name[i]);
        }
    }
    return false;
}

struct UsetLine {
    size_t val_pos = 0, val_len = 0;
    std::string name, value;
};
static std::vector<UsetLine> parse_uset(const std::string& text) {
    std::vector<UsetLine> out;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        size_t i = pos;
        while (i < eol && (text[i] == ' ' || text[i] == '\t')) ++i;
        if (text.compare(i, 4, "uset") == 0 && i + 4 < eol && (text[i + 4] == ' ' || text[i + 4] == '\t')) {
            i += 4;
            while (i < eol && (text[i] == ' ' || text[i] == '\t')) ++i;
            size_t ns = i;
            while (i < eol && (std::isalnum((unsigned char)text[i]) || text[i] == '_')) ++i;
            std::string name = text.substr(ns, i - ns);
            while (i < eol && (text[i] == ' ' || text[i] == '\t')) ++i;
            if (i < eol && text[i] == '"') {
                size_t q2 = text.find('"', i + 1);
                if (q2 != std::string::npos && q2 < eol) {
                    UsetLine u;
                    u.name = name;
                    u.val_pos = i + 1;
                    u.val_len = q2 - i - 1;
                    u.value = text.substr(u.val_pos, u.val_len);
                    out.push_back(u);
                }
            }
        }
        pos = eol + 1;
    }
    return out;
}

static std::string add_uset(std::string text, const std::string& name, const std::string& value) {
    std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    if (!text.empty() && text.back() != '\n') text += nl;
    return text + "uset " + name + " \"" + value + "\"" + nl;
}

static std::string decode_hex_name(const std::string& hex) {
    if (hex.empty() || hex.size() % 2) return hex;
    std::string out;
    for (size_t i = 0; i < hex.size(); i += 2) {
        if (!std::isxdigit((unsigned char)hex[i]) || !std::isxdigit((unsigned char)hex[i + 1])) return hex;
        out += (char)std::strtol(hex.substr(i, 2).c_str(), nullptr, 16);
    }
    return out;
}

struct ProfileCfg {
    fs::path path;
    std::string label;
};

static std::vector<ProfileCfg> find_profiles(const std::string& game_folder, const char* app_id) {
    std::vector<ProfileCfg> out;
    std::vector<std::pair<fs::path, std::string>> dirs;
    fs::path user = plat::game_user_dir(game_folder);
    dirs.push_back({user / "profiles", "profiles"});
    dirs.push_back({user / "steam_profiles", "steam_profiles"});
    const char* home = std::getenv("HOME");
    fs::path h = home ? fs::path(home) : fs::path(".");
    std::vector<fs::path> steam_roots;
#ifdef _WIN32
    steam_roots.push_back("C:/Program Files (x86)/Steam");
#elif defined(__APPLE__)
    steam_roots.push_back(h / "Library/Application Support/Steam");
#else
    steam_roots.push_back(h / ".steam/steam");
    steam_roots.push_back(h / ".local/share/Steam");
    steam_roots.push_back(h / ".var/app/com.valvesoftware.Steam/.local/share/Steam");
#endif
    std::error_code ec;
    for (auto& root : steam_roots) {
        fs::path ud = root / "userdata";
        if (!fs::is_directory(ud, ec)) continue;
        for (auto& u : fs::directory_iterator(ud, ec)) dirs.push_back({u.path() / app_id / "remote" / "profiles", "Steam Cloud"});
    }
    std::vector<fs::path> seen;
    for (auto& d : dirs) {
        if (!fs::is_directory(d.first, ec)) continue;
        for (auto& e : fs::directory_iterator(d.first, ec)) {
            fs::path cfg = e.path() / "config.cfg";
            if (!fs::exists(cfg, ec)) continue;
            fs::path canon = fs::weakly_canonical(cfg, ec);
            bool dup = false;
            for (auto& s : seen) dup = dup || s == canon;
            if (dup) continue;
            seen.push_back(canon);
            out.push_back({cfg, game_folder + " - profile \"" + decode_hex_name(e.path().filename().string()) + "\" (" + d.second + ")"});
        }
    }
    return out;
}

static std::map<std::string, std::string> read_changes(const fs::path& p) {
    std::map<std::string, std::string> m;
    std::string text;
    if (!plat::read_file(p, text)) return m;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        std::string line = text.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (eq != std::string::npos && line.rfind("g_", 0) == 0) m[line.substr(0, eq)] = line.substr(eq + 1);
        if (eol == std::string::npos) break;
        pos = eol + 1;
    }
    return m;
}

static int rest_tool(const std::string& action, bool ats) {
    const std::string game = ats ? "American Truck Simulator" : "Euro Truck Simulator 2";
    auto profiles = find_profiles(game, ats ? "270880" : "227300");
    if (profiles.empty()) {
        std::printf("  No %s profiles found in %s.\n  Start the game once and make a profile, or switch Rest State and Mandatory Break off in Options > Gameplay.\n",
                    game.c_str(), plat::to_utf8(plat::game_user_dir(game)).c_str());
        return action == "status" ? 0 : 2;
    }
    int changed = 0;
    for (auto& pc : profiles) {
        std::string text;
        if (!plat::read_file(pc.path, text)) {
            std::printf("  %s : could not read %s\n", pc.label.c_str(), plat::to_utf8(pc.path).c_str());
            continue;
        }
        fs::path backup = pc.path, log = pc.path;
        backup += ".runsheet-backup";
        log += ".runsheet-changes";
        auto lines = parse_uset(text);
        if (action == "status") {
            std::string found;
            for (auto& u : lines)
                if (rest_var(u.name)) found += (found.empty() ? "" : ", ") + u.name + "=" + u.value;
            std::printf("  %s : %s\n", pc.label.c_str(), found.empty() ? "no rest settings saved yet" : found.c_str());
            continue;
        }
        if (action == "restore") {
            auto orig = read_changes(log);
            if (orig.empty()) continue;
            std::string out = text;
            std::map<std::string, bool> done;
            for (size_t i = lines.size(); i-- > 0;) {  // back to front keeps earlier offsets valid
                auto it = orig.find(lines[i].name);
                if (it == orig.end()) continue;
                out.replace(lines[i].val_pos, lines[i].val_len, it->second);
                done[lines[i].name] = true;
            }
            for (auto& kv : orig)
                if (!done.count(kv.first)) out = add_uset(out, kv.first, kv.second);
            if (plat::write_file_atomic(pc.path, out)) {
                std::error_code ec;
                fs::remove(log, ec);
                std::printf("  %s : restored\n", pc.label.c_str());
                ++changed;
            }
            continue;
        }
        // disable
        std::string out = text;
        std::vector<std::pair<std::string, std::string>> changes;
        bool found = false;
        for (size_t i = lines.size(); i-- > 0;) {
            const UsetLine& u = lines[i];
            if (!rest_var(u.name)) continue;
            found = true;
            bool integer = !u.value.empty() && u.value.find_first_not_of("-0123456789") == std::string::npos;
            if (!integer) {
                std::printf("      left alone (not an on/off value): %s=%s\n", u.name.c_str(), u.value.c_str());
                continue;
            }
            if (std::atoll(u.value.c_str()) == 0) continue;
            out.replace(u.val_pos, u.val_len, "0");
            changes.push_back({u.name, u.value});
        }
        if (!found) {
            out = add_uset(out, "g_fatigue", "0");
            changes.push_back({"g_fatigue", "1"});
        }
        if (changes.empty()) {
            std::printf("  %s : already off\n", pc.label.c_str());
            continue;
        }
        std::error_code ec;
        if (!fs::exists(backup, ec)) fs::copy_file(pc.path, backup, ec);
        if (!plat::write_file_atomic(pc.path, out)) {
            std::printf("  %s : could not write %s\n", pc.label.c_str(), plat::to_utf8(pc.path).c_str());
            continue;
        }
        auto logged = read_changes(log);
        for (auto& c : changes)
            if (!logged.count(c.first)) logged[c.first] = c.second;
        std::string lt;
        for (auto& kv : logged) lt += kv.first + "=" + kv.second + "\n";
        plat::write_file_atomic(log, lt);
        std::string names;
        for (auto& c : changes) names += (names.empty() ? "" : ", ") + c.first;
        std::printf("  %s : %s\n", pc.label.c_str(), found ? ("switched off " + names).c_str() : "no rest settings yet - added g_fatigue = 0");
        ++changed;
    }
    if (action == "disable") {
        std::printf("\n  Backups: config.cfg.runsheet-backup next to each changed config.cfg.\n"
                    "  In game, check Options > Gameplay: Rest State and Mandatory Break should both be Off.\n"
                    "  SCS has not published the 1.60 setting names, so they are matched by name - if either is\n"
                    "  still On, switch it off there once and the game will keep it.\n");
    }
    if (action == "restore" && !changed) std::printf("  Nothing to restore - no profile was changed by the installer.\n");
    return 0;
}

// ------------------------------------------------------------------- main
[[maybe_unused]] static std::string find_game_sheet(int base_port) {
    for (int p = base_port; p < base_port + 10; ++p) {
        std::string body = HttpServer::get_local(p, "/api/ping", 300);
        if (body.find("\"app\":\"game\"") != std::string::npos) return "http://127.0.0.1:" + std::to_string(p) + "/";
    }
    return "";
}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleTitleW(APP_KIND == 1 ? L"ETS2 Tacho and More Launcher" : L"ETS2 Tacho and More Standalone");
#endif
    bool ats = false, no_open = false;
    std::string rest_action;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--ats") ats = true;
        else if (a == "--no-open") no_open = true;
        else if (a == "--ets2-rest" && i + 1 < argc) rest_action = argv[++i];
        else if (a == "--version") { std::printf("ETS2 Tacho and More 1.3.2\n"); return 0; }
        else if (a == "--help" || a == "-h") {
            std::printf("ETS2 Tacho and More %s\n  --no-open      don't open a browser window\n%s", APP_KIND == 1 ? "Launcher" : "(standalone)",
                        APP_KIND == 1 ? "  --ats          American Truck Simulator\n  --ets2-rest disable|restore|status   game Rest State / Mandatory Break\n" : "");
            return 0;
        }
    }
    if (!rest_action.empty()) {
        if (rest_action != "disable" && rest_action != "restore" && rest_action != "status") {
            std::printf("--ets2-rest needs disable, restore or status\n");
            return 1;
        }
        return rest_tool(rest_action, ats);
    }
    if (no_open) {
#ifdef _WIN32
        _putenv_s("RUNSHEET_NO_LAUNCH", "1");
#else
        setenv("RUNSHEET_NO_LAUNCH", "1", 1);
#endif
    }
    install_stop_handlers();

#if APP_KIND == 1
    const std::string game = ats ? "American Truck Simulator" : "Euro Truck Simulator 2";
    std::printf("ETS2 Tacho and More Launcher - %s\n\n", game.c_str());
    Settings st;
    {
        std::string text;
        if (plat::read_file(plat::data_dir(game) / "settings.ini", text)) settings_from_ini(st, text);
    }
    std::string url = find_game_sheet((int)st.port);
    if (!url.empty()) {
        std::printf("The game is running - opening its run sheet: %s\n", url.c_str());
        plat::open_url(url, st.open_mode == "none" ? "app" : st.open_mode);
        sleep_ms(1500);
        return 0;
    }
    if (!start_core(ats ? "ats_offline" : "eut2_offline", game.c_str())) {
        std::printf("Could not start the run sheet viewer.\n");
        sleep_ms(4000);
        return 1;
    }
    std::string mine = runsheet::server_url();
    std::printf("\n%s isn't running yet.\nYour sheets are open read-only at %s\n"
                "Start the game whenever you like - this window hands over to the game's own sheet and closes.\n"
                "Close this window to stop.\n", game.c_str(), mine.c_str());
    if (!mine.empty()) plat::open_url(mine, st.open_mode == "none" ? "app" : st.open_mode);
    long long handoff_at = 0;
    while (!g_stop && !runsheet::quit_requested()) {
        sleep_ms(250);
        if (!handoff_at && !runsheet::handoff_url().empty()) {
            std::printf("\nThe game's run sheet is up at %s - handing over.\n", runsheet::handoff_url().c_str());
            handoff_at = (long long)plat::unix_seconds() + 6;  // the page moves itself on its next poll
        }
        if (handoff_at && plat::unix_seconds() >= handoff_at) break;
    }
#else
    std::printf("ETS2 Tacho and More (standalone) - daily check, run sheet and tachograph for any truck game\n\n");
    {  // already running? open that one instead of starting a second copy on the same files
        Settings st;
        std::string text;
        st.port = 31400;
        if (plat::read_file(plat::app_data_dir("ETS2 Tacho and More", "Run Sheet") / "settings.ini", text)) settings_from_ini(st, text);
        for (int p = (int)st.port; p < (int)st.port + 10; ++p) {
            std::string body = HttpServer::get_local(p, "/api/ping", 300);
            if (body.find("\"app\":\"standalone\"") != std::string::npos) {
                std::string url = "http://127.0.0.1:" + std::to_string(p) + "/";
                std::printf("ETS2 Tacho and More is already running - opening %s\n", url.c_str());
                plat::open_url(url, st.open_mode == "none" ? "app" : st.open_mode);
                sleep_ms(1500);
                return 0;
            }
        }
    }
    if (!start_core("runsheet", "ETS2 Tacho and More")) {
        std::printf("Could not start ETS2 Tacho and More.\n");
        sleep_ms(4000);
        return 1;
    }
    frame();
    std::printf("\nETS2 Tacho and More is running at %s\nKeep this window open while you play. Close it (or press Ctrl+C) to stop.\n",
                runsheet::server_url().c_str());
    while (!g_stop && !runsheet::quit_requested()) {
        frame();
        sleep_ms(500);
    }
#endif
    std::printf("Saving and closing...\n");
    scs_telemetry_shutdown();
    return 0;
}
