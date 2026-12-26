#!/usr/bin/env bash
# Downloads a portable Windows toolchain into toolchain/ (nothing is installed
# system-wide): llvm-mingw (clang), CMake, Ninja and SDL2 development files.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TC="$ROOT/toolchain"
mkdir -p "$TC/_dl" "$TC/bin"
cd "$TC/_dl"

LLVM=llvm-mingw-20261104-ucrt-x86_64
CMAKE=cmake-4.5.1-windows-x86_64
SDL=SDL2-2.32.10

fetch() { [[ -f "$(basename "$1")" ]] || curl -fL --retry 3 -O "$1"; }
fetch "https://github.com/mstorsjo/llvm-mingw/releases/download/20261104/$LLVM.zip"
fetch "https://github.com/Kitware/CMake/releases/download/v4.5.1/$CMAKE.zip"
fetch "https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip"
fetch "https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.zip"

cd "$TC"
# extract <zip> [dest-dir] : Git Bash has no unzip, so fall back to Windows'
# built-in bsdtar (System32\tar.exe), which reads .zip files.
extract() {
  local zip="$1" dest="${2:-.}"
  mkdir -p "$dest"
  if command -v unzip >/dev/null 2>&1; then
    unzip -q -o "$zip" -d "$dest"
  else
    "${SYSTEMROOT:-/c/Windows}/System32/tar.exe" -xf "$zip" -C "$dest"
  fi
}
[[ -d llvm-mingw ]] || { extract "_dl/$LLVM.zip"; mv "$LLVM" llvm-mingw; }
[[ -d cmake ]] || { extract "_dl/$CMAKE.zip"; mv "$CMAKE" cmake; }
[[ -f bin/ninja.exe ]] || extract _dl/ninja-win.zip bin
[[ -d SDL2 ]] || { extract "_dl/SDL2-devel-2.32.10-mingw.zip"; mv "$SDL" SDL2; }

cat > env.sh <<'EOF'
# Source this file: . toolchain/env.sh
TC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export PATH="$TC/llvm-mingw/bin:$TC/cmake/bin:$TC/bin:$TC/SDL2/x86_64-w64-mingw32/bin:$PATH"
export CC=clang CXX=clang++
export CMAKE_PREFIX_PATH="$TC/SDL2/x86_64-w64-mingw32"
EOF
# Rust (cible windows-gnu) attend libgcc / libgcc_eh : on fournit leurs
# équivalents LLVM (compiler-rt, libunwind) pour compiler gba-recomp.
mkdir -p gcc-compat
cp llvm-mingw/x86_64-w64-mingw32/lib/libunwind.a gcc-compat/libgcc_eh.a
cp "$(ls llvm-mingw/lib/clang/*/lib/windows/libclang_rt.builtins-x86_64.a | head -1)" gcc-compat/libgcc.a
rm -rf _dl
echo "Toolchain ready in $TC"
