#!/usr/bin/env bash
# GB Solo Legacy — build complet (PC)
#
#   1. applique nos modifications à gb-recompiled et compile gbrecomp
#   2. identifie les ROMs du dossier Roms/ (Rouge, Bleu, Jaune)
#   3. recompile chaque ROM en C, avec le patch natif d'échange et les
#      symboles pret (seulement quand la ROM ou le patch change)
#   4. compile un exécutable unique (lanceur + Exchange Room + jeux)
#   5. prépare dist/GBSoloLegacy/
#
# Usage : scripts/build.sh [--clean] [--keep] [--gen1]
#   --clean  repart de zéro
#   --gen1   test rapide : seulement Rouge/Bleu/Jaune (ni 2e génération, ni GBA)
#   --keep   garde build/ et toolchain/ après la compilation (développement) ;
#            par défaut ils sont supprimés pour ne garder que dist/
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

# Dossier du jeu : dist/GBSoloLegacy, ou celui choisi dans l'installeur
# (GBSOLO_DIST). Les sauvegardes sont dans <dossier>/saves.
DIST="${GBSOLO_DIST:-$ROOT/dist/GBSoloLegacy}"
VERSION="$(sed -n 's/.*GBSOLO_VERSION "\(.*\)".*/\1/p' "$ROOT/src/launcher/version.h")" # nom des fichiers produits
KEEP=0
GEN1=0
for arg in "$@"; do
    case "$arg" in
        --clean) rm -rf build "$DIST"/GBSoloLegacy*.exe ;;
        --keep) KEEP=1 ;;
        --gen1) GEN1=1 ;;
    esac
done
START=$SECONDS
step() { echo ""; echo "[$1/7] $2"; }

cat <<'BANNER'
GB Solo Legacy — compilation
Chaque jeu est traduit de l'assembleur Game Boy vers du C, puis compilé en
programme natif. C'est une vraie compilation :
  - durée : entre 10 et 20 minutes selon ta machine (le processeur tourne à
    fond, c'est normal) ;
  - espace disque : jusqu'à 4,6 Go pendant le build, nettoyés à la fin
    (il ne reste que dist/GBSoloLegacy, environ 330 Mo) ;
  - réseau : uniquement pour télécharger les outils (llvm-mingw, CMake,
    Ninja, SDL2, ~250 Mo).
BANNER

# --- Toolchain ---------------------------------------------------------------
step 1 "Outils de compilation"
if [[ ! -f toolchain/env.sh ]] && ! command -v clang++ >/dev/null; then
    echo "   téléchargement des outils portables dans toolchain/ (~250 Mo)"
    bash scripts/setup_toolchain.sh
else
    echo "   déjà présents"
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

# Archive décompressée à l'intérieur d'un autre dépôt git : git apply ignorerait
# les patchs sans rien dire. On l'empêche de remonter au-dessus de third_party.
export GIT_CEILING_DIRECTORIES="$ROOT/third_party"

# --- gb-recompiled + nos modifications --------------------------------------
PATCH="$ROOT/patches/gb-recompiled.patch"
# Détection par le contenu (fonctionne aussi hors dépôt git, ex. archive zip).
step 2 "Recompilateur gbrecomp"
if ! grep -q "prefixed-symbols" "$GBR/recompiler/src/main.cpp"; then
    echo "   application de patches/gb-recompiled.patch"
    awk '/^--- \/dev\/null/{getline; sub(/^\+\+\+ b\//,""); print}' "$PATCH" |
        while read -r f; do [[ -z "$f" ]] || rm -f "${GBR:?}/${f:?}"; done
    (cd "$GBR" && git apply --whitespace=nowarn "$PATCH")
    rm -rf "$GBR/build" # sources neuves : configuration CMake neuve
fi
# Un dossier réutilisé peut garder une configuration CMake d'une install
# précédente (autre chemin, outils supprimés) : on la refait en cas d'échec.
build_gbrecomp() {
    [[ -f "$GBR/build/build.ninja" ]] || cmake -G Ninja -S "$GBR" -B "$GBR/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
    ninja -C "$GBR/build" gbrecomp >/dev/null
}
if ! build_gbrecomp 2>/dev/null; then
    echo "   ancienne configuration détectée, reconfiguration"
    rm -rf "$GBR/build"
    build_gbrecomp
fi
echo "   prêt"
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

step 3 "Identification des ROMs (dossier Roms)"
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
step 4 "Traduction des jeux en C (environ 1 minute par jeu)"
GEN="$ROOT/build/gen"
mkdir -p "$GEN"
GAMES=()
for id in red blue yellow gold silver crystal; do
    [[ $GEN1 -eq 1 && "$id" != red && "$id" != blue && "$id" != yellow ]] && continue # --gen1 : cache gardé
    [[ -n "${FOUND[$id]:-}" ]] || { rm -rf "$GEN/$id"; continue; }
    GAMES+=("$id")
    rom="$STAGE/${FOUND[$id]}"
    args=(--output-prefix "$id" --prefixed-symbols --no-comments -j 0)
    stamp_src="$(sha1sum "$rom" "$GBRECOMP" | cut -d' ' -f1) ${args[*]}"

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
        music_bindings() { # Gen 1 : moteur sonore (Audio1..3_UpdateMusic selon le jeu)
            local f
            for f in Audio1_UpdateMusic Audio2_UpdateMusic Audio3_UpdateMusic; do
                grep -qE " $f\$" "$sym" &&
                    printf ', { "function": "%s", "replace": "solo_%s_sound_engine", "entry_contract": "return-stack" }' "$(fid $f)" "$id"
            done
            return 0
        }
        # Marina (Mew en cadeau, 100 Pokémon capturés) et appel de la mère : 1re génération
        extra=""
        # 2e génération : taux de chromatiques (Options du lanceur), Celebi après la Ligue
        # et 2e/3e starters (PNJ ajoutés après ReadObjectEvents, scripts rétablis après
        # RefreshMapSprites, appels de la mère / du Prof. Orme après CheckSpecialPhoneCall),
        # revanche des arènes (journaliste : objets + DelayFrame, équipes : ReadTrainerParty,
        # victoire : PlayVictoryMusic, appelée ; WinTrainerBattle n'est atteint que par jp z),
        # icône « déjà capturé » (DrawEnemyHUD + DelayFrame), boîte pleine : question au lancer de la
        # Poké Ball (PokeBallEffect ; boîte quittée rangée à la sauvegarde : SaveBox / LoadBox)
        [[ "$id" == gold || "$id" == silver || "$id" == crystal ]] && extra=", { \"function\": \"$(fid LoadEnemyMon)\", \"post\": \"solo_${id}_enemy_loaded\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid ReadObjectEvents)\", \"post\": \"solo_${id}_objects_loaded\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid RefreshMapSprites)\", \"post\": \"solo_${id}_objects_kept\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid CheckSpecialPhoneCall)\", \"post\": \"solo_${id}_phone_check\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid DrawEnemyHUD)\", \"post\": \"solo_${id}_enemy_hud\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid PokeBallEffect)\", \"replace\": \"solo_${id}_ball\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid DelayFrame)\", \"post\": \"solo_${id}_frame\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid ReadTrainerParty)\", \"post\": \"solo_${id}_trainer_read\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid PlayVictoryMusic)\", \"replace\": \"solo_${id}_victory\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid _UpdateSound)\", \"replace\": \"solo_${id}_sound_engine\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid PrintWinLossText)\", \"replace\": \"solo_${id}_win_text\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid SaveBox)\", \"post\": \"solo_${id}_box_saved\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid LoadBox)\", \"post\": \"solo_${id}_box_loaded\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid CheckMenuOW)\", \"replace\": \"solo_${id}_menu_ow\", \"entry_contract\": \"return-stack\" }"
        # 1re génération : Marina, appel de la mère, 7 boîtes de PC en plus (ChangeBox),
        # icône « déjà capturé » (DrawEnemyHUDAndHPBar, remise à chaque image : DelayFrame),
        # boîte pleine : question au
        # lancer de la Poké Ball (ItemUseBall), CS avec la touche A (IsSpriteOrSignInFrontOfPlayer),
        # revanche des arènes (équipes : ReadTrainer, victoire : PrintEndBattleText, appelée
        # seulement après une victoire ; TrainerBattleVictory n'est atteint que par jp z),
        # arène de Cramois'Île ouverte sans CLÉ SECRÈTE une fois Auguste battu (IsItemInBag)
        # arc NEXUS : portrait du hacker en combat (CopyVideoData : _LoadTrainerPic finit par des jp), décors de la Grotte
        # Taupiqueur (LoadCurrentMapView ; ReloadMapData / ReloadTilesetTilePatterns, car
        # LoadTilesetTilePatternData finit par un jp)
        [[ "$id" == red || "$id" == blue || "$id" == yellow ]] && extra=", { \"function\": \"$(fid LoadMapHeader)\", \"post\": \"solo_${id}_map_loaded\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid JoypadOverworld)\", \"replace\": \"solo_${id}_overworld\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid ChangeBox)\", \"replace\": \"solo_${id}_change_box\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid DrawEnemyHUDAndHPBar)\", \"post\": \"solo_${id}_enemy_hud\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid ItemUseBall)\", \"replace\": \"solo_${id}_ball\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid IsSpriteOrSignInFrontOfPlayer)\", \"post\": \"solo_${id}_front\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid ReadTrainer)\", \"post\": \"solo_${id}_trainer_read\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid PrintEndBattleText)\", \"replace\": \"solo_${id}_victory\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid FadeOutAudio)\", \"replace\": \"solo_${id}_sound_fade\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid RunPaletteCommand)\", \"replace\": \"solo_${id}_palette_cmd\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid IsItemInBag)\", \"replace\": \"solo_${id}_item_in_bag\", \"entry_contract\": \"return-stack\" }$(music_bindings), { \"function\": \"$(fid DelayFrame)\", \"post\": \"solo_${id}_frame\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid CopyVideoData)\", \"pre\": \"solo_${id}_video_pre\", \"post\": \"solo_${id}_video_post\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid LoadCurrentMapView)\", \"post\": \"solo_${id}_map_view\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid ReloadMapData)\", \"post\": \"solo_${id}_tileset_loaded\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid ReloadTilesetTilePatterns)\", \"post\": \"solo_${id}_tileset_loaded\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid LoadTileBlockMap)\", \"post\": \"solo_${id}_block_map\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid CheckForTilePairCollisions2)\", \"pre\": \"solo_${id}_pair_pre\", \"post\": \"solo_${id}_pair_post\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid CheckForJumpingAndTilePairCollisions)\", \"pre\": \"solo_${id}_pair_pre\", \"post\": \"solo_${id}_pair_post\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid GetTileAndCoordsInFrontOfPlayer)\", \"post\": \"solo_${id}_front_tile\", \"entry_contract\": \"return-stack\" }, { \"function\": \"$(fid LoadGBPal)\", \"post\": \"solo_${id}_gbpal\", \"entry_contract\": \"return-stack\" }"
        cat > "$pkg/manifest.json" <<EOF
{
  "schema": "gbrecomp.native-patch",
  "version": 1,
  "patch_id": "gbsololegacy.$id",
  "rom": { "sha256": "$(sha256sum "$rom" | cut -d' ' -f1)", "size": $(stat -c %s "$rom") },
  "sources": ["${id}_patch.c"],
  "bindings": [
    { "function": "$(fid "${DESKFN[$id]}")", "replace": "solo_${id}_cable_club", "entry_contract": "return-stack" },
    { "function": "$(fid "${INTROFN[$id]}")", "replace": "solo_${id}_play_intro", "entry_contract": "return-stack" }$extra
  ]
}
EOF
        # ChangeBox n'est atteint que par farcall, ItemUseBall / PokeBallEffect que par
        # une table de sauts (jp hl) : on les déclare comme points d'entrée
        entries=(PokeBallEffect)
        [[ "$id" == red || "$id" == blue || "$id" == yellow ]] && entries=(ChangeBox ItemUseBall)
        for e in "${entries[@]}"; do
            v=$(grep -E "^[0-9a-f]{2}:[0-9a-f]{4} $e\$" "$sym" | head -1 | cut -d' ' -f1)
            args+=(--add-entry-point "0x${v%%:*}:${v##*:}")
        done
        args+=(--native-patch "$pkg/manifest.json" --symbols "$sym")
        stamp_src+=" $(sha1sum "$pkg/manifest.json" "$pkg/${id}_patch.c" "$sym" | cut -d' ' -f1)"
        stamp_src+=" entries:${entries[*]}" # un point d'entrée en plus => retraduction
    fi

    if [[ "$(cat "$GEN/$id/.stamp" 2>/dev/null)" != "$stamp_src" ]]; then
        printf "   %-8s ... " "$id"
        t0=$SECONDS
        rm -rf "$GEN/$id"
        if ! "$GBRECOMP" "$rom" -o "$GEN/$id" "${args[@]}" > "$ROOT/build/gen-$id.log" 2>&1; then
            grep -v '^\[\(ERROR\|ANALYSIS\)\]' "$ROOT/build/gen-$id.log" | tail -20
            echo "La recompilation de $id a échoué (voir build/gen-$id.log)"
            exit 1
        fi
        # On compile le runtime une seule fois depuis third_party.
        rm -rf "$GEN/$id/runtime" "$GEN/$id/CMakeLists.txt"
        echo "$stamp_src" > "$GEN/$id/.stamp"
        echo "ok ($((SECONDS - t0)) s)"
    else
        printf "   %-8s ... déjà traduit\n" "$id"
    fi
done

# --- Compilation ------------------------------------------------------------
step 5 "Compilation du C en programme natif (la partie la plus longue)"
BUILD="$ROOT/build/cmake"
GAMES_LIST="$(IFS=';'; echo "${GAMES[*]}")"
configure_main() {
    cmake -G Ninja -S "$ROOT/src" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release \
        -DSOLO_GEN_DIR="$GEN" -DSOLO_GAMES="$GAMES_LIST" -DGBRT_DIR="$GBR/runtime" >/dev/null
}
if ! configure_main 2>/dev/null; then
    echo "   ancienne configuration détectée, reconfiguration"
    rm -rf "$BUILD"
    configure_main
fi
# Nombre de compilations en parallèle limité par la mémoire : chaque fichier
# généré inclut des en-têtes de 8 à 16 Mo, et clang peut alors dépasser 1 Go
# par fichier. Sans limite (ninja : cœurs + 2), un PC de 8-16 Go sature et
# clang est tué. GBSOLO_JOBS=<n> force une valeur.
compile_jobs() {
    local cpus mem_kb jobs
    cpus=$(nproc 2>/dev/null || echo 4)
    mem_kb=$(awk '/^MemTotal:/ { print $2; exit }' /proc/meminfo 2>/dev/null || true)
    if [[ -n "$mem_kb" ]]; then
        # 3 Go laissés au système, puis 1,5 Go par compilation
        jobs=$(( (mem_kb / 1024 - 3072) / 1536 ))
    else
        jobs=$cpus
    fi
    (( jobs > cpus )) && jobs=$cpus
    (( jobs < 1 )) && jobs=1
    echo "${GBSOLO_JOBS:-$jobs}"
}
# Une seule ligne de progression ; les erreurs éventuelles restent affichées.
# (installeur : GBSOLO_PROGRESS_LINES=1, une ligne par pourcent)
run_ninja() {
    NINJA_STATUS="@@ %p (%f/%t) @@ " ninja -C "$BUILD" -j "$1" 2>&1 | awk -v lines="${GBSOLO_PROGRESS_LINES:-0}" '
        /^@@/ { split($0, a, "@@"); p = a[2] + 0
                if (lines == 1) { if (p != last) { printf "   progression : %s\n", a[2]; last = p } }
                else printf "\r   progression : %s   ", a[2]
                fflush(); next }
        /^ninja: (Entering|no work)/ { next }
        { print }'
    return "${PIPESTATUS[0]}"
}
JOBS=$(compile_jobs)
echo "   $JOBS compilation(s) en parallèle"
set +e
run_ninja "$JOBS"
status=$?
if [[ $status -ne 0 && $JOBS -gt 1 ]]; then
    # Souvent un manque de mémoire : on reprend là où ça s'est arrêté, moins vite.
    JOBS=$(( JOBS / 2 ))
    echo ""
    echo "   échec, nouvel essai avec $JOBS compilation(s) en parallèle"
    run_ninja "$JOBS"
    status=$?
fi
set -e
echo ""
[[ $status -eq 0 ]] || { echo "La compilation a échoué."; exit 1; }

# --- 3e génération (GBA) : gba-recomp ----------------------------------------
step 6 "3e génération : traduction des jeux GBA (gba-recomp, ~1 min 30 par jeu)"
declare -A GBA_VERIFIED=(
    [5b64eacf892920518db4ec664e62a086dd5f5bc8]=ruby
    [3ccbbd45f8553c36463f13b938e833f652b793e4]=sapphire
    [f3ae088181bf583e55daf962a92bb46f4f1d07b7]=emerald
    [41cb23d8dccc8ebd7c649cd8fbb58eeace6e2fdc]=firered
    [574fa542ffebb14be69902d1d36f1ec0a4afd71e]=leafgreen
)
GBA_DIST="$DIST/gba"
GBA_ROMS=()
shopt -s nullglob nocaseglob
for rom in "$ROOT"/Roms/*.gba; do
    sha=$(sha1sum "$rom" | cut -d' ' -f1)
    id="${GBA_VERIFIED[$sha]:-}"
    if [[ -z "$id" ]]; then
        code=$(dd if="$rom" bs=1 skip=$((0xAC)) count=4 2>/dev/null | tr -cd 'A-Z')
        case "$code" in
            AXV?) id=ruby ;; AXP?) id=sapphire ;; BPE?) id=emerald ;;
            BPR?) id=firered ;; BPG?) id=leafgreen ;;
            *) echo "   ignorée : $(basename "$rom") [$code]"; continue ;;
        esac
    fi
    GBA_ROMS+=("$id=$rom")
done
shopt -u nullglob nocaseglob
[[ $GEN1 -eq 1 ]] && { GBA_ROMS=(); echo "   ignorée (--gen1)"; }
if [[ ${#GBA_ROMS[@]} -eq 0 ]]; then
    echo "   aucune ROM GBA dans Roms/"
elif ! command -v cargo >/dev/null; then
    echo "   Rust (cargo) introuvable : la 3e génération est ignorée."
    echo "   Installe Rust depuis https://rustup.rs puis relance le build."
else
    GBAR="$ROOT/third_party/gba-recomp"
    if ! grep -q "GBA_RECOMP_CACHE" "$GBAR/crates/recomp/src/main.rs"; then
        echo "   application de patches/gba-recomp.patch"
        # Dossier réutilisé : une ancienne version a pu laisser les fichiers
        # que le patch crée (ex. solo_trade.rs), ce qui bloque git apply.
        awk '/^--- \/dev\/null/{getline; sub(/^\+\+\+ b\//,""); print}' "$ROOT/patches/gba-recomp.patch" |
            while read -r f; do [[ -z "$f" ]] || rm -f "${GBAR:?}/${f:?}"; done
        # --ignore-whitespace : sous Windows les sources Rust du sous-module
        # peuvent être en CRLF alors que le patch est en LF.
        (cd "$GBAR" && git apply --whitespace=nowarn --ignore-whitespace "$ROOT/patches/gba-recomp.patch")
    fi
    # Rust : la cible windows-gnu se lie avec llvm-mingw (toolchain/gcc-compat),
    # sans Visual Studio. rustup installe par défaut la version MSVC, qui exige
    # Visual Studio : on installe la version gnu à côté si elle manque.
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*)
            RUST_GNU=stable-x86_64-pc-windows-gnu
            if command -v rustup >/dev/null; then
                if ! rustup run "$RUST_GNU" rustc -V >/dev/null 2>&1; then
                    echo "   installation de Rust (version windows-gnu, ~300 Mo, une seule fois)"
                    rustup toolchain install "$RUST_GNU" --profile minimal >/dev/null 2>&1 ||
                        echo "   échec : on garde la version de Rust déjà installée"
                fi
                rustup run "$RUST_GNU" rustc -V >/dev/null 2>&1 && export RUSTUP_TOOLCHAIN="$RUST_GNU"
            fi
            ;;
    esac
    # Avec Rust MSVC (si la version gnu n'a pas pu être installée), CC=clang
    # (llvm-mingw) fait échouer les scripts de build C (libsqlite3-sys :
    # stdlib.h introuvable) : on retire CC/CXX pour que cc-rs trouve cl.exe.
    CARGO_ENV=()
    [[ "$(rustc -vV 2>/dev/null | sed -n 's/^host: //p')" == *-msvc ]] && CARGO_ENV=(-u CC -u CXX)
    echo "   compilation de gba-recomp (Rust, ~5 min la première fois)"
    export CARGO_TARGET_DIR="$ROOT/build/cargo"
    export CARGO_ENCODED_RUSTFLAGS="$(printf -- '-L\x1fnative=%s' "$(cygpath -w "$ROOT/toolchain/gcc-compat" 2>/dev/null || echo "$ROOT/toolchain/gcc-compat")")"
    # Profil « dist » de gba-recomp : comme release, sans les infos de débogage
    # (recomp.exe : ~100 Mo avec, beaucoup moins sans).
    (cd "$GBAR" && env "${CARGO_ENV[@]}" cargo build --profile dist -p recomp --quiet)
    mkdir -p "$GBA_DIST" "$DIST/saves"
    cp "$CARGO_TARGET_DIR/dist/recomp.exe" "$GBA_DIST/" 2>/dev/null || cp "$CARGO_TARGET_DIR/dist/recomp" "$GBA_DIST/"
    # lecteur GBA intégré (PC avec shader) : même cœur que l'APK
    if [[ -f "$CARGO_TARGET_DIR/dist/recomp.exe" ]]; then
        (cd "$ROOT/src/gba_android" && CARGO_TARGET_DIR="$ROOT/build/cargo-gbasolo" env "${CARGO_ENV[@]}" cargo build --release --quiet) &&
            cp "$ROOT/build/cargo-gbasolo/release/gbasolo.dll" "$GBA_DIST/" ||
            echo "   gbasolo.dll non compilé (lecteur intégré du mode shader inchangé)"
    fi
    export GBA_RECOMP_CACHE="$GBA_DIST/cache"
    for entry in "${GBA_ROMS[@]}"; do
        id="${entry%%=*}"; rom="${entry#*=}"
        # La sauvegarde se crée à côté de la ROM : on la place dans saves/.
        dst="$DIST/saves/$id.gba"
        cmp -s "$rom" "$dst" 2>/dev/null || cp "$rom" "$dst"
        printf "   %-9s ... " "$id"
        t0=$SECONDS
        if "$GBA_DIST/recomp" prepare "$dst" > "$ROOT/build/gba-$id.log" 2>&1; then
            echo "ok ($((SECONDS - t0)) s)"
        else
            echo "ÉCHEC (voir build/gba-$id.log)"; exit 1
        fi
    done
fi

# --- Distribution locale ----------------------------------------------------
mkdir -p "$DIST/saves"
# Ancien nom du projet : on COPIE les sauvegardes (jamais de déplacement).
OLD_SAVES="$ROOT/dist/PokemonSolo/saves"
if [[ -d "$OLD_SAVES" ]] && ! ls "$DIST/saves"/*.sav >/dev/null 2>&1; then
    cp -rn "$OLD_SAVES/." "$DIST/saves/"
    echo "   sauvegardes copiées depuis dist/PokemonSolo/saves"
fi
# programme nommé avec la version (GBSoloLegacy-v1.0.4.exe) ; les anciens sont retirés
if [[ -f "$BUILD/GBSoloLegacy.exe" ]]; then
    for old in "$DIST"/GBSoloLegacy*.exe; do
        [[ -f "$old" && "$old" != "$DIST/GBSoloLegacy-v$VERSION.exe" ]] && rm -f "$old"
    done
    cp "$BUILD/GBSoloLegacy.exe" "$DIST/GBSoloLegacy-v$VERSION.exe"
else
    cp "$BUILD/GBSoloLegacy" "$DIST/GBSoloLegacy-v$VERSION"
fi
mkdir -p "$DIST/ui" && cp "$ROOT/assets/launcher/"*.ttf "$ROOT/assets/launcher/OFL.txt" "$DIST/ui/"   # police Montserrat (OFL)
if [[ -n "${CMAKE_PREFIX_PATH:-}" && -f "$CMAKE_PREFIX_PATH/bin/SDL2.dll" ]]; then
    cp "$CMAKE_PREFIX_PATH/bin/SDL2.dll" "$DIST/"
fi

# --- Shaders RetroArch (libretro/glsl-shaders) ---------------------------------
# Téléchargés une fois (~27 Mo) dans dist/GBSoloLegacy/shaders ; on peut y
# ajouter ses propres presets .glslp. Chaque shader garde sa licence (voir
# l'en-tête de chaque fichier).
step 7 "Shaders RetroArch (Options > Shader)"
GLSL_REV=a35069864b4bf30f8c8e740d57206543fb7e745e
if [[ "$(cat "$DIST/shaders/.revision" 2>/dev/null)" != "$GLSL_REV" ]]; then
    echo "   téléchargement de libretro/glsl-shaders (~27 Mo)"
    mkdir -p "$ROOT/build/_dl"
    zip="$ROOT/build/_dl/glsl-shaders-$GLSL_REV.zip"
    [[ -f "$zip" ]] || curl -fsSL --retry 3 -o "$zip" "https://github.com/libretro/glsl-shaders/archive/$GLSL_REV.zip"
    rm -rf "$ROOT/build/_dl/glsl" && mkdir -p "$ROOT/build/_dl/glsl"
    # Git Bash n'a pas unzip : repli sur le bsdtar de Windows (System32\tar.exe), qui lit les .zip
    if command -v unzip >/dev/null 2>&1; then
        unzip -q "$zip" -d "$ROOT/build/_dl/glsl"
    else
        "${SYSTEMROOT:-/c/Windows}/System32/tar.exe" -xf "$zip" -C "$ROOT/build/_dl/glsl"
    fi
    mkdir -p "$DIST/shaders"
    cp -r "$ROOT/build/_dl/glsl/glsl-shaders-$GLSL_REV/." "$DIST/shaders/"
    rm -rf "$DIST/shaders/.github" "$DIST/shaders/Makefile" "$DIST/shaders/configure" "$ROOT/build/_dl/glsl"
    echo "$GLSL_REV" > "$DIST/shaders/.revision"
    echo "   $(find "$DIST/shaders" -name '*.glslp' | wc -l) presets installés"
else
    echo "   déjà installés"
fi
# --- Nettoyage -----------------------------------------------------------------
# Le C généré, les fichiers objets et le compilateur pèsent plusieurs Go et ne
# servent qu'à compiler : seul dist/ est nécessaire pour jouer.
if [[ $KEEP -eq 0 ]]; then
    echo ""
    echo "Nettoyage des fichiers intermédiaires (build/, toolchain/)..."
    rm -rf "$ROOT/build" "$ROOT/toolchain" "$GBR/build"
fi

echo ""
echo "Terminé en $(( (SECONDS - START) / 60 )) min $(( (SECONDS - START) % 60 )) s."
echo "Jeu prêt : $DIST ($(du -sh "$DIST" | cut -f1))"
