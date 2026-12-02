#!/usr/bin/env bash
# Compilación cruzada desde Linux con mingw-w64 (x86_64-w64-mingw32-g++ >= 13)
set -euo pipefail
cd "$(dirname "$0")"
CXX=${CXX:-x86_64-w64-mingw32-g++}
WINDRES=${WINDRES:-x86_64-w64-mingw32-windres}
mkdir -p build
$WINDRES -I res res/app.rc -O coff -o build/app.res.o
FLAGS="-std=c++20 -O2 -municode -mwindows -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000000 -Wall -Wno-unused -Wno-misleading-indentation -Wno-trigraphs -Wno-cast-function-type -Wno-multichar -Wno-parentheses -Wno-unknown-pragmas"
OBJS=()
for f in src/core/*.cpp src/ui/*.cpp src/build/*.cpp; do
  o=build/$(basename "${f%.cpp}").o
  $CXX $FLAGS -c "$f" -o "$o" &
  OBJS+=("$o")
done
wait
$CXX -static -static-libgcc -static-libstdc++ -municode -mwindows -o build/DriverForge.exe "${OBJS[@]}" build/app.res.o \
  -ld2d1 -ldwrite -lwindowscodecs -ldwmapi -luxtheme -lole32 -loleaut32 -luuid -lshell32 -lshlwapi -lcomdlg32 \
  -lcrypt32 -limagehlp -lwinhttp -ladvapi32 -luser32 -lgdi32 -lkernel32
x86_64-w64-mingw32-strip build/DriverForge.exe
ls -la build/DriverForge.exe
