#!/usr/bin/env bash
# Builds everything.
#   build/linux    test builds with the system compiler: plugin .so, fake-game harness, apps (used by test/*.py)
#   build/win64    Windows:  ets2_tacho_and_more.dll, ETS2 Tacho and More Launcher.exe / Standalone.exe   (mingw-w64)
#   build/linux64  Linux:    ets2_tacho_and_more.so, ets2-tacho-and-more-launcher / -standalone            (zig, glibc 2.17+)
#   build/mac      macOS:    ets2_tacho_and_more.dylib (x86-64: the games run under Rosetta on Apple Silicon),
#                            ETS2 Tacho and More Launcher / Standalone (universal x86-64 + arm64)           (zig)
# Set SKIP_CROSS=1 to build only build/linux. ZIG defaults to the pip "ziglang" package.
set -euo pipefail
cd "$(dirname "$0")"
python3 tools/embed.py ui/index.html src/ui_html.h
CORE="src/plugin.cpp src/model.cpp src/http_server.cpp src/platform.cpp"
INC="-Isdk/include -Isrc"
rm -rf build/win64 build/linux64 build/mac
mkdir -p build/linux build/win64 build/linux64 build/mac

# --- test builds
g++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -fPIC -shared $INC $CORE -o build/linux/ets2_tacho_and_more.so -lpthread
g++ -std=c++17 -O1 -Isdk/include tools/harness.cpp -o build/linux/harness -ldl
g++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter $INC -DAPP_KIND=2 src/app_main.cpp $CORE -o build/linux/ets2-tacho-and-more-standalone -lpthread
g++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter $INC -DAPP_KIND=1 src/app_main.cpp $CORE -o build/linux/ets2-tacho-and-more-launcher -lpthread
[ "${SKIP_CROSS:-0}" = "1" ] && exit 0

# --- Windows
W="x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -Wall -Wno-unused-parameter -static -static-libgcc -static-libstdc++ $INC"
WLIBS="-lws2_32 -lshell32 -lole32 -lwinmm -luser32 -s"
$W -shared $CORE src/ets2_tacho_and_more.def -o build/win64/ets2_tacho_and_more.dll $WLIBS
$W -DAPP_KIND=1 src/app_main.cpp $CORE -o "build/win64/ETS2 Tacho and More Launcher.exe" $WLIBS
$W -DAPP_KIND=2 src/app_main.cpp $CORE -o "build/win64/ETS2 Tacho and More Standalone.exe" $WLIBS

# --- Linux (portable: old glibc, static C++ runtime)
ZIG="${ZIG:-python3 -m ziglang}"
ZL="$ZIG c++ -target x86_64-linux-gnu.2.17 -std=c++17 -O2 -s $INC"
$ZL -shared -fPIC -fvisibility=hidden -Wl,--version-script=tools/exports.map $CORE -o build/linux64/ets2_tacho_and_more.so
$ZL -DAPP_KIND=1 src/app_main.cpp $CORE -o build/linux64/ets2-tacho-and-more-launcher
$ZL -DAPP_KIND=2 src/app_main.cpp $CORE -o build/linux64/ets2-tacho-and-more-standalone

# --- macOS
ZM="$ZIG c++ -std=c++17 -O2 $INC"
$ZM -target x86_64-macos.11.0 -shared -Wl,-install_name,@rpath/ets2_tacho_and_more.dylib -fPIC -fvisibility=hidden $CORE -o build/mac/ets2_tacho_and_more.dylib
for kind in 1 2; do
  for arch in x86_64 aarch64; do
    $ZM -target $arch-macos.11.0 -DAPP_KIND=$kind src/app_main.cpp $CORE -o build/mac/app$kind-$arch
  done
done
python3 tools/lipo.py "build/mac/ETS2 Tacho and More Launcher" build/mac/app1-x86_64 build/mac/app1-aarch64
python3 tools/lipo.py "build/mac/ETS2 Tacho and More Standalone" build/mac/app2-x86_64 build/mac/app2-aarch64
rm -f build/mac/app?-*
chmod +x "build/mac/ETS2 Tacho and More Launcher" "build/mac/ETS2 Tacho and More Standalone"
ls -la build/win64 build/linux64 build/mac
