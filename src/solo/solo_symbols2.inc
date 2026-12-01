/* Généré par scripts/gen_solo_symbols.sh — ne pas modifier à la main. */
#ifdef SOLO_SYMBOL_FIELDS
SoloFar SetBitsForLinkTradeRequest;
SoloFar SplashScreen;
SoloFar TradeAnimation;
SoloFar SelectMonFromParty;
SoloFar RemoveMonFromPartyOrBox;
SoloFar SaveWithText;
SoloFar BaseData;
SoloFar TimeCapsule_CatchRateItems;
SoloFar PokemonNames;
SoloFar MomPhoneLectureScript;
SoloFar ElmPhoneCallerScript;
SoloFar PokeBallEffect;
SoloFar EvosAttacksPointers;
SoloFar Moves;
uint16_t PrintText;
uint16_t YesNoBox;
uint16_t WaitButton;
uint16_t PlayMonCry;
uint16_t DelayFrame;
uint16_t wScriptPos;
uint16_t wCurPartyMon;
uint16_t wPokemonWithdrawDepositParameter;
uint16_t wOTPartyMons;
uint16_t wOTPartyMonNicknames;
uint16_t wWinTextPointer;
uint16_t wPartyCount;
uint16_t wPartySpecies;
uint16_t wPartyMons;
uint16_t wPartyMonOTs;
uint16_t wPartyMonNicknames;
uint16_t wPokedexCaught;
uint16_t wPokedexSeen;
uint16_t wPlayerName;
uint16_t wPlayerID;
uint16_t wPlayerData;
uint16_t wPokemonData;
uint16_t wPlayerTrademonSpecies;
uint16_t wPlayerTrademonSenderName;
uint16_t wPlayerTrademonOTName;
uint16_t wPlayerTrademonDVs;
uint16_t wPlayerTrademonID;
uint16_t wOTTrademonSpecies;
uint16_t wOTTrademonSenderName;
uint16_t wOTTrademonOTName;
uint16_t wOTTrademonDVs;
uint16_t wOTTrademonID;
uint16_t sGameData;
uint16_t sGameDataEnd;
uint16_t sChecksum;
uint16_t sPlayerData;
uint16_t sPokemonData;
uint16_t wGameTimeHours;
uint16_t wGameTimeMinutes;
uint16_t wJohtoBadges;
uint16_t wKantoBadges;
uint16_t wBattleMode;
uint16_t wBattleType;
uint16_t wLinkMode;
uint16_t wEnemyMonSpecies;
uint16_t wEnemyMonDVs;
uint16_t wEnemyMonLevel;
uint16_t wEnemyMonHP;
uint16_t wEnemyMonMaxHP;
uint16_t wBaseStats;
uint16_t wCurMapObjectEventCount;
uint16_t wMap1Object;
uint16_t wMapGroup;
uint16_t wMapNumber;
uint16_t wEventFlags;
uint16_t wCallerContact;
uint16_t wSpecialPhoneCallID;
uint16_t wCurBox;
uint16_t wBoxNames;
uint16_t sBox;
uint16_t sBox1;
uint16_t sBox8;
uint16_t wTilemap;
uint16_t wTempEnemyMonSpecies;
uint16_t DoItemEffect;
uint16_t FarCall_hl;
uint16_t wOTPartyCount;
uint16_t wOTPartySpecies;
uint16_t wEnemyTrainerBaseReward;
uint16_t wBattleReward;
uint16_t wCurPartyLevel;
uint16_t wOtherTrainerClass;
uint16_t wMapScriptsBank;
uint16_t wMapEventsPointer;
#else
    /* gold (pokegold.sym) */
    {
        .SetBitsForLinkTradeRequest = {0x0a, 0x5b22},
        .SplashScreen = {0x39, 0x49a8},
        .TradeAnimation = {0x0a, 0x4dea},
        .SelectMonFromParty = {0x14, 0x4000},
        .RemoveMonFromPartyOrBox = {0x03, 0x603f},
        .SaveWithText = {0x05, 0x4c81},
        .BaseData = {0x14, 0x5b0b},
        .TimeCapsule_CatchRateItems = {0x0a, 0x46d6},
        .PokemonNames = {0x6c, 0x4b74},
        .MomPhoneLectureScript = {0x41, 0x4124},
        .ElmPhoneCallerScript = {0x41, 0x41e1},
        .PokeBallEffect = {0x03, 0x6926},
        .EvosAttacksPointers = {0x10, 0x67bd},
        .Moves = {0x10, 0x5afe},
        .PrintText = 0x0f5e,
        .YesNoBox = 0x1c41,
        .WaitButton = 0x09f7,
        .PlayMonCry = 0x39f9,
        .DelayFrame = 0x032e,
        .wScriptPos = 0xd161,
        .wCurPartyMon = 0xd005,
        .wPokemonWithdrawDepositParameter = 0xd008,
        .wOTPartyMons = 0xdd5d,
        .wOTPartyMonNicknames = 0xdebf,
        .wWinTextPointer = 0xcf32,
        .wPartyCount = 0xda22,
        .wPartySpecies = 0xda23,
        .wPartyMons = 0xda2a,
        .wPartyMonOTs = 0xdb4a,
        .wPartyMonNicknames = 0xdb8c,
        .wPokedexCaught = 0xdbe4,
        .wPokedexSeen = 0xdc04,
        .wPlayerName = 0xd1a3,
        .wPlayerID = 0xd1a1,
        .wPlayerData = 0xd1a1,
        .wPokemonData = 0xda22,
        .wPlayerTrademonSpecies = 0xc5d0,
        .wPlayerTrademonSenderName = 0xc5e7,
        .wPlayerTrademonOTName = 0xc5f2,
        .wPlayerTrademonDVs = 0xc5fd,
        .wPlayerTrademonID = 0xc5ff,
        .wOTTrademonSpecies = 0xc601,
        .wOTTrademonSenderName = 0xc618,
        .wOTTrademonOTName = 0xc623,
        .wOTTrademonDVs = 0xc62e,
        .wOTTrademonID = 0xc630,
        .sGameData = 0xa009,
        .sGameDataEnd = 0xad69,
        .sChecksum = 0xad69,
        .sPlayerData = 0xa009,
        .sPokemonData = 0xa88a,
        .wGameTimeHours = 0xd1eb,
        .wGameTimeMinutes = 0xd1ed,
        .wJohtoBadges = 0xd57c,
        .wKantoBadges = 0xd57d,
        .wBattleMode = 0xd116,
        .wBattleType = 0xd119,
        .wLinkMode = 0xd042,
        .wEnemyMonSpecies = 0xd0ef,
        .wEnemyMonDVs = 0xd0f5,
        .wEnemyMonLevel = 0xd0fc,
        .wEnemyMonHP = 0xd0ff,
        .wEnemyMonMaxHP = 0xd101,
        .wBaseStats = 0xd121,
        .wCurMapObjectEventCount = 0xd94e,
        .wMap1Object = 0xd455,
        .wMapGroup = 0xda00,
        .wMapNumber = 0xda01,
        .wEventFlags = 0xd7b7,
        .wCallerContact = 0xcf2a,
        .wSpecialPhoneCallID = 0xd97b,
        .wCurBox = 0xd8bc,
        .wBoxNames = 0xd8bf,
        .sBox = 0xad6c,
        .sBox1 = 0xa000,
        .sBox8 = 0xa000,
        .wTilemap = 0xc3a0,
        .wTempEnemyMonSpecies = 0xd0ed,
        .DoItemEffect = 0x3055,
        .FarCall_hl = 0x2e27,
        .wOTPartyCount = 0xdd55,
        .wOTPartySpecies = 0xdd56,
        .wEnemyTrainerBaseReward = 0xcb30,
        .wBattleReward = 0xcb64,
        .wCurPartyLevel = 0xd040,
        .wOtherTrainerClass = 0xd118,
        .wMapScriptsBank = 0xd08c,
        .wMapEventsPointer = 0xd08f,
    },
    /* silver (pokesilver.sym) */
    {
        .SetBitsForLinkTradeRequest = {0x0a, 0x5b22},
        .SplashScreen = {0x39, 0x47f0},
        .TradeAnimation = {0x0a, 0x4dea},
        .SelectMonFromParty = {0x14, 0x4000},
        .RemoveMonFromPartyOrBox = {0x03, 0x603d},
        .SaveWithText = {0x05, 0x4c81},
        .BaseData = {0x14, 0x5b0b},
        .TimeCapsule_CatchRateItems = {0x0a, 0x46d6},
        .PokemonNames = {0x6c, 0x4b74},
        .MomPhoneLectureScript = {0x41, 0x4124},
        .ElmPhoneCallerScript = {0x41, 0x41e1},
        .PokeBallEffect = {0x03, 0x6924},
        .EvosAttacksPointers = {0x10, 0x67bd},
        .Moves = {0x10, 0x5afe},
        .PrintText = 0x0f5e,
        .YesNoBox = 0x1c41,
        .WaitButton = 0x09f7,
        .PlayMonCry = 0x39f9,
        .DelayFrame = 0x032e,
        .wScriptPos = 0xd161,
        .wCurPartyMon = 0xd005,
        .wPokemonWithdrawDepositParameter = 0xd008,
        .wOTPartyMons = 0xdd5d,
        .wOTPartyMonNicknames = 0xdebf,
        .wWinTextPointer = 0xcf32,
        .wPartyCount = 0xda22,
        .wPartySpecies = 0xda23,
        .wPartyMons = 0xda2a,
        .wPartyMonOTs = 0xdb4a,
        .wPartyMonNicknames = 0xdb8c,
        .wPokedexCaught = 0xdbe4,
        .wPokedexSeen = 0xdc04,
        .wPlayerName = 0xd1a3,
        .wPlayerID = 0xd1a1,
        .wPlayerData = 0xd1a1,
        .wPokemonData = 0xda22,
        .wPlayerTrademonSpecies = 0xc5d0,
        .wPlayerTrademonSenderName = 0xc5e7,
        .wPlayerTrademonOTName = 0xc5f2,
        .wPlayerTrademonDVs = 0xc5fd,
        .wPlayerTrademonID = 0xc5ff,
        .wOTTrademonSpecies = 0xc601,
        .wOTTrademonSenderName = 0xc618,
        .wOTTrademonOTName = 0xc623,
        .wOTTrademonDVs = 0xc62e,
        .wOTTrademonID = 0xc630,
        .sGameData = 0xa009,
        .sGameDataEnd = 0xad69,
        .sChecksum = 0xad69,
        .sPlayerData = 0xa009,
        .sPokemonData = 0xa88a,
        .wGameTimeHours = 0xd1eb,
        .wGameTimeMinutes = 0xd1ed,
        .wJohtoBadges = 0xd57c,
        .wKantoBadges = 0xd57d,
        .wBattleMode = 0xd116,
        .wBattleType = 0xd119,
        .wLinkMode = 0xd042,
        .wEnemyMonSpecies = 0xd0ef,
        .wEnemyMonDVs = 0xd0f5,
        .wEnemyMonLevel = 0xd0fc,
        .wEnemyMonHP = 0xd0ff,
        .wEnemyMonMaxHP = 0xd101,
        .wBaseStats = 0xd121,
        .wCurMapObjectEventCount = 0xd94e,
        .wMap1Object = 0xd455,
        .wMapGroup = 0xda00,
        .wMapNumber = 0xda01,
        .wEventFlags = 0xd7b7,
        .wCallerContact = 0xcf2a,
        .wSpecialPhoneCallID = 0xd97b,
        .wCurBox = 0xd8bc,
        .wBoxNames = 0xd8bf,
        .sBox = 0xad6c,
        .sBox1 = 0xa000,
        .sBox8 = 0xa000,
        .wTilemap = 0xc3a0,
        .wTempEnemyMonSpecies = 0xd0ed,
        .DoItemEffect = 0x3055,
        .FarCall_hl = 0x2e27,
        .wOTPartyCount = 0xdd55,
        .wOTPartySpecies = 0xdd56,
        .wEnemyTrainerBaseReward = 0xcb30,
        .wBattleReward = 0xcb64,
        .wCurPartyLevel = 0xd040,
        .wOtherTrainerClass = 0xd118,
        .wMapScriptsBank = 0xd08c,
        .wMapEventsPointer = 0xd08f,
    },
    /* crystal (pokecrystal.sym) */
    {
        .SetBitsForLinkTradeRequest = {0x0a, 0x5ce8},
        .SplashScreen = {0x39, 0x4579},
        .TradeAnimation = {0x0a, 0x4f24},
        .SelectMonFromParty = {0x14, 0x4000},
        .RemoveMonFromPartyOrBox = {0x03, 0x6039},
        .SaveWithText = {0x05, 0x4be3},
        .BaseData = {0x14, 0x5424},
        .TimeCapsule_CatchRateItems = {0x0a, 0x4785},
        .PokemonNames = {0x14, 0x7384},
        .MomPhoneLectureScript = {0x2f, 0x4fb1},
        .ElmPhoneCallerScript = {0x2f, 0x5081},
        .PokeBallEffect = {0x03, 0x68a2},
        .EvosAttacksPointers = {0x10, 0x65b1},
        .Moves = {0x10, 0x5afb},
        .PrintText = 0x1057,
        .YesNoBox = 0x1dcf,
        .WaitButton = 0x0a46,
        .PlayMonCry = 0x37ce,
        .DelayFrame = 0x045a,
        .wScriptPos = 0xd43a,
        .wCurPartyMon = 0xd109,
        .wPokemonWithdrawDepositParameter = 0xd10b,
        .wOTPartyMons = 0xd288,
        .wOTPartyMonNicknames = 0xd3ea,
        .wWinTextPointer = 0xd047,
        .wPartyCount = 0xdcd7,
        .wPartySpecies = 0xdcd8,
        .wPartyMons = 0xdcdf,
        .wPartyMonOTs = 0xddff,
        .wPartyMonNicknames = 0xde41,
        .wPokedexCaught = 0xde99,
        .wPokedexSeen = 0xdeb9,
        .wPlayerName = 0xd47d,
        .wPlayerID = 0xd47b,
        .wPlayerData = 0xd47b,
        .wPokemonData = 0xdcd7,
        .wPlayerTrademonSpecies = 0xc6d0,
        .wPlayerTrademonSenderName = 0xc6e7,
        .wPlayerTrademonOTName = 0xc6f2,
        .wPlayerTrademonDVs = 0xc6fd,
        .wPlayerTrademonID = 0xc6ff,
        .wOTTrademonSpecies = 0xc702,
        .wOTTrademonSenderName = 0xc719,
        .wOTTrademonOTName = 0xc724,
        .wOTTrademonDVs = 0xc72f,
        .wOTTrademonID = 0xc731,
        .sGameData = 0xa009,
        .sGameDataEnd = 0xab83,
        .sChecksum = 0xad0d,
        .sPlayerData = 0xa009,
        .sPokemonData = 0xa865,
        .wGameTimeHours = 0xd4c4,
        .wGameTimeMinutes = 0xd4c6,
        .wJohtoBadges = 0xd857,
        .wKantoBadges = 0xd858,
        .wBattleMode = 0xd22d,
        .wBattleType = 0xd230,
        .wLinkMode = 0xc2dc,
        .wEnemyMonSpecies = 0xd206,
        .wEnemyMonDVs = 0xd20c,
        .wEnemyMonLevel = 0xd213,
        .wEnemyMonHP = 0xd216,
        .wEnemyMonMaxHP = 0xd218,
        .wBaseStats = 0xd237,
        .wCurMapObjectEventCount = 0xdc04,
        .wMap1Object = 0xd72e,
        .wMapGroup = 0xdcb5,
        .wMapNumber = 0xdcb6,
        .wEventFlags = 0xda72,
        .wCallerContact = 0xd03f,
        .wSpecialPhoneCallID = 0xdc31,
        .wCurBox = 0xdb72,
        .wBoxNames = 0xdb75,
        .sBox = 0xad10,
        .sBox1 = 0xa000,
        .sBox8 = 0xa000,
        .wTilemap = 0xc4a0,
        .wTempEnemyMonSpecies = 0xd204,
        .DoItemEffect = 0x2f3f,
        .FarCall_hl = 0x2d63,
        .wOTPartyCount = 0xd280,
        .wOTPartySpecies = 0xd281,
        .wEnemyTrainerBaseReward = 0xc652,
        .wBattleReward = 0xc686,
        .wCurPartyLevel = 0xd143,
        .wOtherTrainerClass = 0xd22f,
        .wMapScriptsBank = 0xd1a3,
        .wMapEventsPointer = 0xd1a6,
    },
#endif
