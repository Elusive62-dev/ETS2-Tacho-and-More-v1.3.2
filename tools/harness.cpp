// Fake ETS2 for testing the plugin on Linux. Loads the plugin .so, implements
// the telemetry registration API, and drives it from commands on stdin.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "scssdk_telemetry.h"
#include "common/scssdk_telemetry_common_configs.h"

struct Chan {
    std::string name;
    scs_value_type_t type;
    scs_telemetry_channel_callback_t cb;
    scs_context_t ctx;
};
static std::vector<Chan> g_chans;
static std::map<scs_event_t, std::pair<scs_telemetry_event_callback_t, scs_context_t>> g_events;

// world
static unsigned g_time = 3 * 1440 + 13 * 60 + 45;  // Thu 13:45
static float g_odo = 7693.0f, g_speed = 0, g_fuel = 500, g_adblue = 60, g_damage = 0;
static bool g_trailer = true;
static int g_rest_stop = 600;
static float g_twear = 0.02f, g_trwear = 0.0f;

SCSAPI_VOID h_log(const scs_log_type_t, const scs_string_t msg) { std::fprintf(stderr, "GAME LOG: %s\n", msg); }
SCSAPI_RESULT h_reg_event(const scs_event_t e, const scs_telemetry_event_callback_t cb, const scs_context_t ctx) {
    g_events[e] = {cb, ctx};
    return SCS_RESULT_ok;
}
SCSAPI_RESULT h_unreg_event(const scs_event_t e) {
    g_events.erase(e);
    return SCS_RESULT_ok;
}
SCSAPI_RESULT h_reg_chan(const scs_string_t name, const scs_u32_t, const scs_value_type_t type, const scs_u32_t,
                         const scs_telemetry_channel_callback_t cb, const scs_context_t ctx) {
    std::string n = name;
    if (n.rfind("trailer.", 0) == 0 && n.rfind("trailer.0.", 0) != 0) return SCS_RESULT_not_found;  // emulate new SDK
    g_chans.push_back({n, type, cb, ctx});
    return SCS_RESULT_ok;
}
SCSAPI_RESULT h_unreg_chan(const scs_string_t, const scs_u32_t, const scs_value_type_t) { return SCS_RESULT_ok; }

static void fire(scs_event_t e, const void* info) {
    auto it = g_events.find(e);
    if (it != g_events.end()) it->second.first(e, info, it->second.second);
}

static void frame() {
    for (auto& c : g_chans) {
        scs_value_t v{};
        v.type = c.type;
        const std::string& n = c.name;
        if (n == "game.time") v.value_u32.value = g_time;
        else if (n == "rest.stop") v.value_s32.value = g_rest_stop;
        else if (n == "truck.odometer") v.value_float.value = g_odo;
        else if (n == "truck.speed") v.value_float.value = g_speed;
        else if (n == "truck.fuel.amount") v.value_float.value = g_fuel;
        else if (n == "truck.adblue") v.value_float.value = g_adblue;
        else if (n == "truck.brake.parking") v.value_bool.value = g_speed == 0;
        else if (n == "trailer.0.connected") v.value_bool.value = g_trailer;
        else if (n == "job.cargo.damage") v.value_float.value = g_damage;
        else if (n == "truck.wear.wheels") v.value_float.value = 0.07f;
        else if (n == "truck.wear.chassis") v.value_float.value = g_twear;
        else if (n == "trailer.0.wear.body") v.value_float.value = g_trwear;
        else if (n == "trailer.0.wear.wheels") v.value_float.value = 0.11f;
        else continue;
        c.cb(c.name.c_str(), SCS_U32_NIL, &v, c.ctx);
    }
    fire(SCS_TELEMETRY_EVENT_frame_end, nullptr);
}

struct Attr {
    std::string name;
    scs_value_t v;
    std::string s;
};

static void send_config(const char* id, std::vector<Attr> attrs) {
    std::vector<scs_named_value_t> arr;
    for (auto& a : attrs) {
        scs_named_value_t nv{};
        nv.name = a.name.c_str();
        nv.index = SCS_U32_NIL;
        nv.value = a.v;
        if (a.v.type == SCS_VALUE_TYPE_string) nv.value.value_string.value = a.s.c_str();
        arr.push_back(nv);
    }
    scs_named_value_t end{};
    arr.push_back(end);
    scs_telemetry_configuration_t cfg{id, arr.data()};
    fire(SCS_TELEMETRY_EVENT_configuration, &cfg);
}

static void send_gameplay(const char* id, std::vector<Attr> attrs) {
    std::vector<scs_named_value_t> arr;
    for (auto& a : attrs) {
        scs_named_value_t nv{};
        nv.name = a.name.c_str();
        nv.index = SCS_U32_NIL;
        nv.value = a.v;
        if (a.v.type == SCS_VALUE_TYPE_string) nv.value.value_string.value = a.s.c_str();
        arr.push_back(nv);
    }
    scs_named_value_t end{};
    arr.push_back(end);
    scs_telemetry_gameplay_event_t ev{id, arr.data()};
    fire(SCS_TELEMETRY_EVENT_gameplay, &ev);
}

static Attr S(const char* n, const std::string& s) {
    Attr a;
    a.name = n;
    a.v.type = SCS_VALUE_TYPE_string;
    a.s = s;
    return a;
}
static Attr F(const char* n, float f) {
    Attr a;
    a.name = n;
    a.v.type = SCS_VALUE_TYPE_float;
    a.v.value_float.value = f;
    return a;
}
static Attr U(const char* n, unsigned u) {
    Attr a;
    a.name = n;
    a.v.type = SCS_VALUE_TYPE_u32;
    a.v.value_u32.value = u;
    return a;
}
static Attr I64(const char* n, long long v) {
    Attr a;
    a.name = n;
    a.v.type = SCS_VALUE_TYPE_s64;
    a.v.value_s64.value = v;
    return a;
}
static Attr U64(const char* n, unsigned long long v) {
    Attr a;
    a.name = n;
    a.v.type = SCS_VALUE_TYPE_u64;
    a.v.value_u64.value = v;
    return a;
}
static Attr B(const char* n, bool b) {
    Attr a;
    a.name = n;
    a.v.type = SCS_VALUE_TYPE_bool;
    a.v.value_bool.value = b;
    return a;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: harness plugin.dll|.so\n");
        return 1;
    }
#ifdef _WIN32
    HMODULE h = LoadLibraryA(argv[1]);
    if (!h) {
        std::fprintf(stderr, "LoadLibrary failed (%lu)\n", (unsigned long)GetLastError());
        return 1;
    }
    auto init = (scs_result_t(*)(scs_u32_t, const scs_telemetry_init_params_t*))GetProcAddress(h, "scs_telemetry_init");
    auto shutdown = (void (*)())GetProcAddress(h, "scs_telemetry_shutdown");
#else
    void* h = dlopen(argv[1], RTLD_NOW);
    if (!h) {
        std::fprintf(stderr, "dlopen: %s\n", dlerror());
        return 1;
    }
    auto init = (scs_result_t(*)(scs_u32_t, const scs_telemetry_init_params_t*))dlsym(h, "scs_telemetry_init");
    auto shutdown = (void (*)())dlsym(h, "scs_telemetry_shutdown");
#endif
    if (!init || !shutdown) {
        std::fprintf(stderr, "missing exports\n");
        return 1;
    }
    scs_telemetry_init_params_v101_t p{};
    p.common.game_name = "Euro Truck Simulator 2";
    p.common.game_id = "eut2";
    p.common.game_version = SCS_MAKE_VERSION(1, 18);
    p.common.log = h_log;
    p.register_for_event = h_reg_event;
    p.unregister_from_event = h_unreg_event;
    p.register_for_channel = h_reg_chan;
    p.unregister_from_channel = h_unreg_chan;
    scs_result_t r = init(SCS_TELEMETRY_VERSION_1_01, &p);
    std::printf("init=%d channels=%zu events=%zu\n", r, g_chans.size(), g_events.size());
    std::fflush(stdout);

    send_config("truck", {S("brand", "Scania"), S("name", "S 500"), S("license.plate", "WX76 XXK"),
                          S("license.plate.country", "United Kingdom"), F("fuel.capacity", 800), F("adblue.capacity", 80)});
    send_config("trailer.0", {S("id", "scs.box.reefer"), S("brand", "Krone"), S("name", "Cool Liner"), S("body.type", "refrigerated"),
                              S("license.plate", "C7953"), S("license.plate.country", "United Kingdom")});
    send_config("job", {});
    for (int i = 0; i < 5; ++i) frame();

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        static unsigned job_deadline = 0;
        if (cmd == "newjob") { job_deadline = 0; cmd = "job"; }
        if (cmd == "job") {
            if (!job_deadline) job_deadline = g_time + 16 * 60;
            send_config("job", {S("cargo.id", "chilled_food"), S("cargo", "Chilled Food"), F("cargo.mass", 18400), F("cargo.unit.mass", 400),
                                U("cargo.unit.count", 46), S("source.city", "Birmingham"), S("source.city.id", "birmingham"),
                                S("source.company", "Tesco DC"), S("source.company.id", "tesco"), S("destination.city", "Leeds"),
                                S("destination.city.id", "leeds"), S("destination.company", "Asda"), S("destination.company.id", "asda"),
                                U64("income", 7420), U("delivery.time", job_deadline), U("planned_distance.km", 190),
                                B("cargo.loaded", true), S("job.market", "freight_market"), B("is.special.job", false)});
            for (int i = 0; i < 5; ++i) frame();
        } else if (cmd == "nojob") {
            send_config("job", {});
            frame();
        } else if (cmd == "frames") {
            int n = 1;
            in >> n;
            for (int i = 0; i < n; ++i) frame();
        } else if (cmd == "drive") {  // drive KM MINUTES
            float km = 10;
            int mins = 10;
            in >> km >> mins;
            g_speed = 22.2f;
            for (int m = 0; m < mins; ++m) {
                g_time += 1;
                g_odo += km / mins;
                g_fuel -= 0.35f * km / mins;
                g_adblue -= 0.02f * km / mins;
                frame();
            }
            g_speed = 0;
            frame();
        } else if (cmd == "stop") {
            int mins = 10;
            in >> mins;
            g_speed = 0;
            for (int m = 0; m < mins; ++m) {
                g_time += 1;
                frame();
            }
        } else if (cmd == "refuel") {
            float l = 100;
            in >> l;
            g_speed = 0;
            for (int i = 0; i < 100; ++i) {
                g_fuel += l / 100;
                frame();
            }
            for (int i = 0; i < 100; ++i) frame();
        } else if (cmd == "couple") {
            g_trailer = true;
            frame();
        } else if (cmd == "uncouple") {
            g_trailer = false;
            frame();
        } else if (cmd == "damage") {
            in >> g_damage;
            frame();
        } else if (cmd == "fine") {
            send_gameplay("player.fined", {S("fine.offence", "speeding_camera"), I64("fine.amount", 250)});
            frame();
        } else if (cmd == "ferry") {
            send_gameplay("player.use.ferry", {S("source.name", "Calais"), S("target.name", "Dover"), I64("pay.amount", 300),
                                               S("source.id", "calais"), S("target.id", "dover")});
            g_time += 90;
            frame();
        } else if (cmd == "deliver") {
            send_gameplay("job.delivered", {I64("revenue", 7420), {"earned.xp", [] { scs_value_t v{}; v.type = SCS_VALUE_TYPE_s32; v.value_s32.value = 412; return v; }(), ""},
                                            F("cargo.damage", g_damage), F("distance.km", 191.3f), U("delivery.time", 410),
                                            B("auto.park.used", false), B("auto.load.used", false)});
            frame();
            send_config("job", {});
            frame();
        } else if (cmd == "cancel") {
            send_gameplay("job.cancelled", {I64("cancel.penalty", 1200)});
            frame();
            send_config("job", {});
            frame();
        } else if (cmd == "loadsave") {  // jump in time/odo then same job config -> "loaded"
            g_time += 600;
            g_odo += 300;
            send_config("job", {S("cargo.id", "steel"), S("cargo", "Steel Coils"), F("cargo.mass", 22000), S("source.city", "Sheffield"),
                                S("source.city.id", "sheffield"), S("destination.city", "Felixstowe"), S("destination.city.id", "felixstowe"),
                                U("delivery.time", 9999), B("cargo.loaded", true)});
            for (int i = 0; i < 5; ++i) frame();
        } else if (cmd == "sleep") {  // time skip in one frame, fatigue timer refilled
            int mins = 600;
            in >> mins;
            g_speed = 0;
            g_time += mins;
            g_rest_stop = 900;
            frame();
            frame();
        } else if (cmd == "newtrailer") {  // drop the current trailer and couple another
            std::string plate = "X9TR";
            in >> plate;
            g_trailer = false;
            frame();
            send_config("trailer.0", {S("id", "scs.box.curtain"), S("brand", "Schmitz"), S("name", "Curtainsider"), S("body.type", "curtainside"),
                                      S("license.plate", plate), S("license.plate.country", "United Kingdom")});
            frame();
            g_trailer = true;
            frame();
        } else if (cmd == "job2" || cmd == "job3") {
            bool two = cmd == "job2";
            send_config("job", {S("cargo.id", two ? "paper" : "tyres"), S("cargo", two ? "Paper Rolls" : "Tyres"), F("cargo.mass", two ? 14000 : 8000),
                                U("cargo.unit.count", two ? 20 : 120), S("source.city", two ? "Leeds" : "Manchester"),
                                S("source.city.id", two ? "leeds" : "manchester"), S("source.company", two ? "Paper Mill" : "TyreCo"),
                                S("source.company.id", two ? "pm" : "tc"), S("destination.city", two ? "Manchester" : "Liverpool"),
                                S("destination.city.id", two ? "manchester" : "liverpool"), S("destination.company", two ? "PrintWorks" : "Garage"),
                                S("destination.company.id", two ? "pw" : "gr"), U64("income", two ? 3100 : 1800), U("delivery.time", g_time + 400),
                                U("planned_distance.km", two ? 70 : 55), B("cargo.loaded", true), S("job.market", "cargo_market")});
            for (int i = 0; i < 5; ++i) frame();
        } else if (cmd == "wear") {  // wear TRUCK_CHASSIS TRAILER_BODY (0..1)
            in >> g_twear >> g_trwear;
            frame();
        } else if (cmd == "frozenjob") {  // couple a reefer and take a frozen load with a tight deadline
            g_trailer = false;
            frame();
            send_config("trailer.0", {S("id", "scs.box.reefer2"), S("brand", "Schmitz"), S("name", "Cool S.KO"), S("body.type", "refrigerated"),
                                      S("license.plate", "FRZ88"), S("license.plate.country", "United Kingdom")});
            frame();
            g_trailer = true;
            frame();
            send_config("job", {S("cargo.id", "frozen_veget"), S("cargo", "Frozen Vegetables"), F("cargo.mass", 16000), U("cargo.unit.count", 30),
                                S("source.city", "Hull"), S("source.city.id", "hull"), S("source.company", "ColdStore"), S("source.company.id", "cs"),
                                S("destination.city", "York"), S("destination.city.id", "york"), S("destination.company", "Supermarket"),
                                S("destination.company.id", "sm"), U64("income", 2500), U("delivery.time", g_time + 60), U("planned_distance.km", 200),
                                B("cargo.loaded", true), S("job.market", "freight_market")});
            for (int i = 0; i < 5; ++i) frame();
        } else if (cmd == "quickjob") {  // company truck handed over: new truck config + odometer jump, clock continuous
            g_odo = 120345.0f;
            send_config("truck", {S("brand", "Volvo"), S("name", "FH16"), S("license.plate", "QJ24 FHV"),
                                  S("license.plate.country", "United Kingdom"), F("fuel.capacity", 700), F("adblue.capacity", 75)});
            send_config("job", {S("cargo.id", "furniture"), S("cargo", "Furniture"), F("cargo.mass", 9000), S("source.city", "Coventry"),
                                S("source.city.id", "coventry"), S("source.company", "IKEA"), S("destination.city", "Bristol"),
                                S("destination.city.id", "bristol"), U("delivery.time", g_time + 500), B("cargo.loaded", true),
                                S("job.market", "quick_job")});
            for (int i = 0; i < 5; ++i) frame();
        } else if (cmd == "quit") {
            break;
        } else if (cmd.empty()) {
            continue;
        } else {
            std::printf("ERR unknown %s\n", cmd.c_str());
        }
        std::printf("OK %s t=%u odo=%.1f fuel=%.1f\n", cmd.c_str(), g_time, g_odo, g_fuel);
        std::fflush(stdout);
    }
    shutdown();
    std::printf("BYE\n");
    return 0;
}
