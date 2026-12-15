// ETS2 Tacho and More - telemetry plugin (v1.3.2). Formerly "ETS2 Run Sheet".
//
// One sheet per SHIFT: a daily walkaround check for your truck, any number of
// trailer columns and runs (jobs), and an end-of-shift check. A built-in
// tachograph (Drive / Other work / POA / Rest, in game time) tracks drivers'
// hours and working time, and chimes before the 4h30 driving limit.
// The page is served on http://127.0.0.1:31377/ and opened when the game starts / a job is accepted.
//
// The same core also runs without the game, inside the ETS2 Tacho and More app:
//   standalone (game id "runsheet")       - fully manual sheet for any game (FiveM, other truck games)
//   offline    (game id "eut2_offline")   - launcher's read-only view until ETS2 starts, then hands over

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "scssdk_telemetry.h"
#include "eurotrucks2/scssdk_eut2.h"
#include "eurotrucks2/scssdk_telemetry_eut2.h"
#include "amtrucks/scssdk_ats.h"
#include "amtrucks/scssdk_telemetry_ats.h"
#include "common/scssdk_telemetry_common_configs.h"
#include "common/scssdk_telemetry_common_channels.h"
#include "common/scssdk_telemetry_common_gameplay_events.h"
#include "common/scssdk_telemetry_job_common_channels.h"
#include "common/scssdk_telemetry_trailer_common_channels.h"
#include "common/scssdk_telemetry_truck_common_channels.h"

#include "core_api.h"
#include "http_server.h"
#include "model.h"
#include "platform.h"
#include "ui_html.h"

namespace fs = std::filesystem;

#define RUNSHEET_VERSION "1.3.2"

namespace {

const int64_t kDriveLimit = 270;       // 4h30
const int64_t kDailyDrive = 540;       // 9h
const int64_t kDailyDriveExt = 600;    // 10h (twice a week)
const int64_t kWeeklyDrive = 56 * 60;  // 56h
const int64_t kWtdWork = 360;          // 6h working without a break
const int64_t kDailyRest = 540;        // 9h (reduced daily rest)

// ------------------------------------------------------------------ state
enum class App { game, standalone, offline };
App g_app = App::game;
const char* app_name() { return g_app == App::standalone ? "standalone" : g_app == App::offline ? "offline" : "game"; }

struct Live {
    int64_t game_time = -1;
    float odo = -1, speed = 0, fuel = -1, adblue = -1;
    bool parking = false;
    bool have_rest = false;
    int32_t rest_stop = 0;
    float wear_engine = 0, wear_trans = 0, wear_cabin = 0, wear_chassis = 0, wear_wheels = 0;
    float tr_wear_chassis = 0, tr_wear_wheels = 0, tr_wear_body = 0;
    float cargo_damage = 0;
    bool have_trailer_conn = false;
    bool trailer_connected = false;
    bool paused = true;
};

struct JobCfg {
    bool present = false;
    std::string key, cargo_id, cargo, src_city, src_city_id, src_company, src_company_id;
    std::string dst_city, dst_city_id, dst_company, dst_company_id, job_market;
    double cargo_mass = 0, cargo_unit_mass = 0;
    int64_t cargo_unit_count = 0, income = 0, delivery_time = -1, planned_km = 0;
    bool cargo_loaded = false, special = false;
};

struct TruckCfg {
    std::string brand, name, plate, plate_country;
    double fuel_capacity = 0, adblue_capacity = 0;
};

struct TrailerCfg {
    std::string id, brand, name, body, plate, plate_country;
};

Live g_frame;  // written only by channel callbacks on the game thread

std::mutex g_mx;  // guards everything below
Live g_live;
JobCfg g_job;
TruckCfg g_truck;
TrailerCfg g_trailer;
std::unique_ptr<Shift> g_shift;
Tacho g_tacho;
Settings g_settings;
uint64_t g_seq = 1;
bool g_dirty = false;
bool g_tacho_dirty = false;
std::string g_last_filed_key;  // in-session only: don't restart a shift for a job you just filed
struct PendingArchive {
    std::string id, json, history_line;
};
std::vector<PendingArchive> g_pending_archives;
bool g_open_pending = false;
std::chrono::steady_clock::time_point g_open_at;

bool g_cls_pending = false;
int g_cls_frames = 0;
int64_t g_cls_prev_time = -1;
float g_cls_prev_odo = -1;
JobCfg g_cls_job;

float g_prev_fuel = -1, g_prev_adblue = -1;
double g_fuel_session = 0, g_adblue_session = 0;
int g_fuel_idle = 0, g_adblue_idle = 0;
bool g_prev_trailer_conn = false;

uint64_t g_frames = 0;
uint64_t g_truck_cfg_frame = 0;
uint64_t g_cls_start_frame = 0;
uint64_t g_ferry_frame = 0;
int32_t g_rest_before = -1;  // fatigue timer at the previous tacho tick

fs::path g_dir;
std::string g_game_name, g_game_id, g_lan_ip;
bool g_hotkeys_on = false;
HttpServer g_server;
scs_log_t g_log = nullptr;
std::thread::id g_game_thread;
std::chrono::steady_clock::time_point g_last_save, g_last_tacho_save;
std::mutex g_io_mx;
std::atomic<long long> g_last_visible_poll{-100000};

std::mt19937 g_rng((unsigned)std::chrono::steady_clock::now().time_since_epoch().count());
int64_t g_reefer_last_gt = -1;
int64_t g_reefer_alert_id = 0;       // bumps when an excursion starts
fs::path g_game_dir;                 // Documents\Euro Truck Simulator 2 (profiles live here)
std::string g_traffic_detected = "unknown", g_traffic_profile;
std::vector<plat::Hotkey> g_hotkeys;  // last registration result (guarded by g_mx)
std::mutex g_hk_mx;                    // serialises (re)registration
std::string g_handoff;                 // offline: URL of the game's own run sheet
std::atomic<bool> g_quit{false};
long long g_next_probe = 0;
int g_manual_seq = 0;

// server-thread only: alert chime loop
int64_t g_chime_id = 0;
long long g_chime_next = 0;
int g_chime_count = 0;

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void log_msg(const std::string& m, scs_log_type_t t = SCS_LOG_TYPE_message) {
    std::string s = "[tacho-and-more] " + m;
    if (g_log && std::this_thread::get_id() == g_game_thread) g_log(t, s.c_str());
    else std::fprintf(stderr, "%s\n", s.c_str());
}

// ------------------------------------------------------------ attributes
const scs_named_value_t* find_attr(const scs_named_value_t* a, const char* name) {
    for (; a && a->name; ++a)
        if (std::strcmp(a->name, name) == 0) return a;
    return nullptr;
}
std::string attr_str(const scs_named_value_t* a, const char* name) {
    const scs_named_value_t* v = find_attr(a, name);
    if (v && v->value.type == SCS_VALUE_TYPE_string && v->value.value_string.value) return v->value.value_string.value;
    return "";
}
double attr_num(const scs_named_value_t* a, const char* name, double def = 0) {
    const scs_named_value_t* v = find_attr(a, name);
    if (!v) return def;
    switch (v->value.type) {
        case SCS_VALUE_TYPE_float: return v->value.value_float.value;
        case SCS_VALUE_TYPE_double: return v->value.value_double.value;
        case SCS_VALUE_TYPE_u32: return v->value.value_u32.value;
        case SCS_VALUE_TYPE_s32: return v->value.value_s32.value;
        case SCS_VALUE_TYPE_u64: return (double)v->value.value_u64.value;
        case SCS_VALUE_TYPE_s64: return (double)v->value.value_s64.value;
        case SCS_VALUE_TYPE_bool: return v->value.value_bool.value ? 1 : 0;
        default: return def;
    }
}
bool attr_bool(const scs_named_value_t* a, const char* name, bool def = false) {
    const scs_named_value_t* v = find_attr(a, name);
    if (!v) return def;
    if (v->value.type == SCS_VALUE_TYPE_bool) return v->value.value_bool.value != 0;
    return attr_num(a, name, def ? 1 : 0) != 0;
}

std::string currency() {
    if (!g_settings.currency.empty()) return g_settings.currency;
    if (g_app == App::standalone) return "\xC2\xA3";
    return g_game_id == SCS_GAME_ID_ATS ? "$" : "\xE2\x82\xAC";
}
std::string money(int64_t v) { return currency() + std::to_string(v); }
std::string fmt1(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.1f", v);
    return b;
}
std::string fmt_hm(int64_t minutes) {
    char b[32];
    std::snprintf(b, sizeof b, "%lldh %02lldm", (long long)(minutes / 60), (long long)(minutes % 60));
    return b;
}
std::string norm_plate(const std::string& p) {
    std::string o;
    for (char c : p)
        if (isalnum((unsigned char)c)) o += (char)toupper((unsigned char)c);
    return o;
}
double rnd(double a, double b) { return std::uniform_real_distribution<double>(a, b)(g_rng); }
double truck_wear() {
    const Live& L = g_live;
    return (L.wear_engine + L.wear_trans + L.wear_cabin + L.wear_chassis + L.wear_wheels) / 5.0;
}
double trailer_wear() {
    const Live& L = g_live;
    return (L.tr_wear_chassis + L.tr_wear_wheels + L.tr_wear_body) / 3.0;
}
std::string lower(std::string v) {
    for (auto& c : v) c = (char)tolower((unsigned char)c);
    return v;
}
std::string fmt_temp(double t) {
    char b[32];
    std::snprintf(b, sizeof b, "%.1f\xC2\xB0" "C", t);
    return b;
}

// Profile folders are named with the profile name in hex. Returns "" if not hex.
std::string decode_profile(const std::string& hex) {
    if (hex.empty() || hex.size() % 2) return "";
    std::string out;
    for (size_t i = 0; i < hex.size(); i += 2) {
        int v = 0;
        for (int k = 0; k < 2; ++k) {
            char c = (char)toupper((unsigned char)hex[i + k]);
            if (c >= '0' && c <= '9') v = v * 16 + (c - '0');
            else if (c >= 'A' && c <= 'F') v = v * 16 + (c - 'A' + 10);
            else return "";
        }
        out += (char)v;
    }
    return out;
}

// Reads g_police from the most recently used profile's config.cfg.
void detect_traffic_offences() {
    if (g_app == App::standalone) {  // no game profile - the setting decides, fines are logged by hand
        g_traffic_detected = "on";
        g_traffic_profile.clear();
        return;
    }
    std::error_code ec;
    fs::path best;
    fs::file_time_type best_t{};
    for (const char* sub : {"profiles", "steam_profiles"}) {
        fs::path dir = g_game_dir / sub;
        if (!fs::is_directory(dir, ec)) continue;
        for (auto& e : fs::directory_iterator(dir, ec)) {
            fs::path cfg = e.path() / "config.cfg";
            if (!fs::exists(cfg, ec)) continue;
            auto t = fs::last_write_time(cfg, ec);
            if (best.empty() || t > best_t) {
                best = cfg;
                best_t = t;
            }
        }
    }
    g_traffic_detected = "unknown";
    g_traffic_profile.clear();
    if (best.empty()) return;
    std::string text;
    if (!plat::read_file(best, text)) return;
    g_traffic_profile = decode_profile(plat::to_utf8(best.parent_path().filename()));
    std::istringstream in(text);
    std::string line;
    g_traffic_detected = "on";  // g_police defaults to 1
    while (std::getline(in, line)) {
        size_t k = line.find("g_police");
        if (k == std::string::npos) continue;
        size_t q1 = line.find('"', k);
        if (q1 != std::string::npos && q1 + 1 < line.size()) g_traffic_detected = line[q1 + 1] == '0' ? "off" : "on";
    }
}
std::string traffic_effective() {
    if (g_settings.traffic_offences == "on" || g_settings.traffic_offences == "off") return g_settings.traffic_offences;
    return g_traffic_detected;
}

const char* mode_name(const std::string& m) {
    if (m == "drive") return "Drive";
    if (m == "work") return "Other work";
    if (m == "poa") return "Availability (POA)";
    if (m == "rest") return "Break/Rest";
    return "?";
}

// ------------------------------------------------------------ shift helpers
void bump() {
    ++g_seq;
    g_dirty = true;
}

void add_event(const std::string& type, const std::string& text) {
    if (!g_shift) return;
    RunEvent e;
    e.gt = g_live.game_time;
    e.real = plat::now_local_iso();
    e.type = type;
    e.text = text;
    g_shift->events.push_back(e);
    if (g_shift->events.size() > 1500) g_shift->events.erase(g_shift->events.begin(), g_shift->events.begin() + 200);
    bump();
}

Job* active_job() {
    if (!g_shift) return nullptr;
    for (auto it = g_shift->jobs.rbegin(); it != g_shift->jobs.rend(); ++it)
        if (it->status == "active") return &*it;
    return nullptr;
}

std::set<std::string> parse_sigs(const std::string& s) {
    std::set<std::string> out;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t c = s.find(',', pos);
        std::string t = s.substr(pos, c == std::string::npos ? std::string::npos : c - pos);
        if (!t.empty() && t.size() < 40) out.insert(t);
        if (c == std::string::npos) break;
        pos = c + 1;
    }
    return out;
}

bool trailer_checked(const Shift& s, const std::string& plate, int job_index) {
    auto sigs = parse_sigs(s.sigs);
    if (sigs.count("t:*")) return true;
    if (job_index >= 0 && sigs.count("t:#" + std::to_string(job_index))) return true;
    std::string p = norm_plate(plate);
    if (p.empty()) {
        for (auto& t : sigs)
            if (t.rfind("t:", 0) == 0) return true;
        return false;
    }
    return sigs.count("t:" + p) > 0;
}

std::string tacho_summary_json_locked() {
    const Tacho& T = g_tacho;
    return "{\"cont_drive_min\":" + std::to_string(T.cont_drive_min) + ",\"daily_drive_min\":" + std::to_string(T.daily_drive_min) +
           ",\"week_drive_min\":" + std::to_string(T.week_drive_min) + ",\"work_since_break_min\":" + std::to_string(T.work_since_break_min) +
           ",\"day_work_min\":" + std::to_string(T.day_work_min) + ",\"day_break_min\":" + std::to_string(T.day_break_min) +
           ",\"breaks_taken\":" + std::to_string(T.breaks_taken) + "}";
}

std::string history_line(const Shift& s) {
    auto clean = [](std::string v) {
        for (auto& c : v)
            if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        return v;
    };
    double km = (s.end_odo >= 0 && s.start_odo >= 0) ? s.end_odo - s.start_odo : -1;
    std::string from = s.jobs.empty() ? "" : (s.jobs.front().src_city.empty() ? s.jobs.front().src_company : s.jobs.front().src_city);
    std::string to = s.jobs.empty() ? "" : (s.jobs.back().dst_city.empty() ? s.jobs.back().dst_company : s.jobs.back().dst_city);
    std::string cargo = s.jobs.size() == 1 ? s.jobs[0].cargo : std::to_string(s.jobs.size()) + " runs";
    return clean(s.id) + "\t" + clean(s.filed_real.empty() ? s.created_real : s.filed_real) + "\t" + clean(s.status) + "\t" +
           (s.filed ? "1" : "0") + "\t" + clean(from) + "\t" + clean(to) + "\t" + clean(cargo) + "\t" + clean(s.truck_plate) + "\t" +
           (km >= 0 ? fmt1(km) : "") + "\n";
}

void archive_shift_locked(bool by_driver, const std::string& why) {
    if (!g_shift) return;
    Shift& s = *g_shift;
    if (!by_driver) add_event("warning", "Sheet filed automatically: " + why);
    s.filed = by_driver;
    s.status = "closed";
    s.filed_real = plat::now_local_iso();
    s.end_gt = g_live.game_time;
    if (g_live.odo >= 0) s.end_odo = g_live.odo;
    s.end_fuel = g_live.fuel;
    s.end_adblue = g_live.adblue;
    for (auto& j : s.jobs)
        if (j.status == "active" && j.end_odo < 0) j.end_odo = g_live.odo;
    std::string extra = ",\"tacho_segments\":" + segments_json(g_tacho.segs, s.start_gt, g_live.game_time) +
                        ",\"tacho_summary\":" + tacho_summary_json_locked();
    g_pending_archives.push_back({s.id, shift_to_json(s, extra), history_line(s)});
    Job* aj = active_job();
    if (aj && !aj->job_key.empty()) g_last_filed_key = aj->job_key;
    g_shift.reset();
    bump();
}

std::string unique_id() {
    // A sheet that was just auto-filed may not be on disk yet, so check the queue too.
    std::string base = plat::now_stamp(), id = base;
    auto taken = [&](const std::string& c) {
        if (g_shift && g_shift->id == c) return true;
        for (auto& p : g_pending_archives)
            if (p.id == c) return true;
        std::error_code ec;
        return fs::exists(g_dir / "runs" / (c + ".json"), ec);
    };
    for (int n = 2; taken(id); ++n) id = base + "-" + std::to_string(n);
    return id;
}

void request_open(int extra_delay = 0) {
    if (g_settings.open_mode == "none") return;
    g_open_pending = true;
    g_open_at = std::chrono::steady_clock::now() + std::chrono::seconds(g_settings.open_delay + extra_delay);
}

void create_shift_locked(const std::string& origin, bool owned = true) {
    if (g_shift) archive_shift_locked(false, "a new shift started");
    g_shift.reset(new Shift());
    Shift& s = *g_shift;
    s.id = unique_id();
    s.origin = origin;
    s.created_real = plat::now_local_iso();
    s.truck_brand = g_truck.brand;
    s.truck_name = g_truck.name;
    s.truck_plate = g_truck.plate;
    s.truck_plate_country = g_truck.plate_country;
    s.fuel_capacity = g_truck.fuel_capacity;
    s.adblue_capacity = g_truck.adblue_capacity;
    s.start_gt = g_live.game_time;
    s.start_odo = g_live.odo;
    s.start_fuel = g_live.fuel;
    s.start_adblue = g_live.adblue;
    s.owned = owned;
    detect_traffic_offences();  // the profile may have changed since the game started
    s.traffic_offences = traffic_effective();
    g_prev_trailer_conn = g_live.trailer_connected;
    add_event("job", std::string(owned ? "Shift started (own truck)" : "Shift started (company truck)") + std::string(s.truck_plate.empty() ? "" : " - truck " + s.truck_plate));
    log_msg("new shift " + s.id + " (" + origin + ")");
}

bool job_owned(const JobCfg& c) {
    if (g_settings.truck_owned == "yes") return true;
    if (g_settings.truck_owned == "no") return false;
    return c.job_market != "quick_job";
}

// Decide chilled / frozen / none from the trailer body and the cargo.
void init_reefer(Job& j) {
    std::string body = lower(j.trailer_body + " " + j.trailer_name + " " + j.trailer_id);
    bool reefer = body.find("refriger") != std::string::npos || body.find("reefer") != std::string::npos ||
                  body.find("fridge") != std::string::npos || body.find("frigo") != std::string::npos;
    std::string type = "none";
    if (reefer) {
        std::string cargo = lower(j.cargo_id + " " + j.cargo);
        bool frozen = cargo.find("frozen") != std::string::npos || cargo.find("freez") != std::string::npos ||
                      cargo.find("ice") != std::string::npos || cargo.find("frost") != std::string::npos;
        type = frozen ? "frozen" : "chilled";
    }
    if (type == j.temp_type) return;
    j.temp_type = type;
    if (type == "frozen") {
        j.temp_min = -25;
        j.temp_max = -14;
    } else if (type == "chilled") {
        j.temp_min = 1;
        j.temp_max = 7;
    }
    if (type != "none") j.temp_c = rnd(j.temp_min + 0.5, j.temp_max - 0.5);
}

void infringe_temp(Job& j, size_t n, const std::string& why) {
    if (j.exc_infringed) return;
    j.exc_infringed = true;
    add_event("infringement", "CRITICAL: Temperature excursion on Run " + std::to_string(n) + " " + why + " (peak " +
                                  fmt_temp(j.exc_peak) + ", allowed " + fmt_temp(j.temp_min) + " to " + fmt_temp(j.temp_max) + ")");
}

void infringe_temp_recovery(Job& j, size_t n, const std::string& why) {
    if (j.rec_infringed) return;
    j.rec_infringed = true;
    add_event("infringement", "CRITICAL: Temperature recovery on Run " + std::to_string(n) + " " + why + " (restored to " +
                                  fmt_temp(j.rec_temp > -900 ? j.rec_temp : j.temp_c) + ", allowed " + fmt_temp(j.temp_min) + " to " +
                                  fmt_temp(j.temp_max) + ")");
}

// Called once per in-game minute step for the active job.
void reefer_tick(Job& j, size_t n, int64_t now, int64_t dt) {
    if (j.temp_type != "chilled" && j.temp_type != "frozen") return;
    if (j.temp_c < -900) j.temp_c = rnd(j.temp_min + 0.5, j.temp_max - 0.5);
    if (!j.exc_active && j.exc_plan_gt >= 0 && now >= j.exc_plan_gt && j.status == "active") {
        j.exc_active = j.exc_happened = true;
        j.exc_plan_gt = -1;
        j.exc_start_gt = now;
        j.exc_end_gt = now + (int64_t)rnd(40, 100);
        j.exc_peak = j.temp_max + (j.temp_type == "frozen" ? rnd(2.0, 6.5) : rnd(1.5, 5.5));
        j.exc_deadline_gt = now + g_settings.reefer_inform_min;
        j.exc_id = ++g_reefer_alert_id;
        add_event("warning", "Run " + std::to_string(n) + ": trailer temperature OUT OF RANGE - fridge unit fault. Inform the customer within " +
                                 std::to_string(g_settings.reefer_inform_min) + " min");
    }
    double step = std::min<double>((double)dt, 30.0);
    if (j.exc_active) {
        double target = now < j.exc_end_gt ? j.exc_peak : (j.temp_min + j.temp_max) / 2.0;
        double rate = now < j.exc_end_gt ? 0.25 : 0.18;  // degC per game minute
        double d = target - j.temp_c;
        double mv = std::min(std::fabs(d), rate * step);
        j.temp_c += (d > 0 ? mv : -mv) + rnd(-0.03, 0.03);
        if (now >= j.exc_end_gt && j.temp_c <= j.temp_max - 0.2 && j.temp_c >= j.temp_min) {
            j.exc_active = false;
            j.rec_happened = true;
            j.rec_gt = now;
            j.rec_temp = j.temp_c;
            j.rec_deadline_gt = now + g_settings.reefer_inform_min;
            j.rec_informed = false;
            j.rec_informed_gt = -1;
            j.rec_infringed = false;
            j.rec_id = ++g_reefer_alert_id;
            add_event("warning", "HIGH PRIORITY - Run " + std::to_string(n) + ": trailer temperature BACK IN SAFE RANGE (" +
                                     fmt_temp(j.temp_c) + "). Contact the customer within " +
                                     std::to_string(g_settings.reefer_inform_min) + " min to confirm safe temperature");
        }
    } else {
        j.temp_c += rnd(-0.12, 0.12) * std::sqrt(step);
        double lo = j.temp_min + 0.3, hi = j.temp_max - 0.3;
        if (j.temp_c < lo) j.temp_c = lo + (lo - j.temp_c);
        if (j.temp_c > hi) j.temp_c = hi - (j.temp_c - hi);
        if (j.temp_c < j.temp_min || j.temp_c > j.temp_max) j.temp_c = (j.temp_min + j.temp_max) / 2.0;
    }
    if (j.exc_happened && !j.exc_informed && !j.exc_infringed && j.exc_deadline_gt >= 0 && now >= j.exc_deadline_gt)
        infringe_temp(j, n, "was not reported to the customer");
    if (j.rec_happened && !j.rec_informed && !j.rec_infringed && j.rec_deadline_gt >= 0 && now >= j.rec_deadline_gt)
        infringe_temp_recovery(j, n, "was not confirmed to the customer");
    g_dirty = true;
}

bool inform_customer_locked(const std::string& source, const std::string& kind = "", std::string* out_kind = nullptr) {
    if (!g_shift) return false;
    bool want_exc = kind.empty() || kind == "excursion";
    bool want_rec = kind.empty() || kind == "recovery";
    for (size_t i = g_shift->jobs.size(); i-- > 0;) {
        Job& j = g_shift->jobs[i];
        if (want_exc && j.exc_happened && !j.exc_informed) {
            j.exc_informed = true;
            j.exc_informed_gt = g_live.game_time;
            if (out_kind) *out_kind = "excursion";
            add_event("check", "Customer informed of the temperature excursion on Run " + std::to_string(i + 1) + " (" +
                                   fmt_temp(j.temp_c) + ")" + (j.exc_infringed ? " - too late, infringement stands" : "") + " [" + source + "]");
            return true;
        }
        if (want_rec && j.rec_happened && !j.rec_informed) {
            j.rec_informed = true;
            j.rec_informed_gt = g_live.game_time;
            if (out_kind) *out_kind = "recovery";
            add_event("check", "Customer informed that trailer temperature is back in safe range on Run " + std::to_string(i + 1) + " (" +
                                   fmt_temp(j.temp_c) + ")" + (j.rec_infringed ? " - too late, infringement stands" : "") + " [" + source + "]");
            return true;
        }
    }
    return false;
}

void add_job_locked(const JobCfg& c, const std::string& origin) {
    Shift& s = *g_shift;
    // The game has one job at a time; in the standalone app runs can be planned ahead and stay open.
    if (Job* prev = active_job(); prev && g_app == App::game) {
        prev->status = "ended";
        if (prev->end_odo < 0) prev->end_odo = g_live.odo;
    }
    Job j;
    j.origin = origin;
    j.job_key = c.key;
    j.cargo_id = c.cargo_id;
    j.cargo = c.cargo;
    j.cargo_mass = c.cargo_mass;
    j.cargo_unit_mass = c.cargo_unit_mass;
    j.cargo_unit_count = c.cargo_unit_count;
    j.src_city = c.src_city;
    j.src_city_id = c.src_city_id;
    j.src_company = c.src_company;
    j.src_company_id = c.src_company_id;
    j.dst_city = c.dst_city;
    j.dst_city_id = c.dst_city_id;
    j.dst_company = c.dst_company;
    j.dst_company_id = c.dst_company_id;
    j.income = c.income;
    j.delivery_deadline_gt = c.delivery_time;
    j.planned_km = c.planned_km;
    j.cargo_loaded = c.cargo_loaded;
    j.job_market = c.job_market;
    j.special_job = c.special;
    j.truck_plate = g_truck.plate;
    j.trailer_id = g_trailer.id;
    j.trailer_brand = g_trailer.brand;
    j.trailer_name = g_trailer.name;
    j.trailer_body = g_trailer.body;
    j.trailer_plate = g_trailer.plate;
    j.accepted_gt = g_live.game_time;
    j.start_odo = g_live.odo;
    if (g_live.have_trailer_conn && g_live.trailer_connected) {
        j.coupled_gt = g_live.game_time;
        j.coupled_odo = g_live.odo;
    }
    if (j.cargo_loaded) j.loaded_gt = g_live.game_time;
    j.owned = job_owned(c);
    init_reefer(j);
    s.jobs.push_back(j);
    if (!g_truck.plate.empty() && !s.truck_plate.empty() && norm_plate(g_truck.plate) != norm_plate(s.truck_plate))
        add_event("warning", "Run " + std::to_string(s.jobs.size()) + " uses a different truck (" + g_truck.plate + ")");
    std::string from = j.src_city.empty() ? j.src_company : j.src_city, to = j.dst_city.empty() ? j.dst_company : j.dst_city;
    add_event("job", "Run " + std::to_string(s.jobs.size()) + (origin == "loaded" ? " (from loaded save): " : " accepted: ") + j.cargo +
                         (j.cargo_mass > 0 ? " (" + fmt1(j.cargo_mass / 1000.0) + " t)" : std::string()) + " " + from + " \xE2\x86\x92 " + to);
}

// Departure of run n (1-based). Shared by the game (odometer) and the standalone app (button).
void job_departed_locked(Job& r, size_t n) {
    r.departed_gt = g_live.game_time;
    if (g_live.odo >= 0) r.depart_odo = g_live.odo;
    add_event("drive", "Run " + std::to_string(n) + " departed");
    if (g_app == App::game) {  // standalone: no wear telemetry - left blank (typed in Mod data if wanted)
        r.truck_wear_start = truck_wear();
        r.trailer_wear_start = trailer_wear();
    }
    if (g_app == App::game) init_reefer(r);
    if (r.temp_type == "chilled" || r.temp_type == "frozen") {
        r.temp_depart = r.temp_c;
        if (g_settings.reefer_events && rnd(0, 100) < (double)g_settings.reefer_chance) {
            double dur = std::max(60.0, (double)r.planned_km * 0.8);
            r.exc_plan_gt = g_live.game_time + (int64_t)std::max(15.0, rnd(0.15, 0.7) * dur);
        }
    }
    if (r.origin != "loaded") {
        bool ok_truck = g_shift->truck_signed;
        bool ok_trailer = trailer_checked(*g_shift, r.trailer_plate.empty() ? g_trailer.plate : r.trailer_plate, (int)n - 1);
        if (!ok_truck || !ok_trailer) {
            r.moved_before_check = true;
            if (!g_shift->moved_before_check) {
                g_shift->moved_before_check = true;
                g_shift->moved_before_check_gt = g_live.game_time;
            }
            add_event("infringement", std::string("Moved off before the ") +
                                          (!ok_truck ? "truck walkaround check" : "trailer check (" + r.trailer_plate + ")") +
                                          " was signed off");
        }
    }
}

// Common end of a delivery (revenue/damage already filled in by the caller).
void job_delivered_locked(Job& r, size_t n) {
    Shift& s = *g_shift;
    r.status = "delivered";
    r.delivered_gt = g_live.game_time;
    if (g_live.odo >= 0) r.end_odo = g_live.odo;
    s.revenue_total += r.revenue;
    if (g_app == App::game) {
        r.truck_wear_end = truck_wear();
        r.trailer_wear_end = trailer_wear();
        if (r.truck_wear_start < 0) r.truck_wear_start = r.truck_wear_end;
        if (r.trailer_wear_start < 0) r.trailer_wear_start = r.trailer_wear_end;
    }
    if (r.delivery_deadline_gt >= 0 && r.delivered_gt > r.delivery_deadline_gt) {
        r.late = true;
        r.late_min = r.delivered_gt - r.delivery_deadline_gt;
        add_event("warning", "Run " + std::to_string(n) + " delivered " + fmt_hm(r.late_min) + " late");
    }
    if (r.temp_type == "chilled" || r.temp_type == "frozen") {
        r.temp_arrive = r.temp_c;
        r.exc_plan_gt = -1;
        if (r.exc_happened && !r.exc_informed) infringe_temp(r, n, "was delivered without informing the customer");
        if (r.rec_happened && !r.rec_informed) infringe_temp_recovery(r, n, "was delivered without confirming safe temperature to the customer");
        r.exc_active = false;
    }
    std::string where = r.dst_company.empty() ? r.dst_city : (r.dst_city.empty() ? r.dst_company : r.dst_company + ", " + r.dst_city);
    std::string txt = "Run " + std::to_string(n) + " delivered to " + where;
    if (r.delivered_cargo_damage >= 0) txt += " - cargo damage " + fmt1(r.delivered_cargo_damage * 100) + "%";
    if (r.revenue) txt += ", revenue " + money(r.revenue);
    add_event("delivery", txt);
}

std::string make_job_key(const JobCfg& j) {
    return j.src_company_id + "|" + j.src_city_id + "|" + j.dst_company_id + "|" + j.dst_city_id + "|" + j.cargo_id + "|" +
           std::to_string(j.delivery_time);
}

// ---------------------------------------------------------------- tachograph
void tacho_dirty() {
    g_tacho_dirty = true;
    ++g_seq;
}

void tacho_event(const std::string& type, const std::string& text) {
    if (g_shift) add_event(type, text);
    else log_msg(text);
}

void raise_alert(const std::string& level, const std::string& text) {
    Tacho& T = g_tacho;
    T.alert_level = level;
    T.alert_active = true;
    T.alert_id++;
    T.alert_text = text;
    T.alert_gt = g_live.game_time;
    tacho_event("warning", "Alert: " + text);
    tacho_dirty();
}

void clear_drive_alerts() {
    Tacho& T = g_tacho;
    T.alert_soon_fired = T.alert_now_fired = false;
    if (T.alert_active && (T.alert_level == "soon" || T.alert_level == "now")) T.alert_active = false;
}

void break_complete(const std::string& how) {
    Tacho& T = g_tacho;
    bool mattered = T.cont_drive_min > 0 || T.split_partial;
    T.cont_drive_min = 0;
    T.split_partial = false;
    T.infr_cont = false;
    clear_drive_alerts();
    if (mattered) {
        T.breaks_taken++;
        tacho_event("break", "Break complete (" + how + ") - driving time reset, next 4h30 starts");
    }
}

void daily_rest_reset(int64_t rest_len) {
    Tacho& T = g_tacho;
    T.daily_drive_min = T.day_work_min = T.day_break_min = T.day_poa_min = T.day_other_min = 0;
    T.work_since_break_min = T.cont_drive_min = 0;
    T.split_partial = false;
    T.infr_cont = T.warn_daily9 = T.infr_daily10 = T.infr_wtd6 = false;
    clear_drive_alerts();
    T.last_daily_rest_gt = g_live.game_time;
    if (g_shift) g_shift->daily_rest_seen = true;
    tacho_event("break", "Daily rest of " + fmt_hm(rest_len) + " - new working day. Finish this shift before the next one.");
}

void close_rest_stint() {
    Tacho& T = g_tacho;
    int64_t s = T.rest_stint_min;
    T.rest_stint_min = 0;
    if (s >= 15) T.day_break_min += s;
    if (s >= 15 && s < 45 && !T.split_partial && T.cont_drive_min > 0) {
        T.split_partial = true;
        tacho_event("break", "Break of " + std::to_string(s) + " min - counts as the first part of a split break (30 min more needed)");
    }
}

void account(const std::string& rec, int64_t from, int64_t dt) {
    Tacho& T = g_tacho;
    if (rec != T.recorded) {
        if (T.recorded == "rest") close_rest_stint();
        T.recorded = rec;
        T.mode_since_gt = from;
    }
    // activity history
    if (!T.segs.empty() && T.segs.back().mode == rec && T.segs.back().end == from) {
        T.segs.back().end = from + dt;
    } else {
        Segment sg;
        sg.start = from;
        sg.end = from + dt;
        sg.mode = rec;
        T.segs.push_back(sg);
    }
    int64_t cutoff = from + dt - 8 * 1440;
    while (!T.segs.empty() && T.segs.front().end < cutoff) T.segs.erase(T.segs.begin());
    if (g_shift) {
        if (rec == "drive") g_shift->drive_min += dt;
        else if (rec == "work") g_shift->work_min += dt;
        else if (rec == "poa") g_shift->poa_min += dt;
        else g_shift->rest_min += dt;
        g_dirty = true;
    }
    // fixed week (Mon 00:00 - Sun 24:00, in-game)
    int64_t wk = (from + dt) / (7 * 1440);
    if (wk != T.week_index) {
        T.prev_week_drive_min = (T.week_index >= 0 && wk == T.week_index + 1) ? T.week_drive_min : 0;
        T.week_drive_min = 0;
        T.week_index = wk;
        T.infr_week56 = false;
    }

    int64_t lead = g_settings.alert_lead;
    if (rec == "drive") {
        if (g_settings.card_required && !T.card_in && !T.infr_nocard) {
            T.infr_nocard = true;
            tacho_event("infringement", "Driving without a driver card inserted (Reg (EU) 165/2014 Art. 34)");
        }
        T.cont_drive_min += dt;
        T.daily_drive_min += dt;
        T.week_drive_min += dt;
        T.work_since_break_min += dt;
        T.day_work_min += dt;
        if (lead > 0 && !T.alert_soon_fired && T.cont_drive_min >= kDriveLimit - lead && T.cont_drive_min < kDriveLimit) {
            T.alert_soon_fired = true;
            raise_alert("soon", "Break due in " + std::to_string(kDriveLimit - T.cont_drive_min) + " min - " + fmt_hm(T.cont_drive_min) +
                                    " driven since your last break");
        }
        if (!T.alert_now_fired && T.cont_drive_min >= kDriveLimit) {
            T.alert_now_fired = T.alert_soon_fired = true;
            raise_alert("now", "4h30 driving reached - stop and take a 45 min break now");
        }
        if (T.cont_drive_min > kDriveLimit && !T.infr_cont) {
            T.infr_cont = true;
            tacho_event("infringement", "Over 4h30 driving without a 45 min break (EC 561/2006 Art. 7)");
        }
        if (T.daily_drive_min > kDailyDrive && !T.warn_daily9) {
            T.warn_daily9 = true;
            tacho_event("warning", "Daily driving passed 9h (10h allowed twice a week)");
        }
        if (T.daily_drive_min > kDailyDriveExt && !T.infr_daily10) {
            T.infr_daily10 = true;
            tacho_event("infringement", "Daily driving over 10h (EC 561/2006 Art. 6)");
        }
        if (T.week_drive_min > kWeeklyDrive && !T.infr_week56) {
            T.infr_week56 = true;
            tacho_event("infringement", "Weekly driving over 56h (EC 561/2006 Art. 6)");
        }
    } else if (rec == "work") {
        T.work_since_break_min += dt;
        T.day_work_min += dt;
        T.day_other_min += dt;
    } else if (rec == "poa") {
        T.day_poa_min += dt;
    } else {  // rest
        int64_t prev = T.rest_stint_min;
        T.rest_stint_min += dt;
        int64_t now = T.rest_stint_min;
        if (prev < 15 && now >= 15) {
            T.work_since_break_min = 0;
            T.infr_wtd6 = false;
        }
        if (prev < 45 && now >= 45) break_complete(fmt_hm(now) + " rest");
        else if (T.split_partial && prev < 30 && now >= 30) break_complete("split 15 + 30");
        if (prev < kDailyRest && now >= kDailyRest) daily_rest_reset(now);
    }
    if (T.work_since_break_min > kWtdWork && !T.infr_wtd6) {
        T.infr_wtd6 = true;
        tacho_event("infringement", "Worked over 6h without a break (Road Transport (Working Time) Regs 2005)");
    }
    tacho_dirty();
}

void tacho_tick_locked() {
    Tacho& T = g_tacho;
    const Live& L = g_live;
    if (L.game_time < 0) return;
    bool moving = std::fabs(L.speed) * 3.6f > 1.5f;
    if (T.last_gt < 0) {
        T.last_gt = L.game_time;
        T.was_moving = moving;
        T.recorded = moving ? "drive" : T.manual;
        T.mode_since_gt = L.game_time;
        tacho_dirty();
        return;
    }
    int64_t dt = L.game_time - T.last_gt;
    if (dt == 0) return;
    if (dt < 0 || dt > 3 * 1440) {  // save loaded at a different time: don't account
        T.last_gt = L.game_time;
        while (!T.segs.empty() && T.segs.back().start > L.game_time) T.segs.pop_back();
        if (!T.segs.empty() && T.segs.back().end > L.game_time) T.segs.back().end = L.game_time;
        tacho_dirty();
        return;
    }
    if (dt > 20) {
        // A jump in the clock: sleeping, a ferry/train crossing, or a save load.
        bool save_load = g_truck_cfg_frame + 10 >= g_frames && g_ferry_frame + 10 < g_frames;
        bool slept = L.have_rest && g_rest_before >= 0 && L.rest_stop > g_rest_before + 60;  // fatigue timer refilled
        if (!save_load || slept) {
            int64_t from = T.last_gt;
            account("rest", from, dt);
            tacho_event("tacho", "Clock skipped " + fmt_hm(dt) + " (sleep/ferry/train) - recorded as rest");
        }
        T.last_gt = L.game_time;
        T.was_moving = moving;
        if (L.have_rest) g_rest_before = L.rest_stop;
        return;
    }
    if (T.was_moving && !moving) {
        if (!T.keep_after_stop && g_settings.after_drive_mode != "keep") T.manual = g_settings.after_drive_mode;
        T.keep_after_stop = false;
    }
    account(moving ? "drive" : T.manual, T.last_gt, dt);
    T.was_moving = moving;
    T.last_gt = L.game_time;
    if (L.have_rest) g_rest_before = L.rest_stop;
}

bool set_mode_locked(const std::string& mode, const std::string& source) {
    if (mode != "drive" && mode != "work" && mode != "poa" && mode != "rest") return false;
    Tacho& T = g_tacho;
    bool moving = std::fabs(g_live.speed) * 3.6f > 1.5f;
    if (T.manual == mode && (moving || T.recorded == mode)) return true;
    T.manual = mode;
    T.keep_after_stop = moving && mode != "drive";
    // Choosing a mode after stopping (even within the same game minute) beats the
    // automatic "switch to Other work when you stop".
    if (!moving) T.was_moving = false;
    if (!moving && T.recorded != mode) {
        if (T.recorded == "rest") close_rest_stint();
        T.recorded = mode;
        T.mode_since_gt = g_live.game_time;
    }
    tacho_event("tacho", std::string("Tachograph set to ") + mode_name(mode) + " (" + source + ")" +
                             (moving && mode != "drive" ? " - takes effect when you stop" : ""));
    tacho_dirty();
    return true;
}

bool moving_now() { return std::fabs(g_live.speed) * 3.6f > 1.5f; }

// Driver card in slot 1. Returns "" or an error for the page.
std::string card_locked(const std::string& act, std::string country, const std::string& source) {
    Tacho& T = g_tacho;
    std::string c;
    for (char ch : country)
        if (std::isalpha((unsigned char)ch) && c.size() < 3) c += (char)std::toupper((unsigned char)ch);
    if (c.empty()) c = T.card_country.empty() ? "UK" : T.card_country;
    bool insert = act == "insert" || (act == "toggle" && !T.card_in);
    if (insert) {
        if (T.card_in) return "";
        T.card_in = true;
        T.card_in_gt = g_live.game_time;
        T.card_country = c;
        T.infr_nocard = false;
        tacho_event("tacho", "Driver card inserted - start country " + c + " (" + source + ")");
    } else {
        if (!T.card_in) return "";
        if (moving_now()) return "Stop the vehicle before taking the card out";
        T.card_in = false;
        T.card_out_gt = g_live.game_time;
        T.card_country = c;
        tacho_event("tacho", "Driver card withdrawn - end country " + c + " (" + source + ")");
    }
    tacho_dirty();
    return "";
}

// Roleplay convenience after filing a shift: clear the day's hours without a real rest.
void reset_hours_locked(bool week, const std::string& source) {
    Tacho& T = g_tacho;
    T.rest_stint_min = 0;
    T.daily_drive_min = T.day_work_min = T.day_break_min = T.day_poa_min = T.day_other_min = 0;
    T.work_since_break_min = T.cont_drive_min = 0;
    T.breaks_taken = 0;
    T.split_partial = false;
    T.infr_cont = T.warn_daily9 = T.infr_daily10 = T.infr_wtd6 = false;
    clear_drive_alerts();
    T.alert_active = false;
    T.last_daily_rest_gt = g_live.game_time;
    if (week) {
        T.week_drive_min = T.prev_week_drive_min = 0;
        T.infr_week56 = false;
    }
    tacho_event("tacho", std::string("Driving and working time reset by the driver") + (week ? " (incl. weekly driving)" : "") +
                             " - roleplay reset, no real rest taken (" + source + ")");
    tacho_dirty();
}

bool dismiss_alert_locked(const std::string& source) {
    Tacho& T = g_tacho;
    if (!T.alert_active) return false;
    T.alert_active = false;
    tacho_event("tacho", "Alert dismissed (" + source + ")");
    tacho_dirty();
    return true;
}

// ------------------------------------------------------- event callbacks
SCSAPI_VOID on_configuration(const scs_event_t, const void* const event_info, const scs_context_t) {
    const scs_telemetry_configuration_t* cfg = static_cast<const scs_telemetry_configuration_t*>(event_info);
    if (!cfg || !cfg->id) return;
    const scs_named_value_t* a = cfg->attributes;
    std::string id = cfg->id;
    std::lock_guard<std::mutex> lk(g_mx);

    if (id == SCS_TELEMETRY_CONFIG_truck) {
        TruckCfg t;
        t.brand = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_brand);
        t.name = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_name);
        t.plate = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_license_plate);
        t.plate_country = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_license_plate_country);
        t.fuel_capacity = attr_num(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_fuel_capacity);
        t.adblue_capacity = attr_num(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_adblue_capacity);
        g_truck = t;
        g_truck_cfg_frame = g_frames;
        g_prev_fuel = g_prev_adblue = -1;  // a truck swap is not a refuel
        if (g_shift && g_shift->truck_plate.empty()) {
            g_shift->truck_brand = t.brand;
            g_shift->truck_name = t.name;
            g_shift->truck_plate = t.plate;
            g_shift->truck_plate_country = t.plate_country;
            g_shift->fuel_capacity = t.fuel_capacity;
            g_shift->adblue_capacity = t.adblue_capacity;
            bump();
        }
        ++g_seq;
        return;
    }

    if (id == SCS_TELEMETRY_CONFIG_trailer || id == "trailer.0") {
        if (!a || !a->name) return;
        TrailerCfg t;
        t.id = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_id);
        t.brand = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_brand);
        t.name = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_name);
        t.body = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_body_type);
        t.plate = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_license_plate);
        t.plate_country = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_license_plate_country);
        g_trailer = t;
        Job* j = active_job();
        if (j && j->departed_gt < 0) {
            j->trailer_id = t.id;
            j->trailer_brand = t.brand;
            j->trailer_name = t.name;
            j->trailer_body = t.body;
            j->trailer_plate = t.plate;
            init_reefer(*j);
            bump();
        }
        ++g_seq;
        return;
    }

    if (id == SCS_TELEMETRY_CONFIG_job) {
        JobCfg j;
        j.present = a && a->name;
        if (j.present) {
            j.cargo_id = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo_id);
            j.cargo = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo);
            j.cargo_mass = attr_num(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo_mass);
            j.cargo_unit_mass = attr_num(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo_unit_mass);
            j.cargo_unit_count = (int64_t)attr_num(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo_unit_count);
            j.src_city = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_city);
            j.src_city_id = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_city_id);
            j.src_company = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_company);
            j.src_company_id = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_source_company_id);
            j.dst_city = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_city);
            j.dst_city_id = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_city_id);
            j.dst_company = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_company);
            j.dst_company_id = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_destination_company_id);
            j.income = (int64_t)attr_num(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_income);
            j.delivery_time = (int64_t)attr_num(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_delivery_time, -1);
            j.planned_km = (int64_t)attr_num(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_planned_distance_km);
            j.cargo_loaded = attr_bool(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_is_cargo_loaded, true);
            j.job_market = attr_str(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_job_market);
            j.special = attr_bool(a, SCS_TELEMETRY_CONFIG_ATTRIBUTE_special_job);
            j.key = make_job_key(j);
        }
        g_job = j;
        ++g_seq;
        if (!j.present) {
            g_cls_pending = false;
            return;
        }
        if (g_shift) {
            for (auto& job : g_shift->jobs) {
                if (job.job_key != j.key) continue;
                // same job again (cargo loaded, save reloaded, ...)
                if (!job.cargo_loaded && j.cargo_loaded && job.loaded_gt < 0 && job.status == "active") {
                    job.loaded_gt = g_live.game_time;
                    add_event("job", "Cargo loaded at " + (j.src_company.empty() ? j.src_city : j.src_company));
                }
                job.cargo_loaded = j.cargo_loaded;
                bump();
                g_cls_pending = false;
                return;
            }
        }
        if (j.key == g_last_filed_key) return;
        g_cls_pending = true;
        g_cls_frames = 0;
        g_cls_start_frame = g_frames;
        g_cls_prev_time = g_live.game_time;
        g_cls_prev_odo = g_live.odo;
        g_cls_job = j;
        return;
    }
}

SCSAPI_VOID on_gameplay(const scs_event_t, const void* const event_info, const scs_context_t) {
    const scs_telemetry_gameplay_event_t* ev = static_cast<const scs_telemetry_gameplay_event_t*>(event_info);
    if (!ev || !ev->id) return;
    const scs_named_value_t* a = ev->attributes;
    std::string id = ev->id;
    std::lock_guard<std::mutex> lk(g_mx);
    if (id == SCS_TELEMETRY_GAMEPLAY_EVENT_player_use_ferry || id == SCS_TELEMETRY_GAMEPLAY_EVENT_player_use_train) g_ferry_frame = g_frames;
    if (!g_shift) return;
    Shift& s = *g_shift;
    Job* jp = active_job();

    if (id == SCS_TELEMETRY_GAMEPLAY_EVENT_job_delivered && jp) {
        Job& r = *jp;
        r.revenue = (int64_t)attr_num(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_revenue);
        r.earned_xp = (int64_t)attr_num(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_earned_xp);
        r.delivered_cargo_damage = attr_num(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_cargo_damage, -1);
        r.delivered_distance_km = attr_num(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_distance_km, -1);
        r.delivery_minutes = (int64_t)attr_num(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_delivery_time, -1);
        r.auto_park_used = attr_bool(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_auto_park_used);
        r.auto_load_used = attr_bool(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_auto_load_used);
        job_delivered_locked(r, (size_t)(jp - &s.jobs[0]) + 1);
        if (g_settings.auto_open_delivery) request_open();
    } else if (id == SCS_TELEMETRY_GAMEPLAY_EVENT_job_cancelled && jp) {
        jp->status = "cancelled";
        jp->cancelled_gt = g_live.game_time;
        jp->end_odo = g_live.odo;
        jp->cancel_penalty = (int64_t)attr_num(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_cancel_penalty);
        add_event("job", "Job cancelled (penalty " + money(jp->cancel_penalty) + ")");
    } else if (id == SCS_TELEMETRY_GAMEPLAY_EVENT_player_fined) {
        std::string off = attr_str(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_fine_offence);
        int64_t amt = (int64_t)attr_num(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_fine_amount);
        std::replace(off.begin(), off.end(), '_', ' ');
        s.fines_count++;
        s.fines_total += amt;
        add_event("fine", "Fined for " + (off.empty() ? std::string("offence") : off) + " (" + money(amt) + ")");
    } else if (id == SCS_TELEMETRY_GAMEPLAY_EVENT_player_tollgate_paid) {
        int64_t amt = (int64_t)attr_num(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_pay_amount);
        s.tolls_total += amt;
        add_event("toll", "Toll paid " + money(amt));
    } else if (id == SCS_TELEMETRY_GAMEPLAY_EVENT_player_use_ferry || id == SCS_TELEMETRY_GAMEPLAY_EVENT_player_use_train) {
        bool ferry = id == SCS_TELEMETRY_GAMEPLAY_EVENT_player_use_ferry;
        std::string from = attr_str(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_source_name);
        std::string to = attr_str(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_target_name);
        int64_t amt = (int64_t)attr_num(a, SCS_TELEMETRY_GAMEPLAY_EVENT_ATTRIBUTE_pay_amount);
        add_event(ferry ? "ferry" : "train",
                  std::string(ferry ? "Ferry" : "Train") + ": " + from + " \xE2\x86\x92 " + to + " (" + money(amt) + ")");
    }
}

SCSAPI_VOID on_paused(const scs_event_t event, const void* const, const scs_context_t) {
    g_frame.paused = (event == SCS_TELEMETRY_EVENT_paused);
}

void track_frame_locked() {
    const Live& L = g_live;

    if (g_cls_pending && L.game_time >= 0 && ++g_cls_frames >= 3) {
        g_cls_pending = false;
        bool truck_changed = g_truck_cfg_frame + 1 >= g_cls_start_frame;
        bool time_ok = g_cls_prev_time >= 0 && L.game_time >= g_cls_prev_time && L.game_time - g_cls_prev_time <= 3;
        bool odo_ok = truck_changed || (g_cls_prev_odo >= 0 && std::fabs(L.odo - g_cls_prev_odo) < 1.0f);
        std::string origin = (time_ok && odo_ok) ? "accepted" : "loaded";
        bool owned = job_owned(g_cls_job);
        if (!g_shift) {
            create_shift_locked(origin, owned);
        } else {
            bool same_truck = g_truck.plate.empty() || g_shift->truck_plate.empty() ||
                              norm_plate(g_truck.plate) == norm_plate(g_shift->truck_plate);
            // Own truck: the sheet stays open for every job until the driver finishes the shift.
            // Company truck (quick job) or a different truck: that vehicle needs its own sheet.
            if (!(owned && g_shift->owned && same_truck)) {
                archive_shift_locked(false, !same_truck ? "a different truck was taken" : "a company (quick job) truck is used");
                create_shift_locked(origin, owned);
            }
        }
        add_job_locked(g_cls_job, origin);
        if (g_settings.auto_open) request_open(origin == "accepted" ? 0 : 8);
    }

    tacho_tick_locked();

    if (L.game_time >= 0) {
        if (g_reefer_last_gt >= 0 && L.game_time > g_reefer_last_gt && L.game_time - g_reefer_last_gt < 3 * 1440) {
            if (g_app == App::standalone && g_shift) {
                for (size_t i = 0; i < g_shift->jobs.size(); ++i)
                    if (g_shift->jobs[i].status == "active") reefer_tick(g_shift->jobs[i], i + 1, L.game_time, L.game_time - g_reefer_last_gt);
            } else if (Job* rj = active_job()) {
                reefer_tick(*rj, (size_t)(rj - &g_shift->jobs[0]) + 1, L.game_time, L.game_time - g_reefer_last_gt);
            }
        }
        g_reefer_last_gt = L.game_time;
    }

    Job* jp = active_job();
    if (jp) {
        Job& r = *jp;
        if (L.have_trailer_conn) {
            if (L.trailer_connected && !g_prev_trailer_conn) {
                r.coupled_gt = L.game_time;
                r.coupled_odo = L.odo;
                add_event("job", "Trailer coupled" + (g_trailer.plate.empty() ? std::string() : " (" + g_trailer.plate + ")"));
            } else if (!L.trailer_connected && g_prev_trailer_conn) {
                add_event("job", "Trailer uncoupled" + (g_trailer.plate.empty() ? std::string() : " (" + g_trailer.plate + ")"));
            }
        }
        if (r.departed_gt < 0 && L.odo >= 0) {
            bool dep = false;
            if (L.have_trailer_conn && L.trailer_connected && r.coupled_odo >= 0 && L.odo - r.coupled_odo > 0.5) dep = true;
            if (!L.have_trailer_conn && r.start_odo >= 0 && L.odo - r.start_odo > 5.0) dep = true;
            if (r.start_odo < 0) r.start_odo = L.odo;
            if (dep) job_departed_locked(r, (size_t)(jp - &g_shift->jobs[0]) + 1);
        }
        if (L.cargo_damage > r.max_cargo_damage + 0.0005f) {
            r.max_cargo_damage = L.cargo_damage;
            g_dirty = true;
        }
    }
    if (g_shift) {
        Shift& s = *g_shift;
        bool slow = std::fabs(L.speed) * 3.6f < 2.0f;
        if (g_prev_fuel >= 0 && L.fuel >= 0) {
            float d = L.fuel - g_prev_fuel;
            if (d > 0.0005f && d < 2000.f && slow) {
                g_fuel_session += d;
                s.fuel_added += d;
                g_fuel_idle = 0;
            } else if (g_fuel_session > 0 && ++g_fuel_idle > 90) {
                add_event("refuel", "Refuelled " + fmt1(g_fuel_session) + " L diesel");
                g_fuel_session = 0;
            }
        }
        if (g_prev_adblue >= 0 && L.adblue >= 0) {
            float d = L.adblue - g_prev_adblue;
            if (d > 0.0005f && d < 500.f && slow) {
                g_adblue_session += d;
                s.adblue_added += d;
                g_adblue_idle = 0;
            } else if (g_adblue_session > 0 && ++g_adblue_idle > 90) {
                add_event("refuel", "AdBlue added " + fmt1(g_adblue_session) + " L");
                g_adblue_session = 0;
            }
        }
    }
    g_prev_fuel = L.fuel;
    g_prev_adblue = L.adblue;
    g_prev_trailer_conn = L.trailer_connected;
}

// Standalone: the tachograph runs on the PC clock (optionally sped up).
int64_t standalone_now_locked() {
    Tacho& T = g_tacho;
    long long real = plat::unix_seconds();
    int64_t speed = std::max<int64_t>(1, g_settings.clock_speed);
    if (speed == 1) {
        T.clock_speed_used = 1;
        return plat::local_minutes();
    }
    if (T.clock_anchor_real < 0 || T.clock_speed_used != speed) {
        T.clock_anchor_gt = T.last_gt >= 0 ? T.last_gt : plat::local_minutes();
        T.clock_anchor_real = real;
        T.clock_speed_used = speed;
        tacho_dirty();
    }
    return T.clock_anchor_gt + (real - T.clock_anchor_real) * speed / 60;
}

SCSAPI_VOID on_frame_end(const scs_event_t, const void* const, const scs_context_t) {
    std::lock_guard<std::mutex> lk(g_mx);
    ++g_frames;
    if (g_app == App::offline) return;
    if (g_app == App::standalone) g_frame.game_time = standalone_now_locked();
    g_live = g_frame;
    track_frame_locked();
}

// ----------------------------------------------------- channel callbacks
SCSAPI_VOID ch_float(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t ctx) {
    if (value && value->type == SCS_VALUE_TYPE_float) *static_cast<float*>(ctx) = value->value_float.value;
}
SCSAPI_VOID ch_bool(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t ctx) {
    if (value && value->type == SCS_VALUE_TYPE_bool) *static_cast<bool*>(ctx) = value->value_bool.value != 0;
}
SCSAPI_VOID ch_time(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t) {
    if (value && value->type == SCS_VALUE_TYPE_u32) g_frame.game_time = value->value_u32.value;
}
SCSAPI_VOID ch_rest(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t) {
    if (value && value->type == SCS_VALUE_TYPE_s32) {
        g_frame.rest_stop = value->value_s32.value;
        g_frame.have_rest = true;
    }
}
SCSAPI_VOID ch_trailer_conn(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t) {
    if (value && value->type == SCS_VALUE_TYPE_bool) {
        g_frame.trailer_connected = value->value_bool.value != 0;
        g_frame.have_trailer_conn = true;
    }
}

// ------------------------------------------------------------ persistence
void save_now() {
    if (g_app == App::offline) return;  // the game owns the live sheet
    std::lock_guard<std::mutex> io(g_io_mx);
    std::string state, form;
    bool have = false;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        if (g_shift) {
            state = shift_to_state_file(*g_shift);
            form = g_shift->form;
            have = true;
        }
        g_dirty = false;
    }
    std::error_code ec;
    if (have) {
        plat::write_file_atomic(g_dir / "current_shift.txt", state);
        plat::write_file_atomic(g_dir / "current_form.json", form);
    } else {
        fs::remove(g_dir / "current_shift.txt", ec);
        fs::remove(g_dir / "current_form.json", ec);
    }
}

void save_tacho() {
    if (g_app == App::offline) return;
    std::lock_guard<std::mutex> io(g_io_mx);
    std::string text;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        text = tacho_to_state_file(g_tacho);
        g_tacho_dirty = false;
    }
    plat::write_file_atomic(g_dir / "tacho.txt", text);
}

void flush_archives() {
    std::lock_guard<std::mutex> io(g_io_mx);
    std::vector<PendingArchive> todo;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        todo.swap(g_pending_archives);
    }
    for (auto& p : todo) {
        plat::write_file_atomic(g_dir / "runs" / (p.id + ".json"), p.json);
        plat::append_file(g_dir / "history.tsv", p.history_line);
        log_msg("filed sheet " + p.id);
    }
}

std::string server_url() { return "http://127.0.0.1:" + std::to_string(g_server.port()) + "/"; }

void server_tick() {
    bool do_open = false, do_save = false, do_tacho = false;
    std::string mode;
    int64_t alert_id = 0;
    bool alert_on = false;
    auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lk(g_mx);
        if (g_open_pending && now >= g_open_at) {
            g_open_pending = false;
            do_open = true;
            mode = g_settings.open_mode;
        }
        if (g_dirty && now - g_last_save > std::chrono::milliseconds(1500)) do_save = true;
        if (g_tacho_dirty && now - g_last_tacho_save > std::chrono::seconds(5)) do_tacho = true;
        alert_on = g_tacho.alert_active && g_settings.alert_sound;
        alert_id = g_tacho.alert_id;
        if (g_shift && g_settings.alert_sound) {
            for (auto& j : g_shift->jobs) {
                if (j.exc_happened && !j.exc_informed && (j.exc_active || (!j.exc_infringed && j.status == "active"))) {
                    alert_on = true;
                    alert_id = alert_id * 1000 + j.exc_id;
                }
                if (j.rec_happened && !j.rec_informed && j.status == "active") {
                    alert_on = true;
                    alert_id = alert_id * 1000 + j.rec_id;
                }
            }
        }
    }
    flush_archives();
    if (do_save) {
        g_last_save = now;
        save_now();
    }
    if (do_tacho) {
        g_last_tacho_save = now;
        save_tacho();
    }
    if (alert_on) {  // chime every 10 s until dismissed, for up to 2 minutes
        long long t = now_ms();
        if (alert_id != g_chime_id) {
            g_chime_id = alert_id;
            g_chime_count = 0;
            g_chime_next = t;
        }
        if (t >= g_chime_next && g_chime_count < 12) {
            plat::play_chime();
            g_chime_count++;
            g_chime_next = t + 10000;
        }
    }
    if (do_open) {
        if (now_ms() - g_last_visible_poll.load() < 4000) log_msg("sheet already on screen - not opening another window");
        else plat::open_url(server_url(), mode);
    }
    if (g_app == App::offline && now_ms() >= g_next_probe) {  // has the game started its own sheet yet?
        g_next_probe = now_ms() + 2500;
        int base;
        {
            std::lock_guard<std::mutex> lk(g_mx);
            base = (int)g_settings.port;
        }
        for (int p = base; p < base + 10; ++p) {
            if (p == g_server.port()) continue;
            std::string body = HttpServer::get_local(p, "/api/ping", 300);
            if (body.find("\"app\":\"game\"") != std::string::npos) {
                std::lock_guard<std::mutex> lk(g_mx);
                if (g_handoff.empty()) log_msg("the game's run sheet is up on port " + std::to_string(p) + " - handing over");
                g_handoff = "http://127.0.0.1:" + std::to_string(p) + "/";
                ++g_seq;
                break;
            }
        }
    }
}

// (Re)register the global hotkeys from the settings. Call WITHOUT g_mx held.
void on_hotkey(int id);
void apply_hotkeys() {
    std::lock_guard<std::mutex> hk(g_hk_mx);
    std::vector<plat::Hotkey> keys;
    bool enabled;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        const Settings& st = g_settings;
        const std::string* combos[] = {&st.hk_drive, &st.hk_work, &st.hk_poa, &st.hk_rest, &st.hk_dismiss, &st.hk_inform, &st.hk_card};
        for (int i = 0; i < 7; ++i) {
            plat::Hotkey k;
            k.id = i + 1;
            k.combo = *combos[i];
            keys.push_back(k);
        }
        enabled = st.hotkeys && g_app != App::offline;
    }
    bool on = false;
    plat::stop_hotkeys();
    if (enabled) on = plat::start_hotkeys(keys, on_hotkey);
    else
        for (auto& k : keys) k.error = "hotkeys switched off";
    std::lock_guard<std::mutex> lk(g_mx);
    g_hotkeys = keys;
    g_hotkeys_on = on;
    ++g_seq;
    if (enabled && !on && plat::hotkeys_supported()) log_msg("tachograph hotkeys unavailable (in use by another program?)", SCS_LOG_TYPE_warning);
}

std::string hotkeys_json_locked() {
    static const char* names[] = {"drive", "work", "poa", "rest", "dismiss", "inform", "card"};
    std::string o = "{\"on\":" + std::string(g_hotkeys_on ? "true" : "false") + ",\"supported\":" + (plat::hotkeys_supported() ? "true" : "false") + ",\"keys\":[";
    for (size_t i = 0; i < g_hotkeys.size(); ++i) {
        const plat::Hotkey& k = g_hotkeys[i];
        if (i) o += ",";
        o += "{\"action\":" + json_str(k.id >= 1 && k.id <= 7 ? names[k.id - 1] : "?") + ",\"combo\":" + json_str(k.combo) +
             ",\"ok\":" + (k.ok ? "true" : "false") + ",\"error\":" + json_str(k.error) + "}";
    }
    return o + "]}";
}

// ---------------------------------------------------------------- web API
std::string live_json_locked() {
    const Live& L = g_live;
    std::string o = "{";
    o += "\"name\":" + json_str(g_game_name) + ",\"id\":" + json_str(g_game_id) + ",\"currency\":" + json_str(currency());
    o += ",\"paused\":" + std::string(L.paused ? "true" : "false");
    o += ",\"time\":" + std::to_string(L.game_time);
    o += ",\"odometer\":" + json_num(L.odo);
    o += ",\"speed_kph\":" + json_num(L.speed * 3.6);
    o += ",\"fuel\":" + json_num(L.fuel) + ",\"fuel_capacity\":" + json_num(g_truck.fuel_capacity);
    o += ",\"adblue\":" + json_num(L.adblue) + ",\"adblue_capacity\":" + json_num(g_truck.adblue_capacity);
    o += ",\"parking_brake\":" + std::string(L.parking ? "true" : "false");
    o += ",\"rest_stop\":" + (L.have_rest ? std::to_string(L.rest_stop) : std::string("null"));
    o += ",\"trailer_connected\":" + std::string(L.trailer_connected ? "true" : "false");
    o += ",\"cargo_damage\":" + json_num(L.cargo_damage);
    o += ",\"wear\":{\"engine\":" + json_num(L.wear_engine) + ",\"transmission\":" + json_num(L.wear_trans) + ",\"cabin\":" +
         json_num(L.wear_cabin) + ",\"chassis\":" + json_num(L.wear_chassis) + ",\"wheels\":" + json_num(L.wear_wheels) + "}";
    o += ",\"trailer_wear\":{\"chassis\":" + json_num(L.tr_wear_chassis) + ",\"wheels\":" + json_num(L.tr_wear_wheels) +
         ",\"body\":" + json_num(L.tr_wear_body) + "}";
    o += ",\"truck\":{\"brand\":" + json_str(g_truck.brand) + ",\"name\":" + json_str(g_truck.name) + ",\"plate\":" +
         json_str(g_truck.plate) + ",\"plate_country\":" + json_str(g_truck.plate_country) + "}";
    o += ",\"trailer\":{\"id\":" + json_str(g_trailer.id) + ",\"brand\":" + json_str(g_trailer.brand) + ",\"name\":" +
         json_str(g_trailer.name) + ",\"body\":" + json_str(g_trailer.body) + ",\"plate\":" + json_str(g_trailer.plate) + "}";
    o += ",\"job_present\":" + std::string(g_job.present ? "true" : "false");
    o += "}";
    return o;
}

std::string tacho_full_json_locked() {
    std::string o = tacho_to_json(g_tacho, g_live.game_time >= 0 ? g_live.game_time - 36 * 60 : 0);
    o.pop_back();  // closing brace
    o += ",\"moving\":" + std::string(std::fabs(g_live.speed) * 3.6f > 1.5f ? "true" : "false");
    o += ",\"now\":" + std::to_string(g_live.game_time) + "}";
    return o;
}

std::string tacho_compact_json_locked() {
    const Tacho& T = g_tacho;
    int64_t in_mode = (T.mode_since_gt >= 0 && g_live.game_time >= 0) ? g_live.game_time - T.mode_since_gt : 0;
    return "{\"ok\":true,\"mode\":" + json_str(T.manual) + ",\"recorded\":" + json_str(T.recorded) +
           ",\"moving\":" + std::string(std::fabs(g_live.speed) * 3.6f > 1.5f ? "true" : "false") +
           ",\"in_mode_min\":" + std::to_string(in_mode) + ",\"drive_since_break_min\":" + std::to_string(T.cont_drive_min) +
           ",\"break_due_in_min\":" + std::to_string(std::max<int64_t>(0, kDriveLimit - T.cont_drive_min)) +
           ",\"daily_drive_min\":" + std::to_string(T.daily_drive_min) + ",\"week_drive_min\":" + std::to_string(T.week_drive_min) +
           ",\"working_since_break_min\":" + std::to_string(T.work_since_break_min) +
           ",\"rest_stint_min\":" + std::to_string(T.rest_stint_min) + ",\"split_partial\":" + (T.split_partial ? "true" : "false") +
           ",\"alert\":{\"active\":" + (T.alert_active ? "true" : "false") + ",\"level\":" + json_str(T.alert_level) +
           ",\"text\":" + json_str(T.alert_text) + ",\"id\":" + std::to_string(T.alert_id) + "}}";
}

std::string tacho_text_locked() {
    const Tacho& T = g_tacho;
    auto hm = [](int64_t m) {
        char b[32];
        std::snprintf(b, sizeof b, "%lld:%02lld", (long long)(m / 60), (long long)(m % 60));
        return std::string(b);
    };
    std::string mode = T.recorded == "drive" ? "DRIVE" : T.recorded == "work" ? "WORK" : T.recorded == "poa" ? "POA" : "REST";
    std::string o = mode + "\nDRV " + hm(T.cont_drive_min) + "/4:30\nBRK IN " + hm(std::max<int64_t>(0, kDriveLimit - T.cont_drive_min));
    if (T.alert_active) o += "\n!ALERT";
    if (g_shift) {
        for (auto it = g_shift->jobs.rbegin(); it != g_shift->jobs.rend(); ++it) {
            if (it->status != "active") continue;
            if (it->exc_happened && !it->exc_informed) {
                o += "\n!TEMP OUT";
                break;
            }
            if (it->rec_happened && !it->rec_informed) {
                o += "\n!SAFE TEMP CALL";
                break;
            }
        }
    }
    return o;
}

bool valid_id(const std::string& id) {
    if (id.empty() || id.size() > 40) return false;
    for (char c : id)
        if (!(isalnum((unsigned char)c) || c == '-' || c == '_')) return false;
    return true;
}

HttpResponse json_error(int status, const std::string& msg) {
    HttpResponse r;
    r.status = status;
    r.body = "{\"ok\":false,\"error\":" + json_str(msg) + "}";
    return r;
}

std::string q(const HttpRequest& req, const char* k) {
    auto it = req.query.find(k);
    return it == req.query.end() ? std::string() : it->second;
}

void apply_sigs_locked(const std::string& sig) {
    Shift& s = *g_shift;
    auto before = parse_sigs(s.sigs), after = parse_sigs(sig);
    auto describe = [&](const std::string& t, bool on) {
        std::string verb = on ? " signed" : " signature withdrawn";
        if (t == "truck") return "Shift start check (truck " + s.truck_plate + ")" + verb;
        if (t == "end") return "End-of-shift check" + verb;
        std::string plate = t.size() > 2 ? t.substr(2) : "";
        if (plate == "*") plate = "(no plate)";
        else if (!plate.empty() && plate[0] == '#') plate = "for Run " + std::to_string(std::atoi(plate.c_str() + 1) + 1);
        if (t.rfind("t:", 0) == 0) return "Trailer " + plate + " pre-use check" + verb;
        if (t.rfind("d:", 0) == 0) return "Trailer " + plate + " drop check" + verb;
        return t + verb;
    };
    // "t:#2" / "d:#2" mirror a plate token for the same trailer - only log them when no plate was given
    auto log_changes = [&](const std::set<std::string>& from, const std::set<std::string>& to, bool on) {
        std::set<std::string> added;
        for (auto& t : to)
            if (!from.count(t)) added.insert(t);
        for (auto& t : added) {
            if (t.size() > 3 && t[2] == '#') {
                bool plate_too = false;
                for (auto& o : added) plate_too = plate_too || (o.compare(0, 2, t, 0, 2) == 0 && o.size() > 2 && o[2] != '#');
                if (plate_too) continue;
            }
            add_event("check", describe(t, on));
        }
    };
    log_changes(before, after, true);
    log_changes(after, before, false);
    std::string joined;
    for (auto& t : after) joined += (joined.empty() ? "" : ",") + t;
    s.sigs = joined;
    bool truck = after.count("truck") > 0, end = after.count("end") > 0;
    if (truck && !s.truck_signed) s.truck_signed_gt = g_live.game_time;
    if (end && !s.end_signed) s.end_signed_gt = g_live.game_time;
    s.truck_signed = truck;
    s.end_signed = end;
}

HttpResponse handle(const HttpRequest& req) {
    HttpResponse res;
    const std::string& p = req.path;

    if (req.method == "GET" && (p == "/" || p == "/index.html")) {
        res.content_type = "text/html; charset=utf-8";
        res.body.assign(kUiHtml, kUiHtmlLen);
        return res;
    }
    if (req.method == "GET" && p == "/api/ping") {
        res.body = std::string("{\"ok\":true,\"version\":\"" RUNSHEET_VERSION "\",\"app\":\"") + app_name() + "\"}";
        return res;
    }
    // The offline viewer never touches the live sheet or the tachograph - the game owns them.
    if (g_app == App::offline) {
        static const char* allowed[] = {"/api/state", "/api/history", "/api/run", "/api/run/save", "/api/settings", "/api/launch-game", "/api/quit"};
        bool ok = false;
        for (const char* a : allowed) ok = ok || p == a;
        if (p.rfind("/api/", 0) == 0 && !ok) return json_error(409, "The game isn't running - start it to change the live sheet");
    }
    if (p == "/api/launch-game" && req.method == "POST") {
        plat::open_uri(g_game_id == SCS_GAME_ID_ATS ? "steam://rungameid/270880" : "steam://rungameid/227300");
        res.body = "{\"ok\":true}";
        return res;
    }
    if (p == "/api/quit" && req.method == "POST") {
        if (g_app == App::game) return json_error(400, "the game plugin stops with the game");
        g_quit = true;
        res.body = "{\"ok\":true}";
        return res;
    }
    if (req.method == "GET" && p == "/api/state") {
        if (q(req, "vis") == "1") g_last_visible_poll = now_ms();
        std::lock_guard<std::mutex> lk(g_mx);
        res.body = "{\"ok\":true,\"version\":\"" RUNSHEET_VERSION "\",\"seq\":" + std::to_string(g_seq) +
                   ",\"port\":" + std::to_string(g_server.port()) + ",\"lan_ip\":" + json_str(g_lan_ip) +
                   ",\"app\":\"" + app_name() + "\",\"handoff\":" + json_str(g_handoff) + ",\"os\":\"" +
#ifdef _WIN32
                   "windows"
#elif defined(__APPLE__)
                   "mac"
#else
                   "linux"
#endif
                   + "\",\"hotkeys\":" + hotkeys_json_locked() +
                   ",\"traffic\":{\"setting\":" + json_str(g_settings.traffic_offences) + ",\"detected\":" + json_str(g_traffic_detected) +
                   ",\"effective\":" + json_str(traffic_effective()) + ",\"profile\":" + json_str(g_traffic_profile) + "}" + ",\"data_dir\":" + json_str(plat::to_utf8(g_dir)) +
                   ",\"game\":" + live_json_locked() + ",\"settings\":" + settings_to_json(g_settings) +
                   ",\"tacho\":" + tacho_full_json_locked() + ",\"shift\":" + (g_shift ? shift_to_json(*g_shift) : std::string("null")) + "}";
        return res;
    }
    // --- driver card, hours reset (plain GET works too, for a Stream Deck) ---
    if (p == "/api/tacho/card") {
        std::lock_guard<std::mutex> lk(g_mx);
        std::string act = q(req, "act");
        if (act != "insert" && act != "withdraw" && act != "toggle") return json_error(400, "act must be insert, withdraw or toggle");
        std::string err = card_locked(act, q(req, "country"), q(req, "src").empty() ? "web" : q(req, "src").substr(0, 20));
        if (!err.empty()) return json_error(409, err);
        res.body = "{\"ok\":true,\"card_in\":" + std::string(g_tacho.card_in ? "true" : "false") + "}";
        return res;
    }
    if (p == "/api/tacho/reset" && req.method == "POST") {
        std::lock_guard<std::mutex> lk(g_mx);
        reset_hours_locked(q(req, "week") == "1", q(req, "src").empty() ? "page" : q(req, "src").substr(0, 20));
        res.body = tacho_compact_json_locked();
        return res;
    }
    // --- standalone app: runs, fines and raw data are entered by hand ---
    if (g_app == App::standalone && req.method == "POST" && p.rfind("/api/run/", 0) == 0 && p != "/api/run/save") {
        std::lock_guard<std::mutex> lk(g_mx);
        if (p == "/api/run/add") {
            if (!g_shift) create_shift_locked("manual");
            JobCfg c;
            c.present = true;
            c.key = "manual-" + g_shift->id + "-" + std::to_string(++g_manual_seq);
            c.cargo = q(req, "cargo");
            c.cargo_mass = std::atof(q(req, "mass").c_str());
            c.cargo_unit_count = std::atoll(q(req, "units").c_str());
            c.src_company = q(req, "from");
            c.dst_company = q(req, "to");
            c.planned_km = std::atoll(q(req, "km").c_str());
            c.income = std::atoll(q(req, "income").c_str());
            c.delivery_time = q(req, "deadline").empty() ? -1 : std::atoll(q(req, "deadline").c_str());
            c.cargo_loaded = true;
            c.job_market = "manual";
            std::string temp = q(req, "temp");
            g_trailer = TrailerCfg();
            g_trailer.plate = q(req, "trailer");
            g_trailer.name = q(req, "trailer_name");
            g_trailer.body = (temp == "chilled" || temp == "frozen") ? "refrigerated" : q(req, "body");
            add_job_locked(c, "manual");
            Job& j = g_shift->jobs.back();
            j.temp_type = (temp == "chilled" || temp == "frozen") ? temp : "none";
            if (j.temp_type == "frozen") { j.temp_min = -25; j.temp_max = -14; }
            if (j.temp_type == "chilled") { j.temp_min = 1; j.temp_max = 7; }
            j.temp_c = j.temp_type == "none" ? -999 : rnd(j.temp_min + 0.5, j.temp_max - 0.5);
            j.loaded_gt = g_live.game_time;
            bump();
            res.body = "{\"ok\":true,\"run\":" + std::to_string(g_shift->jobs.size()) + "}";
            return res;
        }
        if (!g_shift) return json_error(409, "no open shift");
        long long n = std::atoll(q(req, "n").c_str());
        if (n < 1 || n > (long long)g_shift->jobs.size()) return json_error(400, "no such run");
        Job& r = g_shift->jobs[(size_t)n - 1];
        if (p == "/api/run/depart") {
            if (r.status != "active" || r.departed_gt >= 0) return json_error(409, "this run has already left");
            job_departed_locked(r, (size_t)n);
        } else if (p == "/api/run/deliver") {
            if (r.status != "active") return json_error(409, "this run is not in progress");
            if (r.departed_gt < 0) job_departed_locked(r, (size_t)n);
            if (!q(req, "damage").empty()) r.delivered_cargo_damage = std::atof(q(req, "damage").c_str()) / 100.0;
            if (!q(req, "revenue").empty()) r.revenue = std::atoll(q(req, "revenue").c_str());
            else if (!r.revenue) r.revenue = r.income;
            job_delivered_locked(r, (size_t)n);
        } else if (p == "/api/run/cancel") {
            if (r.status != "active") return json_error(409, "this run is not in progress");
            r.status = "cancelled";
            r.cancelled_gt = g_live.game_time;
            add_event("job", "Run " + std::to_string(n) + " cancelled");
        } else {
            return json_error(404, "not found");
        }
        bump();
        res.body = "{\"ok\":true}";
        return res;
    }
    if (g_app == App::standalone && req.method == "POST" && p == "/api/fine") {
        std::lock_guard<std::mutex> lk(g_mx);
        if (!g_shift) return json_error(409, "no open shift");
        int64_t amt = std::atoll(q(req, "amount").c_str());
        std::string off = q(req, "offence").substr(0, 120);
        g_shift->fines_count++;
        g_shift->fines_total += amt;
        add_event("fine", "Fined for " + (off.empty() ? std::string("offence") : off) + " (" + money(amt) + ")");
        res.body = "{\"ok\":true}";
        return res;
    }
    if (g_app == App::standalone && req.method == "POST" && p == "/api/data/set") {
        // path: shift.<field> | jobs.<i>.<field> | tacho.<field> | events.<i>.<gt|type|text>
        std::lock_guard<std::mutex> lk(g_mx);
        std::string path = q(req, "path"), value = q(req, "value");
        bool ok = false;
        size_t d1 = path.find('.');
        std::string head = path.substr(0, d1), rest = d1 == std::string::npos ? "" : path.substr(d1 + 1);
        if (head == "tacho") ok = set_tacho_field(g_tacho, rest, value), tacho_dirty();
        else if (!g_shift) return json_error(409, "no open shift");
        else if (head == "shift") ok = set_shift_field(*g_shift, rest, value);
        else if (head == "jobs" || head == "events") {
            size_t d2 = rest.find('.');
            long long i = std::atoll(rest.substr(0, d2).c_str());
            std::string field = d2 == std::string::npos ? "" : rest.substr(d2 + 1);
            if (head == "jobs" && i >= 0 && i < (long long)g_shift->jobs.size()) ok = set_job_field(g_shift->jobs[(size_t)i], field, value);
            if (head == "events" && i >= 0 && i < (long long)g_shift->events.size()) {
                RunEvent& e = g_shift->events[(size_t)i];
                ok = true;
                if (field == "gt") e.gt = std::atoll(value.c_str());
                else if (field == "type") e.type = value.substr(0, 20);
                else if (field == "text") e.text = value.substr(0, 400);
                else ok = false;
            }
        }
        if (!ok) return json_error(400, "unknown field " + path);
        bump();
        res.body = "{\"ok\":true}";
        return res;
    }
    if (g_app == App::standalone && req.method == "POST" && p == "/api/data/event") {
        std::lock_guard<std::mutex> lk(g_mx);
        if (!g_shift) return json_error(409, "no open shift");
        if (q(req, "act") == "add") add_event(q(req, "type").empty() ? "job" : q(req, "type").substr(0, 20), q(req, "text").substr(0, 400));
        else {
            long long i = std::atoll(q(req, "i").c_str());
            if (i < 0 || i >= (long long)g_shift->events.size()) return json_error(400, "no such event");
            g_shift->events.erase(g_shift->events.begin() + i);
            bump();
        }
        res.body = "{\"ok\":true}";
        return res;
    }
    // --- tachograph (Stream Deck friendly: plain GET works) ---
    if (p == "/api/tacho") {
        std::lock_guard<std::mutex> lk(g_mx);
        res.body = tacho_compact_json_locked();
        return res;
    }
    if (p == "/api/tacho/text") {
        std::lock_guard<std::mutex> lk(g_mx);
        res.content_type = "text/plain; charset=utf-8";
        res.body = tacho_text_locked();
        return res;
    }
    if (p.rfind("/api/tacho/mode/", 0) == 0) {
        std::string m = p.substr(16);
        std::lock_guard<std::mutex> lk(g_mx);
        if (!set_mode_locked(m, q(req, "src").empty() ? "web" : q(req, "src").substr(0, 20))) return json_error(400, "mode must be drive, work, poa or rest");
        res.body = tacho_compact_json_locked();
        return res;
    }
    if (p == "/api/alert/dismiss") {
        std::lock_guard<std::mutex> lk(g_mx);
        dismiss_alert_locked(q(req, "src").empty() ? "web" : q(req, "src").substr(0, 20));
        res.body = tacho_compact_json_locked();
        return res;
    }
    if (p == "/api/reefer/inform") {
        std::lock_guard<std::mutex> lk(g_mx);
        std::string src = q(req, "src").empty() ? "web" : q(req, "src").substr(0, 20);
        std::string kind = q(req, "kind");
        std::string done_kind;
        bool ok = inform_customer_locked(src, kind, &done_kind);
        res.body = std::string("{\"ok\":") + (ok ? "true" : "false") +
                   (ok ? ",\"kind\":" + json_str(done_kind) : std::string()) + "}";
        return res;
    }
    if (req.method == "POST" && p == "/api/run/save") {
        // Save an edited filed sheet. Body: the whole shift JSON. Query: history columns.
        std::string id = q(req, "id");
        if (!valid_id(id)) return json_error(400, "bad id");
        std::string body = req.body;
        size_t a = body.find_first_not_of(" \r\n\t"), b = body.find_last_not_of(" \r\n\t");
        if (a == std::string::npos || body[a] != '{' || body[b] != '}') return json_error(400, "sheet must be a JSON object");
        fs::path file = g_dir / "runs" / (id + ".json"), orig = g_dir / "runs" / (id + ".orig.json");
        std::lock_guard<std::mutex> io(g_io_mx);
        std::error_code ec;
        if (!fs::exists(file, ec)) return json_error(404, "not found");
        if (!fs::exists(orig, ec)) fs::copy_file(file, orig, ec);  // keep the as-filed original once
        if (!plat::write_file_atomic(file, body.substr(a, b - a + 1))) return json_error(500, "could not write the sheet");
        auto clean = [](std::string v) {
            for (auto& c : v)
                if (c == '\t' || c == '\n' || c == '\r') c = ' ';
            return v;
        };
        std::string hist;
        plat::read_file(g_dir / "history.tsv", hist);
        std::istringstream in(hist);
        std::string line, out;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind(id + "\t", 0) == 0) {
                size_t t1 = line.find('\t'), t2 = line.find('\t', t1 + 1);
                std::string filed_real = t2 == std::string::npos ? "" : line.substr(t1 + 1, t2 - t1 - 1);
                line = id + "\t" + clean(filed_real) + "\t" + clean(q(req, "status")) + "\t" + (q(req, "filed") == "0" ? "0" : "1") + "\t" +
                       clean(q(req, "from")) + "\t" + clean(q(req, "to")) + "\t" + clean(q(req, "cargo")) + "\t" + clean(q(req, "plate")) + "\t" +
                       clean(q(req, "km"));
            }
            if (!line.empty()) out += line + "\n";
        }
        plat::write_file_atomic(g_dir / "history.tsv", out);
        res.body = "{\"ok\":true,\"id\":" + json_str(id) + "}";
        return res;
    }
    if (req.method == "POST" && p == "/api/form") {
        std::string body = req.body;
        size_t a = body.find_first_not_of(" \r\n\t"), b = body.find_last_not_of(" \r\n\t");
        if (a == std::string::npos || body[a] != '{' || body[b] != '}') return json_error(400, "form must be a JSON object");
        std::lock_guard<std::mutex> lk(g_mx);
        if (!g_shift) return json_error(409, "no open shift");
        Shift& s = *g_shift;
        if (q(req, "id") != s.id) return json_error(409, "this sheet is no longer the current one");
        s.form = body.substr(a, b - a + 1);
        s.form_rev++;
        if (req.query.count("sig")) apply_sigs_locked(q(req, "sig"));
        bump();
        res.body = "{\"ok\":true,\"form_rev\":" + std::to_string(s.form_rev) + "}";
        return res;
    }
    if (req.method == "POST" && p == "/api/finish") {
        std::string id;
        {
            std::lock_guard<std::mutex> lk(g_mx);
            if (!g_shift) return json_error(409, "no open shift");
            if (q(req, "id") != g_shift->id) return json_error(409, "this sheet is no longer the current one");
            id = g_shift->id;
            add_event("check", "Shift finished and sheet filed by driver");
            archive_shift_locked(true, "");
        }
        flush_archives();
        save_now();
        res.body = "{\"ok\":true,\"id\":" + json_str(id) + "}";
        return res;
    }
    if (req.method == "POST" && p == "/api/newshift") {
        {
            std::lock_guard<std::mutex> lk(g_mx);
            if (g_app == App::standalone) {
                g_truck = TruckCfg();
                g_truck.plate = q(req, "plate").substr(0, 20);
                g_truck.brand = q(req, "brand").substr(0, 40);
                g_truck.name = q(req, "model").substr(0, 40);
            }
            create_shift_locked("manual", q(req, "owned") != "0");
            if (g_app == App::standalone && !q(req, "odo").empty()) g_shift->start_odo = std::atof(q(req, "odo").c_str());
            if (g_job.present) add_job_locked(g_job, "manual");
        }
        flush_archives();
        save_now();
        res.body = "{\"ok\":true}";
        return res;
    }
    if (req.method == "GET" && p == "/api/history") {
        std::string text;
        plat::read_file(g_dir / "history.tsv", text);
        std::vector<std::string> rows;
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::vector<std::string> f;
            size_t pos = 0;
            while (true) {
                size_t t = line.find('\t', pos);
                f.push_back(line.substr(pos, t == std::string::npos ? std::string::npos : t - pos));
                if (t == std::string::npos) break;
                pos = t + 1;
            }
            if (f.size() < 9 || !valid_id(f[0])) continue;
            rows.push_back("{\"id\":" + json_str(f[0]) + ",\"filed_real\":" + json_str(f[1]) + ",\"status\":" + json_str(f[2]) +
                           ",\"filed\":" + (f[3] == "1" ? "true" : "false") + ",\"from\":" + json_str(f[4]) + ",\"to\":" + json_str(f[5]) +
                           ",\"cargo\":" + json_str(f[6]) + ",\"plate\":" + json_str(f[7]) + ",\"km\":" + json_str(f[8]) + "}");
        }
        std::string o = "{\"ok\":true,\"items\":[";
        for (size_t i = 0; i < rows.size(); ++i) {
            if (i) o += ",";
            o += rows[rows.size() - 1 - i];
        }
        res.body = o + "]}";
        return res;
    }
    if (req.method == "GET" && p == "/api/run") {
        std::string id = q(req, "id");
        if (!valid_id(id)) return json_error(400, "bad id");
        std::string text;
        if (!plat::read_file(g_dir / "runs" / (id + ".json"), text)) return json_error(404, "not found");
        res.body = text;
        return res;
    }
    if (p == "/api/settings") {
        if (req.method == "POST") {
            std::string ini;
            {
                std::lock_guard<std::mutex> lk(g_mx);
                settings_from_ini(g_settings, req.body);
                ini = settings_to_ini(g_settings);
                detect_traffic_offences();
                ++g_seq;
            }
            {
                std::lock_guard<std::mutex> io(g_io_mx);
                plat::write_file_atomic(g_dir / "settings.ini", ini);
            }
            apply_hotkeys();
        }
        std::lock_guard<std::mutex> lk(g_mx);
        res.body = "{\"ok\":true,\"settings\":" + settings_to_json(g_settings) + ",\"hotkeys\":" + hotkeys_json_locked() + "}";
        return res;
    }
    return json_error(404, "not found");
}

void on_hotkey(int id) {
    std::lock_guard<std::mutex> lk(g_mx);
    static const char* modes[] = {"", "drive", "work", "poa", "rest"};
    if (id >= 1 && id <= 4) set_mode_locked(modes[id], "hotkey");
    else if (id == 5) dismiss_alert_locked("hotkey");
    else if (id == 6) inform_customer_locked("hotkey");
    else if (id == 7) card_locked("toggle", "", "hotkey");
}

void register_channels(const scs_telemetry_init_params_v101_t* p) {
    auto reg = [&](const char* name, scs_value_type_t type, scs_telemetry_channel_callback_t cb, void* ctx) -> bool {
        return p->register_for_channel(name, SCS_U32_NIL, type, SCS_TELEMETRY_CHANNEL_FLAG_none, cb, ctx) == SCS_RESULT_ok;
    };
    auto reg_tr = [&](const char* suffix, scs_value_type_t type, scs_telemetry_channel_callback_t cb, void* ctx) {
        std::string a = std::string("trailer.0.") + suffix, b = std::string("trailer.") + suffix;
        if (!reg(a.c_str(), type, cb, ctx) && !reg(b.c_str(), type, cb, ctx)) log_msg("channel unavailable: " + b, SCS_LOG_TYPE_warning);
    };
    reg(SCS_TELEMETRY_CHANNEL_game_time, SCS_VALUE_TYPE_u32, ch_time, nullptr);
    reg(SCS_TELEMETRY_CHANNEL_next_rest_stop, SCS_VALUE_TYPE_s32, ch_rest, nullptr);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_odometer, SCS_VALUE_TYPE_float, ch_float, &g_frame.odo);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_speed, SCS_VALUE_TYPE_float, ch_float, &g_frame.speed);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_fuel, SCS_VALUE_TYPE_float, ch_float, &g_frame.fuel);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_adblue, SCS_VALUE_TYPE_float, ch_float, &g_frame.adblue);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_parking_brake, SCS_VALUE_TYPE_bool, ch_bool, &g_frame.parking);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_engine, SCS_VALUE_TYPE_float, ch_float, &g_frame.wear_engine);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_transmission, SCS_VALUE_TYPE_float, ch_float, &g_frame.wear_trans);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_cabin, SCS_VALUE_TYPE_float, ch_float, &g_frame.wear_cabin);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_chassis, SCS_VALUE_TYPE_float, ch_float, &g_frame.wear_chassis);
    reg(SCS_TELEMETRY_TRUCK_CHANNEL_wear_wheels, SCS_VALUE_TYPE_float, ch_float, &g_frame.wear_wheels);
    reg_tr("connected", SCS_VALUE_TYPE_bool, ch_trailer_conn, nullptr);
    reg_tr("wear.chassis", SCS_VALUE_TYPE_float, ch_float, &g_frame.tr_wear_chassis);
    reg_tr("wear.wheels", SCS_VALUE_TYPE_float, ch_float, &g_frame.tr_wear_wheels);
    reg_tr("wear.body", SCS_VALUE_TYPE_float, ch_float, &g_frame.tr_wear_body);
    if (!reg(SCS_TELEMETRY_JOB_CHANNEL_cargo_damage, SCS_VALUE_TYPE_float, ch_float, &g_frame.cargo_damage))
        reg_tr("cargo.damage", SCS_VALUE_TYPE_float, ch_float, &g_frame.cargo_damage);
}

}  // namespace

// ================================================================ exports
#ifdef _WIN32
#define RS_EXPORT  // exported through ets2_tacho_and_more.def
#else
#define RS_EXPORT __attribute__((visibility("default")))
#endif
RS_EXPORT SCSAPI_RESULT scs_telemetry_init(const scs_u32_t version, const scs_telemetry_init_params_t* const params) {
    if (version != SCS_TELEMETRY_VERSION_1_01) return SCS_RESULT_unsupported;
    const scs_telemetry_init_params_v101_t* p = static_cast<const scs_telemetry_init_params_v101_t*>(params);
    g_log = p->common.log;
    g_game_thread = std::this_thread::get_id();
    g_game_name = p->common.game_name ? p->common.game_name : "";
    g_game_id = p->common.game_id ? p->common.game_id : "";
    if (g_game_id == "runsheet") {
        g_app = App::standalone;
    } else if (g_game_id == "eut2_offline" || g_game_id == "ats_offline") {
        g_app = App::offline;
        g_game_id = g_game_id.substr(0, g_game_id.find('_'));
    }
    if (g_app != App::standalone && g_game_id != SCS_GAME_ID_EUT2 && g_game_id != SCS_GAME_ID_ATS) {
        log_msg("unsupported game " + g_game_id, SCS_LOG_TYPE_warning);
        return SCS_RESULT_unsupported;
    }

    if (g_app == App::standalone) {
        g_dir = plat::app_data_dir("ETS2 Tacho and More", "Run Sheet");
    } else {
        g_dir = plat::data_dir(g_game_id == SCS_GAME_ID_ATS ? "American Truck Simulator" : "Euro Truck Simulator 2");
        const char* gd = std::getenv("RUNSHEET_GAME_DIR");  // test override
        g_game_dir = (gd && *gd) ? fs::path(gd) : g_dir.parent_path();
    }
    detect_traffic_offences();
    {
        std::string text;
        bool have = plat::read_file(g_dir / "settings.ini", text);
        if (!have && g_app == App::standalone) g_settings.port = 31400;  // leave 31377 free for the ETS2 plugin
        if (have) settings_from_ini(g_settings, text);
        if (g_app != App::offline || !have) plat::write_file_atomic(g_dir / "settings.ini", settings_to_ini(g_settings));
    }
    {
        std::error_code ec;  // v1.0 kept one sheet per job in current_run.txt - keep it aside
        if (fs::exists(g_dir / "current_run.txt", ec)) fs::rename(g_dir / "current_run.txt", g_dir / "current_run_v1.0.txt", ec);
        std::string text, form;
        if (plat::read_file(g_dir / "current_shift.txt", text)) {
            std::unique_ptr<Shift> s(new Shift());
            if (shift_from_state_file(*s, text)) {
                plat::read_file(g_dir / "current_form.json", form);
                s->form = form;
                g_shift = std::move(s);
                log_msg("resumed shift " + g_shift->id);
            }
        }
        if (plat::read_file(g_dir / "tacho.txt", text)) tacho_from_state_file(g_tacho, text);
        // Game: resync to the loaded save's clock without counting the gap.
        // Standalone: the PC clock carries on, so time away (up to 3 days) counts as rest.
        if (g_app != App::standalone) g_tacho.last_gt = -1;
    }

    if (p->register_for_event(SCS_TELEMETRY_EVENT_configuration, on_configuration, nullptr) != SCS_RESULT_ok ||
        p->register_for_event(SCS_TELEMETRY_EVENT_frame_end, on_frame_end, nullptr) != SCS_RESULT_ok) {
        log_msg("could not register core events", SCS_LOG_TYPE_error);
        return SCS_RESULT_generic_error;
    }
    p->register_for_event(SCS_TELEMETRY_EVENT_paused, on_paused, nullptr);
    p->register_for_event(SCS_TELEMETRY_EVENT_started, on_paused, nullptr);
    if (p->register_for_event(SCS_TELEMETRY_EVENT_gameplay, on_gameplay, nullptr) != SCS_RESULT_ok)
        log_msg("gameplay events unavailable (game too old?) - delivery detection disabled", SCS_LOG_TYPE_warning);
    register_channels(p);

    g_last_save = g_last_tacho_save = std::chrono::steady_clock::now();
    int port = (int)g_settings.port + (g_app == App::offline ? 13 : 0);  // offline viewer keeps clear of the game's ports
    if (g_server.start(port, g_settings.allow_lan && g_app != App::offline, handle, server_tick)) {
        g_lan_ip = HttpServer::lan_ip();
        log_msg("ETS2 Tacho and More ready at " + server_url() + " - data in " + plat::to_utf8(g_dir));
    } else {
        log_msg("could not open a local port for the run sheet page", SCS_LOG_TYPE_error);
    }
    apply_hotkeys();
    if (g_settings.open_on_start && g_app != App::offline && g_server.port()) {
        std::lock_guard<std::mutex> lk(g_mx);
        if (g_settings.open_mode != "none") {
            g_open_pending = true;
            g_open_at = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        }
    }
    return SCS_RESULT_ok;
}

RS_EXPORT SCSAPI_VOID scs_telemetry_shutdown(void) {
    plat::stop_hotkeys();
    g_hotkeys_on = false;
    g_server.stop();
    flush_archives();
    save_now();
    save_tacho();
    g_log = nullptr;
}

// ================================================================ app hooks
namespace runsheet {
std::string server_url() { return g_server.port() ? ::server_url() : std::string(); }
std::string handoff_url() {
    std::lock_guard<std::mutex> lk(g_mx);
    return g_handoff;
}
bool quit_requested() { return g_quit.load(); }
}  // namespace runsheet
