#!/usr/bin/env bash
# GB Solo Legacy — fabrique l'archive source d'une release :
#   build/_rel/GB-Solo-Legacy-v<version>-source.zip
#
#   scripts/make_release.sh
#
# Contenu : les fichiers suivis par git (dernier commit, HEAD) et ceux des
# sous-modules (gb-recompiled, gba-recomp). Fins de ligne LF partout, quel que
# soit core.autocrlf : avec des CRLF, les patchs de build.sh ne s'appliquent
# plus chez les utilisateurs (sous-modules hors dépôt git). Chemins avec « / »
# (Compress-Archive de PowerShell 5 écrit des « \ » que certains outils
# d'extraction lisent mal).
#
# Les modifications non commitées ne sont PAS dans l'archive : commiter avant.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
VERSION="$(sed -n 's/.*GBSOLO_VERSION "\(.*\)".*/\1/p' src/launcher/version.h)"
NAME="GB-Solo-Legacy-v$VERSION"
OUT="$ROOT/build/_rel/$NAME-source.zip"

if [[ -n "$(git status --porcelain --untracked-files=no)" ]]; then
    echo "ATTENTION : modifications non commitées, elles ne seront pas dans l'archive :"
    git status --short --untracked-files=no
fi

TMP="$(mktemp -d)"
trap 'rm -rf "${TMP:?}"' EXIT
# Pas « NAME » : git submodule foreach définit « name », et Windows ne distingue
# pas la casse des variables d'environnement.
export REL_DIR="$TMP" REL_PREFIX="$NAME"
# core.eol=lf : sans lui, « * text=auto » sortirait en CRLF sous Windows
GITLF=(-c core.autocrlf=false -c core.eol=lf)
git "${GITLF[@]}" archive --format=tar --prefix="$NAME/" HEAD | tar -x -C "$TMP"
git submodule foreach --quiet \
    'git -c core.autocrlf=false -c core.eol=lf archive --format=tar --prefix="$REL_PREFIX/$sm_path/" HEAD | tar -x -C "$REL_DIR"'

# Vérification : aucun fichier texte avec CRLF (sauf .cmd / .ps1, voulus en CRLF)
CR=$'\r' # hors de "$(...)" : bash (MSYS) y supprime le retour chariot
crlf="$(cd "$TMP" && grep -rlI "$CR" . | grep -viE '\.(cmd|bat|ps1)$' || true)"
if [[ -n "$crlf" ]]; then
    echo "ERREUR : fichiers en CRLF dans l'archive :"
    echo "$crlf" | head -20
    exit 1
fi

for f in third_party/gb-recompiled/CMakeLists.txt third_party/gba-recomp/Cargo.toml; do
    [[ -f "$TMP/$NAME/$f" ]] || { echo "ERREUR : $f manque dans l'archive"; exit 1; }
done

mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"
if command -v zip >/dev/null 2>&1; then
    (cd "$TMP" && zip -qr -X "$OUT" "$NAME")
else
    # Windows 10+ : bsdtar (System32\tar.exe) écrit un .zip avec -a
    WTAR="${SYSTEMROOT:-/c/Windows}/System32/tar.exe"
    OUT_W="$OUT"
    command -v cygpath >/dev/null && OUT_W="$(cygpath -w "$OUT")"
    (cd "$TMP" && "$WTAR" -a -c -f "$OUT_W" "$NAME")
fi
echo "Archive prête : $OUT ($(du -h "$OUT" | cut -f1))"
