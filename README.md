<p align="center"><img src="docs/launcher5-icone.png" width="180" alt="Launcher5"></p>

# Launcher5 — game loader pour PS5

**par cedsaill** · v2.5.27 · [English below](#english)

Launcher5 est un launcher de jeux pour PS5 jailbreakée. Il regroupe les jeux PS5, PS4, PS2, Wii, Wii U, Xbox 360,
Switch, 3DS et DS, les homebrews et les payloads. Chaque console a sa section, avec son fond.
Au premier lancement, il s'ajoute au démarrage de la console. kstuff et ShadowMount sont lancés par Payload Manager.

**Launcher5 charge directement les disques durs WBFS de la Wii** : branche ton disque sur la PS5, tes jeux
apparaissent et se lancent, sans conversion ni copie ([jeux Wii](#jeux-wii)).

![Prêt à jouer](docs/pret-a-jouer.jpg)

| Le menu | Homebrews |
|---|---|
| ![Menu](docs/menu.jpg) | ![Homebrews](docs/homebrews.jpg) |

| Jeux PS2 | Jeux Wii |
|---|---|
| ![Jeux PS2](docs/ps2.jpg) | ![Jeux Wii](docs/wii.jpg) |

| Jeux Wii U | Jeux Xbox 360 |
|---|---|
| ![Jeux Wii U](docs/wiiu.jpg) | ![Jeux Xbox 360](docs/xbox360.jpg) |

| Switch 1 | Switch 2 |
|---|---|
| ![Switch 1](docs/switch1.jpg) | ![Switch 2](docs/switch2.jpg) |

| Jeux 3DS | Jeux DS |
|---|---|
| ![Jeux 3DS](docs/3ds.jpg) | ![Jeux DS](docs/ds.jpg) |

| Grille | Carrousel | Éventail |
|---|---|---|
| ![Grille](docs/grille.jpg) | ![Carrousel](docs/carrousel.jpg) | ![Éventail](docs/eventail.jpg) |

| Payloads | Catalogue de payloads |
|---|---|
| ![Payloads](docs/payloads.jpg) | ![Catalogue](docs/catalogue.jpg) |

| Mods | Paramètres |
|---|---|
| ![Mods](docs/mods.jpg) | ![Paramètres](docs/parametres.jpg) |

## Fonctions
- **Automatique** : kstuff et ShadowMount lancés par Payload Manager à chaque allumage, jeux prêts à l'ouverture
- **Launcher5 à jour** : vérifie GitHub une fois par jour, installe la dernière version avec ✕
- **Une section par console** : PS5, PS4, PS2, Wii, Wii U, Xbox 360, Switch, 3DS et DS, chacune avec son fond ;
  le pavé tactile passe aussi en Cover Flow, Grille, Carrousel ou Éventail
- **Vrais boîtiers et vraies jaquettes** pour toutes les consoles, téléchargées toutes seules depuis la
  [base Launcher5](https://github.com/cedsaill3/Launcher5-covers), [GameTDB](https://www.gametdb.com),
  [ps2-covers](https://github.com/xlenore/ps2-covers), [XboxUnity](https://xboxunity.net) et Wikipédia ;
  ta jaquette dans `jaquettes/`, ton boîtier dans `boitiers/`
- **Jeux Switch, PS2, Wii, Wii U, Xbox 360, 3DS et DS** : ils apparaissent dans Launcher5 et se lancent directement
  avec ✕ dans leur émulateur (configuration plus bas)
- **Homebrews** et **Payloads** : catalogue avec mises à jour, liste « Au démarrage », payloads actifs affichés en haut à droite
- **Mods** : patchs de jeux installés depuis leur source, réglages et « Jouer avec le patch »
- **Tes propres catégories** : △ › Changer de catégorie › + Nouvelle catégorie ; favoris, noms perso, jeux masqués, temps de jeu
- **Tes images et ta musique** : remplace le fond de n'importe quelle section, économiseur d'écran en diaporama des fonds, sons d'interface
- **Réglages en plein écran** : alimentation, état de la console, mises à jour, démarrage, désinstallation
- **Mises à jour par Payload Manager** : ajoute le dépôt Launcher5 dans Payload Manager pour les recevoir
- Français, anglais, espagnol, allemand, italien, portugais selon la langue de la console
- Tuile **Launcher5** sur l'accueil de la PS5, affichage par la carte graphique (4K, 60 images/s)

## Installation
**Nouvelle installation**
1. PS5 jailbreakée avec un chargeur ELF actif (port 9021) et **Payload Manager** installé.
2. Télécharge `launcher5.elf` dans les [Releases](../../releases) et envoie-le au port 9021.
3. Le launcher installe sa tuile **Launcher5** sur l'accueil et s'ouvre.
4. Au premier lancement, il demande **Ajouter à Payload Manager ?**
   (« Non » choisi d'avance). Avec « Oui », Launcher5 est ajouté avec son icône et démarre avec la console.

**Tu as déjà une version précédente** : envoie le nouveau `launcher5.elf` au port 9021, ou mets-le à jour
depuis Payload Manager. Tes réglages, favoris et dossiers sont conservés.

**Désinstaller** : comme toute appli, **Options › Supprimer** sur la tuile Launcher5, ou
**Paramètres › Console et aide › Désinstaller Launcher5** (en gardant tes réglages ou en effaçant tout).
Tout est retiré, Payload Manager compris. Pas besoin de redémarrer.

Testé sur CFI-1216A, firmware 13.60. Compatible aussi avec les firmwares 14.xx.

## Jeux Switch
> **ProsperoEden doit être installé et configuré** avant de lancer un jeu `.nsp` ou `.xci` :
> Launcher5 n'est pas un émulateur, il ouvre ProsperoEden directement sur le jeu choisi.

1. Installe ProsperoEden (version 1.000.080 ou plus récente).
2. Ajoute **ton firmware Switch** et **ton fichier `prod.keys`**, extraits de ta propre console :

| Dossier sur la PS5 | Contenu |
|---|---|
| `/data/prosperoeden/firmware/` | fichiers du firmware (`.nca`) |
| `/data/prosperoeden/keys/` | `prod.keys` (et `title.keys` si besoin) |
| `/data/prosperoeden/roms/` | tes jeux (`.nsp`, `.xci`) |

3. Ouvre ProsperoEden une fois : il vérifie la configuration et prépare les noms et les images des jeux.
4. Rouvre Launcher5 : tes jeux sont dans **Switch 1**. ✕ lance le jeu ; quand tu le quittes, tu reviens
   dans Launcher5.

Si tu as choisi un autre dossier dans ProsperoEden (*Settings › Game files*), Launcher5 le suit.

Les jeux installés en **FPKG** n'ont pas besoin de ProsperoEden : range-les dans **Switch 1** ou
**Switch 2** avec △ › Changer de catégorie, ils se lancent comme un jeu PS5.

Launcher5 ne fournit ni firmware, ni clés, ni jeux.

## Jeux PS2
> **[PS5SX2](https://github.com/Swordpdf/PS5SX2) doit être installé et configuré** : Launcher5 n'est
> pas un émulateur, il ouvre PS5SX2 directement sur le jeu choisi.

1. Installe PS5SX2 et ouvre-le une fois : il crée ses dossiers.
2. Ajoute **ton BIOS PS2**, extrait de ta propre console, et tes jeux :

| Dossier sur la PS5 | Contenu |
|---|---|
| `/data/PCSX2/bios/` | ton BIOS PS2 |
| `/data/PCSX2/games/` | tes jeux (`.iso`, `.chd`, `.cso`, `.zso`) |

3. Rouvre Launcher5 : tes jeux sont dans **Jeux PS2**. ✕ lance le jeu ; quitte-le avec
   **L1 + R1 + pavé tactile** pour revenir dans Launcher5.

Les jeux placés dans un dossier `games` sur un disque USB sont trouvés aussi. Si tu as choisi d'autres
dossiers dans PS5SX2, Launcher5 les suit. Les jaquettes viennent de PS5SX2 ou de la base
[ps2-covers](https://github.com/xlenore/ps2-covers).

Launcher5 ne fournit ni BIOS, ni jeux.

## Jeux Wii
> **[Porpoise](https://github.com/elripalda/Porpoise-Dolphin-Emulator-for-PS5) doit être installé** :
> Launcher5 n'est pas un émulateur, il ouvre Porpoise directement sur le jeu choisi.

1. Installe Porpoise et ouvre-le une fois : il crée ses dossiers.
2. Branche ton **disque dur de Wii** au format **WBFS**, tel quel. La PS5 ne reconnaît pas ce format,
   Launcher5 le lit lui-même : pas de conversion, pas de copie, et rien n'est écrit sur le disque.
3. Ouvre Launcher5 : tes jeux sont dans **Jeux Wii**, avec leur nom et leur jaquette. ✕ lance le jeu ;
   quand tu le quittes depuis le menu de Porpoise, tu reviens dans Launcher5.

Garde le disque branché pendant la partie. Les jeux en fichiers (`.wbfs`, `.iso`, `.rvz`, `.wia`, `.ciso`)
sur un disque USB sont trouvés aussi, par exemple dans un dossier `wbfs` ou `games`.
Les noms et les jaquettes viennent de [GameTDB](https://www.gametdb.com).

Launcher5 ne fournit aucun jeu.

## Jeux Xbox 360
> **[PS5X360](https://github.com/BrinooTk/PS5X360) doit être installé** :
> Launcher5 n'est pas un émulateur, il ouvre PS5X360 directement sur le jeu choisi.

1. Installe PS5X360 et ouvre-le une fois.
2. Copie tes jeux dans `/data/homebrew/PPSA50011/assets/roms/`, dans `/data/xbox360/`, ou dans un dossier
   `xbox360` à la racine d'un disque USB. Formats : `.iso`, jeu extrait (un dossier avec `default.xex`), GOD et XBLA.
3. Ouvre Launcher5 : tes jeux sont dans **Jeux Xbox 360**, avec leur nom et leur jaquette. ✕ lance le jeu ;
   pour revenir dans Launcher5, clique sur le pavé tactile et choisis la fermeture de l'émulateur.

Les jaquettes viennent de [XboxUnity](https://xboxunity.net). Launcher5 ne fournit aucun jeu.

## Jeux Wii U, 3DS et DS
> **PS5-ECAM doit être installé** : Launcher5 n'est pas un émulateur, il ouvre PS5-ECAM directement sur le jeu choisi.

| Dossier sur la PS5 | Contenu |
|---|---|
| `/data/cemu/games/` | jeux Wii U (`.wua`, `.wud`, `.wux` ou dossier du jeu) |
| `/data/azahar/games/` | jeux 3DS (`.3ds`, `.cci`, `.cxi`…) |
| `/data/melonds/games/` | jeux DS (`.nds`) |

Ouvre Launcher5 : tes jeux sont dans **Jeux Wii U**, **Jeux 3DS** et **Jeux DS**, avec leur nom et leur jaquette
([GameTDB](https://www.gametdb.com)). ✕ lance le jeu ; quand tu le quittes, tu reviens dans Launcher5.
Une image du même nom que le jeu (`Jeu.png`) devient son icône. Launcher5 ne fournit aucun jeu.

## Mises à jour
> **Pour recevoir les mises à jour, ajoute le dépôt Launcher5 dans Payload Manager.**

Dans Payload Manager, **Gérer les sources**, ajoute cette adresse :

```
https://raw.githubusercontent.com/cedsaill3/Launcher5/main/pldmgr/payloads.json
```

Launcher5 apparaît avec son icône. Quand une nouvelle version sort, Payload Manager la propose ; elle se voit
aussi dans **Paramètres › Mises à jour**. Le launcher peut ajouter le dépôt lui-même :
**Réglages › Payloads › Ajouter le dépôt Launcher5 dans Payload Manager**.

## Manette
| Touche | Action |
|---|---|
| ○ | ouvrir le menu (jeux, homebrews, réglages) / retour |
| Pavé tactile | menu de la console / Cover Flow / Grille / Carrousel / Éventail |
| L1 / R1 | sections |
| ✕ | jouer / ouvrir |
| △ | options (dossiers, renommer, changer de catégorie, masquer…) |
| □ | déplacer |

## Personnaliser
Dans `/data/launcher5` sur la PS5, par FTP :

| Dossier | Contenu |
|---|---|
| `mes-fonds/` | tes fonds, nommés comme la section : `ps5`, `ps4`, `ps2`, `wii`, `wiiu`, `xbox360`, `switch`, `switch2`, `3ds`, `ds`, `homebrews`, `payloads`, `mods`, `parametres` (jpg ou png, 1920 × 1080) |
| `musique/` | tes musiques (mp3, ogg, flac, wav) |
| `jaquettes/` | jaquettes perso : `<ID du jeu>.jpg` ou `.png` (ex. `PPSA01234.jpg`) |
| `boitiers/` | tes boîtiers : `ps5.png`, `ps4.png`, `switch.png`… (zone de la jaquette transparente) |
| `/data/payloads/` | tes payloads (.elf) ; une image du même nom devient son icône |

Le launcher recharge tout seul un menu, une image ou une jaquette modifiés.

## Compiler
- PS5 : SDK [ps5-payload-dev](https://github.com/ps5-payload-dev/sdk), dans Ubuntu (WSL) :
  `cd launcher && make` → `launcher/build/launcher5.elf`
- Affichage par la carte graphique : d'abord `bash gpu/build.sh` (voir l'en-tête du script pour les
  outils nécessaires), puis `make` ; sans cette étape, le launcher utilise l'affichage classique.

## Licence
Launcher5 © 2026 cedsaill. Les chargeurs ELF (`launcher/gpl/`) et la méthode
d'installation de la tuile viennent des projets de John Törnblom (GPL v3) : `launcher5.elf`
est distribué sous **GPL v3** (voir [launcher/COPYING](launcher/COPYING)).
Polices DejaVu : licence libre. Les jaquettes appartiennent à leurs éditeurs.
Les payloads ne sont pas inclus : ils sont téléchargés depuis leurs sources
([kstuff-ng](https://github.com/EchoStretch/kstuff-ng), [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus),
[ps5-payloads-mirror](https://github.com/itsPLK/ps5-payloads-mirror))
et restent la propriété de leurs auteurs.

---

## English

**Launcher5** is a game launcher for jailbroken PS5 consoles, by **cedsaill**. It brings together PS5, PS4, PS2, Wii,
Wii U, Xbox 360, Switch, 3DS and DS games, homebrew and payloads. Every console has its own section
with its own background. On first launch it adds itself to the console startup. kstuff and ShadowMount are launched by Payload Manager.

**Launcher5 loads WBFS Wii hard drives directly**: plug your drive into the PS5, your games show up and start,
with no conversion and no copy.

Real cases and covers for every console, one section per console with Cover Flow, grid, carousel and fan views, your own
backgrounds and music, folders and categories, full-screen settings, GPU rendering in 4K at 60 fps. The interface
follows the console language (French, English, Spanish, German, Italian, Portuguese).

**Install:** you need an ELF loader (port 9021) and **Payload Manager**. Download `launcher5.elf` from
[Releases](../../releases) and send it to port 9021. A *Launcher5* tile is added to the PS5 home screen.
On first launch it asks *Add to Payload Manager?* (*No* preselected); with *Yes*, Launcher5 is added with its
icon and starts with the console. Coming from a previous version: send the new `launcher5.elf`, or update it from
Payload Manager; your settings are kept.

**Switch games:** games from ProsperoEden show up in Launcher5 and start directly with ✕.
**ProsperoEden must be installed and configured first** (version 1.000.080 or later), with files dumped
from your own console: Switch **firmware** in `/data/prosperoeden/firmware/`, **`prod.keys`** in
`/data/prosperoeden/keys/`, games (`.nsp`, `.xci`) in `/data/prosperoeden/roms/`. Open ProsperoEden once
so it checks the setup, then reopen Launcher5. A different folder chosen in ProsperoEden
(*Settings › Game files*) is followed.
Games installed as **FPKG** do not need ProsperoEden: move them to **Switch 1** or **Switch 2** with
△ › Change category. Launcher5 does not provide firmware, keys or games.

**PS2 games:** games from [PS5SX2](https://github.com/Swordpdf/PS5SX2) show up with their cover and start
directly with ✕. **PS5SX2 must be installed first**: open it once, then put **your own PS2 BIOS** in
`/data/PCSX2/bios/` and your games (`.iso`, `.chd`, `.cso`, `.zso`) in `/data/PCSX2/games/` or in a `games`
folder on a USB drive, and reopen Launcher5. **L1 + R1 + touchpad** leaves the game and returns to Launcher5.
Launcher5 does not provide a BIOS or games.

**Wii games:** plug in your **WBFS** Wii hard drive as it is: Launcher5 reads it directly, with no conversion and
no copy, and never writes to it. **[Porpoise](https://github.com/elripalda/Porpoise-Dolphin-Emulator-for-PS5)
must be installed first** and opened once. Your games show up in **Wii games** with their name and cover; ✕ starts
the game, and quitting it from the Porpoise menu returns to Launcher5. Keep the drive plugged in while playing.
Game files (`.wbfs`, `.iso`, `.rvz`, `.wia`, `.ciso`) on a USB drive are found too. Names and covers come from
[GameTDB](https://www.gametdb.com). Launcher5 does not provide games.

**Xbox 360 games:** **[PS5X360](https://github.com/BrinooTk/PS5X360) must be installed first** and opened once. Copy
your games to `/data/homebrew/PPSA50011/assets/roms/`, `/data/xbox360/` or an `xbox360` folder at the root of a USB
drive (`.iso`, extracted game with `default.xex`, GOD, XBLA). They show up in **Xbox 360 games** with their name and
cover; ✕ starts the game. To return to Launcher5, click the touchpad and close the emulator. Covers come from
[XboxUnity](https://xboxunity.net). Launcher5 does not provide games.

**Launcher5 stays up to date:** it checks GitHub once a day and installs the latest version with ✕.

**Wii U, 3DS and DS games:** **PS5-ECAM must be installed first**. Put your games in `/data/cemu/games/` (Wii U),
`/data/azahar/games/` (3DS) and `/data/melonds/games/` (DS); they show up with their name and cover and start with ✕.
Launcher5 does not provide games.

**Your own categories:** △ › Change category › + New category.

**Your own backgrounds:** copy an image named like the section (`ps5.jpg`, `wiiu.jpg`, `homebrews.jpg`…) to
`/data/launcher5/mes-fonds/` over FTP.

**Uninstall:** like any app, *Options › Delete* on the Launcher5 tile, or *Settings › Console and help › Uninstall
Launcher5*. Everything is removed, Payload Manager included. No restart needed.

**Updates:** to get updates, **add the Launcher5 repository to Payload Manager** (*Manage sources*):
`https://raw.githubusercontent.com/cedsaill3/Launcher5/main/pldmgr/payloads.json`
Payload Manager then offers each new version. The launcher can add it for you:
*Settings › Payloads › Add the Launcher5 repository to Payload Manager*.

**Controls:** ○ menu / back · touchpad = console menu / Cover Flow / Grid / Carousel / Fan · L1/R1 = sections ·
✕ play · △ options · □ move.

**Custom covers:** put `<game ID>.jpg` in `/data/launcher5/jaquettes/` over FTP.

**License:** © 2026 cedsaill. Bundled ELF loaders by John Törnblom (GPL v3), so `launcher5.elf`
is distributed under GPL v3. Cover art belongs to its publishers. Payloads are not bundled: they
are downloaded from their own sources and belong to their authors.
