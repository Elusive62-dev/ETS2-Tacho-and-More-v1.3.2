// Data model for the run sheet plugin: settings, the shift (with its jobs),
// the global tachograph, events. Fields are declared once with X-macros so
// JSON output and the on-disk key=value state files can never drift apart.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

typedef std::string S_t;
typedef double D_t;
typedef int64_t I_t;
typedef bool B_t;

// ---------------------------------------------------------------- settings
#define SETTINGS_FIELDS(X)                        \
    X(S, driver_name, "")                         \
    X(S, driver_number, "")                       \
    X(S, company_name, "")                        \
    X(S, defects_reported_to, "Transport Office") \
    X(I, port, 31377)                             \
    X(B, allow_lan, false)                        \
    X(S, open_mode, "app")                        \
    X(B, auto_open, true)                         \
    X(B, auto_open_delivery, true)                \
    X(I, open_delay, 2)                           \
    X(S, units, "km")                             \
    X(B, show_company_checks, true)               \
    X(S, after_drive_mode, "work")                \
    X(I, alert_lead, 30)                          \
    X(B, alert_sound, true)                       \
    X(B, hotkeys, true)                           \
    X(S, truck_owned, "auto")                     \
    X(S, traffic_offences, "auto")                \
    X(B, reefer_events, true)                     \
    X(I, reefer_chance, 30)                       \
    X(I, reefer_inform_min, 60)                   \
    X(B, open_on_start, true)                     \
    X(B, card_required, true)                     \
    X(S, hk_drive, "Ctrl+Shift+F9")               \
    X(S, hk_work, "Ctrl+Shift+F10")               \
    X(S, hk_poa, "Ctrl+Shift+F11")                \
    X(S, hk_rest, "Ctrl+Shift+F12")               \
    X(S, hk_dismiss, "Ctrl+Shift+F8")             \
    X(S, hk_inform, "Ctrl+Shift+F7")              \
    X(S, hk_card, "Ctrl+Shift+F6")                \
    X(I, clock_speed, 1)                          \
    X(S, currency, "")

struct Settings {
#define X_DECL(T, n, d) T##_t n = d;
    SETTINGS_FIELDS(X_DECL)
#undef X_DECL
};

// ------------------------------------------------------------------- shift
// *_gt = absolute in-game minutes (-1 = not happened yet). Odometer in km.
#define SHIFT_FIELDS(X)                  \
    X(S, id, "")                         \
    X(S, status, "open")                 \
    X(S, origin, "accepted")             \
    X(S, created_real, "")               \
    X(S, truck_brand, "")                \
    X(S, truck_name, "")                 \
    X(S, truck_plate, "")                \
    X(S, truck_plate_country, "")        \
    X(D, fuel_capacity, 0)               \
    X(D, adblue_capacity, 0)             \
    X(I, start_gt, -1)                   \
    X(D, start_odo, -1)                  \
    X(D, start_fuel, -1)                 \
    X(D, start_adblue, -1)               \
    X(I, end_gt, -1)                     \
    X(D, end_odo, -1)                    \
    X(D, end_fuel, -1)                   \
    X(D, end_adblue, -1)                 \
    X(D, fuel_added, 0)                  \
    X(D, adblue_added, 0)                \
    X(S, sigs, "")                       \
    X(B, truck_signed, false)            \
    X(I, truck_signed_gt, -1)            \
    X(B, end_signed, false)              \
    X(I, end_signed_gt, -1)              \
    X(B, moved_before_check, false)      \
    X(I, moved_before_check_gt, -1)      \
    X(B, daily_rest_seen, false)         \
    X(I, fines_count, 0)                 \
    X(I, fines_total, 0)                 \
    X(I, tolls_total, 0)                 \
    X(I, revenue_total, 0)               \
    X(I, drive_min, 0)                   \
    X(I, work_min, 0)                    \
    X(I, poa_min, 0)                     \
    X(I, rest_min, 0)                    \
    X(I, form_rev, 0)                    \
    X(B, filed, false)                   \
    X(S, filed_real, "")                 \
    X(B, owned, true)                    \
    X(S, traffic_offences, "unknown")    \
    X(B, edited, false)                  \
    X(S, edited_real, "")

#define JOB_FIELDS(X)                     \
    X(S, status, "active")                \
    X(S, origin, "accepted")              \
    X(S, job_key, "")                     \
    X(S, cargo_id, "")                    \
    X(S, cargo, "")                       \
    X(D, cargo_mass, 0)                   \
    X(D, cargo_unit_mass, 0)              \
    X(I, cargo_unit_count, 0)             \
    X(S, src_city, "")                    \
    X(S, src_city_id, "")                 \
    X(S, src_company, "")                 \
    X(S, src_company_id, "")              \
    X(S, dst_city, "")                    \
    X(S, dst_city_id, "")                 \
    X(S, dst_company, "")                 \
    X(S, dst_company_id, "")              \
    X(I, income, 0)                       \
    X(I, delivery_deadline_gt, -1)        \
    X(I, planned_km, 0)                   \
    X(B, cargo_loaded, false)             \
    X(S, job_market, "")                  \
    X(B, special_job, false)              \
    X(S, truck_plate, "")                 \
    X(S, trailer_id, "")                  \
    X(S, trailer_brand, "")               \
    X(S, trailer_name, "")                \
    X(S, trailer_body, "")                \
    X(S, trailer_plate, "")               \
    X(I, accepted_gt, -1)                 \
    X(I, coupled_gt, -1)                  \
    X(I, loaded_gt, -1)                   \
    X(I, departed_gt, -1)                 \
    X(I, delivered_gt, -1)                \
    X(I, cancelled_gt, -1)                \
    X(D, start_odo, -1)                   \
    X(D, coupled_odo, -1)                 \
    X(D, depart_odo, -1)                  \
    X(D, end_odo, -1)                     \
    X(I, revenue, 0)                      \
    X(I, earned_xp, 0)                    \
    X(D, delivered_cargo_damage, -1)      \
    X(D, delivered_distance_km, -1)       \
    X(I, delivery_minutes, -1)            \
    X(B, auto_park_used, false)           \
    X(B, auto_load_used, false)           \
    X(I, cancel_penalty, 0)               \
    X(D, max_cargo_damage, 0)             \
    X(B, moved_before_check, false)       \
    X(B, owned, true)                     \
    X(B, late, false)                     \
    X(I, late_min, 0)                     \
    X(D, truck_wear_start, -1)            \
    X(D, truck_wear_end, -1)              \
    X(D, trailer_wear_start, -1)          \
    X(D, trailer_wear_end, -1)            \
    X(S, temp_type, "")                   \
    X(D, temp_min, 0)                     \
    X(D, temp_max, 0)                     \
    X(D, temp_c, -999)                    \
    X(D, temp_depart, -999)               \
    X(D, temp_arrive, -999)               \
    X(I, exc_plan_gt, -1)                 \
    X(B, exc_happened, false)             \
    X(B, exc_active, false)               \
    X(I, exc_start_gt, -1)                \
    X(I, exc_end_gt, -1)                  \
    X(D, exc_peak, -999)                  \
    X(I, exc_deadline_gt, -1)             \
    X(B, exc_informed, false)             \
    X(I, exc_informed_gt, -1)             \
    X(B, exc_infringed, false)            \
    X(I, exc_id, 0)                       \
    X(B, rec_happened, false)             \
    X(I, rec_gt, -1)                      \
    X(D, rec_temp, -999)                  \
    X(I, rec_deadline_gt, -1)             \
    X(B, rec_informed, false)             \
    X(I, rec_informed_gt, -1)             \
    X(B, rec_infringed, false)            \
    X(I, rec_id, 0)

// ------------------------------------------------------------- tachograph
// Global (not per shift): drivers' hours run across shifts.
// manual   = mode the driver selected; recorded = what the tacho is recording now
#define TACHO_FIELDS(X)                    \
    X(S, manual, "work")                   \
    X(S, recorded, "work")                 \
    X(I, mode_since_gt, -1)                \
    X(B, keep_after_stop, false)           \
    X(B, was_moving, false)                \
    X(I, last_gt, -1)                      \
    X(I, cont_drive_min, 0)                \
    X(B, split_partial, false)             \
    X(I, daily_drive_min, 0)               \
    X(I, week_index, -1)                   \
    X(I, week_drive_min, 0)                \
    X(I, prev_week_drive_min, 0)           \
    X(I, rest_stint_min, 0)                \
    X(I, work_since_break_min, 0)          \
    X(I, day_work_min, 0)                  \
    X(I, day_break_min, 0)                 \
    X(I, day_poa_min, 0)                   \
    X(I, day_other_min, 0)                 \
    X(I, breaks_taken, 0)                  \
    X(I, last_daily_rest_gt, -1)           \
    X(B, infr_cont, false)                 \
    X(B, warn_daily9, false)               \
    X(B, infr_daily10, false)              \
    X(B, infr_wtd6, false)                 \
    X(B, infr_week56, false)               \
    X(S, alert_level, "")                  \
    X(B, alert_active, false)              \
    X(I, alert_id, 0)                      \
    X(S, alert_text, "")                   \
    X(B, alert_soon_fired, false)          \
    X(B, alert_now_fired, false)           \
    X(I, alert_gt, -1)                     \
    X(B, card_in, false)                   \
    X(I, card_in_gt, -1)                   \
    X(I, card_out_gt, -1)                  \
    X(S, card_country, "UK")               \
    X(B, infr_nocard, false)               \
    X(I, clock_anchor_gt, -1)              \
    X(I, clock_anchor_real, -1)            \
    X(I, clock_speed_used, 1)

struct RunEvent {
    I_t gt = -1;          // in-game minutes
    std::string real;     // local wall-clock
    std::string type;     // job, check, drive, break, tacho, refuel, fine, toll, ferry, train, infringement, warning, delivery
    std::string text;
};

struct Job {
#define X_DECL(T, n, d) T##_t n = d;
    JOB_FIELDS(X_DECL)
#undef X_DECL
};

struct Shift {
#define X_DECL(T, n, d) T##_t n = d;
    SHIFT_FIELDS(X_DECL)
#undef X_DECL
    std::vector<Job> jobs;
    std::vector<RunEvent> events;
    std::string form;  // opaque JSON written by the page
};

struct Segment {
    I_t start = 0, end = 0;
    std::string mode;  // drive | work | poa | rest
};

struct Tacho {
#define X_DECL(T, n, d) T##_t n = d;
    TACHO_FIELDS(X_DECL)
#undef X_DECL
    std::vector<Segment> segs;  // activity history (last few in-game days)
};

// ---------------------------------------------------------------- helpers
std::string json_str(const std::string& s);
std::string json_num(double v);

std::string settings_to_json(const Settings& s);
std::string settings_to_ini(const Settings& s);
void settings_from_ini(Settings& s, const std::string& text);  // unknown keys ignored

std::string job_to_json(const Job& j);
// extra: additional raw JSON members appended before the closing brace (may be empty, must start with ',')
std::string shift_to_json(const Shift& s, const std::string& extra = "");
std::string shift_to_state_file(const Shift& s);
bool shift_from_state_file(Shift& s, const std::string& text);

// Set one field by name from text (used by the standalone app and the live data editor).
// Returns false for an unknown field name.
bool set_shift_field(Shift& s, const std::string& name, const std::string& value);
bool set_job_field(Job& j, const std::string& name, const std::string& value);
bool set_tacho_field(Tacho& t, const std::string& name, const std::string& value);

std::string tacho_to_json(const Tacho& t, int64_t segs_since_gt);
std::string segments_json(const std::vector<Segment>& segs, int64_t from_gt, int64_t to_gt);
std::string tacho_to_state_file(const Tacho& t);
void tacho_from_state_file(Tacho& t, const std::string& text);
