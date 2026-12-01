#!/usr/bin/env bash
# GB Solo Legacy — installation complète : version Windows et/ou Android.
# Utilisé par l'installeur graphique (Install.cmd) et par build.ps1 -Target.
#
#   scripts/install.sh [--windows] [--android] [--accept-android-licenses] [--keep] [--clean]
#                      [--dist <dossier du jeu>]
#
# Les lignes « [[phase <nom>]] » et « [[done]] » servent au suivi de
# progression de l'installeur.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="$(sed -n 's/.*GBSOLO_VERSION "\(.*\)".*/\1/p' "$ROOT/src/launcher/version.h")"
cd "$ROOT"

WIN=0 AND=0 LIC=0 KEEP=0 CLEAN=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --windows) WIN=1 ;;
        --android) AND=1 ;;
        --accept-android-licenses) LIC=1 ;;
        --keep) KEEP=1 ;;
        --clean) CLEAN=1 ;;
        --dist) # dossier du jeu choisi dans l'installeur (sauvegardes dans <dossier>/saves)
            shift
            d="$1"
            command -v cygpath >/dev/null && d="$(cygpath -u "$d")"
            export GBSOLO_DIST="$d" GBSOLO_APK_DIR="$d"
            ;;
    esac
    shift
done
DIST_SHOWN="${GBSOLO_DIST:-dist/GBSoloLegacy}"
[[ $WIN -eq 1 || $AND -eq 1 ]] || WIN=1
export GBSOLO_PROGRESS_LINES=1 # une ligne par palier de progression (pas de \r)
START=$SECONDS

if [[ $AND -eq 1 && $LIC -eq 0 && ! -d "$ROOT/toolchain/android/sdk/ndk" ]]; then
    echo "La version Android demande d'accepter les licences du SDK Android"
    echo "(https://developer.android.com/studio/terms) : relance avec --accept-android-licenses."
    exit 2
fi

# Le jeu PC sert de base à l'APK (code C des jeux, traductions GBA, shaders) :
# il est toujours compilé ; avec Android, les fichiers intermédiaires sont
# gardés jusqu'à la fin.
echo "[[phase windows]]"
opts=()
[[ $CLEAN -eq 1 ]] && opts+=(--clean)
[[ $KEEP -eq 1 || $AND -eq 1 ]] && opts+=(--keep)
bash "$ROOT/scripts/build.sh" "${opts[@]}"

if [[ $AND -eq 1 ]]; then
    echo ""
    echo "[[phase android-setup]]"
    echo "[A1] Outils Android (JDK, SDK, NDK, Gradle : ~2 Go, une seule fois)"
    if [[ -f "$ROOT/toolchain/android/env.sh" && -d "$ROOT/toolchain/android/sdk/ndk" ]]; then
        echo "   déjà présents"
    else
        bash "$ROOT/scripts/setup_android.sh" --accept-licenses
    fi
    echo ""
    echo "[[phase android]]"
    echo "[A2] Compilation de l'APK Android"
    bash "$ROOT/scripts/build_android.sh"
    if [[ $KEEP -eq 0 ]]; then
        echo ""
        echo "Nettoyage des fichiers intermédiaires (build/, toolchain/)..."
        rm -rf "$ROOT/build" "$ROOT/toolchain" "$ROOT/third_party/gb-recompiled/build" \
            "$ROOT/android/app/build" "$ROOT/android/app/.cxx" "$ROOT/android/.gradle"
    fi
fi

echo ""
echo "Installation terminée en $(( (SECONDS - START) / 60 )) min $(( (SECONDS - START) % 60 )) s."
[[ $WIN -eq 1 || $AND -eq 1 ]] && echo "Windows : $DIST_SHOWN/GBSoloLegacy-v$VERSION.exe"
[[ $AND -eq 1 ]] && echo "Android : ${GBSOLO_APK_DIR:-dist}/GBSoloLegacy-v$VERSION.apk"
echo "[[done]]"
