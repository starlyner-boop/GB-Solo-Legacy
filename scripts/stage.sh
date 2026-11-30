#!/usr/bin/env bash
# GB Solo Legacy — prépare l'espace de compilation gardé en cache entre deux
# versions (installeur, option « Keep the build cache »).
#
#   scripts/stage.sh <sources de la nouvelle version> <espace de compilation>
#
# L'espace de compilation garde build/, toolchain/, les traductions et les
# objets compilés de la version précédente. On n'y recopie QUE les fichiers
# qui ont changé depuis la version précédente (comparaison avec une copie
# intacte, .pristine/) : leur date change, les autres gardent la leur, donc
# ninja / cargo / gradle ne recompilent que ce qui a bougé.
#
# Les sous-modules (third_party/gb-recompiled, gba-recomp) reçoivent nos
# patchs dans l'espace de compilation. Si le sous-module ou son patch change,
# on remet d'abord les fichiers touchés par l'ancien patch dans leur état
# d'origine : build.sh applique alors le nouveau patch proprement.
set -euo pipefail
SRC="${1:?sources}"
WORK="${2:?espace de compilation}"
command -v cygpath >/dev/null && { SRC="$(cygpath -u "$SRC")"; WORK="$(cygpath -u "$WORK")"; }
[[ -f "$SRC/scripts/build.sh" ]] || { echo "Sources introuvables : $SRC"; exit 1; }
PRI="$WORK/.pristine"
mkdir -p "$WORK" "$PRI"

# Fichiers des sources (hors fichiers produits par la compilation).
list_files() { # $1 = racine
    (cd "$1" && find . -type f \
        -not -path './.git/*' -not -path './build/*' -not -path './toolchain/*' -not -path './dist/*' \
        -not -path './.pristine/*' -not -path './third_party/gb-recompiled/build/*' \
        -not -path './android/app/build/*' -not -path './android/app/.cxx/*' -not -path './android/.gradle/*' \
        -not -path './android/app/src/main/jniLibs/*' -not -path './android/app/src/main/assets/*' \
        -not -path './android/local.properties' | sed 's|^\./||' | sort)
}

# --- 1. sous-modules dont le contenu ou le patch change ---------------------
for pair in "gb-recompiled:gb-recompiled.patch" "gba-recomp:gba-recomp.patch"; do
    sub="third_party/${pair%%:*}"
    patch="patches/${pair##*:}"
    old_patch="$PRI/$patch"
    [[ -f "$old_patch" ]] || continue # premier passage : rien n'est encore patché
    changed=0
    cmp -s "$SRC/$patch" "$old_patch" || changed=1
    if [[ $changed -eq 0 ]]; then
        diff -rq "$SRC/$sub" "$PRI/$sub" >/dev/null 2>&1 || changed=1
    fi
    [[ $changed -eq 1 ]] || continue
    echo "   $sub : nouveau contenu ou nouveau patch, retour à l'état d'origine"
    # fichiers créés par l'ancien patch : supprimés ; fichiers modifiés : remis d'origine
    awk '/^--- \/dev\/null/{getline; sub(/^\+\+\+ b\//,""); print}' "$old_patch" |
        while read -r f; do [[ -z "$f" ]] || rm -f "${WORK:?}/$sub/${f:?}"; done
    grep '^+++ b/' "$old_patch" | sed 's|^+++ b/||' | while read -r f; do
        [[ -z "$f" || ! -f "$PRI/$sub/$f" ]] || cp "$PRI/$sub/$f" "$WORK/$sub/$f"
    done
    rm -rf "${WORK:?}/$sub/build" # gbrecomp : reconfiguré avec le nouveau patch
done

# --- 2. fichiers nouveaux ou modifiés --------------------------------------
copied=0
while IFS= read -r f; do
    if ! cmp -s "$SRC/$f" "$PRI/$f" || [[ ! -f "$WORK/$f" ]]; then
        mkdir -p "$(dirname "$PRI/$f")" "$(dirname "$WORK/$f")"
        cp -p "$SRC/$f" "$PRI/$f"
        cp "$SRC/$f" "$WORK/$f" # date du jour : recompilé
        copied=$((copied + 1))
    fi
done < <(list_files "$SRC")

# --- 3. fichiers supprimés dans la nouvelle version ------------------------
comm -13 <(list_files "$SRC") <(list_files "$PRI") | while IFS= read -r f; do
    [[ -n "$f" ]] || continue
    rm -f "${PRI:?}/${f:?}" "${WORK:?}/${f:?}"
done

# Scripts exécutables
chmod +x "$WORK"/scripts/*.sh 2>/dev/null || true
echo "   espace de compilation : $copied fichier(s) mis à jour"
