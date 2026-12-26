# GB Solo Legacy

Recompilation native des jeux Pokémon des trois premières générations dans un
seul programme pour **Windows et Android**, avec un lanceur, un dossier de
sauvegardes commun et **l'échange de Pokémon entre tes propres sauvegardes** :

- Game Boy / Game Boy Color : **Rouge**, **Bleu**, **Jaune**, **Or**, **Argent**, **Cristal**
- Game Boy Advance : **Rubis**, **Saphir**, **Émeraude**, **Rouge Feu**, **Vert Feuille**

> **Aucune ROM n'est fournie.** Chacun apporte sa propre copie dans `Roms/`.
> Les dossiers `build/`, `dist/` et l'APK contiennent du code dérivé des ROMs :
> ils ne doivent jamais être partagés. Projet non affilié à Nintendo, Game Freak
> ou The Pokémon Company.

*English version: [README.md](README.md)*

![Lanceur](docs/launcher.png)

![Legacy Home](docs/legacy-home.png)

## Fonctionnalités

### Jeux
- **Recompilation statique, pas d'émulation** : le code LR35902 de chaque jeu
  Game Boy est traduit en C avec [gb-recompiled](https://github.com/arcanite24/gb-recompiled)
  puis compilé en natif ; les six jeux sont dans un seul exécutable. Les cinq
  jeux GBA sont recompilés avec [gba-recomp](https://github.com/JRickey/gba-recomp)
  (BIOS HLE intégré : pas de fichier BIOS).
- **Android** : le même lanceur et les mêmes jeux dans un APK pour téléphones
  arm64, avec commandes tactiles, prise en charge des manettes et lecteur GBA
  intégré.
- Les sauvegardes d'état sont désactivées exprès : elles pourraient
  désynchroniser les échanges. Utilise la sauvegarde du jeu.

### Lanceur
- Quatre onglets : **Library**, **Exchange**, **Boxes** et **Options**. Clavier,
  manette, souris et toucher fonctionnent partout.
- **Library** : chaque jeu est une cartouche sur une étagère, et l'écran prend
  la couleur du jeu choisi. On y voit le **temps de jeu, les badges, le Pokédex,
  le nombre d'échanges**, le nom et l'ID du dresseur, et le Pokémon qui attend
  au comptoir d'échange.
- **Clair ou sombre** comme ton système, avec une mise en page faite pour le
  téléphone sur Android.
- **Supprimer une sauvegarde** : le bouton **...** à côté de *Continue*, puis
  recopier le nom du jeu. **Options > Saves > Delete All Saves** efface toutes
  les sauvegardes (recopier `DELETE ALL`).
- **Sync Pokédex** (en haut à droite) partage les Pokémon capturés et vus entre
  toutes tes sauvegardes existantes (chaque jeu jusqu'à son propre Pokédex :
  151, 251 ou 386). C'est irréversible : il faut recopier `SYNC` pour confirmer.

### Échanges entre sauvegardes
1. **Déposer** : parle au réceptionniste d'échange et choisis un Pokémon de ton
   équipe : Cable Club (1re génération, comptoir de droite du Centre Pokémon),
   Centre Troc (2e génération, 1er étage du Centre Pokémon) ou hôtesse des
   échanges à l'étage du Centre Pokémon (3e génération). Le jeu
   **sauvegarde aussitôt** : pas de clone possible.
2. **Échanger** : dans l'**Exchange Room** du lanceur, choisis deux Pokémon
   déposés depuis deux jeux différents et valide. L'animation d'échange
   originale du jeu se joue.
3. **Récupérer** : reparle au réceptionniste. Tu reçois le Pokémon (équipe, ou
   boîte du PC si l'équipe est pleine en 1re génération) et le jeu sauvegarde.

- Les dialogues, menus et animations sont ceux des jeux, pilotés depuis le code
  natif.
- **Entre générations** : 1re ↔ 2e selon les règles de la **Capsule
  Temporelle** (tout monte ; seuls les n°1 à 151 sans attaque de 2e génération
  redescendent). 2e ↔ 3e selon le Pokédex du jeu qui reçoit (et la Machine
  Réseau de Rouge Feu / Vert Feuille).
- **Évolutions par échange** dans toutes les générations (avec ou sans objet
  tenu) : en 1re et 2e génération, l'évolution se joue dans la Salle
  d'échange, avec les musiques d'échange et d'évolution.
- Le Pokémon reçu garde son dresseur d'origine et son ID, comme un vrai échange
  (bonus d'expérience, obéissance selon les badges). Pas d'Œuf ni de Pokémon
  portant une Lettre.
- Les échanges sont dans `saves/exchange.dat`, écrit de façon atomique : jamais
  de clone, jamais de Pokémon perdu.

### Legacy Home
- L'onglet **Boxes** (**Legacy Home**) affiche deux panneaux côte à côte :
  de chaque côté, choisis le stockage ou une de tes sauvegardes, puis son
  équipe ou une de ses boîtes. Déplace les Pokémon un par un (prendre,
  puis poser) ou **une boîte entière** d'un coup (X / R), dans les deux sens.
- **100 boîtes de stockage** de 30 hors des jeux (`saves/home.dat`), communes
  à toutes les générations : chaque Pokémon garde son format et n'est converti
  qu'en entrant dans un jeu.
- Mêmes règles que l'Exchange Room entre générations, mais **aucune évolution
  par échange** ici. Un Pokémon qui entre dans un jeu y est marqué capturé dans
  le Pokédex. Chaque sauvegarde est copiée avant sa première modification
  (`saves/backup/legacy-home-...`).
- Chaque Pokémon est affiché avec son icône de boîte, **aux couleurs
  chromatiques et avec une étoile s'il est shiny**, lue au lancement dans ta
  propre ROM de Rouge Feu (ou Rubis / Vert Feuille / Saphir / Émeraude).
- Le Pokémon sélectionné a une **fiche** (sprite de face,
  niveau, statistiques, expérience, talent et nature en Gen 3).
- Rien n'est écrit avant **Save Changes** (une question est posée en sortant),
  et **Undo** annule les derniers déplacements. **Move Box...** permet de choisir la sauvegarde et la boîte de
  destination (une autre boîte de la même sauvegarde aussi).
- Commandes : flèches pour se déplacer, L1/R1 (Q/E) pour changer de boîte,
  L2/R2 (Z/C) pour changer de sauvegarde, X (R) pour déplacer toute une
  boîte, B pour revenir.

### Bonus dans Rouge / Bleu / Jaune
- **Marina** apparaît dans ta maison quand tu as capturé 100 Pokémon et t'offre
  un **Mew** (dresseur de distribution « GF »). Ta mère t'appelle pour te
  prévenir.

- **19 boîtes de PC** au lieu de 12 : dans le PC, *Changer de boîte* affiche
  deux pages (Gauche / Droite). Les boîtes 13 à 19 sont rangées dans
  `saves/<jeu>.boxes` (synchronisé en ligne et supprimé avec la sauvegarde,
  comme le `.sav`).
- **CS avec la touche A**, comme dans Or / Argent / Cristal : A devant un arbre
  coupable, de l'eau ou un rocher propose **COUPE**, **SURF** ou **FORCE**, si
  tu as le badge et qu'un Pokémon de l'équipe connaît la capacité.

### Bonus dans Or / Argent / Cristal
- Une fois la **Ligue Pokémon** battue, ta mère t'appelle : un visiteur de la
  forêt de Jade t'attend à la maison. Le **gardien du sanctuaire** t'y offre un
  **Celebi** (niveau 30).

### Boîte pleine : changer au lancer d'une Poké Ball (Gen 1 et Gen 2)
- Quand ton équipe et ta boîte courante sont pleines, le jeu refuse les Poké
  Balls. Maintenant, si une autre boîte a de la place, le combat te demande
  d'abord : « BOX 1 is full! Switch to BOX 2? ». **Oui** passe à cette boîte
  et la Ball part ; **Non** garde le comportement d'origine. Or / Argent /
  Cristal utilisent les noms de tes boîtes.
- Rien n'est sauvegardé à ta place : ta prochaine sauvegarde garde le
  changement. Si tu quittes sans sauvegarder, rien n'a changé.

### Icône « déjà capturé » (Gen 1 et Gen 2)
- Comme dans les jeux récents, une petite **Poké Ball** apparaît sous le nom
  d'un Pokémon sauvage dont l'espèce est marquée capturée dans ton Pokédex.

### Revanche des arènes (les 11 jeux)
- Une fois le champion battu, une **journaliste** attend près de l'entrée de
  l'arène. Si tu acceptes, les dresseurs et le champion te combattent de
  nouveau, au niveau d'origine ou **de 5 à 25 niveaux au-dessus** : leurs
  Pokémon évoluent (par niveau, et par pierre ou échange dès « 10 LV UP »),
  apprennent de nouvelles capacités et ont de nouvelles statistiques.
- Chaque palier de 5 niveaux donne **20 % d'argent en plus**. « 5 LV UP » est
  ouvert d'office ; battre le champion à un palier ouvre le suivant. Reparle à
  la journaliste pour annuler un défi. Ni badge ni CT ne sont redonnés.
- Au palier maximal (« 25 LV UP »), le champion aligne un **(semi-)légendaire
  du type de l'arène** (Électhor pour Major Bob, Kyogre pour Marc, Latios et
  Latias pour Lévy et Tatia...) et chaque dresseur de l'arène un Pokémon fort
  de ce type, un niveau au-dessus de son meilleur. Une équipe pleine laisse sa
  place au plus faible. Battu à ce palier, le champion a quelques mots pour toi
  (sur son légendaire, pour ceux qui en ont un).
- Une fois le champion battu (ou le défi annulé), les autres dresseurs de
  l'arène te laissent tranquille jusqu'à la prochaine revanche.
- Rouge / Bleu / Jaune : la carte de dresseur affiche une petite étoile par
  palier battu à côté du numéro de chaque badge, et une grosse étoile entre deux
  paires de petites quand les cinq sont faits.
- Rouge / Bleu / Jaune : bats les quatre premières arènes au palier maximal et
  la Ligue Pokémon t'appelle au labo du Prof. Chen, où **Jessica** veut voir qui
  est ce dresseur inconnu. Son équipe variée est au niveau 50 ; si tu gagnes,
  elle te donne un **Évoli** (niveau 5). Une fois les huit arènes battues à
  3 étoiles ou plus, la Ligue rappelle : Jessica veut une revanche, au niveau 70,
  et te donne un second Évoli si tu gagnes.
- Rouge / Bleu / Jaune, après le second Évoli de Jessica : une histoire
  d'après-Ligue, **L'Ombre du Réseau**. Le Prof. Chen t'appelle à Céladopole,
  où un Pokémon est volé au Centre Pokémon ; la piste mène à des hackers dans
  la Grotte Taupiqueur (câbles, générateurs, écrans cassés) puis à un
  laboratoire oublié à Carmin-sur-Mer, puis à la Centrale, où quatre
  commandants de NEXUS gardent une machine qui ouvre un portail vers le
  Cyberespace (couleurs inversées, Porygon sauvages, deux gardiens) et son
  cœur, repaire du CHEF de NEXUS et de GLITCH-0. Dresseurs niveau 60 à 85,
  avec leur propre sprite, qui te repèrent et viennent vers toi. Épilogue :
  le Prof. Chen te donne un Porygon unique niveau 70 (Triplattaque,
  Soin, Ultralaser, Conversion), shiny une fois transféré en Gen 2.
- 8 arènes dans Rouge / Bleu / Jaune, 16 dans Or / Argent / Cristal, 8 dans
  chaque jeu de 3e génération (Lévy et Tatia : combat double).

### 2e et 3e starter (tous les jeux)
- Après le **2e badge**, l'assistant du professeur t'appelle et t'attend devant
  le Centre Pokémon de la ville de la 2e arène ; après le **5e badge**, devant
  celui de la ville de la 5e arène. Il te propose les starters que tu n'as pas
  encore (niveau 5), un par un.
- Rouge / Bleu / Jaune : Azuria et Parmanie. Or / Argent / Cristal : Écorcia et
  Irisia (le Prof. Orme appelle sur le Pokégear). Rubis / Saphir / Émeraude :
  Myokara et Clémenti-Ville (message sur le PokéNav). Rouge Feu / Vert
  Feuille : Azuria et Parmanie. En Gen 3, l'assistant apparaît après ton
  premier pas sur la carte.

### Sauvegarde en ligne (WebDAV)
- Synchronise tes sauvegardes entre PC et téléphone avec **ton propre serveur
  WebDAV** : Nextcloud, ownCloud, NAS Synology/QNAP, Koofr, Yandex Disk...
- Options > *Cloud > Set Up a Server* : adresse, utilisateur et mot de passe (de
  préférence un mot de passe d'application). Les sauvegardes vont dans un
  dossier `GBSoloLegacy`.
- Synchro automatique au démarrage, après chaque partie et dès qu'une
  sauvegarde change ; pendant une partie, envoi seulement. Les sauvegardes
  supprimées le sont aussi en ligne (plus tard si hors connexion). Sur Windows,
  le mot de passe est chiffré avec ton compte Windows.
- Exemple pour Koofr : adresse `https://app.koofr.net/dav/Koofr/`, ton e-mail
  Koofr et un mot de passe d'application (Préférences > Password > App passwords).

### Sauvegarde automatique
- **Sauvegarde à chaque changement de carte**, en option, dans les 11 jeux :
  Options > *Game > Auto-Save*, menu des paramètres du jeu (Game Boy) ou menu pause
  (GBA). Silencieuse : une petite Poké Ball s'affiche en bas à gauche, sans
  gêner les déplacements.
- Jamais par-dessus la sauvegarde d'une autre partie (nouvelle partie ?
  sauvegarde une fois toi-même), ni dans le Parc Safari, le Concours de
  Capture, les salles de liaison ou les défis de la Zone de Combat.

### Shaders RetroArch
- Options > *Display > Shader* ouvre un menu de shaders avec un **aperçu en direct** sur
  la dernière image de ton dernier jeu Game Boy. Il propose 14 des presets GLSL les plus appréciés de
  [libretro/glsl-shaders](https://github.com/libretro/glsl-shaders), pour tous
  les jeux, sur PC et Android : CRT (zfast, Easymode, Geom, Lottes, Guest,
  Royale), écrans LCD Game Boy / GBC / GBA, pixels nets, xBRZ et ScaleFX.
- Presets multi-passes, textures LUT, paramètres et images précédentes pris en
  charge. Sur PC, le build télécharge tout le pack : place un preset (le tien
  ou un autre du pack) dans `dist\GBSoloLegacy\shaders\custom` pour l'ajouter
  à la liste. Les formats Cg et Slang ne sont pas pris en charge.
- Jeux GBA : le shader se change aussi pendant la partie, depuis le menu pause
  (gauche / droite).

### Commandes
| Action | Clavier | Manette Xbox |
| --- | --- | --- |
| Croix directionnelle | Flèches | Croix ou stick gauche |
| A / B | Z / X | B / A (position Game Boy) |
| L / R (GBA) | A / S | LB / RB |
| Start / Select | Entrée / Retour arrière | Menu / Affichage |
| Accélérer : x1 → x2 → x3 → x5 | Tab | RT |
| Ralentir | ² (touche sous Échap) | LT |
| Tir automatique A / B (maintenu) | C / V | Y / X |
| Menu des paramètres, retour au lanceur | Échap ou F10 | L3 (clic du stick gauche) ou bouton Xbox |

En accéléré, les jeux Game Boy (Rouge à Cristal) gardent musique et bruitages
à vitesse et hauteur normales : le son est simplement décalé par rapport au
jeu, et les moments où le jeu attend la fin d'un son (fanfares, cris) passent
à vitesse normale. Les jeux GBA gardent la hauteur normale et jouent le son
par courts morceaux pendant que le jeu avance.

Les menus (lanceur et jeux) suivent la même disposition : **B** (à droite)
valide, **A** (en bas) revient en arrière.

Toutes les touches sont réassignables dans les **Options**, avec le volume et
la taille de fenêtre (jusqu'au plein écran).

## Versions vérifiées

L'échange demande exactement ces versions. Les autres versions des mêmes jeux
sont reconnues par l'en-tête de la cartouche et jouables, mais sans échange.

| Version | SHA-1 |
| --- | --- |
| Rouge (USA, Europe) | `ea9bcae617fdf159b045185467ae58b2e4a48b9a` |
| Bleu (USA, Europe) | `d7037c83e1ae5b39bde3c30787637ba1d4c48ce2` |
| Jaune (USA, Europe) | `cc7d03262ebfaf2f06772c1a480c7d9d5f4a38e1` |
| Or (USA, Europe) | `d8b8a3600a465308c9953dfa04f0081c05bdcb94` |
| Argent (USA, Europe) | `49b163f7e57702bc939d642a18f591de55d92dae` |
| Cristal (USA, Europe, rév. 0) | `f4cd194bdee0d04ca4eac29e09b8e4e9d818c133` |
| Rubis (USA, rév. 2) | `5b64eacf892920518db4ec664e62a086dd5f5bc8` |
| Saphir (USA) | `3ccbbd45f8553c36463f13b938e833f652b793e4` |
| Émeraude (USA) | `f3ae088181bf583e55daf962a92bb46f4f1d07b7` |
| Rouge Feu (USA 1.0) | `41cb23d8dccc8ebd7c649cd8fbb58eeace6e2fdc` |
| Vert Feuille (USA 1.0) | `574fa542ffebb14be69902d1d36f1ec0a4afd71e` |

## Compiler (Windows et Android)

Prérequis : [Git for Windows](https://git-scm.com/) (pour Git Bash), une
connexion internet au premier build, et [Rust](https://rustup.rs) pour les jeux
GBA (ignorés si Rust est absent). Visual Studio n'est pas nécessaire : le build
installe la version `windows-gnu` de Rust à côté de celle par défaut (environ
300 Mo, une seule fois).

1. Mets tes ROMs (.gb, .gbc, .gba) dans un dossier `Roms`.
2. Double-clique sur **`Install.cmd`**. Choisis le **dossier d'installation**
   (le jeu et tes sauvegardes y vont ; par défaut `Documents\GB Solo Legacy`),
   puis compile la version **Windows**, l'**APK Android**, ou les deux.
   L'installeur affiche le suivi de la compilation (étape en cours, barre de
   progression, temps écoulé, journal).
3. **Mises à jour** : extrais la nouvelle version où tu veux, mets tes ROMs dans
   son dossier `Roms` et relance `Install.cmd` avec le même dossier
   d'installation. Avec *Keep the build cache* coché (~5 Go dans
   `%LOCALAPPDATA%\GBSoloLegacy\cache`), seul ce qui a changé est recompilé :
   quelques minutes au lieu de 10 à 20. *Clear cache* libère la place quand tu
   veux.

Ou depuis PowerShell :

```powershell
git clone --recursive https://github.com/starlyner-boop/GB-Solo-Legacy
cd GB-Solo-Legacy
.\build.ps1                                          # Windows
.\build.ps1 -Target both -AcceptAndroidLicenses      # Windows + APK Android
```

- Tout est portable : les outils sont téléchargés dans `toolchain/`
  (llvm-mingw, CMake, Ninja, SDL2), rien n'est installé sur le système.
- **Durée** : 10 à 20 minutes pour Windows (vraie compilation, le processeur
  tourne à fond). Android ajoute un JDK, le SDK/NDK Android et Gradle portables
  (~2 Go, une seule fois) et demande d'accepter les
  [conditions du SDK Android](https://developer.android.com/studio/terms).
- **Espace disque** : jusqu'à ~5 Go pendant le build, nettoyés à la fin sauf
  si tu gardes le cache de compilation (`.\build.ps1 -Keep` garde les fichiers
  intermédiaires).
- Résultat avec l'installeur : `GBSoloLegacy-v<version>.exe` et
  `GBSoloLegacy-v<version>.apk` (par exemple `GBSoloLegacy-v1.0.4.exe`) dans ton
  dossier d'installation, sauvegardes dans son dossier `saves\` ; une mise à
  jour remplace les précédents. Avec `build.ps1` :
  `dist\GBSoloLegacy\GBSoloLegacy-v<version>.exe` et `dist\GBSoloLegacy-v<version>.apk`.

Options utiles : `GBSoloLegacy-v<version>.exe --game red|blue|yellow|gold|silver|crystal`,
`GBSoloLegacy-v<version>.exe --exchange`, `.\build.ps1 -Clean`.

## Comment ça marche

- `scripts/build.sh` identifie les ROMs, génère chaque jeu Game Boy séparément
  avec gbrecomp (`--prefixed-symbols`, symboles pret et patch natif), traduit
  les jeux GBA avec gba-recomp, puis assemble le tout avec le lanceur (`src/`).
  `scripts/build_android.sh` construit l'APK à partir du même code généré.
- `patches/gb-recompiled.patch` et `patches/gba-recomp.patch` contiennent nos
  modifications des deux recompilateurs (paliers de vitesse, tir automatique,
  sortie programmée, crochet des shaders, comptoirs d'échange...). Ils sont
  appliqués automatiquement.
- 1re et 2e générations : des patchs natifs remplacent la routine du
  réceptionniste (`CableClubNPC`, le special `SetBitsForLinkTradeRequest`). Ils
  écrivent une petite routine en WRAM inutilisée et redirigent l'adresse de
  retour, pour que le jeu exécute ses propres textes, menus et sauvegarde
  (`src/solo/`).
- 3e génération : le script de l'hôtesse est redirigé en mémoire vers un script
  écrit dans une zone libre de la ROM, dont les appels natifs sont traités par
  le runtime.
- Les symboles viennent des désassemblages [pret](https://github.com/pret).

## Crédits

- [gb-recompiled](https://github.com/arcanite24/gb-recompiled) (MIT),
  recompilateur et runtime Game Boy / Game Boy Color.
- [gba-recomp](https://github.com/JRickey/gba-recomp) (MIT / Apache-2.0),
  recompilateur et runtime Game Boy Advance.
- [pret](https://github.com/pret) pour les désassemblages pokered, pokeyellow,
  pokegold et pokecrystal.
- [libretro/glsl-shaders](https://github.com/libretro/glsl-shaders),
  téléchargés au build (chaque shader garde sa licence).
- [Montserrat](https://github.com/JulietaUla/Montserrat) de Julieta Ulanovsky
  et ses contributeurs, police du lanceur (SIL Open Font License 1.1,
  `assets/launcher/OFL.txt`).
- [SDL2](https://www.libsdl.org), [Dear ImGui](https://github.com/ocornut/imgui),
  [stb_image](https://github.com/nothings/stb).
- Pokémon est une marque de Nintendo, Creatures Inc. et GAME FREAK inc. Les noms
  des jeux servent uniquement à décrire la compatibilité.

## Licence

Le code original de ce dépôt est publié sous [licence MIT](LICENSE).
Politique de confidentialité de la sauvegarde en ligne : [docs/PRIVACY.md](docs/PRIVACY.md).
