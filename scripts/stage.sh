#!/usr/bin/env bash
# GB Solo Legacy — prépare l'espace de compilation gardé en cache entre deux
# versions (installeur, option « Keep the build cache »).
#
#   scripts/stage.sh <sources de la nouvelle version> <espace de compilation>
#
# L'espace de compilation garde build/, toolchain/, les traductions et les
# objets compilés de la version précédente. On n'y recopie QUE les fichiers
# dont le contenu a changé depuis la version précédente (empreintes SHA-1
# gardées dans .pristine.sha1, copie intacte dans .pristine/) : leur date
# change, les autres gardent la leur, donc ninja / cargo / gradle ne
# recompilent que ce qui a bougé.
#
# Rapide sous Windows : quelques processus en tout (find, sha1sum, tar), pas
# un ou deux par fichier.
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
OLD_SUMS="$WORK/.pristine.sha1"
mkdir -p "$WORK" "$PRI"
TMP="$(mktemp -d)"
trap 'rm -rf "${TMP:?}"' EXIT

# Fichiers des sources (hors fichiers produits par la compilation).
(cd "$SRC" && find . -type f \
    -not -path './.git/*' -not -path './build/*' -not -path './toolchain/*' -not -path './dist/*' \
    -not -path './.pristine/*' -not -path './third_party/gb-recompiled/build/*' \
    -not -path './android/app/build/*' -not -path './android/app/.cxx/*' -not -path './android/.gradle/*' \
    -not -path './android/app/src/main/jniLibs/*' -not -path './android/app/src/main/assets/*' \
    -not -path './android/local.properties' -print0) >"$TMP/files0"
# empreintes « chemin<TAB>sha1 », triées par chemin (les noms peuvent contenir des espaces)
export LC_ALL=C
(cd "$SRC" && xargs -0 sha1sum <"$TMP/files0") |
    sed -n 's|^\\\{0,1\}\([0-9a-f]\{40\}\) [ *]\./\(.*\)$|\2\t\1|p' | sort -t "$(printf '\t')" -k1,1 >"$TMP/new.sha1"
[[ -f "$OLD_SUMS" ]] || : >"$OLD_SUMS"

# chemins nouveaux ou modifiés / supprimés
# (FILENAME plutôt que NR == FNR : la liste précédente est vide au premier passage)
awk -F '\t' 'FILENAME == ARGV[1] { old[$1] = $2; next } old[$1] != $2 { print $1 }' "$OLD_SUMS" "$TMP/new.sha1" >"$TMP/changed"
awk -F '\t' 'FILENAME == ARGV[1] { cur[$1] = 1; next } !($1 in cur) { print $1 }' "$TMP/new.sha1" "$OLD_SUMS" >"$TMP/removed"

# --- 1. sous-modules dont le contenu ou le patch change ---------------------
for pair in "gb-recompiled:gb-recompiled.patch" "gba-recomp:gba-recomp.patch"; do
    sub="third_party/${pair%%:*}"
    patch="patches/${pair##*:}"
    old_patch="$PRI/$patch"
    [[ -f "$old_patch" ]] || continue # premier passage : rien n'est encore patché
    if ! grep -qE "^($patch|$sub/)" "$TMP/changed" "$TMP/removed"; then continue; fi
    echo "   $sub : nouveau contenu ou nouveau patch, retour à l'état d'origine"
    # fichiers créés par l'ancien patch : supprimés ; fichiers modifiés : remis d'origine
    awk '/^--- \/dev\/null/{getline; sub(/^\+\+\+ b\//,""); print}' "$old_patch" |
        while read -r f; do [[ -z "$f" ]] || rm -f "${WORK:?}/$sub/${f:?}"; done
    grep '^+++ b/' "$old_patch" | sed 's|^+++ b/||' | while read -r f; do
        [[ -z "$f" || ! -f "$PRI/$sub/$f" ]] || cp "$PRI/$sub/$f" "$WORK/$sub/$f"
    done
    rm -rf "${WORK:?}/$sub/build" # gbrecomp : reconfiguré avec le nouveau patch
done

# --- 2. fichiers nouveaux ou modifiés (en bloc) -----------------------------
copied=$(wc -l <"$TMP/changed" | tr -d ' ')
if [[ "$copied" -gt 0 ]]; then
    # copie intacte (dates d'origine) puis espace de compilation (date du jour : recompilé)
    tar -C "$SRC" -cf - -T "$TMP/changed" | tar -C "$PRI" -xf -
    tar -C "$SRC" -cf - -T "$TMP/changed" | tar -C "$WORK" -xmf -
fi

# --- 3. fichiers supprimés dans la nouvelle version ------------------------
while IFS= read -r f; do
    [[ -n "$f" ]] || continue
    rm -f "${PRI:?}/${f:?}" "${WORK:?}/${f:?}"
done <"$TMP/removed"

cp "$TMP/new.sha1" "$OLD_SUMS"
# Scripts exécutables
chmod +x "$WORK"/scripts/*.sh 2>/dev/null || true
echo "   espace de compilation : $copied fichier(s) mis à jour"
