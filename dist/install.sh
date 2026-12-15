#!/bin/sh
# ETS2 Tacho and More installer for macOS and Linux (v1.3.1)
#  1. copies the plugin into Euro Truck Simulator 2 / American Truck Simulator (Steam installs are found automatically)
#  2. asks whether to switch off the game's own Rest State + Mandatory Break (every profile's config.cfg is backed up)
# Usage: sh install.sh                 install
#        sh install.sh --restore-rest  put the game's rest settings back
cd "$(dirname "$0")" || exit 1
HERE=$(pwd)
OS=$(uname -s)
case "$OS" in
  Darwin) PLUGIN="$HERE/plugins/mac/ets2_tacho_and_more.dylib"; LAUNCHER="$HERE/launcher/macOS/ETS2 Tacho and More Launcher"; OLD=ets2_runsheet.dylib
          ROOTS="$HOME/Library/Application Support/Steam" ;;
  Linux)  PLUGIN="$HERE/plugins/linux_x64/ets2_tacho_and_more.so"; LAUNCHER="$HERE/launcher/Linux/ets2-tacho-and-more-launcher"; OLD=ets2_runsheet.so
          ROOTS="$HOME/.steam/steam:$HOME/.local/share/Steam:$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam" ;;
  *) echo "This installer is for macOS and Linux. On Windows run Install.bat."; exit 1 ;;
esac

if [ "$OS" = Darwin ]; then
  # Downloaded files are quarantined by macOS; the game won't load a quarantined plugin.
  xattr -dr com.apple.quarantine "$HERE" 2>/dev/null || true
fi
chmod +x "$LAUNCHER" "$HERE/duplicate/Linux/ets2-tacho-and-more-standalone" "$HERE/duplicate/macOS/ETS2 Tacho and More Standalone" 2>/dev/null || true

ask() {  # ask "question" -> 0 for yes
  while :; do
    printf '%s (Y/N) ' "$1"
    read -r a || return 1
    case "$a" in y|Y|yes|YES|Yes) return 0 ;; n|N|no|NO|No) return 1 ;; esac
    echo "  Please type Y or N."
  done
}

wait_game_closed() {
  while pgrep -x eurotrucks2 >/dev/null 2>&1 || pgrep -x amtrucks >/dev/null 2>&1; do
    echo
    echo "The game is running. It rewrites its settings when it closes, so changes made now would be lost."
    printf 'Close the game, then press Enter (or type S to skip): '
    read -r a || return 1
    case "$a" in s|S) return 1 ;; esac
  done
  return 0
}

echo "ETS2 Tacho and More - installer v1.3.1"
echo

if [ "${1:-}" = "--restore-rest" ]; then
  wait_game_closed || { echo "Skipped - nothing changed."; exit 0; }
  "$LAUNCHER" --ets2-rest restore
  "$LAUNCHER" --ats --ets2-rest restore >/dev/null 2>&1
  exit 0
fi

[ -f "$PLUGIN" ] || { echo "Can't find $PLUGIN - extract the whole zip first."; exit 1; }

# Steam libraries: each root plus the "path" entries of its libraryfolders.vdf
LIBS=$(
  IFS=:
  for r in $ROOTS; do
    [ -d "$r" ] || continue
    echo "$r"
    vdf="$r/steamapps/libraryfolders.vdf"
    [ -f "$vdf" ] && sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p' "$vdf"
  done | awk '!seen[$0]++'
)

TARGETS=""
GAMES=""
NL='
'
add_target() { TARGETS="$TARGETS$1$NL"; }
OLDIFS=$IFS
IFS=$NL
for lib in $LIBS; do
  for game in "Euro Truck Simulator 2" "American Truck Simulator"; do
    g="$lib/steamapps/common/$game"
    [ -d "$g" ] || continue
    if [ "$OS" = Darwin ]; then d="$g/$game.app/Contents/MacOS"; else d="$g/bin/linux_x64"; fi
    [ -d "$d" ] || continue
    add_target "$d/plugins"
    case "$GAMES" in *"$game"*) ;; *) GAMES="$GAMES$game$NL" ;; esac
  done
done
IFS=$OLDIFS

if [ -z "$TARGETS" ]; then
  echo "Could not find the game automatically."
  printf 'Paste the game install folder (the one Steam calls "Browse local files"): '
  read -r manual
  manual=$(printf '%s' "$manual" | sed "s/^[\"']//; s/[\"']\$//")
  if [ "$OS" = Darwin ]; then
    app=$(ls -d "$manual"/*.app 2>/dev/null | head -n 1)
    d="$app/Contents/MacOS"
  else
    d="$manual/bin/linux_x64"
  fi
  [ -d "$d" ] || { echo "That folder doesn't look like the game (no ${d#$manual/})."; exit 1; }
  add_target "$d/plugins"
  GAMES="Euro Truck Simulator 2$NL"
fi

GAME_CLOSED=0
wait_game_closed && GAME_CLOSED=1

IFS=$NL
for t in $TARGETS; do
  [ -n "$t" ] || continue
  if [ -f "$t/$OLD" ]; then rm -f "$t/$OLD" && echo "Removed the old plugin: $t/$OLD"; fi  # old name - two copies would both run
  if mkdir -p "$t" 2>/dev/null && cp -f "$PLUGIN" "$t/"; then
    echo "Installed: $t/$(basename "$PLUGIN")"
  else
    echo "Could not write to $t - close the game and try again."
  fi
done
IFS=$OLDIFS

echo
echo "In-game rest (Rest State and Mandatory Break)"
echo "The game has its own fatigue system (sleep/tiredness and forced breaks). It knows nothing about"
echo "the ETS2 Tacho and More tachograph, so the two will disagree about when you've rested."
if ask "Disable the in-game Rest State and Mandatory Break settings so the mod handles rest?"; then
  if [ $GAME_CLOSED = 0 ] && ! wait_game_closed; then
    echo "  Skipped - the game is still running. Run install.sh again with the game closed,"
    echo "  or switch them off yourself in Options > Gameplay."
  else
    case "$GAMES" in *"Euro Truck"*) "$LAUNCHER" --ets2-rest disable ;; esac
    case "$GAMES" in *"American Truck"*) "$LAUNCHER" --ats --ets2-rest disable ;; esac
    echo "  To undo: sh install.sh --restore-rest"
  fi
else
  echo
  echo "  OK - the game settings are left as they are."
  echo "  Note: the in-game rest feature will NOT sync with the mod's rest. The game's tiredness and break"
  echo "  timers run separately from the tachograph, so the game's break warnings won't match the mod's"
  echo "  4h30 timer. Set Rest on the tachograph yourself (Tacho tab, Stream Deck or your Break/Rest hotkey)."
  echo "  You can switch the game settings off later in Options > Gameplay, or run install.sh again."
fi

echo
echo "Start the game, click OK on the \"advanced SDK features\" notice - the run sheet opens by itself."
echo "To open your sheets without the game: $LAUNCHER"
