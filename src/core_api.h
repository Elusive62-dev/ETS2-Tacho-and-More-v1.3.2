// Hooks for the launcher / standalone app, which host the run sheet core without the game.
#pragma once
#include <string>

namespace runsheet {
std::string server_url();   // "" until the page server is up
std::string handoff_url();  // offline viewer: the game's own run sheet was found here
bool quit_requested();      // the page asked the app to quit
}
