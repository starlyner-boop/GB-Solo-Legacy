# GB Solo Legacy

> 3e génération : Rubis, Saphir, Émeraude, Rouge Feu et Vert Feuille (GBA) sont
> recompilés au build avec [gba-recomp](https://github.com/JRickey/gba-recomp)
> (Rust requis, https://rustup.rs) et se lancent depuis le même lanceur, chacun
> dans sa fenêtre. Pas encore d'échange pour la 3e génération.

Recompilation native de Pokémon **Rouge**, **Bleu**, **Jaune**, **Or**, **Argent** et **Cristal** dans un seul
programme, avec un lanceur qui permet de choisir sa version. Toutes les parties
partagent un même dossier de sauvegardes, et peuvent s'échanger des Pokémon
via le PNJ du Centre Pokémon et l'**Exchange Room** du lanceur.

> Aucune ROM n'est fournie. Chacun apporte sa propre copie dans `Roms/`.
> Les dossiers `build/` et `dist/` contiennent du code dérivé des ROMs : ils ne
> doivent jamais être partagés.

## Comment ça marche

```
Roms/*.gb(c) ──► identification (SHA-1 / en-tête) ──► build/roms/{red,blue,yellow}
             ──► gbrecomp, un jeu à la fois, avec les symboles pret et le
                 patch natif d'échange ──► build/gen/<jeu> (C généré, préfixé)
             ──► src/ (lanceur, Exchange Room, logique d'échange) + runtime
             ──► clang + SDL2 ──► dist/GBSoloLegacy/GBSoloLegacy.exe
```

Le code des jeux est traduit statiquement de l'assembleur Game Boy (LR35902)
vers du C, puis compilé en natif. Le runtime de gb-recompiled fournit l'image,
le son, les manettes et les sauvegardes batterie.

Nos modifications de gb-recompiled (paliers de vitesse, sortie programmée,
option `--prefixed-symbols`) sont dans `patches/gb-recompiled.patch`, appliqué
automatiquement par le build. Les symboles des jeux viennent des désassemblages
pret (`third_party/pret/*.sym`).

## Versions vérifiées

| Version | Fichier | SHA-1 |
| --- | --- | --- |
| Rouge (USA, Europe) | `.gb` | `ea9bcae617fdf159b045185467ae58b2e4a48b9a` |
| Bleu (USA, Europe) | `.gb` | `d7037c83e1ae5b39bde3c30787637ba1d4c48ce2` |
| Jaune (USA, Europe) | `.gbc` | `cc7d03262ebfaf2f06772c1a480c7d9d5f4a38e1` |
| Or (USA, Europe) | `.gbc` | `d8b8a3600a465308c9953dfa04f0081c05bdcb94` |
| Argent (USA, Europe) | `.gbc` | `49b163f7e57702bc939d642a18f591de55d92dae` |
| Cristal (USA, Europe, rév. 0) | `.gbc` | `f4cd194bdee0d04ca4eac29e09b8e4e9d818c133` |

D'autres langues sont reconnues via l'en-tête de la cartouche et jouables, mais
sans échange : le patch d'échange dépend des adresses exactes de ces ROMs.

## Échanger des Pokémon

1. **Déposer** : en 1re génération, parle au PNJ « Cable Club » (comptoir de
   droite d'un Centre Pokémon) ; en 2e génération, à la réceptionniste du
   **Centre Troc** (1er étage du Centre Pokémon), puis réponds OUI à « Voulez-vous
   échanger ? » (disponible après avoir remis l'Œuf mystère au Prof. Orme). Il propose de garder un Pokémon pour un échange ; choisis-le
   dans ton équipe. Le jeu **sauvegarde aussitôt** (pas de clone possible).
   Une seule fiche par version ; reparler au PNJ permet de reprendre son Pokémon.
2. **Échanger** : dans le lanceur, ouvre l'**Exchange Room**, sélectionne deux
   Pokémon déposés (deux versions différentes) et valide. L'animation d'échange
   originale du jeu se joue, puis tu reviens au lanceur.
3. **Récupérer** : la carte de la version affiche « Échange prêt ». En jeu,
   reparle au PNJ « Cable Club » : il annonce que l'échange est fait et te donne
   le Pokémon (équipe, ou boîte du PC si l'équipe est pleine), puis sauvegarde.
   Si l'équipe ET la boîte sont pleines, il te demande de faire de la place.

**Entre générations** (règles de la Capsule Temporelle) : de la 1re vers la 2e
génération, tout passe (le taux de capture devient l'objet tenu). De la 2e vers
la 1re, seulement les Pokémon n°1 à 151 sans attaque de 2e génération ; l'objet
tenu est perdu. En 2e génération, pas d'Œuf ni de Pokémon portant une Lettre,
et la récupération demande une place libre dans l'équipe.

Le Pokémon reçu garde son dresseur d'origine et son surnom, comme un vrai
échange (bonus d'expérience, et désobéissance sans les badges requis).
L'état des échanges est dans `saves/exchange.dat`.

## Compiler (Windows et Android)

Les outils sont portables, dans `toolchain/` (llvm-mingw, CMake, Ninja, SDL2).
Rien n'est installé sur le système.

1. Mets tes ROMs (.gb, .gbc, .gba) dans un dossier `Roms`.
2. Double-clique sur **`Install.cmd`** : l'installeur propose la version
   **Windows**, l'**APK Android**, ou les deux, et affiche le suivi de la
   compilation (étape en cours, barre de progression, temps écoulé, journal).

Ou depuis PowerShell :

```powershell
.\build.ps1                                          # Windows
.\build.ps1 -Target both -AcceptAndroidLicenses      # Windows + APK Android
```

La version Android télécharge un JDK, le SDK/NDK Android et Gradle portables
dans `toolchain/android` (~2 Go, une seule fois) et demande d'accepter les
[conditions du SDK Android](https://developer.android.com/studio/terms).
L'APK est créé dans `dist\GBSoloLegacy.apk` (téléphones arm64).

La sauvegarde en ligne utilise **ton propre serveur WebDAV** (Nextcloud,
ownCloud, NAS Synology/QNAP, Koofr, Yandex Disk...) : Options > *Cloud saves
(WebDAV)*, saisis l'adresse WebDAV, l'utilisateur et le mot de passe (de
préférence un mot de passe d'application). Les sauvegardes sont rangées dans
un dossier `GBSoloLegacy` et synchronisées entre le PC et le téléphone.

Le build traduit chaque jeu en C puis compile le tout :

- **Durée** : entre 10 et 20 minutes selon la configuration (vraie
  compilation, le processeur tourne à fond).
- **Espace disque** : jusqu'à **4,6 Go** pendant le build. Ils sont nettoyés à
  la fin, et il ne reste que `dist\GBSoloLegacy` (environ 330 Mo). `.\build.ps1
  -Keep` conserve les fichiers intermédiaires.

Puis lancer `dist\GBSoloLegacy\GBSoloLegacy.exe`.

Options utiles :

- `GBSoloLegacy.exe --game red` (ou `blue`, `yellow`) : lance directement une version
- `.\build.ps1 -Clean` : tout recompiler

## Commandes en jeu

| Action | Clavier | Manette Xbox |
| --- | --- | --- |
| Croix directionnelle | Flèches | Croix ou stick gauche |
| A / B | Z / X | B / A (position Game Boy), ou RB / LB |
| Start / Select | Entrée / Retour arrière | Menu / Affichage |
| Accélérer : x1 → x2 → x3 → x5 → x10 | Tab | R2 (RT) |
| Ralentir : x10 → x5 → x3 → x2 → x1 | ² (touche sous Échap) | L2 (LT) |
| Tir automatique A / B (tant que maintenu) | C / V | X / Y |
| Menu (paramètres, retour au lanceur) | Échap ou F10 | Bouton Xbox ou clic stick gauche |

La vitesse en cours s'affiche en haut à droite dès qu'elle dépasse x1. Toutes les
touches sont réassignables dans le menu (Échap).

Les sauvegardes d'état (F5/F8) sont désactivées : recharger un état pourrait
désynchroniser une partie et le fichier des échanges (clones ou Pokémon perdus).
Utilise la sauvegarde normale du jeu.

Les sauvegardes sont dans `dist/GBSoloLegacy/saves/`.

## Shaders et suppression des sauvegardes

- **Shaders RetroArch** : Options > Shader liste les 600+ presets de
  [libretro/glsl-shaders](https://github.com/libretro/glsl-shaders) (CRT,
  écrans LCD de consoles portables, xBR, ScaleFX...), téléchargés par le build.
  Presets multi-passes, textures LUT et paramètres pris en charge. Tu peux
  ajouter tes propres presets `.glslp` dans `dist/GBSoloLegacy/shaders`. Les
  formats Cg et Slang ne sont pas pris en charge.
- **Supprimer une sauvegarde** : ouvre le jeu dans le lanceur, choisis
  *Delete save* et recopie le nom du jeu pour confirmer. Options > *Delete all
  saves* efface toutes les sauvegardes (recopier `DELETE ALL`). Si un serveur
  de sauvegarde est configuré, les copies en ligne sont aussi supprimées.

## Roadmap

1. **Recompilation PC & Android** — PC : fait. Android : à venir.
2. **Échange inter-sauvegardes** via le PNJ du Centre Pokémon
   - dépôt, Exchange Room, animation, récupération (équipe ou PC) : fait
   - notification dans le lanceur quand un Pokémon est disponible : fait
   - évolutions par échange (Kadabra, Machopeur, Gravalanch, Spectrum) : à venir
   - don simple sans contrepartie : à venir

## Licence

Le code original de ce dépôt est sous [licence MIT](LICENSE). Elle ne donne
aucun droit sur les jeux, les ROMs ou les marques. Pokémon est une marque de
Nintendo, Creatures Inc. et GAME FREAK inc. ; les noms des jeux ne servent qu'à
indiquer la compatibilité.
