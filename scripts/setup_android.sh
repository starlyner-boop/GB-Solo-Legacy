#!/usr/bin/env bash
# Downloads a portable Android toolchain into toolchain/android/ (nothing is
# installed system-wide): JDK 17, Android SDK command-line tools, Gradle and
# the SDL2 source tree. The SDK packages (platform, build-tools, NDK) are then
# installed by sdkmanager, which requires accepting the Android SDK license:
#   scripts/setup_android.sh --accept-licenses
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
AT="$ROOT/toolchain/android"
mkdir -p "$AT/_dl"
cd "$AT/_dl"

CMDLINE=commandlinetools-win-11076708_latest.zip
GRADLE=gradle-8.7
SDL=SDL2-2.32.10

fetch() { [[ -f "$2" ]] || curl -fL --retry 3 -o "$2" "$1"; }
fetch "https://api.adoptium.net/v3/binary/latest/17/ga/windows/x64/jdk/hotspot/normal/eclipse" jdk17.zip
fetch "https://dl.google.com/android/repository/$CMDLINE" "$CMDLINE"
fetch "https://services.gradle.org/distributions/$GRADLE-bin.zip" "$GRADLE-bin.zip"
fetch "https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/$SDL.zip" "$SDL.zip"

cd "$AT"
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
[[ -d jdk ]] || { extract _dl/jdk17.zip; mv jdk-17* jdk; }
[[ -d sdk/cmdline-tools/latest ]] || { mkdir -p sdk/cmdline-tools; extract "_dl/$CMDLINE" sdk/cmdline-tools; mv sdk/cmdline-tools/cmdline-tools sdk/cmdline-tools/latest; }
[[ -d gradle ]] || { extract "_dl/$GRADLE-bin.zip"; mv "$GRADLE" gradle; }
[[ -d SDL2-src ]] || { extract "_dl/$SDL.zip"; mv "$SDL" SDL2-src; }

cat > env.sh <<'EOF'
# Source this file: . toolchain/android/env.sh
AT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export JAVA_HOME="$AT/jdk"
export ANDROID_HOME="$AT/sdk" ANDROID_SDK_ROOT="$AT/sdk"
export ANDROID_NDK_HOME="$AT/sdk/ndk/26.3.11579264"
export SDL2_SOURCE_DIR="$AT/SDL2-src"
export PATH="$AT/jdk/bin:$AT/gradle/bin:$AT/sdk/cmdline-tools/latest/bin:$AT/sdk/platform-tools:$PATH"
EOF

if [[ "${1:-}" == "--accept-licenses" ]]; then
    # sdkmanager.bat ne supporte pas les espaces dans le chemin : chemin court 8.3
    SHORT="$(cygpath -d "$AT")"
    export JAVA_HOME="$(cygpath -d "$AT/jdk")"
    SM="$SHORT\\sdk\\cmdline-tools\\latest\\bin\\sdkmanager.bat"
    { yes || true; } | cmd //c "$SM" --sdk_root="$SHORT\\sdk" --licenses >/dev/null
    cmd //c "$SM" --sdk_root="$SHORT\\sdk" "platform-tools" "platforms;android-34" \
        "build-tools;34.0.0" "ndk;26.3.11579264" "cmake;3.22.1"
    rm -rf _dl
fi
echo "Android toolchain in $AT"
