/*
 * Launcher5 - modele du menu : applications, dossiers, ordre, noms
 * personnalises, elements masques et statistiques d'utilisation.
 *
 * Le menu est enregistre en JSON (menu.json) et peut etre modifie a la
 * manette sur la TV ou depuis le PC.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#pragma once
#include <stdint.h>
#include <time.h>

#define ID_LEN    40
#define NAME_LEN  96
#define PATH_LEN  512

/* Type de contenu */
enum {
  KIND_PS5 = 0,     /* jeu ou application PS5 installe */
  KIND_PS4,         /* jeu PS4 installe */
  KIND_HOMEBREW,    /* homebrew (/data/homebrew) */
  KIND_PAYLOAD,     /* fichier .elf a envoyer au chargeur */
  KIND_MEDIA,       /* application officielle (Netflix, YouTube…) */
  KIND_SYSTEM,      /* raccourci systeme (parametres, accueil PS5) */
  KIND_SWITCH,      /* jeu Switch (dossier des jeux de ProsperoEden) */
  KIND_SWITCH2,     /* jeu Switch 2 */
  KIND_PS2,         /* jeu PS2 (dossiers de jeux de PS5SX2) */
  KIND_WII,         /* jeu Wii (disque dur WBFS, fichiers .wbfs) */
  KIND_X360,        /* jeu Xbox 360 (dossiers de jeux de PS5X360) */
  KIND_COUNT
};

/* Presentation des jeux */
enum { VIEW_FLOW, VIEW_GRID, VIEW_CLASSIC, VIEW_FAN, VIEW_COUNT };
#define SFX_PACKS 5
#define BOOT_SOUNDS 6

/* Precisions sur le contenu */
#define APPF_MEDIA     1   /* lecture video / musique (aussi pour les homebrews) */
#define APPF_EMU       2   /* emulateur */
#define APPF_INSTALLED 4   /* installe comme application : se lance par son identifiant */

/* Categorie choisie a la main (△ › Changer de catégorie), a la place du classement automatique */
enum { CAT_AUTO, CAT_PS5, CAT_PS4, CAT_MEDIA, CAT_HOMEBREW, CAT_EMU, CAT_SWITCH, CAT_SWITCH2, CAT_PS2, CAT_WII, CAT_X360, CAT_COUNT };
/* puis les categories creees par l'utilisateur : CAT_COUNT + 0..UCAT_MAX-1 */
#define UCAT_MAX 8
#define CAT_MAX (CAT_COUNT + UCAT_MAX)

typedef struct App {
  char id[ID_LEN];          /* identifiant unique (ex. PPSA01234, hb:nom, elf:nom) */
  char title[NAME_LEN];     /* nom d'origine */
  char icon[PATH_LEN];      /* chemin de la jaquette (peut etre vide) */
  char path[PATH_LEN];      /* chemin utile au lancement (elf, dossier du homebrew) */
  int  kind;
  int  flags;               /* APPF_... */
  int  kind0;               /* type trouve sur la console (kind suit la categorie choisie) */
  int  forced;              /* CAT_... : categorie choisie a la main, CAT_AUTO sinon */
  char bg[PATH_LEN];        /* image de fond (illustration du jeu, peut etre vide) */
  void *tex;                /* texture de la jaquette (geree par l'interface) */
  void *bgtex;              /* fond flou (gere par l'interface) */
  void *tex_s, *tex_l, *tex_xl; /* tuiles pre-calculees (petite, selectionnee, cover flow) */
  int  tex_failed, bg_failed;
  uint32_t vibe, vibe2;     /* couleurs tirees de la jaquette (theme « couleurs auto ») */
  int  has_vibe;
  void *boxtex;              /* jaquette boite fabriquee (geree par l'interface) */
  int  box_state, box_custom; /* 0 a faire, 1 en cours, 2 prete, 3 impossible */
  long long box_sig;         /* jaquette perso vue lors de la fabrication */
  int  box_pref;             /* jaquette deja preparee sur le disque (prechargement) */
  int  box_later;            /* pas de reponse du reseau : redemandee un peu plus tard */
  char desc[160];            /* payload : description (fiche du gestionnaire de payloads) */
  char cat[48], ver[24];     /* payload : categorie et version ; jeu Switch ou PS2 : cat = emulateur qui l'ouvre */
  int  dup;                  /* double d'une autre application : numero de celle-ci + 1, sinon 0 */
  char serial[16];           /* jeu PS2 : numero du disque (SLES-50330), vide si inconnu ; jeu Wii : RMGP01 ; Xbox 360 : 415608C3 */
} App;

typedef struct Node {
  int is_folder;
  char ref[ID_LEN];         /* application referencee (si ce n'est pas un dossier) */
  char name[NAME_LEN];      /* nom du dossier */
  uint32_t color;           /* couleur du dossier 0xRRGGBB */
  struct Node *items;       /* contenu du dossier */
  int count, cap;
  int mark;                 /* marqueur temporaire (deplacements) */
} Node;

typedef struct Stat {
  char id[ID_LEN];
  int launches;
  time_t last;
  long playtime;            /* temps de jeu cumule, en secondes */
} Stat;

typedef struct Menu {
  App *apps; int napps, capapps;      /* tout ce qui a ete trouve sur la console */
  Node root;                          /* l'accueil (dossier racine) */
  char (*hidden)[ID_LEN]; int nhidden;
  struct { char id[ID_LEN]; char name[NAME_LEN]; } *names; int nnames;
  struct { char id[ID_LEN]; int cat; } *cats; int ncats;   /* categories choisies a la main */
  char ucats[UCAT_MAX][NAME_LEN];     /* categories creees par l'utilisateur (nom vide : place libre) */
  Stat *stats; int nstats;
  char theme[32];                     /* theme choisi */
  int show_folders;                   /* section « Mes dossiers » visible */
  int view;                           /* VIEW_* : presentation des jeux */
  char (*favs)[ID_LEN]; int nfavs;    /* favoris */
  int saver;                          /* economiseur d'ecran apres N minutes (0 = jamais) */
  int sfx_pack;                       /* style des sons d'interface (0..SFX_PACKS-1) */
  int boot_snd;                       /* son de demarrage (0..BOOT_SOUNDS-1, le dernier = aucun) */
  int hide_ip;                        /* ne pas afficher l'adresse IP a l'ecran */
  int scroll_style;                   /* defilement des jaquettes : 0 normal, 1 doux, 2 rapide, 3 elastique */
  int flow_loop;                      /* Cover Flow infini : le dernier jeu est suivi du premier */
  int boxes;                          /* jaquettes boites verticales (sinon icones carrees) */
  int covers_online;                  /* jaquettes officielles telechargees (base Launcher5) */
  int auto_update;                    /* verifier les mises a jour une fois par jour */
} Menu;

/* Applications */
App *menu_add_app(Menu *m, const App *a);
App *menu_find_app(Menu *m, const char *id);
const char *menu_display_name(Menu *m, const App *a);

/* Noeuds (accueil et dossiers) */
Node *node_insert(Node *parent, int index, const Node *n);
void  node_remove(Node *parent, int index, Node *out);
void  node_free(Node *n);
Node *menu_new_folder(Menu *m, Node *parent, int index, const char *name, uint32_t color);

/* Personnalisation */
int  menu_is_hidden(Menu *m, const char *id);
void menu_set_hidden(Menu *m, const char *id, int hidden);
void menu_rename_app(Menu *m, const char *id, const char *name);
int  menu_is_fav(Menu *m, const char *id);
void menu_set_fav(Menu *m, const char *id, int fav);
void menu_set_cat(Menu *m, const char *id, int cat);   /* CAT_AUTO : categorie d'origine */
int  menu_new_cat(Menu *m, const char *name);          /* CAT_... de la nouvelle categorie, -1 : plus de place */
void menu_del_cat(Menu *m, int cat);                   /* son contenu retrouve sa categorie d'origine */

/* Statistiques (sections intelligentes) */
Stat *menu_stat(Menu *m, const char *id, int create);
void  menu_record_launch(Menu *m, const char *id);
int   menu_import_sessions(Menu *m, const char *path);   /* temps de jeu note par le bootstrap */

/* Chargement / enregistrement */
int  menu_load(Menu *m, const char *path);
int  menu_save(Menu *m, const char *path);
void menu_merge_new_apps(Menu *m);    /* ajoute a l'accueil les applications pas encore rangees */
void menu_prune_missing(Menu *m);     /* retire les references vers des applications desinstallees */
void menu_reset(Menu *m);             /* oublie dossiers, noms, masques et stats (garde les applications) */
int  menu_export_catalog(Menu *m, const char *path);  /* liste complete pour le PC (catalog.json) */
