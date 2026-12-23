#!/bin/sh
# builds the ui core with a stub platform and runs checks.cpp. needs a cmake build of the demo first, for its freetype:
#   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
#   audit/repro/run.sh build
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
build=$(cd "${1:-$root/build}" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

flags="-std=c++20 -O1 -g -fsanitize=address,undefined -include $root/ui/pch.h -I$root -I$root/external/freetype_config -I$build/_deps/freetype-src/include"
sources="$root/external/imgui/imgui.cpp $root/external/imgui/imgui_draw.cpp $root/external/imgui/misc/freetype/imgui_freetype.cpp
$(find "$root/ui" -name '*.cpp' ! -name pch.cpp ! -path '*/glfw/*' ! -path '*/win32/*')
$root/audit/repro/platform_stub.cpp $root/audit/repro/checks.cpp"

cd "$out"
echo "$sources" | tr ' ' '\n' | xargs -P "$(nproc)" -I{} ${CXX:-c++} $flags -c {}
${CXX:-c++} -fsanitize=address,undefined ./*.o "$build/libcelos_freetype.a" -o checks
./checks
