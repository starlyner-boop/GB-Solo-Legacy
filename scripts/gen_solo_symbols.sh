#!/usr/bin/env bash
# Génère src/solo/solo_symbols.inc à partir des fichiers .sym de pret
# (third_party/pret/*.sym). À relancer uniquement si la liste change.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/src/solo/solo_symbols.inc"

# Fonctions / données en ROM (banque + adresse)
FAR=(CableClubNPC PlayIntro InternalClockTradeAnim PokedexOrder MonsterNames BaseStats ChangeBox ItemUseBall
     UsedCut PrintStrengthText IsSurfingAllowed EvosMovesPointerTable Moves ShowObject
     EvolveMon Music_SafariZone SFX_Headers_1 SFX_Get_Item2_1 _IsEvolvingText _EvolvedText _IntoText
     AnimateHealingMachine HealParty SpriteSheetPointerTable EmotionBubble)
# Routines de la banque 0 et variables WRAM/HRAM (adresse seule)
NEAR=(Bankswitch PrintText DisplayPartyMenu YesNoChoice RemovePokemon
      GBPalWhiteOutWithDelay3 RestoreScreenTilesAndReloadTilePatterns LoadGBPal
      SaveScreenTilesToBuffer2 AfterDisplayingTextID PlayCry DelayFrame
      LoadFontTilePatterns LoadTextBoxTilePatterns LoadHpBarAndStatusTilePatterns
      GBPalNormal
      wPartyCount wPartySpecies wPartyMons wPartyMonOT wPartyMonNicks
      wBoxDataStart wBoxSpecies wBoxMons wBoxMonOT wBoxMonNicks wBoxDataEnd
      wWhichPokemon wRemoveMonFromBox wPartyMenuTypeOrMessageID
      wUpdateSpritesEnabled wMenuItemToSwap wCurrentMenuItem
      wPokedexOwned wPokedexSeen wPlayerName wPlayerID
      wMainDataStart wMainDataEnd wSpriteDataStart wSpriteDataEnd
      wPartyDataStart wPartyDataEnd wCurrentBoxNum wEnemyMons wSaveFileStatus
      wTradedPlayerMonSpecies wTradedEnemyMonSpecies wLinkEnemyTrainerName
      wTradedPlayerMonOT wTradedPlayerMonOTID wTradedEnemyMonOT wTradedEnemyMonOTID
      wDoNotWaitForButtonPressAfterDisplayingText
      hTileAnimations wPlayTimeHours wPlayTimeMinutes wObtainedBadges
      wCurMap wNumSprites wMapSpriteData wMapSpriteExtraData wSpriteStateData1 wSpriteStateData2
      wCurMapTextPtr wEventFlags GivePokemon wStatusFlags4 DisplayTextID wJoyIgnore wStatusFlags5 wCurOpponent
      HandleMenuInput UpdateSprites wTileMap wTopMenuItemY wTopMenuItemX wMaxMenuItem
      wMenuWatchedKeys wLastMenuItem wMenuWatchMovingOutOfBounds hAutoBGTransferEnabled hUILayoutFlags
      wNumSigns wSignTextIDs wPlayerStarter wIsInBattle wEnemyMonSpecies2
      DisplayTextBoxID wTextBoxID wTwoOptionMenuID wBattleType
      CloseTextDisplay UseItem wTileInFrontOfPlayer wCurMapTileset wWalkBikeSurfState wStatusFlags1
      wCurItem wPseudoItemID wActionResultOrTookBattleTurn wCurPartySpecies wNameBuffer hTextID wMiscFlags
      LoadScreenTilesFromBuffer2 wEnemyPartyCount wTrainerBaseMoney wAmountMoneyWon wCurEnemyLevel wTrainerNo
      wEnemyMonOrTrainerClass wGymLeaderNo wToggleableObjectIndex wSpriteIndex wTrainerName
      wNumHoFTeams wToggleableObjectFlags
      PlayMusic PrintText_NoCreatingTextBox ClearScreen ClearSprites DelayFrames GetMonName
      PlaySoundWaitForCurrent WaitForSoundToFinish wEvoOldSpecies wEvoNewSpecies wForceEvolution
      wStringBuffer wNamedObjectIndex CopyData wStatusFlags3 wStatusFlags6
      PlaySound wAudioFadeOutControl wAudioSavedROMBank wAudioROMBank wMapMusicSoundID wLastMusicSoundID wNewSoundID
      wFontLoaded wYCoord wXCoord wTilesetBank wTilesetGfxPtr wWalkCounter
      LoadMapData GBFadeOutToBlack GBFadeInFromBlack
      MoveSprite wNumberOfWarps wWarpEntries wOverworldMap wCurrentTileBlockMapViewPointer
      wYBlockCoord wXBlockCoord wEmotionBubbleSpriteIndex wWhichEmotionBubble wLastMap wCurMapWidth
      hWarpDestinationMap wDestinationWarpID wGrassRate wGrassMons wStatusFlags7)

# --- Génération 2 (Or, Argent, Cristal) ------------------------------------
FAR2=(SetBitsForLinkTradeRequest SplashScreen TradeAnimation SelectMonFromParty
      RemoveMonFromPartyOrBox SaveWithText BaseData TimeCapsule_CatchRateItems PokemonNames
      MomPhoneLectureScript ElmPhoneCallerScript PokeBallEffect EvosAttacksPointers Moves
      EvolutionAnimation _EvolvingText _CongratulationsYourPokemonText _EvolvedIntoText)
NEAR2=(PrintText YesNoBox WaitButton PlayMonCry DelayFrame
       wScriptPos wCurPartyMon wPokemonWithdrawDepositParameter wOTPartyMons wOTPartyMonNicknames wWinTextPointer
       wPartyCount wPartySpecies wPartyMons wPartyMonOTs wPartyMonNicknames
       wPokedexCaught wPokedexSeen wPlayerName wPlayerID wPlayerData wPokemonData
       wPlayerTrademonSpecies wPlayerTrademonSenderName wPlayerTrademonOTName
       wPlayerTrademonDVs wPlayerTrademonID
       wOTTrademonSpecies wOTTrademonSenderName wOTTrademonOTName
       wOTTrademonDVs wOTTrademonID
       sGameData sGameDataEnd sChecksum sPlayerData sPokemonData
       wGameTimeHours wGameTimeMinutes wJohtoBadges wKantoBadges
       wBattleMode wBattleType wLinkMode wEnemyMonSpecies wEnemyMonDVs wEnemyMonLevel
       wEnemyMonHP wEnemyMonMaxHP wBaseStats
       wCurMapObjectEventCount wMap1Object wMapGroup wMapNumber wEventFlags
       wCallerContact wSpecialPhoneCallID wCurBox wBoxNames sBox sBox1 sBox8
       wTilemap wTempEnemyMonSpecies DoItemEffect FarCall_hl
       wOTPartyCount wOTPartySpecies wEnemyTrainerBaseReward wBattleReward wCurPartyLevel wOtherTrainerClass
       wMapScriptsBank wMapEventsPointer wUnownDex
       wEvolutionOldSpecies wEvolutionNewSpecies wForceEvolution wStringBuffer1 wStringBuffer2
       wNamedObjectIndex GetPokemonName PrintTextboxText DelayFrames ClearSprites CopyBytes
       PlayMusic PlaySFX WaitSFX
       wOptions wOptionsEnd sOptions sCheckValue1 sCheckValue2 wPlayerDataEnd wCurMapData wCurMapDataEnd
       sCurMapData wPokemonDataEnd wSaveFileExists wRTC wCurDay hHours hMinutes hSeconds sPartyMail
       sPartyMailBackup wStatusFlags2)

# Nom réel d'un symbole quand il diffère selon le jeu.
alias_of() { # $1 = champ, $2 = fichier .sym
    case "$1:$2" in
        SaveWithText:pokecrystal.sym) echo _SavingDontTurnOffThePower ;;
        SaveWithText:*) echo SavingDontTurnOffThePower ;;
        *) echo "$1" ;;
    esac
}

emit() {
    local game="$1" sym="$ROOT/third_party/pret/$2"
    echo "    /* $game ($2) */"
    echo "    {"
    for s in "${FAR[@]}"; do
        v=$(grep -E "^[0-9a-f]{2}:[0-9a-f]{4} $(alias_of "$s" "$2")\$" "$sym" | head -1 | cut -d' ' -f1)
        [[ -n "$v" ]] || { echo "symbole manquant: $s dans $sym" >&2; exit 1; }
        echo "        .$s = {0x${v%%:*}, 0x${v##*:}},"
    done
    for s in "${NEAR[@]}"; do
        v=$(grep -E "^[0-9a-f]{2}:[0-9a-f]{4} $s\$" "$sym" | head -1 | cut -d' ' -f1)
        [[ -n "$v" ]] || { echo "symbole manquant: $s dans $sym" >&2; exit 1; }
        echo "        .$s = 0x${v##*:},"
    done
    echo "    },"
}

{
    echo "/* Généré par scripts/gen_solo_symbols.sh — ne pas modifier à la main. */"
    echo "#ifdef SOLO_SYMBOL_FIELDS"
    for s in "${FAR[@]}"; do echo "SoloFar $s;"; done
    for s in "${NEAR[@]}"; do echo "uint16_t $s;"; done
    echo "#else"
    emit red pokered.sym
    emit blue pokeblue.sym
    emit yellow pokeyellow.sym
    echo "#endif"
} > "$OUT"
echo "écrit : $OUT"

OUT2="$ROOT/src/solo/solo_symbols2.inc"
FAR=("${FAR2[@]}")
NEAR=("${NEAR2[@]}")
{
    echo "/* Généré par scripts/gen_solo_symbols.sh — ne pas modifier à la main. */"
    echo "#ifdef SOLO_SYMBOL_FIELDS"
    for s in "${FAR[@]}"; do echo "SoloFar $s;"; done
    for s in "${NEAR[@]}"; do echo "uint16_t $s;"; done
    echo "#else"
    emit gold pokegold.sym
    emit silver pokesilver.sym
    emit crystal pokecrystal.sym
    echo "#endif"
} > "$OUT2"
echo "écrit : $OUT2"
