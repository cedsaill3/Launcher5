<p align="center"><img src="docs/launcher5-icone.png" width="180" alt="Launcher5"></p>

# Launcher5 — game loader pour PS5

**par cedsaill** · v2.5.22 · [English below](#english)

Launcher5 est un launcher de jeux pour PS5 jailbreakée. Il regroupe les jeux PS5, PS4, PS2, Wii, Xbox 360 et Switch,
les homebrews et les payloads. Au premier lancement, il installe kstuff et ShadowMount et
s'ajoute au démarrage de la console.

**Launcher5 charge directement les disques durs WBFS de la Wii** : branche ton disque sur la PS5, tes jeux
apparaissent et se lancent, sans conversion ni copie ([jeux Wii](#jeux-wii)).

![Prêt à jouer](docs/pret-a-jouer.jpg)

| Payloads | Catalogue de payloads |
|---|---|
| ![Payloads](docs/payloads.jpg) | ![Catalogue](docs/catalogue.jpg) |

![Cover Flow](docs/coverflow.jpg)

| Grille | Carrousel | Éventail |
|---|---|---|
| ![Grille](docs/grille.jpg) | ![Carrousel](docs/carrousel.jpg) | ![Éventail](docs/eventail.jpg) |

| Paramètres (avec aperçu) | Studio Thème |
|---|---|
| ![Paramètres](docs/parametres.jpg) | ![Studio Thème](docs/studio-theme.png) |

| Switch 1 | Switch 2 |
|---|---|
| ![Switch 1](docs/switch1.jpg) | ![Switch 2](docs/switch2.jpg) |

| Jeux PS2 | Jeux Wii |
|---|---|
| ![Jeux PS2](docs/ps2.jpg) | ![Jeux Wii](docs/wii.jpg) |

| Jeux Xbox 360 |
|---|
| ![Jeux Xbox 360](docs/xbox360.jpg) |

![Galerie de thèmes](docs/galerie.jpg)

## Fonctions
- **Automatique** : kstuff et ShadowMount installés et lancés à chaque allumage, `autoload.txt`
  créé ou complété (l'ancien est sauvegardé), jeux prêts à l'ouverture
- **Toujours la dernière version de kstuff-ng** : vérifiée une fois par jour, en place à l'allumage suivant
- **État de la console** (Paramètres) : kstuff, ShadowMount et démarrage vérifiés d'un coup d'œil,
  **✕ Tout réparer** remet tout en place
- **4 affichages** au pavé tactile : Cover Flow, Grille, Carrousel, Éventail
- **Vraies jaquettes pour toutes les consoles** : PS5, PS4, PS2, Wii, Xbox 360, Switch 1 et Switch 2, téléchargées toutes
  seules depuis la [base Launcher5](https://github.com/cedsaill3/Launcher5-covers),
  [GameTDB](https://www.gametdb.com), [ps2-covers](https://github.com/xlenore/ps2-covers),
  [XboxUnity](https://xboxunity.net) et Wikipédia
  (marche même quand Sony est bloqué par DNS) ; boîtier avec l'icône pour les jeux introuvables, homebrews en rouge, ou ta jaquette dans `jaquettes/` ;
  tes propres images de boîtier dans `boitiers/` (`ps5.png`, `ps4.png`, `switch.png`, `switch2.png`, `ps2.png`, `wii.png`, `xbox360.png`, zone de la jaquette transparente)
- **Jeux Switch** : les jeux de ProsperoEden apparaissent dans Launcher5 et se lancent directement
  avec ✕ ([configuration nécessaire](#jeux-switch))
- **Jeux PS2** : les jeux de PS5SX2 apparaissent avec leur jaquette et se lancent directement
  avec ✕ ([configuration nécessaire](#jeux-ps2))
- **Jeux Wii** : branche ton disque dur de Wii au format **WBFS**, Launcher5 le lit directement, sans
  conversion ni copie ([configuration nécessaire](#jeux-wii))
- **Jeux Xbox 360** : les jeux de PS5X360 apparaissent dans Launcher5 et se lancent directement
  avec ✕ ([configuration nécessaire](#jeux-xbox-360))
- **Tes propres catégories** : △ › Changer de catégorie › + Nouvelle catégorie
- **Galerie de thèmes** : 73 fonds 4K et thèmes complets à installer à la manette
- Sections : Jeux PS5, Jeux PS4, Jeux PS2, Jeux Wii, Jeux Xbox 360, Switch 1, Switch 2, Médias, Homebrews, Émulateurs, Payloads, Récents, Mes dossiers, Mods, Xplorer
- **Mods** : patchs de jeux installés depuis leur source (VI-Patch pour GTA VI), réglages et
  « Jouer avec le patch »
- **Xplorer** : parcourir les stockages (interne, USB, disque étendu), copier, déplacer, supprimer
  des jeux et des fichiers entre eux, voir le contenu d'un fichier ; le système reste protégé
- **Section Payloads** : catalogue avec mises à jour, liste « Au démarrage », payloads actifs
  affichés en haut à droite, payloads noyau envoyés seulement au démarrage et jamais deux fois
- Les jeux installés ou montés (PKG, FPKG) apparaissent tout seuls, même launcher ouvert
- **Studio Thème** à la manette : 24 thèmes dont **Loader GX** (interface claire façon USB Loader GX) et **Rebug** (interface façon XMB), 9 fonds d'écran, fond animé, couleurs, effets animés,
  particules, style de boîtier, musique d'ambiance (une musique fournie)
- Sons d'interface (5 styles) et sons de démarrage
- **Menu rapide** (OPTIONS) : catalogue de payloads, aide, relancer, vider le cache des jaquettes,
  arrêter complètement le launcher
- **Mise à jour automatique** depuis GitHub
- Dossiers, favoris, noms perso, jeux masqués, temps de jeu, économiseur d'écran, masquer l'IP
- Français, anglais, espagnol, allemand, italien, portugais selon la langue de la console
- Tuile **Launcher5** sur l'accueil de la PS5, affichage par la carte graphique (4K, 60 images/s),
  images/s et résolution affichées en haut à droite
- **Sauvegarde sur USB** : réglages, favoris, dossiers, temps de jeu, thèmes et images, à restaurer en un bouton
  (*Paramètres › Console et aide*) ; après une réinitialisation, réinstalle tes jeux avant de restaurer
- **Désinstallation** depuis les Paramètres

## Installation
**Nouvelle installation**
1. PS5 jailbreakée avec un chargeur ELF actif (port 9021).
2. Télécharge `launcher5.elf` dans les [Releases](../../releases) et envoie-le au port 9021.
3. Le launcher installe sa tuile **Launcher5** sur l'accueil et s'ouvre.
4. Au premier lancement, il installe kstuff et ShadowMount puis pose deux questions, « Non » choisi
   d'avance : **Ajouter à Payload Manager ?** et **Ajouter launcher5.elf dans autoload.txt ?**
   Rien n'est ajouté sans ton accord ; l'ancien `autoload.txt` est toujours sauvegardé.

**Tu as déjà une version précédente**
- Accepte la mise à jour proposée dans le launcher, ou envoie le nouveau `launcher5.elf` au port 9021.
- Ton `autoload.txt` n'est pas modifié, tes réglages, thèmes, favoris et dossiers sont conservés.

Pour revenir à ton ancien `autoload.txt` : **Paramètres › Démarrage de Launcher5 › Manuel**.

**Désinstaller** : comme toute appli, **Options › Supprimer** sur la tuile Launcher5, ou
**Paramètres › Console et aide › Désinstaller Launcher5** (en gardant tes réglages ou en effaçant tout).
Tout est retiré, Payload Manager compris, et ton `autoload.txt` d'origine est remis. Pas besoin de redémarrer.

**Payload Manager** : pour y retrouver Launcher5 avec son icône, ajoute cette source dans
ses sources (Gérer les sources) :
`https://raw.githubusercontent.com/cedsaill3/Launcher5/main/pldmgr/payloads.json`

Testé sur CFI-1216A, firmware 13.60.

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

## Mises à jour
Le launcher vérifie une fois par jour s'il existe une nouvelle version sur GitHub
(Paramètres › Mises à jour). Dans **Paramètres › Mises à jour › Mettre à jour**, ✕ la télécharge,
vérifie son empreinte SHA-256 et l'installe : le launcher redémarre tout seul.

La nouvelle version est enregistrée sur la console :

```
/data/launcher5/launcher5.elf
```

> **Autoload** : en mode autoloader, la copie de `ps5_autoloader` est tenue à jour toute seule.
> Si un autre outil lance Launcher5 au démarrage, fais-le pointer sur
> `/data/launcher5/launcher5.elf`. Le fichier `launcher5.elf` que tu gardes sur ton PC ou ta
> clé USB, lui, n'est pas modifié.

## Manette
| Touche | Action |
|---|---|
| Pavé tactile | Cover Flow / Grille / Carrousel / Éventail |
| L1 / R1 | sections |
| ✕ | jouer / ouvrir |
| △ | options (dossiers, renommer, changer de catégorie, masquer, thème…) |
| □ | déplacer |
| OPTIONS | menu rapide (catalogue de payloads, aide, relancer, vider le cache des jaquettes, arrêter le launcher) |
| ○ | retour |

## Personnaliser
Dans `/data/launcher5` sur la PS5, par FTP :

| Dossier | Contenu |
|---|---|
| `fonds/` | images de fond |
| `musique/` | musiques d'ambiance (ogg, mp3, flac, wav, mod…) |
| `themes/` | thèmes (.json) |
| `jaquettes/` | jaquettes perso : `<ID du jeu>.jpg` ou `.png` (ex. `PPSA01234.jpg`) |
| `/data/payloads/` | tes payloads (.elf) ; une image du même nom devient son icône |

Le launcher recharge tout seul un menu, un thème ou une jaquette modifiés.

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

**Launcher5** is a game launcher for jailbroken PS5 consoles, by **cedsaill**. It brings together PS5, PS4,
PS2, Wii, Xbox 360 and Switch games, homebrew and payloads. On first launch it installs kstuff and ShadowMount and adds
itself to the console startup.

**Launcher5 loads WBFS Wii hard drives directly**: plug your drive into the PS5, your games show up and start,
with no conversion and no copy.

Real covers for every console (PS5, PS4, PS2, Wii, Xbox 360, Switch 1 and 2), Cover Flow, grid, carousel, fan, animated themes, sounds, folders, music, a file explorer
(Xplorer: copy, move and delete games and files between storages), GPU rendering in 4K at 60 fps. The interface
follows the console language (French, English, Spanish, German, Italian, Portuguese).

**Install:** download `launcher5.elf` from [Releases](../../releases) and send
`launcher5.elf` to your ELF loader (port 9021). A *Launcher5* tile is added to the PS5 home screen.
On first launch it asks two questions, *No* preselected: *Add to Payload Manager?* and
*Add launcher5.elf to autoload.txt?* Nothing is added without your consent; your previous `autoload.txt`
is backed up (*Settings › Launcher5 startup › Manual* restores it). If something is missing,
*Settings › Console and help › Console status › ✕ Fix everything* sets it all up again.
Coming from a previous version: accept the update offered in the launcher (or send the new
`launcher5.elf`); your `autoload.txt` and settings are kept.

| Switch 1 | Switch 2 |
|---|---|
| ![Switch 1](docs/switch1-en.jpg) | ![Switch 2](docs/switch2-en.jpg) |

| PS2 games | Wii games |
|---|---|
| ![PS2 games](docs/ps2-en.jpg) | ![Wii games](docs/wii-en.jpg) |

| Xbox 360 games |
|---|
| ![Xbox 360 games](docs/xbox360-en.jpg) |

![Theme gallery](docs/galerie-en.jpg)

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

**Always the latest kstuff-ng:** checked once a day, used at the next boot.

**Your own categories:** △ › Change category › + New category. **Theme gallery:** 73 wallpapers in 4K
and full themes, installed with the controller.

**USB backup:** *Settings › Console and help › Back up to USB* saves settings, favourites, folders, play time,
themes and images; *Restore from USB* brings them back. After a console reset, reinstall your games before restoring.

**Uninstall:** like any app, *Options › Delete* on the Launcher5 tile, or *Settings › Console and help › Uninstall
Launcher5*. Everything is removed, Payload Manager included, and your original `autoload.txt` is restored. No restart needed.

**Payload Manager:** to get Launcher5 there with its icon, add this source in its sources list:
`https://raw.githubusercontent.com/cedsaill3/Launcher5/main/pldmgr/payloads.json`

**Updates:** the launcher checks GitHub once a day; *Settings › Updates › Update* downloads the new version,
verifies its SHA-256 and installs it. It is saved on the console as `/data/launcher5/launcher5.elf`:
**point your autoload to that file** so the console always starts the latest version.

**Controls:** touchpad = Cover Flow / Grid / Carousel / Fan · L1/R1 = sections · ✕ play · △ options ·
□ move · OPTIONS quick menu · ○ back.

**Custom covers:** put `<game ID>.jpg` in `/data/launcher5/jaquettes/` over FTP.

**License:** © 2026 cedsaill. Bundled ELF loaders by John Törnblom (GPL v3), so `launcher5.elf`
is distributed under GPL v3. Cover art belongs to its publishers. Payloads are not bundled: they
are downloaded from their own sources and belong to their authors.
