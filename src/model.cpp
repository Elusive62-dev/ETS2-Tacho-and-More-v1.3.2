#include "model.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

std::string json_str(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 2);
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    std::snprintf(b, sizeof b, "\\u%04x", c);
                    o += b;
                } else {
                    o += (char)c;
                }
        }
    }
    o += '"';
    return o;
}

std::string json_num(double v) {
    if (!std::isfinite(v)) return "null";
    char b[64];
    std::snprintf(b, sizeof b, "%.3f", v);
    std::string s = b;
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return s;
}

// --- typed value <-> text --------------------------------------------------
static std::string to_json(const std::string& v) { return json_str(v); }
static std::string to_json(double v) { return json_num(v); }
static std::string to_json(int64_t v) { return std::to_string(v); }
static std::string to_json(bool v) { return v ? "true" : "false"; }

static std::string to_text(const std::string& v) { return v; }
static std::string to_text(double v) { return json_num(v) == "null" ? "0" : json_num(v); }
static std::string to_text(int64_t v) { return std::to_string(v); }
static std::string to_text(bool v) { return v ? "1" : "0"; }

static void from_text(std::string& out, const std::string& t) { out = t; }
static void from_text(double& out, const std::string& t) { out = std::strtod(t.c_str(), nullptr); }
static void from_text(int64_t& out, const std::string& t) { out = std::strtoll(t.c_str(), nullptr, 10); }
static void from_text(bool& out, const std::string& t) { out = (t == "1" || t == "true" || t == "yes" || t == "on"); }

static std::string esc_line(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else o += c;
    }
    return o;
}
static std::string unesc_line(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            if (n == 'n') o += '\n';
            else if (n == 'r') o += '\r';
            else if (n == 't') o += '\t';
            else o += n;
        } else {
            o += s[i];
        }
    }
    return o;
}

typedef std::map<std::string, std::string> KV;

// Splits a key=value file into sections. Section 0 is the top level; each
// "[name]" line starts a new section. Repeated keys listed in `multi` are
// collected in order instead of overwriting.
struct Section {
    std::string name;
    KV kv;
    std::map<std::string, std::vector<std::string>> multi;
};
static std::vector<Section> parse_sections(const std::string& text) {
    std::vector<Section> out(1);
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line[0] == '[') {
            Section s;
            size_t e = line.find(']');
            s.name = line.substr(1, e == std::string::npos ? std::string::npos : e - 1);
            out.push_back(s);
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
        while (!k.empty() && (k.front() == ' ' || k.front() == '\t')) k.erase(k.begin());
        if (k == "ev" || k == "seg") out.back().multi[k].push_back(v);
        else out.back().kv[k] = v;
    }
    return out;
}

static std::vector<std::string> split_tabs(const std::string& line, char sep = '\t') {
    std::vector<std::string> parts;
    size_t pos = 0;
    while (true) {
        size_t t = line.find(sep, pos);
        parts.push_back(line.substr(pos, t == std::string::npos ? std::string::npos : t - pos));
        if (t == std::string::npos) break;
        pos = t + 1;
    }
    return parts;
}

#define X_JSON(T, n, d)   \
    if (!first) o += ","; \
    first = false;        \
    o += "\"" #n "\":" + to_json(x.n);
#define X_LINE(T, n, d) o += #n "=" + esc_line(to_text(x.n)) + "\n";
#define X_LOAD(T, n, d)                                             \
    {                                                               \
        auto it = kv.find(#n);                                      \
        if (it != kv.end()) from_text(x.n, unesc_line(it->second)); \
    }

// --- settings ----------------------------------------------------------------
std::string settings_to_json(const Settings& x) {
    std::string o = "{";
    bool first = true;
    SETTINGS_FIELDS(X_JSON)
    return o + "}";
}

std::string settings_to_ini(const Settings& x) {
    std::string o =
        "; ETS2 Tacho and More settings. Edit here or on the Settings tab of the sheet.\n"
        "; open_mode: app (Edge app window), browser (default browser), none (open it yourself)\n"
        "; after_drive_mode: tacho mode when you stop driving - work, poa, rest or keep\n"
        "; truck_owned: auto (owned unless it's a Quick Job), yes, no\n"
        "; traffic_offences: auto (read from your ETS2 profile), on, off\n"
        "; hk_*: global hotkeys, e.g. Ctrl+Shift+F9, Alt+F13, F14 (empty = none). Windows only.\n"
        "; clock_speed: standalone app only - tachograph minutes per real minute (1 = real time)\n";
    SETTINGS_FIELDS(X_LINE)
    return o;
}

void settings_from_ini(Settings& x, const std::string& text) {
    auto secs = parse_sections(text);
    KV kv;
    for (auto& s : secs)
        for (auto& p : s.kv) kv[p.first] = p.second;
    SETTINGS_FIELDS(X_LOAD)
    if (x.port < 1024 || x.port > 65000) x.port = 31377;
    if (x.open_delay < 0) x.open_delay = 0;
    if (x.open_delay > 60) x.open_delay = 60;
    if (x.alert_lead < 0) x.alert_lead = 0;
    if (x.alert_lead > 120) x.alert_lead = 120;
    if (x.truck_owned != "auto" && x.truck_owned != "yes" && x.truck_owned != "no") x.truck_owned = "auto";
    if (x.traffic_offences != "auto" && x.traffic_offences != "on" && x.traffic_offences != "off") x.traffic_offences = "auto";
    if (x.reefer_chance < 0) x.reefer_chance = 0;
    if (x.reefer_chance > 100) x.reefer_chance = 100;
    if (x.reefer_inform_min < 5) x.reefer_inform_min = 5;
    if (x.reefer_inform_min > 600) x.reefer_inform_min = 600;
    if (x.units != "km" && x.units != "mi") x.units = "km";
    if (x.open_mode != "app" && x.open_mode != "browser" && x.open_mode != "none") x.open_mode = "app";
    if (x.after_drive_mode != "work" && x.after_drive_mode != "poa" && x.after_drive_mode != "rest" && x.after_drive_mode != "keep")
        x.after_drive_mode = "work";
    if (x.clock_speed < 1) x.clock_speed = 1;
    if (x.clock_speed > 60) x.clock_speed = 60;
    if (x.currency.size() > 8) x.currency.resize(8);
    for (std::string* hk : {&x.hk_drive, &x.hk_work, &x.hk_poa, &x.hk_rest, &x.hk_dismiss, &x.hk_inform, &x.hk_card})
        if (hk->size() > 40) hk->resize(40);
    if (x.driver_name.size() > 80) x.driver_name.resize(80);
    if (x.company_name.size() > 80) x.company_name.resize(80);
}

// --- shift / job ---------------------------------------------------------------
std::string job_to_json(const Job& x) {
    std::string o = "{";
    bool first = true;
    JOB_FIELDS(X_JSON)
    return o + "}";
}

std::string shift_to_json(const Shift& x, const std::string& extra) {
    std::string o = "{";
    bool first = true;
    SHIFT_FIELDS(X_JSON)
    o += ",\"jobs\":[";
    for (size_t i = 0; i < x.jobs.size(); ++i) {
        if (i) o += ",";
        o += job_to_json(x.jobs[i]);
    }
    o += "],\"events\":[";
    for (size_t i = 0; i < x.events.size(); ++i) {
        const RunEvent& e = x.events[i];
        if (i) o += ",";
        o += "{\"gt\":" + std::to_string(e.gt) + ",\"real\":" + json_str(e.real) + ",\"type\":" + json_str(e.type) +
             ",\"text\":" + json_str(e.text) + "}";
    }
    o += "],\"form\":" + json_str(x.form) + extra + "}";
    return o;
}

std::string shift_to_state_file(const Shift& x) {
    std::string o = "# ETS2 Tacho and More - current shift (do not edit while the game is running)\nformat=2\n";
    SHIFT_FIELDS(X_LINE)
    for (const RunEvent& e : x.events)
        o += "ev=" + std::to_string(e.gt) + "\t" + esc_line(e.real) + "\t" + esc_line(e.type) + "\t" + esc_line(e.text) + "\n";
    for (const Job& j : x.jobs) {
        o += "[job]\n";
        std::string jo;
        {
            const Job& xx = j;
            std::string& oo = jo;
            // reuse X_LINE with renamed locals
#define X_JLINE(T, n, d) oo += #n "=" + esc_line(to_text(xx.n)) + "\n";
            JOB_FIELDS(X_JLINE)
#undef X_JLINE
        }
        o += jo;
    }
    return o;
}

bool shift_from_state_file(Shift& x, const std::string& text) {
    auto secs = parse_sections(text);
    {
        KV& kv = secs[0].kv;
        if (kv.find("format") == kv.end() || kv.find("id") == kv.end()) return false;
        SHIFT_FIELDS(X_LOAD)
        x.events.clear();
        for (const std::string& line : secs[0].multi["ev"]) {
            auto parts = split_tabs(line);
            if (parts.size() < 4) continue;
            RunEvent e;
            e.gt = std::strtoll(parts[0].c_str(), nullptr, 10);
            e.real = unesc_line(parts[1]);
            e.type = unesc_line(parts[2]);
            e.text = unesc_line(parts[3]);
            x.events.push_back(e);
        }
    }
    x.jobs.clear();
    for (size_t i = 1; i < secs.size(); ++i) {
        if (secs[i].name != "job") continue;
        KV& kv = secs[i].kv;
        Job j;
        {
            Job& xx = j;
#define X_JLOAD(T, n, d)                                             \
    {                                                                \
        auto it = kv.find(#n);                                       \
        if (it != kv.end()) from_text(xx.n, unesc_line(it->second)); \
    }
            JOB_FIELDS(X_JLOAD)
#undef X_JLOAD
        }
        x.jobs.push_back(j);
    }
    return !x.id.empty();
}

// --- tacho ---------------------------------------------------------------------
std::string segments_json(const std::vector<Segment>& segs, int64_t from_gt, int64_t to_gt) {
    std::string o = "[";
    bool first = true;
    for (const Segment& s : segs) {
        if (s.end < from_gt || (to_gt >= 0 && s.start > to_gt)) continue;
        if (!first) o += ",";
        first = false;
        o += "[" + std::to_string(s.start) + "," + std::to_string(s.end) + "," + json_str(s.mode) + "]";
    }
    return o + "]";
}

std::string tacho_to_json(const Tacho& x, int64_t segs_since_gt) {
    std::string o = "{";
    bool first = true;
    TACHO_FIELDS(X_JSON)
    o += ",\"segs\":" + segments_json(x.segs, segs_since_gt, -1);
    return o + "}";
}

std::string tacho_to_state_file(const Tacho& x) {
    std::string o = "# ETS2 Tacho and More - tachograph state\n";
    TACHO_FIELDS(X_LINE)
    for (const Segment& s : x.segs) o += "seg=" + std::to_string(s.start) + "," + std::to_string(s.end) + "," + s.mode + "\n";
    return o;
}

void tacho_from_state_file(Tacho& x, const std::string& text) {
    auto secs = parse_sections(text);
    KV& kv = secs[0].kv;
    TACHO_FIELDS(X_LOAD)
    x.segs.clear();
    for (const std::string& line : secs[0].multi["seg"]) {
        auto p = split_tabs(line, ',');
        if (p.size() < 3) continue;
        Segment s;
        s.start = std::strtoll(p[0].c_str(), nullptr, 10);
        s.end = std::strtoll(p[1].c_str(), nullptr, 10);
        s.mode = p[2];
        if (s.mode == "drive" || s.mode == "work" || s.mode == "poa" || s.mode == "rest") x.segs.push_back(s);
    }
}

// --- set one field by name -------------------------------------------------------
#define X_SET(T, n, d)                \
    if (name == #n) {                 \
        from_text(xx.n, value);       \
        return true;                  \
    }
bool set_shift_field(Shift& xx, const std::string& name, const std::string& value) {
    if (name == "id" || name == "form" || name == "form_rev") return false;  // identity / page-owned
    SHIFT_FIELDS(X_SET)
    return false;
}
bool set_job_field(Job& xx, const std::string& name, const std::string& value) {
    JOB_FIELDS(X_SET)
    return false;
}
bool set_tacho_field(Tacho& xx, const std::string& name, const std::string& value) {
    TACHO_FIELDS(X_SET)
    return false;
}
#undef X_SET
