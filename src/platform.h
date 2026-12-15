// Small platform layer: paths, time, file IO, opening the browser, chime, hotkeys.
// Windows, macOS and Linux. The test harness runs the Linux build.
#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace plat {

// The game's own user folder (where its profiles live):
//   Windows  Documents\<game_folder>
//   macOS    ~/Library/Application Support/<game_folder>
//   Linux    ~/.local/share/<game_folder>
std::filesystem::path game_user_dir(const std::string& game_folder);
// Folder where sheets/settings live: <game_user_dir>/Tacho and More (moved from the old "RunSheets" once).
// Override with env var RUNSHEET_DATA_DIR (used by the tests).
std::filesystem::path data_dir(const std::string& game_folder);
// The user's Documents folder (all platforms).
std::filesystem::path documents_dir();
// Data folder for the standalone app: Documents/<name> (or RUNSHEET_DATA_DIR); old_name is moved across once.
std::filesystem::path app_data_dir(const std::string& name, const std::string& old_name = "");

std::string now_local_iso();   // "2026-12-09 21:45:10"
std::string now_stamp();       // "20261209-214510"
// Local wall-clock as minutes since Monday 1970-01-05 00:00 (same shape as the game clock).
long long local_minutes();
long long unix_seconds();

bool read_file(const std::filesystem::path& p, std::string& out);
bool write_file_atomic(const std::filesystem::path& p, const std::string& data);
bool append_file(const std::filesystem::path& p, const std::string& data);
std::string to_utf8(const std::filesystem::path& p);
std::filesystem::path from_utf8(const std::string& s);

// mode: "app" (Edge/Chrome app window, falls back to the default browser),
//       "browser" (default browser), anything else = do nothing.
// Env RUNSHEET_NO_LAUNCH=1 only logs (tests).
void open_url(const std::string& url, const std::string& mode);
// Hand a URI to the OS (e.g. steam://rungameid/227300).
void open_uri(const std::string& uri);

// Two-tone chime through the default audio device (async, non-blocking).
void play_chime();

// ---- global hotkeys (Windows only; work while a game is fullscreen) -------------
struct Hotkey {
    int id = 0;             // passed to the callback
    std::string combo;      // e.g. "Ctrl+Shift+F9", "F14", "Alt+Num5"
    bool ok = false;        // registered
    std::string error;      // why not
};
bool hotkeys_supported();
// Parses "Ctrl+Shift+F9" into Windows MOD_* flags and a virtual-key code. Empty combo -> false, error "".
bool parse_hotkey(const std::string& combo, unsigned& mods, unsigned& vk, std::string& error);
// (Re)registers the given hotkeys on a background thread; fills ok/error. Returns true if any registered.
bool start_hotkeys(std::vector<Hotkey>& keys, std::function<void(int)> cb);
void stop_hotkeys();

}  // namespace plat
