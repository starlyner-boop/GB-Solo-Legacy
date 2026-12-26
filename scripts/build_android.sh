#!/usr/bin/env bash
# Construit l'APK Android (lanceur + jeux Game Boy) à partir des jeux déjà
# générés par scripts/build.sh --keep (build/gen).
#   scripts/build_android.sh            APK arm64 (téléphones)
#   scripts/build_android.sh --emulator APK arm64 + x86_64 (émulateur du PC)
#   scripts/build_android.sh --debug-red <save>  APK de débogage : Rouge seul, sans
#       lanceur, sauvegarde de test <save>, journal dans Download (appli séparée)
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
[[ -f "$ROOT/toolchain/android/env.sh" ]] || { echo "lance d'abord scripts/setup_android.sh --accept-licenses"; exit 1; }
. "$ROOT/toolchain/android/env.sh"
GEN="$ROOT/build/gen"
GAMES=()
DEBUG_RED=0; DEBUG_SAVE=""
if [[ "${1:-}" == "--debug-red" ]]; then DEBUG_RED=1; DEBUG_SAVE="${2:?sauvegarde de test}"; fi
export SOLO_DEBUG_RED=$DEBUG_RED
for g in red blue yellow gold silver crystal; do [[ -d "$GEN/$g" ]] && GAMES+=("$g"); done
[[ $DEBUG_RED == 1 ]] && GAMES=(red)
[[ ${#GAMES[@]} -gt 0 ]] || { echo "aucun jeu généré dans build/gen : lance d'abord scripts/build.sh --keep"; exit 1; }
win() { cygpath -m "$1" 2>/dev/null || echo "$1"; }
export SOLO_SRC_DIR="$(win "$ROOT/src")" SOLO_GEN_DIR="$(win "$GEN")" GBRT_DIR="$(win "$ROOT/third_party/gb-recompiled/runtime")"
export SDL2_SOURCE_DIR="$(win "$SDL2_SOURCE_DIR")"
export SOLO_GAMES="$(IFS=';'; echo "${GAMES[*]}")"
export SOLO_ANDROID_ABIS="arm64-v8a"
[[ "${1:-}" == "--emulator" ]] && SOLO_ANDROID_ABIS="arm64-v8a,x86_64"
echo "sdk.dir=$(win "$ANDROID_HOME")" > "$ROOT/android/local.properties"

# --- 3e génération : cœur GBA (Rust) + traduction de chaque jeu pour ARM64 ---
# Les ROMs (copiées par build.sh dans dist/GBSoloLegacy/saves) et les
# traductions vont dans l'APK local — jamais dans le dépôt (voir .gitignore).
JNI="$ROOT/android/app/src/main/jniLibs/arm64-v8a"
ASSETS="$ROOT/android/app/src/main/assets/gba"
rm -rf "$JNI" "$ASSETS"
DIST="${GBSOLO_DIST:-$ROOT/dist/GBSoloLegacy}"
VERSION="$(sed -n 's/.*GBSOLO_VERSION "\(.*\)".*/\1/p' "$ROOT/src/launcher/version.h")" # nom des fichiers produits
GBA_SRC="$DIST/saves"
RECOMP="$DIST/gba/recomp.exe"
GBA_IDS=()
for id in ruby sapphire emerald firered leafgreen; do [[ -f "$GBA_SRC/$id.gba" ]] && GBA_IDS+=("$id"); done
[[ $DEBUG_RED == 1 ]] && GBA_IDS=()
if [[ ${#GBA_IDS[@]} -gt 0 && -x "$RECOMP" ]]; then
    echo "3e génération : ${GBA_IDS[*]}"
    mkdir -p "$JNI" "$ASSETS" "$ROOT/build/android-gba"
    NDKBIN="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/windows-x86_64/bin"
    cat > "$ROOT/toolchain/android/ndk-cc.cmd" <<'CMD'
@"%~dp0sdk\ndk\26.3.11579264\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe" --target=aarch64-linux-android24 %*
CMD
    command -v rustup >/dev/null && rustup target add aarch64-linux-android >/dev/null 2>&1 || true
    (cd "$ROOT/src/gba_android" && \
        CARGO_TARGET_DIR="$ROOT/build/cargo-android" CARGO_ENCODED_RUSTFLAGS= \
        CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER="$(win "$ROOT/toolchain/android/ndk-cc.cmd")" \
        cargo build --release --target aarch64-linux-android --quiet)
    cp "$ROOT/build/cargo-android/aarch64-linux-android/release/libgbasolo.so" "$JNI/"
    for id in "${GBA_IDS[@]}"; do
        so="$ROOT/build/android-gba/libgba_$id.so"
        if [[ ! -f "$so" || "$GBA_SRC/$id.gba" -nt "$so" ]]; then
            echo "   traduction ARM64 de $id"
            GBA_RECOMP_CC="$(win "$ROOT/toolchain/android/ndk-cc.cmd")" GBSOLO_PREPARE_OUT="$(win "$so")" \
                "$RECOMP" prepare "$(win "$GBA_SRC/$id.gba")" > "$ROOT/build/android-gba/$id.log" 2>&1
        fi
        "$NDKBIN/llvm-strip.exe" -o "$JNI/libgba_$id.so" "$so"
        cp "$GBA_SRC/$id.gba" "$ASSETS/$id.gba"
    done
fi
# --- Interface : police Montserrat (OFL) ------------------------------------------
rm -rf "$ROOT/android/app/src/main/assets/ui"
mkdir -p "$ROOT/android/app/src/main/assets/ui"
cp "$ROOT/assets/launcher/"*.ttf "$ROOT/assets/launcher/OFL.txt" "$ROOT/android/app/src/main/assets/ui/"
# --- Shaders RetroArch : seulement les presets de la liste du lanceur ------------
# (kCurated dans src/launcher/shader.cpp) et les fichiers dont ils dépendent.
SH_SRC="$DIST/shaders"
SH_DST="$ROOT/android/app/src/main/assets/shaders"
rm -rf "$SH_DST"
if [[ -d "$SH_SRC" ]]; then
    echo "Shaders RetroArch"
    mkdir -p "$SH_DST"
    mapfile -t presets < <(grep -o '{"[a-z0-9_-]*/[a-z0-9_-]*\.glslp"' "$ROOT/src/launcher/shader.cpp" | tr -d '{"')
    bash "$ROOT/scripts/shader_deps.sh" "$SH_SRC" "${presets[@]}" | while IFS= read -r f; do
        (cd "$SH_SRC" && cp --parents "$f" "$SH_DST/")
    done
    echo "   ${#presets[@]} presets, $(find "$SH_DST" -type f | wc -l) fichiers"
fi
DEBUG_ASSETS="$ROOT/android/app/src/main/assets/debug"
rm -rf "$DEBUG_ASSETS"
if [[ $DEBUG_RED == 1 ]]; then mkdir -p "$DEBUG_ASSETS"; cp "$DEBUG_SAVE" "$DEBUG_ASSETS/red.sav"; fi
gradle -p "$ROOT/android" --no-daemon :app:assembleRelease
rm -rf "$DEBUG_ASSETS"
# APK nommé avec la version (GBSoloLegacy-v1.0.4.apk) ; les anciens du même dossier sont retirés
APK_DIR="${GBSOLO_APK_DIR:-$ROOT/dist}"
APK="$APK_DIR/GBSoloLegacy-v$VERSION.apk"
[[ $DEBUG_RED == 1 ]] && APK="$APK_DIR/GBSoloDEBUG-Rouge-v$VERSION.apk"
mkdir -p "$APK_DIR"
for old in "$APK_DIR"/GBSoloLegacy*.apk; do
    [[ $DEBUG_RED == 1 ]] && break # APK de débogage : on ne retire pas les APK normaux
    [[ -f "$old" && "$old" != "$APK" ]] && rm -f "$old"
done
cp "$ROOT/android/app/build/outputs/apk/release/app-release.apk" "$APK"
echo "APK : $APK"
