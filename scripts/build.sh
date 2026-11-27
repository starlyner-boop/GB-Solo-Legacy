#!/usr/bin/env bash
# Pokémon Solo — build complet (PC)
#
#   1. applique nos modifications à gb-recompiled et compile gbrecomp
#   2. identifie les ROMs du dossier Roms/ (Rouge, Bleu, Jaune)
#   3. recompile chaque ROM en C, avec le patch natif d'échange et les
#      symboles pret (seulement quand la ROM ou le patch change)
#   4. compile un exécutable unique (lanceur + Exchange Room + jeux)
#   5. prépare dist/PokemonSolo/
#
# Usage : scripts/build.sh [--clean]
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

if [[ "${1:-}" == "--clean" ]]; then
    rm -rf build dist/PokemonSolo/PokemonSolo.exe
fi

# --- Toolchain ---------------------------------------------------------------
if [[ ! -f toolchain/env.sh ]] && ! command -v clang++ >/dev/null; then
    echo "==> Téléchargement des outils portables (toolchain/)"
    bash scripts/setup_toolchain.sh
fi
if [[ -f toolchain/env.sh ]]; then
    # shellcheck disable=SC1091
    . toolchain/env.sh
fi
for tool in cmake ninja clang++ git sha1sum sha256sum; do
    command -v "$tool" >/dev/null || { echo "Outil manquant : $tool (voir README)"; exit 1; }
done

GBR="$ROOT/third_party/gb-recompiled"
PRET="$ROOT/third_party/pret"

# --- gb-recompiled + nos modifications --------------------------------------
PATCH="$ROOT/patches/gb-recompiled.patch"
# Détection par le contenu (fonctionne aussi hors dépôt git, ex. archive zip).
if ! grep -q "prefixed-symbols" "$GBR/recompiler/src/main.cpp"; then
    echo "==> Application de patches/gb-recompiled.patch"
    (cd "$GBR" && git apply --whitespace=nowarn "$PATCH")
    rm -f "$GBR/build/bin/gbrecomp" "$GBR/build/bin/gbrecomp.exe" # recompiler avec le patch
fi
echo "==> Compilation de gbrecomp"
[[ -f "$GBR/build/build.ninja" ]] || cmake -G Ninja -S "$GBR" -B "$GBR/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
ninja -C "$GBR/build" gbrecomp | tail -1
GBRECOMP="$GBR/build/bin/gbrecomp"
[[ -x "$GBRECOMP.exe" ]] && GBRECOMP="$GBRECOMP.exe"

# --- Identification des ROMs ----------------------------------------------
# Versions vérifiées (USA/Europe) : seules celles-ci reçoivent le patch
# d'échange (il dépend des adresses exactes de la ROM).
declare -A VERIFIED=(
    [ea9bcae617fdf159b045185467ae58b2e4a48b9a]=red
    [d7037c83e1ae5b39bde3c30787637ba1d4c48ce2]=blue
    [cc7d03262ebfaf2f06772c1a480c7d9d5f4a38e1]=yellow
    [d8b8a3600a465308c9953dfa04f0081c05bdcb94]=gold
    [49b163f7e57702bc939d642a18f591de55d92dae]=silver
    [f4cd194bdee0d04ca4eac29e09b8e4e9d818c133]=crystal
)
declare -A SYMFILE=([red]=pokered.sym [blue]=pokeblue.sym [yellow]=pokeyellow.sym
                    [gold]=pokegold.sym [silver]=pokesilver.sym [crystal]=pokecrystal.sym)
declare -A GAMEIDX=([red]=0 [blue]=1 [yellow]=2 [gold]=3 [silver]=4 [crystal]=5)
# Fonctions remplacées : PNJ d'échange et intro (animation d'échange)
declare -A DESKFN=([red]=CableClubNPC [blue]=CableClubNPC [yellow]=CableClubNPC
                   [gold]=SetBitsForLinkTradeRequest [silver]=SetBitsForLinkTradeRequest
                   [crystal]=SetBitsForLinkTradeRequest)
declare -A INTROFN=([red]=PlayIntro [blue]=PlayIntro [yellow]=PlayIntro
                    [gold]=SplashScreen [silver]=SplashScreen [crystal]=SplashScreen)

STAGE="$ROOT/build/roms"
mkdir -p "$STAGE"
declare -A FOUND=() ISVERIFIED=()
shopt -s nullglob nocaseglob
for rom in "$ROOT"/Roms/*.gb "$ROOT"/Roms/*.gbc; do
    sha=$(sha1sum "$rom" | cut -d' ' -f1)
    title=$(dd if="$rom" bs=1 skip=$((0x134)) count=15 2>/dev/null | tr -d '\0' | tr -cd 'A-Z ')
    id="${VERIFIED[$sha]:-}"
    verified=1
    if [[ -z "$id" ]]; then
        verified=0
        case "$title" in
            "POKEMON RED"*)    id=red ;;
            "POKEMON BLUE"*)   id=blue ;;
            "POKEMON YELLOW"*) id=yellow ;;
            "POKEMONGLD"*) id=gold ;;
            "POKEMONSLV"*) id=silver ;;
            "PMCRYSTAL"*) id=crystal ;;
            *) echo "   ignorée (pas un jeu Pokémon pris en charge) : $(basename "$rom") [$title]"; continue ;;
        esac
        echo "   ATTENTION : $(basename "$rom") = '$id' non vérifiée (pas d'échange possible)"
    fi
    [[ -n "${FOUND[$id]:-}" ]] && { echo "   doublon ignoré pour $id : $(basename "$rom")"; continue; }
    ext=gbc; case "$id" in red|blue) ext=gb ;; esac
    FOUND[$id]="$id.$ext"
    ISVERIFIED[$id]=$verified
    cmp -s "$rom" "$STAGE/$id.$ext" 2>/dev/null || cp "$rom" "$STAGE/$id.$ext"
    echo "   $id <- $(basename "$rom")"
done
shopt -u nullglob nocaseglob
[[ ${#FOUND[@]} -gt 0 ]] || { echo "Aucune ROM Pokémon prise en charge dans Roms/"; exit 1; }

# --- Recompilation par jeu --------------------------------------------------
GEN="$ROOT/build/gen"
mkdir -p "$GEN"
GAMES=()
for id in red blue yellow gold silver crystal; do
    [[ -n "${FOUND[$id]:-}" ]] || { rm -rf "$GEN/$id"; continue; }
    GAMES+=("$id")
    rom="$STAGE/${FOUND[$id]}"
    args=(--output-prefix "$id" --prefixed-symbols -j 0)
    stamp_src="$(sha1sum "$rom" "$GBRECOMP" | cut -d' ' -f1)"

    if [[ "${ISVERIFIED[$id]}" == 1 ]]; then
        sym="$PRET/${SYMFILE[$id]}"
        pkg="$ROOT/build/patches/$id"
        mkdir -p "$pkg"
        sed -e "s/@ID@/$id/g" -e "s/@GAME@/${GAMEIDX[$id]}/g" \
            "$ROOT/src/solo/native/patch_template.c" > "$pkg/${id}_patch.c"
        fid() { # gbfn:v1:BBBB:AAAA depuis le fichier .sym
            local v
            v=$(grep -E "^[0-9a-f]{2}:[0-9a-f]{4} $1\$" "$sym" | head -1 | cut -d' ' -f1)
            printf 'gbfn:v1:00%s:%s' "${v%%:*}" "${v##*:}"
        }
        cat > "$pkg/manifest.json" <<EOF
{
  "schema": "gbrecomp.native-patch",
  "version": 1,
  "patch_id": "pokemonsolo.$id",
  "rom": { "sha256": "$(sha256sum "$rom" | cut -d' ' -f1)", "size": $(stat -c %s "$rom") },
  "sources": ["${id}_patch.c"],
  "bindings": [
    { "function": "$(fid "${DESKFN[$id]}")", "replace": "solo_${id}_cable_club", "entry_contract": "return-stack" },
    { "function": "$(fid "${INTROFN[$id]}")", "replace": "solo_${id}_play_intro", "entry_contract": "return-stack" }
  ]
}
EOF
        args+=(--native-patch "$pkg/manifest.json" --symbols "$sym")
        stamp_src+=" $(sha1sum "$pkg/manifest.json" "$pkg/${id}_patch.c" "$sym" | cut -d' ' -f1)"
    fi

    if [[ "$(cat "$GEN/$id/.stamp" 2>/dev/null)" != "$stamp_src" ]]; then
        echo "==> Recompilation de $id en C"
        rm -rf "$GEN/$id"
        if ! "$GBRECOMP" "$rom" -o "$GEN/$id" "${args[@]}" > "$ROOT/build/gen-$id.log" 2>&1; then
            grep -v '^\[\(ERROR\|ANALYSIS\)\]' "$ROOT/build/gen-$id.log" | tail -20
            echo "La recompilation de $id a échoué (voir build/gen-$id.log)"
            exit 1
        fi
        # On compile le runtime une seule fois depuis third_party.
        rm -rf "$GEN/$id/runtime" "$GEN/$id/CMakeLists.txt"
        echo "$stamp_src" > "$GEN/$id/.stamp"
    else
        echo "==> $id inchangé"
    fi
done

# --- Compilation ------------------------------------------------------------
echo "==> Compilation de l'exécutable"
BUILD="$ROOT/build/cmake"
GAMES_LIST="$(IFS=';'; echo "${GAMES[*]}")"
cmake -G Ninja -S "$ROOT/src" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release \
    -DSOLO_GEN_DIR="$GEN" -DSOLO_GAMES="$GAMES_LIST" -DGBRT_DIR="$GBR/runtime" >/dev/null
ninja -C "$BUILD"

# --- Distribution locale ----------------------------------------------------
DIST="$ROOT/dist/PokemonSolo"
mkdir -p "$DIST/saves"
cp "$BUILD/PokemonSolo.exe" "$DIST/" 2>/dev/null || cp "$BUILD/PokemonSolo" "$DIST/"
if [[ -n "${CMAKE_PREFIX_PATH:-}" && -f "$CMAKE_PREFIX_PATH/bin/SDL2.dll" ]]; then
    cp "$CMAKE_PREFIX_PATH/bin/SDL2.dll" "$DIST/"
fi
echo ""
echo "Terminé : $DIST"
