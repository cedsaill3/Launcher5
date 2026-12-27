/*
 * Launcher5 - interface.
 *
 * Mise en page de « game loader » : sections par type de contenu, trois
 * presentations des jaquettes (cover flow en perspective avec reflets,
 * grille, carrousel), illustration du jeu en fond, themes animes.
 * L'accueil est un menu libre avec dossiers, modifiable a la manette.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <dirent.h>
#include <unistd.h>
#ifdef L5_GPU
/* application native : l'appel systeme _exit est interdit, on sort comme une application */
__attribute__((noreturn)) void l5_app_exit(int status);
#define _exit l5_app_exit
#endif
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>

#include "menu.h"
#include "platform.h"
#include "theme.h"
#include "i18n.h"
#include "version.h"
#include "sha256.h"
#include "pldmgr.h"

#ifdef HAVE_MIXER
#include <SDL2/SDL_mixer.h>
#endif
#include <sys/stat.h>
#ifdef __linux__
#include <sys/sysmacros.h>                                   /* major / minor (version PC) */
#endif
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ctype.h>
#include <jansson.h>

/* Horloge du launcher : monotone. Un payload qui remet l'heure de la console a jour
   (ps5-date-time-sync…) ne doit pas faire sauter les messages, animations et delais. */
static Uint32 l5_ticks(void) {
  static long long base = -1;
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  long long ms = (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
  if (base < 0) base = ms;
  return (Uint32)(ms - base + 1);
}
#define SDL_GetTicks() l5_ticks()

extern const unsigned char font_regular[], font_bold[];
extern const unsigned int font_regular_len, font_bold_len;

#define W 1920
#define H 1080
/* Tailles des jaquettes (largeur) : boites verticales ou icones carrees */
#define BOXES 1
/* boitiers en images : la selection se voit a la taille, sans cadre blanc par-dessus */
#define PHOTO_BOX (BOXES && S.base && S.base->case_style == CASE_PHOTO)
#define TH(w) (BOXES ? (w) * 3 / 2 : (w))          /* hauteur d'une jaquette de largeur w (2:3) */
#define TILE (BOXES ? 172 : 230)
#define TILE_SEL (BOXES ? 224 : 300)
#define FLOW (BOXES ? 300 : 400)                   /* jaquette centrale du cover flow */
#define FLOW_SIDE (BOXES ? 200 : 300)              /* jaquettes laterales */
#define FLOW_CY 440       /* centre vertical du cover flow */
#define GRID_COLS (BOXES ? 7 : 6)
#define GRID_CELL (BOXES ? 156 : 210)
#define GRID_GAP 40
#define GRID_ROWH (BOXES ? 278 : 274)
#define GRID_Y 170
#define ED_W 820          /* largeur du studio de theme */
#define GAP 30
#define CAR_X 110
#define CAR_Y 690
#define CAR_BOT (CAR_Y + 300)   /* bas des tuiles du carrousel */
#define MAX_DEPTH 8

/* ------------------------------------------------------------------ */
/* Themes                                                              */
/* ------------------------------------------------------------------ */
static const uint32_t PALETTE[] = {
  0x3d8bfd, 0x7c4dff, 0xe5484d, 0xf76b15, 0xffc53d,
  0x46a758, 0x12a594, 0x0090ff, 0xd6409f, 0x8d8d8d,
};
#define NPALETTE (int)(sizeof PALETTE / sizeof PALETTE[0])

/* ------------------------------------------------------------------ */
/* Sections                                                            */
/* ------------------------------------------------------------------ */
enum { SEC_HOME, SEC_FAV, SEC_PS5, SEC_PS4, SEC_MEDIA, SEC_HB, SEC_EMU, SEC_PAYLOAD, SEC_TOP, SEC_RECENT, SEC_MODS, SEC_XPL, SEC_SYS,
       SEC_NX, SEC_NX2, SEC_PS2, SEC_WII, SEC_X360, SEC_WIIU, SEC_N3DS, SEC_NDS, SEC_USER, SEC_COUNT = SEC_USER + UCAT_MAX };   /* SEC_USER… : categories de l'utilisateur */
static const char *SEC_NAMES[SEC_COUNT] = {
  "Mes dossiers", "Favoris", "Jeux PS5", "Jeux PS4", "Médias", "Homebrews", "Émulateurs", "Payloads", "Plus joués",
  "Récents", "Mods", "Xplorer", "Paramètres", "Switch 1", "Switch 2", "Jeux PS2", "Jeux Wii", "Jeux Xbox 360", "Jeux Wii U", "Jeux 3DS", "Jeux DS"
};
/* ordre d'affichage des sections (« Mes dossiers » apres les emulateurs) */
static const int SEC_ORDER[SEC_COUNT] = { SEC_FAV, SEC_PS5, SEC_PS4, SEC_PS2, SEC_WII, SEC_WIIU, SEC_X360, SEC_NX, SEC_NX2, SEC_N3DS, SEC_NDS,
                                          SEC_USER, SEC_USER + 1, SEC_USER + 2, SEC_USER + 3, SEC_USER + 4, SEC_USER + 5, SEC_USER + 6, SEC_USER + 7,
                                          SEC_MEDIA, SEC_HB, SEC_EMU, SEC_HOME, SEC_PAYLOAD,
                                          SEC_TOP, SEC_RECENT, SEC_MODS, SEC_XPL, SEC_SYS };
static int sec_pos(int s) { int i = 0; while (i < SEC_COUNT - 1 && SEC_ORDER[i] != s) i++; return i; }
#define SEC_TOOL(s) ((s) == SEC_SYS || (s) == SEC_MODS || (s) == SEC_PAYLOAD)   /* outils : le menu Reglages, a part */
#define TW_W 540                                 /* largeur de la liste du menu Reglages */
static int tw_stat;                              /* menu Reglages : la page « Etat de la console » est affichee */
#define SEC_GONE(s) ((s) == SEC_RECENT || (s) == SEC_TOP || (s) == SEC_MEDIA || (s) == SEC_EMU)   /* plus dans le launcher */
static int last_play_sec = SEC_PS5;              /* derniere section de jeux : ○ depuis un outil y revient */
/* sections triees par nom : saut par lettre (L2 / R2) */
#define SEC_SORTED_BY_NAME(s) ((s) != SEC_HOME && (s) != SEC_RECENT && (s) != SEC_TOP)
static const char *KIND_LABEL[KIND_COUNT] = { "JEU PS5", "JEU PS4", "HOMEBREW", "PAYLOAD", "MÉDIA", "RÉGLAGE", "SWITCH 1", "SWITCH 2", "PS2", "WII", "XBOX 360", "WII U", "3DS", "DS" };
#define IS_NX(k) ((k) == KIND_SWITCH || (k) == KIND_SWITCH2)
#define ECAM_KIND(k) ((k) == KIND_WIIU || (k) == KIND_N3DS || (k) == KIND_NDS)   /* jeux ouverts par PS5-ECAM */

/* Un contenu peut apparaitre dans plusieurs sections (ex. VLC : Homebrews et Medias) */
static const int CAT_SEC[CAT_COUNT] = { -1, SEC_PS5, SEC_PS4, SEC_MEDIA, SEC_HB, SEC_EMU, SEC_NX, SEC_NX2, SEC_PS2, SEC_WII, SEC_X360, SEC_WIIU, SEC_N3DS, SEC_NDS };
static int cat_sec(int c) { return c < CAT_COUNT ? CAT_SEC[c] : SEC_USER + c - CAT_COUNT; }
static int sec_match(int sec, const App *a) {
  if (a->forced != CAT_AUTO) return sec == cat_sec(a->forced);   /* categorie choisie a la main : celle-la seulement */
  switch (sec) {
  case SEC_PS5: return a->kind == KIND_PS5;
  case SEC_PS4: return a->kind == KIND_PS4;
  case SEC_MEDIA: return a->kind == KIND_MEDIA || (a->flags & APPF_MEDIA);
  case SEC_HB: return a->kind == KIND_HOMEBREW;
  case SEC_EMU: return (a->flags & APPF_EMU) != 0;
  case SEC_PAYLOAD: return a->kind == KIND_PAYLOAD;
  case SEC_SYS: return a->kind == KIND_SYSTEM;
  case SEC_NX: return a->kind == KIND_SWITCH;
  case SEC_NX2: return a->kind == KIND_SWITCH2;
  case SEC_PS2: return a->kind == KIND_PS2;
  case SEC_WII: return a->kind == KIND_WII;
  case SEC_X360: return a->kind == KIND_X360;
  case SEC_WIIU: return a->kind == KIND_WIIU;
  case SEC_N3DS: return a->kind == KIND_N3DS;
  case SEC_NDS: return a->kind == KIND_NDS;
  }
  return 0;
}

/* ------------------------------------------------------------------ */
/* Etat                                                                */
/* ------------------------------------------------------------------ */
enum { MODE_BROWSE, MODE_CONTEXT, MODE_KEYBOARD, MODE_INFO, MODE_CATALOG, MODE_HELP, MODE_PLDMGR };
enum {
  ACT_LAUNCH, ACT_RENAME, ACT_RESET_NAME,
  ACT_CATEGORY, ACT_CAT0, ACT_CAT_LAST = ACT_CAT0 + CAT_MAX - 1,   /* changer de categorie : ACT_CAT0 + CAT_... */
  ACT_NEWCAT, ACT_NEWCAT_FOR, ACT_RENCAT, ACT_DELCAT,                 /* categories de l'utilisateur */
  ACT_FAV, ACT_UNFAV, ACT_INFO, ACT_SEARCH, ACT_CATALOG,
  ACT_UNINST_KEEP, ACT_UNINST_ALL, ACT_HELP_PAY,
  /* menu rapide (touche OPTIONS) */
  ACT_Q_RESTART, ACT_Q_CACHE, ACT_Q_QUIT, ACT_Q_STOP, ACT_STOP_YES, ACT_STOP_NO, ACT_Q_RESUME, ACT_Q_CATALOG,
  ACT_PW_OFF, ACT_PW_REST, ACT_PW_REBOOT, ACT_PW_NO,                           /* Systeme > Alimentation */
};

typedef struct { App *app; } Entry;
enum { DS_CONSOLE, DS_FLOW, DS_GRID, DS_CLASSIC, DS_FAN, DS_COUNT };   /* ce qui est affiche */
typedef struct { char label[96]; int action; } Choice;
typedef struct { Node *folder; char label[128]; } FolderChoice;
#define menu_alpha(a) (S.th ? (a) * (100 - S.th->menu_tr) / 100 : (a))   /* reglage « Transparence des menus » */
static int nav_on = 1;                           /* panneau de gauche ouvert (au demarrage aussi) */
#define NAV_W 500                                /* largeur du panneau de gauche */
static float nav_t;                              /* 0 ferme -> 1 ouvert : l'ecran de base se range a droite */
static float zoom_sx = 1, zoom_sy = 1;           /* echelle normale de l'ecran, gardee pendant le zoom */
static int sec_cnt[SEC_COUNT];                   /* nombre de jeux par section, pour le panneau */
static char nav_last_id[ID_LEN];                 /* dernier jeu lance : ligne « Reprendre » du panneau */
static void draw_nav(void);
static void draw_mods(void);                     /* section Mods */
static void mods_input(int in);
static void mods_tick(void);
static const char *mods_hint(void);

static struct {
  SDL_Window *win;
  SDL_Renderer *r;
  TTF_Font *f22, *f26, *f30, *f36, *f48, *f84, *fbig;
  SDL_Texture *glow, *shade_left, *shade_bottom;
  Menu menu;
  char menu_path[PATH_LEN];
  int running;
  Theme *th;                          /* theme affiche a l'image en cours (copie de base, couleurs auto) */
  Theme *base;                        /* theme de reference : cur, ou edit pendant l'edition */
  Theme fth;                          /* theme de l'image en cours */
  Theme cur;                          /* style applique (sons, musique) */
  uint32_t acc_now, acc2_now;         /* couleurs affichees (glissent vers celles du jeu) */
  Uint32 sel_since;                   /* moment ou la selection a change */
  int th_ver;                         /* change a chaque modification (caches a refaire) */
  long long menu_sig, theme_sig;      /* fichiers tels que le launcher les connait */
  int tiles_corners;                  /* forme des tuiles deja calculees */

  char (*walls)[THEME_FILE_LEN]; int nwalls;   /* economiseur : fonds des consoles et mes-fonds/ */
  char (*musics)[THEME_FILE_LEN]; int nmusics;
  SDL_Texture *wall; char wall_key[THEME_FILE_LEN];

  int sec;
  int sec_has[SEC_COUNT];
  float tab_x, tab_w;                 /* soulignement anime des sections */
  int sec_sel[SEC_COUNT];
  float scroll, sel_anim, hero_anim;
  float flow_cx;                      /* centre du cover flow (se decale pendant l'edition du theme) */
  float grid_scroll; int grid_top;    /* premiere rangee affichee de la grille */

  /* fond : crossfade entre l'ancienne et la nouvelle illustration */
  SDL_Texture *bg_cur, *bg_prev;
  float bg_fade;

  /* mode leger (dessin sans carte graphique, comme sur PS5) */
  int lite;
  SDL_Texture *bgcache, *tile_glow, *btn_glow;
  App *bg_key_app;
  int bg_key_ver;
  uint32_t bg_key_acc;

  Entry *entries; int nentries, capentries;
  int last_sel_key;

  int mode;
  Choice choices[32]; int nchoices, csel, quick;   /* quick : menu rapide ouvert */
  char ctx_title[NAME_LEN];

  char kb_buf[NAME_LEN]; int kb_row, kb_col, kb_shift, kb_action;
  char kb_title[96];


  char toast[200]; Uint32 toast_until;
  App *launching; Uint32 launch_t;    /* ecran de lancement */
  Uint32 frame;
  float dt;                           /* duree de la derniere image, en secondes */

  struct { float x, y, s, v; } part[70];
  float part_fx[70]; int part_a[70];             /* particules (carte graphique) : position et eclat de l'image */

  /* V2 */
  struct { float x, y, z, px, py; } star[160];      /* hyperespace */
  struct { float y, v; int len, seed; } drop[64];   /* pluie de code */
  SDL_Texture *glyph[36];                           /* lettres de la pluie de code */
  float grid_phase;
  Uint32 last_input;                                /* economiseur d'ecran */
  int saver_on, saver_idx, saver_prev; Uint32 saver_t;
  int no_bootstrap;                              /* tuile ouverte sans le launcher demarre : ecran d'aide */
  Uint32 boot_t0; int boot_done;                    /* intro au demarrage */
  char letter[8]; Uint32 letter_until;              /* saut par lettre */
  char sysline[160]; Uint32 sys_t;                  /* IP, espace libre, temperature */
  SDL_GameController *pads[4];
} S;

/* ------------------------------------------------------------------ */
/* Texte                                                               */
/* ------------------------------------------------------------------ */
typedef struct { char key[200]; TTF_Font *font; uint32_t color; SDL_Texture *tex; int w, h; Uint32 used; } TextCache;
static TextCache tcache[400];

/* Ecran 4K (sortie plus grande que les 1920x1080 du dessin) : chaque texte est rendu avec
   une police deux fois plus grande puis affiche a sa taille normale, donc net a l'ecran.
   Les mesures (largeurs, hauteurs) restent celles des polices normales. */
static struct { TTF_Font *lo, *hi; } HIFONT[8];
static int hidpi;
static TTF_Font *font_hi(TTF_Font *f) {
  if (!hidpi) return NULL;
  for (int i = 0; i < 8; i++) if (HIFONT[i].lo == f) return HIFONT[i].hi;
  return NULL;
}

static SDL_Texture *text_tex(TTF_Font *f, const char *s, uint32_t color, int *w, int *h) {
  if (!s || !*s) return NULL;
  TextCache *slot = NULL, *victim = NULL;
  for (size_t i = 0; i < sizeof tcache / sizeof tcache[0]; i++) {
    TextCache *c = &tcache[i];
    if (c->tex && c->font == f && c->color == color && !strcmp(c->key, s)) { slot = c; break; }
    if (!c->tex) { if (!victim || victim->tex) victim = c; continue; }
    if (!victim || (victim->tex && c->used < victim->used)) victim = c;
  }
  if (!slot) {
    slot = victim;
    if (slot->tex) SDL_DestroyTexture(slot->tex);
    slot->tex = NULL;
    SDL_Color col = { (color >> 16) & 255, (color >> 8) & 255, color & 255, 255 };
    TTF_Font *hf = font_hi(f);
    SDL_Surface *surf = TTF_RenderUTF8_Blended(hf ? hf : f, s, col);
    if (!surf) return NULL;
    slot->tex = SDL_CreateTextureFromSurface(S.r, surf);
    if (hf) { slot->w = (surf->w + 1) / 2; slot->h = (surf->h + 1) / 2; }
    else { slot->w = surf->w; slot->h = surf->h; }
    SDL_FreeSurface(surf);
    snprintf(slot->key, sizeof slot->key, "%s", s);
    slot->font = f; slot->color = color;
  }
  slot->used = S.frame;
  if (w) *w = slot->w;
  if (h) *h = slot->h;
  return slot->tex;
}

/* align : 0 gauche, 1 centre, 2 droite ; maxw > 0 : coupe avec « … » */
static int draw_text_a(TTF_Font *f, const char *s, int x, int y, uint32_t color, int align, int maxw, int alpha) {
  /* marge : remplacer un caractere par « … » peut allonger le texte de 2 octets */
  char buf[208];
  snprintf(buf, 200, "%s", s ? tr(s) : "");
  size_t bl = strlen(buf);                   /* pas de caractere coupe en deux a la fin */
  if (bl == 199) {
    size_t k = bl;
    while (k && ((unsigned char)buf[k - 1] & 0xC0) == 0x80) k--;
    if (k && (unsigned char)buf[k - 1] >= 0xC0) buf[k - 1] = 0;
  }
  int w, h;
  if (maxw > 0) {
    TTF_SizeUTF8(f, buf, &w, &h);
    while (w > maxw && strlen(buf) > 1) {
      size_t l = strlen(buf);
      char *end = buf + l - 1;
      if (l > 3 && !strcmp(end - 2, "…")) end -= 3;
      while (end > buf && ((unsigned char)*end & 0xC0) == 0x80) end--;
      strcpy(end, "…");
      TTF_SizeUTF8(f, buf, &w, &h);
    }
  }
  SDL_Texture *t = text_tex(f, buf, color, &w, &h);
  if (!t) return 0;
  if (align == 1) x -= w / 2;
  else if (align == 2) x -= w;
  SDL_SetTextureAlphaMod(t, alpha);
  SDL_Rect d = { x, y, w, h };
  SDL_RenderCopy(S.r, t, NULL, &d);
  SDL_SetTextureAlphaMod(t, 255);
  return w;
}
static int draw_text(TTF_Font *f, const char *s, int x, int y, uint32_t c, int align, int maxw) {
  return draw_text_a(f, s, x, y, c, align, maxw, 255);
}
/* Detecteur de blocage : chaque etape de la boucle principale note ou elle en est ; un
   fil a part verifie que la boucle avance et, sinon, ecrit l'etape dans le journal. */
volatile const char *l5_where = "demarrage";
static volatile Uint32 loop_ticks;
#define WHERE(s) (l5_where = (s))
static int watchdog(void *u) {
  (void)u;
  Uint32 last = loop_ticks, since = SDL_GetTicks();
  int told = 0;
  for (;;) {
    SDL_Delay(500);
    Uint32 now = SDL_GetTicks();
    if (loop_ticks != last) {
      if (told) plat_log("blocage termine apres %u s (%s)", (now - since) / 1000, (const char *)l5_where);
      last = loop_ticks; since = now; told = 0;
    } else if (!told && now - since > 5000) {
      plat_log("blocage : la boucle ne tourne plus depuis 5 s, etape : %s", (const char *)l5_where);
      told = 1;
    } else if (told == 1 && now - since > 30000) {
      plat_log("blocage : toujours bloque apres 30 s, etape : %s", (const char *)l5_where);
      told = 2;
    }
  }
  return 0;
}
/* Capture d'ecran : le fichier cache/capture (pose par FTP) demande une image de l'ecran,
   enregistree en 1920x1080 dans captures/capture.png */
static void capture_check(void) {
  static Uint32 next;
  if (SDL_GetTicks() < next) return;
  next = SDL_GetTicks() + 400;
  char req[PATH_LEN], out[PATH_LEN];
  snprintf(req, sizeof req, "%s/cache/capture", plat_data_dir());
  if (access(req, F_OK)) return;
  remove(req);
  int ow, oh;
  if (SDL_GetRendererOutputSize(S.r, &ow, &oh)) return;
  SDL_Surface *full = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32, SDL_PIXELFORMAT_ARGB8888);
  SDL_Surface *img = SDL_CreateRGBSurfaceWithFormat(0, W, H, 32, SDL_PIXELFORMAT_ARGB8888);
  if (full && img && !SDL_RenderReadPixels(S.r, NULL, SDL_PIXELFORMAT_ARGB8888, full->pixels, full->pitch)) {
    SDL_SetSurfaceBlendMode(full, SDL_BLENDMODE_NONE);
    SDL_BlitScaled(full, NULL, img, NULL);
    snprintf(out, sizeof out, "%s/captures", plat_data_dir());
    mkdir(out, 0755);
    snprintf(out, sizeof out, "%s/captures/capture.png", plat_data_dir());
    plat_log("capture d'ecran : %s", IMG_SavePNG(img, out) ? "echec" : "enregistree");
  }
  if (full) SDL_FreeSurface(full);
  if (img) SDL_FreeSurface(img);
}
static void present(void) { WHERE("affichage de l'image (GPU)"); capture_check(); SDL_RenderPresent(S.r); WHERE("apres affichage"); }

/* lissage independant de la fluidite : k = part parcourue en 1/60 s */
static float ease(float k) { return 1.0f - powf(1.0f - k, S.dt * 60.0f); }

static int text_w(TTF_Font *f, const char *s) { int w = 0, h; TTF_SizeUTF8(f, tr(s), &w, &h); return w; }

/* ------------------------------------------------------------------ */
/* Formes et effets                                                    */
/* ------------------------------------------------------------------ */
static void set_color(uint32_t c, int a) {
  SDL_SetRenderDrawColor(S.r, (c >> 16) & 255, (c >> 8) & 255, c & 255, a);
}

/* Formes arrondies : tout est envoye en un seul appel (bien plus rapide sans
   carte graphique que des centaines de lignes et de points separes). */
static void fill_round(int x, int y, int w, int h, int rad, uint32_t c, int a) {
  if (w <= 0 || h <= 0) return;
  set_color(c, a);
  if (rad * 2 > h) rad = h / 2;
  if (rad * 2 > w) rad = w / 2;
  if (rad > 255) rad = 255;
  if (rad < 0) rad = 0;
  SDL_Rect r[1 + 2 * 255];
  int n = 0;
  r[n++] = (SDL_Rect){ x, y + rad, w, h - 2 * rad };
  for (int i = 0; i < rad; i++) {
    float dy = rad - i - 0.5f;
    int dx = (int)(rad - sqrtf((float)rad * rad - dy * dy) + 0.5f);
    r[n++] = (SDL_Rect){ x + dx, y + i, w - 2 * dx, 1 };
    r[n++] = (SDL_Rect){ x + dx, y + h - 1 - i, w - 2 * dx, 1 };
  }
  SDL_RenderFillRects(S.r, r, n);
}

static void outline_round(int x, int y, int w, int h, int rad, int thick, uint32_t c, int a) {
  enum { MAXP = 4096 };
  static SDL_Point p[MAXP];
  SDL_Rect sides[4 * 8];
  int np = 0, ns = 0;
  set_color(c, a);
  if (thick > 8) thick = 8;
  for (int t = 0; t < thick; t++) {
    int X = x - t, Y = y - t, Wd = w + 2 * t, Hd = h + 2 * t, R = rad + t;
    if (R * 2 > Hd) R = Hd / 2;
    if (R * 2 > Wd) R = Wd / 2;
    sides[ns++] = (SDL_Rect){ X + R, Y, Wd - 2 * R, 1 };
    sides[ns++] = (SDL_Rect){ X + R, Y + Hd - 1, Wd - 2 * R, 1 };
    sides[ns++] = (SDL_Rect){ X, Y + R, 1, Hd - 2 * R };
    sides[ns++] = (SDL_Rect){ X + Wd - 1, Y + R, 1, Hd - 2 * R };
    int steps = R * 2 + 2;                       /* assez de points pour un arc sans trou */
    for (int k = 0; k <= steps && R > 0; k++) {
      if (np + 4 > MAXP) { SDL_RenderDrawPoints(S.r, p, np); np = 0; }
      float ang = k * (3.14159f / 2) / steps;
      int ox = (int)(R - R * cosf(ang) + 0.5f), oy = (int)(R - R * sinf(ang) + 0.5f);
      p[np++] = (SDL_Point){ X + ox, Y + oy };
      p[np++] = (SDL_Point){ X + Wd - 1 - ox, Y + oy };
      p[np++] = (SDL_Point){ X + ox, Y + Hd - 1 - oy };
      p[np++] = (SDL_Point){ X + Wd - 1 - ox, Y + Hd - 1 - oy };
    }
  }
  SDL_RenderFillRects(S.r, sides, ns);
  if (np) SDL_RenderDrawPoints(S.r, p, np);
}

static uint32_t shade(uint32_t c, float k) {
  int r = (int)(((c >> 16) & 255) * k), g = (int)(((c >> 8) & 255) * k), b = (int)((c & 255) * k);
  return (uint32_t)((r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b));
}

static uint32_t hash_color(const char *s) {
  uint32_t h = 2166136261u;
  while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
  return PALETTE[h % NPALETTE];
}

/* Halo lumineux : texture ronde degradee, dessinee en mode additif */
static SDL_Texture *make_glow_n(int n) {
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, n, n, 32, SDL_PIXELFORMAT_ARGB8888);
  Uint32 *px = s->pixels;
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++) {
      float dx = (x - n / 2 + 0.5f) / (n / 2), dy = (y - n / 2 + 0.5f) / (n / 2);
      float d = sqrtf(dx * dx + dy * dy), a = d >= 1 ? 0 : (1 - d) * (1 - d);
      px[y * (s->pitch / 4) + x] = (Uint32)(a * 255) << 24 | 0xffffff;
    }
  SDL_Texture *t = SDL_CreateTextureFromSurface(S.r, s);
  SDL_FreeSurface(s);
  SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD);
  return t;
}
static SDL_Texture *make_glow(void) { return make_glow_n(256); }

/* Degrade d'assombrissement (gauche->droite ou bas->haut) */
static SDL_Texture *make_shade(int horizontal) {
  int n = 256;
  SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, horizontal ? n : 1, horizontal ? 1 : n, 32, SDL_PIXELFORMAT_ARGB8888);
  Uint32 *px = s->pixels;
  for (int i = 0; i < n; i++) {
    float t = (float)i / (n - 1);
    float a = horizontal ? powf(1 - t, 1.4f) * 0.92f : powf(t, 1.6f) * 0.95f;
    px[i] = (Uint32)(a * 255) << 24;
  }
  SDL_Texture *t = SDL_CreateTextureFromSurface(S.r, s);
  SDL_FreeSurface(s);
  SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
  return t;
}

/* intensite des halos du theme */
static int ga(int a) { return a * S.th->glow / 100; }

/* arrondi des tuiles (a la taille d'une tuile selectionnee) */
static int tile_rad(void) {                      /* boitiers : coins a peine arrondis, comme le plastique */
  static const int R[] = { 0, 18, 44 };
  return BOXES ? (S.th->corners ? 10 : 0) : R[S.th->corners];
}

static void glow(int cx, int cy, int radius, uint32_t color, int alpha) {
  SDL_SetTextureColorMod(S.glow, (color >> 16) & 255, (color >> 8) & 255, color & 255);
  SDL_SetTextureAlphaMod(S.glow, alpha);
  SDL_Rect d = { cx - radius, cy - radius, radius * 2, radius * 2 };
  SDL_RenderCopy(S.r, S.glow, NULL, &d);
}

static void soft_line(float x0, float y0, float x1, float y1, float w, uint32_t c, int a0, int a1);
static void soft_dot(float x, float y, float r, uint32_t c, int a);
static int flow_looping(void);

/* ------------------------------------------------------------------ */
/* Contenu des sections                                                */
/* ------------------------------------------------------------------ */

static void push_entry(Entry e) {
  if (S.nentries == S.capentries) {
    S.capentries = S.capentries ? S.capentries * 2 : 64;
    S.entries = realloc(S.entries, sizeof(Entry) * S.capentries);
  }
  S.entries[S.nentries++] = e;
}

static int cmp_recent(const void *a, const void *b) {
  Stat *x = menu_stat(&S.menu, ((const Entry *)a)->app->id, 0), *y = menu_stat(&S.menu, ((const Entry *)b)->app->id, 0);
  time_t tx = x ? x->last : 0, ty = y ? y->last : 0;
  return ty > tx ? 1 : ty < tx ? -1 : 0;
}
static int cmp_playtime(const void *a, const void *b) {
  Stat *x = menu_stat(&S.menu, ((const Entry *)a)->app->id, 0), *y = menu_stat(&S.menu, ((const Entry *)b)->app->id, 0);
  long tx = x ? x->playtime : 0, ty = y ? y->playtime : 0;
  return ty > tx ? 1 : ty < tx ? -1 : 0;
}
static int cmp_name(const void *a, const void *b) {
  return strcasecmp(menu_display_name(&S.menu, ((const Entry *)a)->app), menu_display_name(&S.menu, ((const Entry *)b)->app));
}

/* ------------------------------------------------------------------ */
/* Tags automatiques (d'apres les statistiques) et filtre (touche □)   */
/* ------------------------------------------------------------------ */
enum { FIL_ALL, FIL_NEW, FIL_NEVER, FIL_RARE, FIL_RECENT, FIL_ABANDONED, FIL_COUNT };
static const char *FILTER_NAMES[FIL_COUNT] = { "Tous", "Nouveaux", "Jamais joués", "Peu joués", "Joués récemment", "Abandonnés" };

/* dossier ou fichier du jeu sur la console (taille, date d'installation) */
static void app_dir(App *a, char *out, size_t n) {
  out[0] = 0;
  if (!a || a->kind == KIND_SYSTEM) return;
  if (a->path[0]) snprintf(out, n, "%s", a->path);
  else if ((a->flags & APPF_INSTALLED) || a->kind == KIND_PS5 || a->kind == KIND_PS4 || a->kind == KIND_MEDIA) snprintf(out, n, "/user/app/%s", a->id);
}

static time_t app_installed(App *a) {            /* date d'installation (fichiers du jeu), gardee en memoire */
  static struct { App *a; time_t t; } IC[512];
  static int n, napps = -1;
  if (napps != S.menu.napps) { n = 0; napps = S.menu.napps; }
  for (int i = 0; i < n; i++) if (IC[i].a == a) return IC[i].t;
  struct stat sb;
  char d[PATH_LEN];
  app_dir(a, d, sizeof d);
  const char *p = d[0] && !access(d, F_OK) ? d : a->icon;
  time_t t = p[0] && !stat(p, &sb) ? sb.st_mtime : 0;
  if (n < 512) { IC[n].a = a; IC[n].t = t; n++; }
  return t;
}

static int app_tag(App *a, int f) {
  if (f == FIL_ALL) return 1;
  if (!a || a->kind == KIND_SYSTEM) return 0;
  Stat *st = menu_stat(&S.menu, a->id, 0);
  int played = st && st->launches > 0;
  time_t now = time(NULL), t;
  switch (f) {
  case FIL_NEW: t = app_installed(a); return !played && t && now - t < 7 * 86400;
  case FIL_NEVER: return !played;
  case FIL_RARE: return played && st->launches <= 2 && st->playtime < 3600;
  case FIL_RECENT: return played && st->last && now - st->last < 7 * 86400;
  case FIL_ABANDONED: return played && st->last && now - st->last > 60 * 86400;
  }
  return 1;
}

static const char *sec_name(int s) { return s >= SEC_USER ? S.menu.ucats[s - SEC_USER] : SEC_NAMES[s]; }
/* Icones des sections : icones/<pack>/<nom>.png, sinon celles de Launcher5, sinon le symbole ci-dessus.
   Un pack se fait en copiant le dossier icones/Launcher5 sous un autre nom et en changeant ses images. */
#define ICON_PACK "Launcher5"
static SDL_Texture *icon_tex(const char *name) {   /* icone par nom de fichier (sans .png) */
  static struct { char name[24]; SDL_Texture *t; } cache[40];
  static int n;
  static char pack[48];
  const char *want = S.base && S.base->icons[0] && !strchr(S.base->icons, '/') && strcmp(S.base->icons, "..") ? S.base->icons : ICON_PACK;
  if (strcmp(pack, want)) {                      /* autre pack : tout est recharge */
    for (int i = 0; i < n; i++) if (cache[i].t) SDL_DestroyTexture(cache[i].t);
    n = 0;
    snprintf(pack, sizeof pack, "%s", want);
  }
  for (int i = 0; i < n; i++) if (!strcmp(cache[i].name, name)) return cache[i].t;
  if (n == (int)(sizeof cache / sizeof cache[0])) return NULL;
  snprintf(cache[n].name, sizeof cache[n].name, "%s", name);
  cache[n].t = NULL;
  char path[PATH_LEN];
  for (int k = 0; k < 2 && !cache[n].t; k++) {
    snprintf(path, sizeof path, "%s/icones/%s/%s.png", plat_data_dir(), k ? ICON_PACK : pack, name);
    SDL_Surface *im = IMG_Load(path);
    if (!im) continue;
    cache[n].t = SDL_CreateTextureFromSurface(S.r, im);
    SDL_FreeSurface(im);
    if (cache[n].t) SDL_SetTextureBlendMode(cache[n].t, SDL_BLENDMODE_BLEND);
  }
  return cache[n++].t;
}
static SDL_Texture *sec_icon_tex(int s) {
  static const char *const FILE_OF[SEC_USER] = { "dossiers", "favoris", "ps5", "ps4", "medias", "homebrews", "emulateurs", "payloads",
                                                 "plus-joues", "recents", "mods", "fichiers", "systeme", "switch", "switch2", "ps2", "wii", "xbox360", "wiiu", "3ds", "ds" };
  return s >= 0 && s < SEC_USER ? icon_tex(FILE_OF[s]) : NULL;
}
static int draw_icon_tex(SDL_Texture *t, int cx, int cy, int sz, uint32_t tint, int alpha) {
  if (!t) return 0;
  SDL_Rect d = { cx - sz / 2, cy - sz / 2, sz, sz };
  SDL_SetTextureColorMod(t, (tint >> 16) & 255, (tint >> 8) & 255, tint & 255);
  SDL_SetTextureAlphaMod(t, alpha);
  SDL_RenderCopy(S.r, t, NULL, &d);
  SDL_SetTextureColorMod(t, 255, 255, 255);
  SDL_SetTextureAlphaMod(t, 255);
  return 1;
}
/* icone d'une section centree en (cx, cy), taille sz ; 0 si aucune image (le symbole reste) */
static int draw_sec_icon(int s, int cx, int cy, int sz, uint32_t tint, int alpha) { return draw_icon_tex(sec_icon_tex(s), cx, cy, sz, tint, alpha); }
/* une des sections de console (jeux d'une plateforme) */
static int sec_is_console(int s) {
  return s == SEC_PS5 || s == SEC_PS4 || s == SEC_PS2 || s == SEC_WII || s == SEC_WIIU ||
         s == SEC_X360 || s == SEC_NX || s == SEC_NX2 || s == SEC_N3DS || s == SEC_NDS;
}
/* Prospero Store installe sur la console (sinon NULL) : pour l'ouvrir depuis une section vide */
static App *prospero_store(void) {
  for (int i = 0; i < S.menu.napps; i++) {
    App *a = &S.menu.apps[i];
    if (!(a->flags & APPF_INSTALLED)) continue;
    int p = 0, st = 0;
    for (const char *c = a->title; *c; c++) {
      if (!strncasecmp(c, "prospero", 8)) p = 1;
      if (!strncasecmp(c, "store", 5)) st = 1;
    }
    if (p && st) return a;
  }
  return NULL;
}
/* message quand une section console est vide : dit quoi/ou installer */
static const char *empty_hint(void) {
  switch (S.sec) {
    case SEC_PS5:  return "Aucun jeu PS5.  Installe tes jeux (ShadowMount) pour les voir ici.";
    case SEC_PS4:  return "Aucun jeu PS4.  Installe tes jeux (ShadowMount) pour les voir ici.";
    case SEC_PS2:  return "Aucun jeu PS2.  Émulateur PS5SX2 (Prospero Store) ; jeux dans /data/PCSX2/games ou sur USB.";
    case SEC_WII:  return "Aucun jeu Wii.  Émulateur Porpoise (Prospero Store) ; disque WBFS ou fichiers .wbfs.";
    case SEC_WIIU: return "Aucun jeu Wii U.  PS5-ECAM (Prospero Store) ; jeux dans /data/cemu/games.";
    case SEC_X360: return "Aucun jeu Xbox 360.  Émulateur (Prospero Store) ; jeux dans /data/xbox360.";
    case SEC_NX:   return "Aucun jeu Switch.  ProsperoEden (Prospero Store) ; ROMs dans /data/prosperoeden/roms.";
    case SEC_NX2:  return "Aucun jeu Switch 2.  Mariachii (Prospero Store) ; ROMs .nup/.nro dans /data/mariachii/roms.";
    case SEC_N3DS: return "Aucun jeu 3DS.  PS5-ECAM (Prospero Store) ; jeux dans /data/azahar/games.";
    case SEC_NDS:  return "Aucun jeu DS.  PS5-ECAM (Prospero Store) ; jeux dans /data/melonds/games.";
  }
  if (S.sec >= SEC_USER) return "Ajoute des jeux avec △ › Changer de catégorie.";
  return "Lance des jeux pour remplir cette section.";
}
#define EMPTY_HINT empty_hint()

/* --- Recherche (L3 / R3 ou △ › Rechercher) : jeux, homebrews, payloads, reglages --- */
static char search_q[NAME_LEN];                  /* recherche en cours (vide : aucune) */

/* Transition douce : le contenu glisse un court instant (section, vue) */
static Uint32 tr_t;
static int tr_dx, tr_dy;
static void transition(int dx, int dy) { tr_t = SDL_GetTicks(); tr_dx = dx; tr_dy = dy; if (!tr_t) tr_t = 1; }
static int tr_offset(int *dx, int *dy) {          /* 1 tant que la transition dure */
  *dx = *dy = 0;
  if (!tr_t) return 0;
  float k = (SDL_GetTicks() - tr_t) / 240.0f;
  if (k >= 1) { tr_t = 0; return 0; }
  float r = (1 - k) * (1 - k) * (1 - k);          /* ralentit en arrivant */
  *dx = (int)(tr_dx * r); *dy = (int)(tr_dy * r);
  return 1;
}

/* Parallaxe : le fond (prepare un peu plus large que l'ecran) glisse avec la selection */
#define PAR 64
static float par_x;

/* minuscules, accents retires : « Éte » trouve « ete » */
static void fold(const char *s, char *out, size_t n) {
  static const char *const FROM[] = { "à", "â", "ä", "á", "ã", "é", "è", "ê", "ë", "î", "ï", "í", "ô", "ö", "ó", "õ", "ù", "û", "ü", "ú",
                                      "ç", "ñ", "À", "Â", "Ä", "É", "È", "Ê", "Ë", "Î", "Ï", "Ô", "Ö", "Ù", "Û", "Ü", "Ç", "ß" };
  static const char TO[] = "aaaaaeeeeiiioooouuuucnaaaeeeeiioouuucs";
  size_t k = 0;
  while (*s && k + 1 < n) {
    int done = 0;
    if ((unsigned char)*s >= 0xC0)
      for (size_t i = 0; i < sizeof FROM / sizeof FROM[0]; i++) {
        size_t l = strlen(FROM[i]);
        if (!strncmp(s, FROM[i], l)) { out[k++] = TO[i]; s += l; done = 1; break; }
      }
    if (!done) { out[k++] = (char)tolower((unsigned char)*s); s++; }
  }
  out[k] = 0;
}

static int search_match(App *a, const char *q) {
  char fq[NAME_LEN], f[NAME_LEN];
  fold(q, fq, sizeof fq);
  if (!fq[0]) return 0;
  fold(menu_display_name(&S.menu, a), f, sizeof f);
  if (strstr(f, fq)) return 1;
  fold(a->title, f, sizeof f);
  if (strstr(f, fq)) return 1;
  fold(a->id, f, sizeof f);
  return strstr(f, fq) != NULL;
}

static int search_count(const char *q) {
  int n = 0;
  for (int i = 0; i < S.menu.napps; i++)
    if (search_match(&S.menu.apps[i], q)) n++;
  return n;
}

/* payload installe par Launcher5 (/data/payloads) */
static int pay_ours(const App *a) {
  char d[PATH_LEN];
  snprintf(d, sizeof d, "%s/data/payloads/", plat_root());
  return a->kind == KIND_PAYLOAD && !strncmp(a->path, d, strlen(d));
}
/* copie d'un autre gestionnaire remplacee par celle de Launcher5 (meme nom) : masquee */
static int pay_shadowed(const App *a) {
  if (a->dup && a->dup <= S.menu.napps) return 1;   /* homebrew en double : un seul montre */
  if (a->kind != KIND_PAYLOAD || pay_ours(a)) return 0;
  for (int i = 0; i < S.menu.napps; i++) {
    const App *o = &S.menu.apps[i];
    if (o != a && pay_ours(o) && !strcasecmp(o->title, a->title)) return 1;
  }
  return 0;
}

static void build_entries(void) {
  if (search_q[0] && !SEC_TOOL(S.sec)) {   /* resultats de la recherche, toutes sections confondues */
    S.nentries = 0;
    for (int i = 0; i < S.menu.napps; i++) {
      App *a = &S.menu.apps[i];
      if (pay_shadowed(a) || !search_match(a, search_q)) continue;
      Entry e = { a };
      push_entry(e);
    }
    qsort(S.entries, S.nentries, sizeof(Entry), cmp_name);
    return;
  }
  S.nentries = 0;
  for (int i = 0; i < S.menu.napps; i++) {
    App *a = &S.menu.apps[i];
    if (S.sec == SEC_RECENT || S.sec == SEC_TOP) {
      Stat *st = menu_stat(&S.menu, a->id, 0);
      if (!st || !(S.sec == SEC_RECENT ? st->last : st->playtime)) continue;
    } else if (S.sec == SEC_FAV) {
      if (!menu_is_fav(&S.menu, a->id)) continue;
    } else if (!sec_match(S.sec, a)) continue;
    if (pay_shadowed(a)) continue;
    Entry e = { a };
    push_entry(e);
  }
  qsort(S.entries, S.nentries, sizeof(Entry),
        S.sec == SEC_RECENT ? cmp_recent : S.sec == SEC_TOP ? cmp_playtime : cmp_name);
  if ((S.sec == SEC_RECENT || S.sec == SEC_TOP) && S.nentries > 20) S.nentries = 20;
}

static void update_sections(void) {
  time_t last = 0;
  nav_last_id[0] = 0;
  for (int s = 0; s < SEC_COUNT; s++) { S.sec_has[s] = 0; sec_cnt[s] = 0; }
  for (int i = 0; i < S.menu.napps; i++) {
    App *a = &S.menu.apps[i];
    int shown = !pay_shadowed(a);
    for (int s = 1; s < SEC_COUNT; s++) if (sec_match(s, a)) { S.sec_has[s] = 1; sec_cnt[s] += shown; }
    Stat *st = menu_stat(&S.menu, a->id, 0);
    if (st && st->last) { S.sec_has[SEC_RECENT] = 1; sec_cnt[SEC_RECENT] += shown; }
    if (st && st->playtime) { S.sec_has[SEC_TOP] = 1; sec_cnt[SEC_TOP] += shown; }
    if (menu_is_fav(&S.menu, a->id)) { S.sec_has[SEC_FAV] = 1; sec_cnt[SEC_FAV] += shown; }
    if (st && st->last > last && shown && a->kind != KIND_PAYLOAD && a->kind != KIND_SYSTEM) {
      last = st->last;
      snprintf(nav_last_id, sizeof nav_last_id, "%s", a->id);
    }
  }
  if (sec_cnt[SEC_RECENT] > 20) sec_cnt[SEC_RECENT] = 20;   /* les listes s'arretent a 20 */
  if (sec_cnt[SEC_TOP] > 20) sec_cnt[SEC_TOP] = 20;
  for (int c = 0; c < UCAT_MAX; c++) S.sec_has[SEC_USER + c] = S.menu.ucats[c][0] != 0;   /* meme vides */
  S.sec_has[SEC_MODS] = 1;                       /* patchs de jeux */
  /* sections de console : toujours visibles, meme vides (affichent alors ou installer) */
  S.sec_has[SEC_PS5] = S.sec_has[SEC_PS4] = S.sec_has[SEC_PS2] = S.sec_has[SEC_WII] =
    S.sec_has[SEC_WIIU] = S.sec_has[SEC_X360] = S.sec_has[SEC_NX] = S.sec_has[SEC_NX2] =
    S.sec_has[SEC_N3DS] = S.sec_has[SEC_NDS] = 1;
}

static int *cur_sel(void) { return &S.sec_sel[S.sec]; }
static void clamp_sel(void) {
  int *s = cur_sel();
  if (*s >= S.nentries) *s = S.nentries - 1;
  if (*s < 0) *s = 0;
}
static Entry *selected(void) {
  int s = *cur_sel();
  return (s >= 0 && s < S.nentries) ? &S.entries[s] : NULL;
}

static long long file_sig(const char *path) {
  struct stat st;
  if (stat(path, &st)) return 0;
  return (long long)st.st_mtime * 1000003LL + (long long)st.st_size;
}

static const char *active_line(void);
static void toast(const char *msg) {
  snprintf(S.toast, sizeof S.toast, "%s", msg);
  S.toast_until = SDL_GetTicks() + 3000;
}
static void save(void) {
  if (menu_save(&S.menu, S.menu_path)) toast("⚠ Impossible d'enregistrer le menu");
  S.menu_sig = file_sig(S.menu_path);
}

/* ------------------------------------------------------------------ */
/* Images                                                              */
/* ------------------------------------------------------------------ */
static SDL_Texture *load_tex(const char *path) {  /* charge une image */
  if (!path || !path[0]) return NULL;
  SDL_Surface *s = IMG_Load(path);
  if (!s) return NULL;
  SDL_Texture *t = SDL_CreateTextureFromSurface(S.r, s);
  SDL_FreeSurface(s);
  return t;
}

/* Couleur dominante et vive d'une image : teintes ponderees par leur eclat */
static uint32_t hsv_rgb(float h, float s, float v) {
  h = fmodf(h, 360.0f); if (h < 0) h += 360.0f;
  float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.0f, 2) - 1)), m = v - c, r, g, b;
  if (h < 60) { r = c; g = x; b = 0; } else if (h < 120) { r = x; g = c; b = 0; }
  else if (h < 180) { r = 0; g = c; b = x; } else if (h < 240) { r = 0; g = x; b = c; }
  else if (h < 300) { r = x; g = 0; b = c; } else { r = c; g = 0; b = x; }
  return (uint32_t)((int)((r + m) * 255) << 16 | (int)((g + m) * 255) << 8 | (int)((b + m) * 255));
}

static void compute_vibe(App *a, SDL_Surface *src) {
  SDL_Surface *s = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ARGB8888, 0);
  if (!s) return;
  float bins[36] = { 0 };
  int step = s->w > 64 ? s->w / 64 : 1;
  for (int y = 0; y < s->h; y += step) {
    Uint32 *row = (Uint32 *)((Uint8 *)s->pixels + y * s->pitch);
    for (int x = 0; x < s->w; x += step) {
      Uint32 p = row[x];
      float r = ((p >> 16) & 255) / 255.0f, g = ((p >> 8) & 255) / 255.0f, b = (p & 255) / 255.0f;
      float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn;
      if (d < 0.15f || mx < 0.2f || ((p >> 24) & 255) < 128) continue;   /* gris, sombre, transparent */
      float h = mx == r ? 60 * fmodf((g - b) / d, 6) : mx == g ? 60 * ((b - r) / d + 2) : 60 * ((r - g) / d + 4);
      if (h < 0) h += 360;
      bins[(int)(h / 10) % 36] += (d / mx) * mx;
    }
  }
  SDL_FreeSurface(s);
  int best = 0;
  float total = 0;
  for (int i = 0; i < 36; i++) { total += bins[i]; if (bins[i] > bins[best]) best = i; }
  if (total < 1) return;                       /* image sans couleur vive : on garde le theme */
  float h = best * 10 + 5;
  a->vibe = hsv_rgb(h, 0.85f, 1.0f);
  a->vibe2 = hsv_rgb(h + 150, 0.75f, 1.0f);
  a->has_vibe = 1;
}

/* Icone carree (icon0) */
static SDL_Texture *cover(App *a) {
  if (a->tex || a->tex_failed) return a->tex;
  SDL_Surface *s = a->icon[0] ? IMG_Load(a->icon) : NULL;
  if (s && (a->kind0 == KIND_PS2 || a->kind0 == KIND_WII || a->kind0 == KIND_X360 || ECAM_KIND(a->kind0)) && s->h > s->w) {   /* jaquette verticale : le haut, au format carre */
    SDL_Surface *q = SDL_CreateRGBSurfaceWithFormat(0, s->w, s->w, 32, SDL_PIXELFORMAT_ARGB8888);
    if (q) { SDL_BlitSurface(s, &(SDL_Rect){ 0, 0, s->w, s->w }, q, NULL); SDL_FreeSurface(s); s = q; }
  }
  if (s) {
    if (!a->has_vibe) compute_vibe(a, s);
    a->tex = SDL_CreateTextureFromSurface(S.r, s);
    SDL_FreeSurface(s);
  }
  if (!a->tex) a->tex_failed = 1;
  return a->tex;
}

static void draw_card_contents(App *a, int w, int h);

static void mask_corners(int w, int h, int rad) {
  if (rad <= 0) return;
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_NONE);
  SDL_SetRenderDrawColor(S.r, 0, 0, 0, 0);
  for (int i = 0; i < rad; i++) {
    float dy = rad - i - 0.5f;
    int dx = (int)(rad - sqrtf((float)rad * rad - dy * dy) + 0.5f);
    if (dx <= 0) continue;
    SDL_RenderDrawLine(S.r, 0, i, dx - 1, i);
    SDL_RenderDrawLine(S.r, w - dx, i, w - 1, i);
    SDL_RenderDrawLine(S.r, 0, h - 1 - i, dx - 1, h - 1 - i);
    SDL_RenderDrawLine(S.r, w - dx, h - 1 - i, w - 1, h - 1 - i);
  }
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
}

/* ------------------------------------------------------------------ */
/* Jaquettes « boite » : la PS5 ne fournit qu'une icone carree et une   */
/* illustration large. On fabrique une jaquette verticale (illustration */
/* recadree + icone) sur un fil a part, gardee en cache sur le disque.  */
/* Une jaquette perso dans jaquettes/<ID>.jpg ou .png passe en premier. */
/* ------------------------------------------------------------------ */
#define BOXW 300
#define BOXH 450
static void drop_tiles(App *a);

static struct {
  SDL_mutex *mx;
  int busy, done, custom, online, offline, prefetch;
  char id[ID_LEN], bg[PATH_LEN], icon[PATH_LEN], mine[2][PATH_LEN], cache[PATH_LEN], off[PATH_LEN], none[PATH_LEN], serial[16];
  int ps2;                                       /* 1 : jeu PS2, 2 : jeu Wii, 3 : jeu Xbox 360, 4 : Wii U, 5 : 3DS, 6 : DS */
  int kind;                                      /* categorie ou le jeu est range */
  int later; Uint32 again;                       /* pas de reponse : a redemander, pas avant « again » */
  char title[NAME_LEN], alt[PATH_LEN];           /* jaquette trouvee par le nom : cache/<id>.k<categorie> */
  SDL_Surface *out;
} BX;

static SDL_Surface *argb(SDL_Surface *s) {       /* charge -> format unique ARGB8888 */
  if (!s) return NULL;
  if (s->format->format == SDL_PIXELFORMAT_ARGB8888) return s;
  SDL_Surface *c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ARGB8888, 0);
  SDL_FreeSurface(s);
  return c;
}

/* reduction lissee (par moities puis bilineaire) */
static void stretch_smooth(SDL_Surface *src, SDL_Rect sr, SDL_Surface *dst, SDL_Rect *dr) {
  int dw = dr ? dr->w : dst->w, dh = dr ? dr->h : dst->h;
  SDL_Surface *cur = src, *tmp = NULL;
  while (sr.w > dw * 2 && sr.h > dh * 2) {
    SDL_Surface *n = SDL_CreateRGBSurfaceWithFormat(0, sr.w / 2, sr.h / 2, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!n) break;
    SDL_SoftStretchLinear(cur, &sr, n, NULL);
    if (tmp) SDL_FreeSurface(tmp);
    cur = tmp = n;
    sr = (SDL_Rect){ 0, 0, n->w, n->h };
  }
  SDL_SoftStretchLinear(cur, &sr, dst, dr);
  if (tmp) SDL_FreeSurface(tmp);
}

static SDL_Rect crop_to(SDL_Surface *s, int w, int h) {   /* recadrage centre au format w:h */
  SDL_Rect r = { 0, 0, s->w, s->h };
  if ((long)s->w * h > (long)s->h * w) { r.w = s->h * w / h; r.x = (s->w - r.w) / 2; }
  else { r.h = s->w * h / w; r.y = (s->h - r.h) / 2; }
  return r;
}

static void darken(SDL_Surface *s, int x0, int y0, int w, int h, int rad, float k) {
  Uint32 *px = s->pixels;
  int pitch = s->pitch / 4;
  for (int y = y0; y < y0 + h; y++) {
    if (y < 0 || y >= s->h) continue;
    for (int x = x0; x < x0 + w; x++) {
      if (x < 0 || x >= s->w) continue;
      int dx = x < x0 + rad ? x0 + rad - x : x >= x0 + w - rad ? x - (x0 + w - rad - 1) : 0;
      int dy = y < y0 + rad ? y0 + rad - y : y >= y0 + h - rad ? y - (y0 + h - rad - 1) : 0;
      if (dx * dx + dy * dy > rad * rad) continue;
      Uint32 p = px[y * pitch + x];
      int r = (int)(((p >> 16) & 255) * k), g = (int)(((p >> 8) & 255) * k), b = (int)((p & 255) * k);
      px[y * pitch + x] = 0xff000000u | (Uint32)(r << 16 | g << 8 | b);
    }
  }
}

/* Jaquette fabriquee facon boitier : l'illustration en pleine page, ou a defaut
   l'icone sur toute la largeur devant un fond flou de ses couleurs. Le bas est
   assombri pour le titre, le bandeau PS5 / PS4 est ajoute a l'affichage. */
static SDL_Surface *box_compose(const char *bg, const char *icon) {
  SDL_Surface *art = bg[0] ? argb(IMG_Load(bg)) : NULL;
  SDL_Surface *ic = !art && icon[0] ? argb(IMG_Load(icon)) : NULL;
  if (!art && !ic) return NULL;
  SDL_Surface *d = SDL_CreateRGBSurfaceWithFormat(0, BOXW, BOXH, 32, SDL_PIXELFORMAT_ARGB8888);
  if (d && art) stretch_smooth(art, crop_to(art, BOXW, BOXH), d, NULL);
  else if (d) {
    SDL_Surface *sm = SDL_CreateRGBSurfaceWithFormat(0, 12, 18, 32, SDL_PIXELFORMAT_ARGB8888);
    if (sm) {                                    /* fond : l'icone tres floutee */
      stretch_smooth(ic, crop_to(ic, 12, 18), sm, NULL);
      SDL_SoftStretchLinear(sm, NULL, d, NULL);
      SDL_FreeSurface(sm);
    }
    darken(d, 0, 0, BOXW, BOXH, 0, 0.55f);
    SDL_Rect r = { 0, (BOXH - BOXW) / 2 - 18, BOXW, BOXW };
    stretch_smooth(ic, (SDL_Rect){ 0, 0, ic->w, ic->h }, d, &r);
  }
  if (d) for (int y = BOXH * 58 / 100; y < BOXH; y++) {   /* bas assombri pour le titre */
    float k = 1 - 0.75f * (y - BOXH * 58 / 100) / (float)(BOXH * 42 / 100);
    darken(d, 0, y, BOXW, 1, 0, k);
  }
  if (art) SDL_FreeSurface(art);
  if (ic) SDL_FreeSurface(ic);
  return d;
}

/* Base de jaquettes Launcher5 sur GitHub : index.txt (identifiant -> jeu) puis c/<jeu>.jpg.
   Les serveurs Sony sont souvent bloques (DNS anti mises a jour), GitHub non. */
#define COVERS_URL "https://raw.githubusercontent.com/cedsaill3/Launcher5-covers/main/"
static char *cov_index;                          /* "\nPPSA01234 10000229\n..." */
static int cov_index_tried;
static const char *covers_url(void) {           /* L5_COVERS_URL : base locale pour les essais */
  const char *e = getenv("L5_COVERS_URL");
  return e && *e ? e : COVERS_URL;
}

static int recent_file(const char *path, int days) {
  struct stat st;
  return !stat(path, &st) && time(NULL) - st.st_mtime < (time_t)days * 86400;
}

/* 1 index pret, -1 indisponible (pas de reseau ou base absente) */
static int covers_index(void) {
  if (cov_index) return 1;
  char path[PATH_LEN];
  snprintf(path, sizeof path, "%s/cache/index.txt", plat_data_dir());
  if (!recent_file(path, 7) && !cov_index_tried) {   /* rafraichi chaque semaine */
    cov_index_tried = 1;
    unsigned char *d; size_t n;
    char url[300];
    snprintf(url, sizeof url, "%sindex.txt", covers_url());
    long code = plat_https_get(url, &d, &n, 8 << 20);
    if (code == 200) {
      FILE *f = fopen(path, "wb");
      if (f) { fwrite(d, 1, n, f); fclose(f); }
      free(d);
    }
  }
  FILE *f = fopen(path, "rb");
  if (!f) return -1;                             /* base pas encore en ligne : on reessaiera plus tard */
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *buf = n > 0 ? malloc((size_t)n + 2) : NULL;
  if (buf) {
    buf[0] = '\n';
    buf[1 + fread(buf + 1, 1, (size_t)n, f)] = 0;
  }
  fclose(f);
  cov_index = buf;
  return buf ? 1 : -1;
}

/* Jaquette de la base. 1 : trouvee, 0 : ce jeu n'en a pas, -1 : pas de reseau */
/* Wikipedia refuse les demandes trop serrees : une a la fois, espacees */
static long wiki_get(const char *url, unsigned char **d, size_t *n, size_t max) {
  static Uint32 last;
  Uint32 t = SDL_GetTicks();
  if (last && t - last < 1000) SDL_Delay(1000 - (t - last));
  long code = plat_https_get(url, d, n, max);
  last = SDL_GetTicks();
  return code == 429 || code >= 500 ? 0 : code;   /* 0 : a redemander plus tard */
}

static int cover_part(const char *url, SDL_Surface **out, int front) {
  unsigned char *d; size_t n;
  long code = strstr(url, ".wikimedia.org/") ? wiki_get(url, &d, &n, 4 << 20) : plat_https_get(url, &d, &n, 4 << 20);
  if (!code) return -1;
  if (code != 200) return 0;
  SDL_Surface *s = argb(IMG_Load_RW(SDL_RWFromConstMem(d, (int)n), 1));
  free(d);
  if (!s) return 0;
  SDL_Surface *b = SDL_CreateRGBSurfaceWithFormat(0, BOXW, BOXH, 32, SDL_PIXELFORMAT_ARGB8888);
  SDL_Rect r = crop_to(s, BOXW, BOXH);
  if (front && s->w > s->h) {                    /* boite depliee (dos, tranche, devant) : le devant, a droite */
    int fw = s->h * 135 / 190;
    r.x = s->w - fw + (fw - r.w) / 2;
    if (front == 2) { r.x = s->w - fw; r.w = fw; }   /* Xbox 360 : le titre va souvent d'un bord a l'autre, rien n'est coupe */
  }
  if (b) stretch_smooth(s, r, b, NULL);
  SDL_FreeSurface(s);
  if (!b) return 0;
  *out = b;
  return 1;
}
static int cover_from(const char *url, SDL_Surface **out) { return cover_part(url, out, 0); }

/* Jaquette d'un jeu Wii, par son identifiant : base GameTDB, dans la langue de la console si
   elle existe, sinon celle du disque */
static int wii_cover(const char *id, SDL_Surface **out) {
  static const char *const MINE[L_COUNT] = { "FR", "EN", "ES", "DE", "IT", "PT" };
  const char *c = id[3] == 'E' || id[3] == 'N' ? "US" : id[3] == 'J' ? "JA" : id[3] == 'K' ? "KO" : id[3] == 'D' ? "DE" : id[3] == 'F' ? "FR"
                : id[3] == 'I' ? "IT" : id[3] == 'S' ? "ES" : MINE[i18n_lang()];
  const char *try[4] = { c, "EN", "US", "JA" };
  const char *e = getenv("L5_WII_COVERS_URL");
  *out = NULL;
  for (int k = 0; k < 2; k++)
    for (int i = 0; i < 4; i++) {
      if (i && !strcmp(try[i], c)) continue;
      char url[256];
      snprintf(url, sizeof url, "%s%s/%s/%s.png", e && *e ? e : "https://art.gametdb.com/wii/", k ? "cover" : "coverfullHQ", try[i], id);
      int r = cover_part(url, out, 1);
      if (r) return r;
    }
  return 0;
}

/* Jaquette d'un jeu Wii U, 3DS ou DS, par le numero sur sa boite : GameTDB, comme PS5-ECAM */
static int tdb_cover(const char *sys, const char *id, SDL_Surface **out) {
  static const char *const MINE[L_COUNT] = { "FR", "EN", "ES", "DE", "IT", "PT" };
  char r = id[3];
  const char *c = r == 'E' || r == 'N' ? "US" : r == 'J' ? "JA" : r == 'K' ? "KO" : r == 'D' ? "DE" : r == 'F' ? "FR"
                : r == 'I' ? "IT" : r == 'S' ? "ES" : MINE[i18n_lang()];
  const char *try[4] = { c, "EN", "US", "JA" };
  *out = NULL;
  for (int i = 0; i < 4; i++) {
    if (i && !strcmp(try[i], c)) continue;
    char url[160];
    snprintf(url, sizeof url, "https://art.gametdb.com/%s/coverHQ/%s/%s.jpg", sys, try[i], id);
    int k = cover_part(url, out, 0);
    if (k) return k;
  }
  return 0;
}

/* Jaquette d'un jeu Xbox 360, par son numero : XboxUnity, la base qu'utilise PS5X360. Elle en a
   souvent plusieurs : l'officielle la mieux notee, au format boite depliee de preference. */
static int x360_cover(const char *id, SDL_Surface **out) {
  char url[160];
  unsigned char *d; size_t n;
  *out = NULL;
  snprintf(url, sizeof url, "https://xboxunity.net/Resources/Lib/CoverInfo.php?titleid=%s", id);
  long code = plat_https_get(url, &d, &n, 2 << 20);
  if (!code) return -1;
  if (code != 200) return code >= 500 ? -1 : 0;
  json_t *j = json_loadb((const char *)d, n, 0, NULL), *c;
  free(d);
  if (!j) return 0;
  char best[3][16] = { "", "", "" };
  int note[3] = { -1, -1, -1 };
  size_t i;
  json_array_foreach(json_object_get(j, "Covers"), i, c) {
    const char *cid = json_string_value(json_object_get(c, "CoverID")), *of = json_string_value(json_object_get(c, "Official")), *ra = json_string_value(json_object_get(c, "Rating"));
    if (!cid || !cid[0] || strlen(cid) > 12 || strspn(cid, "0123456789") != strlen(cid)) continue;
    int v = (of && of[0] == '1' ? 1000 : 0) + (ra ? atoi(ra) : 0);
    for (int k = 0; k < 3; k++)
      if (v > note[k]) {
        for (int m = 2; m > k; m--) { note[m] = note[m - 1]; memcpy(best[m], best[m - 1], sizeof best[m]); }
        note[k] = v;
        snprintf(best[k], sizeof best[k], "%s", cid);
        break;
      }
  }
  json_decref(j);
  for (int k = 0; k < 3 && best[k][0]; k++) {
    snprintf(url, sizeof url, "https://xboxunity.net/Resources/Lib/Cover.php?size=large&cid=%s", best[k]);
    int r = cover_part(url, out, 2);
    if (r) return r;
  }
  return 0;
}

/* Noms officiels des jeux Wii (GameTDB), redemandes chaque mois */
static struct { SDL_atomic_t state; } WN;        /* 0 a faire, 1 en cours, 2 recus, 3 fini */
static int wii_names_thread(void *u) {
  static const char *const CODE[L_COUNT] = { "FR", "EN", "ES", "DE", "IT", "PT" };
  char p[PATH_LEN], tmp[PATH_LEN + 8], url[128];
  (void)u;
  wii_titles_path(p, sizeof p);
  snprintf(tmp, sizeof tmp, "%s.tmp", p);
  snprintf(url, sizeof url, "https://www.gametdb.com/wiitdb.txt?LANG=%s", CODE[i18n_lang()]);
  unsigned char *d; size_t n;
  long code = plat_https_get(url, &d, &n, 4 << 20);
  int ok = 0;
  if (code == 200) {
    FILE *f = n > 10000 ? fopen(tmp, "w") : NULL;
    if (f) { ok = fwrite(d, 1, n, f) == n; ok &= !fclose(f); if (ok) ok = !rename(tmp, p); else remove(tmp); }
  }
  if (code) free(d);
  plat_log("noms des jeux Wii : %s", ok ? "recus" : "pas recus, ceux du disque sont gardes");
  SDL_AtomicSet(&WN.state, ok ? 2 : 3);
  return 0;
}
static void wii_names_tick(void) {
  int s = SDL_AtomicGet(&WN.state);
  if (s == 2) { scan_wii_titles(&S.menu); SDL_AtomicSet(&WN.state, 3); }
  if (s) return;
  int any = 0;
  for (int i = 0; i < S.menu.napps && !any; i++) any = S.menu.apps[i].kind0 == KIND_WII;
  if (!any || !S.menu.covers_online) return;
  char p[PATH_LEN];
  wii_titles_path(p, sizeof p);
  if (recent_file(p, 30)) { SDL_AtomicSet(&WN.state, 3); return; }
  SDL_AtomicSet(&WN.state, 1);
  SDL_Thread *t = SDL_CreateThread(wii_names_thread, "noms wii", NULL);
  if (t) SDL_DetachThread(t); else SDL_AtomicSet(&WN.state, 3);
}

/* Jaquette d'un jeu PS2, par le numero de son disque : la meme base que PS5SX2 */
static int ps2_cover(const char *serial, SDL_Surface **out) {
  char url[256];
  const char *e = getenv("L5_PS2_COVERS_URL");
  *out = NULL;
  snprintf(url, sizeof url, "%s%s.jpg", e && *e ? e : "https://raw.githubusercontent.com/xlenore/ps2-covers/main/covers/default/", serial);
  return cover_from(url, out);
}

/* ------------------------------------------------------------------ */
/* Jaquettes trouvees par le nom du jeu : GameTDB pour la Switch, puis  */
/* l'image de la boite sur Wikipedia pour toutes les consoles           */
/* ------------------------------------------------------------------ */
/* nom reduit a ses lettres et chiffres, sans accents : « Pokémon™ : Épée » -> « pokemonepee » */
static void name_key(const char *s, char *o, size_t n) {
  static const char AC[65] = "aaaaaaaceeeeiiiidnooooo.ouuuuypsaaaaaaaceeeeiiiidnooooo.ouuuuypy";
  size_t k = 0;
  for (const unsigned char *c = (const unsigned char *)s; *c && k + 4 < n; c++) {
    if (*c == 0xC3 && c[1] >= 0x80 && c[1] < 0xC0) { char a = AC[*++c - 0x80]; if (a != '.') o[k++] = a; }
    else if (*c == '&') { memcpy(o + k, "and", 3); k += 3; }
    else if (*c < 0x80 && isalnum(*c)) o[k++] = (char)tolower(*c);
  }
  o[k] = 0;
}

static void url_text(const char *s, char *o, size_t n) {
  size_t k = 0;
  for (const unsigned char *c = (const unsigned char *)s; *c && k + 4 < n; c++)
    if (isalnum(*c)) o[k++] = (char)*c; else k += (size_t)snprintf(o + k, n - k, "%%%02X", *c);
  o[k] = 0;
}

/* image entiere, ramenee au format des boitiers (le logo de la console est sur le bord) */
static int cover_whole(const char *url, SDL_Surface **out) {
  unsigned char *d; size_t n;
  long code = plat_https_get(url, &d, &n, 4 << 20);
  if (!code) return -1;
  if (code != 200) return 0;
  SDL_Surface *s = argb(IMG_Load_RW(SDL_RWFromConstMem(d, (int)n), 1));
  free(d);
  if (!s) return 0;
  SDL_Surface *b = SDL_CreateRGBSurfaceWithFormat(0, BOXW, BOXH, 32, SDL_PIXELFORMAT_ARGB8888);
  SDL_Rect r = { 0, 0, s->w, s->h };
  int ok = b && s->w * 10 < s->h * 9, red = 0;
  static const int PT[6][2] = { { 50, 12 }, { 50, 93 }, { 4, 50 }, { 96, 50 }, { 4, 85 }, { 96, 85 } };
  for (int i = 0; i < 6; i++) {                  /* fond rouge uni « Nintendo eShop » : jeu sans vraie boite */
    Uint32 c = ((Uint32 *)s->pixels)[(s->h * PT[i][1] / 100) * (s->pitch / 4) + s->w * PT[i][0] / 100];
    red += ((c >> 16) & 255) > 160 && ((c >> 8) & 255) < 40 && (c & 255) < 50;
  }
  if (red == 6) ok = 0;
  if (ok) stretch_smooth(s, r, b, NULL);
  SDL_FreeSurface(s);
  if (!ok) { if (b) SDL_FreeSurface(b); return red == 6 ? 2 : 0; }
  *out = b;
  return 1;
}

/* « AABPA = Mario Kart 8 Deluxe » : liste GameTDB des jeux Switch, redemandee chaque mois */
static int nx_cover(const char *title, SDL_Surface **out) {
  static char *list;
  static Uint32 retry;
  if (!list) {
    char p[PATH_LEN];
    snprintf(p, sizeof p, "%s/cache/switch-noms.txt", plat_data_dir());
    if (!recent_file(p, 30) && (!retry || SDL_TICKS_PASSED(SDL_GetTicks(), retry))) {
      unsigned char *d; size_t n;
      retry = SDL_GetTicks() + 600000;
      if (plat_https_get("https://www.gametdb.com/switchtdb.txt?LANG=EN", &d, &n, 8 << 20) == 200) {
        FILE *f = n > 10000 ? fopen(p, "wb") : NULL;
        if (f) { size_t w = fwrite(d, 1, n, f); if (fclose(f) || w != n) remove(p); }
        free(d);
      }
    }
    FILE *f = fopen(p, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > 0 && (list = malloc((size_t)n + 1))) list[fread(list, 1, (size_t)n, f)] = 0;
    fclose(f);
    if (!list) return -1;
  }
  char want[NAME_LEN], key[NAME_LEN], t[NAME_LEN], ids[4][8];
  name_key(title, want, sizeof want);
  if (!want[0]) return 0;
  /* le nom exact ; sinon une compilation qui contient le jeu (« Super Mario Galaxy + Super Mario Galaxy 2 ») */
  static const char *const MINE[L_COUNT] = { "FR", "EN", "ES", "DE", "IT", "PT" };
  const char *mine = MINE[i18n_lang()], *const REG[5] = { mine, "EN", "US", "FR", "JA" };
  for (int pass = 0; pass < 2; pass++) {
    int n = 0;
    for (const char *l = list; l && *l && n < 4; l = strchr(l, '\n'), l = l ? l + 1 : NULL) {
      size_t len = strcspn(l, "\r\n");
      if (len < 9 || len - 8 >= sizeof t || strncmp(l + 5, " = ", 3)) continue;
      memcpy(t, l + 8, len - 8); t[len - 8] = 0;
      int hit = 0;
      if (!pass) { name_key(t, key, sizeof key); hit = !strcmp(key, want); }
      else if (strstr(t, " + "))
        for (char *a = t; a && !hit; ) {
          char *e = strstr(a, " + ");
          if (e) *e = 0;
          name_key(a, key, sizeof key);
          hit = !strcmp(key, want);
          a = e ? e + 3 : NULL;
        }
      if (hit) { memcpy(ids[n], l, 5); ids[n++][5] = 0; }
    }
    for (int i = 0; i < n; i++)
      for (int k = 0; k < 2; k++)
        for (int g = 0; g < 5; g++) {
          if (g && !strcmp(REG[g], mine)) continue;
          char url[160];
          snprintf(url, sizeof url, "https://art.gametdb.com/switch/%s/%s/%s.jpg", k ? "coverHQ" : "coverM", REG[g], ids[i]);
          int r = cover_whole(url, out);
          if (r == 2) { k = 2; break; }          /* image « eShop » : les autres sont pareilles */
          if (r) return r;
        }
  }
  return 0;
}

static int year_in(const char *s) {              /* « 2023 video game » -> 2023 */
  for (; s && *s; s++)
    if ((!strncmp(s, "19", 2) || !strncmp(s, "20", 2)) && isdigit((unsigned char)s[2]) && isdigit((unsigned char)s[3]) && !isdigit((unsigned char)s[4])) return atoi(s);
  return 0;
}

/* La page du jeu doit porter exactement son nom ; si plusieurs jeux ont le meme, le plus recent
   pour les consoles d'aujourd'hui, le plus ancien pour la PS2 et la Wii. */
static int wiki_cover(const char *title, int kind, SDL_Surface **out) {
  char want[NAME_LEN], key[NAME_LEN], clean[NAME_LEN], q[NAME_LEN * 3 + 4], url[NAME_LEN * 3 + 400], pic[600] = "";
  size_t k = 0;
  for (const char *c = title; *c && k + 1 < sizeof clean; c++) {   /* sans ™ ® © */
    if (!strncmp(c, "\xE2\x84\xA2", 3)) { c += 2; continue; }
    if (!strncmp(c, "\xC2\xAE", 2) || !strncmp(c, "\xC2\xA9", 2)) { c++; continue; }
    clean[k++] = *c;
  }
  clean[k] = 0;
  name_key(clean, want, sizeof want);
  if (!want[0]) return 0;
  url_text(clean, q, sizeof q);
  snprintf(url, sizeof url, "https://en.wikipedia.org/w/api.php?action=query&format=json&generator=search&gsrlimit=10&gsrsearch=%s%%20video%%20game"
           "&prop=pageimages%%7Cpageprops&ppprop=wikibase-shortdesc&piprop=thumbnail&pithumbsize=500&pilicense=any&pilimit=10", q);
  unsigned char *d; size_t n;
  long code = wiki_get(url, &d, &n, 1 << 20);
  if (code != 200) return -1;
  json_t *j = json_loadb((const char *)d, n, 0, NULL), *pg;
  free(d);
  const char *id;
  int old = kind == KIND_PS2 || kind == KIND_WII || kind == KIND_X360 || ECAM_KIND(kind), best = 0, found = 0;
  json_object_foreach(json_object_get(json_object_get(j, "query"), "pages"), id, pg) {
    const char *t = json_string_value(json_object_get(pg, "title"));
    const char *ds = json_string_value(json_object_get(json_object_get(pg, "pageprops"), "wikibase-shortdesc"));
    json_t *o = json_object_get(pg, "thumbnail");
    const char *src = json_string_value(json_object_get(o, "source"));
    if (!t) continue;
    const char *par = strstr(t, " (");
    char base[NAME_LEN];
    snprintf(base, sizeof base, "%.*s", (int)(par ? (size_t)(par - t) : strlen(t)), t);
    name_key(base, key, sizeof key);
    if (strcmp(key, want)) continue;
    if (!(par && strstr(par, "game")) && !(ds && (strstr(ds, "game") || strstr(ds, "Game")))) continue;
    if (ds && (strstr(ds, "series") || strstr(ds, "franchise") || strstr(ds, "film"))) continue;
    int y = par ? year_in(par) : 0;
    if (!y) y = year_in(ds);
    if (found && (!y || (best && (old ? y >= best : y <= best)))) continue;
    best = y; found = 1;
    /* le bon jeu, mais sans image de boite : rien plutot que la boite d'un autre */
    pic[0] = 0;
    if (src && strlen(src) < sizeof pic && json_integer_value(json_object_get(o, "width")) * 10 < json_integer_value(json_object_get(o, "height")) * 9)
      snprintf(pic, sizeof pic, "%s", src);
  }
  json_decref(j);
  return pic[0] ? cover_from(pic, out) : 0;
}

/* « The Last of Us Remastered » -> « The Last of Us » : nom sans l'edition. 0 : rien a retirer */
static int plain_title(const char *title, char *o, size_t n) {
  static const char *const ED[] = { "game of the year edition", "complete edition", "definitive edition", "digital deluxe edition", "deluxe edition",
    "ultimate edition", "gold edition", "premium edition", "standard edition", "enhanced edition", "anniversary edition", "special edition",
    "director's cut", "directors cut", "remastered", "goty edition", "goty", "ps4 & ps5", "ps4 and ps5", "ps4", "ps5", "edition" };
  int cut = 0;
  snprintf(o, n, "%s", title);
  for (int again = 1; again; ) {
    size_t l = strlen(o);
    while (l && (strchr(" -:([)]", o[l - 1]) || !strncmp(o + (l > 2 ? l - 3 : 0), "\xE2\x80\x93", 3) || !strncmp(o + (l > 2 ? l - 3 : 0), "\xE2\x84\xA2", 3)))
      l -= (unsigned char)o[l - 1] < 0x80 ? 1 : 3;
    o[l] = 0;
    again = 0;
    for (size_t i = 0; i < sizeof ED / sizeof *ED && !again; i++) {
      size_t e = strlen(ED[i]);
      if (l > e + 2 && strchr(" (-:[", o[l - e - 1]) && !strcasecmp(o + l - e, ED[i])) { o[l - e] = 0; cut = again = 1; }
    }
  }
  return cut && o[0];
}

/* Jeu PS5 pas encore dans la liste de la base : son numero est aussi dans sa fiche */
static int concept_cover(const char *id, SDL_Surface **out) {
  char p[PATH_LEN], url[256];
  if (strncmp(id, "PPSA", 4)) return 0;
  snprintf(p, sizeof p, "%s/user/appmeta/%s/param.json", plat_root(), id);
  json_t *j = json_load_file(p, 0, NULL);
  const char *c = json_string_value(json_object_get(j, "conceptId"));
  int r = 0;
  if (c && strlen(c) >= 5 && strlen(c) < 16 && strspn(c, "0123456789") == strlen(c) && strcmp(c, id + 4)) {
    snprintf(url, sizeof url, "%sc/%s.jpg", covers_url(), c);
    r = cover_from(url, out);
  }
  json_decref(j);
  return r;
}

/* 1 : image sans le bandeau de la console, 2 : jaquette complete, 0 : aucune, -1 : pas de reseau */
static int cover_by_name(const char *id, const char *title, int kind, SDL_Surface **out) {
  int r = 0, net = 0;
  *out = NULL;
  if (kind == KIND_PS5 && (r = concept_cover(id, out)) > 0) return 1;
  net |= r < 0;
  if (kind == KIND_SWITCH && (r = nx_cover(title, out)) > 0) return 2;
  net |= r < 0;
  if ((r = wiki_cover(title, kind, out)) > 0) return 1;
  net |= r < 0;
  char plain[NAME_LEN];
  if (!r && plain_title(title, plain, sizeof plain)) {
    if (kind == KIND_SWITCH && (r = nx_cover(plain, out)) > 0) return 2;
    if ((r = wiki_cover(plain, kind, out)) > 0) return 1;
    net |= r < 0;
  }
  return net ? -1 : 0;
}

/* logo du bandeau Switch 2, pris une fois sur Wikimedia Commons et garde dans le cache */
#define LOGO_NX2 "https://upload.wikimedia.org/wikipedia/commons/thumb/c/ce/Nintendo_Switch_2_logo_transparent_without_text.svg/500px-Nintendo_Switch_2_logo_transparent_without_text.svg.png"
static int logo_ready(void) {
  char p[PATH_LEN];
  unsigned char *d; size_t n;
  snprintf(p, sizeof p, "%s/cache/logo-switch2.png", plat_data_dir());
  if (access(p, R_OK) == 0) return 1;
  if (wiki_get(LOGO_NX2, &d, &n, 1 << 20) != 200) return 0;
  SDL_Surface *s = argb(IMG_Load_RW(SDL_RWFromConstMem(d, (int)n), 1));
  free(d);
  if (!s) return 0;
  SDL_Surface *t = NULL;                         /* ramene a 40 points de haut, par moyenne : net a petite taille */
  int th = 40, tw = s->w * th / s->h, ok = 0;
  if (s->h >= th && (t = SDL_CreateRGBSurfaceWithFormat(0, tw, th, 32, SDL_PIXELFORMAT_ARGB8888))) {
    for (int y = 0; y < th; y++)
      for (int x = 0; x < tw; x++) {
        int x0 = x * s->w / tw, x1 = (x + 1) * s->w / tw, y0 = y * s->h / th, y1 = (y + 1) * s->h / th, a = 0, c = 0;
        for (int v = y0; v < y1; v++) for (int u = x0; u < x1; u++, c++) a += (int)(((Uint32 *)s->pixels)[v * (s->pitch / 4) + u] >> 24);
        ((Uint32 *)t->pixels)[y * (t->pitch / 4) + x] = ((Uint32)(c ? a / c : 0) << 24) | 0xffffff;
      }
    ok = !IMG_SavePNG(t, p);
    SDL_FreeSurface(t);
  }
  SDL_FreeSurface(s);
  return ok;
}

static int official_cover(const char *id, SDL_Surface **out) {
  *out = NULL;
  if (strlen(id) != 9) return 0;                 /* PPSA01234 */
  for (int i = 0; i < 9; i++) if (i < 4 ? !isupper((unsigned char)id[i]) : !isdigit((unsigned char)id[i])) return 0;
  int r = covers_index();
  if (r <= 0) return r;
  char key[16], concept[16] = "";
  snprintf(key, sizeof key, "\n%s ", id);
  const char *l = strstr(cov_index, key);
  if (!l) return 0;
  l += strlen(key);
  for (int i = 0; i < 15 && isdigit((unsigned char)l[i]); i++) { concept[i] = l[i]; concept[i + 1] = 0; }
  if (!concept[0]) return 0;
  char url[256];
  snprintf(url, sizeof url, "%sc/%s.jpg", covers_url(), concept);
  return cover_from(url, out);
}

static int box_worker(void *u) {
  (void)u;
  for (;;) {
    char id[ID_LEN], bg[PATH_LEN], icon[PATH_LEN], mine[2][PATH_LEN], cache[PATH_LEN], off[PATH_LEN], none[PATH_LEN], serial[16] = "", title[NAME_LEN], alt[PATH_LEN];
    int ps2 = 0, kind = 0;
    SDL_LockMutex(BX.mx);
    int go = BX.busy && !BX.done, online = BX.online;
    if (go) {
      memcpy(id, BX.id, sizeof id); memcpy(bg, BX.bg, sizeof bg); memcpy(icon, BX.icon, sizeof icon);
      memcpy(mine, BX.mine, sizeof mine); memcpy(cache, BX.cache, sizeof cache);
      memcpy(off, BX.off, sizeof off); memcpy(none, BX.none, sizeof none);
      memcpy(serial, BX.serial, sizeof serial); ps2 = BX.ps2;
      memcpy(title, BX.title, sizeof title); memcpy(alt, BX.alt, sizeof alt); kind = BX.kind;
    }
    SDL_UnlockMutex(BX.mx);
    if (!go) { SDL_Delay(15); continue; }
    SDL_Surface *s = NULL;
    int custom = 0, later = 0;
    for (int i = 0; i < 2 && !s; i++)            /* jaquette perso */
      if (access(mine[i], R_OK) == 0 && (s = argb(IMG_Load(mine[i])))) {
        SDL_Surface *d = SDL_CreateRGBSurfaceWithFormat(0, BOXW, BOXH, 32, SDL_PIXELFORMAT_ARGB8888);
        if (d) stretch_smooth(s, crop_to(s, BOXW, BOXH), d, NULL);
        SDL_FreeSurface(s);
        s = d; custom = 1;
      }
    if (!s && ps2 && icon[0] && (s = argb(IMG_Load(icon)))) {   /* jaquette PS2 deja prise par PS5SX2 */
      SDL_Surface *d = SDL_CreateRGBSurfaceWithFormat(0, BOXW, BOXH, 32, SDL_PIXELFORMAT_ARGB8888);
      if (d) stretch_smooth(s, crop_to(s, BOXW, BOXH), d, NULL);
      SDL_FreeSurface(s);
      if ((s = d)) custom = 3;
    }
    if (!s && online && !IS_NX(kind) && (!ps2 || serial[0])) {   /* jaquette officielle : en cache, sinon telechargee */
      if (access(off, R_OK) == 0) {
        s = argb(IMG_Load(off));
        if (s && (s->w != BOXW || s->h != BOXH)) { SDL_FreeSurface(s); s = NULL; }
      }
      if (!s && !BX.offline && !recent_file(none, 7)) {   /* « pas de jaquette » redemande chaque semaine */
        int r = ps2 >= 4 ? tdb_cover(ps2 == 4 ? "wiiu" : ps2 == 5 ? "3ds" : "ds", serial, &s) : ps2 == 3 ? x360_cover(serial, &s) : ps2 == 2 ? wii_cover(serial, &s) : ps2 ? ps2_cover(serial, &s) : official_cover(id, &s);
        if (r > 0) { IMG_SaveJPG(s, off, 90); plat_log("jaquette officielle : %s", id); }
        else if (r == 0) { FILE *f = fopen(none, "w"); if (f) fclose(f); }   /* pas de jaquette : on ne redemande pas */
        else { BX.offline = 1; plat_log("jaquettes officielles : pas d'acces a la base (GitHub)"); }
      }
      if (s) custom = ps2 ? 3 : 2;               /* officielle : sous le bandeau, sans titre ; PS2, Wii et Xbox 360 ont le leur */
    }
    if (!s && online && alt[0]) {                /* sinon par le nom du jeu, pour la categorie ou il est range */
      static Uint32 wait;                        /* pas de reponse : on attend un peu avant de redemander */
      char f[2][PATH_LEN + 8], no[PATH_LEN + 8];
      snprintf(f[0], sizeof f[0], "%s.jpg", alt);
      snprintf(f[1], sizeof f[1], "%s.full.jpg", alt);
      snprintf(no, sizeof no, "%s.none", alt);
      for (int i = 0; i < 2 && !s; i++)
        if (access(f[i], R_OK) == 0 && (s = argb(IMG_Load(f[i])))) {
          if (s->w != BOXW || s->h != BOXH) { SDL_FreeSurface(s); s = NULL; }
          else custom = 2 + i;
        }
      if (!s && !recent_file(no, 7)) {
        if (wait && !SDL_TICKS_PASSED(SDL_GetTicks(), wait)) later = 1;
        else {
        int r = cover_by_name(id, title, kind, &s);
        if (r > 0) { IMG_SaveJPG(s, f[r - 1], 92); custom = r + 1; plat_log("jaquette trouvee par le nom : %s", id); }
        else if (!r) { FILE *o = fopen(no, "w"); if (o) fclose(o); }
        else { wait = SDL_GetTicks() + 60000; later = 1; }
        }
      }
      if (custom == 2 && kind == KIND_SWITCH2) logo_ready();
      if (later) { SDL_LockMutex(BX.mx); BX.again = wait; SDL_UnlockMutex(BX.mx); }
    }
    if (!s && access(cache, R_OK) == 0) {        /* deja fabriquee */
      s = argb(IMG_Load(cache));
      if (s && (s->w != BOXW || s->h != BOXH)) { SDL_FreeSurface(s); s = NULL; }
    }
    if (!s && (s = box_compose(bg, icon))) IMG_SaveJPG(s, cache, 90);
    SDL_LockMutex(BX.mx);
    if (BX.prefetch && s) { SDL_FreeSurface(s); s = NULL; }
    BX.out = s; BX.custom = custom; BX.later = later; BX.done = 1;
    SDL_UnlockMutex(BX.mx);
  }
  return 0;
}

static void safe_id(const char *id, char *out, size_t n) {
  size_t i = 0;
  for (; id[i] && i + 1 < n; i++) out[i] = isalnum((unsigned char)id[i]) || id[i] == '-' ? id[i] : '_';
  out[i] = 0;
}

/* signature de la jaquette perso d'un jeu (0 = aucune) */
static long long cover_sig(App *a) {
  char sid[ID_LEN], path[PATH_LEN];
  long long sig = 0;
  safe_id(a->id, sid, sizeof sid);
  for (int i = 0; i < 2; i++) {
    struct stat st;
    snprintf(path, sizeof path, "%s/jaquettes/%s.%s", plat_data_dir(), sid, i ? "png" : "jpg");
    if (!stat(path, &st)) sig = sig * 31 + (long long)st.st_mtime * 1000003 + st.st_size + i + 1;
  }
  return sig;
}

/* confie un jeu au fil ; prefetch : seulement preparer sa jaquette sur le disque */
static int box_submit(App *a, int prefetch) {
  if (!BX.mx) {
    BX.mx = SDL_CreateMutex();
    SDL_Thread *th = BX.mx ? SDL_CreateThread(box_worker, "boxes", NULL) : NULL;
    if (!th) { plat_log("jaquettes boites : fil impossible"); a->box_state = 3; return 0; }
    SDL_DetachThread(th);
  }
  SDL_LockMutex(BX.mx);
  int ok = !BX.busy;
  if (ok) {
    char sid[ID_LEN];
    safe_id(a->id, sid, sizeof sid);
    snprintf(BX.id, sizeof BX.id, "%s", a->id);
    snprintf(BX.bg, sizeof BX.bg, "%s", a->bg);
    snprintf(BX.icon, sizeof BX.icon, "%s", a->icon);
    snprintf(BX.serial, sizeof BX.serial, "%s", a->serial);
    BX.ps2 = a->kind0 == KIND_PS2 ? 1 : a->kind0 == KIND_WII ? 2 : a->kind0 == KIND_X360 ? 3 : a->kind0 == KIND_WIIU ? 4 : a->kind0 == KIND_N3DS ? 5 : a->kind0 == KIND_NDS ? 6 : 0;
    BX.kind = a->kind;
    snprintf(BX.title, sizeof BX.title, "%s", a->title);
    BX.alt[0] = 0;                               /* les jeux seulement : un homebrew n'a pas de boite */
    if ((a->kind == KIND_PS5 || a->kind == KIND_PS4 || IS_NX(a->kind) || a->kind == KIND_PS2 || a->kind == KIND_WII || a->kind == KIND_X360 || ECAM_KIND(a->kind)))
      snprintf(BX.alt, sizeof BX.alt, "%s/cache/%s.k%d", plat_data_dir(), sid, a->kind);
    snprintf(BX.mine[0], sizeof BX.mine[0], "%s/jaquettes/%s.jpg", plat_data_dir(), sid);
    snprintf(BX.mine[1], sizeof BX.mine[1], "%s/jaquettes/%s.png", plat_data_dir(), sid);
    snprintf(BX.cache, sizeof BX.cache, "%s/cache/%s.box.jpg", plat_data_dir(), sid);   /* modele boitier */
    snprintf(BX.off, sizeof BX.off, "%s/cache/%s.off.jpg", plat_data_dir(), sid);
    snprintf(BX.none, sizeof BX.none, "%s/cache/%s.none", plat_data_dir(), sid);
    BX.online = S.menu.covers_online;
    BX.prefetch = prefetch;
    BX.busy = 1; BX.done = 0;
    if (!prefetch) { a->box_state = 1; a->box_sig = cover_sig(a); }
  }
  SDL_UnlockMutex(BX.mx);
  return ok;
}

/* jaquette boite prete, ou NULL (elle arrive : une version provisoire est affichee) */
static SDL_Texture *box_art(App *a) {
  if (a->box_state == 2) return a->boxtex;
  if (a->box_state && a->box_state != 4) return NULL;
  if (!box_submit(a, 0)) a->box_state = 4;       /* en attente : lancee des que le fil est libre */
  return NULL;
}

/* a chaque image : recupere la jaquette terminee par le fil */
static void box_poll(void) {
  if (!BX.mx) return;
  SDL_LockMutex(BX.mx);
  SDL_Surface *s = NULL;
  char id[ID_LEN] = "";
  int custom = 0, got = BX.busy && BX.done, busy = BX.busy, pref = BX.prefetch, later = BX.later;
  Uint32 again = BX.again;
  if (got) { s = BX.out; BX.out = NULL; custom = BX.custom; snprintf(id, sizeof id, "%s", BX.id); BX.busy = BX.done = 0; }
  SDL_UnlockMutex(BX.mx);
  if (!got) {                                    /* fil libre : jaquette demandee, sinon prechargement */
    if (busy || !BOXES) return;
    for (int i = 0; i < S.menu.napps; i++) if (S.menu.apps[i].box_state == 4) { box_art(&S.menu.apps[i]); return; }
    if (S.launching || !S.boot_done) return;
    for (int i = 0; i < S.menu.napps; i++) {
      App *a = &S.menu.apps[i];
      if (!a->box_state && !a->box_pref && a->kind != KIND_SYSTEM) { if (box_submit(a, 1)) a->box_pref = 1; return; }
    }
    if (again && SDL_TICKS_PASSED(SDL_GetTicks(), again))   /* celles restees sans reponse */
      for (int i = 0; i < S.menu.napps; i++)
        if (S.menu.apps[i].box_later) { box_submit(&S.menu.apps[i], 1); return; }
    return;
  }
  App *a = menu_find_app(&S.menu, id);
  if (a && later) a->box_later = 1;
  if (pref) {                                    /* prechargement : rien a afficher, sauf si la vraie jaquette vient d'arriver */
    if (s) SDL_FreeSurface(s);
    if (a && a->box_later && !later) {
      a->box_later = 0;
      if (custom && a->box_state >= 2) {
        if (a->boxtex) { SDL_DestroyTexture(a->boxtex); a->boxtex = NULL; }
        a->box_state = 0;
        drop_tiles(a);
      }
    }
    return;
  }
  if (a && s) {
    a->boxtex = SDL_CreateTextureFromSurface(S.r, s);
    a->box_state = a->boxtex ? 2 : 3;
    a->box_custom = custom;
    drop_tiles(a);                               /* la version provisoire est remplacee */
  } else if (a) a->box_state = 3;
  if (s) SDL_FreeSurface(s);
}

/* jaquette perso ajoutee, changee ou retiree (FTP) : on la refait */
static void box_check_custom(void) {
  if (!BOXES) return;
  for (int i = 0; i < S.menu.napps; i++) {
    App *a = &S.menu.apps[i];
    if (a->box_state != 2 && a->box_state != 3) continue;
    if (cover_sig(a) == a->box_sig) continue;
    if (a->boxtex) { SDL_DestroyTexture(a->boxtex); a->boxtex = NULL; }
    a->box_state = 0;
    drop_tiles(a);
    plat_log("jaquette mise a jour : %s", a->id);
  }
}

/* titre du jeu en bas de la boite, sur deux lignes au plus */
static void box_title(App *a, int w, int h) {
  const char *n = tr(menu_display_name(&S.menu, a));
  char line[2][200] = { "", "" };
  int ln = 0, maxw = w - 36, tw, th;
  const char *p = n;
  while (*p && ln < 2) {
    const char *sp = strchr(p, ' ');
    size_t wl = sp ? (size_t)(sp - p) : strlen(p);
    char tryb[200];
    snprintf(tryb, sizeof tryb, "%s%s%.*s", line[ln], line[ln][0] ? " " : "", (int)wl, p);
    TTF_SizeUTF8(S.f30, tryb, &tw, &th);
    if (tw > maxw && line[ln][0] && ln == 0) { ln++; continue; }   /* mot suivant : ligne 2 */
    snprintf(line[ln], sizeof line[ln], "%s", tryb);
    p += wl;
    while (*p == ' ') p++;
  }
  if (*p && ln >= 1) {                           /* reste du titre : coupe avec « … » */
    char all[200];
    snprintf(all, sizeof all, "%s %s", line[1], p);
    snprintf(line[1], sizeof line[1], "%s", all);
  }
  int nl = line[1][0] ? 2 : 1, lh = 36, y = h - 30 - nl * lh;
  for (int i = 0; i < nl; i++) {
    draw_text_a(S.f30, line[i], w / 2 + 2, y + i * lh + 2, 0x000000, 1, maxw, 160);   /* ombre */
    draw_text(S.f30, line[i], w / 2, y + i * lh, 0xffffff, 1, maxw);
  }
}

static uint32_t mix_color(uint32_t c, uint32_t t, float k);
/* contenu d'une jaquette boite (w x h) dans la cible de rendu courante :
   un boitier en plastique bleu, la jaquette dedans, bandeau PS5 / PS4 en haut */
/* Boitiers en images : /data/launcher5/boitiers/ps5.png, ps4.png, switch.png, switch2.png, ps2.png, wii.png, xbox360.png, homebrew.png, autre.png (PNG dont la zone
   de la jaquette est transparente). La fenetre est reperee toute seule dans l'image. */
static struct { SDL_Texture *t, *sp, *bare; float x, y, w, h; uint32_t edge; int tried; } CASEIMG[13];

static void case_img_forget(void) {
  for (int i = 0; i < 13; i++) {
    if (CASEIMG[i].t) SDL_DestroyTexture(CASEIMG[i].t);
    if (CASEIMG[i].sp) SDL_DestroyTexture(CASEIMG[i].sp);
    if (CASEIMG[i].bare) SDL_DestroyTexture(CASEIMG[i].bare);
    memset(&CASEIMG[i], 0, sizeof CASEIMG[i]);
  }
}

static int case_img(App *a) {                    /* numero de l'image du boitier, -1 si aucune */
  /* homebrews : homebrew.png ; payloads : payload.png, sinon celui des homebrews ;
     sans image, le boitier dessine (rouge pour les homebrews) */
  int k = a->kind == KIND_PS5 ? 0 : a->kind == KIND_PS4 ? 1 : a->kind == KIND_HOMEBREW ? 3 : a->kind == KIND_PAYLOAD ? 4
        : IS_NX(a->kind) ? (a->kind == KIND_SWITCH2 ? 6 : 5) : a->kind == KIND_PS2 ? 7 : a->kind == KIND_WII ? 8 : a->kind == KIND_X360 ? 9
        : a->kind == KIND_WIIU ? 10 : a->kind == KIND_N3DS ? 11 : a->kind == KIND_NDS ? 12 : 2;
  for (;;) {
  if (!CASEIMG[k].tried) {
    static const char *const NAMES[13] = { "ps5", "ps4", "autre", "homebrew", "payload", "switch", "switch2", "ps2", "wii", "xbox360", "wiiu", "3ds", "ds" };
    CASEIMG[k].tried = 1;
    char path[PATH_LEN];
    SDL_Surface *s = NULL;
    for (int e = 0; e < 2 && !s; e++) {
      snprintf(path, sizeof path, "%s/boitiers/%s.%s", plat_data_dir(), NAMES[k], e ? "webp" : "png");
      s = argb(IMG_Load(path));
    }
    if (s) {
      Uint32 *px = s->pixels;
      int pitch = s->pitch / 4, cx = s->w / 2, cy = s->h / 2, t = cy, b = cy, l = cx, r = cx;
      #define AL(x, y) (px[(y) * pitch + (x)] >> 24)
      if (AL(cx, cy) < 40) {                     /* le centre doit etre transparent */
        while (t > 0 && AL(cx, t - 1) < 40) t--;
        while (b < s->h - 1 && AL(cx, b + 1) < 40) b++;
        while (l > 0 && AL(l - 1, cy) < 40) l--;
        while (r < s->w - 1 && AL(r + 1, cy) < 40) r++;
        CASEIMG[k].x = (float)l / s->w; CASEIMG[k].y = (float)t / s->h;
        CASEIMG[k].w = (float)(r - l + 1) / s->w; CASEIMG[k].h = (float)(b - t + 1) / s->h;
        CASEIMG[k].edge = px[cy * pitch + (l > 3 ? l / 2 : 1)] & 0xffffff;
        CASEIMG[k].t = SDL_CreateTextureFromSurface(S.r, s);
        if (CASEIMG[k].t) SDL_SetTextureBlendMode(CASEIMG[k].t, SDL_BLENDMODE_BLEND);
        plat_log("boitier en image : %s (fenetre %d,%d %dx%d)", path, l, t, r - l + 1, b - t + 1);
        /* tranche en image (ps5_tranche.png…) : vue de profil dans le Cover Flow */
        snprintf(path, sizeof path, "%s/boitiers/%s_tranche.png", plat_data_dir(), NAMES[k]);
        SDL_Surface *ts = IMG_Load(path);
        if (ts) {
          CASEIMG[k].sp = SDL_CreateTextureFromSurface(S.r, ts);
          SDL_FreeSurface(ts);
        }
        if (k == 5 || k == 6) {                  /* Switch : sans l'etiquette du coin, pour les jaquettes qui ont leur logo */
          for (int y = t; y <= b; y++) memset(px + y * pitch + l, 0, (size_t)(r - l + 1) * 4);
          CASEIMG[k].bare = SDL_CreateTextureFromSurface(S.r, s);
          if (CASEIMG[k].bare) SDL_SetTextureBlendMode(CASEIMG[k].bare, SDL_BLENDMODE_BLEND);
        }
      } else plat_log("boitier en image : %s sans zone transparente au centre", path);
      #undef AL
      SDL_FreeSurface(s);
    }
  }
  if (k == 4 && !CASEIMG[4].t) { k = 3; continue; }   /* payloads : boitier des homebrews */
  if (k >= 5 && !CASEIMG[k].t) { k = 2; continue; }       /* Switch, PS2 : autre.png, sinon le boitier dessine */
  break;
  }
  return CASEIMG[k].t ? k : -1;
}

static void box_title(App *a, int w, int h);

/* Jaquette de payload : fond a la couleur de sa categorie, grand symbole (ou l'icone
   de Payload Manager, a ses proportions), version dessous. */
static void payload_style(const App *a, uint32_t *col, const char **glyph);
static void payload_art(App *a, SDL_Texture *ic, int iw, int ih, int top) {
  uint32_t c;
  const char *g;
  payload_style(a, &c, &g);
  for (int y = top; y < ih; y += 4)
    fill_round(0, y, iw, 4, 0, mix_color(shade(c, 0.55f), shade(c, 0.16f), (float)(y - top) / (ih - top)), 255);
  int cx = iw / 2, cy = top + (ih - top) * 40 / 100, r = iw * 30 / 100;
  if (ic) {                                      /* icone du gestionnaire : proportions gardees */
    int tw, th;
    SDL_QueryTexture(ic, NULL, NULL, &tw, &th);
    int dw = iw * 84 / 100, dh = th * dw / (tw ? tw : 1);
    if (dh > (ih - top) * 55 / 100) { dh = (ih - top) * 55 / 100; dw = tw * dh / (th ? th : 1); }
    fill_round(cx - dw / 2 - 6, cy - dh / 2 - 6, dw + 12, dh + 12, 10, 0x000000, 90);
    SDL_Rect d = { cx - dw / 2, cy - dh / 2, dw, dh };
    SDL_RenderCopy(S.r, ic, NULL, &d);
    r = dh / 2;
  } else {
    fill_round(cx - r, cy - r, r * 2, r * 2, r, c, 80);
    outline_round(cx - r, cy - r, r * 2, r * 2, r, iw >= 200 ? 4 : 2, mix_color(c, 0xffffff, 0.45f), 220);
    TTF_Font *f = iw >= 200 ? S.f84 : S.f48;
    draw_text(f, g, cx, cy - TTF_FontHeight(f) / 2, 0xffffff, 1, 0);
  }
  if (a->ver[0] && iw >= 140)
    draw_text(iw >= 200 ? S.f26 : S.f22, a->ver, cx, cy + r + (iw >= 200 ? 18 : 8), mix_color(c, 0xffffff, 0.65f), 1, iw - 16);
}

/* bandeau fin des boites Switch, pour une image qui n'a pas le sien */
static void nx_band(const App *a, int w, int bh) {
  fill_round(0, 0, w, bh, 0, 0xe60012, 255);
  SDL_Texture *t = NULL;
  if (a->kind == KIND_SWITCH2) {
    char p[PATH_LEN];
    snprintf(p, sizeof p, "%s/cache/logo-switch2.png", plat_data_dir());
    if (access(p, R_OK) == 0) t = IMG_LoadTexture(S.r, p);
  }
  if (t) {                                       /* dessine une fois par tuile : le logo n'est pas garde en memoire */
    int tw, th, lh = bh * 64 / 100;
    SDL_QueryTexture(t, NULL, NULL, &tw, &th);
    SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    SDL_Rect d = { bh * 30 / 100, (bh - lh) / 2, tw * lh / (th ? th : 1), lh };
    SDL_RenderCopy(S.r, t, NULL, &d);
    SDL_DestroyTexture(t);
  } else if (w >= 260) draw_text(S.f22, KIND_LABEL[a->kind], 12, (bh - TTF_FontHeight(S.f22)) / 2, 0xffffff, 0, w - 24);
}

static void draw_box_contents(App *a, int w, int h) {
  /* le boitier, au style choisi dans le theme ; rouge pour les homebrews (reconnus d'un coup d'oeil) */
  int hb = a->kind == KIND_HOMEBREW, cs = S.base->case_style;
  int ci = cs == CASE_PHOTO ? case_img(a) : -1;
  if (ci >= 0) {                                 /* boitier en image : la jaquette dans la fenetre */
    SDL_Rect in = { (int)(CASEIMG[ci].x * w), (int)(CASEIMG[ci].y * h), (int)(CASEIMG[ci].w * w + 0.5f), (int)(CASEIMG[ci].h * h + 0.5f) };
    SDL_RenderSetViewport(S.r, &in);
    SDL_Texture *art = box_art(a);
    int kind = a->box_state == 2 ? a->box_custom : 0;
    if (art) {
      int tw, th;
      SDL_QueryTexture(art, NULL, NULL, &tw, &th);
      SDL_Rect sr = { 0, 0, tw, th };            /* recadree au format de la fenetre */
      if ((long)tw * in.h > (long)th * in.w) { sr.w = th * in.w / in.h; sr.x = (tw - sr.w) / 2; }
      else { sr.h = tw * in.h / in.w; sr.y = (th - sr.h) / 2; }
      if (kind == 3 && IS_NX(a->kind)) sr = (SDL_Rect){ 0, 0, tw, th };   /* le logo est dans le coin : rien n'est coupe */
      if (kind == 2 && IS_NX(a->kind)) {         /* image sans logo : bandeau de la console au-dessus */
        int bh = in.h * 7 / 100, ah = in.h - bh;
        sr = (SDL_Rect){ 0, 0, tw, th };
        if ((long)tw * ah > (long)th * in.w) { sr.w = th * in.w / ah; sr.x = (tw - sr.w) / 2; }
        else { sr.h = tw * ah / in.w; sr.y = (th - sr.h) / 2; }
        SDL_Rect dr = { 0, bh, in.w, ah };
        SDL_RenderCopy(S.r, art, &sr, &dr);
        nx_band(a, in.w, bh);
      } else SDL_RenderCopy(S.r, art, &sr, NULL);
      if (!kind && in.w >= 260) box_title(a, in.w, in.h);
    } else if (a->kind == KIND_PAYLOAD) {
      payload_art(a, cover(a), in.w, in.h, 0);
      if (in.w >= 260) box_title(a, in.w, in.h);
    } else {
      uint32_t c = a->has_vibe ? a->vibe : hash_color(a->id);
      fill_round(0, 0, in.w, in.h, 0, shade(c, 0.28f), 255);
      SDL_Texture *ic = cover(a);
      if (ic) { SDL_Rect d = { 0, (in.h - in.w) / 2, in.w, in.w }; SDL_RenderCopy(S.r, ic, NULL, &d); }
      if (in.w >= 260) box_title(a, in.w, in.h);
    }
    SDL_RenderSetViewport(S.r, NULL);
    SDL_RenderCopy(S.r, kind >= 2 && CASEIMG[ci].bare ? CASEIMG[ci].bare : CASEIMG[ci].t, NULL, NULL);
    return;
  }
  uint32_t cb, cl, cd, cr;
  int ca = 255;                                  /* opacite du plastique */
  switch (hb && cs != CASE_NONE ? -1 : (IS_NX(a->kind) || a->kind == KIND_WII || ECAM_KIND(a->kind)) && cs != CASE_NONE && cs != CASE_STEEL ? -2
          : a->kind == KIND_X360 && cs != CASE_NONE && cs != CASE_STEEL ? -3 : cs) {
  case -3:          cb = 0x8dbb3f; cl = 0xd6ee9c; cd = 0x46651a; cr = 0xe4f5bd; break;   /* Xbox 360 : plastique vert */
  case -2:          cb = 0xe8ebef; cl = 0xffffff; cd = 0x98a1ac; cr = 0xffffff; break;   /* Switch : plastique clair */
  case -1:          cb = 0xc81e24; cl = 0xff8a8a; cd = 0x6e0b0e; cr = 0xffb0b0; break;
  case CASE_BLACK:  cb = 0x15171c; cl = 0x4a505c; cd = 0x050608; cr = 0x6a717e; break;
  case CASE_WHITE:  cb = 0xf1f2f4; cl = 0xffffff; cd = 0xa7aeb8; cr = 0xffffff; break;
  case CASE_CRYSTAL: cb = 0xdfe8f2; cl = 0xffffff; cd = 0x8796a8; cr = 0xffffff; ca = 175; break;
  case CASE_STEEL:  cb = 0x8c959f; cl = 0xe6ebf0; cd = 0x3c434b; cr = 0xc9d0d8; break;
  case CASE_THEME:  cb = shade(S.base->accent, 0.85f); cl = mix_color(S.base->accent, 0xffffff, 0.45f);
                    cd = shade(S.base->accent, 0.4f); cr = mix_color(S.base->accent, 0xffffff, 0.6f); break;
  default:          cb = 0x1a56d6; cl = 0x6fa4ff; cd = 0x0d2f80; cr = 0x8fbaff; break;
  }
  int m = w * 4 / 100 + 1, mt = h * 3 / 100 + 1;
  if (cs == CASE_NONE) {                         /* jaquette seule */
    m = mt = 0;
    if (hb) { m = mt = 4; fill_round(0, 0, w, h, 0, 0xc81e24, 255); }
  } else if (cs == CASE_STEEL) {                 /* metal brosse : degrade vertical et reflets */
    for (int y = 0; y < h; y += 2) {
      float k = (float)y / h, sh = 0.75f + 0.25f * sinf(k * 9.0f);
      fill_round(0, y, w, 2, 0, mix_color(cd, cl, sh * (1 - 0.5f * k)), 255);
    }
  } else {
    for (int y = 0; y < h; y += 3)               /* plastique : plus clair en haut, plus sombre en bas */
      fill_round(0, y, w, 3, 0, mix_color(mix_color(cb, cl, 0.35f), mix_color(cb, cd, 0.35f), (float)y / h), ca);
    fill_round(0, 0, w, 3, 0, cl, 140);
    fill_round(0, h - 3, w, 3, 0, cd, 160);
    for (int i = 1; i < 6; i++) {                /* petits ergots le long des bords */
      fill_round(w * i / 6 - 6, 2, 12, 2, 0, cr, 110);
      fill_round(w * i / 6 - 6, h - 4, 12, 2, 0, cr, 90);
    }
    fill_round(w - m / 2 - 1, h * 45 / 100, 2, h / 10, 0, cr, 120);   /* clip de fermeture */
  }
  SDL_Rect in = { m, mt, w - 2 * m, h - 2 * mt };
  SDL_RenderSetViewport(S.r, &in);
  int iw = in.w, ih = in.h;
  SDL_Texture *art = box_art(a);
  int kind = a->box_state == 2 ? a->box_custom : 0;   /* 0 fabriquee, 1 perso, 2 officielle, 3 officielle complete */
  int band = kind != 1 && cs != CASE_STEEL;      /* le steelbook n'a pas de bandeau */
  if (kind == 3) band = 0;                       /* jaquette complete : elle a deja le sien */
  int bh = band ? ih * (kind == 2 && IS_NX(a->kind) ? 7 : 10) / 100 : 0;
  if (art && kind >= 2) {                        /* officielle : l'image sous le bandeau */
    int tw, th;
    SDL_QueryTexture(art, NULL, NULL, &tw, &th);
    int ah = ih - bh, sh = tw * ah / iw;         /* recadrage au format de la place restante */
    if (sh > th || (kind == 3 && IS_NX(a->kind))) sh = th;   /* Switch : le logo est dans le coin, rien n'est coupe */
    SDL_Rect sr = { 0, (th - sh) / 2, tw, sh }, dr = { 0, bh, iw, ah };
    SDL_RenderCopy(S.r, art, &sr, &dr);
  } else if (art) SDL_RenderCopy(S.r, art, NULL, NULL);
  else if (a->kind == KIND_PAYLOAD) {            /* payload : jaquette generee */
    payload_art(a, cover(a), iw, ih, bh);
    SDL_Rect bot = { 0, ih * 70 / 100, iw, ih - ih * 70 / 100 };
    if (S.shade_bottom) SDL_RenderCopy(S.r, S.shade_bottom, NULL, &bot);
  } else {                                       /* provisoire : meme mise en page avec l'icone */
    uint32_t c = a->has_vibe ? a->vibe : hash_color(a->id);
    fill_round(0, 0, iw, ih, 0, shade(c, 0.28f), 255);
    SDL_Texture *ic = cover(a);
    if (ic) { SDL_Rect d = { 0, (ih - iw) / 2 - ih * 4 / 100, iw, iw }; SDL_RenderCopy(S.r, ic, NULL, &d); }
    SDL_Rect bot = { 0, ih * 62 / 100, iw, ih - ih * 62 / 100 };
    if (S.shade_bottom) SDL_RenderCopy(S.r, S.shade_bottom, NULL, &bot);
  }
  if (band && kind == 2 && IS_NX(a->kind)) nx_band(a, iw, bh);
  else if (band) {                               /* jaquette perso, steelbook : sans bandeau */
    if (a->kind == KIND_PS4) {                   /* PS4 : bleu en degrade, texte blanc */
      for (int x = 0; x < iw; x += 3) {
        float t = (float)x / iw;
        uint32_t col = mix_color(0x0a3a9c, 0x168fd9, t);
        fill_round(x, 0, 3, bh, 0, col, 255);
      }
    } else fill_round(0, 0, iw, bh, 0, a->kind == KIND_PS5 ? 0xf6f6f8 : hb ? 0xa3151a : IS_NX(a->kind) ? 0xe01020 : a->kind == KIND_PS2 ? 0x0c0d11 : a->kind == KIND_WII ? 0x1f9fd0 : a->kind == KIND_X360 ? 0x6ea524
                         : a->kind == KIND_WIIU ? 0x0e9bd2 : a->kind == KIND_N3DS ? 0xd2141c : a->kind == KIND_NDS ? 0x7d8790
                         : shade(S.th->accent, 0.8f), 255);
    fill_round(0, bh, iw, 2, 0, a->kind == KIND_PS5 ? 0x1a1a22 : 0xffffff, a->kind == KIND_PS5 ? 60 : 200);
    uint32_t tc = a->kind == KIND_PS5 ? 0x0a0a12 : 0xffffff;
    const char *lab = a->kind == KIND_PS5 ? "PS5" : a->kind == KIND_PS4 ? "PS4" : KIND_LABEL[a->kind];
    if (iw >= 260) {
      draw_text(S.f30, lab, 16, (bh - 36) / 2, tc, 0, iw - 32);
      if (!kind) box_title(a, iw, ih);           /* l'officielle a deja son titre */
    }
  } else if (cs == CASE_STEEL && !kind && iw >= 260) box_title(a, iw, ih);
  SDL_RenderSetViewport(S.r, NULL);
  if (m) {                                       /* relief : la jaquette est enfoncee sous le plastique */
    outline_round(in.x - 1, in.y - 1, in.w + 2, in.h + 2, 2, 2, 0x000000, 70);
    outline_round(in.x - 3, in.y - 3, in.w + 6, in.h + 6, 4, 1, 0xffffff, 60);
  }
  if (cs != CASE_NONE) {                         /* reflet brillant en diagonale sur la facade */
    SDL_Vertex v[4];
    memset(v, 0, sizeof v);
    float pts[4][2] = { { 0, 0 }, { w * 0.62f, 0 }, { w * 0.18f, h * 0.55f }, { 0, h * 0.55f } };
    int al[4] = { 46, 0, 0, 22 };
    for (int i = 0; i < 4; i++) {
      v[i].position.x = pts[i][0]; v[i].position.y = pts[i][1];
      v[i].color.r = v[i].color.g = v[i].color.b = 255; v[i].color.a = (Uint8)al[i];
    }
    static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(S.r, NULL, v, 4, idx, 6);
  }
}

/* Tuile complete au format boite (w x h), calculee une seule fois :
   jaquette verticale si on l'a, sinon carte avec l'icone et le nom. */
static SDL_Texture *tile_tex(App *a, int w, int h) {
  void **slot = w == TILE ? &a->tex_s : w == TILE_SEL ? &a->tex_l : w == FLOW ? &a->tex_xl : NULL;
  if (!slot) return NULL;                    /* seules ces tailles sont mises en cache */
  if (*slot) return *slot;
  /* au plus 2 nouvelles jaquettes preparees par image (lecture, decodage, dessin du boitier) :
     une section qui s'ouvre se remplit en quelques images au lieu de figer l'ecran.
     Le jeu selectionne passe toujours tout de suite. */
  static Uint32 bframe;
  static int built;
  if (bframe != S.frame) { bframe = S.frame; built = 0; }
  if (built >= 2) {
    Entry *se = selected();
    if (!se || se->app != a) return NULL;
  }
  built++;
  SDL_Texture *big = BOXES && w != FLOW ? tile_tex(a, FLOW, TH(FLOW)) : NULL;   /* petites boites : reduites */
  SDL_Texture *t = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
  if (!t) return NULL;
  SDL_Texture *prev_rt = SDL_GetRenderTarget(S.r);
  SDL_SetRenderTarget(S.r, t);
  SDL_SetRenderDrawColor(S.r, 0, 0, 0, 0);
  SDL_RenderClear(S.r);
  if (big) SDL_RenderCopy(S.r, big, NULL, NULL);
  else if (BOXES) draw_box_contents(a, w, h);
  else {
    SDL_Texture *img = cover(a);
    if (img) SDL_RenderCopy(S.r, img, NULL, NULL);
    else draw_card_contents(a, w, h);
  }
  mask_corners(w, h, tile_rad() * w / TILE_SEL);
  SDL_SetRenderTarget(S.r, prev_rt);   /* cible d'avant (dessin imbrique) */
  SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
  *slot = t;
  return t;
}

static void warp_forget(SDL_Texture *src);

/* oublie les tuiles calculees (nom ou forme change) */
static int tiles_gen;                            /* change des qu'une jaquette est refaite */
static void drop_tiles(App *a) {
  tiles_gen++;
  void **slots[] = { &a->tex_s, &a->tex_l, &a->tex_xl };
  for (int i = 0; i < 3; i++) if (*slots[i]) { warp_forget(*slots[i]); SDL_DestroyTexture(*slots[i]); *slots[i] = NULL; }
}

static void draw_card_contents(App *a, int w, int h) {
  uint32_t c = hash_color(a->id);
  int rad = tile_rad() * w / TILE_SEL;
  fill_round(0, 0, w, h, rad, shade(c, 0.4f), 255);
  fill_round(10, 10, w - 20, h / 2, rad * 3 / 4, shade(c, 0.6f), 255);
  const char *n = tr(menu_display_name(&S.menu, a));
  char init[8];
  snprintf(init, sizeof init, (unsigned char)n[0] >= 0xC0 ? "%.2s" : "%.1s", n);
  draw_text(S.fbig, init, w / 2, h / 2 - 78, 0xffffff, 1, 0);
  draw_text(S.f22, n, w / 2, h - 44, 0xffffff, 1, w - 20);
}

/* Fond flou : l'illustration (ou la jaquette) reduite a quelques pixels puis
   agrandie avec filtrage, ce qui donne un flou doux pour presque rien. */
static SDL_Texture *blurred(App *a) {
  if (a->bgtex || a->bg_failed) return a->bgtex;
  SDL_Texture *src = NULL;
  int own = 0;
  if (a->bg[0]) {
    SDL_Surface *s = IMG_Load(a->bg);
    if (s) { src = SDL_CreateTextureFromSurface(S.r, s); SDL_FreeSurface(s); own = 1; }
  }
  if (!src) src = cover(a);
  if (!src) { a->bg_failed = 1; return NULL; }
  SDL_Texture *small = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 48, 27);
  if (!small) { if (own) SDL_DestroyTexture(src); a->bg_failed = 1; return NULL; }
  SDL_Texture *prev_rt = SDL_GetRenderTarget(S.r);
  SDL_SetRenderTarget(S.r, small);
  SDL_RenderCopy(S.r, src, NULL, NULL);
  SDL_SetRenderTarget(S.r, prev_rt);   /* cible d'avant (dessin imbrique) */
  if (own) SDL_DestroyTexture(src);
  a->bgtex = small;
  return small;
}

/* ------------------------------------------------------------------ */
/* Dessin                                                              */
/* ------------------------------------------------------------------ */
static void zoom_begin(int tdx, int tdy) {       /* ecran de base reduit dans la place a droite du panneau */
  SDL_RenderGetScale(S.r, &zoom_sx, &zoom_sy);
  float off = SEC_TOOL(S.sec) ? TW_W : NAV_W * nav_t;   /* reglages : leur liste a gauche, toujours la */
  float k = (W - off) / (float)W;
  if (k > 0.999f) {
    if (tdx || tdy) { SDL_Rect vp = { tdx, tdy, W, H }; SDL_RenderSetViewport(S.r, &vp); }
    return;
  }
  SDL_RenderSetScale(S.r, zoom_sx * k, zoom_sy * k);
  SDL_Rect vp = { (int)(off / k + 0.5f) + tdx, (int)(H * (1 - k) / 2 / k + 0.5f) + tdy, W, H };
  SDL_RenderSetViewport(S.r, &vp);
}
static void zoom_end(void) {
  SDL_RenderSetScale(S.r, zoom_sx, zoom_sy);
  SDL_RenderSetViewport(S.r, NULL);
}
static void draw_background_full(Entry *e, int animated);
static void draw_tools_side(void);
static int cs_photo(int cs, int veil);
static int cs_sec(void);
static int view_now(void);
static void theme_changed(void);

/* Particules du theme : quantite, forme et sens reglables */
static void draw_particles(int lite) {
  int n = S.th->particles == PART_NONE ? 0 : S.th->particles == PART_FEW ? (lite ? 18 : 35) : (lite ? 40 : 70);
  float t = S.frame / 60.0f, speed = (lite ? 2.0f : 1.0f) * S.dt * 60;
  for (int i = 0; i < n; i++) {
    float v = S.part[i].v * speed * (S.th->pstyle == PSTYLE_SNOW ? 0.7f : 1.0f);
    if (S.th->fall) {
      S.part[i].y += v;
      if (S.part[i].y > H + 10) { S.part[i].y = -10; S.part[i].x = (float)(rand() % W); }
    } else {
      S.part[i].y -= v;
      if (S.part[i].y < -10) { S.part[i].y = H + 10; S.part[i].x = (float)(rand() % W); }
    }
    int x = (int)S.part[i].x, y = (int)S.part[i].y, sz = (int)S.part[i].s;
    uint32_t c = i % 3 ? S.th->accent : S.th->accent2;
    int a = (int)(70 + 60 * sinf(t * 2 + i));
    if (!lite) {                                 /* carte graphique : points lumineux doux */
      float fx = S.part[i].x, fy = S.part[i].y;
      if (S.th->pstyle == PSTYLE_SNOW) fx += 14 * sinf(t * 0.8f + i * 1.7f);
      S.part_fx[i] = fx; S.part_a[i] = a;        /* halos dessines ensuite, en un seul lot */
      if (S.th->pstyle == PSTYLE_SPARKS) {
        SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_ADD);
        soft_line(fx - sz * 3, fy, fx + sz * 3, fy, 1.6f, c, a + 40, a + 40);
        soft_line(fx, fy - sz * 3, fx, fy + sz * 3, 1.6f, c, a + 40, a + 40);
        SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
      }
      continue;
    }
    switch (S.th->pstyle) {
    case PSTYLE_SPARKS: {
      set_color(c, a + 40 > 255 ? 255 : a + 40);
      SDL_Rect h1 = { x - sz * 2, y, sz * 4 + 1, 1 }, v1 = { x, y - sz * 2, 1, sz * 4 + 1 };
      SDL_RenderFillRect(S.r, &h1);
      SDL_RenderFillRect(S.r, &v1);
      break;
    }
    case PSTYLE_SNOW: {
      x += (int)(14 * sinf(t * 0.8f + i * 1.7f));
      set_color(c, a * 3 / 4);
      SDL_Rect p = { x, y, sz * 2, sz * 2 };
      SDL_RenderFillRect(S.r, &p);
      break;
    }
    default: {
      set_color(c, a);
      SDL_Rect p = { x, y, sz, sz };
      SDL_RenderFillRect(S.r, &p);
    }
    }
  }
  if (!lite)                                     /* halos de toutes les particules : un seul lot */
    for (int i = 0; i < n; i++)
      soft_dot(S.part_fx[i], S.part[i].y, S.part[i].s * (S.th->pstyle == PSTYLE_SNOW ? 1.1f : 0.7f),
               i % 3 ? S.th->accent : S.th->accent2, S.part_a[i] + 60);
}

/* Image de fond perso (dossier fonds/), chargee une fois */
static SDL_Texture *wallpaper(void) {
  if (S.th->bg_mode != BG_IMAGE || !S.th->wallpaper[0]) return NULL;
  /* image absente ou illisible (envoi depuis le PC en cours) : nouvel essai toutes les 3 s */
  static Uint32 tried;
  int same = !strcmp(S.wall_key, S.th->wallpaper);
  if (!same || (!S.wall && SDL_GetTicks() - tried > 3000)) {
    if (S.wall) SDL_DestroyTexture(S.wall);
    char path[PATH_LEN];
    snprintf(path, sizeof path, "%s/mes-fonds/%s", plat_data_dir(), S.th->wallpaper);
    S.wall = load_tex(path);
    tried = SDL_GetTicks();
    if (!S.wall && !same) plat_log("image de fond absente ou illisible (nouvel essai toutes les 3 s) : %s", path);
    if (S.wall && same) S.th_ver++;              /* arrivee entre-temps : fond a redessiner */
    snprintf(S.wall_key, sizeof S.wall_key, "%s", S.th->wallpaper);
  }
  return S.wall;
}

/* Mode leger (sans carte graphique) : le fond complet est calcule une seule
   fois dans une texture, puis simplement recopie a chaque image. */
static int bg_w = W;                            /* largeur du fond dessine (plus large en cache : parallaxe) */
static void draw_background(Entry *e) {
  WHERE("dessin : fond");
  if (!S.lite) { draw_background_full(e, 1); return; }
  /* l'illustration du jeu ne compte que si le theme l'affiche */
  App *key_app = (e && S.th->bg_mode == BG_ART && S.th->art > 0) ? e->app : NULL;
  /* on attend que la selection soit stable (defilement rapide = pas de recalcul) */
  static App *pending = NULL; static Uint32 since = 0;
  if (key_app != pending) { pending = key_app; since = SDL_GetTicks(); }
  int stable = SDL_GetTicks() - since > 150 || !S.bgcache;
  if (stable && (S.bg_key_app != key_app || S.bg_key_ver != S.th_ver || S.bg_key_acc != (S.th->accent ^ S.th->accent2 << 1) ||
                 (key_app && !key_app->bgtex && !key_app->bg_failed) || !S.bgcache)) {
    if (!S.bgcache) S.bgcache = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, W + 2 * PAR, H);
    S.bg_key_app = key_app;
    S.bg_key_ver = S.th_ver;
    S.bg_key_acc = S.th->accent ^ S.th->accent2 << 1;
    SDL_SetRenderTarget(S.r, S.bgcache);
    S.bg_cur = S.bg_prev = NULL;
    S.bg_fade = 1;
    bg_w = W + 2 * PAR;
    draw_background_full(key_app ? e : NULL, 0);
    bg_w = W;
    SDL_SetRenderTarget(S.r, NULL);
    SDL_SetTextureBlendMode(S.bgcache, SDL_BLENDMODE_NONE);
  }
  {                                              /* parallaxe : de gauche a droite le long de la liste */
    float t = S.sec == SEC_SYS || S.nentries < 2 ? 0.5f : (float)*cur_sel() / (S.nentries - 1);
    float want = (t * 2 - 1) * PAR * 0.85f;
    par_x += (want - par_x) * ease(0.06f);
    if (fabsf(want - par_x) < 0.5f) par_x = want;
    SDL_Rect sr = { PAR + (int)par_x, 0, W, H };
    SDL_RenderCopy(S.r, S.bgcache, &sr, NULL);
  }
  draw_particles(1);   /* un peu de vie par-dessus */
}

/* sections de console : leur icone sert de fond d'ecran (floutee en grand, et en embleme) */

static void draw_background_full(Entry *e, int animated) {
  /* degrade du theme */
  for (int y = 0; y < H; y += 6) {
    float k = (float)y / H;
    uint32_t t = S.th->top, b = S.th->bottom;
    int r = (int)(((t >> 16) & 255) * (1 - k) + ((b >> 16) & 255) * k);
    int g = (int)(((t >> 8) & 255) * (1 - k) + ((b >> 8) & 255) * k);
    int bl = (int)((t & 255) * (1 - k) + (b & 255) * k);
    SDL_SetRenderDrawColor(S.r, r, g, bl, 255);
    SDL_Rect rr = { 0, y, bg_w, 6 };
    SDL_RenderFillRect(S.r, &rr);
  }

  /* image perso : remplit l'ecran sans deformation */
  SDL_Texture *wall = wallpaper();
  if (wall) {
    int iw, ih;
    SDL_QueryTexture(wall, NULL, NULL, &iw, &ih);
    SDL_Rect src = { 0, 0, iw, ih };
    if ((long)iw * H > (long)ih * W) { src.w = (int)((long)ih * W / H); src.x = (iw - src.w) / 2; }
    else { src.h = (int)((long)iw * H / W); src.y = (ih - src.h) / 2; }
    SDL_SetTextureAlphaMod(wall, 255);
    if (S.th->bg_anim && !S.lite && animated) {  /* fond anime : zoom et glissement tres lents */
      float tt = SDL_GetTicks() / 1000.0f, z = 1.08f + 0.05f * sinf(tt * 0.045f);
      SDL_FRect sr = { src.x + src.w * (1 - 1 / z) * (0.5f + 0.45f * sinf(tt * 0.031f)),
                       src.y + src.h * (1 - 1 / z) * (0.5f + 0.45f * cosf(tt * 0.027f)), src.w / z, src.h / z };
      /* partie visible en virgule : on agrandit et decale l'image entiere a l'ecran
         (position au sous-pixel) au lieu d'un cadrage arrondi au pixel qui avance par sauts */
      float kx = (float)bg_w / sr.w, ky = (float)H / sr.h;
      SDL_FRect d = { -(sr.x - src.x) * kx, -(sr.y - src.y) * ky, src.w * kx, src.h * ky };
      SDL_RenderCopyF(S.r, wall, &src, &d);
    } else
    SDL_RenderCopy(S.r, wall, &src, NULL);
  }

  if (S.th->bg_mode == BG_CONSOLE && S.sec == SEC_HB) cs_photo(13, 110);   /* Homebrews : leur image, assombrie */
  else if (S.th->bg_mode == BG_CONSOLE && cs_sec()) cs_photo(cs_sec(), 0);   /* photo de la console (vues Launcher5 des menus de console) */

  /* illustration du jeu selectionne, floutee, en fondu */
  int art = S.th->bg_mode == BG_ART ? S.th->art * 255 / 100 : 0;
  App *wa = (e && art) ? e->app : NULL;
  SDL_Texture *want;
  if (animated) {                                /* defilement : l'image n'est preparee qu'une fois la selection posee */
    static App *pend; static Uint32 since;
    if (wa != pend) { pend = wa; since = SDL_GetTicks(); }
    want = !wa ? NULL : (wa->bgtex || SDL_GetTicks() - since > 220) ? blurred(wa) : S.bg_cur;
  } else want = wa ? blurred(wa) : NULL;
  if (want != S.bg_cur) { S.bg_prev = S.bg_cur; S.bg_cur = want; S.bg_fade = animated ? 0 : 1; }
  S.bg_fade += (1 - S.bg_fade) * ease(0.12f);
  SDL_Rect full = { -40, -40, bg_w + 80, H + 80 };
  if (S.bg_prev && animated && art) { SDL_SetTextureAlphaMod(S.bg_prev, (Uint8)(art * (1 - S.bg_fade))); SDL_RenderCopy(S.r, S.bg_prev, NULL, &full); }
  if (S.bg_cur) { SDL_SetTextureAlphaMod(S.bg_cur, (Uint8)(art * S.bg_fade)); SDL_RenderCopy(S.r, S.bg_cur, NULL, &full); }

  /* halos aux couleurs du theme (animes seulement avec carte graphique) */
  float t = animated ? S.frame / 60.0f : 0;
  if (S.th->glow) {
    glow((int)(W * 0.78f + 160 * sinf(t * 0.21f)), (int)(H * 0.30f + 90 * cosf(t * 0.17f)), 720, S.th->accent, ga(70));
    glow((int)(W * 0.22f + 200 * cosf(t * 0.13f)), (int)(H * 0.85f + 70 * sinf(t * 0.19f)), 640, S.th->accent2, ga(55));
  }

  /* assombrissement pour la lisibilite (plus leger sur une image perso) */
  SDL_SetTextureAlphaMod(S.shade_left, wall ? 200 : 255);
  SDL_SetTextureAlphaMod(S.shade_bottom, wall ? 220 : 255);
  SDL_Rect left = { 0, 0, W * 3 / 4 + (bg_w - W) / 2, H };
  SDL_RenderCopy(S.r, S.shade_left, NULL, &left);
  SDL_Rect bottom = { 0, H / 2, bg_w, H / 2 };
  SDL_RenderCopy(S.r, S.shade_bottom, NULL, &bottom);

  if (S.th->fx == FX_GRID) {                     /* soleil retro pose sur l'horizon */
    int cx = W / 2, cy = 560, R = 250;
    for (int y = -R; y < R / 3; y += 2) {
      float k = (float)(y + R) / (R * 4 / 3);
      if (y > -R / 4 && ((y + R) / 2) % (6 + (y + R / 4) / 14) < 2 + (y + R / 4) / 10) continue;   /* bandes */
      int hw = (int)sqrtf((float)R * R - (float)y * y);
      uint32_t c1 = S.th->accent, c2 = S.th->accent2;
      uint32_t c = (uint32_t)(((int)(((c2 >> 16) & 255) * (1 - k) + ((c1 >> 16) & 255) * k)) << 16 |
                              ((int)(((c2 >> 8) & 255) * (1 - k) + ((c1 >> 8) & 255) * k)) << 8 |
                              ((int)((c2 & 255) * (1 - k) + (c1 & 255) * k)));
      set_color(c, 150);
      SDL_Rect rr = { cx - hw, cy + y, hw * 2, 2 };
      SDL_RenderFillRect(S.r, &rr);
    }
  }

  if (animated) draw_particles(0);
}

/* ------------------------------------------------------------------ */
/* Effets de fond animes (V2)                                          */
/* ------------------------------------------------------------------ */
/* Carte graphique : ligne lissee facon neon (bords qui s'estompent), en coordonnees
   1920x1080 mais dessinee a la resolution de l'ecran (4K) */
static void soft_line(float x0, float y0, float x1, float y1, float w, uint32_t c, int a0, int a1) {
  float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy);
  if (l < 0.01f) return;
  float nx = -dy / l * w / 2, ny = dx / l * w / 2;
  SDL_Vertex v[6];
  float px[6] = { x0 + nx, x0, x0 - nx, x1 + nx, x1, x1 - nx }, py[6] = { y0 + ny, y0, y0 - ny, y1 + ny, y1, y1 - ny };
  for (int i = 0; i < 6; i++) {
    v[i].position.x = px[i]; v[i].position.y = py[i];
    v[i].color.r = (c >> 16) & 255; v[i].color.g = (c >> 8) & 255; v[i].color.b = c & 255;
    int a = i < 3 ? a0 : a1;
    v[i].color.a = (Uint8)(i % 3 == 1 ? (a > 255 ? 255 : a) : 0);
    v[i].tex_coord.x = v[i].tex_coord.y = 0;
  }
  static const int idx[12] = { 0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4 };
  SDL_RenderGeometry(S.r, NULL, v, 6, idx, 12);
}
static void neon_line(float x0, float y0, float x1, float y1, uint32_t c, int a) {
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_ADD);
  soft_line(x0, y0, x1, y1, 9, c, a / 3, a / 3);       /* halo */
  soft_line(x0, y0, x1, y1, 2.2f, c, a, a);            /* coeur */
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
}
/* point lumineux : coeur net + halo doux (texture de halo agrandie) */
static void soft_dot(float x, float y, float r, uint32_t c, int a) {
  if (a > 255) a = 255;
  if (a <= 0) return;
  SDL_SetTextureColorMod(S.glow, (c >> 16) & 255, (c >> 8) & 255, c & 255);
  SDL_SetTextureAlphaMod(S.glow, (Uint8)a);
  SDL_FRect d = { x - r * 4, y - r * 4, r * 8, r * 8 };
  SDL_RenderCopyF(S.r, S.glow, NULL, &d);
  SDL_SetTextureColorMod(S.glow, 255, 255, 255);
  SDL_FRect k = { x - r, y - r, r * 2, r * 2 };
  SDL_RenderCopyF(S.r, S.glow, NULL, &k);
}
static void fx_grid(void) {                      /* grille synthwave qui avance vers toi */
  int hz = 600, vx = W / 2;
  S.grid_phase += S.dt * 0.6f;
  if (S.grid_phase > 1) S.grid_phase -= 1;
  if (!S.lite) {                                 /* carte graphique : lignes neon lissees */
    glow(vx, hz, 900, S.th->accent, ga(60));     /* lueur sur l'horizon */
    neon_line(0, hz, W, hz, S.th->accent, 200);
    for (int k = 0; k < 22; k++) {
      float t = (k + S.grid_phase) / 22, y = hz + (H - hz) * t * t;
      neon_line(0, y, W, y, S.th->accent, (int)(25 + 150 * t));
    }
    for (int i = -14; i <= 14; i++) neon_line(vx + i * 30.0f, hz, vx + i * 260.0f, H, S.th->accent, 70);
    return;
  }
  set_color(S.th->accent, 120);
  SDL_RenderDrawLine(S.r, 0, hz, W, hz);
  int n = S.lite ? 12 : 18;
  for (int k = 0; k < n; k++) {
    float t = (k + S.grid_phase) / n, y = hz + (H - hz) * t * t;
    set_color(S.th->accent, (int)(20 + 90 * t));
    SDL_RenderDrawLine(S.r, 0, (int)y, W, (int)y);
  }
  for (int i = -12; i <= 12; i++) {
    set_color(S.th->accent, 50);
    SDL_RenderDrawLine(S.r, vx + i * 30, hz, vx + i * 260, H);
  }
}

static void fx_warp(void) {                      /* hyperespace : etoiles qui filent */
  int n = S.lite ? 80 : 160;
  float sp = S.dt * 60;
  for (int i = 0; i < n; i++) {
    if (S.star[i].z <= 0.02f) {
      S.star[i].x = (rand() % 2000 - 1000) / 1000.0f; S.star[i].y = (rand() % 2000 - 1000) / 1000.0f;
      S.star[i].z = 1; S.star[i].px = S.star[i].py = -1;
    }
    S.star[i].z -= 0.006f * sp * (0.5f + S.star[i].z);
    if (S.star[i].z <= 0.02f) continue;
    float sx = W / 2 + S.star[i].x / S.star[i].z * W * 0.5f, sy = H / 2 + S.star[i].y / S.star[i].z * H * 0.5f;
    if (sx < 0 || sx > W || sy < 0 || sy > H) { S.star[i].z = 0; continue; }
    if (S.star[i].px >= 0 && !S.lite) {          /* carte graphique : trainee lissee, tete brillante */
      int a = (int)(255 * (1.15f - S.star[i].z));
      if (a > 255) a = 255;
      uint32_t c = i % 3 ? 0xdfe8ff : S.th->accent;
      float tx = sx - (sx - W / 2) * 0.09f, ty = sy - (sy - H / 2) * 0.09f;
      float wd = 1.2f + 3.0f * (1 - S.star[i].z);
      SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_ADD);
      soft_line(tx, ty, sx, sy, wd * 3, c, 0, a / 3);
      soft_line(tx, ty, sx, sy, wd, c, 0, a);
      SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
      if (S.star[i].z < 0.45f) soft_dot(sx, sy, wd * 0.8f, c, a / 2);
    } else if (S.star[i].px >= 0) {
      int a = (int)(255 * (1.15f - S.star[i].z));
      if (a > 255) a = 255;
      set_color(i % 3 ? 0xffffff : S.th->accent, a);
      /* trainee allongee vers le centre, epaisse de 2 pixels quand l'etoile est proche */
      float tx = sx - (sx - W / 2) * 0.06f, ty = sy - (sy - H / 2) * 0.06f;
      SDL_RenderDrawLine(S.r, (int)tx, (int)ty, (int)sx, (int)sy);
      if (S.star[i].z < 0.5f) SDL_RenderDrawLine(S.r, (int)tx + 1, (int)ty, (int)sx + 1, (int)sy);
    }
    S.star[i].px = sx; S.star[i].py = sy;
  }
}

static void fx_rain(void) {                      /* pluie de code */
  static const char CH[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  if (S.lite && !S.glyph[0]) {
    for (int i = 0; i < 36; i++) {
      char s[2] = { CH[i], 0 };
      SDL_Color w = { 255, 255, 255, 255 };
      TTF_Font *hf = font_hi(S.f22);           /* ecran 4K : lettres en double resolution */
      SDL_Surface *g = TTF_RenderUTF8_Blended(hf ? hf : S.f22, s, w);
      if (!g) return;
      S.glyph[i] = SDL_CreateTextureFromSurface(S.r, g);
      SDL_FreeSurface(g);
      if (!S.glyph[i]) return;
      SDL_SetTextureBlendMode(S.glyph[i], SDL_BLENDMODE_BLEND);
    }
  }
  if (!S.lite) {                                 /* carte graphique : 3 profondeurs, tete lumineuse */
    /* toutes les lettres dans une seule texture : le GPU recoit un seul lot au lieu
       d'un envoi par lettre (sur PS5, chaque envoi coute cher) */
    static SDL_Texture *atlas;
    static SDL_Rect gr[36];
    if (!atlas) {
      TTF_Font *hf = font_hi(S.f22);
      TTF_Font *f = hf ? hf : S.f22;
      SDL_Surface *g[36];
      int aw = 0, ah = 0;
      for (int i = 0; i < 36; i++) {
        char t2[2] = { CH[i], 0 };
        SDL_Color wc = { 255, 255, 255, 255 };
        g[i] = TTF_RenderUTF8_Blended(f, t2, wc);
        if (g[i]) { gr[i] = (SDL_Rect){ aw, 0, g[i]->w, g[i]->h }; aw += g[i]->w + 2; if (g[i]->h > ah) ah = g[i]->h; }
      }
      SDL_Surface *as = aw && ah ? SDL_CreateRGBSurfaceWithFormat(0, aw, ah, 32, SDL_PIXELFORMAT_ARGB8888) : NULL;
      for (int i = 0; i < 36; i++) if (g[i]) {
        if (as) { SDL_SetSurfaceBlendMode(g[i], SDL_BLENDMODE_NONE); SDL_BlitSurface(g[i], NULL, as, &gr[i]); }
        SDL_FreeSurface(g[i]);
      }
      if (as) { atlas = SDL_CreateTextureFromSurface(S.r, as); SDL_FreeSurface(as); }
      if (!atlas) return;
      SDL_SetTextureBlendMode(atlas, SDL_BLENDMODE_BLEND);
    }
    static struct { float x, y, r; int a; } heads[64];
    int nh = 0;
    float gsc = font_hi(S.f22) ? 0.5f : 1.0f;
    int cols = 64, cw = W / 48;
    for (int c = 0; c < cols; c++) {
      float depth = 0.55f + 0.45f * ((c * 37) % 3) / 2.0f;   /* 0,55 au fond .. 1 devant */
      float gh = 26 * depth;
      if (S.drop[c].v <= 0) { S.drop[c].v = 3 + rand() % 6; S.drop[c].y = -(rand() % H); S.drop[c].len = 8 + rand() % 16; S.drop[c].seed = rand(); }
      S.drop[c].y += S.drop[c].v * depth * S.dt * 60;
      if (S.drop[c].y - S.drop[c].len * gh > H) S.drop[c].v = 0;
      int head = (int)(S.drop[c].y / gh);
      float x = (float)((c * 131) % (W / cw)) * cw + cw / 2.0f + (c % 2) * cw * 0.5f;
      for (int k = 0; k < S.drop[c].len; k++) {
        int row = head - k;
        float y = row * gh;
        if (y < -gh || y > H) continue;
        void *t = NULL;
        uint32_t col = k == 0 ? 0xffffff : k < 3 ? mix_color(0xffffff, S.th->accent, 0.6f) : S.th->accent;
        float fall = 1.0f - (float)k / S.drop[c].len;
        int al = (int)((k == 0 ? 235 : 150 * fall * fall) * depth);
        if (y < 150) al = al * (y < 0 ? 0 : (int)y) / 150 / 3;
        if (k == 0 && al > 40 && nh < 64) { heads[nh].x = x; heads[nh].y = y + gh / 2; heads[nh].r = 3.5f * depth; heads[nh].a = al / 2; nh++; }
        (void)t;
        int gi = (int)((unsigned)(S.drop[c].seed + row * 7 + (k == 0 ? S.frame / 4 : 0)) % 36);
        SDL_SetTextureColorMod(atlas, (col >> 16) & 255, (col >> 8) & 255, col & 255);
        SDL_SetTextureAlphaMod(atlas, (Uint8)al);
        float sc = gsc * depth;
        SDL_FRect d = { x - gr[gi].w * sc / 2, y, gr[gi].w * sc, gr[gi].h * sc };
        SDL_RenderCopyF(S.r, atlas, &gr[gi], &d);
      }
    }
    for (int i = 0; i < nh; i++) soft_dot(heads[i].x, heads[i].y, heads[i].r, S.th->accent, heads[i].a);
    return;
  }
  int cols = S.lite ? 32 : 48, cw = W / cols, gh = 26;
  for (int c = 0; c < cols; c++) {
    if (S.drop[c].v <= 0) { S.drop[c].v = 3 + rand() % 6; S.drop[c].y = -(rand() % H); S.drop[c].len = 8 + rand() % 14; S.drop[c].seed = rand(); }
    S.drop[c].y += S.drop[c].v * S.dt * 60;
    if (S.drop[c].y - S.drop[c].len * gh > H) S.drop[c].v = 0;
    int head = (int)(S.drop[c].y / gh);
    for (int k = 0; k < S.drop[c].len; k++) {
      int row = head - k, y = row * gh;
      if (y < -gh || y > H) continue;
      SDL_Texture *t = S.glyph[(unsigned)(S.drop[c].seed + row * 7 + (k == 0 ? S.frame / 4 : 0)) % 36];
      uint32_t col = k == 0 ? 0xffffff : S.th->accent;
      SDL_SetTextureColorMod(t, (col >> 16) & 255, (col >> 8) & 255, col & 255);
      int al = k == 0 ? 150 : 95 * (S.drop[c].len - k) / S.drop[c].len;
      if (y < 150) al = al * (y < 0 ? 0 : y) / 150 / 3;      /* presque invisible derriere la barre du haut */
      SDL_SetTextureAlphaMod(t, (Uint8)al);
      int w, h; SDL_QueryTexture(t, NULL, NULL, &w, &h);
      if (font_hi(S.f22)) { w /= 2; h /= 2; }
      SDL_Rect d = { c * cw + (cw - w) / 2, y, w, h };
      SDL_RenderCopy(S.r, t, NULL, &d);
    }
  }
}

/* vitesse de l'effet reglee dans le Studio Theme (50 % = vitesse d'origine) */
static float fx_k(void) { int v = S.th->fx_speed ? S.th->fx_speed : 50; return 0.25f + v / 66.0f; }

/* Braises : etincelles chaudes qui montent en ondulant et scintillent (carte graphique) */
static void fx_embers(void) {
  enum { N = 110 };
  static struct { float x, y, v, s, ph; int c; } E[N];
  static int init;
  float k = fx_k() * S.dt * 60;
  for (int i = 0; i < N; i++) {
    if (!init || E[i].y < -20) {
      E[i].x = (float)(rand() % W); E[i].y = init ? H + rand() % 80 : (float)(rand() % H);
      E[i].v = 0.6f + (rand() % 100) / 70.0f; E[i].s = 0.8f + (rand() % 100) / 45.0f;
      E[i].ph = (rand() % 628) / 100.0f; E[i].c = rand() % 4;
    }
    E[i].y -= E[i].v * k;
    E[i].x += sinf(E[i].y * 0.012f + E[i].ph) * 0.6f * k;
    static const uint32_t C[3] = { 0xff6a1a, 0xffa53a, 0xffd27a };
    uint32_t c = E[i].c == 3 ? S.th->accent : C[E[i].c];
    float fl = 0.65f + 0.35f * sinf(S.frame * 0.21f + E[i].ph * 7);
    int a = (int)(210 * fl * (E[i].y < H * 0.25f ? E[i].y / (H * 0.25f) : 1));
    SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_ADD);
    soft_line(E[i].x, E[i].y, E[i].x - sinf(E[i].y * 0.012f + E[i].ph) * 4, E[i].y + 10 * E[i].s, 1.6f * E[i].s, c, a, 0);
    SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
    soft_dot(E[i].x, E[i].y, E[i].s * 0.9f, c, a);
  }
  init = 1;
}

/* Aurore : voiles de lumiere qui ondulent en haut de l'ecran */
static void fx_aurora(void) {
  enum { NX = 64 };
  float t = SDL_GetTicks() / 1000.0f * fx_k();
  for (int band = 0; band < 3; band++) {
    uint32_t c = band == 1 ? S.th->accent2 : band == 2 ? mix_color(S.th->accent, 0xffffff, 0.35f) : S.th->accent;
    SDL_Vertex v[(NX + 1) * 3];
    int idx[NX * 12], k = 0;
    for (int i = 0; i <= NX; i++) {
      float x = (float)W * i / NX, u = (float)i / NX;
      float mid = H * (0.22f + 0.06f * band) + 60 * sinf(u * 5.0f + t * 0.35f + band * 1.7f) + 25 * sinf(u * 13.0f - t * 0.6f + band);
      float hgt = 170 + 90 * sinf(u * 3.0f + t * 0.25f + band * 2.1f);
      float shimmer = 0.55f + 0.45f * sinf(u * 22.0f + t * 1.3f + band * 3);
      float ys[3] = { mid - hgt, mid, mid + hgt * 0.5f };
      int as[3] = { 0, (int)(120 * shimmer), 0 };
      for (int r = 0; r < 3; r++) {
        SDL_Vertex *p = &v[i * 3 + r];
        p->position.x = x; p->position.y = ys[r];
        p->color.r = (c >> 16) & 255; p->color.g = (c >> 8) & 255; p->color.b = c & 255; p->color.a = (Uint8)as[r];
        p->tex_coord.x = p->tex_coord.y = 0;
      }
    }
    for (int i = 0; i < NX; i++)
      for (int r = 0; r < 2; r++) {
        int a = i * 3 + r, b = a + 1, c2 = a + 3, d = a + 4;
        idx[k++] = a; idx[k++] = c2; idx[k++] = d; idx[k++] = a; idx[k++] = d; idx[k++] = b;
      }
    SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_ADD);
    SDL_RenderGeometry(S.r, NULL, v, (NX + 1) * 3, idx, k);
    SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
  }
}

/* Bokeh : grosses bulles de lumiere floues qui derivent a plusieurs profondeurs */
static void fx_bokeh(void) {
  enum { N = 34 };
  static struct { float x, y, r, vx, vy, ph; int c; } B[N];
  static int init;
  if (!init) {
    for (int i = 0; i < N; i++) {
      B[i].x = (float)(rand() % W); B[i].y = (float)(rand() % H); B[i].r = 18 + rand() % 70;
      B[i].vx = ((rand() % 100) - 50) / 160.0f; B[i].vy = -0.1f - (rand() % 100) / 260.0f;
      B[i].ph = (rand() % 628) / 100.0f; B[i].c = rand() % 3;
    }
    init = 1;
  }
  float k = fx_k() * S.dt * 60;
  for (int i = 0; i < N; i++) {
    B[i].x += B[i].vx * k; B[i].y += B[i].vy * k * (90.0f / B[i].r);
    if (B[i].y < -B[i].r * 2) { B[i].y = H + B[i].r * 2; B[i].x = (float)(rand() % W); }
    if (B[i].x < -B[i].r * 2) B[i].x = W + B[i].r * 2;
    if (B[i].x > W + B[i].r * 2) B[i].x = -B[i].r * 2;
    uint32_t c = B[i].c == 0 ? S.th->accent : B[i].c == 1 ? S.th->accent2 : 0xffffff;
    int a = (int)((40 + 30 * sinf(S.frame * 0.02f + B[i].ph)) * (60.0f / B[i].r + 0.4f));
    glow((int)B[i].x, (int)B[i].y, (int)B[i].r, c, a > 120 ? 120 : a);
  }
}

/* Rayons : faisceaux de lumiere qui balaient lentement depuis le haut */
static void fx_rays(void) {
  float t = SDL_GetTicks() / 1000.0f * fx_k();
  static const float SX[2] = { 0.18f, 0.82f };
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_ADD);
  for (int src = 0; src < 2; src++)
    for (int r = 0; r < 4; r++) {
      float ang = (src ? -1 : 1) * (0.25f + 0.22f * r) + 0.12f * sinf(t * 0.3f + r * 1.3f + src * 2);
      float len = H * 1.25f, wd = 0.07f + 0.03f * r;
      float x0 = W * SX[src], y0 = -40;
      float ax = x0 + sinf(ang - wd) * len, ay = y0 + cosf(ang - wd) * len;
      float bx = x0 + sinf(ang + wd) * len, by = y0 + cosf(ang + wd) * len;
      uint32_t c = r % 2 ? S.th->accent2 : S.th->accent;
      int a = (int)(38 + 18 * sinf(t * 0.7f + r * 2.1f + src));
      SDL_Vertex v[3];
      float px[3] = { x0, ax, bx }, py[3] = { y0, ay, by };
      for (int i = 0; i < 3; i++) {
        v[i].position.x = px[i]; v[i].position.y = py[i];
        v[i].color.r = (c >> 16) & 255; v[i].color.g = (c >> 8) & 255; v[i].color.b = c & 255;
        v[i].color.a = (Uint8)(i ? 0 : a);
        v[i].tex_coord.x = v[i].tex_coord.y = 0;
      }
      static const int idx[3] = { 0, 1, 2 };
      SDL_RenderGeometry(S.r, NULL, v, 3, idx, 3);
    }
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
}

static void draw_fx(void) {
  float keep = S.dt;
  S.dt *= fx_k();                                /* vitesse reglee dans le Studio Theme */
  switch (S.th->fx) {
  case FX_GRID: fx_grid(); break;
  case FX_WARP: fx_warp(); break;
  case FX_RAIN: fx_rain(); break;
  }
  S.dt = keep;
  if (S.lite) return;                            /* effets reserves a la carte graphique */
  switch (S.th->fx) {
  case FX_EMBERS: fx_embers(); break;
  case FX_AURORA: fx_aurora(); break;
  case FX_BOKEH: fx_bokeh(); break;
  case FX_RAYS: fx_rays(); break;
  }
}

static void draw_tools_bg(void) {                /* menu Reglages : fond sobre, a part des jeux */
  if (S.sec == SEC_PAYLOAD && cs_photo(11, 120)) return;   /* Payloads et Mods : leur image, assombrie */
  if (S.sec == SEC_MODS && cs_photo(12, 175)) return;
  if (S.sec == SEC_SYS && cs_photo(14, 185)) return;
  set_color(0x1c1e23, 255);                     /* une seule couleur, rien d'autre */
  SDL_Rect r = { 0, 0, W, H };
  SDL_RenderFillRect(S.r, &r);
}

static void draw_topbar(void) {
  int lx = CAR_X;
  if (SEC_TOOL(S.sec)) {                         /* menu Reglages : le nom de la page */
    draw_text(S.f48, tw_stat && S.sec == SEC_SYS ? tr("État de la console") : sec_name(S.sec), lx, 40, 0xffffff, 0, W - 2 * CAR_X);
    return;
  }
  /* logo */
  draw_text(S.f36, "LAUNCHER", lx, 44, 0xffffff, 0, 0);
  int lw = text_w(S.f36, "LAUNCHER");
  draw_text(S.f36, "5", lx + lw + 4, 44, S.th->accent, 0, 0);
  draw_text_a(S.f22, "v" L5_VERSION "  ·  by " L5_AUTHOR, lx + 2, 90, 0x9aa4b5, 0, 0, 150);

  /* section affichee : les autres sont dans le panneau de gauche (○) */
  {
    int x0 = lx + lw + 90, tw = text_w(S.f30, sec_name(S.sec));
    draw_text(S.f30, sec_name(S.sec), x0, 48, 0xffffff, 0, W - CAR_X - 230 - x0);
    fill_round(x0, 92, tw, 5, 2, S.th->accent, 255);
    if (!S.lite) glow(x0 + tw / 2, 94, (int)(tw * 0.9f), S.th->accent, ga(90));
    draw_text_a(S.f22, "○  Menu", x0 + tw + 34, 56, 0x9aa4b5, 0, 0, 170);
  }
  {                                              /* icone de la section, en haut au centre : surgit a chaque changement */
    static int last = -1;
    static Uint32 t0;
    if (S.sec != last) { last = S.sec; t0 = SDL_GetTicks(); }
    float k = (SDL_GetTicks() - t0) / 320.0f;
    if (k > 1) k = 1;
    float e = 1 - (1 - k) * (1 - k) * (1 - k);   /* ralentit en arrivant */
    float pop = k < 1 ? 0.55f + 0.45f * e + 0.08f * sinf(k * 3.14159f) : 1;
    draw_sec_icon(S.sec, W / 2, 74, (int)(116 * pop), 0xffffff, (int)(255 * e));
  }

  /* heure et date */
  time_t now = time(NULL);
  struct tm *tm = localtime(&now);
  char clk[16], day[32];
  static const char *JOURS[] = { "dim.", "lun.", "mar.", "mer.", "jeu.", "ven.", "sam." };
  if (S.th->clock == CLOCK_HIDDEN) return;
  if (S.th->clock == CLOCK_12) {
    int h12 = tm->tm_hour % 12 ? tm->tm_hour % 12 : 12;
    snprintf(clk, sizeof clk, "%d:%02d %s", h12, tm->tm_min, tm->tm_hour < 12 ? "AM" : "PM");
  } else strftime(clk, sizeof clk, "%H:%M", tm);
  snprintf(day, sizeof day, "%s %d/%02d", tr(JOURS[tm->tm_wday]), tm->tm_mday, tm->tm_mon + 1);
  draw_text(S.f36, clk, W - CAR_X, 40, 0xffffff, 2, 0);
  draw_text(S.f22, day, W - CAR_X, 86, 0x9aa4b5, 2, 0);
  /* IP (pratique pour le FTP), espace libre, temperature : mis a jour toutes les 5 s */
  if (!S.sys_t || SDL_GetTicks() - S.sys_t > 5000) {
    char ip[64]; long long mb; int tc;
    plat_sysinfo(ip, sizeof ip, &mb, &tc);
    char part[3][48] = { "", "", "" };
    if (ip[0] && !S.menu.hide_ip) snprintf(part[0], sizeof part[0], "%s", ip);
    if (mb >= 0) snprintf(part[1], sizeof part[1], mb >= 10240 ? tr("%lld Go libres") : tr("%lld Mo libres"),
                          mb >= 10240 ? mb / 1024 : mb);
    if (tc > 0) snprintf(part[2], sizeof part[2], "%d°C", tc);
    S.sysline[0] = 0;
    for (int i = 0; i < 3; i++) if (part[i][0]) {
      if (S.sysline[0]) strncat(S.sysline, "  ·  ", sizeof S.sysline - strlen(S.sysline) - 1);
      strncat(S.sysline, part[i], sizeof S.sysline - strlen(S.sysline) - 1);
    }
    S.sys_t = SDL_GetTicks();
  }
  if (S.sysline[0]) draw_text_a(S.f22, S.sysline, W - CAR_X, 114, 0x9aa4b5, 2, 0, 170);
  const char *act = active_line();               /* payloads actifs, sous l'IP */
  int toasting = S.toast[0] && SDL_GetTicks() < S.toast_until;   /* un message passe devant */
  int ay = S.sysline[0] ? 140 : 114;
  if (act[0] && !toasting) draw_text_a(S.f22, act, W - CAR_X, ay, 0x2ecc71, 2, 0, 200);
  /* images par seconde (mesurees sur la derniere seconde) et resolution reelle de l'ecran */
  static Uint32 fps_t0; static int fps_n, fps_v; static char perf[64];
  fps_n++;
  if (!fps_t0) fps_t0 = SDL_GetTicks();
  if (SDL_GetTicks() - fps_t0 >= 1000) {
    fps_v = (int)(fps_n * 1000.0 / (SDL_GetTicks() - fps_t0) + 0.5);
    fps_n = 0; fps_t0 = SDL_GetTicks();
    int ow = 0, oh = 0;
    SDL_GetRendererOutputSize(S.r, &ow, &oh);
    snprintf(perf, sizeof perf, "%d %s  ·  %dx%d", fps_v, tr("i/s"), ow, oh);
  }
  if (perf[0] && !toasting) draw_text_a(S.f22, perf, W - CAR_X, act[0] ? ay + 26 : ay, fps_v >= 55 ? 0x9aa4b5 : 0xffb340, 2, 0, 170);
}

static void playtime_str(long secs, char *out, size_t n) {
  if (secs < 3600) snprintf(out, n, tr("%ld min de jeu"), secs / 60 > 0 ? secs / 60 : 1);
  else snprintf(out, n, tr("%ld h %02ld de jeu"), secs / 3600, (secs % 3600) / 60);
}

static void ago(time_t when, char *out, size_t n) {
  long d = (long)(time(NULL) - when);
  if (d < 60) snprintf(out, n, "à l'instant");
  else if (d < 3600) snprintf(out, n, tr("il y a %ld min"), d / 60);
  else if (d < 86400) snprintf(out, n, tr("il y a %ld h"), d / 3600);
  else snprintf(out, n, tr("il y a %ld j"), d / 86400);
}

static void pill(int x, int y, const char *txt, uint32_t bg, uint32_t fg, int filled, TTF_Font *f) {
  int w = text_w(f, txt), h = TTF_FontHeight(f);
  if (filled) fill_round(x, y, w + 56, h + 26, (h + 26) / 2, bg, 255);
  else outline_round(x, y, w + 56, h + 26, (h + 26) / 2, 2, bg, 200);
  draw_text(f, txt, x + 28, y + 13, fg, 0, 0);
}

static int pay_active(const App *a);
/* byepervisor, HyperHEN… : demandent le mode repos. Visibles (mises a jour par le catalogue),
   mais jamais envoyes ni mis au demarrage. */
static int pay_incompatible(const App *a) {
  if (!a || a->kind != KIND_PAYLOAD) return 0;
  const char *b = strrchr(a->path, '/');
  return payload_excluded(a->title) || payload_excluded(b ? b + 1 : a->path);
}
static int payload_sensitive(const App *a);
static const char *pay_label(const App *a);
/* --- Reprendre / Nouveau : le dernier jeu lance et les jeux tout juste installes --- */
static App *resume_app(void) {                   /* dernier jeu lance depuis moins de 14 jours */
  static Uint32 at = (Uint32)-1;
  static App *cached;
  if (at == S.frame) return cached;
  at = S.frame;
  App *best = NULL;
  time_t bt = 0, now = time(NULL);
  for (int i = 0; i < S.menu.nstats; i++) {
    Stat *st = &S.menu.stats[i];
    if (st->last <= bt || now - st->last > 14 * 86400) continue;
    App *a = menu_find_app(&S.menu, st->id);
    if (!a || a->kind == KIND_SYSTEM || a->kind == KIND_PAYLOAD) continue;
    best = a;
    bt = st->last;
  }
  return cached = best;
}

static int app_is_new(App *a) {                  /* installe il y a moins de 7 jours, jamais lance */
  if (!a || a->kind == KIND_SYSTEM || a->kind == KIND_PAYLOAD) return 0;
  Stat *st = menu_stat(&S.menu, a->id, 0);
  if (st && st->launches) return 0;
  return app_tag(a, FIL_NEW);
}

/* texte de la pastille (« ▶ REPRENDRE », « NOUVEAU ») ou NULL */
static const char *fresh_tag(Entry *e, char *buf, size_t n) {
  if (!e) return NULL;
  if (e->app->kind == KIND_PAYLOAD) {
    if (pay_incompatible(e->app)) { snprintf(buf, n, "⊘ %s", tr("INCOMPATIBLE")); return buf; }
    if (pay_active(e->app)) { snprintf(buf, n, "● %s %s", pay_label(e->app), tr("ACTIF")); return buf; }
    if (payload_sensitive(e->app)) { snprintf(buf, n, "⚠ %s", tr("NOYAU")); return buf; }   /* a lancer au demarrage */
    return NULL;
  }
  if (e->app == resume_app()) { snprintf(buf, n, "▶ %s", tr("REPRENDRE")); return buf; }
  if (app_is_new(e->app)) { snprintf(buf, n, "%s", tr("NOUVEAU")); return buf; }
  return NULL;
}

static int fresh_pill_w(const char *t) { return t ? text_w(S.f22, t) + 30 : 0; }

static void fresh_pill(const char *t, int x, int y, int h, int a) {
  if (!t) return;
  int w = fresh_pill_w(t), on = !strncmp(t, "●", 3), off = !strncmp(t, "⊘", 3);   /* actif : vert, incompatible : rouge */
  fill_round(x, y, w, h, h / 2, on ? 0x2ecc71 : off ? 0xd63a3a : 0xffffff, (int)(0.92f * a));
  draw_text_a(S.f22, t, x + 15, y + (h - 26) / 2, off ? 0xffffff : 0x0a0a12, 0, 0, a);
}

/* ------------------------------------------------------------------ */
/* Payloads connus : categorie, description, et port ouvert quand ils   */
/* tournent (statut « ACTIF » verifie en arriere-plan)                  */
/* ------------------------------------------------------------------ */
/* probe : 1 seulement si une connexion de test est sans effet sur le payload (FTP, web) ;
   les autres (shell, journal, debogueur) ne sont jamais contactes. */
typedef struct { const char *key, *cat, *desc; int port, probe; } PayInfo;
/* nom du service verifie (la pastille dit « FTP ACTIF » : un serveur FTP tourne, quel qu'il soit) */
static const char *pay_service(const char *key) { return !strcmp(key, "ftp") ? "FTP" : !strcmp(key, "websrv") ? "WEB" : ""; }
static const PayInfo PAYINFO[] = {
  { "ftp", "Réseau", "Serveur FTP : les fichiers de la console depuis ton PC", 2121, 1 },
  { "klog", "Debug", "Journal du noyau en direct sur le réseau", 3232, 0 },
  { "shsrv", "Outils", "Terminal à distance (telnet)", 2323, 0 },
  { "websrv", "Outils", "Serveur web : homebrews dans le navigateur", 8080, 1 },
  { "gdbsrv", "Debug", "Débogage à distance avec GDB", 2159, 0 },
  { "kstuff", "Jailbreak", "Fonctions avancées du noyau (fself, fpkg)", 0, 0 },
  { "etahen", "Jailbreak", "Menu homebrew et outils de la scène", 0, 0 },
  { "byepervisor", "Jailbreak", "Désactive l'hyperviseur (firmwares compatibles)", 0, 0 },
  { "elfldr", "Outils", "Chargeur ELF : reçoit les payloads sur le port 9021", 0, 0 },
  { "launcher5", "Outils", "Launcher5 lui-même", 0, 0 },
};
#define NPAYINFO (int)(sizeof PAYINFO / sizeof PAYINFO[0])

static const PayInfo *pay_info(const App *a) {
  if (!a || a->kind != KIND_PAYLOAD) return NULL;
  const char *b = strrchr(a->path, '/');
  b = b ? b + 1 : a->path[0] ? a->path : a->id;
  char low[NAME_LEN];
  size_t k = 0;
  for (; b[k] && k + 1 < sizeof low; k++) low[k] = (char)tolower((unsigned char)b[k]);
  low[k] = 0;
  for (int i = 0; i < NPAYINFO; i++) if (strstr(low, PAYINFO[i].key)) return &PAYINFO[i];
  return NULL;
}

/* couleur et symbole d'un payload selon sa categorie (fiche du gestionnaire, sinon table) */
static void payload_style(const App *a, uint32_t *col, const char **glyph) {
  const PayInfo *pi = pay_info(a);
  char c[64];
  snprintf(c, sizeof c, "%s", a->cat[0] ? a->cat : pi ? pi->cat : "");
  for (char *p = c; *p; p++) *p = (char)tolower((unsigned char)*p);
  if (strstr(c, "jailbreak") || strstr(c, "system")) { *col = 0xd63a3a; *glyph = "⚡"; }
  else if (strstr(c, "network") || strstr(c, "server") || strstr(c, "réseau")) { *col = 0x2f8fe0; *glyph = "⇅"; }
  else if (strstr(c, "debug")) { *col = 0x9b59b6; *glyph = "◎"; }
  else if (strstr(c, "loader")) { *col = 0xe67e22; *glyph = "⇪"; }
  else if (c[0]) { *col = 0x16a085; *glyph = "⚙"; }
  else { *col = 0x5b6b82; *glyph = "⚙"; }
}

/* un service ecoute-t-il sur ce port de la console ? (connexion locale, 200 ms max) */
static int port_open(int port) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return 0;
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  struct sockaddr_in sa;
  memset(&sa, 0, sizeof sa);
  sa.sin_family = AF_INET;
  sa.sin_port = htons((uint16_t)port);
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int ok = 0;
  if (!connect(fd, (struct sockaddr *)&sa, sizeof sa)) ok = 1;
  else if (errno == EINPROGRESS) {
    fd_set w;
    FD_ZERO(&w);
    FD_SET(fd, &w);
    struct timeval tv = { 0, 200000 };
    if (select(fd + 1, NULL, &w, NULL, &tv) > 0) {
      int err = 0;
      socklen_t l = sizeof err;
      ok = !getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &l) && !err;
    }
  }
  close(fd);
  return ok;
}

static volatile int pay_up[NPAYINFO];            /* 1 : le port du payload repond */
static volatile Uint32 pay_want;                 /* derniere fois que l'ecran en avait besoin */
static int pay_thread_on;

static int pay_probe_thread(void *u) {           /* toutes les 2,5 s, seulement quand on regarde */
  (void)u;
  for (;;) {
    if (SDL_GetTicks() - pay_want < 6000)
      for (int i = 0; i < NPAYINFO; i++) if (PAYINFO[i].probe) pay_up[i] = port_open(PAYINFO[i].port);
    SDL_Delay(2500);
  }
  return 0;
}

/* Payloads actifs, affiches sous l'IP : noms des processus (kstuff, ShadowMount, FTP…) et
   port de l'interface web de Kraken (8097), verifies toutes les 4 s en arriere-plan. */
static char act_buf[2][120];
static SDL_atomic_t act_idx;

static int active_thread(void *u) {
  (void)u;
  static char procs[24576];
  static const struct { const char *prefix, *label; } KNOWN[] = {
    { "kstuff", "kstuff" }, { "etahen", "etaHEN" }, { "shadowmount", "ShadowMount" },
    { "ftpsrv", "FTP" }, { "zftpd", "FTP" }, { "websrv", "Web" },
  };
  for (;;) {
    int on[8] = { 0 }, kraken;
    if (!plat_procs(procs, sizeof procs))
      for (char *l = procs; *l;) {
        char *e = strchr(l, '\n');
        if (e) *e = 0;
        char low[24];
        size_t k = 0;
        for (; l[k] && k + 1 < sizeof low; k++) low[k] = (char)tolower((unsigned char)l[k]);
        low[k] = 0;
        for (size_t i = 0; i < sizeof KNOWN / sizeof KNOWN[0]; i++)
          if (!strncmp(low, KNOWN[i].prefix, strlen(KNOWN[i].prefix))) on[i] = 1;
        if (!e) break;
        l = e + 1;
      }
    kraken = port_open(8097);
    /* ordre : kstuff, etaHEN, ShadowMount, Kraken, FTP, Web */
    const char *show[8];
    int ns = 0;
    for (int i = 0; i < 3; i++) if (on[i]) show[ns++] = KNOWN[i].label;
    if (kraken) show[ns++] = "Kraken";
    if (on[3] || on[4]) show[ns++] = "FTP";
    if (on[5]) show[ns++] = "Web";
    char line[120] = "";
    for (int i = 0; i < ns; i++) {
      if (i) strcat(line, "  ·  ");
      strcat(line, show[i]);
    }
    int w = !SDL_AtomicGet(&act_idx);
    if (line[0]) snprintf(act_buf[w], sizeof act_buf[w], "●  %s", line);
    else act_buf[w][0] = 0;
    SDL_AtomicSet(&act_idx, w);
    SDL_Delay(4000);
  }
  return 0;
}

static const char *active_line(void) {
  static int started;
  if (!started) {
    started = 1;
    SDL_Thread *t = SDL_CreateThread(active_thread, "l5active", NULL);
    if (t) SDL_DetachThread(t);
  }
  return act_buf[SDL_AtomicGet(&act_idx)];
}

static const char *pay_label(const App *a) { const PayInfo *pi = pay_info(a); return pi ? pay_service(pi->key) : ""; }

static int pay_active(const App *a) {
  const PayInfo *pi = pay_info(a);
  if (!pi || !pi->probe) return 0;
  pay_want = SDL_GetTicks();
  if (!pay_thread_on) {
    pay_thread_on = 1;
    SDL_Thread *t = SDL_CreateThread(pay_probe_thread, "l5ports", NULL);
    if (t) SDL_DetachThread(t);
  }
  return pay_up[pi - PAYINFO];
}

/* ligne d'informations sous le titre */
static void meta_line(Entry *e, char *meta, size_t n) {
  if (e->app->kind == KIND_SYSTEM) {
    static const char *DESC[][2] = {
      { "sys:home", "Ferme le launcher et revient à l'accueil de la PS5" },
    };
    snprintf(meta, n, "Réglage");
    for (size_t i = 0; i < sizeof DESC / sizeof DESC[0]; i++)
      if (!strcmp(DESC[i][0], e->app->id)) snprintf(meta, n, "%s", DESC[i][1]);
  } else if (e->app->kind == KIND_PAYLOAD) {
    const PayInfo *pi = pay_info(e->app);
    Stat *st = menu_stat(&S.menu, e->app->id, 0);
    char when[48] = "";
    if (st && st->last) { char w[40]; ago(st->last, w, sizeof w); snprintf(when, sizeof when, tr("  ·  envoyé %s"), w); }
    const char *cat = e->app->cat[0] ? e->app->cat : pi ? tr(pi->cat) : tr("Payload ELF");
    const char *desc = e->app->desc[0] ? e->app->desc : pi ? tr(pi->desc) : "";
    char ver[32] = "";
    if (e->app->ver[0]) snprintf(ver, sizeof ver, "%s  ·  ", e->app->ver);
    if (pay_incompatible(e->app))
      snprintf(meta, n, "⊘ %s", tr("Incompatible avec Launcher5 : demande le mode repos"));
    else if (payload_sensitive(e->app))          /* avertissement permanent */
      snprintf(meta, n, "⚠ %s", tr("À lancer au démarrage, depuis Payload Manager"));
    else if (desc[0]) snprintf(meta, n, "%s%s  ·  %s%s", ver, cat, desc, when);
    else snprintf(meta, n, "%s%s%s", ver, cat, when[0] ? when : tr("  ·  jamais envoyé"));
  } else {
    Stat *st = menu_stat(&S.menu, e->app->id, 0);
    if (st && st->playtime > 0) {
      char when[40], pt[48];
      ago(st->last, when, sizeof when);
      playtime_str(st->playtime, pt, sizeof pt);
      if (st->last) snprintf(meta, n, tr("%s  ·  Dernière session %s"), pt, when);
      else snprintf(meta, n, "%s", pt);
    } else if (st && st->launches) {
      char when[40];
      ago(st->last, when, sizeof when);
      snprintf(meta, n, tr("Lancé %d fois  ·  Dernière session %s"), st->launches, when);
    } else snprintf(meta, n, "Jamais lancé depuis Launcher5");
  }
}

static void draw_hero(Entry *e) {
  S.hero_anim += (1 - S.hero_anim) * ease(0.14f);
  int a = (int)(255 * S.hero_anim), dy = (int)(24 * (1 - S.hero_anim));
  int x = CAR_X, y = 210 + dy;

  if (!e) {
    const char *msg = "Rien à afficher ici";
    draw_text_a(S.f84, msg, x, y + 60, 0xffffff, 0, 1300, a);
    draw_text_a(S.f30, search_q[0] ? "Aucun résultat  ·  ○ pour effacer la recherche" : EMPTY_HINT,
                x, y + 180, 0x9aa4b5, 0, 0, a);
    return;
  }

  /* pastille du type */
  const char *kind = KIND_LABEL[e->app->kind];
  uint32_t kc = S.th->accent;
  int kw = text_w(S.f22, kind);
  fill_round(x, y, kw + 30, 38, 19, kc, (int)(0.9f * a));
  draw_text_a(S.f22, kind, x + 15, y + 6, 0x0a0a12, 0, 0, a);
  char fb[48];
  const char *ft = fresh_tag(e, fb, sizeof fb);
  if (ft) { fresh_pill(ft, x + kw + 42, y, 38, a); kw += fresh_pill_w(ft) + 12; }

  /* titre */
  const char *title = menu_display_name(&S.menu, e->app);
  int maxw = 1500;
  TTF_Font *tf = text_w(S.f84, title) > maxw ? S.f48 : S.f84;
  draw_text_a(tf, title, x - 4, y + 52, 0xffffff, 0, maxw, a);

  /* infos */
  char meta[200];
  meta_line(e, meta, sizeof meta);
  draw_text_a(S.f30, meta, x, y + 170, 0xc9d1dc, 0, maxw, a);

  /* boutons */
  int by = y + 240;
  float pulse = 0.5f + 0.5f * sinf(S.frame * 0.08f);
  const char *main_btn = e->app->kind == KIND_SYSTEM ? "✕  OUVRIR"
                       : e->app->kind == KIND_PAYLOAD ? "✕  ENVOYER"
                       : e->app->kind == KIND_MEDIA || (e->app->flags & APPF_MEDIA) ? "✕  REGARDER" : "✕  JOUER";
  int bw = text_w(S.f30, main_btn) + 56;
  if (S.lite) {
    SDL_SetTextureColorMod(S.btn_glow, (S.th->accent >> 16) & 255, (S.th->accent >> 8) & 255, S.th->accent & 255);
    SDL_SetTextureAlphaMod(S.btn_glow, (Uint8)(ga((int)(70 + 50 * pulse)) * S.hero_anim));
    SDL_Rect gd = { x + bw / 2 - 180, by + 30 - 180, 360, 360 };
    SDL_RenderCopy(S.r, S.btn_glow, NULL, &gd);
  } else
    glow(x + bw / 2, by + 30, (int)(bw * (0.75f + 0.12f * pulse)), S.th->accent, (int)(ga(110) * S.hero_anim));
  pill(x, by, main_btn, S.th->accent, 0x0a0a12, 1, S.f30);
  pill(x + bw + 24, by, "△  OPTIONS", 0xffffff, 0xffffff, 0, S.f30);
}

static int show_badges(void) { return S.sec == SEC_HOME || S.sec == SEC_RECENT || S.sec == SEC_MEDIA || S.sec == SEC_EMU; }

static void fav_badge(int x, int y, int w) {
  int s = w >= 300 ? 44 : 36;
  fill_round(x + w - s - 10, y + 10, s, s, s / 2, 0x000000, 180);
  draw_text(s >= 44 ? S.f30 : S.f22, "★", x + w - 10 - s / 2, y + (s >= 44 ? 13 : 13), S.th->accent, 1, 0);
}

static void draw_app_tile(App *a, int x, int y, int w, int h) {
  int ts = w <= TILE ? TILE : TILE_SEL;
  SDL_Texture *t = tile_tex(a, ts, TH(ts));
  if (t) {
    SDL_Rect d = { x, y, w, h };
    SDL_RenderCopy(S.r, t, NULL, &d);
  }
  if (show_badges() && a->kind != KIND_PS5 && !BOXES) {
    const char *b = KIND_LABEL[a->kind];
    int bw = text_w(S.f22, b);
    fill_round(x + 10, y + 10, bw + 18, 32, 9, 0x000000, 175);
    draw_text(S.f22, b, x + 19, y + 13, 0xffffff, 0, 0);
  }
  if (menu_is_fav(&S.menu, a->id)) fav_badge(x, y, w);
}

static void draw_carousel(void) {
  int sel = *cur_sel();
  float target = (float)sel;
  S.scroll += (target - S.scroll) * ease(0.22f);
  if (fabsf(target - S.scroll) < 0.002f) S.scroll = target;
  S.sel_anim += (1 - S.sel_anim) * ease(0.25f);
  if (S.lite) S.sel_anim = 1;

  for (int i = 0; i < S.nentries; i++) {
    float rel = i - S.scroll;
    int is_sel = i == sel && S.mode != MODE_KEYBOARD;
    /* l'element selectionne est plus grand : les suivants sont decales d'autant */
    float push = rel < 0 ? 0 : rel > 1 ? 1 : rel;
    float x = CAR_X + rel * (TILE + GAP) + push * (TILE_SEL - TILE);
    if (x > W + 20 || x < -TILE_SEL - 40) continue;
    int w = is_sel ? (int)(TILE + (TILE_SEL - TILE) * S.sel_anim) : TILE;
    int h = TH(w);
    int ix = (int)x, iy = CAR_BOT - h;
    int fade = rel < -0.5f ? (int)(255 * (1 + (rel + 0.5f) * 0.9f)) : 255;
    if (fade < 30) continue;
    Entry *e = &S.entries[i];
    int moving = 0;
    if (moving) iy += (int)(8 * sinf(S.frame * 0.25f));

    if (is_sel) {
      float pulse = 0.5f + 0.5f * sinf(S.frame * 0.08f);
      uint32_t gc = moving ? 0xffc53d : S.th->accent;
      if (S.lite) {
        SDL_SetTextureColorMod(S.tile_glow, (gc >> 16) & 255, (gc >> 8) & 255, gc & 255);
        SDL_SetTextureAlphaMod(S.tile_glow, (Uint8)ga((int)(110 + 40 * pulse)));
        int gs = TILE_SEL * 8 / 5;
        SDL_Rect gd = { ix + w / 2 - gs / 2, iy + h / 2 - gs / 2, gs, gs };
        SDL_RenderCopy(S.r, S.tile_glow, NULL, &gd);
      } else
        glow(ix + w / 2, iy + h / 2, (int)(h * (0.8f + 0.08f * pulse)), gc, ga(150));
      fill_round(ix + 10, iy + 18, w, h, tile_rad() * w / TILE_SEL, 0x000000, 120);
    }
    draw_app_tile(e->app, ix, iy, w, h);
    if (fade < 255) fill_round(ix, iy, w, h, tile_rad() * w / TILE_SEL, S.th->top, 255 - fade);
    if (is_sel && (moving || !PHOTO_BOX)) outline_round(ix, iy, w, h, tile_rad() * w / TILE_SEL, 4, moving ? 0xffc53d : 0xffffff, 255);
  }

  if (S.nentries) {
    char pos[32];
    snprintf(pos, sizeof pos, "%d / %d", sel + 1, S.nentries);
    draw_text(S.f22, pos, W - CAR_X, CAR_Y - 40, 0x9aa4b5, 2, 0);
  }
}

/* ------------------------------------------------------------------ */
/* Cover flow : jaquettes en perspective avec reflet                    */
/* ------------------------------------------------------------------ */
/* Texture dessinee en trapeze : bord gauche de hauteur hl, bord droit hr,
   centres sur cy. Decoupee en bandes verticales pour limiter la
   deformation. refl : 0 image seule, 1 image et reflet, 2 reflet seul. */
static void draw_persp(SDL_Texture *t, float x0, float x1, float cy, float hl, float hr, int bright, int alpha, int refl) {
  enum { N = 8 };
  SDL_Vertex v[(N + 1) * 2];
  int idx[N * 6];
  for (int i = 0; i < N; i++) {
    int *q = idx + i * 6;
    q[0] = 2 * i; q[1] = 2 * i + 1; q[2] = 2 * i + 2; q[3] = 2 * i + 1; q[4] = 2 * i + 3; q[5] = 2 * i + 2;
  }
  Uint8 c = (Uint8)bright;
  for (int pass = refl == 2 ? 1 : 0; pass < (refl ? 2 : 1); pass++) {
    for (int i = 0; i <= N; i++) {
      float k = (float)i / N, x = x0 + (x1 - x0) * k, h = hl + (hr - hl) * k;
      float top = cy - h / 2, bot = cy + h / 2;
      SDL_Vertex *a = &v[2 * i], *b = &v[2 * i + 1];
      a->position.x = b->position.x = x;
      a->color.r = a->color.g = a->color.b = b->color.r = b->color.g = b->color.b = c;
      a->tex_coord.x = b->tex_coord.x = k;
      if (!pass) {
        a->position.y = top; b->position.y = bot;
        a->color.a = b->color.a = (Uint8)alpha;
        a->tex_coord.y = 0; b->tex_coord.y = 1;
      } else {                                  /* reflet : image retournee */
        float rh = h * 0.35f;
        a->position.y = bot + 6; b->position.y = bot + 6 + rh;
        a->color.a = (Uint8)(alpha * 80 / 255); b->color.a = 0;
        a->tex_coord.y = 1; b->tex_coord.y = 0.65f;
      }
    }
    SDL_RenderGeometry(S.r, t, v, (N + 1) * 2, idx, N * 6);
  }
}


/* Jaquettes laterales (deja deformees, avec leur reflet) et reflet de la
   jaquette centrale : calcules une fois puis simplement recopies. Sans carte
   graphique (PS5), deformer des images a chaque image coute trop cher. */
#define SIDE_W (FLOW_SIDE * 54 / 100)
#define SPINE (BOXES ? FLOW_SIDE * 6 / 100 : 0)    /* epaisseur visible du boitier (tranche) */
#define SIDE_H (TH(FLOW_SIDE) + 6 + TH(FLOW_SIDE) * 35 / 100 + 1)
#define REFL_H (6 + TH(FLOW) * 35 / 100 + 1)
enum { WARP_LEFT, WARP_RIGHT, WARP_REFL };
static struct { SDL_Texture *src, *t; uint32_t ver; int kind; Uint32 used; } WCACHE[40];

/* couleurs de la tranche d'un boitier (0 : pas de tranche) */
static int case_spine(App *a, uint32_t *body, uint32_t *band) {
  int cs = S.base->case_style;
  if (!BOXES || !a || cs == CASE_NONE) return 0;
  if (a->kind == KIND_HOMEBREW) *body = cs == CASE_PHOTO && case_img(a) >= 0 ? 0x16202c : 0xc81e24;   /* boitier en image : sombre comme lui */
  else switch (cs) {
  case CASE_BLACK: *body = 0x15171c; break;
  case CASE_WHITE: *body = 0xe4e7eb; break;
  case CASE_CRYSTAL: *body = 0xbfcad8; break;
  case CASE_STEEL: *body = 0x8c959f; break;
  case CASE_THEME: *body = shade(S.base->accent, 0.85f); break;
  case CASE_PHOTO: { int k = case_img(a); *body = k >= 0 ? CASEIMG[k].edge : 0x1a56d6; break; }
  default: *body = 0x1a56d6; break;
  }
  if ((IS_NX(a->kind) || a->kind == KIND_WII || ECAM_KIND(a->kind)) && cs != CASE_STEEL && (cs != CASE_PHOTO || case_img(a) < 0)) *body = 0xdfe3e8;   /* plastique clair */
  if (a->kind == KIND_X360 && cs != CASE_STEEL && (cs != CASE_PHOTO || case_img(a) < 0)) *body = 0x8dbb3f;
  if (cs == CASE_STEEL) *band = *body;
  else *band = a->kind == KIND_PS5 ? 0xf4f4f6 : a->kind == KIND_PS4 ? 0x0a3a9c
             : a->kind == KIND_HOMEBREW ? (cs == CASE_PHOTO && case_img(a) >= 0 ? 0x2a7fb8 : 0xa3151a) : IS_NX(a->kind) ? 0xe01020 : a->kind == KIND_PS2 ? 0x0c0d11 : a->kind == KIND_WII ? 0x1f9fd0 : a->kind == KIND_X360 ? 0x6ea524
             : a->kind == KIND_WIIU ? 0x0e9bd2 : a->kind == KIND_N3DS ? 0xd2141c : a->kind == KIND_NDS ? 0x7d8790 : shade(S.base->accent, 0.8f);
  return 1;
}

/* une face plate en perspective : quatre coins, une couleur par bord (ombre) */
static void quad4(float x0, float y0t, float y0b, float x1, float y1t, float y1b, uint32_t c0, uint32_t c1, int a0, int a1) {
  SDL_Vertex v[4];
  float xs[4] = { x0, x1, x1, x0 }, ys[4] = { y0t, y1t, y1b, y0b };
  uint32_t cs[4] = { c0, c1, c1, c0 };
  int as[4] = { a0, a1, a1, a0 };
  for (int i = 0; i < 4; i++) {
    v[i].position.x = xs[i]; v[i].position.y = ys[i];
    v[i].color.r = (cs[i] >> 16) & 255; v[i].color.g = (cs[i] >> 8) & 255; v[i].color.b = cs[i] & 255; v[i].color.a = (Uint8)as[i];
    v[i].tex_coord.x = v[i].tex_coord.y = 0;
  }
  static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
  SDL_RenderGeometry(S.r, NULL, v, 4, idx, 6);
}

/* tranche du boitier collee au bord proche (xn), qui fuit vers xb ; avec son reflet */
static void draw_spine(float xn, float xb, float h, uint32_t body, uint32_t band, SDL_Texture *img) {
  float t0 = h * 0.03f, b0 = h * 0.97f;           /* le bord du fond parait plus court */
  if (img) {                                       /* tranche en image, en perspective, ombree vers le fond */
    SDL_Vertex v[4];
    float xs[4] = { xn, xb, xb, xn }, ys[4] = { 0, t0, b0, h };
    /* l'image garde son sens de lecture (texte jamais en miroir), quel que soit le cote */
    float un = xb > xn ? 0.0f : 1.0f, us[4] = { un, 1 - un, 1 - un, un };
    float vs[4] = { 0, 0, 1, 1 };
    Uint8 ls[4] = { 255, 170, 170, 255 };
    for (int i = 0; i < 4; i++) {
      v[i].position.x = xs[i]; v[i].position.y = ys[i];
      v[i].color.r = v[i].color.g = v[i].color.b = ls[i]; v[i].color.a = 255;
      v[i].tex_coord.x = us[i]; v[i].tex_coord.y = vs[i];
    }
    static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_SetTextureBlendMode(img, SDL_BLENDMODE_NONE);
    SDL_RenderGeometry(S.r, img, v, 4, idx, 6);
    SDL_SetTextureBlendMode(img, SDL_BLENDMODE_BLEND);
    float ry = h + 6, rh = h * 0.35f;              /* reflet au sol */
    quad4(xn, ry, ry + rh, xb, ry + t0, ry + rh * 0.95f, shade(body, 0.6f), shade(body, 0.35f), 70, 55);
    return;
  }
  quad4(xn, 0, h, xb, t0, b0, shade(body, 0.78f), shade(body, 0.45f), 255, 255);
  float bh = h * 0.09f;                            /* haut de la tranche : couleur du bandeau */
  quad4(xn, 0, bh, xb, t0, t0 + bh * 0.94f, shade(band, 0.85f), shade(band, 0.55f), 255, 255);
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
  quad4(xn, 0, h, xn + (xb > xn ? 2.0f : -2.0f), 0, h, 0xffffff, 0xffffff, 90, 0);   /* arete eclairee */
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_NONE);
  float ry = h + 6, rh = h * 0.35f;                /* reflet au sol */
  quad4(xn, ry, ry + rh, xb, ry + t0, ry + rh * 0.95f, shade(body, 0.6f), shade(body, 0.35f), 70, 55);
}

/* tranche dessinee en direct a l'ecran (carte graphique) : meme rendu que la tranche
   precalculee, a la hauteur et a l'epaisseur du moment (rotation continue) */
static void draw_spine_live(float xn, float xb, float top, float h, uint32_t body, uint32_t band, SDL_Texture *img, int bright, int alpha) {
  float t0 = h * 0.03f, b0 = h * 0.97f;
  if (img) {
    SDL_Vertex v[4];
    float xs[4] = { xn, xb, xb, xn }, ys[4] = { top, top + t0, top + b0, top + h };
    float un = xb > xn ? 0.0f : 1.0f, us[4] = { un, 1 - un, 1 - un, un };
    float vs[4] = { 0, 0, 1, 1 };
    int ls[4] = { 255, 170, 170, 255 };
    for (int i = 0; i < 4; i++) {
      v[i].position.x = xs[i]; v[i].position.y = ys[i];
      v[i].color.r = v[i].color.g = v[i].color.b = (Uint8)(ls[i] * bright / 255);
      v[i].color.a = (Uint8)alpha;
      v[i].tex_coord.x = us[i]; v[i].tex_coord.y = vs[i];
    }
    static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_SetTextureBlendMode(img, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(S.r, img, v, 4, idx, 6);
  } else {
    SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
    float k = bright / 255.0f;
    SDL_Vertex v[4];
    float xs[4] = { xn, xb, xb, xn }, ys[4] = { top, top + t0, top + b0, top + h };
    uint32_t cs[4] = { shade(body, 0.78f * k), shade(body, 0.45f * k), shade(body, 0.45f * k), shade(body, 0.78f * k) };
    for (int i = 0; i < 4; i++) {
      v[i].position.x = xs[i]; v[i].position.y = ys[i];
      v[i].color.r = (cs[i] >> 16) & 255; v[i].color.g = (cs[i] >> 8) & 255; v[i].color.b = cs[i] & 255; v[i].color.a = (Uint8)alpha;
      v[i].tex_coord.x = v[i].tex_coord.y = 0;
    }
    static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(S.r, NULL, v, 4, idx, 6);
    (void)band;
  }
}

/* eclat de lumiere qui balaie le plastique du boitier central, de temps en temps */
static void draw_sheen(int x, int y, int w, int h) {
  float p = fmodf(SDL_GetTicks() / 1000.0f, 7.0f) / 1.3f;   /* 1,3 s de passage toutes les 7 s */
  if (p >= 1) return;
  float slant = h * 0.35f, bw = w * 0.22f;
  float cxp = x - slant - bw + p * (w + slant + bw * 2);
  SDL_Rect clip = { x, y, w, h };
  SDL_RenderSetClipRect(S.r, &clip);
  SDL_Vertex v[6];
  float xs[3] = { cxp - bw, cxp, cxp + bw };
  int as[3] = { 0, 70, 0 };
  for (int i = 0; i < 3; i++) {
    SDL_Vertex *t = &v[i], *b = &v[i + 3];
    t->position.x = xs[i] + slant; t->position.y = (float)y;
    b->position.x = xs[i]; b->position.y = (float)(y + h);
    t->color.r = t->color.g = t->color.b = b->color.r = b->color.g = b->color.b = 255;
    t->color.a = b->color.a = (Uint8)as[i];
    t->tex_coord.x = t->tex_coord.y = b->tex_coord.x = b->tex_coord.y = 0;
  }
  static const int idx[12] = { 0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4 };
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_ADD);
  SDL_RenderGeometry(S.r, NULL, v, 6, idx, 12);
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
  SDL_RenderSetClipRect(S.r, NULL);
}

static void warp_forget(SDL_Texture *src) {
  for (int i = 0; i < 40; i++)
    if (WCACHE[i].t && (!src || WCACHE[i].src == src)) {
      if (src) SDL_DestroyTexture(WCACHE[i].t);
      WCACHE[i].t = NULL; WCACHE[i].src = NULL;
    }
}

static SDL_Texture *warp_tex(SDL_Texture *src, uint32_t ver, int kind, App *app) {
  uint32_t body = 0, band = 0;
  int spine = kind != WARP_REFL && case_spine(app, &body, &band);
  SDL_Texture *sptex = NULL;
  if (spine && S.base->case_style == CASE_PHOTO) { int k = case_img(app); if (k >= 0) sptex = CASEIMG[k].sp; }
  ver = ver * 31 + (uint32_t)S.th_ver + (sptex ? 7u : 0u);
  ver = (ver * 31 + body) * 31 + band;
  int slot = 0;
  for (int i = 0; i < 40; i++) {
    if (WCACHE[i].t && WCACHE[i].src == src && WCACHE[i].ver == ver && WCACHE[i].kind == kind) { WCACHE[i].used = S.frame; return WCACHE[i].t; }
    if (!WCACHE[i].t || (WCACHE[slot].t && WCACHE[i].used < WCACHE[slot].used)) slot = i;
  }
  int w = kind == WARP_REFL ? FLOW : SIDE_W + SPINE, h = kind == WARP_REFL ? REFL_H : SIDE_H;
  if (WCACHE[slot].t) SDL_DestroyTexture(WCACHE[slot].t);
  WCACHE[slot].t = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
  if (!WCACHE[slot].t) return NULL;
  SDL_SetTextureBlendMode(WCACHE[slot].t, SDL_BLENDMODE_BLEND);
  SDL_Texture *prev_rt = SDL_GetRenderTarget(S.r);
  SDL_SetRenderTarget(S.r, WCACHE[slot].t);
  SDL_SetRenderDrawColor(S.r, 0, 0, 0, 0);
  SDL_RenderClear(S.r);
  /* copie brute (sans melange) : la transparence est gardee telle quelle */
  SDL_SetTextureBlendMode(src, SDL_BLENDMODE_NONE);
  if (kind == WARP_REFL) draw_persp(src, 0, FLOW, -6.0f - TH(FLOW) / 2.0f, TH(FLOW), TH(FLOW), 255, 255, 2);
  else {
    float near = TH(FLOW_SIDE), far = near * 0.78f, fx = kind == WARP_LEFT ? 0 : SPINE;   /* face avant */
    draw_persp(src, fx, fx + SIDE_W, near / 2.0f, kind == WARP_LEFT ? far : near, kind == WARP_LEFT ? near : far, 255, 255, 1);
    if (spine) {                                 /* la tranche, cote centre de l'ecran */
      SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_NONE);
      if (kind == WARP_LEFT) draw_spine(SIDE_W, SIDE_W + SPINE, near, body, band, sptex);
      else draw_spine(SPINE, 0, near, body, band, sptex);
      SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
    }
  }
  SDL_SetTextureBlendMode(src, SDL_BLENDMODE_BLEND);
  SDL_SetRenderTarget(S.r, prev_rt);   /* cible d'avant (dessin imbrique) */
  WCACHE[slot].src = src; WCACHE[slot].ver = ver; WCACHE[slot].kind = kind; WCACHE[slot].used = S.frame;
  return WCACHE[slot].t;
}

typedef struct { int i; float rel; } FlowItem;
static int cmp_flow(const void *a, const void *b) {
  float x = fabsf(((const FlowItem *)a)->rel), y = fabsf(((const FlowItem *)b)->rel);
  return x < y ? 1 : x > y ? -1 : 0;
}

/* --- Petits effets : apparition en cascade, ombre, zoom doux, bordure animee --- */
static float casc(int i) {                       /* progression (0..1) du i-eme element apres un changement de jeu */
  float p = ((float)(SDL_GetTicks() - S.sel_since) - i * 70.0f) / 230.0f;
  if (p <= 0) return 0;
  if (p >= 1) return 1;
  return 1 - (1 - p) * (1 - p);
}

static void drop_shadow(int cx, int base, int w, int h, int alpha) {   /* ombre douce au pied du boitier */
  if (!S.glow || alpha <= 0) return;
  SDL_SetTextureColorMod(S.glow, 0, 0, 0);
  SDL_SetTextureBlendMode(S.glow, SDL_BLENDMODE_BLEND);
  SDL_SetTextureAlphaMod(S.glow, (Uint8)(alpha > 255 ? 255 : alpha));
  SDL_Rect d = { cx - w * 5 / 8, base - h / 12, w * 5 / 4, h / 6 };
  SDL_RenderCopy(S.r, S.glow, NULL, &d);
  SDL_SetTextureBlendMode(S.glow, SDL_BLENDMODE_ADD);
  SDL_SetTextureColorMod(S.glow, 255, 255, 255);
  SDL_SetTextureAlphaMod(S.glow, 255);
}

/* point lumineux qui fait le tour du boitier choisi, avec une petite trainee */
static void border_run(int x, int y, int w, int h, uint32_t c) {
  float per = 2.0f * (w + h), p = fmodf(SDL_GetTicks() * 0.45f, per);
  for (int k = 0; k < 14; k++) {
    float q = fmodf(p - k * 7 + per, per), px, py;
    if (q < w) { px = x + q; py = y; }
    else if (q < w + h) { px = x + w; py = y + (q - w); }
    else if (q < 2 * w + h) { px = x + w - (q - w - h); py = y + h; }
    else { px = x; py = y + h - (q - 2 * w - h); }
    int a = (int)(230 * (1 - k / 14.0f)), r = k < 3 ? 5 : 4;
    fill_round((int)px - r, (int)py - r, r * 2, r * 2, r, k < 2 ? 0xffffff : c, a);
  }
}

/* position des jaquettes : rejoint en douceur le jeu choisi (Cover Flow et eventail) */
static void flow_scroll(int sel) {
  /* mode de defilement (Parametres) : normal, doux, rapide, elastique (ressort amorti) */
  static float vel;
  int st = S.menu.scroll_style & 3;
  if (st == 3) {
    float k = S.dt * 60;
    vel += ((float)sel - S.scroll) * 0.09f * k;
    vel *= powf(0.80f, k);
    S.scroll += vel * k;
    if (fabsf(sel - S.scroll) < 0.002f && fabsf(vel) < 0.002f) { S.scroll = (float)sel; vel = 0; }
  } else {
    static const float SPD[3] = { 0.18f, 0.085f, 0.32f };
    S.scroll += ((float)sel - S.scroll) * ease(SPD[st]);
    vel = 0;
    if (fabsf(sel - S.scroll) < 0.002f) S.scroll = (float)sel;
  }
  float target_cx = W / 2.0f;
  if (S.flow_cx == 0) S.flow_cx = target_cx;
  S.flow_cx += (target_cx - S.flow_cx) * ease(0.15f);
}

static void draw_flow(void) {
  WHERE("dessin : cover flow");
  int sel = *cur_sel();
  int loop = flow_looping(), nent = S.nentries;
  flow_scroll(sel);

  /* sur PS5 (dessin sans carte graphique) on dessine moins de jaquettes */
  float maxrel = S.lite ? 3.6f : 6.5f, reflrel = S.lite ? 1.5f : 7.0f;
  FlowItem items[32]; int n = 0;
  float lim = nent / 2.0f;                       /* en boucle : fenetre de nent places, chaque jeu une seule fois */
  int ni = 0;
  for (int i = (int)floorf(S.scroll) - 7; i <= (int)floorf(S.scroll) + 8 && ni < 32; i++) {
    if (!loop && (i < 0 || i >= nent)) continue;
    float rel = i - S.scroll;
    if (fabsf(rel) > maxrel || (loop && (rel <= -lim || rel > lim))) continue;
    items[ni].i = loop ? ((i % nent) + nent) % nent : i; items[ni].rel = rel; ni++;
  }
  n = ni;
  qsort(items, n, sizeof items[0], cmp_flow);   /* du plus loin au plus proche */

  for (int k = 0; k < n; k++) {
    int i = items[k].i;
    float rel = items[k].rel, a = fabsf(rel), s = rel < 0 ? -1.0f : 1.0f, t = a < 1 ? a : 1;
    float off = a <= 1 ? rel * 330 : s * (330 + (a - 1) * 165);
    float size = FLOW + (FLOW_SIDE - FLOW) * t, hsz = TH(FLOW) + (TH(FLOW_SIDE) - TH(FLOW)) * t;
    float wf = 1 - 0.45f * t, ratio = 1 - 0.2f * t;
    float cx = S.flow_cx + off, w = size * wf;
    if (cx + w / 2 < -20 || cx - w / 2 > W + 20) continue;
    float near = hsz, far = hsz * ratio;
    float hl = rel < 0 ? far : near, hr = rel < 0 ? near : far;
    int bright = (int)(255 - 95 * t - (a > 1 ? (a - 1) * 18 : 0));
    if (bright < 90) bright = 90;
    int alpha = a > maxrel - 1 ? (int)(255 * (maxrel - a)) : 255;
    if (alpha <= 4) continue;
    Entry *e = &S.entries[i];
    int center = i == sel && a < 0.5f;
    int moving = 0;

    if (center) {
      float pulse = 0.5f + 0.5f * sinf(S.frame * 0.08f);
      uint32_t gc = moving ? 0xffc53d : S.th->accent;
      if (S.lite) {
        SDL_SetTextureColorMod(S.tile_glow, (gc >> 16) & 255, (gc >> 8) & 255, gc & 255);
        SDL_SetTextureAlphaMod(S.tile_glow, (Uint8)ga((int)(110 + 40 * pulse)));
        int gs = TILE_SEL * 8 / 5;
        SDL_Rect gd = { (int)cx - gs / 2, FLOW_CY - gs / 2, gs, gs };
        SDL_RenderCopy(S.r, S.tile_glow, NULL, &gd);
      } else glow((int)cx, FLOW_CY, (int)(size * (0.85f + 0.08f * pulse)), gc, ga(150));
    }
    SDL_Texture *tex = tile_tex(e->app, FLOW, TH(FLOW));
    uint32_t ver = 0;
    float cy = FLOW_CY + (moving ? 8 * sinf(S.frame * 0.25f) : 0);
    drop_shadow((int)cx, (int)(cy + (hl > hr ? hl : hr) / 2), (int)w, (int)hsz, (int)((center ? 120 : 80) * alpha / 255));
    /* zoom doux : le boitier choisi grossit un instant quand il se pose, puis revient */
    static int pop_key = -1;
    static Uint32 pop_t;
    float zoom = 1;
    if (center && a < 0.001f) {
      int pk = S.sec * 100000 + i;
      if (pk != pop_key) { pop_key = pk; pop_t = SDL_GetTicks(); }
      float zt = (SDL_GetTicks() - pop_t) / 320.0f;
      if (zt < 1) zoom = 1 + 0.045f * sinf(zt * 3.14159f);
    }
    SDL_Texture *cached = NULL;
    if (tex && a >= 0.999f && S.lite) {           /* sur le cote, sans carte graphique : texture deja deformee */
      cached = warp_tex(tex, ver, rel < 0 ? WARP_LEFT : WARP_RIGHT, e->app);
      if (cached) {
        SDL_SetTextureColorMod(cached, bright, bright, bright);
        SDL_SetTextureAlphaMod(cached, alpha);
        int tw; SDL_QueryTexture(cached, NULL, NULL, &tw, NULL);
        SDL_Rect d = { (int)(cx - SIDE_W / 2.0f) - (rel < 0 ? 0 : tw - SIDE_W), (int)(cy - TH(FLOW_SIDE) / 2.0f), tw, SIDE_H };
        SDL_RenderCopy(S.r, cached, NULL, &d);
      }
    } else if (tex && a < 0.001f && !S.lite) {    /* au centre (carte graphique) : leger balancement en 3D */
      float zw = FLOW * zoom, zh = TH(FLOW) * zoom, sw = 0.018f * sinf(SDL_GetTicks() * 0.0011f);
      draw_persp(tex, cx - zw / 2, cx + zw / 2, cy, zh * (1 + sw), zh * (1 - sw), 255, 255, 1);
      draw_sheen((int)(cx - zw / 2), (int)(cy - zh / 2), (int)zw, (int)zh);
      cached = tex;                               /* deja dessine */
    } else if (tex && a < 0.001f) {               /* au centre, immobile : image droite + reflet en cache */
      int zw = (int)(FLOW * zoom), zh = (int)(TH(FLOW) * zoom);
      SDL_Rect d = { (int)(cx - zw / 2.0f), (int)(cy - zh / 2.0f), zw, zh };
      SDL_RenderCopy(S.r, tex, NULL, &d);
      cached = warp_tex(tex, ver, WARP_REFL, NULL);
      if (cached) { SDL_Rect r = { d.x, d.y + zh, zw, (int)(REFL_H * zoom) }; SDL_RenderCopy(S.r, cached, NULL, &r); }
    }
    if (cached) {}
    else if (tex && S.lite) {
      /* PS5 : pendant le mouvement (une fraction de seconde), jaquette simplement
         etiree plutot que redessinee en perspective a chaque image */
      SDL_SetTextureColorMod(tex, bright, bright, bright);
      SDL_SetTextureAlphaMod(tex, alpha);
      SDL_Rect d = { (int)(cx - w / 2), (int)(cy - (hl > hr ? hl : hr) / 2), (int)w, (int)(hl > hr ? hl : hr) };
      SDL_RenderCopy(S.r, tex, NULL, &d);
      SDL_SetTextureColorMod(tex, 255, 255, 255);
      SDL_SetTextureAlphaMod(tex, 255);
    }
    else if (tex) {
      draw_persp(tex, cx - w / 2, cx + w / 2, cy, hl, hr, bright, alpha, a < reflrel);
      uint32_t body = 0, band = 0;
      if (t > 0.02f && case_spine(e->app, &body, &band)) {   /* tranche qui apparait en tournant */
        SDL_Texture *sp = NULL;
        if (S.base->case_style == CASE_PHOTO) { int ck = case_img(e->app); if (ck >= 0) sp = CASEIMG[ck].sp; }
        float th = SPINE * t, xn = rel < 0 ? cx + w / 2 : cx - w / 2;
        draw_spine_live(xn, rel < 0 ? xn + th : xn - th, cy - near / 2, near, body, band, sp, bright, alpha);
      }
    }

    if (center && a < 0.05f) {
      int sz = (int)(size * zoom), szh = (int)(hsz * zoom), x = (int)(cx - sz / 2.0f), y = (int)(cy - szh / 2.0f), rad = tile_rad() * sz / TILE_SEL;
      if (show_badges() && e->app->kind != KIND_PS5 && !BOXES) {
        const char *b = KIND_LABEL[e->app->kind];
        int bw = text_w(S.f22, b);
        fill_round(x + 12, y + 12, bw + 18, 32, 9, 0x000000, 175);
        draw_text(S.f22, b, x + 21, y + 15, 0xffffff, 0, 0);
      }
      if (menu_is_fav(&S.menu, e->app->id)) fav_badge(x, y, sz);
      if (moving || !PHOTO_BOX) outline_round(x, y, sz, szh, rad, 4, moving ? 0xffc53d : 0xffffff, 255);
      if (!moving && !PHOTO_BOX) border_run(x, y, sz, szh, S.th->accent);
    }
  }
}

/* Eventail : les boitiers en arc, comme le theme Loader GX, dans l'interface Launcher5 */
static void draw_fan(void) {
  WHERE("dessin : eventail");
  int sel = *cur_sel(), loop = flow_looping(), nent = S.nentries, n = 0;
  flow_scroll(sel);
  float maxrel = S.lite ? 4.6f : 5.6f, R = 1500, lim = nent / 2.0f;
  FlowItem items[32];
  for (int i = (int)floorf(S.scroll) - 6; i <= (int)floorf(S.scroll) + 7 && n < 32; i++) {
    if (!loop && (i < 0 || i >= nent)) continue;
    float rel = i - S.scroll;
    if (fabsf(rel) > maxrel || (loop && (rel <= -lim || rel > lim))) continue;
    items[n].i = loop ? ((i % nent) + nent) % nent : i; items[n].rel = rel; n++;
  }
  qsort(items, n, sizeof items[0], cmp_flow);
  for (int k = 0; k < n; k++) {
    int i = items[k].i;
    Entry *e = &S.entries[i];
    float rel = items[k].rel, a = fabsf(rel), th = rel * 0.128f, t = a < 1 ? a : 1;
    float sc = 1.0f - 0.2f * t - (a > 1 ? 0.02f * (a - 1) : 0);
    int w = (int)(FLOW * sc), h = TH(w), center = i == sel && a < 0.5f, moving = 0;
    float x = S.flow_cx + R * sinf(th), y = FLOW_CY + R * (1 - cosf(th)) + (moving ? 8 * sinf(S.frame * 0.25f) : 0);
    if (x + w < 0 || x - w > W) continue;
    int alpha = a > maxrel - 1 ? (int)(255 * (maxrel - a)) : 255, b = (int)(255 - 60 * t - (a > 1 ? (a - 1) * 16 : 0));
    if (alpha <= 4) continue;
    if (moving) {                                /* en deplacement seulement : sinon ni halo ni contour */
      float pulse = 0.5f + 0.5f * sinf(S.frame * 0.08f);
      uint32_t gc = 0xffc53d;
      if (S.lite) {
        SDL_SetTextureColorMod(S.tile_glow, (gc >> 16) & 255, (gc >> 8) & 255, gc & 255);
        SDL_SetTextureAlphaMod(S.tile_glow, (Uint8)ga((int)(110 + 40 * pulse)));
        int gs = TILE_SEL * 8 / 5;
        SDL_Rect gd = { (int)x - gs / 2, FLOW_CY - gs / 2, gs, gs };
        SDL_RenderCopy(S.r, S.tile_glow, NULL, &gd);
      } else glow((int)x, FLOW_CY, (int)(w * (0.85f + 0.08f * pulse)), gc, ga(150));
    }
    SDL_Texture *tex = tile_tex(e->app, FLOW, TH(FLOW));
    SDL_Rect d = { (int)(x - w / 2.0f), (int)(y - h / 2.0f), w, h };
    if (center) drop_shadow((int)x, (int)(y + h / 2.0f), w, h, 120);
    if (tex) {
      SDL_SetTextureColorMod(tex, (Uint8)b, (Uint8)b, (Uint8)b);
      SDL_SetTextureAlphaMod(tex, (Uint8)alpha);
      if (a < 0.001f) SDL_RenderCopy(S.r, tex, NULL, &d);
      else SDL_RenderCopyEx(S.r, tex, NULL, &d, th * 57.2958f, NULL, SDL_FLIP_NONE);
      SDL_SetTextureColorMod(tex, 255, 255, 255);
      SDL_SetTextureAlphaMod(tex, 255);
    }
    if (center && a < 0.05f) {
      int rad = tile_rad() * w / TILE_SEL;
      if (menu_is_fav(&S.menu, e->app->id)) fav_badge(d.x, d.y, w);
      if (moving) outline_round(d.x - 4, d.y - 4, w + 8, h + 8, rad + 4, 4, 0xffc53d, 255);
    }
  }
}

/* Titre et infos sous le cover flow */
static void draw_flow_info(Entry *e) {
  S.hero_anim += (1 - S.hero_anim) * ease(0.14f);
  int a = (int)(255 * S.hero_anim), cx = (int)S.flow_cx, y = 790 + (int)(16 * (1 - S.hero_anim));
  int maxw = view_now() == VIEW_FAN ? 1000 : 1500;
  if (!e) {
    draw_text_a(S.f48, "Rien à afficher ici", cx, FLOW_CY - 40, 0xffffff, 1, maxw, a);
    draw_text_a(S.f26, search_q[0] ? "Aucun résultat  ·  ○ pour effacer la recherche" : EMPTY_HINT,
                cx, FLOW_CY + 40, 0x9aa4b5, 1, maxw, a);
    return;
  }
  const char *kind = KIND_LABEL[e->app->kind];
  uint32_t kc = S.th->accent;
  int kw = text_w(S.f22, kind);
  char fb[48];
  const char *ft = fresh_tag(e, fb, sizeof fb);
  int fw = ft ? fresh_pill_w(ft) + 12 : 0, kx = cx - (kw + 30 + fw) / 2;
  float c0 = casc(0), c1 = casc(1), c2 = casc(2);   /* apparition en cascade */
  int a0 = (int)(255 * c0), a1 = (int)(255 * c1), a2 = (int)(255 * c2);
  y = 790;
  int y0 = y + (int)(14 * (1 - c0)), y1 = y + 46 + (int)(14 * (1 - c1)), y2 = y + 124 + (int)(14 * (1 - c2));
  (void)a;
  fill_round(kx, y0, kw + 30, 36, 18, kc, (int)(0.9f * a0));
  draw_text_a(S.f22, kind, kx + 15, y0 + 5, 0x0a0a12, 0, 0, a0);
  fresh_pill(ft, kx + kw + 42, y0, 36, a0);
  const char *title = menu_display_name(&S.menu, e->app);
  draw_text_a(S.f48, title, cx, y1, 0xffffff, 1, maxw, a1);
  char meta[200];
  meta_line(e, meta, sizeof meta);
  draw_text_a(S.f26, meta, cx, y2, 0xc9d1dc, 1, maxw, a2);
}

/* ------------------------------------------------------------------ */
/* Grille de jaquettes                                                 */
/* ------------------------------------------------------------------ */
static void draw_grid(void) {
  int sel = *cur_sel(), row = sel / GRID_COLS;
  if (row < S.grid_top) S.grid_top = row;
  if (row > S.grid_top + 2) S.grid_top = row - 2;
  if (S.grid_top < 0) S.grid_top = 0;
  S.grid_scroll += (S.grid_top - S.grid_scroll) * ease(0.2f);
  if (fabsf(S.grid_top - S.grid_scroll) < 0.002f) S.grid_scroll = (float)S.grid_top;
  S.sel_anim += (1 - S.sel_anim) * ease(0.25f);
  if (S.lite) S.sel_anim = 1;

  int x0 = (W - (GRID_COLS * GRID_CELL + (GRID_COLS - 1) * GRID_GAP)) / 2;
  int right = W;
  SDL_Rect clip = { 0, GRID_Y - 40, right, 1010 - (GRID_Y - 40) };
  SDL_RenderSetClipRect(S.r, &clip);
  for (int pass = 0; pass < 2; pass++)             /* l'element choisi est dessine en dernier */
    for (int i = 0; i < S.nentries; i++) {
      if ((i == sel) != pass) continue;
      int r = i / GRID_COLS, c = i % GRID_COLS;
      float y = GRID_Y + (r - S.grid_scroll) * GRID_ROWH;
      if (y > 1010 || y + GRID_ROWH < GRID_Y - 40) continue;
      int x = x0 + c * (GRID_CELL + GRID_GAP);
      Entry *e = &S.entries[i];
      int is_sel = i == sel && S.mode != MODE_KEYBOARD, sz = GRID_CELL;
      if (is_sel) sz = (int)(GRID_CELL * (1 + 0.12f * S.sel_anim));
      int szh = TH(sz), ix = x + (GRID_CELL - sz) / 2, iy = (int)y + (TH(GRID_CELL) - szh) / 2;
      int moving = 0;
      if (is_sel) {
        uint32_t gc = moving ? 0xffc53d : S.th->accent;
        float pulse = 0.5f + 0.5f * sinf(S.frame * 0.08f);
        if (S.lite) {
          SDL_SetTextureColorMod(S.tile_glow, (gc >> 16) & 255, (gc >> 8) & 255, gc & 255);
          SDL_SetTextureAlphaMod(S.tile_glow, (Uint8)ga((int)(110 + 40 * pulse)));
          int gs = sz * 8 / 5;
          SDL_Rect gd = { ix + sz / 2 - gs / 2, iy + szh / 2 - gs / 2, gs, gs };
          SDL_RenderCopy(S.r, S.tile_glow, NULL, &gd);
        } else glow(ix + sz / 2, iy + szh / 2, (int)(szh * (0.8f + 0.08f * pulse)), gc, ga(150));
        fill_round(ix + 8, iy + 14, sz, szh, tile_rad() * sz / TILE_SEL, 0x000000, 120);
      }
      draw_app_tile(e->app, ix, iy, sz, szh);
      if (is_sel && (moving || !PHOTO_BOX)) outline_round(ix, iy, sz, szh, tile_rad() * sz / TILE_SEL, 4, moving ? 0xffc53d : 0xffffff, 255);
      const char *name = menu_display_name(&S.menu, e->app);
      draw_text(is_sel ? S.f26 : S.f22, name, x + GRID_CELL / 2, (int)y + TH(GRID_CELL) + (is_sel ? 22 : 14),
                is_sel ? 0xffffff : 0x9aa4b5, 1, GRID_CELL + GRID_GAP - 6);
    }
  SDL_RenderSetClipRect(S.r, NULL);
  if (!S.nentries) {
    draw_text(S.f48, "Rien à afficher ici", W / 2, 420, 0xffffff, 1, 0);
    return;
  }
  /* barre de defilement */
  int rows = (S.nentries + GRID_COLS - 1) / GRID_COLS;
  if (rows > 3) {
    int th = 3 * GRID_ROWH * 3 / rows, ty = GRID_Y + (int)((3 * GRID_ROWH - th) * S.grid_scroll / (rows - 3));
    fill_round(W - 60, GRID_Y, 6, 3 * GRID_ROWH, 3, 0xffffff, 30);
    fill_round(W - 60, ty, 6, th, 3, S.th->accent, 220);
  }
}

/* ------------------------------------------------------------------ */
/* Sections de console : chaque console a son propre menu, a sa facon  */
/* (disposition, couleurs, mouvements), dessine par Launcher5 avec les  */
/* jaquettes du joueur. Pave tactile : la vue habituelle de Launcher5.  */
/* ------------------------------------------------------------------ */
enum { CS_NONE, CS_PS5, CS_PS4, CS_PS2, CS_WII, CS_X360, CS_NX, CS_NX2, CS_WIIU, CS_N3DS, CS_NDS };
static int sec_console(int s) {
  switch (s) {
  case SEC_PS5: return CS_PS5;
  case SEC_PS4: return CS_PS4;
  case SEC_PS2: return CS_PS2;
  case SEC_WII: return CS_WII;
  case SEC_X360: return CS_X360;
  case SEC_NX: return CS_NX;
  case SEC_NX2: return CS_NX2;
  case SEC_WIIU: return CS_WIIU;
  case SEC_N3DS: return CS_N3DS;
  case SEC_NDS: return CS_NDS;
  }
  return CS_NONE;
}
/* Launcher5 tel quel ; les menus des consoles apparaissent quand le panneau est ouvert */
static const char *DISP_NAMES[DS_COUNT] = { "Menu de la console", "Cover Flow", "Grille", "Carrousel", "Éventail" };

static int cs_sec(void) { return sec_console(S.sec); }   /* console de la section */
static int view_now(void) {                      /* vue des jeux : celle choisie pour la console, sinon la generale */
  int c = cs_sec();
  return c && S.menu.cs_view[c] > 0 ? S.menu.cs_view[c] - 1 : S.menu.view;
}
static int console_style(void) {                /* section de console : affichee a la facon de sa console */
  if (S.menu.cs_view[sec_console(S.sec)] || S.mode != MODE_BROWSE || search_q[0]) return CS_NONE;
  return sec_console(S.sec);
}
static int cs_cols(void) { int c = console_style(); return c == CS_PS2 ? 6 : c == CS_WIIU ? 5 : c == CS_N3DS ? 6 : 0; }   /* menus en grille */
static uint32_t cs_base(int cs) { return cs == CS_WII ? 0x101418 : cs == CS_NX ? 0x16181b : cs == CS_NX2 ? 0x1b1c1f : cs == CS_X360 ? 0x0a120a : cs == CS_PS4 ? 0x06122a
                                       : cs == CS_WIIU ? 0x0d1a22 : cs == CS_N3DS ? 0x1c0f10 : cs == CS_NDS ? 0x15171a : 0x05060a; }

static float cs_pos;                             /* defilement doux de la rangee */
static void cs_scroll(int sel) {
  static int last = -1;
  if (last != S.sec) { last = S.sec; cs_pos = (float)sel; }
  cs_pos += (sel - cs_pos) * ease(0.22f);
  if (fabsf(sel - cs_pos) < 0.002f) cs_pos = (float)sel;
}
static const char *cs_name(const Entry *e) { return menu_display_name(&S.menu, e->app); }
static SDL_Texture *cs_cover(const Entry *e) {   /* icone du jeu, sinon sa jaquette */
  SDL_Texture *t = cover(e->app);
  return t ? t : box_art(e->app);
}

static void cs_img_m(SDL_Texture *t, int x, int y, int w, int h, int alpha, int fit) {   /* fit : image entiere dans le cadre */
  if (!t) { fill_round(x, y, w, h, 6, 0x30343c, alpha); return; }
  int iw, ih;
  SDL_QueryTexture(t, NULL, NULL, &iw, &ih);
  SDL_Rect src = { 0, 0, iw, ih }, d = { x, y, w, h };
  if (fit) {
    if ((long)iw * h > (long)ih * w) { d.h = (int)((long)ih * w / iw); d.y = y + (h - d.h) / 2; }
    else { d.w = (int)((long)iw * h / ih); d.x = x + (w - d.w) / 2; }
  } else if ((long)iw * h > (long)ih * w) { src.w = (int)((long)ih * w / h); src.x = (iw - src.w) / 2; }
  else { src.h = (int)((long)iw * h / w); src.y = ih > iw * 5 / 4 ? 0 : (ih - src.h) / 2; }   /* jaquette en hauteur : le haut */
  SDL_SetTextureAlphaMod(t, alpha);
  SDL_RenderCopy(S.r, t, &src, &d);
  SDL_SetTextureAlphaMod(t, 255);
}
static void cs_img(SDL_Texture *t, int x, int y, int w, int h, int alpha) { cs_img_m(t, x, y, w, h, alpha, 0); }

/* illustrations des jeux : lues et reduites par un fil, gardees en petit nombre, les voisines a l'avance */
#define ART_N 7
static struct { SDL_mutex *mx; int busy, done; char path[PATH_LEN]; SDL_Surface *out; } ART;
static struct { char path[PATH_LEN]; SDL_Texture *t; Uint32 used; } ARTC[ART_N];
static char art_loading[PATH_LEN];
static int art_worker(void *u) {
  (void)u;
  char path[PATH_LEN];
  SDL_LockMutex(ART.mx); snprintf(path, sizeof path, "%s", ART.path); SDL_UnlockMutex(ART.mx);
  SDL_Surface *im = IMG_Load(path);
  if (im && im->w > W) {                         /* 4K : reduite a la taille de l'ecran, plus vite envoyee */
    SDL_Surface *cv = SDL_ConvertSurfaceFormat(im, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_Surface *sm = cv ? SDL_CreateRGBSurfaceWithFormat(0, W, (int)((long)im->h * W / im->w), 32, SDL_PIXELFORMAT_ARGB8888) : NULL;
    if (sm && !SDL_BlitScaled(cv, NULL, sm, NULL)) { SDL_FreeSurface(im); im = sm; sm = NULL; }
    if (sm) SDL_FreeSurface(sm);
    if (cv) SDL_FreeSurface(cv);
  }
  SDL_LockMutex(ART.mx); ART.out = im; ART.done = 1; SDL_UnlockMutex(ART.mx);
  return 0;
}
static void blur_from(App *a, SDL_Texture *src) {   /* fond flou tire de l'illustration deja chargee */
  if (a->bgtex || !src) return;
  SDL_Texture *small = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 48, 27);
  if (!small) return;
  SDL_Texture *prev_rt = SDL_GetRenderTarget(S.r);
  SDL_SetRenderTarget(S.r, small);
  SDL_SetTextureAlphaMod(src, 255);
  SDL_RenderCopy(S.r, src, NULL, NULL);
  SDL_SetRenderTarget(S.r, prev_rt);
  a->bgtex = small;
}
static SDL_Texture *art_get(const char *path) {
  for (int i = 0; i < ART_N; i++) if (ARTC[i].t && !strcmp(ARTC[i].path, path)) { ARTC[i].used = SDL_GetTicks(); return ARTC[i].t; }
  return NULL;
}
static int art_wanted(const App *a) { return a && a->bg[0] && !art_get(a->bg) && strcmp(art_loading, a->bg); }
static SDL_Texture *cs_art(App *a, float *fade, SDL_Texture **under) {   /* illustration nette du jeu choisi */
  static App *shown_a;
  static SDL_Texture *shown_t, *prev_t;
  static Uint32 shown;
  *under = NULL;
  if (!ART.mx) ART.mx = SDL_CreateMutex();
  if (!ART.mx) { *fade = 0; return NULL; }
  SDL_Surface *got = NULL;
  int busy;
  SDL_LockMutex(ART.mx);
  if (ART.done) { got = ART.out; ART.out = NULL; ART.done = 0; ART.busy = 0; }
  busy = ART.busy;
  SDL_UnlockMutex(ART.mx);
  if (got) {                                     /* lecture finie : rangee a la place la plus ancienne */
    int k = -1;
    for (int i = 0; i < ART_N; i++) {
      if (ARTC[i].t && (ARTC[i].t == shown_t || ARTC[i].t == prev_t)) continue;
      if (k < 0 || !ARTC[i].t || (ARTC[k].t && ARTC[i].used < ARTC[k].used)) k = i;
    }
    SDL_Texture *t = k >= 0 ? SDL_CreateTextureFromSurface(S.r, got) : NULL;
    if (t) {
      if (ARTC[k].t) SDL_DestroyTexture(ARTC[k].t);
      ARTC[k].t = t; ARTC[k].used = SDL_GetTicks();
      snprintf(ARTC[k].path, sizeof ARTC[k].path, "%s", art_loading);
      if (a && !strcmp(a->bg, art_loading)) blur_from(a, t);
    }
    SDL_FreeSurface(got);
    art_loading[0] = 0;
  }
  if (!busy && !got) {                           /* fil libre : le jeu choisi, puis ses voisins */
    App *next = art_wanted(a) ? a : NULL;
    if (!next) {
      int sel = *cur_sel();
      static const int NB[] = { 1, -1, 2, -2, 3 };
      for (int k = 0; k < 5 && !next; k++) {
        int i = sel + NB[k];
        if (i >= 0 && i < S.nentries && art_wanted(S.entries[i].app)) next = S.entries[i].app;
      }
    }
    if (next) {
      SDL_LockMutex(ART.mx);
      snprintf(ART.path, sizeof ART.path, "%s", next->bg);
      ART.busy = 1;
      SDL_UnlockMutex(ART.mx);
      snprintf(art_loading, sizeof art_loading, "%s", next->bg);
      SDL_Thread *th = SDL_CreateThread(art_worker, "art", NULL);
      if (th) SDL_DetachThread(th);
      else { SDL_LockMutex(ART.mx); ART.busy = 0; SDL_UnlockMutex(ART.mx); art_loading[0] = 0; }
    }
  }
  SDL_Texture *t = a && a->bg[0] ? art_get(a->bg) : NULL;
  if (t && t != shown_t) {                       /* nouvelle illustration : en fondu par-dessus l'ancienne */
    prev_t = shown_t; shown_t = t; shown_a = a; shown = SDL_GetTicks();
    if (!a->bgtex) blur_from(a, t);
  }
  (void)shown_a;
  if (!t) { *under = a && a->bg[0] && shown_t ? shown_t : NULL; *fade = 0; return NULL; }   /* pas encore lue : l'ancienne reste ; jeu sans illustration : rien */
  float k = (SDL_GetTicks() - shown) / 250.0f;
  *fade = k > 1 ? 1 : k;
  if (*fade < 1) *under = prev_t;
  return t;
}

static void cs_full(uint32_t c) { set_color(c, 255); SDL_Rect f = { 0, 0, W, H }; SDL_RenderFillRect(S.r, &f); }

/* mes-fonds/<nom>.jpg (ou png) : image de l'utilisateur, a la place de la photo fournie */
static int my_image(const char *name, char *out, size_t n) {
  static const char *const EXT[] = { "jpg", "png", "jpeg" };
  for (int i = 0; i < 3; i++) {
    snprintf(out, n, "%s/mes-fonds/%s.%s", plat_data_dir(), name, EXT[i]);
    if (!access(out, R_OK)) return 1;
  }
  return 0;
}

#define CS_PAYLOADS 11                           /* fonds des sections Payloads et Mods (meme reserve d'images) */
#define CS_MODS 12
#define CS_APPS 13                               /* fond de la section Homebrews */
#define CS_PARAM 14                              /* fond des Parametres */
static SDL_Texture *cs_tex[15];
static char cs_tried[15];
static void base_theme(void);
static void cs_photo_forget(void) {             /* images ajoutees ou retirees par FTP */
  for (int i = 0; i < 15; i++) { if (cs_tex[i]) SDL_DestroyTexture(cs_tex[i]); cs_tex[i] = NULL; cs_tried[i] = 0; }
  base_theme();
}

static int cs_photo(int cs, int veil) {        /* photo de la console en fond (menus des consoles) */
  static const char *const N[15] = { NULL, "ps5", "ps4", "ps2", "wii", "xbox360", "switch", "switch2", "wiiu", "3ds", "ds", "payloads", "mods", "homebrews", "parametres" };
  if (cs < 1 || cs > 14) return 0;
  if (cs < CS_PAYLOADS) veil = (100 - S.th->art) * 255 / 100;
  if (!cs_tried[cs]) {
    cs_tried[cs] = 1;
    char path[512];
    if (!my_image(N[cs], path, sizeof path)) snprintf(path, sizeof path, "%s/fonds-menus/%s.jpg", plat_data_dir(), N[cs]);
    SDL_Surface *sf = IMG_Load(path);
    if (sf) { cs_tex[cs] = SDL_CreateTextureFromSurface(S.r, sf); SDL_FreeSurface(sf); }
  }
  if (!cs_tex[cs]) return 0;
  SDL_Rect full = { 0, 0, W, H };
  SDL_SetTextureAlphaMod(cs_tex[cs], 255);
  SDL_RenderCopy(S.r, cs_tex[cs], NULL, &full);
  if (veil) { set_color(0x000000, veil); SDL_RenderFillRect(S.r, &full); }
  return 1;
}

static void cs_art_bg(Entry *e, uint32_t base, int dark) {   /* illustration du jeu en plein ecran */
  cs_full(base);
  App *a = e ? e->app : NULL;
  SDL_Rect full = { 0, 0, W, H };
  float f;
  SDL_Texture *under, *t = cs_art(a, &f, &under);
  if (under) cs_img(under, 0, 0, W, H, 255);     /* l'illustration d'avant, nette, en attendant */
  else {
    SDL_Texture *bl = !a ? NULL : a->bgtex ? a->bgtex : !a->bg[0] ? blurred(a) : NULL;   /* jamais de lecture de fichier ici */
    if (bl) { SDL_SetTextureAlphaMod(bl, 255); SDL_RenderCopy(S.r, bl, NULL, &full); }
  }
  if (t) cs_img(t, 0, 0, W, H, (int)(255 * f));
  if (S.shade_left) { SDL_SetTextureAlphaMod(S.shade_left, dark); SDL_Rect l = { 0, 0, W * 3 / 4, H }; SDL_RenderCopy(S.r, S.shade_left, NULL, &l); }
  if (S.shade_bottom) { SDL_SetTextureAlphaMod(S.shade_bottom, dark); SDL_Rect b = { 0, H / 2, W, H / 2 }; SDL_RenderCopy(S.r, S.shade_bottom, NULL, &b); }
}

static void cs_clock(TTF_Font *f, int x, int y, uint32_t c, int align) {
  char clk[16];
  time_t now = time(NULL);
  strftime(clk, sizeof clk, S.th->clock == CLOCK_12 ? "%I:%M" : "%H:%M", localtime(&now));
  draw_text(f, clk, x, y, c, align, 0);
}

static void cs_hints(int x, int y, uint32_t c, int align) {
  draw_text_a(S.f22, "✕  Jouer      △  Options", x, y, c, align, 0, 200);
}

static void cs_empty(int x, int y, uint32_t c, int align) {
  draw_text(S.f36, EMPTY_HINT, x, y, c, align, W - 200);
  /* Prospero Store installe : ligne pour l'ouvrir d'une touche (✕) */
  if (sec_is_console(S.sec) && prospero_store())
    draw_text(S.f30, "✕  Ouvrir Prospero Store", x, y + 52, c, align, W - 200);
}

static void cs_battery(int x, int y, uint32_t c) {   /* petite pile, a droite de l'heure */
  outline_round(x, y, 46, 24, 5, 2, c, 255);
  fill_round(x + 46, y + 7, 4, 10, 2, c, 255);
  fill_round(x + 5, y + 5, 30, 14, 3, c, 255);
}

/* PS5 : rangee d'icones en haut, la choisie plus grande avec son nom, titre et bouton Jouer en bas */
static void draw_cs_ps5(Entry *e, int sel) {
  if (cs_photo(CS_PS5, 40)) {
    if (S.shade_bottom) { SDL_SetTextureAlphaMod(S.shade_bottom, 200); SDL_Rect b = { 0, H / 2, W, H / 2 }; SDL_RenderCopy(S.r, S.shade_bottom, NULL, &b); }
  } else cs_art_bg(e, 0x05060a, 230);
  draw_text(S.f30, "Jeux", 96, 44, 0xffffff, 0, 0);
  cs_clock(S.f30, W - 96, 44, 0xffffff, 2);
  if (!S.nentries) { cs_empty(96, 300, 0xc9d1dc, 0); cs_hints(96, H - 64, 0xc9d1dc, 0); return; }
  int ts = 132, big = 196, gap = 18, y = 128;
  const char *nm = cs_name(e);
  for (int i = 0; i < S.nentries; i++) {
    float d = i - cs_pos;
    int x = 96 + (int)(d * (ts + gap)) + (i > sel ? big - ts : 0);
    if (x > W || x + big < -big) continue;
    int s = i == sel ? big : ts;
    cs_img(cs_cover(&S.entries[i]), x, y, s, s, i < sel ? 110 : 255);
    if (i == sel) outline_round(x - 5, y - 5, s + 10, s + 10, 10, 3, 0xffffff, 255);
  }
  TTF_Font *tf = text_w(S.f84, nm) > 1300 ? S.f48 : S.f84;
  draw_text(tf, nm, 96, 560, 0xffffff, 0, 1400);
  fill_round(96, 700, 260, 74, 37, 0xffffff, 255);
  draw_text(S.f30, "Jouer", 96 + 130, 718, 0x101216, 1, 0);
  fill_round(380, 700, 74, 74, 37, 0x2a2e36, 230);
  draw_text(S.f30, "···", 380 + 37, 714, 0xffffff, 1, 0);
  cs_hints(96, H - 64, 0xc9d1dc, 0);
}

/* PS4 : petites icones de fonctions en haut, rangee de tuiles au milieu, la choisie agrandie */
static void draw_cs_ps4(Entry *e, int sel) {    /* facon PS4 : theme bleu a vagues, fonctions en haut, rangee de tuiles, cartes dessous */
  if (!cs_photo(CS_PS4, 60)) {
  for (int y = 0; y < H; y += 6) {               /* degrade bleu */
    float k = (float)y / H;
    uint32_t c = ((uint32_t)(0x06 + 0x10 * k) << 16) | ((uint32_t)(0x1c + 0x38 * k) << 8) | (uint32_t)(0x52 + 0x70 * k);
    set_color(c, 255);
    SDL_Rect r = { 0, y, W, 6 };
    SDL_RenderFillRect(S.r, &r);
  }
  if (!S.lite) glow(W * 3 / 4, H * 2 / 3, 1100, 0x3a8cff, 70);
  }
  {                                              /* vagues lumineuses qui ondulent */
    float t = S.frame / 60.0f;
    SDL_Point pt[84];
    for (int k = 0; k < 7; k++) {
      int n = 0;
      for (int x = -40; x <= W + 40 && n < 84; x += 24, n++) {
        float y = H * 0.66f + k * 16 + sinf(x * 0.0032f + t * 0.35f + k * 0.55f) * (70 - k * 5) + sinf(x * 0.0011f - t * 0.2f) * 40;
        pt[n].x = x; pt[n].y = (int)y;
      }
      set_color(0xb8d8ff, 70 - k * 7);
      SDL_RenderDrawLines(S.r, pt, n);
    }
  }
  static const char *const IC[8] = { "payloads", "favoris", "mods", "fichiers", "themes", "medias", "systeme", "alimentation" };
  for (int i = 0; i < 8; i++)                    /* zone des fonctions */
    draw_icon_tex(icon_tex(IC[i]), 150 + i * 92, 84, 50, 0xffffff, 200);
  fill_round(W - 330, 58, 52, 52, 26, 0x2b6fd6, 255);   /* joueur et heure */
  draw_text(S.f22, "L5", W - 304, 70, 0xffffff, 1, 0);
  cs_clock(S.f30, W - 110, 64, 0xffffff, 2);
  if (!S.nentries) { cs_empty(150, 420, 0xdde6f5, 0); cs_hints(150, H - 70, 0xc8d6f0, 0); return; }
  int ts = 168, big = 256, gap = 12, y = 210;
  for (int i = 0; i < S.nentries; i++) {
    float d = i - cs_pos;
    int x = 150 + (int)(d * (ts + gap)) + (i > sel ? big - ts : 0);
    if (x > W || x + big < -big) continue;
    int s = i == sel ? big : ts;
    if (i < sel) continue;                        /* les jeux deja passes sortent par la gauche */
    cs_img(cs_cover(&S.entries[i]), x, y, s, s, 255);
    if (i == sel) outline_round(x - 3, y - 3, s + 6, s + 6, 2, 3, 0xffffff, 255);
  }
  draw_text(S.f36, cs_name(e), 150, y + big + 22, 0xffffff, 0, 1500);
  /* cartes sous la rangee : commencer, puis informations */
  int cy = y + big + 96, chh = 210;
  fill_round(150, cy, 420, chh, 6, 0x0e2f6e, 200);
  outline_round(150, cy, 420, chh, 6, 3, 0xffffff, 255);
  draw_text(S.f48, "▶", 200, cy + chh / 2 - 34, 0xffffff, 0, 0);
  draw_text(S.f36, "Commencer", 270, cy + chh / 2 - 24, 0xffffff, 0, 280);
  fill_round(590, cy, 420, chh, 6, 0x0b2558, 160);
  {
    App *a = e ? e->app : NULL;
    Stat *st = a ? menu_stat(&S.menu, a->id, 0) : NULL;
    long pt = st ? st->playtime : 0;
    char buf[64];
    if (pt >= 3600) snprintf(buf, sizeof buf, tr("%ld h %02ld de jeu"), pt / 3600, pt % 3600 / 60);
    else if (pt >= 60) snprintf(buf, sizeof buf, tr("%ld min de jeu"), pt / 60);
    else snprintf(buf, sizeof buf, "%s", tr("Jamais lancé"));
    draw_text(S.f26, tr("Informations"), 620, cy + 30, 0x9fc2f5, 0, 360);
    draw_text(S.f30, buf, 620, cy + 80, 0xffffff, 0, 360);
  }
  fill_round(1030, cy, 420, chh, 6, 0x0b2558, 160);
  draw_text(S.f26, tr("Options"), 1060, cy + 30, 0x9fc2f5, 0, 360);
  draw_text(S.f30, "△", 1060, cy + 80, 0xffffff, 0, 0);
  cs_hints(150, H - 60, 0xc8d6f0, 0);
}

/* Switch : fond clair (Switch 2 : sombre), grandes tuiles carrees en ligne, ronds de fonctions dessous */
static void draw_cs_switch(Entry *e, int sel, int cs) {   /* aussi la 3DS et la DS : la meme rangee de jeux */
  int v2 = cs == CS_NX2, ph = cs_photo(cs, 70), dk = v2 || ph;   /* image de la console : couleurs sombres */
  if (!ph) cs_full(cs_base(cs));
  uint32_t fg = dk ? 0xffffff : 0x2d2d2d, sub = dk ? 0xb4bac2 : 0x6e6e6e, acc = S.th->accent;
  uint32_t ring = dk ? 0x2b2d31 : 0xffffff;
  for (int i = 0; i < 3; i++) {                  /* joueurs en haut a gauche */
    static const uint32_t PC[3] = { 0xf5a623, 0x4caf50, 0x7e57c2 };
    fill_round(80 + i * 78, 46, 62, 62, 31, i ? (dk ? 0x3a3d42 : 0xd6d6d6) : PC[0], 255);
    if (!i) draw_text(S.f26, "L5", 80 + 31, 60, 0xffffff, 1, 0);
  }
  cs_clock(S.f30, W - 170, 58, fg, 2);
  cs_battery(W - 140, 64, fg);
  int ts = v2 ? 250 : 300, gap = 14, y = v2 ? 250 : 230, x0 = 80;
  int vis = (W - 2 * x0 + gap) / (ts + gap);
  static float first_f;
  static int first, last_sec = -1;
  if (last_sec != S.sec) { last_sec = S.sec; first = sel < vis ? 0 : sel - vis + 1; first_f = (float)first; }
  if (sel < first) first = sel;
  if (sel >= first + vis) first = sel - vis + 1;
  first_f += (first - first_f) * ease(0.22f);
  if (!S.nentries) cs_empty(W / 2, y + ts / 2 - 20, sub, 1);
  for (int i = 0; i < S.nentries; i++) {
    int x = x0 + (int)((i - first_f) * (ts + gap));
    if (x > W || x + ts < 0) continue;
    cs_img(cs_cover(&S.entries[i]), x, y, ts, ts, 255);
    if (i == sel) {
      float p = 0.5f + 0.5f * sinf(S.frame * 0.09f);
      outline_round(x - 10, y - 10, ts + 20, ts + 20, 12, 6, acc, (int)(170 + 85 * p));
      int cx = x + ts / 2, tw = text_w(S.f30, cs_name(e));
      if (cx - tw / 2 < 40) cx = 40 + tw / 2;
      if (cx + tw / 2 > W - 40) cx = W - 40 - tw / 2;
      draw_text(S.f30, cs_name(e), cx, y - 64, acc, 1, W - 80);
    }
  }
  static const char *const IC[7] = { "favoris", "mods", "themes", "fichiers", "payloads", "systeme", "alimentation" };
  int r = 46, cy = y + ts + 130;
  for (int i = 0; i < 7; i++) {                  /* ronds de fonctions */
    int cx = W / 2 + (i - 3) * 124;
    fill_round(cx - r, cy - r, 2 * r, 2 * r, r, ring, 255);
    if (!dk) outline_round(cx - r, cy - r, 2 * r, 2 * r, r, 1, 0xd0d0d0, 255);
    draw_icon_tex(icon_tex(IC[i]), cx, cy, 56, 0xffffff, 255);
  }
  set_color(sub, 90);
  SDL_Rect line = { 60, H - 110, W - 120, 1 };
  SDL_RenderFillRect(S.r, &line);
  cs_hints(W - 80, H - 80, fg, 2);
}

/* Wii : facon loader GX (homebrew de la Wii) : bandeau des consoles, boitiers en arc, grande horloge, barre blanche */
static void cs_box_rot(SDL_Texture *t, int cx, int cy, int w, int h, float deg, int alpha) {   /* boitier tourne, jaquette qui remplit */
  SDL_Rect d = { cx - w / 2, cy - h / 2, w, h };
  if (!t) { fill_round(d.x, d.y, w, h, 6, 0x30343c, alpha); return; }
  int iw, ih;
  SDL_QueryTexture(t, NULL, NULL, &iw, &ih);
  SDL_Rect src = { 0, 0, iw, ih };
  if ((long)iw * h > (long)ih * w) { src.w = (int)((long)ih * w / h); src.x = (iw - src.w) / 2; }
  else { src.h = (int)((long)iw * h / w); src.y = (ih - src.h) / 2; }
  SDL_SetTextureAlphaMod(t, alpha);
  SDL_RenderCopyEx(S.r, t, &src, &d, deg, NULL, SDL_FLIP_NONE);
  SDL_SetTextureAlphaMod(t, 255);
}
static void draw_cs_wii(Entry *e, int sel, int cs) {   /* aussi la Wii U */
  const uint32_t acc = S.th->accent;
  cs_full(cs_base(cs));                          /* image de la console, sinon le fond de l'utilisateur */
  if (!cs_photo(cs, 70)) {
    SDL_Texture *wall = wallpaper();
    if (wall) {
      SDL_Rect full = { 0, 0, W, H };
      cs_img(wall, 0, 0, W, H, 255);
      set_color(0x000000, 90);
      SDL_RenderFillRect(S.r, &full);
    }
  }
  {                                              /* bandeau des consoles en haut */
    static const int SECS[10] = { SEC_PS5, SEC_PS4, SEC_PS2, SEC_WII, SEC_WIIU, SEC_X360, SEC_NX, SEC_NX2, SEC_N3DS, SEC_NDS };
    int bx = W / 2 - 10 * 100 / 2 - 20;
    fill_round(bx, 20, 10 * 100 + 40, 76, 38, 0xf4f4f4, 235);
    for (int i = 0; i < 10; i++) {
      int cx = bx + 20 + i * 100 + 50;
      if (SECS[i] == S.sec) { fill_round(cx - 40, 26, 80, 64, 20, acc, 60); outline_round(cx - 40, 26, 80, 64, 20, 3, acc, 255); }
      draw_sec_icon(SECS[i], cx, 58, 52, 0xffffff, S.sec_has[SECS[i]] ? 255 : 90);
    }
  }
  if (!S.lite) { draw_text(S.f84, "◀", 70, 140, acc, 1, 0); draw_text(S.f84, "▶", W - 70, 140, acc, 1, 0); }
  if (!S.nentries) cs_empty(W / 2, 400, 0xffffff, 1);
  const float R = 1500.0f;
  const int bw = 250, bh = 350, mx = W / 2, my = 440;
  for (int dist = 6; dist >= 0; dist--)           /* du plus loin au plus pres */
    for (int sg = -1; sg <= 1; sg += 2) {
      if (!dist && sg > 0) continue;
      int i = (int)floorf(cs_pos + 0.5f) + sg * dist;
      if (i < 0 || i >= S.nentries) continue;
      float d = i - cs_pos, ad = fabsf(d), th = d * 0.128f;
      float k = 1 - 0.16f * (ad < 1 ? ad : 1);
      int w = (int)(bw * k), h = (int)(bh * k);
      int cx = mx + (int)(R * sinf(th)), cy = my + (int)(R * (1 - cosf(th)));
      SDL_Texture *ct = box_art(S.entries[i].app);
      cs_box_rot(ct ? ct : cs_cover(&S.entries[i]), cx, cy, w, h, th * 57.2958f, 255 - (int)(fminf(ad, 5) * 22));
      if (i == sel && ad < 0.35f) {
        if (!S.lite) glow(cx, cy, h, acc, 70);
        outline_round(cx - w / 2 - 5, cy - h / 2 - 5, w + 10, h + 10, 6, 4, acc, 255);
      }
    }
  if (S.nentries) {
    draw_text(S.f36, cs_name(e), W / 2 + 2, 662, 0x000000, 1, 1500);
    draw_text(S.f36, cs_name(e), W / 2, 660, 0xffffff, 1, 1500);
  }
  cs_clock(S.fbig ? S.fbig : S.f84, W / 2, 712, 0xffffff, 1);
  /* barre blanche du bas, bombee, deux grands boutons ronds */
  fill_round(-80, 880, W + 160, 320, 160, 0xf2f2f2, 250);
  fill_round(-80, 880, W + 160, 5, 2, acc, 255);
  for (int i = 0; i < 2; i++) {
    int cx = i ? W - 300 : 300, cy = 950;
    fill_round(cx - 96, cy - 96, 192, 192, 96, 0xffffff, 255);
    outline_round(cx - 96, cy - 96, 192, 192, 96, 6, acc, 255);
    if (i) draw_text(S.f48, "L5", cx, cy - 32, 0x8a9096, 1, 0);
    else draw_icon_tex(icon_tex("systeme"), cx, cy, 90, 0xffffff, 255);
  }
  {
    char cnt[64];
    snprintf(cnt, sizeof cnt, "%s : %d", tr(sec_name(S.sec)), S.nentries);
    draw_text(S.f30, cnt, W / 2, 935, 0x5a6068, 1, 0);
  }
  cs_hints(W / 2, 1010, 0x6a7078, 1);
}
/* Xbox 360 : categories en minuscules a gauche, grande tuile et les suivantes qui s'eloignent */
static void draw_cs_x360(Entry *e, int sel) {   /* facon Xbox 360 : fond clair et vert, chaines, boitiers en perspective */
  int ph = cs_photo(CS_X360, 70);               /* image de la console : textes clairs */
  uint32_t tx = ph ? 0xffffff : 0x2a2f29, sb = ph ? 0xd4dccf : 0x5a6458;
  if (!ph) {
  for (int y = 0; y < H; y += 6) {               /* degrade clair, un peu vert en bas */
    float k = (float)y / H;
    uint32_t c = ((uint32_t)(0xf2 - 0x2c * k) << 16) | ((uint32_t)(0xf5 - 0x20 * k) << 8) | (uint32_t)(0xef - 0x30 * k);
    set_color(c, 255);
    SDL_Rect r = { 0, y, W, 6 };
    SDL_RenderFillRect(S.r, &r);
  }
  if (!S.lite) {
    glow(W - 200, 120, 900, 0x7ac143, 90);
    glow(220, H + 60, 1100, 0x5aa832, 80);
  }
  for (int i = 0; i < 4; i++)                    /* rubans clairs en travers */
    fill_round(-200 + i * 60, H - 330 + i * 34, W + 400, 3, 1, 0xffffff, 120 - i * 25);
  }
  /* chaines : celle du dessus et celle du dessous en petit, la chaine en cours en grand */
  draw_text(S.f48, tr("Jeux"), 146, 70, tx, 0, 0);
  fill_round(150, 146, 90, 6, 3, S.th->accent, 255);
  cs_clock(S.f30, W - 110, 60, tx, 2);
  if (!S.nentries) { cs_empty(150, 420, tx, 0); cs_hints(150, H - 70, sb, 0); return; }
  /* boitiers en hauteur : le choisi devant a gauche, les suivants s'eloignent vers la droite */
  const int bw = 360, bh = 506, x0 = 160, y0 = 270;
  const float k = 0.8f;
  for (int i = S.nentries - 1; i >= 0; i--) {   /* du plus loin au plus proche */
    float d = i - cs_pos;
    if (d > 7 || d < -1.2f) continue;
    float f = d > 0 ? powf(k, d) : 1;
    float x = d > 0 ? x0 + (bw * 0.62f) * (1 - powf(k, d)) / (1 - k) + bw * 0.42f * (d < 1 ? d : 1) : x0 + d * (bw + 60);
    int w = (int)(bw * f), h = (int)(bh * f), y = y0 + (int)((bh - h) * 0.42f);
    int al = d < 0 ? (int)(255 * (1 + d / 1.2f)) : d > 5 ? (int)(255 * (7 - d) / 2) : 255;
    if (al <= 0) continue;
    fill_round((int)x + 10, y + h - 6, w - 20, 16, 8, 0x000000, al / 4);   /* ombre au sol */
    SDL_Texture *ct = box_art(S.entries[i].app);
    cs_img_m(ct ? ct : cs_cover(&S.entries[i]), (int)x, y, w, h, al, 0);
    if (d > 0.5f) fill_round((int)x, y, w, h, 2, ph ? 0x000000 : 0xf0f2ee, (int)(fminf(d, 4) * 22));   /* au loin : voile clair */
    if (i == sel) {
      outline_round((int)x - 6, y - 6, w + 12, h + 12, 6, 5, S.th->accent, 255);
      if (!S.lite) glow((int)x + w / 2, y + h / 2, h, 0x7ac143, 60);
    }
  }
  draw_text(S.f48, cs_name(e), x0, y0 + bh + 30, ph ? 0xffffff : 0x1e231d, 0, 1500);
  int pw = text_w(S.f26, "✕ Jouer") + 50;
  fill_round(x0, y0 + bh + 100, pw, 50, 25, S.th->accent, 255);
  draw_text(S.f26, "✕ Jouer", x0 + pw / 2, y0 + bh + 108, 0xffffff, 1, 0);
  cs_hints(150, H - 60, sb, 0);
}

/* PS2 : navigateur sombre, brume bleue, icones qui flottent en grille */
static void draw_cs_ps2(Entry *e, int sel) {
  cs_full(0x000000);
  if (!cs_photo(CS_PS2, 70) && !S.lite) {
    float t = S.frame / 60.0f;
    glow((int)(W * 0.3f + 120 * sinf(t * 0.13f)), (int)(H * 0.7f), 900, 0x1a2a7a, 110);
    glow((int)(W * 0.8f + 100 * cosf(t * 0.11f)), (int)(H * 0.3f), 760, 0x163a8a, 90);
  }
  outline_round(80, 50, 520, 64, 4, 2, S.th->accent, 200);
  draw_text(S.f30, sec_name(S.sec), 104, 62, 0xc8d8ff, 0, 470);
  if (S.nentries) {
    outline_round(W - 740, 50, 660, 64, 4, 2, S.th->accent, 200);
    draw_text(S.f30, cs_name(e), W - 716, 62, 0xffffff, 0, 610);
  }
  const int cols = 6, cell = 210, gap = 46, x0 = (W - (cols * cell + (cols - 1) * gap)) / 2, y0 = 190, rowh = cell + 70;
  static float topf;
  static int top, last_sec = -1;
  int row = sel / cols;
  if (last_sec != S.sec) { last_sec = S.sec; top = row > 1 ? row - 1 : 0; topf = (float)top; }
  if (row < top) top = row;
  if (row > top + 2) top = row - 2;
  topf += (top - topf) * ease(0.2f);
  if (!S.nentries) cs_empty(W / 2, 460, 0xc8d8ff, 1);
  SDL_Rect clip = { 0, y0 - 40, W, 3 * rowh + 40 };
  SDL_RenderSetClipRect(S.r, &clip);
  for (int i = 0; i < S.nentries; i++) {
    float y = y0 + (i / cols - topf) * rowh;
    if (y > H || y + rowh < 0) continue;
    int x = x0 + (i % cols) * (cell + gap), on = i == sel;
    int bob = (int)((on ? 12 : 5) * sinf(S.frame * 0.05f + i * 0.9f));
    if (on && !S.lite) glow(x + cell / 2, (int)y + cell / 2 + bob, cell, 0x7fb0ff, 140);
    cs_img(cs_cover(&S.entries[i]), x, (int)y + bob, cell, cell, on ? 255 : 150);
    if (on) outline_round(x - 4, (int)y + bob - 4, cell + 8, cell + 8, 4, 2, 0xbcd4ff, 255);
  }
  SDL_RenderSetClipRect(S.r, NULL);
  cs_hints(W - 80, H - 70, 0xc8d8ff, 2);
}

/* Wii U : menu de la console, grille de tuiles carrees (5 x 3 par page), bulle du nom au-dessus
   de la tuile choisie, pages qui glissent de cote, barre de fonctions en bas */
static void draw_cs_wiiu(Entry *e, int sel) {
  const uint32_t acc = 0x20b4e6;
  int ph = cs_photo(CS_WIIU, 70);
  if (!ph) {                                     /* sans image : fond clair a petits points */
    cs_full(0xe9ecef);
    for (int y = 30; y < H; y += 44)
      for (int x = 30 + (y / 44 % 2) * 22; x < W; x += 44) fill_round(x, y, 6, 6, 3, 0xd5dade, 255);
  }
  uint32_t fg = ph ? 0xffffff : 0x3a3f45, sub = ph ? 0xc4cbd3 : 0x7a8088;
  /* haut : badge du joueur et nom de la section a gauche, heure a droite */
  fill_round(60, 40, 440, 76, 38, ph ? 0x0b1118 : 0xffffff, ph ? 170 : 235);
  fill_round(72, 50, 56, 56, 28, acc, 255);
  draw_text(S.f26, "L5", 100, 62, 0xffffff, 1, 0);
  draw_text(S.f30, sec_name(S.sec), 146, 58, fg, 0, 340);
  fill_round(W - 330, 40, 270, 76, 38, ph ? 0x0b1118 : 0xffffff, ph ? 170 : 235);
  cs_clock(S.f30, W - 160, 58, fg, 2);
  cs_battery(W - 140, 64, fg);
  /* grille : 15 tuiles par page */
  const int cols = 5, rows = 3, per = cols * rows, ts = 236, gap = 44;
  const int gw = cols * ts + (cols - 1) * gap, x0 = (W - gw) / 2, y0 = 210;
  int npage = S.nentries ? (S.nentries + per - 1) / per : 1, page = sel / per;
  static float pagef;
  static int last_sec = -1;
  if (last_sec != S.sec) { last_sec = S.sec; pagef = (float)page; }
  pagef += (page - pagef) * ease(0.2f);
  if (!S.nentries) cs_empty(W / 2, 440, fg, 1);
  int bx = 0, by = 0;
  for (int i = 0; i < S.nentries; i++) {
    int pg = i / per, k = i % per;
    int x = x0 + (int)((pg - pagef) * (W + 40)) + (k % cols) * (ts + gap), y = y0 + (k / cols) * (ts + gap);
    if (x > W || x + ts < 0) continue;
    int on = i == sel;
    fill_round(x + 4, y + 8, ts, ts, 26, 0x000000, ph ? 90 : 40);   /* ombre */
    fill_round(x - 6, y - 6, ts + 12, ts + 12, 30, 0xffffff, 255);   /* cadre blanc de la tuile */
    cs_img(cs_cover(&S.entries[i]), x, y, ts, ts, 255);
    if (on) {
      float p = 0.5f + 0.5f * sinf(S.frame * 0.09f);
      outline_round(x - 14, y - 14, ts + 28, ts + 28, 36, 7, acc, (int)(180 + 75 * p));
      bx = x + ts / 2; by = y - 14;
    }
  }
  if (S.nentries) {                              /* bulle du nom au-dessus de la tuile choisie */
    const char *nm = cs_name(e);
    int tw = text_w(S.f30, nm) + 60;
    if (tw > 900) tw = 900;
    int lx = bx - tw / 2;
    if (lx < 40) lx = 40;
    if (lx + tw > W - 40) lx = W - 40 - tw;
    int ly = by - 74;
    if (ly < 124) ly = 124;
    fill_round(lx, ly, tw, 58, 29, 0xffffff, 250);
    outline_round(lx, ly, tw, 58, 29, 2, acc, 255);
    fill_round(bx - 9, ly + 52, 18, 12, 4, 0xffffff, 250);
    draw_text(S.f30, nm, lx + tw / 2, ly + 10, 0x2a2f35, 1, tw - 40);
  }
  if (npage > 1) {                               /* points des pages */
    int dx = W / 2 - (npage - 1) * 15;
    for (int p = 0; p < npage; p++) fill_round(dx + p * 30 - 7, y0 + rows * (ts + gap) - 6, 14, 14, 7, p == page ? acc : sub, 255);
  }
  /* bas : barre de fonctions */
  static const char *const IC[7] = { "favoris", "mods", "themes", "fichiers", "payloads", "systeme", "alimentation" };
  int bh = 96, byb = H - bh - 24;
  fill_round(120, byb, W - 240, bh, 48, ph ? 0x0b1118 : 0xffffff, ph ? 170 : 235);
  for (int i = 0; i < 7; i++) {
    int cx = W / 2 + (i - 3) * 150, cy = byb + bh / 2;
    fill_round(cx - 34, cy - 34, 68, 68, 18, ph ? 0x1c2633 : 0xeef1f4, 255);
    draw_icon_tex(icon_tex(IC[i]), cx, cy, 50, 0xffffff, 255);
  }
  cs_hints(W - 160, byb + 34, sub, 2);
}

/* 3DS : menu de la console, deux ecrans l'un sur l'autre ; en haut le jeu choisi en grand,
   en bas la grille de petites icones (6 par rangee) */
static void draw_cs_3ds(Entry *e, int sel) {
  const uint32_t acc = 0xe8323a;
  int ph = cs_photo(CS_N3DS, 70);
  if (!ph) cs_full(0x2a2d31);
  const int sw = 1000, tx = (W - sw) / 2, th = 430, ty = 40, bw = 820, bxs = (W - bw) / 2, bys = ty + th + 40, bh = H - bys - 40;
  /* ecran du haut */
  fill_round(tx - 16, ty - 16, sw + 32, th + 32, 26, 0x111214, ph ? 220 : 255);
  fill_round(tx, ty, sw, th, 10, 0xf2f4f6, 255);
  if (S.nentries) {
    SDL_Texture *art = box_art(e->app);
    if (!art) art = cs_cover(e);
    cs_img(art, tx + 30, ty + 40, 300, 350, 255);
    { const char *nm = cs_name(e); TTF_Font *f = text_w(S.f48, nm) <= sw - 400 ? S.f48 : S.f36;   /* nom long : plus petit */
      draw_text(f, nm, tx + 370, ty + (f == S.f48 ? 120 : 128), 0x24272b, 0, sw - 400); }
    draw_text(S.f26, tr(KIND_LABEL[e->app->kind]), tx + 372, ty + 200, acc, 0, 0);
    draw_text_a(S.f22, "✕  Jouer      △  Options", tx + 372, ty + 340, 0x6b7178, 0, 0, 255);
  } else cs_empty(tx + sw / 2, ty + th / 2 - 20, 0x6b7178, 1);
  cs_clock(S.f26, tx + sw - 90, ty + 12, 0x4a4f55, 2);
  cs_battery(tx + sw - 70, ty + 16, 0x4a4f55);
  /* ecran du bas */
  fill_round(bxs - 16, bys - 16, bw + 32, bh + 32, 26, 0x111214, ph ? 220 : 255);
  fill_round(bxs, bys, bw, bh, 10, 0xe4e7ea, 255);
  for (int y = bys + 18; y < bys + bh - 10; y += 28)   /* fond a fines rayures, comme l'accueil de la 3DS */
    fill_round(bxs + 8, y, bw - 16, 2, 1, 0xd6dadf, 255);
  const int cols = 6, cell = 104, gap = 24, gx = bxs + (bw - (cols * cell + (cols - 1) * gap)) / 2, gy = bys + 34, rowh = cell + gap;
  int vis = (bh - 50) / rowh, row = sel / cols;
  static float topf;
  static int top, last_sec = -1;
  if (last_sec != S.sec) { last_sec = S.sec; top = row >= vis ? row - vis + 1 : 0; topf = (float)top; }
  if (row < top) top = row;
  if (row >= top + vis) top = row - vis + 1;
  topf += (top - topf) * ease(0.22f);
  SDL_Rect clip = { bxs, bys + 6, bw, bh - 12 };
  SDL_RenderSetClipRect(S.r, &clip);
  for (int i = 0; i < S.nentries; i++) {
    int x = gx + (i % cols) * (cell + gap), y = gy + (int)((i / cols - topf) * rowh);
    if (y > bys + bh || y + cell < bys) continue;
    fill_round(x - 4, y - 4, cell + 8, cell + 8, 14, 0xffffff, 255);
    cs_img(cs_cover(&S.entries[i]), x, y, cell, cell, 255);
    if (i == sel) {
      float p = 0.5f + 0.5f * sinf(S.frame * 0.1f);
      outline_round(x - 12, y - 12, cell + 24, cell + 24, 18, 6, 0x29b6f6, (int)(180 + 75 * p));
    }
  }
  SDL_RenderSetClipRect(S.r, NULL);
}

/* DS : menu de la console, deux ecrans l'un sur l'autre ; en haut le jeu choisi,
   en bas une bande d'icones qui defile de cote sous un cadre fixe, et sa barre de defilement */
static void draw_cs_ds(Entry *e, int sel) {
  const uint32_t acc = 0x2a9fd8, frame = 0x2b2f35;
  int ph = cs_photo(CS_NDS, 70);
  if (!ph) {                                     /* sans image : fond gris clair a bandes fines */
    cs_full(0xd9dde2);
    for (int y = 0; y < H; y += 36) fill_round(0, y, W, 2, 1, 0xcdd2d8, 255);
  }
  const int sw = 1060, sh = 440, tx = (W - sw) / 2, ty = 34;
  const int bw = 900, bh = 470, bx = (W - bw) / 2, by = ty + sh + 46;
  /* ecran du haut */
  fill_round(tx - 18, ty - 18, sw + 36, sh + 36, 24, frame, ph ? 230 : 255);
  fill_round(tx, ty, sw, sh, 8, 0xf5f7f9, 255);
  fill_round(tx, ty, sw, 52, 8, 0xe3e7ec, 255);
  draw_text(S.f26, sec_name(S.sec), tx + 26, ty + 10, 0x4a5058, 0, 500);
  cs_clock(S.f26, tx + sw - 92, ty + 10, 0x4a5058, 2);
  cs_battery(tx + sw - 72, ty + 16, 0x4a5058);
  if (S.nentries) {
    SDL_Texture *art = box_art(e->app);
    if (!art) art = cs_cover(e);
    fill_round(tx + 36, ty + 82, 316, 316, 14, 0xffffff, 255);
    outline_round(tx + 36, ty + 82, 316, 316, 14, 2, 0xd0d5db, 255);
    cs_img_m(art, tx + 44, ty + 90, 300, 300, 255, 1);
    { const char *nm = cs_name(e); TTF_Font *f = text_w(S.f48, nm) <= sw - 430 ? S.f48 : S.f36;
      draw_text(f, nm, tx + 392, ty + (f == S.f48 ? 150 : 158), 0x24282d, 0, sw - 430); }
    draw_text(S.f26, tr(KIND_LABEL[e->app->kind]), tx + 394, ty + 228, acc, 0, 0);
    cs_hints(tx + 394, ty + 340, 0x6b7178, 0);
  } else cs_empty(tx + sw / 2, ty + sh / 2 - 20, 0x6b7178, 1);
  /* charniere */
  fill_round(W / 2 - 300, ty + sh + 18, 600, 10, 5, frame, ph ? 200 : 120);
  /* ecran du bas */
  fill_round(bx - 18, by - 18, bw + 36, bh + 36, 24, frame, ph ? 230 : 255);
  fill_round(bx, by, bw, bh, 8, 0xffffff, 255);
  for (int y = by + 14; y < by + bh - 8; y += 24) fill_round(bx + 6, y, bw - 12, 2, 1, 0xeef1f4, 255);
  if (S.nentries) {
    const int ic = 132, gap = 36, cy = by + 200;
    SDL_Rect clip = { bx + 4, by + 4, bw - 8, bh - 8 };
    SDL_RenderSetClipRect(S.r, &clip);
    for (int i = 0; i < S.nentries; i++) {
      float rel = i - cs_pos;
      int x = W / 2 - ic / 2 + (int)(rel * (ic + gap));
      if (x > bx + bw || x + ic < bx) continue;
      int a = fabsf(rel) < 0.5f ? 255 : 215;
      fill_round(x - 4, cy - ic / 2 - 4, ic + 8, ic + 8, 16, 0xdfe3e8, 255);
      cs_img(cs_cover(&S.entries[i]), x, cy - ic / 2, ic, ic, a);
    }
    SDL_RenderSetClipRect(S.r, NULL);
    /* cadre fixe au centre, et le nom dessous */
    float p = 0.5f + 0.5f * sinf(S.frame * 0.1f);
    outline_round(W / 2 - ic / 2 - 16, cy - ic / 2 - 16, ic + 32, ic + 32, 22, 6, acc, (int)(170 + 85 * p));
    draw_text(S.f30, cs_name(e), W / 2, cy + ic / 2 + 34, 0x2f343a, 1, bw - 80);
    /* barre de defilement */
    int tw = bw - 160, tx0 = bx + 80, ty0 = by + bh - 70;
    fill_round(tx0, ty0, tw, 14, 7, 0xe3e7ec, 255);
    int kw = S.nentries > 1 ? tw / S.nentries : tw;
    if (kw < 40) kw = 40;
    int kx = tx0 + (S.nentries > 1 ? (int)((tw - kw) * cs_pos / (S.nentries - 1)) : 0);
    fill_round(kx, ty0, kw, 14, 7, acc, 255);
    char pos[32];
    snprintf(pos, sizeof pos, "%d / %d", sel + 1, S.nentries);
    draw_text(S.f22, pos, bx + bw - 80, ty0 - 40, 0x8a9097, 2, 0);
  }
}

static void draw_console(int cs, Entry *e) {
  int sel = *cur_sel();
  if (sel >= S.nentries) sel = S.nentries ? S.nentries - 1 : 0;
  if (S.nentries) e = &S.entries[sel];
  cs_scroll(sel);
  switch (cs) {
  case CS_PS5: draw_cs_ps5(e, sel); break;
  case CS_PS4: draw_cs_ps4(e, sel); break;
  case CS_NX: case CS_NX2: draw_cs_switch(e, sel, cs); break;
  case CS_NDS: draw_cs_ds(e, sel); break;
  case CS_N3DS: draw_cs_3ds(e, sel); break;
  case CS_WII: draw_cs_wii(e, sel, cs); break;
  case CS_WIIU: draw_cs_wiiu(e, sel); break;
  case CS_X360: draw_cs_x360(e, sel); break;
  case CS_PS2: draw_cs_ps2(e, sel); break;
  }
}

static const char *settings_hint(void);
static void draw_footer(void) {
  const char *hint;
  char buf[200];
  switch (S.mode) {
  case MODE_CONTEXT: hint = "✕  Choisir      ○  Annuler"; break;
  case MODE_KEYBOARD: hint = "✕  Touche      □  Effacer      △  Espace      OPTIONS  Valider      ○  Annuler"; break;
  default:
    if (S.sec == SEC_SYS) { hint = settings_hint(); break; }
    if (S.sec == SEC_MODS) { hint = mods_hint(); break; }
    snprintf(buf, sizeof buf, tr("%s      L1 R1  Sections      Pavé tactile  Vue : %s"),
             tr(S.sec == SEC_PAYLOAD ? "✕  Envoyer      △  Options" : "✕  Jouer      △  Options"),
             tr(DISP_NAMES[view_now() + 1]));
    hint = buf;
  }
  draw_text(S.f22, hint, CAR_X, H - 56, 0x9aa4b5, 0, 0);
  if (view_now() != VIEW_CLASSIC && S.nentries && S.sec != SEC_SYS) {
    char pos[32];
    snprintf(pos, sizeof pos, "%d / %d", *cur_sel() + 1, S.nentries);
    draw_text(S.f22, pos, W - CAR_X, H - 56, 0x9aa4b5, 2, 0);
  }
}

/* Verre depoli (carte graphique) : l'image de fond du theme, reduite deux fois par le GPU
   (flou doux), est montree a travers les panneaux. Preparee une fois par image de fond :
   relire l'ecran affiche fige le pilote de la console, on ne le fait donc jamais. */
static SDL_Texture *BK_MID, *BK_SMALL;
static SDL_Texture *bk_src;
static SDL_Texture *wallpaper(void);
static int backdrop_grab(void) {
  if (S.lite || SDL_GetRenderTarget(S.r) || getenv("L5_NOGLASS")) return 0;
  SDL_Texture *wall = wallpaper();
  if (!wall) return 0;
  if (!BK_MID) BK_MID = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 480, 270);
  if (!BK_SMALL) BK_SMALL = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 120, 68);
  if (!BK_MID || !BK_SMALL) return 0;
  if (bk_src != wall) {                          /* nouvelle image de fond : flou prepare une fois */
    int iw, ih;
    SDL_QueryTexture(wall, NULL, NULL, &iw, &ih);
    SDL_Rect src = { 0, 0, iw, ih };             /* meme cadrage que le fond affiche */
    if ((long)iw * H > (long)ih * W) { src.w = (int)((long)ih * W / H); src.x = (iw - src.w) / 2; }
    else { src.h = (int)((long)iw * H / W); src.y = (ih - src.h) / 2; }
    SDL_SetTextureBlendMode(BK_MID, SDL_BLENDMODE_NONE);
    SDL_SetTextureAlphaMod(wall, 255);
    SDL_SetRenderTarget(S.r, BK_MID);
    SDL_RenderCopy(S.r, wall, &src, NULL);
    SDL_SetRenderTarget(S.r, BK_SMALL);
    SDL_RenderCopy(S.r, BK_MID, NULL, NULL);
    SDL_SetRenderTarget(S.r, NULL);
    SDL_SetTextureBlendMode(BK_SMALL, SDL_BLENDMODE_BLEND);
    bk_src = wall;
    plat_log("verre depoli : fond prepare");
  }
  return 1;
}

/* rectangle arrondi rempli d'une texture plein ecran (coordonnees de l'ecran) */
static void tex_round(SDL_Texture *t, int x, int y, int w, int h, int rad, int alpha, uint32_t tint) {
  enum { SEG = 8 };
  SDL_Vertex v[1 + 4 * (SEG + 1)];
  int idx[3 * 4 * (SEG + 1)], n = 0, k = 0;
  if (rad * 2 > h) rad = h / 2;
  if (rad * 2 > w) rad = w / 2;
  float cxs[4] = { x + w - rad, x + rad, x + rad, x + w - rad }, cys[4] = { y + rad, y + rad, y + h - rad, y + h - rad };
  float a0[4] = { -1.5708f, 3.1416f, 1.5708f, 0 };   /* haut droit, haut gauche, bas gauche, bas droit */
  v[n].position.x = x + w / 2.0f; v[n].position.y = y + h / 2.0f; n++;
  for (int c = 0; c < 4; c++)
    for (int i = 0; i <= SEG; i++) {
      float ang = a0[c] - i * 1.5708f / SEG;
      v[n].position.x = cxs[c] + cosf(ang) * rad;
      v[n].position.y = cys[c] + sinf(ang) * rad;
      n++;
    }
  for (int i = 0; i < n; i++) {
    v[i].tex_coord.x = v[i].position.x / W;
    v[i].tex_coord.y = v[i].position.y / H;
    v[i].color.r = (tint >> 16) & 255; v[i].color.g = (tint >> 8) & 255; v[i].color.b = tint & 255;
    v[i].color.a = (Uint8)alpha;
  }
  for (int i = 1; i < n; i++) { idx[k++] = 0; idx[k++] = i; idx[k++] = i + 1 < n ? i + 1 : 1; }
  SDL_RenderGeometry(S.r, t, v, n, idx, k);
}

static void glass_panel(int x, int y, int w, int h) {
  if (backdrop_grab()) {                         /* verre depoli : le decor reste visible, flou */
    set_color(0x000000, 80);
    SDL_Rect dim = { 0, 0, W, H };
    SDL_RenderFillRect(S.r, &dim);
    glow(x + w / 2, y, w / 2, S.th->accent, 70);
    tex_round(BK_SMALL, x, y, w, h, 26, 255, 0xffffff);
    fill_round(x, y, w, h, 26, 0x0b0f1a, 150);   /* teinte sombre pour la lisibilite */
    SDL_Vertex v[4];                              /* reflet doux en haut du verre */
    float ys[4] = { (float)y + 2, (float)y + 2, y + h * 0.35f, y + h * 0.35f }, xs[4] = { x + 14.0f, x + w - 14.0f, x + w - 14.0f, x + 14.0f };
    for (int i = 0; i < 4; i++) {
      v[i].position.x = xs[i]; v[i].position.y = ys[i];
      v[i].color.r = v[i].color.g = v[i].color.b = 255; v[i].color.a = i < 2 ? 22 : 0;
      v[i].tex_coord.x = v[i].tex_coord.y = 0;
    }
    static const int qi[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(S.r, NULL, v, 4, qi, 6);
    outline_round(x, y, w, h, 26, 2, S.th->accent, 190);
    outline_round(x + 3, y + 3, w - 6, h - 6, 23, 1, 0xffffff, 28);
    return;
  }
  set_color(0x000000, 150);
  SDL_Rect dim = { 0, 0, W, H };
  SDL_RenderFillRect(S.r, &dim);
  glow(x + w / 2, y, w / 2, S.th->accent, 60);
  fill_round(x, y, w, h, 26, 0x0d111c, 238);
  outline_round(x, y, w, h, 26, 2, S.th->accent, 160);
}

enum { SFX_MOVE, SFX_SECTION, SFX_OK, SFX_BACK, SFX_LAUNCH, SFX_ERROR, SFX_BOOT, SFX_COUNT };
static void sfx(int id);
static void draw_settings(void);
static void draw_launching(void);
static void open_keyboard(const char *title, const char *initial, int action);
static void check_tile_shape(void);
static void music_fade(void);
static void draw_info(void);
static void draw_help(void);
static void status_refresh(void);
static void open_help(int kind);
static void draw_catalog(void);
static void uninstall(int all);
static void draw_pm(void);
static void open_catalog(void);

static void draw_list_panel(const char *title, int n, const char *(*label)(int), int sel, uint32_t (*swatch)(int)) {
  int pw = 760, ph = 120 + n * 66;
  if (text_w(S.f36, title) + 88 > pw) pw = text_w(S.f36, title) + 88;   /* le titre aussi */
  for (int i = 0; i < n; i++) {                  /* plus large si un choix ne tient pas */
    int need = text_w(S.f30, label(i)) + 130 + (swatch ? 54 : 0);
    if (need > pw) pw = need;
  }
  if (pw > W - 160) pw = W - 160;
  int px = (W - pw) / 2, py = (H - ph) / 2;
  if (ph > H - 140) { ph = H - 140; py = 70; }
  glass_panel(px, py, pw, ph);
  draw_text(S.f36, title, px + 44, py + 32, 0xffffff, 0, pw - 88);
  int first = 0, visible = (ph - 120) / 66;
  if (sel >= visible) first = sel - visible + 1;
  for (int i = first; i < n && i - first < visible; i++) {
    int y = py + 104 + (i - first) * 66;
    if (i == sel) { fill_round(px + 22, y - 8, pw - 44, 58, 16, S.th->accent, 255); }
    int tx = px + 48;
    if (swatch) { fill_round(tx, y + 4, 34, 34, 10, swatch(i), 255); tx += 54; }
    draw_text(S.f30, label(i), tx, y + 4, i == sel ? 0x0a0a12 : 0xffffff, 0, pw - 130);
  }
}

static const char *choice_label(int i) { return S.choices[i].label; }

/* Clavier a l'ecran */
static const char *const KB_LAYOUTS[L_COUNT][2][5] = {
  [L_FR] = { { "azertyuiop", "qsdfghjklm", "wxcvbn'-_.", "1234567890", "éèàçêù!?&+" },
             { "AZERTYUIOP", "QSDFGHJKLM", "WXCVBN'-_.", "1234567890", "ÉÈÀÇÊÙ!?&+" } },
  [L_EN] = { { "qwertyuiop", "asdfghjkl-", "zxcvbnm'_.", "1234567890", "!?&+()#@:/" },
             { "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM'_.", "1234567890", "!?&+()#@:/" } },
  [L_ES] = { { "qwertyuiop", "asdfghjklñ", "zxcvbnm-_.", "1234567890", "áéíóúü¿¡!?" },
             { "QWERTYUIOP", "ASDFGHJKLÑ", "ZXCVBNM-_.", "1234567890", "ÁÉÍÓÚÜ¿¡!?" } },
  [L_DE] = { { "qwertzuiop", "asdfghjkl-", "yxcvbnm'_.", "1234567890", "äöüß!?&+()" },
             { "QWERTZUIOP", "ASDFGHJKL-", "YXCVBNM'_.", "1234567890", "ÄÖÜß!?&+()" } },
  [L_IT] = { { "qwertyuiop", "asdfghjkl-", "zxcvbnm'_.", "1234567890", "àèéìòù!?&+" },
             { "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM'_.", "1234567890", "ÀÈÉÌÒÙ!?&+" } },
  [L_PT] = { { "qwertyuiop", "asdfghjklç", "zxcvbnm-_.", "1234567890", "áàâãéêíóõú" },
             { "QWERTYUIOP", "ASDFGHJKLÇ", "ZXCVBNM-_.", "1234567890", "ÁÀÂÃÉÊÍÓÕÚ" } },
};
#define KB_ROWS KB_LAYOUTS[i18n_lang()]
#define KB_SPECIAL_ROW 5
static const char *KB_SPECIAL[] = { "Maj", "Espace", "Effacer", "Valider" };

static void utf8_at(const char *s, int idx, char *out) {
  int i = 0;
  while (*s) {
    int len = 1;
    unsigned char c = (unsigned char)*s;
    if (c >= 0xF0) len = 4; else if (c >= 0xE0) len = 3; else if (c >= 0xC0) len = 2;
    if (i == idx) { memcpy(out, s, len); out[len] = 0; return; }
    s += len; i++;
  }
  out[0] = 0;
}

static void draw_keyboard(void) {
  int pw = 1200, ph = 650, px = (W - pw) / 2, py = (H - ph) / 2 - 20;
  glass_panel(px, py, pw, ph);
  if (S.kb_action == ACT_SEARCH && S.kb_buf[0]) {   /* resultats en direct pendant la frappe */
    char t[120];
    int n = search_count(S.kb_buf);
    snprintf(t, sizeof t, tr(n > 1 ? "Rechercher  ·  %d résultats" : "Rechercher  ·  %d résultat"), n);
    draw_text(S.f36, t, px + 44, py + 30, 0xffffff, 0, pw - 88);
  } else draw_text(S.f36, S.kb_title, px + 44, py + 30, 0xffffff, 0, pw - 88);
  fill_round(px + 44, py + 88, pw - 88, 72, 16, 0x05070d, 255);
  outline_round(px + 44, py + 88, pw - 88, 72, 16, 2, S.th->accent, 120);
  char shown[NAME_LEN + 4];
  snprintf(shown, sizeof shown, "%s%s", S.kb_buf, (S.frame / 30) % 2 ? "|" : "");
  draw_text(S.f36, shown, px + 66, py + 102, 0xffffff, 0, pw - 130);
  int key = 92, gap = 12, kx0 = px + (pw - (10 * key + 9 * gap)) / 2, ky0 = py + 186;
  for (int r = 0; r < 5; r++)
    for (int c = 0; c < 10; c++) {
      char ch[8];
      utf8_at(KB_ROWS[S.kb_shift][r], c, ch);
      int x = kx0 + c * (key + gap), y = ky0 + r * (64 + gap);
      int on = S.kb_row == r && S.kb_col == c;
      if (on) glow(x + key / 2, y + 32, 90, S.th->accent, 120);
      fill_round(x, y, key, 64, 14, on ? S.th->accent : 0x1c2433, 255);
      draw_text(S.f36, ch, x + key / 2, y + 10, on ? 0x0a0a12 : 0xffffff, 1, 0);
    }
  int y = ky0 + 5 * (64 + gap), x = kx0, total = 10 * key + 9 * gap;
  int widths[4] = { 180, total - 180 * 3 - 3 * gap, 180, 180 };
  for (int i = 0; i < 4; i++) {
    int on = S.kb_row == KB_SPECIAL_ROW && S.kb_col == i;
    uint32_t c = i == 3 ? 0x2f9e5a : (i == 0 && S.kb_shift ? S.th->accent2 : 0x1c2433);
    fill_round(x, y, widths[i], 64, 14, on ? S.th->accent : c, 255);
    draw_text(S.f26, KB_SPECIAL[i], x + widths[i] / 2, y + 18, on ? 0x0a0a12 : 0xffffff, 1, 0);
    x += widths[i] + gap;
  }
}

static void draw_toast(void) {
  if (!S.toast[0] || SDL_GetTicks() > S.toast_until) return;
  int w = text_w(S.f26, S.toast);
  int cx = W / 2;
  int x = cx - w / 2 - 34;
  fill_round(x, 120, w + 68, 64, 32, 0x0d111c, 235);
  outline_round(x, 120, w + 68, 64, 32, 2, S.th->accent, 200);
  draw_text(S.f26, S.toast, cx, 137, 0xffffff, 1, 0);
}

/* Theme de l'image en cours : couleurs du jeu choisi si « couleurs auto » */
static uint32_t mix_color(uint32_t c, uint32_t t, float k) {
  uint32_t out = 0;
  for (int sh = 0; sh <= 16; sh += 8) {
    int a = (c >> sh) & 255, b = (t >> sh) & 255, v = a + (int)((b - a) * k);
    if (abs(b - v) < 3) v = b;
    out |= (uint32_t)v << sh;
  }
  return out;
}

static Theme *cur_theme(void);
static void frame_theme(Entry *e) {
  {                                              /* section de console : son propre style */
    Theme *w = cur_theme();
    if (S.base != w) { S.base = w; theme_changed(); }
  }
  S.fth = *S.base;
  uint32_t ta = S.base->accent, ta2 = S.base->accent2;
  if (S.base->auto_color && e && e->app->kind != KIND_SYSTEM) {
    cover(e->app);
    if (e->app->has_vibe) { ta = e->app->vibe; ta2 = e->app->vibe2; }
  }
  if (!S.base->auto_color || (!S.acc_now && !S.acc2_now)) { S.acc_now = ta; S.acc2_now = ta2; }
  else if (S.lite) {                             /* PS5 : changement net une fois la selection posee */
    if (SDL_GetTicks() - S.sel_since > 150) { S.acc_now = ta; S.acc2_now = ta2; }
  } else {
    S.acc_now = mix_color(S.acc_now, ta, ease(0.08f));
    S.acc2_now = mix_color(S.acc2_now, ta2, ease(0.08f));
  }
  S.fth.accent = S.acc_now;
  S.fth.accent2 = S.acc2_now;
  S.th = &S.fth;
}

/* Intro au demarrage : le logo s'allume lettre par lettre */
static void draw_boot(void) {
  if (S.boot_done) return;
  Uint32 el = SDL_GetTicks() - S.boot_t0;
  if (el > 1700) { S.boot_done = 1; return; }
  int a = el < 1150 ? 255 : (int)(255 * (1 - (el - 1150) / 550.0f));
  set_color(0x030408, a);
  SDL_Rect full = { 0, 0, W, H };
  SDL_RenderFillRect(S.r, &full);
  const char *word = "LAUNCHER";
  int ww = text_w(S.fbig, word), w5 = text_w(S.fbig, "5"), x = (W - ww - w5 - 16) / 2, y = H / 2 - 90;
  if (!S.lite) glow(W / 2, H / 2 - 20, 520, S.th->accent, (int)(a * 0.45f));
  char one[2] = { 0, 0 };
  for (int i = 0; word[i]; i++) {
    one[0] = word[i];
    int t = (int)el - i * 55, la = t <= 0 ? 0 : t > 200 ? a : a * t / 200;
    if (la > 0) draw_text_a(S.fbig, one, x, y + (t < 200 ? (200 - t) / 8 : 0), 0xffffff, 0, 0, la);
    x += text_w(S.fbig, one);
  }
  int t5 = (int)el - 560;
  if (t5 > 0) {
    int a5 = t5 > 160 ? a : a * t5 / 160;
    if (!S.lite) glow(x + 16 + w5 / 2, y + 70, 160, S.th->accent, a5 / 2);
    draw_text_a(S.fbig, "5", x + 16, y, S.th->accent, 0, 0, a5);
  }
  int lw = el < 700 ? 0 : el > 1000 ? 420 : (int)(420 * (el - 700) / 300.0f);
  fill_round(W / 2 - lw / 2, y + 160, lw, 6, 3, S.th->accent2, a);
  draw_text_a(S.f26, "by " L5_AUTHOR, W / 2, y + 190, 0x9aa4b5, 1, 0, el > 900 ? a : 0);
}

/* Economiseur d'ecran : tes jaquettes en diaporama */
static void draw_saver_covers(void) {           /* secours : pas d'image dans fonds/ */
  Uint32 now = SDL_GetTicks();
  if (!S.saver_t || now - S.saver_t > 7000) {
    int cand[256], n = 0;
    for (int i = 0; i < S.menu.napps && n < 256; i++)
      if (S.menu.apps[i].kind != KIND_SYSTEM && S.menu.apps[i].icon[0]) cand[n++] = i;
    if (!n) { S.saver_on = 0; return; }
    int pick = cand[rand() % n];
    if (n > 1) while (pick == S.saver_idx) pick = cand[rand() % n];
    S.saver_idx = pick;
    S.saver_t = now;
  }
  float k = (now - S.saver_t) / 7000.0f, fade = k < 0.14f ? k / 0.14f : k > 0.9f ? (1 - k) / 0.1f : 1;
  SDL_SetRenderDrawColor(S.r, 0, 0, 0, 255);
  SDL_RenderClear(S.r);
  App *a = &S.menu.apps[S.saver_idx];
  SDL_Texture *bg = blurred(a);
  if (bg) {
    SDL_SetTextureAlphaMod(bg, (Uint8)(180 * fade));
    SDL_Rect full = { -60 - (int)(40 * k), -40, W + 140, H + 80 };
    SDL_RenderCopy(S.r, bg, NULL, &full);
  }
  SDL_SetTextureAlphaMod(S.shade_left, 255);
  SDL_Rect left = { 0, 0, W * 3 / 4, H };
  SDL_RenderCopy(S.r, S.shade_left, NULL, &left);
  SDL_Texture *t = tile_tex(a, FLOW, TH(FLOW));
  if (t) {
    SDL_SetTextureAlphaMod(t, (Uint8)(255 * fade));
    SDL_Rect d = { 200 + (int)(50 * k), (H - TH(FLOW)) / 2, FLOW, TH(FLOW) };
    SDL_RenderCopy(S.r, t, NULL, &d);
    SDL_SetTextureAlphaMod(t, 255);
  }
  int al = (int)(255 * fade);
  draw_text_a(S.f48, menu_display_name(&S.menu, a), 700, H / 2 - 70, 0xffffff, 0, 1100, al);
  Stat *st = menu_stat(&S.menu, a->id, 0);
  if (st && st->playtime > 0) {
    char pt[48];
    playtime_str(st->playtime, pt, sizeof pt);
    draw_text_a(S.f26, pt, 702, H / 2 + 10, S.th->accent, 0, 0, al);
  }
  time_t tnow = time(NULL);
  char clk[16];
  strftime(clk, sizeof clk, S.th->clock == CLOCK_12 ? "%I:%M" : "%H:%M", localtime(&tnow));
  draw_text_a(S.fbig, clk, W - CAR_X, H - 230, 0xffffff, 2, 0, 200);
  draw_text_a(S.f22, "Appuie sur une touche pour revenir", W - CAR_X, H - 80, 0x9aa4b5, 2, 0, 160);
  draw_particles(S.lite);
}

/* Economiseur d'ecran : diaporama des fonds des consoles (et mes-fonds/), lent zoom
   et fondu enchaine, horloge par-dessus. */
static void scan_media_files(void);
static SDL_Texture *SV[2];                       /* image affichee, image precedente (fondu) */
static int sv_wall = -1;
static Uint32 sv_start[2];                       /* debut d'affichage de chaque image */
static int sv_side[2] = { 1, -1 };               /* sens de glissement de chaque image (garde au fondu) */

/* image suivante decodee en arriere-plan pendant que la precedente glisse :
   le decodage d'un JPEG plein ecran bloquait l'affichage (saut de l'image). */
static SDL_atomic_t sv_busy;                     /* 1 : decodage en cours */
static SDL_Surface *sv_surf;                     /* resultat, pris par le fil principal */
static int sv_next = -1;
static char sv_path[PATH_LEN];

static int sv_loader(void *arg) {
  (void)arg;
  SDL_Surface *raw = IMG_Load(sv_path);           /* decodage + conversion au format de la texture, hors affichage */
  sv_surf = raw ? SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0) : NULL;
  if (raw) SDL_FreeSurface(raw);
  SDL_AtomicSet(&sv_busy, 0);
  return 0;
}

static void saver_preload(void) {                /* choisit et decode l'image d'apres */
  if (SDL_AtomicGet(&sv_busy) || sv_surf || S.nwalls < 1) return;
  int pick = rand() % S.nwalls;
  if (S.nwalls > 1) while (pick == sv_wall) pick = rand() % S.nwalls;
  snprintf(sv_path, sizeof sv_path, "%s/%s", plat_data_dir(), S.walls[pick]);
  sv_next = pick;
  SDL_AtomicSet(&sv_busy, 1);
  SDL_Thread *t = SDL_CreateThread(sv_loader, "l5saver", NULL);
  if (t) SDL_DetachThread(t);
  else { sv_surf = IMG_Load(sv_path); SDL_AtomicSet(&sv_busy, 0); }
}

static void saver_free(void) {
  for (int i = 0; i < 2; i++) if (SV[i]) { SDL_DestroyTexture(SV[i]); SV[i] = NULL; }
  sv_wall = -1;
  if (!SDL_AtomicGet(&sv_busy) && sv_surf) { SDL_FreeSurface(sv_surf); sv_surf = NULL; }
}

/* image recadree, plus large que l'ecran, preparee une fois : ensuite elle glisse
   sans etre redimensionnee. Environ un pixel par image : un mouvement continu
   (plus lent, elle avancerait par a-coups d'un pixel de temps en temps). */
#define SV_W (W + 640)
#define SV_H H
static SDL_Texture *saver_prep(SDL_Texture *t) {
  int tw, th;
  SDL_QueryTexture(t, NULL, NULL, &tw, &th);
  SDL_Rect src = { 0, 0, tw, th };
  if ((long)tw * SV_H > (long)th * SV_W) { src.w = (int)((long)th * SV_W / SV_H); src.x = (tw - src.w) / 2; }
  else { src.h = (int)((long)tw * SV_H / SV_W); src.y = (th - src.h) / 2; }
  SDL_Texture *b = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, SV_W, SV_H);
  if (!b) return t;
  SDL_Texture *prev_rt = SDL_GetRenderTarget(S.r);
  SDL_SetRenderTarget(S.r, b);
  SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
  SDL_RenderCopy(S.r, t, &src, NULL);
  SDL_SetTextureAlphaMod(S.shade_bottom, 255);              /* bas assombri sous l'horloge, inclus une fois */
  SDL_Rect sh = { 0, H + (SV_H - H) / 2 - 420, SV_W, 420 };
  SDL_RenderCopy(S.r, S.shade_bottom, NULL, &sh);
  SDL_SetRenderTarget(S.r, prev_rt);
  SDL_DestroyTexture(t);
  SDL_SetTextureBlendMode(b, SDL_BLENDMODE_BLEND);
  return b;
}

static void draw_saver(void) {
  enum { SHOW = 9000, FADE = 1600 };
  Uint32 now = SDL_GetTicks();
  if (!S.saver_t) scan_media_files();            /* images ajoutees depuis la derniere fois */
  if (!S.nwalls) { draw_saver_covers(); return; }
  if (!S.saver_t && !SDL_AtomicGet(&sv_busy) && !sv_surf) {   /* premiere image : chargee tout de suite */
    int pick = rand() % S.nwalls;
    snprintf(sv_path, sizeof sv_path, "%s/%s", plat_data_dir(), S.walls[pick]);
    sv_surf = IMG_Load(sv_path);
    sv_next = pick;
  }
  /* changement d'image seulement quand la suivante est deja decodee */
  if ((!S.saver_t || now - S.saver_t > SHOW) && !SDL_AtomicGet(&sv_busy) && sv_surf) {
    Uint64 c0 = SDL_GetPerformanceCounter();
    SDL_Texture *t = SDL_CreateTextureFromSurface(S.r, sv_surf);
    SDL_FreeSurface(sv_surf);
    Uint64 c1 = SDL_GetPerformanceCounter();
    sv_surf = NULL;
    if (sv_next >= S.nwalls) sv_next = -1;       /* liste changee entre-temps */
    if (t) t = saver_prep(t);
    {
      double f = 1000.0 / SDL_GetPerformanceFrequency(), up = (c1 - c0) * f, pr = (SDL_GetPerformanceCounter() - c1) * f;
      if (up + pr > 40) plat_log("economiseur : image suivante %.1f ms (envoi %.1f, cadrage %.1f)", up + pr, up, pr);
    }
    if (t && sv_next >= 0) {
      if (SV[1]) SDL_DestroyTexture(SV[1]);
      SV[1] = SV[0]; SV[0] = t; sv_wall = sv_next;
      sv_start[1] = sv_start[0]; sv_start[0] = now;
      sv_side[1] = sv_side[0]; sv_side[0] = -sv_side[1];   /* une image sur deux dans l'autre sens */
    } else if (t) SDL_DestroyTexture(t);
    S.saver_t = now;
  }
  if (S.saver_t && now - S.saver_t > FADE) saver_preload();   /* la suivante se prepare en douce */
  if (!S.saver_t) S.saver_t = now;               /* image illisible : on reessaie plus tard */
  if (!SV[0]) { draw_saver_covers(); return; }
  Uint32 el = now - S.saver_t;
  SDL_SetRenderDrawColor(S.r, 0, 0, 0, 255);
  SDL_RenderClear(S.r);
  for (int i = 1; i >= 0; i--) {
    SDL_Texture *t = SV[i];
    if (!t || (i && el >= FADE)) continue;
    float pan = (float)(now - sv_start[i]) / (SHOW + FADE);   /* 0..1 sur toute sa duree d'affichage */
    if (pan > 1) pan = 1;
    int side = sv_side[i];
    /* position en virgule : glissement continu au sous-pixel (pas d'a-coups en 4K) */
    SDL_FRect d = { -(float)(SV_W - W) * (side > 0 ? pan : 1 - pan), -(float)(SV_H - H) / 2, (float)SV_W, (float)SV_H };
    int a = i ? 255 : el < FADE ? (int)(255 * el / FADE) : 255;
    SDL_SetTextureBlendMode(t, a < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetTextureAlphaMod(t, (Uint8)a);
    SDL_RenderCopyF(S.r, t, NULL, &d);
    SDL_SetTextureAlphaMod(t, 255);
  }
  /* horloge et date */
  time_t tnow = time(NULL);
  struct tm *tm = localtime(&tnow);
  char clk[16], day[64];
  strftime(clk, sizeof clk, S.th->clock == CLOCK_12 ? "%I:%M" : "%H:%M", tm);
  static const char *JOURS_L[7] = { "dim.", "lun.", "mar.", "mer.", "jeu.", "ven.", "sam." };
  snprintf(day, sizeof day, "%s %d/%02d", tr(JOURS_L[tm->tm_wday]), tm->tm_mday, tm->tm_mon + 1);
  draw_text_a(S.fbig, clk, W - CAR_X, H - 330, 0xffffff, 2, 0, 235);
  draw_text_a(S.f36, day, W - CAR_X - 4, H - 150, 0xdfe5ee, 2, 0, 225);
  draw_text_a(S.f22, "Appuie sur une touche pour revenir", W - CAR_X - 4, H - 90, 0x9aa4b5, 2, 0, 160);
  draw_particles(S.lite);
}

static void draw_letter(void) {
  if (!S.letter[0] || SDL_GetTicks() > S.letter_until) return;
  int a = (int)(255 * fminf(1.0f, (S.letter_until - SDL_GetTicks()) / 250.0f));
  fill_round(W / 2 - 110, H / 2 - 150, 220, 220, 40, 0x000000, a * 200 / 255);
  outline_round(W / 2 - 110, H / 2 - 150, 220, 220, 40, 3, S.th->accent, a);
  draw_text_a(S.fbig, S.letter, W / 2, H / 2 - 120, 0xffffff, 1, 0, a);
}

/* tuile ouverte alors que launcher5.elf n'a pas ete lance (pas de droits, rien a afficher) */
static void draw_no_bootstrap(void) {
  SDL_SetRenderDrawColor(S.r, 8, 10, 18, 255);
  SDL_RenderClear(S.r);
  int w = 1240, h = 420, x = (W - w) / 2, y = (H - h) / 2;
  fill_round(x, y, w, h, 28, 0x141a2a, 245);
  draw_text(S.f48, tr("Launcher5 n'est pas démarré"), W / 2, y + 50, 0xffffff, 1, w - 80);
  draw_text(S.f22, tr("Envoie launcher5.elf à ton chargeur ELF (port 9021), puis rouvre cette tuile."), W / 2, y + 150, 0xdfe5ee, 1, w - 80);
  draw_text(S.f22, tr("Pour qu'il démarre tout seul : ajoute-le au démarrage de Payload Manager."), W / 2, y + 200, 0xc0c8d4, 1, w - 80);
  draw_text(S.f22, tr("✕  Quitter"), W / 2, y + h - 80, S.th ? S.th->accent : 0x00e5ff, 1, w - 80);
}

static void draw(void) {
  if (S.no_bootstrap) { draw_no_bootstrap(); present(); return; }
  WHERE("dessin : preparation");
  frame_theme(selected());
  check_tile_shape();
  update_sections();
  mods_tick();                                   /* Mods : fin de telechargement, jeu a lancer */
  static int opened, want_resume;                /* a l'ouverture : premiere section dans l'ordre */
  if (!opened || !S.sec_has[S.sec]) {
    if (!opened) want_resume = 1;
    opened = 1;
    int k = 0;
    while (k < SEC_COUNT - 1 && !S.sec_has[SEC_ORDER[k]]) k++;
    S.sec = SEC_ORDER[k];
    if (want_resume) {                           /* ... ou celle du dernier jeu lance, pret a reprendre */
      App *r = resume_app();
      int s = !r ? -1 : r->forced != CAT_AUTO ? cat_sec(r->forced) : r->kind == KIND_PS5 ? SEC_PS5 : r->kind == KIND_PS4 ? SEC_PS4
            : r->kind == KIND_HOMEBREW ? SEC_HB : r->kind == KIND_MEDIA ? SEC_MEDIA
            : r->kind == KIND_SWITCH ? SEC_NX : r->kind == KIND_SWITCH2 ? SEC_NX2 : r->kind == KIND_PS2 ? SEC_PS2 : r->kind == KIND_WII ? SEC_WII : r->kind == KIND_X360 ? SEC_X360
            : r->kind == KIND_WIIU ? SEC_WIIU : r->kind == KIND_N3DS ? SEC_N3DS : r->kind == KIND_NDS ? SEC_NDS : -1;
      if (s >= 0 && S.sec_has[s]) S.sec = s; else want_resume = 0;
    }
  }
  build_entries();
  if (!SEC_TOOL(S.sec)) last_play_sec = S.sec;
  {                                              /* premiere visite des Payloads : l'aide s'ouvre une fois */
    static int seen = -1;
    char mk[PATH_LEN];
    snprintf(mk, sizeof mk, "%s/cache/help_payloads_seen", plat_data_dir());
    if (seen < 0) seen = !access(mk, F_OK);
    if (!seen && S.sec == SEC_PAYLOAD && S.mode == MODE_BROWSE && !S.launching) {
      seen = 1;
      FILE *hf = fopen(mk, "w");
      if (hf) { fputs("1\n", hf); fclose(hf); }
      open_help(1);
    }
  }
  if (want_resume) {
    want_resume = 0;
    App *r = resume_app();
    for (int i = 0; i < S.nentries; i++)
      if (S.entries[i].app == r) { *cur_sel() = i; S.scroll = (float)i; break; }
  }
  clamp_sel();
  Entry *e = selected();
  int key = (S.sec << 20) ^ *cur_sel();
  if (key != S.last_sel_key) { S.last_sel_key = key; S.hero_anim = 0; S.sel_since = SDL_GetTicks(); }
  frame_theme(e);

  if (S.saver_on) {
    draw_saver();
    if (S.saver_on) { present(); return; }
  }
  if (S.launching && SDL_GetTicks() - S.launch_t > 400) {
    draw_launching();
    draw_toast();
    present();
    return;
  }
  /* panneau ouvert : l'ecran de base glisse a droite et se reduit pour rester lisible en entier */
  nav_t += ((nav_on && S.mode == MODE_BROWSE ? 1.0f : 0.0f) - nav_t) * ease(0.25f);
  if (nav_t < 0.002f) nav_t = 0;
  {                                              /* section de console : le menu de cette console */
    int cs = console_style();
    if (cs) {
      if (nav_t > 0) cs_full(cs_base(cs));     /* autour de l'ecran reduit */
      int tdx, tdy;
      tr_offset(&tdx, &tdy);
      zoom_begin(tdx, tdy);
      draw_console(cs, e);
      zoom_end();
      goto overlays;
    }
  }
  if (SEC_TOOL(S.sec)) draw_tools_bg();          /* menu Reglages : a part des jeux */
  else { draw_background(e); draw_fx(); }
  zoom_begin(0, 0);
  draw_topbar();
  {
    int tdx, tdy;
    if (tr_offset(&tdx, &tdy)) { zoom_end(); zoom_begin(tdx, tdy); }
    if (S.sec == SEC_MODS) draw_mods();
    else switch (view_now()) {
    case VIEW_GRID: if (S.sec == SEC_SYS) draw_settings(); else draw_grid(); break;
    case VIEW_CLASSIC: if (S.sec == SEC_SYS) draw_settings(); else { draw_hero(e); draw_carousel(); } break;
    case VIEW_FAN: if (S.sec == SEC_SYS) draw_settings(); else { draw_fan(); draw_flow_info(e); } break;
    default: if (S.sec == SEC_SYS) draw_settings(); else { draw_flow(); draw_flow_info(e); } break;
    }
    zoom_end();
    zoom_begin(0, 0);
  }
  draw_footer();
  zoom_end();
  if (SEC_TOOL(S.sec)) draw_tools_side();        /* menu Reglages : sa liste, a gauche */
overlays:
  if (search_q[0] && !SEC_TOOL(S.sec)) {
    char fl[200];
    snprintf(fl, sizeof fl, tr("« %s »  ·  ○ effacer"), search_q);
    int fw = text_w(S.f22, fl) + 34, fx = W - 96 - fw, fy = H - 124;
    fill_round(fx, fy, fw, 38, 19, S.th->accent, 235);
    draw_text(S.f22, fl, fx + 17, fy + 6, 0x0a0a12, 0, 0);
  }
  if (S.mode == MODE_CONTEXT) draw_list_panel(S.ctx_title, S.nchoices, choice_label, S.csel, NULL);
  if (S.mode == MODE_INFO) draw_info();
  if (S.mode == MODE_HELP) draw_help();
  if (S.mode == MODE_PLDMGR) draw_pm();
  if (S.mode == MODE_CATALOG) draw_catalog();
  if (S.mode == MODE_KEYBOARD) draw_keyboard();
  draw_nav();
  draw_launching();
  draw_letter();
  draw_toast();
  draw_boot();
  present();
}

/* ------------------------------------------------------------------ */
/* Actions                                                             */
/* ------------------------------------------------------------------ */
static void add_choice(const char *label, int action) {
  if (S.nchoices >= 32) return;
  snprintf(S.choices[S.nchoices].label, sizeof S.choices[0].label, "%s", label);
  S.choices[S.nchoices++].action = action;
}



/* ------------------------------------------------------------------ */
/* Aide : commandes de la manette (Parametres) et payloads (section)   */
/* La manette est un schema simple dessine ici, pas une image.         */
/* ------------------------------------------------------------------ */
static int help_kind;                            /* 0 : manette, 1 : payloads */

static void open_help(int kind) { help_kind = kind; S.mode = MODE_HELP; }

static void pad_button(int cx, int cy, int r, const char *g, uint32_t c) {
  fill_round(cx - r, cy - r, r * 2, r * 2, r, 0x1b2130, 255);
  outline_round(cx - r, cy - r, r * 2, r * 2, r, 2, c, 230);
  draw_text(S.f22, g, cx, cy - 14, c, 1, 0);
}

static void draw_pad(int x, int y) {            /* manette schematique : 560 x 330 */
  uint32_t body = 0x262d3d, edge = 0x4a5468, ac = S.th->accent;
  fill_round(x + 60, y + 40, 440, 200, 90, body, 255);       /* corps */
  fill_round(x, y + 110, 190, 220, 95, body, 255);           /* poignees */
  fill_round(x + 370, y + 110, 190, 220, 95, body, 255);
  outline_round(x + 60, y + 40, 440, 200, 90, 2, edge, 255);
  fill_round(x + 95, y, 120, 26, 12, body, 255);             /* L1 / R1 */
  fill_round(x + 345, y, 120, 26, 12, body, 255);
  draw_text(S.f22, "L1", x + 155, y + 1, 0xffffff, 1, 0);
  draw_text(S.f22, "R1", x + 405, y + 1, 0xffffff, 1, 0);
  draw_text(S.f22, "L2", x + 155, y - 34, 0x9aa4b5, 1, 0);
  draw_text(S.f22, "R2", x + 405, y - 34, 0x9aa4b5, 1, 0);
  fill_round(x + 205, y + 62, 150, 80, 14, 0x1b2130, 255);   /* pave tactile */
  outline_round(x + 205, y + 62, 150, 80, 14, 2, edge, 255);
  draw_text(S.f22, "TOUCH", x + 280, y + 88, 0x9aa4b5, 1, 0);
  fill_round(x + 368, y + 62, 34, 14, 7, edge, 255);         /* OPTIONS */
  draw_text(S.f22, "OPTIONS", x + 385, y + 36, 0x9aa4b5, 1, 0);
  int dx = x + 140, dy = y + 130;                            /* croix */
  fill_round(dx - 14, dy - 44, 28, 88, 6, 0x1b2130, 255);
  fill_round(dx - 44, dy - 14, 88, 28, 6, 0x1b2130, 255);
  int fx = x + 420, fy = y + 130;                            /* boutons d'action */
  pad_button(fx, fy - 40, 22, "△", ac);
  pad_button(fx - 40, fy, 22, "□", ac);
  pad_button(fx + 40, fy, 22, "○", ac);
  pad_button(fx, fy + 40, 22, "✕", ac);
  pad_button(x + 210, y + 210, 30, "L3", 0x9aa4b5);          /* sticks */
  pad_button(x + 350, y + 210, 30, "R3", 0x9aa4b5);
  fill_round(x + 266, y + 156, 28, 28, 14, 0x1b2130, 255);   /* PS */
  draw_text(S.f22, "PS", x + 280, y + 158, 0x9aa4b5, 1, 0);
}

static void draw_help(void) {
  int px = 90, py = 60, pw = W - 180, ph = H - 120;
  glass_panel(px, py, pw, ph);
  draw_text(S.f22, "○  Fermer", px + 52, py + ph - 56, 0x9aa4b5, 0, 0);
  if (help_kind == 1)
    draw_text(S.f22, "Retrouve cette aide : △ sur un payload, ou Réglages › Payloads", px + pw - 52, py + ph - 56, 0x9aa4b5, 2, 0);
  if (help_kind == 0) {
    static const char *const K[][2] = {
      { "✕", "Jouer · envoyer · ouvrir" },
      { "○", "Retour · effacer la recherche" },
      { "△", "Options : infos, favoris, catégorie…" },
      { "L1 / R1", "Changer de section" },
      { "L2 / R2", "Saut par lettre" },
      { "L3 / R3", "Rechercher" },
      { "Pavé tactile", "Défilement : menu de la console, Cover Flow, Grille…" },
      { "OPTIONS", "Panneau : sections, réglages, alimentation" },
      { "Croix", "Naviguer" },
      { "PS", "Menu de la PS5" },
    };
    draw_text(S.f48, "Commandes de la manette", px + 50, py + 34, 0xffffff, 0, pw - 100);
    draw_pad(px + 70, py + 220);
    int lx = px + 720, ly = py + 140;
    for (size_t i = 0; i < sizeof K / sizeof K[0]; i++) {
      int y = ly + (int)i * 62;
      fill_round(lx, y, 190, 46, 23, 0x1b2130, 255);
      draw_text(S.f26, tr(K[i][0]), lx + 95, y + 8, S.th->accent, 1, 180);
      draw_text(S.f26, tr(K[i][1]), lx + 214, y + 8, 0xffffff, 0, px + pw - lx - 260);
    }
    return;
  }
  static const char *const STEP[][2] = {
    { "Ajouter des payloads", "Réglages › Payloads › Catalogue de payloads, ou copie tes .elf dans /data/payloads (FTP). Une image du même nom devient son icône." },
    { "Les lancer à chaque allumage", "C'est Payload Manager qui s'en charge : kstuff, ShadowMount et les autres, dans sa liste de démarrage." },
    { "Launcher5 au démarrage", "Ajoute le dépôt Launcher5 dans Payload Manager (Réglages › Payloads), puis mets Launcher5 dans sa liste de démarrage." },
    { "kstuff, Byepervisor, HEN  ⚠", "Seulement au démarrage, depuis Payload Manager : un second envoi pendant que tu joues peut planter la console." },
    { "Les autres payloads", "✕ pour les envoyer quand tu veux (FTP, outils…). « ● ACTIF » quand le service tourne." },
    { "Mises à jour", "Le catalogue affiche « Mise à jour ». Pour Launcher5 : Réglages › Mises à jour demande à Payload Manager." },
  };
  draw_text(S.f48, "Payloads", px + 50, py + 34, 0xffffff, 0, pw - 100);
  for (size_t i = 0; i < sizeof STEP / sizeof STEP[0]; i++) {
    int step = (ph - 230) / (int)(sizeof STEP / sizeof STEP[0]);   /* tout tient au-dessus du bas */
    if (step > 118) step = 118;
    int y = py + 130 + (int)i * step, x = px + 60;
    char n[8];
    snprintf(n, sizeof n, "%d", (int)i + 1);
    fill_round(x, y, 56, 56, 28, S.th->accent, 255);
    draw_text(S.f30, n, x + 28, y + 10, 0x0a0a12, 1, 0);
    draw_text(S.f30, tr(STEP[i][0]), x + 84, y + 2, 0xffffff, 0, pw - 200);
    draw_text(S.f22, tr(STEP[i][1]), x + 84, y + 46, 0xc9d1dc, 0, pw - 200);
  }
}

/* ------------------------------------------------------------------ */
/* Fiche du jeu (△ › Infos) : temps de jeu, sessions, taille, tags      */
/* ------------------------------------------------------------------ */
static App *info_app;
static SDL_atomic_t info_gen;                    /* fiche en cours (le calcul de taille s'y rapporte) */
static volatile long long info_bytes;
static volatile int info_bytes_gen = -1;
typedef struct { char path[PATH_LEN]; int gen; } SizeJob;

static long long dir_size(const char *p, int depth) {
  struct stat sb;
  if (lstat(p, &sb)) return 0;
  if (!S_ISDIR(sb.st_mode)) return (long long)sb.st_size;
  if (depth > 12) return 0;
  DIR *d = opendir(p);
  if (!d) return 0;
  long long t = 0;
  struct dirent *de;
  char sub[PATH_LEN];
  while ((de = readdir(d))) {
    if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
    snprintf(sub, sizeof sub, "%s/%s", p, de->d_name);
    t += dir_size(sub, depth + 1);
  }
  closedir(d);
  return t;
}

static int size_thread(void *u) {                /* taille calculee a part : l'ecran reste fluide */
  SizeJob *j = u;
  long long b = dir_size(j->path, 0);
  if (SDL_AtomicGet(&info_gen) == j->gen) { info_bytes = b; info_bytes_gen = j->gen; }
  free(j);
  return 0;
}

static void open_info(App *a) {
  info_app = a;
  int g = SDL_AtomicAdd(&info_gen, 1) + 1;
  info_bytes_gen = -1;
  char dir[PATH_LEN];
  app_dir(a, dir, sizeof dir);
  if (dir[0]) {
    SizeJob *j = malloc(sizeof *j);
    if (j) {
      snprintf(j->path, sizeof j->path, "%s", dir);
      j->gen = g;
      SDL_Thread *t = SDL_CreateThread(size_thread, "l5size", j);
      if (t) SDL_DetachThread(t); else free(j);
    }
  } else info_bytes_gen = g, info_bytes = 0;
  S.mode = MODE_INFO;
}

static void draw_info(void) {
  App *a = info_app;
  if (!a) return;
  int pw = 1300, ph = 760, px = (W - pw) / 2, py = (H - ph) / 2;
  glass_panel(px, py, pw, ph);
  int cw = 340, ch = TH(cw), cx = px + 60, cy = py + 70;
  if (ch > ph - 140) { ch = ph - 140; cw = BOXES ? ch * 2 / 3 : ch; }
  SDL_Texture *t = tile_tex(a, FLOW, TH(FLOW));
  if (t) { SDL_Rect d = { cx, cy, cw, ch }; SDL_RenderCopy(S.r, t, NULL, &d); }
  int tx = cx + cw + 60, tw = px + pw - 60 - tx, y = py + 60;
  draw_text(S.f48, menu_display_name(&S.menu, a), tx, y, 0xffffff, 0, tw);
  y += 84;
  const char *kind = KIND_LABEL[a->kind];
  int kw = text_w(S.f22, kind);
  fill_round(tx, y, kw + 30, 36, 18, S.th->accent, 230);
  draw_text(S.f22, kind, tx + 15, y + 5, 0x0a0a12, 0, 0);
  char fb[48];
  fresh_pill(fresh_tag(&(Entry){ a }, fb, sizeof fb), tx + kw + 42, y, 36, 255);
  y += 66;

  Stat *st = menu_stat(&S.menu, a->id, 0);
  char v[7][96];
  const PayInfo *pi = pay_info(a);
  int pay = a->kind == KIND_PAYLOAD;
  if (pay) snprintf(v[0], 96, "%s", a->cat[0] ? a->cat : pi ? tr(pi->cat) : tr("Payload ELF"));
  else if (st && st->playtime > 0) playtime_str(st->playtime, v[0], 96); else snprintf(v[0], 96, "—");
  if (st && st->last) ago(st->last, v[1], 96); else snprintf(v[1], 96, "%s", tr("Jamais"));
  snprintf(v[2], 96, "%d", st ? st->launches : 0);
  if (info_bytes_gen != SDL_AtomicGet(&info_gen)) snprintf(v[3], 96, "%s", tr("Calcul…"));
  else if (info_bytes <= 0) snprintf(v[3], 96, "—");
  else if (info_bytes >= 1024LL * 1024 * 1024) snprintf(v[3], 96, tr("%.1f Go"), info_bytes / (1024.0 * 1024 * 1024));
  else snprintf(v[3], 96, tr("%.0f Mo"), info_bytes / (1024.0 * 1024) < 1 ? 1.0 : info_bytes / (1024.0 * 1024));
  time_t it = app_installed(a);
  if (it) ago(it, v[4], 96); else snprintf(v[4], 96, "—");
  v[5][0] = 0;
  for (int f = FIL_NEW; f < FIL_COUNT; f++)
    if (app_tag(a, f)) {
      if (v[5][0]) strncat(v[5], "  ·  ", 95 - strlen(v[5]));
      strncat(v[5], tr(FILTER_NAMES[f]), 95 - strlen(v[5]));
    }
  if (!v[5][0]) snprintf(v[5], 96, "—");
  snprintf(v[6], 96, "%s", a->id);
  if (pay) {
    const char *desc = a->desc[0] ? a->desc : pi ? tr(pi->desc) : "—";
    if (pi && pi->probe) snprintf(v[5], 96, tr("%s  ·  port %d  ·  %s"), desc, pi->port, tr(pay_active(a) ? "actif" : "inactif"));
    else if (pi && pi->port) snprintf(v[5], 96, tr("%s  ·  port %d"), desc, pi->port);
    else snprintf(v[5], 96, "%s", desc);
    snprintf(v[4], 96, "%s", a->ver[0] ? a->ver : "—");
    snprintf(v[6], 96, "%s", a->path);
  }
  static const char *const KEYS_G[7] = { "Temps de jeu", "Dernière session", "Lancements", "Taille", "Installé", "Tags", "Identifiant" };
  static const char *const KEYS_P[7] = { "Catégorie", "Dernier envoi", "Envois", "Taille", "Version", "Description", "Fichier" };
  const char *const *KEYS = pay ? KEYS_P : KEYS_G;
  for (int i = 0; i < 7; i++) {
    int col = i % 2, row = i / 2, x = tx + col * (tw / 2), yy = y + row * 84;
    if (i == 5) { x = tx; yy = y + 3 * 84; }   /* tags : toute la largeur */
    if (i == 6) { x = tx; yy = y + 4 * 84; }
    draw_text(S.f22, KEYS[i], x, yy, 0x9aa4b5, 0, tw / 2 - 20);
    draw_text(S.f30, v[i], x, yy + 30, i == 6 ? 0x9aa4b5 : 0xffffff, 0, i >= 5 ? tw : tw / 2 - 20);
  }
  draw_text(S.f22, a->kind == KIND_PAYLOAD ? "✕  Envoyer      ○  Fermer" : "✕  Jouer      ○  Fermer", tx, py + ph - 64, 0x9aa4b5, 0, 0);
}

static void open_context(void) {
  Entry *e = selected();
  S.nchoices = 0; S.csel = 0;
  if (e) {
    snprintf(S.ctx_title, sizeof S.ctx_title, "%s", menu_display_name(&S.menu, e->app));
    add_choice(e->app->kind == KIND_PAYLOAD ? "Envoyer" : "Jouer", ACT_LAUNCH);
    if (e->app->kind != KIND_SYSTEM) add_choice("Infos", ACT_INFO);
    add_choice("Renommer", ACT_RENAME);
    if (strcmp(menu_display_name(&S.menu, e->app), e->app->title)) add_choice("Remettre le nom d'origine", ACT_RESET_NAME);
    if (e->app->kind != KIND_SYSTEM) {
      int fav = menu_is_fav(&S.menu, e->app->id);
      add_choice(fav ? "★ Retirer des favoris" : "★ Ajouter aux favoris", fav ? ACT_UNFAV : ACT_FAV);
      if (e->app->kind != KIND_PAYLOAD) add_choice("Changer de catégorie…", ACT_CATEGORY);
    }
    if (e->app->kind == KIND_PAYLOAD) add_choice("Aide : payloads", ACT_HELP_PAY);
  } else {
    snprintf(S.ctx_title, sizeof S.ctx_title, "Options");
  }
  if (S.sec >= SEC_USER) {
    add_choice("Renommer cette catégorie", ACT_RENCAT);
    add_choice("Supprimer cette catégorie (garde ses jeux)", ACT_DELCAT);
  }
  if (S.sec != SEC_PAYLOAD) add_choice("+ Nouvelle catégorie…", ACT_NEWCAT);
  add_choice("Rechercher…", ACT_SEARCH);
  if (S.sec == SEC_PAYLOAD) add_choice("Catalogue de payloads…", ACT_CATALOG);
  S.mode = MODE_CONTEXT;
}

/* △ › Changer de catégorie : le jeu ou l'application passe dans la section choisie */
static char cat_id[ID_LEN];
static void open_category(App *a) {
  snprintf(cat_id, sizeof cat_id, "%s", a->id);
  S.nchoices = 0; S.csel = 0; S.quick = 0;
  snprintf(S.ctx_title, sizeof S.ctx_title, tr("Ranger « %s » dans…"), menu_display_name(&S.menu, a));
  int in = 0;
  for (int c = CAT_AUTO + 1; c < CAT_MAX; c++) if (!(c < CAT_COUNT && SEC_GONE(cat_sec(c)))) in += sec_match(cat_sec(c), a);
  for (int k = CAT_AUTO + 1; k < CAT_MAX; k++) {
    int c = k <= UCAT_MAX ? CAT_COUNT + k - 1 : k - UCAT_MAX;   /* les siennes d'abord */
    if (c >= CAT_COUNT && !S.menu.ucats[c - CAT_COUNT][0]) continue;
    if (c < CAT_COUNT && SEC_GONE(cat_sec(c))) continue;        /* categories supprimees (Medias, Emulateurs) */
    if (in != 1 || !sec_match(cat_sec(c), a)) add_choice(sec_name(cat_sec(c)), ACT_CAT0 + c);   /* pas celle ou il est deja */
  }
  add_choice("+ Nouvelle catégorie…", ACT_NEWCAT_FOR);
  if (a->forced != CAT_AUTO) add_choice("Catégorie d'origine", ACT_CAT0 + CAT_AUTO);
  S.mode = MODE_CONTEXT;
}

static void set_category(int cat) {
  App *a = menu_find_app(&S.menu, cat_id);
  if (!a) return;
  menu_set_cat(&S.menu, cat_id, cat);
  if (a->boxtex) { SDL_DestroyTexture(a->boxtex); a->boxtex = NULL; }
  a->box_state = 0; a->box_pref = 0;             /* sa jaquette n'est pas la meme d'une console a l'autre */
  drop_tiles(a);                                 /* boitier et bandeau de la nouvelle categorie */
  save();
  if (cat == CAT_AUTO) { toast("Remis dans sa catégorie d'origine"); return; }
  char msg[200];
  snprintf(msg, sizeof msg, tr("« %s » rangé dans %s"), menu_display_name(&S.menu, a), tr(sec_name(cat_sec(cat))));
  toast(msg);
}

/* Categories creees par l'utilisateur : une section de plus, avec le nom qu'il veut */
static void user_cat_named(const char *s) {
  char name[41];
  size_t l = strlen(s) < sizeof name ? strlen(s) : sizeof name - 1;
  while (l && ((unsigned char)s[l] & 0xC0) == 0x80) l--;   /* pas de lettre coupee en deux */
  memcpy(name, s, l); name[l] = 0;
  if (S.kb_action == ACT_RENCAT) {
    if (S.sec >= SEC_USER) { snprintf(S.menu.ucats[S.sec - SEC_USER], NAME_LEN, "%s", name); S.tab_w = 0; save(); }
    return;
  }
  int c = menu_new_cat(&S.menu, name);
  if (c < 0) { toast("8 catégories au maximum : supprime-en une d'abord"); return; }
  if (S.kb_action == ACT_NEWCAT_FOR) { set_category(c); return; }
  save();
  S.sec = cat_sec(c);
  S.scroll = 0;
  toast("Catégorie créée  ·  ajoute des jeux avec △ › Changer de catégorie");
}

static void user_cat_delete(void) {
  if (S.sec < SEC_USER) return;
  int c = CAT_COUNT + S.sec - SEC_USER;
  for (int i = 0; i < S.menu.napps; i++) if (S.menu.apps[i].forced == c) drop_tiles(&S.menu.apps[i]);
  menu_del_cat(&S.menu, c);
  save();
  update_sections();
  int k = 0;
  while (k < SEC_COUNT - 1 && !S.sec_has[SEC_ORDER[k]]) k++;
  S.sec = SEC_ORDER[k];
  S.scroll = (float)*cur_sel();
  toast("Catégorie supprimée, ses jeux sont revenus à leur place");
}

static void open_keyboard(const char *title, const char *initial, int action) {
  snprintf(S.kb_title, sizeof S.kb_title, "%s", title);
  snprintf(S.kb_buf, sizeof S.kb_buf, "%s", initial);
  S.kb_row = 0; S.kb_col = 0; S.kb_shift = 0; S.kb_action = action;
  S.mode = MODE_KEYBOARD;
  SDL_StartTextInput();
}

static void disp_cycle(int d) {                  /* pave tactile : vue suivante */
  (void)d;
  transition(0, 60);
  int c = cs_sec();
  if (c) {                                       /* section de console : son menu, puis les vues, pour elle seule */
    S.menu.cs_view[c] = (signed char)((S.menu.cs_view[c] + 1) % (VIEW_COUNT + 1));
    S.scroll = (float)*cur_sel();
    S.grid_top = *cur_sel() / GRID_COLS; S.grid_scroll = (float)S.grid_top;
    S.sel_anim = 1;
    save();
    char msg[96];
    snprintf(msg, sizeof msg, tr("Affichage : %s"), S.menu.cs_view[c] ? tr(DISP_NAMES[(int)S.menu.cs_view[c]]) : tr("Menu de la console"));
    toast(msg);
    return;
  }
  S.menu.view = (S.menu.view + 1) % VIEW_COUNT;
  S.scroll = (float)*cur_sel();
  S.grid_top = *cur_sel() / GRID_COLS; S.grid_scroll = (float)S.grid_top;
  S.sel_anim = 1;
  save();
  char msg[96];
  snprintf(msg, sizeof msg, tr("Affichage : %s"), tr(DISP_NAMES[S.menu.view + 1]));
  toast(msg);
}

/* Payload qui touche au noyau ou au systeme (kstuff, HEN, hyperviseur, heure) : un second
   envoi alors qu'il est deja actif, ou un firmware non pris en charge, peut planter la
   console. On demande une confirmation (✕ une seconde fois). */
static int payload_sensitive(const App *a) {
  if (a->kind != KIND_PAYLOAD) return 0;
  char t[NAME_LEN + 48];
  snprintf(t, sizeof t, "%s %s", a->title, a->cat);
  for (char *p = t; *p; p++) *p = (char)tolower((unsigned char)*p);
  /* seuls ceux qui doivent passer le mode repos sont reserves au demarrage ; kstuff y est deja (jamais deux fois) */
  static const char *const KEYS[] = { "kstuff", "byepervisor", "hyper" };
  for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++) if (strstr(t, KEYS[i])) return 1;
  return 0;
}

static void launch(App *a) {
  if (pay_incompatible(a)) { sfx(SFX_ERROR); toast("Incompatible avec Launcher5 : demande le mode repos"); return; }
  if (payload_sensitive(a)) {                    /* jamais depuis l'interface (plantage) : Payload Manager s'en charge */
    sfx(SFX_ERROR);
    toast("Ce payload se lance au démarrage, depuis Payload Manager");
    return;
  }
  char msg[200] = "";
  int rc = plat_launch(&S.menu, a, msg, sizeof msg);
  if (rc == 2) { S.running = 0; return; }        /* quitter vers l'accueil PS5 */
  if (!rc) {
    if (a->kind != KIND_SYSTEM) { menu_record_launch(&S.menu, a->id); save(); }
    /* les jeux et applications ferment le launcher : ecran de transition */
    if (a->kind != KIND_PAYLOAD && a->kind != KIND_SYSTEM) {
      S.launching = a; S.launch_t = SDL_GetTicks(); music_fade();
      sfx(SFX_LAUNCH);
      for (int i = 0; i < 4; i++) if (S.pads[i]) SDL_GameControllerRumble(S.pads[i], 0x3000, 0xC000, 180);
      return;
    }
    sfx(SFX_OK);
  } else sfx(SFX_ERROR);
  if (msg[0]) toast(msg);
}

/* fond et jaquette du lancement, prepares une seule fois : chaque image ne fait
   ensuite que des copies (le dessin logiciel de la PS5 reste fluide) */
static struct { App *app; SDL_Texture *bg, *box; int bw, bh; } LB;

static void launch_prepare(App *a, uint32_t c) {
  if (LB.bg) SDL_DestroyTexture(LB.bg);
  if (LB.box) SDL_DestroyTexture(LB.box);
  LB.bg = LB.box = NULL;
  LB.app = a;
  LB.bw = BOXES ? 405 : 420;
  LB.bh = BOXES ? LB.bw * 3 / 2 : LB.bw;
  SDL_Texture *prev = SDL_GetRenderTarget(S.r);
  int cx = W / 2, cy = H / 2 - 60;
  LB.bg = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, W, H);
  if (LB.bg && !SDL_SetRenderTarget(S.r, LB.bg)) {
    SDL_SetRenderDrawColor(S.r, 0, 0, 0, 255);
    SDL_RenderClear(S.r);
    SDL_Texture *bl = a->bg[0] ? blurred(a) : NULL;
    if (bl) { SDL_SetTextureAlphaMod(bl, 150); SDL_RenderCopy(S.r, bl, NULL, NULL); SDL_SetTextureAlphaMod(bl, 255); }
    glow(cx, cy, (int)(220 + W * 0.75f), c, 180);   /* couleur du jeu */
    glow(cx, cy, (int)(LB.bh * 0.9f), c, 150);       /* halo derriere la boite */
  }
  SDL_Texture *t = tile_tex(a, FLOW, TH(FLOW));
  if (!t) t = cover(a);
  if (t && (LB.box = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, LB.bw, LB.bh)) &&
      !SDL_SetRenderTarget(S.r, LB.box)) {
    SDL_SetRenderDrawColor(S.r, 0, 0, 0, 0);
    SDL_RenderClear(S.r);
    SDL_BlendMode bm;
    SDL_GetTextureBlendMode(t, &bm);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);   /* garde la transparence des coins */
    SDL_RenderCopy(S.r, t, NULL, NULL);
    SDL_SetTextureBlendMode(t, bm);
    SDL_SetTextureBlendMode(LB.box, SDL_BLENDMODE_BLEND);
  }
  SDL_SetRenderTarget(S.r, prev);
}

/* Animation de lancement : la jaquette arrive au centre avec un leger rebond,
   l'illustration et la couleur du jeu envahissent l'ecran, un reflet de lumiere
   balaie la boite, puis le nom monte avec une barre d'attente. */
static float clampf(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float out_cubic(float k) { k = 1 - clampf(k); return 1 - k * k * k; }
static float out_back(float k) {                 /* depasse un peu puis revient */
  k = clampf(k) - 1;
  return 1 + k * k * (2.7f * k + 1.7f);
}

static void draw_launching(void) {
  if (!S.launching) return;
  Uint32 el = SDL_GetTicks() - S.launch_t;
  const char *ft = getenv("L5_LAUNCH_T");        /* test : image figee a cet instant */
  if (ft) el = (Uint32)atoi(ft);
  if (el > 12000) { S.launching = NULL; toast("Le lancement prend du temps…"); return; }
  int e = (int)el;
  App *a = S.launching;
  cover(a);                                      /* calcule aussi la couleur du jeu */
  uint32_t c = a->has_vibe ? a->vibe : S.th->accent;
  if (LB.app != a || !LB.bg) launch_prepare(a, c);
  int cx = W / 2, cy = H / 2 - 60;

  /* 1. le menu s'efface sous le fond du jeu */
  if (LB.bg) {
    int fa = (int)(255 * out_cubic(e / 350.0f));
    SDL_SetTextureBlendMode(LB.bg, fa < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetTextureAlphaMod(LB.bg, fa);
    SDL_RenderCopy(S.r, LB.bg, NULL, NULL);
  } else {
    set_color(0x000000, 255);
    SDL_Rect full = { 0, 0, W, H };
    SDL_RenderFillRect(S.r, &full);
  }
  if (e > 180 && e < 700) {                      /* eclair quand la boite se pose */
    float f = (e - 180) / 520.0f;
    glow(cx, cy, (int)(260 + 340 * f), 0xffffff, (int)(120 * (1 - f) * (1 - f)));
  }

  /* 2. la jaquette arrive en grossissant, avec un petit rebond */
  float sc = 0.55f + 0.45f * out_back(e / 520.0f);
  int bw = (int)(LB.bw * sc + 0.5f), bh = (int)(LB.bh * sc + 0.5f);
  if (e >= 520) { bw = LB.bw; bh = LB.bh; }      /* posee : copie a taille reelle */
  SDL_Rect d = { cx - bw / 2, cy - bh / 2, bw, bh };
  int alpha = (int)(255 * clampf(e / 180.0f));
  if (LB.box) {
    SDL_SetTextureAlphaMod(LB.box, alpha);
    SDL_RenderCopy(S.r, LB.box, NULL, &d);
  } else fill_round(d.x, d.y, bw, bh, 24, shade(hash_color(a->id), 0.6f), alpha);
  /* 3. reflet de lumiere qui traverse la boite */
  if (e > 480 && e < 1180) {
    float f = (e - 480) / 700.0f;
    int sw = bw / 3, sx = d.x - sw + (int)((bw + sw * 2) * f);
    SDL_RenderSetClipRect(S.r, &d);
    SDL_SetTextureColorMod(S.glow, 255, 255, 255);
    SDL_SetTextureAlphaMod(S.glow, (int)(150 * sinf(f * 3.14159f)));
    SDL_Rect g = { sx - sw / 2, d.y - bh / 4, sw, bh + bh / 2 };
    SDL_RenderCopy(S.r, S.glow, NULL, &g);
    SDL_RenderSetClipRect(S.r, NULL);
  }
  int rad = tile_rad() * bw / TILE_SEL;
  outline_round(d.x - 2, d.y - 2, bw + 4, bh + 4, rad + 2, 2, 0xffffff, alpha * 120 / 255);

  /* 4. le nom monte, puis la barre d'attente */
  if (e > 320) {
    float tx = out_cubic((e - 320) / 450.0f);
    int ty = cy + LB.bh / 2 + 40 + (int)(30 * (1 - tx));
    draw_text_a(S.f48, menu_display_name(&S.menu, a), W / 2, ty, 0xffffff, 1, 1400, (int)(255 * tx));
    char dots[8] = "", line[40];
    for (int i = 0; i < e / 400 % 4; i++) strcat(dots, ".");
    snprintf(line, sizeof line, tr("Lancement%s"), dots);
    draw_text_a(S.f30, line, W / 2, ty + 78, c, 1, 0, (int)(230 * tx));
    if (e > 600) {                               /* barre d'attente : un trait qui glisse */
      int lw = 360, lx = W / 2 - lw / 2, ly = ty + 132, ba = (int)(200 * clampf((e - 600) / 300.0f));
      fill_round(lx, ly, lw, 4, 2, 0xffffff, ba / 5);
      float m = fmodf(e / 1100.0f, 1.0f);
      int seg = lw / 4, sx = lx - seg + (int)((lw + seg) * m);
      int x0 = sx < lx ? lx : sx, x1 = sx + seg > lx + lw ? lx + lw : sx + seg;
      if (x1 > x0) fill_round(x0, ly, x1 - x0, 4, 2, c, ba);
    }
  }
}

/* ------------------------------------------------------------------ */
/* Menu rapide (touche OPTIONS) : infos de la console, relance du      */
/* launcher, cache des jaquettes.                                       */
/* ------------------------------------------------------------------ */
/* cache des jaquettes vide : tout est refait (utile si une jaquette s'affiche mal) */
static void quick_clear_cache(void) {
  char dir[PATH_LEN], path[PATH_LEN + 300];
  snprintf(dir, sizeof dir, "%s/cache", plat_data_dir());
  DIR *d = opendir(dir);
  int n = 0;
  struct dirent *de;
  while (d && (de = readdir(d))) {
    const char *x = strrchr(de->d_name, '.');
    if (!x || (strcmp(x, ".jpg") && strcmp(x, ".none"))) continue;
    snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
    if (!remove(path)) n++;
  }
  if (d) closedir(d);
  case_img_forget();
  for (int i = 0; i < S.menu.napps; i++) {
    App *a = &S.menu.apps[i];
    if (a->boxtex) { SDL_DestroyTexture(a->boxtex); a->boxtex = NULL; }
    a->box_state = 0; a->box_pref = 0;
    drop_tiles(a);
  }
  char msg[96];
  snprintf(msg, sizeof msg, tr("Cache vidé (%d fichiers) : les jaquettes se refont"), n);
  toast(msg);
  plat_log("menu rapide : cache des jaquettes vide (%d)", n);
}

static void quick_action(int act) {
  char path[PATH_LEN];
  switch (act) {
  case ACT_Q_RESTART:
    save();
    toast("Relance du launcher…");
    draw(); present();
    if (!plat_restart_ui()) {
      /* fin immediate : les fils (jaquettes, musique) tournent encore, un nettoyage
         complet pourrait les faire planter. Le systeme libere tout a la sortie. */
      plat_log("menu rapide : relance de l'interface");
      plat_quit();
      fflush(NULL);
      _exit(0);
    }
    snprintf(path, sizeof path, "%s/launcher5.elf", plat_data_dir());   /* secours (version de test sur PC) */
    if (plat_send_elf(path)) toast("Chargeur ELF introuvable : envoie /data/launcher5/launcher5.elf");
    break;
  case ACT_Q_CACHE: quick_clear_cache(); break;
  case ACT_Q_RESUME: { App *a = resume_app(); if (a) launch(a); break; }
  case ACT_Q_CATALOG: open_catalog(); break;
  case ACT_HELP_PAY: open_help(1); break;
  case ACT_Q_QUIT: { App *a = menu_find_app(&S.menu, "sys:home"); if (a) launch(a); break; }   /* comme dans les Parametres */
  case ACT_Q_STOP:                               /* arret complet : on confirme d'abord (la tuile ne le rouvrira plus) */
    S.nchoices = 0; S.csel = 0; S.quick = 0;
    snprintf(S.ctx_title, sizeof S.ctx_title, "%s", tr("Arrêter complètement ? Pour le rouvrir, il faudra renvoyer launcher5.elf"));
    add_choice("Non, garder le launcher", ACT_STOP_NO);
    add_choice("Oui, arrêter", ACT_STOP_YES);
    S.mode = MODE_CONTEXT;
    sfx(SFX_OK);
    break;
  }
}

static void do_action(int act) {
  Entry *e = selected();
  S.mode = MODE_BROWSE;
  if (S.quick) { S.quick = 0; quick_action(act); return; }
  if (act >= ACT_CAT0 && act <= ACT_CAT_LAST) { set_category(act - ACT_CAT0); return; }
  switch (act) {
  case ACT_PW_NO: break;                         /* alimentation annulee */
  case ACT_PW_OFF: case ACT_PW_REST: case ACT_PW_REBOOT: {
    int k = act - ACT_PW_OFF;
    save();                                      /* avant la demande : la console peut s'arreter tout de suite */
    int pr = plat_power(k);
    plat_log("alimentation : demande %d (%d)", k, pr);
    toast(pr ? "⚠ Impossible pour le moment" : k == 0 ? "Extinction…" : k == 1 ? "Mise en mode repos…" : "Redémarrage…");
    break;
  }
  case ACT_LAUNCH: if (e) launch(e->app); break;
  case ACT_CATEGORY: if (e) open_category(e->app); break;
  case ACT_RENAME:
    if (e) open_keyboard("Nouveau nom", menu_display_name(&S.menu, e->app), ACT_RENAME);
    break;
  case ACT_RESET_NAME:
    if (e) {
      for (int i = 0; i < S.menu.nnames; i++)
        if (!strcmp(S.menu.names[i].id, e->app->id)) {
          memmove(&S.menu.names[i], &S.menu.names[i + 1], sizeof(*S.menu.names) * (S.menu.nnames - i - 1));
          S.menu.nnames--;
          break;
        }
      save();
    }
    break;
  case ACT_NEWCAT: case ACT_NEWCAT_FOR: open_keyboard("Nom de la nouvelle catégorie", "", act); break;
  case ACT_RENCAT: if (S.sec >= SEC_USER) open_keyboard("Nom de la catégorie", sec_name(S.sec), ACT_RENCAT); break;
  case ACT_DELCAT: user_cat_delete(); break;
  case ACT_INFO: if (e) open_info(e->app); break;
  case ACT_SEARCH: open_keyboard("Rechercher", search_q, ACT_SEARCH); break;
  case ACT_CATALOG: open_catalog(); break;
  case ACT_UNINST_KEEP: case ACT_UNINST_ALL: uninstall(act == ACT_UNINST_ALL); break;
  case ACT_STOP_NO: break;
  case ACT_STOP_YES:                             /* arret complet : interface et tache de fond (la tuile peut etre supprimee) */
    save();
    toast("Arrêt du launcher…");
    draw(); present();
    plat_log("menu rapide : arret complet du launcher");
    if (plat_stop_launcher()) S.running = 0;
    break;
  case ACT_HELP_PAY: open_help(1); break;
  case ACT_FAV: case ACT_UNFAV:
    if (e) {
      menu_set_fav(&S.menu, e->app->id, act == ACT_FAV);
      save();
      toast(act == ACT_FAV ? "★ Ajouté aux favoris" : "Retiré des favoris");
    }
    break;
  }
}

static void keyboard_done(int ok) {
  SDL_StopTextInput();
  S.mode = MODE_BROWSE;
  if (!ok) return;
  char *s = S.kb_buf;
  while (*s == ' ') s++;
  size_t l = strlen(s);
  while (l && s[l - 1] == ' ') s[--l] = 0;
  if (S.kb_action == ACT_SEARCH) {               /* recherche validee (vide : effacee) */
    snprintf(search_q, sizeof search_q, "%s", s);
    *cur_sel() = 0;
    S.scroll = 0;
    if (*s) {
      char msg[120];
      int n = search_count(s);
      snprintf(msg, sizeof msg, tr(n > 1 ? "%d résultats  ·  ○ pour effacer" : "%d résultat  ·  ○ pour effacer"), n);
      toast(msg);
    }
    return;
  }
  if (!*s) { toast("Nom vide : rien n'a été changé"); return; }
  if (S.kb_action == ACT_NEWCAT || S.kb_action == ACT_NEWCAT_FOR || S.kb_action == ACT_RENCAT) { user_cat_named(s); return; }
  Entry *e = selected();
  if (S.kb_action == ACT_RENAME && e) {
    menu_rename_app(&S.menu, e->app->id, s);
    save();
  }
}

static void kb_type(const char *t) { if (strlen(S.kb_buf) + strlen(t) < NAME_LEN - 1) strcat(S.kb_buf, t); }
static void kb_backspace(void) {
  size_t l = strlen(S.kb_buf);
  if (!l) return;
  l--;
  while (l && ((unsigned char)S.kb_buf[l] & 0xC0) == 0x80) l--;
  S.kb_buf[l] = 0;
}

/* ------------------------------------------------------------------ */
/* Entrees                                                             */
/* ------------------------------------------------------------------ */
enum { IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_OK, IN_BACK, IN_MENU, IN_MOVE, IN_L1, IN_R1, IN_START, IN_VIEW, IN_L2, IN_R2,
       IN_SEARCH, IN_COUNT };

/* ------------------------------------------------------------------ */
/* Themes : application, editeur a la manette, musique d'ambiance       */
/* ------------------------------------------------------------------ */
static const char *const IMG_EXTS[] = { "png", "jpg", "jpeg", "webp", "bmp", NULL };
static const char *const MUSIC_EXTS[] = { "ogg", "mp3", "flac", "wav", "mod", "xm", "it", "s3m", NULL };

static void data_path(char *out, size_t n, const char *sub) { snprintf(out, n, "%s/%s", plat_data_dir(), sub); }

static void theme_changed(void) { S.th_ver++; }

/* les tuiles deja calculees sont a refaire si leur forme change */
static void check_tile_shape(void) {
  static uint32_t case_key = (uint32_t)-1;       /* boitier : style, et couleur pour « Theme » */
  uint32_t ck = (uint32_t)S.base->case_style << 24 | (S.base->case_style == CASE_THEME ? (S.base->accent & 0xffffff) : 0);
  if (S.tiles_corners == S.th->corners && ck == case_key) return;
  S.tiles_corners = S.th->corners;
  case_key = ck;
  case_img_forget();                             /* images de boitier relues (ajoutees par FTP) */
  for (int i = 0; i < S.menu.napps; i++) drop_tiles(&S.menu.apps[i]);
}

/* date de modification d'un dossier (0 si absent) : les listes ne sont relues que s'il a change */
static long long dir_stamp(const char *sub) {
  char d[PATH_LEN];
  struct stat st;
  data_path(d, sizeof d, sub);
  return stat(d, &st) ? 0 : (long long)st.st_mtime * 1000000LL + (long long)st.st_size;
}

static void scan_media_files(void) {
  static long long sw = -1, sm = -1;
  long long nw = dir_stamp("fonds-menus") ^ dir_stamp("mes-fonds"), nm = dir_stamp("musique");
  if (nw == sw && nm == sm && (S.walls || S.musics)) return;   /* rien de nouveau */
  sw = nw; sm = nm;
  char dir[PATH_LEN];
  free(S.walls); free(S.musics);
  S.walls = NULL; S.nwalls = 0;
  static const char *const WD[2] = { "mes-fonds", "fonds-menus" };
  for (int k = 0; k < 2; k++) {
    char (*f)[THEME_FILE_LEN] = NULL;
    data_path(dir, sizeof dir, WD[k]);
    int nf = theme_list_files(dir, IMG_EXTS, &f);
    if (nf > 0 && (S.walls = realloc(S.walls, sizeof(*S.walls) * (size_t)(S.nwalls + nf))))
      for (int i = 0; i < nf; i++)
        if (strncasecmp(f[i], "payloads.", 9) && strncasecmp(f[i], "mods.", 5) && strncasecmp(f[i], "homebrews.", 10) && strncasecmp(f[i], "parametres.", 11))   /* au repos : les consoles seulement */
          snprintf(S.walls[S.nwalls++], THEME_FILE_LEN, "%s/%s", WD[k], f[i]);
    free(f);
  }
  data_path(dir, sizeof dir, "musique");
  S.nmusics = theme_list_files(dir, MUSIC_EXTS, &S.musics);
}

/* Un seul style, sobre : les menus des consoles gardent leur photo et leur couleur, le reste
   (Homebrews, Favoris, categories) l'illustration du jeu ou mes-fonds/launcher5.jpg.
   On garde les sons et la musique choisis. */
static void base_theme(void) {
  Theme k = S.cur;
  S.cur = *theme_builtin(0);
  snprintf(S.cur.name, sizeof S.cur.name, "Launcher5");
  S.cur.accent = 0x4c8dff; S.cur.accent2 = 0x9aa4b5; S.cur.top = 0x101318; S.cur.bottom = 0x1c1e23;
  S.cur.bg_mode = BG_ART; S.cur.wallpaper[0] = 0; S.cur.art = 60; S.cur.glow = 40;
  S.cur.particles = PART_NONE; S.cur.fx = FX_NONE; S.cur.auto_color = 0; S.cur.case_style = CASE_PHOTO;
  S.cur.layout = LAYOUT_L5; S.cur.bg_anim = 0; S.cur.icons[0] = 0;
  if (k.name[0]) { S.cur.sfx = k.sfx; S.cur.volume = k.volume; S.cur.menu_tr = k.menu_tr; S.cur.clock = k.clock; }
  snprintf(S.cur.music, sizeof S.cur.music, "%s", strcmp(k.music, "phonk-menu.mp3") ? k.music : "");   /* plus de musique fournie */
  char path[PATH_LEN];
  if (my_image("launcher5", path, sizeof path)) {
    S.cur.bg_mode = BG_IMAGE;
    snprintf(S.cur.wallpaper, sizeof S.cur.wallpaper, "%s", strrchr(path, '/') + 1);
  }
  S.base = &S.cur;
  theme_changed();
}

static Theme *cur_theme(void) {
  if (SEC_TOOL(S.sec)) {                         /* menu Reglages : sobre, les memes couleurs pour tous */
    static Theme tt;
    tt = S.cur;
    tt.accent = 0x4c8dff; tt.accent2 = 0x9aa4b5;
    tt.auto_color = 0; tt.fx = FX_NONE; tt.particles = PART_NONE; tt.glow = 0;
    tt.bg_mode = BG_GRADIENT; tt.top = tt.bottom = 0x1c1e23;
    tt.case_style = CASE_PHOTO; tt.layout = LAYOUT_L5;
    return &tt;
  }
  if (S.sec == SEC_HB) {                         /* Homebrews : leur image en fond */
    static Theme ht;
    ht = S.cur;
    ht.bg_mode = BG_CONSOLE;
    return &ht;
  }
  int c = cs_sec();
  if (!c) return &S.cur;
  static Theme cs_th[CS_SLOTS];                         /* menu de chaque console : sa photo, sa couleur */
  static const uint32_t ACC[CS_SLOTS] = { 0, 0x3d8bff, 0x2b6fd6, 0x6f8fd8, 0x34beed, 0x5dc21e, 0x1fc6e8, 0x1fc6e8, 0x20b4e6, 0xe8323a, 0x9aa4b5 };
  static const char *const NM[CS_SLOTS] = { NULL, "Menu PS5", "Menu PS4", "Menu PS2", "Menu Wii", "Menu Xbox 360", "Menu Switch 1", "Menu Switch 2",
                                            "Menu Wii U", "Menu 3DS", "Menu DS" };
  cs_th[c] = S.cur;
  snprintf(cs_th[c].name, sizeof cs_th[c].name, "%s", NM[c]);
  cs_th[c].bg_mode = BG_CONSOLE;
  cs_th[c].art = 75;
  cs_th[c].accent = ACC[c];
  return &cs_th[c];
}

/* reglage enregistre dans theme.json (sons, musique) */
static void apply_theme(const Theme *t) {
  S.cur = *t;
  S.base = &S.cur;
  theme_changed();
  char path[PATH_LEN];
  data_path(path, sizeof path, "theme.json");
  if (theme_save(path, &S.cur)) plat_log("impossible d'enregistrer %s", path);
  S.theme_sig = file_sig(path);
  snprintf(S.menu.theme, sizeof S.menu.theme, "%s", S.cur.name);
  save();
}

/* --- musique d'ambiance ------------------------------------------------ */
#ifdef HAVE_MIXER
static struct { int state; Mix_Music *m; Mix_Chunk *loop; char key[THEME_FILE_LEN]; int pos, vol, paused, gen; volatile int finished; } MU = { .vol = -1 };
#define MUSIC_CH 0                               /* canal reserve a la musique en boucle */
/* morceau en boucle decode en tache de fond (pas d'attente au demarrage) */
static struct { SDL_mutex *mx; int busy, done, gen; char path[PATH_LEN]; Mix_Chunk *c; } LD;
static void music_finished(void) { MU.finished = 1; }

static int music_ready(void) {
  if (MU.state) return MU.state > 0;
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) || Mix_OpenAudio(48000, AUDIO_S16SYS, 2, 2048)) {
    plat_log("musique indisponible : %s", Mix_GetError());
    MU.state = -1;
    return 0;
  }
  Mix_Init(MIX_INIT_OGG | MIX_INIT_MP3 | MIX_INIT_FLAC | MIX_INIT_MOD);
  Mix_HookMusicFinished(music_finished);
  Mix_AllocateChannels(8);
  Mix_ReserveChannels(1);                        /* canal MUSIC_CH : jamais pris par les sons d'interface */
  MU.state = 1;
  plat_log("musique prete");
  return 1;
}

static void music_stop(void) {
  if (MU.m) { Mix_HaltMusic(); Mix_FreeMusic(MU.m); MU.m = NULL; }
  if (MU.loop) { Mix_HaltChannel(MUSIC_CH); Mix_FreeChunk(MU.loop); MU.loop = NULL; }
  MU.gen++;                                      /* un chargement en cours ne sera pas joue */
  MU.finished = 0;
}

/* Boucle sans coupure : le morceau est decode une fois en memoire, ses silences de debut
   et de fin sont retires, puis il est rejoue a l'echantillon pres. */
static void loop_trim(Mix_Chunk *c) {
  int freq, ch; Uint16 fmt;
  if (!Mix_QuerySpec(&freq, &fmt, &ch) || fmt != AUDIO_S16SYS || ch < 1) return;
  Sint16 *smp = (Sint16 *)c->abuf;
  long frames = (long)c->alen / (2 * ch), a = 0, b = frames - 1;
  #define LOUD(f) ({ int _l = 0; for (int _c = 0; _c < ch; _c++) if (abs(smp[(f) * ch + _c]) > 120) _l = 1; _l; })
  while (a < b && !LOUD(a)) a++;
  while (b > a && !LOUD(b)) b--;
  #undef LOUD
  if (b - a < freq / 4) return;                  /* presque vide : on ne touche a rien */
  long n = b - a + 1;
  memmove(smp, smp + a * ch, (size_t)n * ch * 2);
  c->alen = (Uint32)(n * ch * 2);
  long fade = freq / 200;                        /* 5 ms adoucis aux raccords : pas de clic */
  for (long i = 0; i < fade && i < n; i++)
    for (int k = 0; k < ch; k++) {
      smp[i * ch + k] = (Sint16)(smp[i * ch + k] * i / fade);
      smp[(n - 1 - i) * ch + k] = (Sint16)(smp[(n - 1 - i) * ch + k] * i / fade);
    }
}

static int loop_loader(void *u) {
  (void)u;
  Mix_Chunk *c = Mix_LoadWAV(LD.path);
  if (c) loop_trim(c);
  SDL_LockMutex(LD.mx);
  LD.c = c; LD.done = 1;
  SDL_UnlockMutex(LD.mx);
  return 0;
}

/* morceau pret : on le joue s'il est toujours voulu */
static void loop_poll(void) {
  if (!LD.mx || !LD.busy) return;
  SDL_LockMutex(LD.mx);
  int done = LD.done;
  SDL_UnlockMutex(LD.mx);
  if (!done) return;
  LD.busy = 0;
  if (LD.gen != MU.gen || !LD.c) {
    if (LD.c) Mix_FreeChunk(LD.c);
    else if (LD.gen == MU.gen) { plat_log("musique illisible : %s", LD.path); }
    LD.c = NULL;
    return;
  }
  MU.loop = LD.c; LD.c = NULL;
  Mix_Volume(MUSIC_CH, MU.vol < 0 ? MIX_MAX_VOLUME : MU.vol * MIX_MAX_VOLUME / 100);
  if (Mix_PlayChannel(MUSIC_CH, MU.loop, -1) < 0) plat_log("lecture impossible : %s", Mix_GetError());
  else {
    Sint16 *smp = (Sint16 *)MU.loop->abuf;
    long ns = (long)MU.loop->alen / 2, pk = 0;
    for (long i = 0; i < ns; i += 97) if (abs(smp[i]) > pk) pk = abs(smp[i]);
    plat_log("musique en boucle : %s (%.1f s, crete %ld)", LD.path, ns / 96000.0, pk);
  }
  if (MU.paused) Mix_Pause(MUSIC_CH);
}

static void music_play_file(const char *file, int loops) {
  char path[PATH_LEN];
  snprintf(path, sizeof path, "%s/musique/%s", plat_data_dir(), file);
  music_stop();
  struct stat st;
  if (loops < 0 && !stat(path, &st) && st.st_size < (12 << 20) && (LD.mx || (LD.mx = SDL_CreateMutex())) && !LD.busy) {
    snprintf(LD.path, sizeof LD.path, "%s", path);
    LD.gen = MU.gen; LD.done = 0; LD.c = NULL; LD.busy = 1;
    SDL_Thread *th = SDL_CreateThread(loop_loader, "musique", NULL);
    if (th) { SDL_DetachThread(th); return; }
    LD.busy = 0;                                 /* pas de fil : lecture classique */
  }
  MU.m = Mix_LoadMUS(path);
  if (!MU.m) { plat_log("musique illisible : %s (%s)", path, Mix_GetError()); return; }
  if (Mix_PlayMusic(MU.m, loops)) plat_log("lecture impossible : %s", Mix_GetError());
  else plat_log("musique : %s", file);
}

static void music_update(void) {
  const char *want = S.th->music;
  if (!want[0] || (!strcmp(want, "*") && !S.nmusics)) {
    if (MU.m || MU.loop || LD.busy) music_stop();
    MU.key[0] = 0;
    return;
  }
  if (!music_ready()) return;
  loop_poll();
  if (MU.vol != S.th->volume) {
    MU.vol = S.th->volume;
    Mix_VolumeMusic(MU.vol * MIX_MAX_VOLUME / 100);
    Mix_Volume(MUSIC_CH, MU.vol * MIX_MAX_VOLUME / 100);
  }
  if (strcmp(MU.key, want)) {
    snprintf(MU.key, sizeof MU.key, "%s", want);
    if (!strcmp(want, "*")) { MU.pos = rand() % S.nmusics; music_play_file(S.musics[MU.pos], 1); }
    else music_play_file(want, -1);
  } else if (MU.finished && !strcmp(want, "*")) {
    MU.finished = 0;
    MU.pos = (MU.pos + 1) % S.nmusics;
    music_play_file(S.musics[MU.pos], 1);
  }
}

static void music_pause(int on) {
  if (MU.paused == on) return;
  MU.paused = on;
  if (MU.loop) { if (on) Mix_Pause(MUSIC_CH); else Mix_Resume(MUSIC_CH); }
  if (MU.m) { if (on) Mix_PauseMusic(); else Mix_ResumeMusic(); }
}
static void music_fade(void) {
  if (MU.m) Mix_FadeOutMusic(600);
  if (MU.loop) Mix_FadeOutChannel(MUSIC_CH, 600);
}

/* --- sons d'interface : fabriques au premier usage ----------------------- */
static Mix_Chunk *SFXC[SFX_COUNT];
static Sint16 *SFXB[SFX_COUNT];                  /* echantillons (liberes avec le son) */
static int sfx_state;                            /* 0 pas encore, 1 prets, -1 impossibles */
static int sfx_rate, sfx_chans, sfx_pack_built = -1, sfx_boot_built = -1;

#define TAU 6.2831853f
static float osc(float *ph, float f) {           /* oscillateur : phase qui avance a la frequence f */
  *ph += TAU * f / sfx_rate;
  if (*ph >= TAU) *ph -= TAU * floorf(*ph / TAU);
  return *ph;
}
static float sq(float ph) { return ph < TAU / 2 ? 1.0f : -1.0f; }
static float saw(float ph) { return ph / (TAU / 2) - 1; }
/* cloche : fondamentale + partiels inharmoniques qui s'eteignent plus vite */
static float bell(float f, float t, float dec) {
  if (t < 0) return 0;
  float e = expf(-t * dec);
  return (sinf(TAU * f * t) + 0.5f * sinf(TAU * 2.76f * f * t) * e + 0.25f * sinf(TAU * 5.4f * f * t) * e * e) * e;
}

/* duree des sons de chaque style : deplacement, section, valider, retour, lancement, erreur */
static const float SFX_DUR[SFX_PACKS][SFX_BOOT] = {
  { 0.035f, 0.07f, 0.11f, 0.11f, 0.65f, 0.16f },   /* Neon */
  { 0.04f,  0.08f, 0.15f, 0.15f, 0.70f, 0.25f },   /* Retro 8-bit */
  { 0.07f,  0.14f, 0.22f, 0.22f, 0.90f, 0.30f },   /* Doux */
  { 0.05f,  0.09f, 0.14f, 0.14f, 0.85f, 0.25f },   /* Sci-fi */
  { 0.14f,  0.25f, 0.40f, 0.40f, 1.10f, 0.45f },   /* Cristal */
};
static const float BOOT_DUR[BOOT_SOUNDS] = { 1.0f, 1.7f, 1.9f, 1.0f, 1.5f, 0 };

static float sfx_sample(int id, int pack, float t, float k, float *p, float nz) {
  switch (pack) {
  case 1:                                        /* Retro 8-bit : ondes carrees, notes en escalier */
    switch (id) {
    case SFX_MOVE: return sq(osc(&p[0], 1760)) * 0.07f;
    case SFX_SECTION: return sq(osc(&p[0], k < 0.5f ? 988 : 1319)) * 0.07f;
    case SFX_OK: return sq(osc(&p[0], k < 0.33f ? 659 : k < 0.66f ? 988 : 1319)) * 0.07f;
    case SFX_BACK: return sq(osc(&p[0], k < 0.33f ? 1319 : k < 0.66f ? 988 : 659)) * 0.07f;
    case SFX_LAUNCH: return sq(osc(&p[0], 220 * powf(2, floorf(k * 16) / 8))) * 0.07f
                            + (2 * fabsf(saw(osc(&p[1], 110))) - 1) * 0.10f * (1 - k);
    case SFX_ERROR: return sq(osc(&p[0], k < 0.5f ? 196 : 147)) * 0.08f;
    }
    break;
  case 2:                                        /* Doux : sinus feutres, graves */
    switch (id) {
    case SFX_MOVE: return (sinf(osc(&p[0], 600)) + 0.2f * sinf(osc(&p[1], 1200))) * expf(-t * 55) * 0.16f;
    case SFX_SECTION: return (sinf(osc(&p[0], 523)) + 0.5f * sinf(osc(&p[1], 784))) * expf(-t * 22) * 0.13f;
    case SFX_OK: return sinf(TAU * 523 * t) * expf(-t * 14) * 0.15f + (t > 0.08f ? sinf(TAU * 784 * t) * expf(-(t - 0.08f) * 14) * 0.15f : 0);
    case SFX_BACK: return sinf(TAU * 784 * t) * expf(-t * 14) * 0.15f + (t > 0.08f ? sinf(TAU * 523 * t) * expf(-(t - 0.08f) * 14) * 0.15f : 0);
    case SFX_LAUNCH: return (sinf(TAU * 262 * t) + sinf(TAU * 330 * t) + sinf(TAU * 392 * t) + 0.7f * sinf(TAU * 523 * t))
                            * 0.055f * sinf(k * 3.14159f);
    case SFX_ERROR: return sinf(osc(&p[0], 220 * (1 + 0.03f * sinf(TAU * 12 * t)))) * 0.16f * (1 - k);
    }
    break;
  case 3:                                        /* Sci-fi : glissandos et modulation */
    switch (id) {
    case SFX_MOVE: return sinf(osc(&p[0], 2600 - 1800 * k)) * 0.12f * (1 - k);
    case SFX_SECTION: return sinf(osc(&p[0], 900) + 3 * sinf(osc(&p[1], 450))) * expf(-t * 30) * 0.12f;
    case SFX_OK: return sinf(osc(&p[0], 500 + 1500 * k * k)) * 0.15f * (1 - 0.5f * k);
    case SFX_BACK: return sinf(osc(&p[0], 2000 - 1500 * sqrtf(k))) * 0.15f * (1 - 0.5f * k);
    case SFX_LAUNCH: return (sinf(osc(&p[0], 80 + 1600 * k * k * k)) * 0.14f + sinf(osc(&p[1], (80 + 1600 * k * k * k) * 1.01f)) * 0.10f
                             + nz * 0.06f * k) * sinf(k * 3.14159f);
    case SFX_ERROR: return saw(osc(&p[0], 140)) * 0.08f * (0.6f + 0.4f * sinf(TAU * 30 * t)) * (1 - k);
    }
    break;
  case 4:                                        /* Cristal : clochettes */
    switch (id) {
    case SFX_MOVE: return bell(2093, t, 40) * 0.09f;
    case SFX_SECTION: return bell(1568, t, 18) * 0.10f;
    case SFX_OK: return (bell(1319, t, 9) + bell(1976, t - 0.08f, 9)) * 0.08f;
    case SFX_BACK: return (bell(1976, t, 9) + bell(1319, t - 0.08f, 9)) * 0.08f;
    case SFX_LAUNCH: {
      static const float N[5] = { 1047, 1319, 1568, 2093, 2637 };
      float v = 0;
      for (int i = 0; i < 5; i++) v += bell(N[i], t - i * 0.1f, 5);
      return v * 0.06f;
    }
    case SFX_ERROR: return (bell(330, t, 8) + bell(349, t, 8)) * 0.08f;
    }
    break;
  default:                                       /* Neon : bips nets, le son d'origine */
    switch (id) {
    case SFX_MOVE: return sinf(osc(&p[0], 1500 - 400 * k)) * expf(-t * 90) * 0.20f;
    case SFX_SECTION: return (sinf(osc(&p[0], 700)) + 0.6f * sinf(osc(&p[1], 1050))) * expf(-t * 40) * 0.15f;
    case SFX_OK: return sinf(osc(&p[0], k < 0.45f ? 880 : 1320)) * 0.20f * (1 - k * 0.7f);
    case SFX_BACK: return sinf(osc(&p[0], k < 0.45f ? 990 : 660)) * 0.18f * (1 - k * 0.7f);
    case SFX_LAUNCH: {
      float f = 220 + 1000 * k * k;
      return (sinf(osc(&p[0], f)) * 0.16f + sinf(osc(&p[1], f * 1.5f)) * 0.08f + nz * 0.05f * (1 - k)) * sinf(k * 3.14159f);
    }
    case SFX_ERROR: return sq(osc(&p[0], 180)) * 0.10f * (1 - k);
    }
  }
  return 0;
}

static float boot_sample(int v, float t, float k, float *p, float nz, float *lp) {
  switch (v) {
  case 1: {                                      /* Synthwave : nappe qui monte + arpege */
    static const float PAD[3] = { 220, 261.63f, 329.63f };
    float env = (k < 0.3f ? k / 0.3f : 1) * (k > 0.7f ? (1 - k) / 0.3f : 1), x = 0;
    for (int i = 0; i < 3; i++)
      for (int d = -1; d <= 1; d += 2) {
        float ph = osc(&p[i * 2 + (d > 0)], PAD[i] * (1 + d * 0.004f));
        x += sinf(ph) + 0.3f * sinf(2 * ph) + 0.15f * sinf(3 * ph);
      }
    static const float ARP[4] = { 440, 523.25f, 659.25f, 880 };
    float a = 0;
    for (int i = 0; i < 4; i++) { float tn = t - 0.25f - i * 0.18f; if (tn > 0) a += sinf(TAU * ARP[i] * tn) * expf(-tn * 6); }
    return x * 0.022f * env + a * 0.11f;
  }
  case 2: {                                      /* Console : impact grave puis accord lumineux */
    float boom = sinf(osc(&p[0], 40 + 70 * expf(-t * 3))) * 0.38f * expf(-t * 3.2f);
    float sh = 0;
    if (t > 0.3f) {
      float tn = t - 0.3f, env = (tn < 0.4f ? tn / 0.4f : 1) * (1 - k) * (0.85f + 0.15f * sinf(TAU * 5 * t));
      sh = (sinf(TAU * 523.25f * tn) + sinf(TAU * 659.25f * tn) + sinf(TAU * 783.99f * tn) + 0.6f * sinf(TAU * 1046.5f * tn)) * 0.045f * env;
    }
    return boom + sh;
  }
  case 3: {                                      /* 8-bit : petite fanfare en ondes carrees */
    static const float N[7] = { 523.25f, 659.25f, 783.99f, 1046.5f, 1318.5f, 1568, 2093 };
    int i = (int)(t / 0.07f); if (i > 6) i = 6;
    float tn = t - i * 0.07f;
    return sq(osc(&p[0], N[i])) * 0.07f * (i == 6 ? expf(-tn * 3) : 1);
  }
  case 4: {                                      /* Hyperespace : souffle qui accelere puis etincelle */
    *lp += (nz - *lp) * (0.02f + 0.2f * k);
    float sweep = k < 0.7f ? sinf(osc(&p[0], 100 + 1900 * (k / 0.7f) * (k / 0.7f))) * 0.14f * sinf(k / 0.7f * 3.14159f) : 0;
    return sweep + *lp * 0.5f * sinf(k * 3.14159f) + bell(2093, t - 0.95f, 5) * 0.10f + bell(3136, t - 1.02f, 6) * 0.06f;
  }
  default: {                                     /* Arpege neon : le son d'origine */
    static const float NOTES[4] = { 523.25f, 659.25f, 783.99f, 1046.5f };
    int note = (int)(t / 0.14f); if (note > 3) note = 3;
    float tn = t - note * 0.14f;
    return sinf(osc(&p[0], NOTES[note])) * 0.18f * expf(-tn * (note == 3 ? 3.0f : 9.0f)) + sinf(osc(&p[1], 130.81f)) * 0.05f * (1 - k);
  }
  }
}

/* fabrique un son : id < SFX_BOOT -> son d'interface du style `var`, sinon son de demarrage `var` */
static void sfx_build(int id, int var) {
  float dur = id == SFX_BOOT ? BOOT_DUR[var] : SFX_DUR[var][id];
  int n = (int)(dur * sfx_rate);
  if (n <= 0) return;
  Sint16 *buf = malloc((size_t)n * sfx_chans * sizeof(Sint16));
  if (!buf) return;
  float p[8] = { 0 }, lp = 0;
  unsigned seed = 0x1234567u;
  for (int i = 0; i < n; i++) {
    float t = (float)i / sfx_rate, k = t / dur;
    seed = seed * 1103515245u + 12345u;
    float nz = ((seed >> 16) & 0x7fff) / 16384.0f - 1;
    float v = id == SFX_BOOT ? boot_sample(var, t, k, p, nz, &lp) : sfx_sample(id, var, t, k, p, nz);
    float atk = t < 0.003f ? t / 0.003f : 1, end = k > 0.92f ? (1 - k) / 0.08f : 1;
    int sv = (int)(v * atk * end * 32767);
    if (sv > 32767) sv = 32767;
    if (sv < -32768) sv = -32768;
    for (int c = 0; c < sfx_chans; c++) buf[i * sfx_chans + c] = (Sint16)sv;
  }
  SFXC[id] = Mix_QuickLoad_RAW((Uint8 *)buf, (Uint32)(n * sfx_chans * sizeof(Sint16)));
  if (SFXC[id]) SFXB[id] = buf; else free(buf);
}

static void sfx_drop(int id) {
  if (SFXC[id]) Mix_FreeChunk(SFXC[id]);         /* coupe aussi le son s'il joue encore */
  SFXC[id] = NULL;
  free(SFXB[id]); SFXB[id] = NULL;
}

static void sfx(int id) {
  int vol = S.th ? S.th->sfx : 0;
  if (vol <= 0 || id < 0 || id >= SFX_COUNT) return;
  if (!sfx_state) {
    sfx_state = -1;
    Uint16 fmt;
    if (!music_ready() || !Mix_QuerySpec(&sfx_rate, &fmt, &sfx_chans) || fmt != AUDIO_S16SYS) { plat_log("sons d'interface indisponibles"); return; }
    Mix_AllocateChannels(8);
    sfx_state = 1;
  }
  if (sfx_state < 0) return;
  if (id == SFX_BOOT) {                          /* son de demarrage choisi dans les parametres */
    if (sfx_boot_built != S.menu.boot_snd) {
      sfx_drop(SFX_BOOT);
      sfx_boot_built = S.menu.boot_snd;
      sfx_build(SFX_BOOT, sfx_boot_built);
    }
  } else if (sfx_pack_built != S.menu.sfx_pack) {  /* style des sons change : on refait les sons */
    for (int i = 0; i < SFX_BOOT; i++) sfx_drop(i);
    sfx_pack_built = S.menu.sfx_pack;
    for (int i = 0; i < SFX_BOOT; i++) sfx_build(i, sfx_pack_built);
  }
  if (!SFXC[id]) return;
  Mix_VolumeChunk(SFXC[id], vol * MIX_MAX_VOLUME / 100);
  Mix_PlayChannel(-1, SFXC[id], 0);
}
#else
static void music_update(void) {}
static void music_pause(int on) { (void)on; }
static void music_fade(void) {}
static void sfx(int id) { (void)id; }
#endif

static char letter_of(Entry *e) {
  const unsigned char *n = (const unsigned char *)menu_display_name(&S.menu, e->app);
  unsigned c = n[0];
  if (c >= 'a' && c <= 'z') return (char)(c - 32);
  if (c >= 'A' && c <= 'Z') return (char)c;
  if (c == 0xC3 && n[1]) {                       /* lettres accentuees courantes */
    unsigned d = n[1] & ~0x20u;
    if (d >= 0x80 && d <= 0x86) return 'A';
    if (d == 0x87) return 'C';
    if (d >= 0x88 && d <= 0x8B) return 'E';
    if (d >= 0x8C && d <= 0x8F) return 'I';
    if (d >= 0x92 && d <= 0x96) return 'O';
    if (d >= 0x99 && d <= 0x9C) return 'U';
  }
  return '#';
}

static void jump_letter(int dir) {
  if (S.mode != MODE_BROWSE || !SEC_SORTED_BY_NAME(S.sec) || S.nentries < 2) return;
  int *sel = cur_sel(), n = S.nentries, i = *sel;
  char cur = letter_of(&S.entries[i]);
  if (dir > 0) {
    while (i < n && letter_of(&S.entries[i]) == cur) i++;
    if (i >= n) i = 0;
  } else {
    int j = i;
    while (j > 0 && letter_of(&S.entries[j - 1]) == cur) j--;
    if (j < i) i = j;
    else {
      i = j == 0 ? n - 1 : j - 1;
      char p = letter_of(&S.entries[i]);
      while (i > 0 && letter_of(&S.entries[i - 1]) == p) i--;
    }
  }
  *sel = i;
  S.letter[0] = letter_of(&S.entries[i]); S.letter[1] = 0;
  S.letter_until = SDL_GetTicks() + 750;
  S.sel_anim = 0.3f;
}

static void change_section(int dir) {
  search_q[0] = 0;                               /* nouvelle section : fin de la recherche */
  transition(dir * 90, 0);
  int k = sec_pos(S.sec), tool = SEC_TOOL(S.sec) ? 1 : 0;
  for (int i = 0; i < SEC_COUNT; i++) {          /* L1 / R1 : les jeux entre eux, les reglages entre eux */
    k = (k + dir + SEC_COUNT) % SEC_COUNT;
    int x = SEC_ORDER[k];
    if (S.sec_has[x] && (SEC_TOOL(x) ? 1 : 0) == tool && !SEC_GONE(x)) break;
  }
  S.sec = SEC_ORDER[k];
  S.scroll = (float)*cur_sel();
}

/* Cover Flow infini : seulement en navigation (pas en deplacement d'un jeu), 2 jeux ou plus */
static int flow_looping(void) {
  return S.menu.flow_loop && (view_now() == VIEW_FLOW || view_now() == VIEW_FAN) && S.mode == MODE_BROWSE && S.nentries >= 2;
}
static void move_cursor(int dx, int dy) {
  if (S.mode == MODE_CONTEXT) { S.csel = (S.csel + dy + S.nchoices) % S.nchoices; return; }
  if (S.mode == MODE_KEYBOARD) {
    S.kb_row = (S.kb_row + dy + 6) % 6;
    int max = S.kb_row == KB_SPECIAL_ROW ? 4 : 10;
    if (dy && S.kb_row == KB_SPECIAL_ROW) S.kb_col = S.kb_col * 4 / 10;
    else if (dy && S.kb_row - dy == KB_SPECIAL_ROW) S.kb_col = S.kb_col * 10 / 4 + 1;
    S.kb_col = (S.kb_col + dx + max) % max;
    return;
  }
  int *sel = cur_sel();
  int cc = cs_cols();
  if (dy && cc) {                                /* menu de console en grille (Wii, PS2) */
    if (S.mode != MODE_BROWSE) return;
    int ns = *sel + dy * cc;
    if (ns >= S.nentries && *sel / cc < (S.nentries - 1) / cc) ns = S.nentries - 1;
    if (ns < 0 || ns >= S.nentries) return;
    *sel = ns;
    return;
  }
  if (dy && view_now() == VIEW_GRID) {
    if (S.mode != MODE_BROWSE) return;            /* en deplacement : gauche / droite seulement */
    int ns = *sel + dy * GRID_COLS;
    if (ns >= S.nentries && *sel / GRID_COLS < (S.nentries - 1) / GRID_COLS) ns = S.nentries - 1;
    if (ns < 0 || ns >= S.nentries) return;
    *sel = ns;
    S.sel_anim = 0.3f;
    return;
  }
  if (dy) return;
  int ns = *sel + dx;
  if ((ns < 0 || ns >= S.nentries) && flow_looping()) {   /* Cover Flow infini : on repart de l'autre bout */
    ns = (ns + S.nentries) % S.nentries;
    S.scroll -= dx * S.nentries;                 /* le defilement continue dans le meme sens */
  }
  if (ns < 0 || ns >= S.nentries) return;
  *sel = ns;
  S.sel_anim = 0.3f;
}


/* version qui tourne (L5_VERSION_TEST : essais sur PC) */
static const char *run_version(void) {
  const char *e = getenv("L5_VERSION_TEST");
  return e && *e ? e : L5_VERSION;
}



/* ------------------------------------------------------------------ */
/* Catalogue de payloads : liste publique ps5-payloads-mirror (la meme  */
/* que Payload Manager). Chaque fichier est verifie par son empreinte   */
/* SHA-256 avant d'etre installe dans /data/payloads ; rien n'est       */
/* envoye tout seul, l'envoi reste un choix (✕ dans la section).        */
/* ------------------------------------------------------------------ */
#define PCAT_URL "https://itsplk.github.io/ps5-payloads-mirror/payloads_v2.json"
typedef struct { char name[64], file[96], url[400], sha[72], ver[24], cat[48], desc[160]; SDL_Texture *tex; int tried; } PCat;
static struct {
  PCat *it, *next; int n, next_n;
  SDL_atomic_t ready, job_ready;                 /* resultats du fil, traites par l'ecran */
  volatile int state;                            /* 0 rien, 1 chargement, 2 pret, 3 erreur */
  volatile int job;                              /* 1 : telechargement en cours */
  int job_ok, job_idx, offline, sel, top;
  Uint32 loaded_at;
  char err[120], job_msg[160], job_file[96];
} PCT;

static void pcat_file_name(const char *name, char *out, size_t n) {   /* nom de fichier sur : <nom>.elf */
  size_t k = 0;
  for (const char *p = name; *p && k + 5 < n; p++)
    out[k++] = (isalnum((unsigned char)*p) || *p == '-' || *p == '_' || *p == '.') ? *p : '_';
  if (!k) out[k++] = 'p';
  snprintf(out + k, n - k, ".elf");
}

static int pcat_parse(json_t *j, PCat **out) {
  *out = NULL;
  int n = 0;
  size_t i; json_t *v;
  json_array_foreach(json_object_get(j, "payloads"), i, v) {
    const char *nm = json_string_value(json_object_get(v, "name"));
    const char *url = json_string_value(json_object_get(v, "url"));
    const char *sha = json_string_value(json_object_get(v, "checksum"));
    if (!nm || !*nm || !url || strncmp(url, "https://", 8) || !sha || strlen(sha) != 64) continue;
    if (payload_hidden(nm)) continue;            /* inutile dans un launcher */
    int hex = 1;
    for (const char *p = sha; *p; p++) if (!isxdigit((unsigned char)*p)) hex = 0;
    if (!hex) continue;
    PCat *r = realloc(*out, sizeof **out * (n + 1));
    if (!r) break;
    *out = r;
    PCat *c = &r[n++];
    memset(c, 0, sizeof *c);
    snprintf(c->name, sizeof c->name, "%s", nm);
    pcat_file_name(nm, c->file, sizeof c->file);
    snprintf(c->url, sizeof c->url, "%s", url);
    for (int k = 0; k < 64; k++) c->sha[k] = (char)tolower((unsigned char)sha[k]);
    const char *s;
    if ((s = json_string_value(json_object_get(v, "version")))) snprintf(c->ver, sizeof c->ver, "%s", s);
    if ((s = json_string_value(json_object_get(v, "category")))) snprintf(c->cat, sizeof c->cat, "%s", s);
    if ((s = json_string_value(json_object_get(v, "description")))) snprintf(c->desc, sizeof c->desc, "%s", s);
  }
  return n;
}

static void pcat_save(const char *name, const unsigned char *d, size_t n) {
  char p[PATH_LEN], t[PATH_LEN + 8];
  snprintf(p, sizeof p, "%s/cache/%s", plat_data_dir(), name);
  snprintf(t, sizeof t, "%s.tmp", p);
  FILE *f = fopen(t, "wb");
  size_t w = f ? fwrite(d, 1, n, f) : 0;
  if (f) fclose(f);
  if (w != n || rename(t, p)) remove(t);
}

/* Payloads absents de la liste officielle : pris directement dans les releases GitHub de leur
   auteur (derniere version, empreinte fournie par GitHub), au meme format que la liste. */
static const struct { const char *repo, *name, *cat, *desc; } PCAT_GH[] = {
  { "HSgod/ps5-fpsunlocker-gta6", "GTAVI.UnlockFPS", "Utilities & Tools",
    "Unlocks the 30 FPS cap of GTA VI and sets the render resolution (load it before starting the game)" },
};
static void pcat_extra(PCat **it, int *cnt) {
  json_t *list = json_array();
  for (size_t i = 0; i < sizeof PCAT_GH / sizeof PCAT_GH[0]; i++) {
    char api[200];
    snprintf(api, sizeof api, "https://api.github.com/repos/%s/releases/latest", PCAT_GH[i].repo);
    unsigned char *d; size_t n;
    if (plat_https_get(api, &d, &n, 1 << 20) != 200) continue;
    json_t *j = json_loadb((const char *)d, n, 0, NULL), *a;
    free(d);
    const char *tag = json_string_value(json_object_get(j, "tag_name"));
    size_t k;
    json_array_foreach(json_object_get(j, "assets"), k, a) {
      const char *nm = json_string_value(json_object_get(a, "name"));
      const char *u = json_string_value(json_object_get(a, "browser_download_url"));
      const char *dg = json_string_value(json_object_get(a, "digest"));
      size_t l = nm ? strlen(nm) : 0;
      if (!u || !dg || strncmp(dg, "sha256:", 7) || l < 5 || strcasecmp(nm + l - 4, ".elf")) continue;
      json_array_append_new(list, json_pack("{s:s, s:s, s:s, s:s, s:s, s:s}", "name", PCAT_GH[i].name, "url", u,
                                            "checksum", dg + 7, "version", tag ? tag : "", "category", PCAT_GH[i].cat,
                                            "description", PCAT_GH[i].desc));
      break;
    }
    json_decref(j);
  }
  json_t *root = json_pack("{s:o}", "payloads", list);
  if (json_array_size(list)) {                   /* gardee pour le mode sans reseau */
    char p[PATH_LEN];
    snprintf(p, sizeof p, "%s/cache/payloads_extra.json", plat_data_dir());
    json_dump_file(root, p, 0);
  } else {
    char p[PATH_LEN];
    snprintf(p, sizeof p, "%s/cache/payloads_extra.json", plat_data_dir());
    json_decref(root);
    root = json_load_file(p, 0, NULL);
  }
  PCat *ex = NULL;
  int ne = pcat_parse(root, &ex);
  json_decref(root);
  if (ne > 0) {
    PCat *r = realloc(*it, sizeof **it * (size_t)(*cnt + ne));
    if (r) { memcpy(r + *cnt, ex, sizeof *ex * (size_t)ne); *it = r; *cnt += ne; }
  }
  free(ex);
}

static int pcat_fetch_thread(void *u) {
  (void)u;
  unsigned char *d; size_t n;
  PCat *it = NULL;
  int cnt = 0, offline = 0;
  long code = plat_https_get(PCAT_URL, &d, &n, 2 << 20);
  if (code == 200) {
    json_t *j = json_loadb((const char *)d, n, 0, NULL);
    cnt = pcat_parse(j, &it);
    if (cnt) {
      pcat_save("payloads_index.json", d, n);
      const char *iu = json_string_value(json_object_get(j, "icons_url"));
      char iurl[400] = "";
      if (iu && !strncmp(iu, "https://", 8)) snprintf(iurl, sizeof iurl, "%s", iu);
      else if (iu && *iu && *iu != '/' && !strstr(iu, "..") && !strchr(iu, ':')) {   /* relative a la liste */
        const char *sl = strrchr(PCAT_URL, '/');
        snprintf(iurl, sizeof iurl, "%.*s/%s", (int)(sl - PCAT_URL), PCAT_URL, iu);
      }
      unsigned char *id; size_t in;
      if (iurl[0] && plat_https_get(iurl, &id, &in, 8 << 20) == 200) {
        json_t *ij = json_loadb((const char *)id, in, 0, NULL);
        if (json_is_object(json_object_get(ij, "icons"))) pcat_save("payloads_icons.json", id, in);
        json_decref(ij);
        free(id);
      }
    }
    json_decref(j);
    free(d);
  }
  if (!cnt) {                                    /* pas de reseau : derniere liste connue */
    char p[PATH_LEN];
    snprintf(p, sizeof p, "%s/cache/payloads_index.json", plat_data_dir());
    json_t *j = json_load_file(p, 0, NULL);
    cnt = pcat_parse(j, &it);
    json_decref(j);
    offline = cnt > 0;
  }
  if (cnt) pcat_extra(&it, &cnt);               /* payloads pris chez leur auteur (GitHub) */
  PCT.next = it; PCT.next_n = cnt; PCT.offline = offline;
  if (!cnt) snprintf(PCT.err, sizeof PCT.err, "%s", code ? "La liste des payloads est illisible" : "Pas d'accès à Internet");
  SDL_AtomicSet(&PCT.ready, 1);
  return 0;
}

static void pcat_fetch(void) {
  if (PCT.state == 1) return;
  PCT.state = 1;
  SDL_Thread *t = SDL_CreateThread(pcat_fetch_thread, "l5catalog", NULL);
  if (t) SDL_DetachThread(t); else { PCT.state = 3; snprintf(PCT.err, sizeof PCT.err, "Pas de fil disponible"); }
}

/* telecharge un payload dans /data/payloads, empreinte SHA-256 verifiee (0 : installe) */
static int pcat_download(const PCat *c, const char *source, char *msg, size_t mn) {
  unsigned char *d; size_t n;
  int ok = 0;
  long code = plat_https_get(c->url, &d, &n, 64 << 20);
  if (code != 200) snprintf(msg, mn, "%s", code ? "Téléchargement refusé" : "Téléchargement interrompu");
  else {
    char hex[65];
    sha256_hex(d, n, hex);
    if (strcmp(hex, c->sha) || n < 4 || memcmp(d, "\x7f" "ELF", 4)) {
      snprintf(msg, mn, "%s", "Empreinte incorrecte : fichier refusé");
      plat_log("catalogue : empreinte incorrecte pour %s, fichier refuse", c->name);
    } else {
      char dir[PATH_LEN], dst[PATH_LEN + 100], tmp[PATH_LEN + 110], side[PATH_LEN + 110];
      snprintf(dir, sizeof dir, "%s/data/payloads", plat_root());
      mkdir(dir, 0755);
      snprintf(dst, sizeof dst, "%s/%s", dir, c->file);
      snprintf(tmp, sizeof tmp, "%s.tmp", dst);
      snprintf(side, sizeof side, "%s.json", dst);
      FILE *f = fopen(tmp, "wb");
      size_t w = f ? fwrite(d, 1, n, f) : 0;
      if (f) fclose(f);
      if (w == n && !rename(tmp, dst)) {
        json_t *m = json_pack("{s:s, s:s, s:s, s:s, s:s, s:s, s:s}", "name", c->name, "id", c->name, "filename", c->file,
                              "version", c->ver, "category", c->cat, "description", c->desc, "source", source);
        if (m) { json_dump_file(m, side, JSON_INDENT(2)); json_decref(m); }
        ok = 1;
        plat_log("catalogue : %s %s installe (%zu octets, empreinte verifiee)", c->name, c->ver, n);
      } else {
        remove(tmp);
        snprintf(msg, mn, "%s", "Écriture impossible dans /data/payloads");
      }
    }
    free(d);
  }
  return ok ? 0 : -1;
}

static int pcat_job_thread(void *u) {
  PCat *c = u;
  int ok = !pcat_download(c, strstr(c->url, "/ps5-payloads-mirror/") ? "ps5-payloads-mirror" : "github", PCT.job_msg, sizeof PCT.job_msg);
  PCT.job_ok = ok;
  snprintf(PCT.job_file, sizeof PCT.job_file, "%s", c->file);
  free(c);
  SDL_AtomicSet(&PCT.job_ready, 1);
  return 0;
}

static int find_elfldr(char *out, size_t n);
static int is_elf_file(const char *p);

/* nom de base d'un payload : nom de fichier sans version ni extension, en minuscules
   (« kstuff-lite_v1.11.elf » et « kstuff-lite.elf » -> kstuff-lite, « ShadowMountPlus_1.7.elf »
   -> shadowmountplus) ; kstuff et kstuff-lite restent distincts. Vide si trop court. */
static void pay_family(const char *path, char *k, size_t n) {
  const char *b = strrchr(path, '/');
  b = b ? b + 1 : path;
  size_t i = 0;
  for (; b[i] && i + 1 < n; i++) k[i] = (char)tolower((unsigned char)b[i]);
  k[i] = 0;
  char *e = strstr(k, ".elf"); if (!e) e = strstr(k, ".bin");
  if (e) *e = 0;
  if ((e = strstr(k, " ("))) *e = 0;             /* « nom (1).elf » : copie telechargee deux fois */
  if ((e = strchr(k, '_'))) *e = 0;              /* « nom_v1.2 » */
  for (e = k; *e; e++)                           /* « nom-v1.2 », « nom-1.2 » */
    if (*e == '-' && (isdigit((unsigned char)e[1]) || (e[1] == 'v' && isdigit((unsigned char)e[2])))) { *e = 0; break; }
  if (strlen(k) < 3) k[0] = 0;
}

/* une seule entree du catalogue dans cette famille : on peut s'y fier pour reconnaitre un
   payload renomme (sinon, kstuff et kstuff-lite par exemple, seul le nom exact compte) */
static int pcat_family_unique(const PCat *c, char *key, size_t n) {
  pay_family(c->file, key, n);
  if (!key[0]) return 0;
  int same = 0;
  for (int i = 0; i < PCT.n; i++) {
    char k[64];
    pay_family(PCT.it[i].file, k, sizeof k);
    same += !strcmp(k, key);
  }
  return same == 1;
}

static App *pcat_installed(const PCat *c) {      /* deja present : copie de Launcher5 d'abord, sinon d'un autre gestionnaire */
  App *other = NULL, *fam = NULL;
  char key[64];
  int unique = pcat_family_unique(c, key, sizeof key);
  for (int i = 0; i < S.menu.napps; i++) {
    App *a = &S.menu.apps[i];
    if (a->kind != KIND_PAYLOAD) continue;
    const char *b = strrchr(a->path, '/');
    if (!strcasecmp(a->title, c->name) || (b && !strcasecmp(b + 1, c->file))) {
      if (pay_ours(a)) return a;
      if (!other) other = a;
    } else if (unique && !fam && !pay_shadowed(a)) { /* meme payload sous un autre nom de fichier */
      char k[64];
      pay_family(a->path, k, sizeof k);
      if (!strcmp(k, key)) fam = a;
    }
  }
  return other ? other : fam;
}

static void pcat_install(int i) {
  if (i < 0 || i >= PCT.n) return;
  if (PCT.job) { toast("Un téléchargement est déjà en cours"); return; }
  PCat *c = &PCT.it[i];
  App *a = pcat_installed(c);
  if (a && a->ver[0] && !strcmp(a->ver, c->ver)) {
    plat_log("catalogue : %s deja a jour (%s, %s)", c->name, a->path, a->ver);
    toast("Déjà à jour");
    return;
  }
  if (a) plat_log("catalogue : %s deja present (%s), mise a jour", c->name, a->path);
  else plat_log("catalogue : installation de %s (%s)", c->name, c->file);
  PCat *copy = malloc(sizeof *copy);
  if (!copy) return;
  *copy = *c;
  copy->tex = NULL;
  PCT.job = 1; PCT.job_idx = i; PCT.job_msg[0] = 0;
  SDL_Thread *t = SDL_CreateThread(pcat_job_thread, "l5install", copy);
  if (t) SDL_DetachThread(t); else { free(copy); PCT.job = 0; toast("Pas de fil disponible"); }
}

static void pcat_free(PCat *it, int n) {
  for (int i = 0; i < n; i++) if (it[i].tex) SDL_DestroyTexture(it[i].tex);
  free(it);
}

/* resultats des fils, dans le fil de l'ecran */
static void pcat_poll(void) {
  if (SDL_AtomicGet(&PCT.ready)) {
    SDL_AtomicSet(&PCT.ready, 0);
    if (PCT.next_n) {
      pcat_free(PCT.it, PCT.n);
      PCT.it = PCT.next; PCT.n = PCT.next_n;
      PCT.state = 2; PCT.loaded_at = SDL_GetTicks();
      if (PCT.sel >= PCT.n) PCT.sel = PCT.n - 1;
      payload_icons_reset();                     /* icones de la nouvelle liste */
    } else PCT.state = 3;
    PCT.next = NULL; PCT.next_n = 0;
  }
  if (SDL_AtomicGet(&PCT.job_ready)) {
    SDL_AtomicSet(&PCT.job_ready, 0);
    PCT.job = 0;
    if (PCT.job_ok) {
      char id[ID_LEN];
      snprintf(id, sizeof id, "elf:%.35s", PCT.job_file);
      App *a = menu_find_app(&S.menu, id);
      Uint64 t0 = SDL_GetPerformanceCounter();
      if (!a) {                                  /* nouveau payload : il rejoint la section (une mise a jour n'a pas besoin de tout relire) */
        scan_all(&S.menu);
        a = menu_find_app(&S.menu, id);
      }
      if (a && PCT.job_idx < PCT.n) {            /* deja connu (mise a jour) : fiche et jaquette refaites */
        PCat *c = &PCT.it[PCT.job_idx];
        snprintf(a->title, sizeof a->title, "%s", c->name);
        snprintf(a->ver, sizeof a->ver, "%s", c->ver);
        snprintf(a->cat, sizeof a->cat, "%s", c->cat);
        snprintf(a->desc, sizeof a->desc, "%s", c->desc);
        payload_icon_path(c->file, c->name, a->icon, sizeof a->icon);
        if (a->boxtex) { SDL_DestroyTexture(a->boxtex); a->boxtex = NULL; }
        a->box_state = 0; a->box_pref = 0;
        drop_tiles(a);
      }
      double ms = (SDL_GetPerformanceCounter() - t0) * 1000.0 / SDL_GetPerformanceFrequency();
      if (ms > 30) plat_log("lenteur : fin d'installation en %.0f ms", ms);
      char msg[200];
      snprintf(msg, sizeof msg, tr("« %s » installé  ·  empreinte vérifiée"), PCT.job_idx < PCT.n ? PCT.it[PCT.job_idx].name : "");
      toast(msg);
      sfx(SFX_OK);
    } else {
      toast(PCT.job_msg[0] ? PCT.job_msg : "Installation impossible"); sfx(SFX_ERROR);
    }
  }
}

static void open_catalog(void) {
  S.mode = MODE_CATALOG;
  if (PCT.state != 1 && (PCT.state != 2 || SDL_GetTicks() - PCT.loaded_at > 30 * 60 * 1000)) pcat_fetch();
}

/* essai / demonstration : va sur le premier payload qui a une mise a jour et l'installe */
static void pcat_update_first(void) {
  for (int i = 0; i < PCT.n; i++) {
    PCat *c = &PCT.it[i];
    App *a = pcat_installed(c);
    if (a && a->ver[0] && strcmp(a->ver, c->ver) && !payload_excluded(c->name) && !payload_excluded(c->url)) {
      PCT.sel = i;
      plat_log("essai : mise a jour de %s (%s -> %s)", c->name, a->ver, c->ver);
      pcat_install(i);
      return;
    }
  }
  toast("Tous tes payloads sont à jour");
}

static int pcat_rows(void) { return (H - 120 - 150 - 90) / 100; }

static void catalog_input(int in) {
  int vis = pcat_rows();
  switch (in) {
  case IN_UP: if (PCT.sel > 0) PCT.sel--; break;
  case IN_DOWN: if (PCT.sel < PCT.n - 1) PCT.sel++; break;
  case IN_L1: PCT.sel = PCT.sel > vis ? PCT.sel - vis : 0; break;
  case IN_R1: PCT.sel = PCT.sel + vis < PCT.n ? PCT.sel + vis : PCT.n - 1; break;
  case IN_OK: if (PCT.state == 2) pcat_install(PCT.sel); break;
  case IN_BACK: case IN_MENU: S.mode = MODE_BROWSE; break;
  }
  if (PCT.sel < 0) PCT.sel = 0;
}

static void draw_catalog(void) {
  int px = 90, py = 60, pw = W - 180, ph = H - 120;
  glass_panel(px, py, pw, ph);
  draw_text(S.f48, "Catalogue de payloads", px + 50, py + 34, 0xffffff, 0, pw - 100);
  char sub[200];
  snprintf(sub, sizeof sub, "%s%s", tr("Liste publique ps5-payloads-mirror  ·  chaque fichier est vérifié (SHA-256) avant installation"),
           PCT.offline ? tr("  ·  hors ligne : dernière liste connue") : "");
  draw_text(S.f22, sub, px + 52, py + 104, 0x9aa4b5, 0, pw - 100);
  draw_text(S.f22, "✕  Installer / mettre à jour      ○  Fermer      L1 R1  Page", px + 52, py + ph - 56, 0x9aa4b5, 0, 0);
  if (PCT.state == 1 && !PCT.n) { draw_text(S.f36, "Chargement de la liste…", W / 2, H / 2 - 20, 0xffffff, 1, 0); return; }
  if (PCT.state == 3 && !PCT.n) { draw_text(S.f36, PCT.err, W / 2, H / 2 - 20, 0xffffff, 1, pw - 100); return; }
  int vis = pcat_rows(), rh = 100, y0 = py + 150;
  if (PCT.sel < PCT.top) PCT.top = PCT.sel;
  if (PCT.sel >= PCT.top + vis) PCT.top = PCT.sel - vis + 1;
  for (int r = 0; r < vis && PCT.top + r < PCT.n; r++) {
    int i = PCT.top + r, y = y0 + r * rh, x = px + 40;
    PCat *c = &PCT.it[i];
    if (i == PCT.sel) {
      fill_round(px + 24, y - 6, pw - 48, rh - 8, 16, S.th->accent, 45);
      outline_round(px + 24, y - 6, pw - 48, rh - 8, 16, 2, S.th->accent, 200);
    }
    if (!c->tried) {                             /* icone : celle du depot, sinon symbole de la categorie */
      c->tried = 1;
      char p[PATH_LEN];
      if (!payload_icon_path(c->file, c->name, p, sizeof p)) c->tex = load_tex(p);
    }
    if (c->tex) {
      int tw, th;
      SDL_QueryTexture(c->tex, NULL, NULL, &tw, &th);
      int dh = 76, dw = tw * dh / (th ? th : 1);
      if (dw > 120) { dw = 120; dh = th * dw / (tw ? tw : 1); }
      SDL_Rect d = { x + (120 - dw) / 2, y + (76 - dh) / 2 + 4, dw, dh };
      SDL_RenderCopy(S.r, c->tex, NULL, &d);
    } else {
      App tmp;
      memset(&tmp, 0, sizeof tmp);
      tmp.kind = KIND_PAYLOAD;
      snprintf(tmp.cat, sizeof tmp.cat, "%s", c->cat);
      uint32_t col; const char *g;
      payload_style(&tmp, &col, &g);
      fill_round(x + 10, y + 4, 100, 76, 14, shade(col, 0.6f), 255);
      draw_text(S.f36, g, x + 60, y + 18, 0xffffff, 1, 0);
    }
    int tx = x + 150, sw = 300;
    draw_text(S.f30, c->name, tx, y + 4, 0xffffff, 0, pw - 150 - sw - 120);
    char line[260];
    int bad = payload_excluded(c->name) || payload_excluded(c->url);   /* mode repos */
    if (bad) snprintf(line, sizeof line, "⊘ %s", tr("Incompatible avec Launcher5 : demande le mode repos"));
    else snprintf(line, sizeof line, "%s%s%s%s%s", c->ver, c->ver[0] && c->cat[0] ? "  ·  " : "", c->cat, c->desc[0] ? "  ·  " : "", c->desc);
    draw_text(S.f22, line, tx, y + 46, bad ? 0xff6b6b : 0xc9d1dc, 0, pw - 150 - sw - 120);
    /* etat */
    App *a = pcat_installed(c);
    char st[96];
    uint32_t sc;
    int filled;
    if (PCT.job && PCT.job_idx == i) { snprintf(st, sizeof st, "%s", tr("Téléchargement…")); sc = 0xffc53d; filled = 0; }
    else if (!a) { snprintf(st, sizeof st, "%s", tr("Installer")); sc = S.th->accent; filled = 1; }
    else if (a->ver[0] && strcmp(a->ver, c->ver)) { snprintf(st, sizeof st, tr("Mise à jour  %s"), c->ver); sc = 0xffc53d; filled = 1; }
    else if (a->ver[0]) { snprintf(st, sizeof st, tr("Installé  %s"), a->ver); sc = 0x2ecc71; filled = 0; }
    else { snprintf(st, sizeof st, "%s", tr("Installé")); sc = 0x2ecc71; filled = 0; }
    int stw = text_w(S.f22, st) + 40, sx = px + pw - 60 - stw;
    if (filled) fill_round(sx, y + 18, stw, 44, 22, sc, 235);
    else outline_round(sx, y + 18, stw, 44, 22, 2, sc, 230);
    draw_text(S.f22, st, sx + stw / 2, y + 26, filled ? 0x0a0a12 : sc, 1, 0);
  }
  if (PCT.n > vis) {                             /* barre de defilement */
    int bx = px + pw - 22, bh = vis * rh, kh = bh * vis / PCT.n, ky = y0 + (bh - kh) * PCT.top / (PCT.n - vis);
    fill_round(bx, y0, 6, bh, 3, 0xffffff, 40);
    fill_round(bx, ky, 6, kh, 3, S.th->accent, 220);
  }
}

/* fichier ecrit en entier ou pas du tout */
static int write_atomic(const char *path, const void *d, size_t n) {
  char tmp[PATH_LEN + 200];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) return -1;
  size_t w = fwrite(d, 1, n, f);
  if (fclose(f) || w != n || rename(tmp, path)) { remove(tmp); return -1; }
  return 0;
}

/* ------------------------------------------------------------------ */
/* Payload Manager : Launcher5 y est installe depuis sa source, avec    */
/* son icone et ses mises a jour. Demande une seule fois.               */
/* ------------------------------------------------------------------ */
static struct {
  SDL_mutex *mx;
  PmInfo info;
  SDL_atomic_t busy;                             /* installation en cours */
  SDL_atomic_t done;                             /* 1 reussie, 2 ratee : a annoncer */
  const char *err;
  int ask, sel;                                  /* fenetre a ouvrir (1 : deux choix, 2 : demarrage seul) ; ligne choisie */
  int rows, yes[2], al;                          /* lignes affichees ; 1 = Oui par ligne ; demarrage demande */
  Uint32 t;
} PM;

static void pm_get(PmInfo *p) {
  if (PM.mx) SDL_LockMutex(PM.mx);
  *p = PM.info;
  if (PM.mx) SDL_UnlockMutex(PM.mx);
}
static int pm_refresh(void) {
  PmInfo p;
  pm_look(&p);
  SDL_LockMutex(PM.mx);
  PM.info = p;
  SDL_UnlockMutex(PM.mx);
  return p.state;
}

/* Mises a jour : Payload Manager les installe ; Launcher5 lui demande seulement s'il y en a une */
static struct { SDL_atomic_t busy, done; int res, loud; char ver[40]; } UPC;   /* res : -1 muet, 0 absent, 1 a jour, 2 disponible */
static int upc_thread(void *u) {
  (void)u;
  char v[40] = "";
  int r = pm_check(v, sizeof v);
  snprintf(UPC.ver, sizeof UPC.ver, "%s", v[0] == 'v' ? v + 1 : v);
  UPC.res = r;
  SDL_AtomicSet(&UPC.busy, 0);
  SDL_AtomicSet(&UPC.done, 1);
  return 0;
}
static void upc_start(int loud) {
  if (SDL_AtomicGet(&UPC.busy)) return;
  UPC.loud = loud;
  SDL_AtomicSet(&UPC.busy, 1);
  SDL_Thread *t = SDL_CreateThread(upc_thread, "l5upd", NULL);
  if (t) SDL_DetachThread(t); else SDL_AtomicSet(&UPC.busy, 0);
}
static void upc_poll(void) {                     /* reponse : dite (toujours si demandee, sinon seulement une nouvelle version) */
  if (!SDL_AtomicGet(&UPC.done)) return;
  SDL_AtomicSet(&UPC.done, 0);
  char msg[200];
  if (UPC.res == 2) snprintf(msg, sizeof msg, tr("Launcher5 v%s est disponible : mets-le à jour dans Payload Manager"), UPC.ver);
  else if (!UPC.loud) return;
  else if (UPC.res == 1) snprintf(msg, sizeof msg, tr("Launcher5 est à jour (v%s)"), run_version());
  else if (UPC.res == 0) snprintf(msg, sizeof msg, "%s", tr("Launcher5 n'est pas dans Payload Manager : ajoute son dépôt"));
  else snprintf(msg, sizeof msg, "%s", tr("Payload Manager ne répond pas"));
  toast(msg);
}

/* au demarrage : attend Payload Manager (il peut s'ouvrir apres nous), lui demande s'il y a une
   nouvelle version s'il est relie, sinon prepare la question */
static int pm_watch(void *u) {
  (void)u;
  char mark[PATH_LEN];
  snprintf(mark, sizeof mark, "%s/cache/payload-manager", plat_data_dir());
  SDL_Delay(getenv("L5_PM_PORT") ? 200 : 8000);
  for (int i = 0; i < 40 && pm_refresh() == PM_ABSENT; i++) SDL_Delay(15000);
  PmInfo p;
  pm_get(&p);
  if (p.state == PM_LIBRE) {
    if (access(mark, F_OK)) PM.ask = 1;          /* jamais demande */
    return 0;
  }
  if (p.state == PM_RELIE && !SDL_AtomicGet(&UPC.busy)) {
    SDL_AtomicSet(&UPC.busy, 1);
    UPC.loud = 0;
    upc_thread(NULL);
  }
  return 0;
}
static void pm_boot(void) {
  if (!PM.mx && !(PM.mx = SDL_CreateMutex())) return;
  SDL_Thread *t = SDL_CreateThread(pm_watch, "payload manager", NULL);
  if (t) SDL_DetachThread(t);
}

static int pm_link_thread(void *u) {
  (void)u;
  PmInfo p;
  pm_refresh();                                  /* etat du moment : la copie a pu changer */
  pm_get(&p);
  PM.err = p.state == PM_ABSENT ? "Payload Manager ne répond pas" : p.state == PM_RELIE ? NULL : pm_link(p.slot, PM.al);
  pm_refresh();
  SDL_AtomicSet(&PM.busy, 0);
  SDL_AtomicSet(&PM.done, PM.err ? 2 : 1);
  return 0;
}

/* Premiere ouverture : deux questions separees, « Non » choisi d'avance pour chacune.
   1) Payload Manager (s'il est la)  2) demarrage avec la console. Rien sans un vrai choix. */
static void pm_open_rows(int rows) {
  PM.ask = 0; PM.rows = rows; PM.sel = 0; PM.yes[0] = PM.yes[1] = 0;
  PM.t = SDL_GetTicks(); S.mode = MODE_PLDMGR;
}
static void pm_open(void) { pm_open_rows(2); }

static void pm_mark(const char *name) {           /* reponse donnee : la question ne revient plus toute seule */
  char mark[PATH_LEN];
  snprintf(mark, sizeof mark, "%s/%s", plat_data_dir(), name);
  FILE *f = fopen(mark, "w");
  if (f) fclose(f);
}

static void pm_input(int in) {
  if (SDL_AtomicGet(&PM.busy)) { if (in == IN_BACK) S.mode = MODE_BROWSE; return; }   /* ○ : la suite se fait derriere */
  if (SDL_GetTicks() - PM.t < 600) return;       /* appui destine a l'ecran precedent */
  if (in == IN_LEFT || in == IN_RIGHT) { PM.yes[0] = in == IN_LEFT; return; }
  if (in != IN_OK && in != IN_BACK) return;
  pm_mark("cache/payload-manager");
  S.mode = MODE_BROWSE;
  if (in == IN_BACK || !PM.yes[0]) {
    plat_log("installation : rien d'ajoute");
    toast(tr("Rien n'a été ajouté  ·  Réglages › Payloads pour changer d'avis"));
    return;
  }
  PM.al = 0;
  {
    plat_log("installation : Payload Manager oui");
    SDL_AtomicSet(&PM.busy, 1);
    S.mode = MODE_PLDMGR;
    SDL_Thread *t = SDL_CreateThread(pm_link_thread, "payload manager", NULL);
    if (t) SDL_DetachThread(t);
    else { SDL_AtomicSet(&PM.busy, 0); S.mode = MODE_BROWSE; }
  }
}

static void draw_pm_row(int y, int px, int pw, int row, const char *title, const char *sub) {
  int cx = px + pw / 2;
  draw_text(S.f36, title, cx, y, 0xffffff, 1, pw - 100);
  if (*sub) draw_text(S.f22, sub, cx, y + 58, 0x9aa4b5, 1, pw - 100);
  static const char *const LAB[2] = { "Oui", "Non" };
  int bw = 400, bh = 76, gap = 40, bx = cx - bw - gap / 2;
  for (int i = 0; i < 2; i++) {
    int x = bx + i * (bw + gap), pick = PM.yes[row] == !i;
    fill_round(x, y + 140, bw, bh, bh / 2, pick ? S.th->accent : 0x1b2130, pick ? 255 : 220);
    if (!pick) outline_round(x, y + 140, bw, bh, bh / 2, 2, 0xffffff, 50);
    draw_text(S.f30, LAB[i], x + bw / 2, y + 158, pick ? 0x0a0a12 : 0xffffff, 1, bw - 40);
  }
}

static void draw_pm(void) {
  int pw = 1180, ph = 480, px = (W - pw) / 2, py = (H - ph) / 2, cx = px + pw / 2, busy = SDL_AtomicGet(&PM.busy);
  glass_panel(px, py, pw, ph);
  draw_text(S.f48, "Installation de Launcher5", cx, py + 40, 0xffffff, 1, pw - 100);
  if (busy) {
    int bw = pw - 200, bx = px + 100, by = py + 300, kw = bw / 4;
    draw_text(S.f26, "Ajout à Payload Manager…", cx, py + 150, 0xffffff, 1, pw - 100);
    draw_text(S.f26, "Téléchargement…", cx, py + 232, 0xffffff, 1, pw - 100);
    fill_round(bx, by, bw, 12, 6, 0xffffff, 40);
    float k = (1 - cosf(SDL_GetTicks() % 2400 / 2400.0f * 6.2832f)) / 2;
    fill_round(bx + (int)((bw - kw) * k), by, kw, 12, 6, S.th->accent, 255);
    draw_text(S.f22, "○ continue en arrière-plan", cx, py + ph - 62, 0x9aa4b5, 1, pw - 100);
    return;
  }
  int y = py + 140, step = PM.rows == 2 ? PM.sel : 1;
  (void)step;
  draw_pm_row(y, px, pw, 0, "Ajouter à Payload Manager ?", "Oui : ajouté, avec son icône et ses mises à jour  ·  Non : rien n'est ajouté");
  draw_text(S.f22, "◀ ▶  Oui / Non      ✕  Valider      ○  Plus tard", cx, py + ph - 62, 0x9aa4b5, 1, pw - 100);
}

static void pm_poll(void) {                      /* a chaque image */
  int d = SDL_AtomicGet(&PM.done);
  if (d) {
    SDL_AtomicSet(&PM.done, 0);
    if (S.mode == MODE_PLDMGR) S.mode = MODE_BROWSE;
    toast(tr(d != 1 ? PM.err : PM.al ? "Launcher5 a été ajouté à Payload Manager et démarrera avec la console" : "Launcher5 a été ajouté à Payload Manager"));
  }
  upc_poll();
  if (PM.ask && S.boot_done && !S.saver_on && !S.launching && S.mode == MODE_BROWSE) {
    int rows = 2;
    pm_open_rows(rows);
    plat_log("installation : question affichee (%s)", rows == 2 ? "Payload Manager et demarrage" : "demarrage");
  }
}

/* ------------------------------------------------------------------ */
/* Menu Parametres : une vraie liste de reglages + une carte d'infos    */
/* ------------------------------------------------------------------ */
enum { SR_MYIMG, SR_SCROLL, SR_LOOP, SR_ONLINE, SR_SAVER, SR_SFX, SR_SFXPACK, SR_BOOT, SR_MUSIC, SR_RETURN, SR_HIDEIP,
       SR_UPDATE, SR_CONTROLS, SR_QUIT, SR_UNINSTALL, SR_PLDMGR, SR_COUNT };

/* Deux niveaux : les categories, puis les reglages de la categorie ranges sous des titres.
   set_row : reglage choisi (SR_COUNT sur une categorie, SR_QUIT sur « Quitter »). */
typedef struct { const char *icon, *label, *help; int n; struct { const char *head; int row; } it[8]; } SetCat;
static const SetCat SCAT[] = {
  { "◐", "Apparence", "Tes images, économiseur", 2,
    { { "Fonds", SR_MYIMG }, { "Au repos", SR_SAVER } } },
  { "▦", "Jeux", "Défilement, jaquettes", 3,
    { { "Défilement", SR_SCROLL }, { NULL, SR_LOOP }, { "Jaquettes", SR_ONLINE } } },
  { "♪", "Sons", "Volume, style des sons, ta musique", 4,
    { { "Dans le launcher", SR_SFX }, { NULL, SR_SFXPACK }, { "À l'ouverture", SR_BOOT }, { "Musique", SR_MUSIC } } },
  { "⚡", "Démarrage de Launcher5", "Retour après un jeu", 1,
    { { "À la fermeture d'un jeu", SR_RETURN } } },
  { "↻", "Mises à jour", "Par Payload Manager", 2,
    { { NULL, SR_UPDATE }, { NULL, SR_PLDMGR } } },
  { "✚", "Console et aide", "IP, manette, désinstallation", 3,
    { { "Console", SR_HIDEIP }, { "Aide", SR_CONTROLS }, { "Désinstallation", SR_UNINSTALL } } },
};
#define NSCAT (int)(sizeof SCAT / sizeof SCAT[0])
static int set_row = SR_COUNT, set_cat = -1, set_home, set_pos;   /* categorie ouverte, ligne de l'accueil, ligne dans la categorie */

static void set_sync(void) { set_row = set_cat >= 0 ? SCAT[set_cat].it[set_pos].row : set_home == NSCAT ? SR_QUIT : SR_COUNT; }

static const int SAVER_STEPS[] = { 0, 2, 5, 10, 30 };
static const char *PACK_NAMES[SFX_PACKS] = { "Néon", "Rétro 8-bit", "Doux", "Sci-fi", "Cristal" };
static const char *BOOT_NAMES[BOOT_SOUNDS] = { "Arpège néon", "Synthwave", "Console", "8-bit", "Hyperespace", "Aucun" };

static int wrap_step(int v, int d, int n) { return ((v + (d ? d : 1)) % n + n) % n; }

static void settings_change(int d, int activate) {
  switch (set_row) {
  case SR_MYIMG: if (activate) { cs_photo_forget(); toast(tr("Images relues")); } break;
  case SR_SCROLL: S.menu.scroll_style = ((S.menu.scroll_style + (d ? d : 1)) % 4 + 4) % 4; save(); break;
  case SR_LOOP: S.menu.flow_loop = !S.menu.flow_loop; save(); break;
  case SR_ONLINE:                              /* les boites sont refaites avec ou sans les officielles */
    S.menu.covers_online = !S.menu.covers_online;
    for (int i = 0; i < S.menu.napps; i++) {
      App *a = &S.menu.apps[i];
      if (a->box_state == 1) continue;
      if (a->boxtex) { SDL_DestroyTexture(a->boxtex); a->boxtex = NULL; }
      a->box_state = 0;
      drop_tiles(a);
    }
    if (BX.mx) { SDL_LockMutex(BX.mx); BX.offline = 0; SDL_UnlockMutex(BX.mx); }
    save();
    break;
  case SR_SAVER: {
    int i = 0;
    while (i < 5 && SAVER_STEPS[i] != S.menu.saver) i++;
    i = i >= 5 ? 2 : wrap_step(i, d, 5);
    S.menu.saver = SAVER_STEPS[i];
    save();
    break;
  }
  case SR_SFX: {
    Theme t = S.cur;
    int v = t.sfx + (d ? d : 1) * 10;
    if (!d && v > 100) v = 0;                    /* ✕ : fait le tour */
    t.sfx = v < 0 ? 0 : v > 100 ? 100 : v;
    apply_theme(&t);
    sfx(SFX_OK);                                 /* on entend le nouveau volume */
    break;
  }
  case SR_SFXPACK:                               /* on ecoute le style choisi tout de suite */
    S.menu.sfx_pack = wrap_step(S.menu.sfx_pack, d, SFX_PACKS);
    save();
    sfx(SFX_OK);
    break;
  case SR_BOOT:
    S.menu.boot_snd = wrap_step(S.menu.boot_snd, d, BOOT_SOUNDS);
    save();
    sfx(SFX_BOOT);
    break;
  case SR_MUSIC: {                               /* ◀ ▶ : aucune, toutes a la suite, ou un fichier de musique/ */
    scan_media_files();
    Theme t = S.cur;
    if (!S.nmusics) { t.music[0] = 0; apply_theme(&t); toast(tr("Copie tes musiques dans /data/launcher5/musique")); break; }
    int i = 0;
    if (!strcmp(t.music, "*")) i = 1;
    else for (int k = 0; k < S.nmusics; k++) if (!strcmp(S.musics[k], t.music)) i = k + 2;
    i = wrap_step(i, d ? d : 1, S.nmusics + 2);
    if (i == 0) t.music[0] = 0;
    else if (i == 1) snprintf(t.music, sizeof t.music, "*");
    else snprintf(t.music, sizeof t.music, "%s", S.musics[i - 2]);
    if (!t.volume) t.volume = 60;
    apply_theme(&t);
    break;
  }
  case SR_RETURN: plat_auto_return(!plat_auto_return(-1)); break;
  case SR_HIDEIP: S.menu.hide_ip = !S.menu.hide_ip; S.sys_t = 0; save(); break;
  case SR_UPDATE: if (activate) upc_start(1); break;   /* ✕ : la question a Payload Manager */
  case SR_PLDMGR: {                              /* ✕ : la meme fenetre qu'au premier demarrage */
    if (!activate) break;
    PmInfo p;
    pm_get(&p);
    if (SDL_AtomicGet(&PM.busy) || p.state == PM_LIBRE) pm_open();
    else if (p.state == PM_RELIE) toast(tr("Launcher5 est dans Payload Manager"));
    else toast(tr("Payload Manager ne répond pas"));
    break;
  }
  case SR_CONTROLS:
    if (activate) open_help(0);
    break;
  case SR_QUIT:
    if (activate) { App *a = menu_find_app(&S.menu, "sys:home"); if (a) launch(a); }
    break;
  case SR_UNINSTALL:
    if (activate) {
      S.nchoices = 0; S.csel = 0; S.quick = 0;
      snprintf(S.ctx_title, sizeof S.ctx_title, "%s", tr("Désinstaller Launcher5 ?"));
      add_choice("Désinstaller (garder mes réglages)", ACT_UNINST_KEEP);
      add_choice("Désinstaller et tout effacer", ACT_UNINST_ALL);
      S.mode = MODE_CONTEXT;
      sfx(SFX_OK);
    }
    break;
  }
}


/* ------------------------------------------------------------------ */
/* Chargeur ELF de la console (envoi des payloads)                     */
/* ------------------------------------------------------------------ */
static int is_elf_file(const char *p) {
  FILE *f = fopen(p, "rb");
  unsigned char m[4] = { 0 };
  size_t r = f ? fread(m, 1, 4, f) : 0;
  if (f) fclose(f);
  return r == 4 && !memcmp(m, "\x7f" "ELF", 4);
}


/* chargeur ELF officiel deja present sur la console (celui de l'utilisateur d'abord) */
static int find_elfldr(char *out, size_t n) {
  const char *cand[] = { "/data/ps5_autoloader/elfldr.elf", "/data/pldmgr/payloads/local/elfldr/elfldr-ps5.elf",
                         "/data/payloads/elfldr.elf", "/data/payloads/elfldr-ps5.elf" };
  for (size_t i = 0; i < sizeof cand / sizeof cand[0]; i++) {
    snprintf(out, n, "%s%s", plat_root(), cand[i]);
    if (is_elf_file(out)) return 0;
  }
  char dir[PATH_LEN];
  snprintf(dir, sizeof dir, "%s/data/pldmgr/payloads/repo", plat_root());
  DIR *d = opendir(dir);
  struct dirent *e;
  while (d && (e = readdir(d))) {
    if (strncasecmp(e->d_name, "elfldr@", 7)) continue;
    char sub[PATH_LEN + 80];
    snprintf(sub, sizeof sub, "%s/%s", dir, e->d_name);
    DIR *s = opendir(sub);
    struct dirent *f;
    while (s && (f = readdir(s))) {
      size_t l = strlen(f->d_name);
      if (l > 4 && !strcasecmp(f->d_name + l - 4, ".elf")) {
        snprintf(out, n, "%s/%s", sub, f->d_name);
        if (is_elf_file(out)) { closedir(s); closedir(d); return 0; }
      }
    }
    if (s) closedir(s);
  }
  if (d) closedir(d);
  return -1;
}


/* Desinstallation : le bootstrap ferme l'interface et desinstalle la tuile. */
static void uninstall(int all) {
  save();
  plat_log("desinstallation demandee (%s)", all ? "tout effacer" : "reglages gardes");
  toast("Désinstallation de Launcher5…");
  draw(); present();
  if (plat_uninstall(all)) { sfx(SFX_ERROR); toast("Désinstallation impossible"); }
}


/* renvoie 1 si la touche est prise par le menu */
/* ------------------------------------------------------------------ */
/* Etat de la console : ce qui tourne. kstuff et ShadowMount sont      */
/* lances par Payload Manager au demarrage de la console.              */
/* ------------------------------------------------------------------ */
enum { ST_OK, ST_WARN, ST_BAD };
static struct { int lvl; char what[64], detail[200]; } STL[6];
static int nstl;

static int proc_running(const char *procs, const char *prefix) {
  for (const char *l = procs; *l;) {
    const char *e = strchr(l, '\n');
    size_t len = e ? (size_t)(e - l) : strlen(l);
    char low[24];
    size_t k = 0;
    for (; k < len && k + 1 < sizeof low; k++) low[k] = (char)tolower((unsigned char)l[k]);
    low[k] = 0;
    if (!strncmp(low, prefix, strlen(prefix))) return 1;
    if (!e) break;
    l = e + 1;
  }
  return 0;
}

static void st_add(int lvl, const char *what, const char *detail) {
  if (nstl >= 6) return;
  STL[nstl].lvl = lvl;
  snprintf(STL[nstl].what, sizeof STL[nstl].what, "%s", tr(what));
  snprintf(STL[nstl].detail, sizeof STL[nstl].detail, "%s", tr(detail));
  nstl++;
}

static void status_refresh(void) {
  static char procs[24576];
  nstl = 0;
  if (plat_procs(procs, sizeof procs)) procs[0] = 0;
  int ks = proc_running(procs, "kstuff") || proc_running(procs, "etahen");
  int sm = proc_running(procs, "shadowmount") || port_open(8097);
  int pm = port_open(8084);
  st_add(pm ? ST_OK : ST_BAD, "Payload Manager", pm ? "Actif" : "Ne répond pas : lance-le pour démarrer tes payloads");
  st_add(ks ? ST_OK : ST_BAD, "kstuff (jeux et FPKG)", ks ? "Actif" : "Pas lancé : ajoute-le au démarrage de Payload Manager");
  st_add(sm ? ST_OK : ST_BAD, "Monteur de jeux (ShadowMount)", sm ? "Actif" : "Pas lancé : ajoute-le au démarrage de Payload Manager");
  char ldr[PATH_LEN];
  int has_ldr = !find_elfldr(ldr, sizeof ldr);
  st_add(has_ldr ? ST_OK : ST_WARN, "Chargeur ELF (elfldr)", has_ldr ? "Présent" : "Absent : les payloads ne pourront pas partir");
}

static int settings_input(int in) {
  int n = set_cat >= 0 ? SCAT[set_cat].n : NSCAT + 1, *pos = set_cat >= 0 ? &set_pos : &set_home;
  switch (in) {
  case IN_UP: if (*pos > 0) --*pos; set_sync(); return 1;
  case IN_DOWN: if (*pos < n - 1) ++*pos; set_sync(); return 1;
  case IN_LEFT: settings_change(-1, 0); return 1;
  case IN_RIGHT: settings_change(1, 0); return 1;
  case IN_OK:
    if (set_cat < 0 && set_home < NSCAT) { set_cat = set_home; set_pos = 0; set_sync(); }
    else settings_change(0, 1);
    return 1;
  case IN_BACK:
    if (set_cat < 0) return 0;
    set_cat = -1; set_sync();
    return 1;
  }
  return 0;
}

static void settings_value(int r, char *v, size_t n, int *toggle) {
  *toggle = -1;
  switch (r) {
  case SR_MUSIC:
    if (!S.cur.music[0]) snprintf(v, n, "%s", tr("Aucune"));
    else if (!strcmp(S.cur.music, "*")) snprintf(v, n, "%s", tr("Toutes, à la suite"));
    else snprintf(v, n, "%s", S.cur.music);
    break;
  case SR_SCROLL: {
    static const char *SCN[4] = { "Normal", "Doux", "Rapide", "Élastique" };
    snprintf(v, n, "%s", tr(SCN[S.menu.scroll_style & 3])); break;
  }
  case SR_LOOP: *toggle = S.menu.flow_loop; break;
  case SR_SAVER:
    if (S.menu.saver > 0) snprintf(v, n, tr("%d min"), S.menu.saver);
    else snprintf(v, n, "%s", tr("Jamais"));
    break;
  case SR_SFX:
    if (S.cur.sfx > 0) snprintf(v, n, "%d %%", S.cur.sfx);
    else snprintf(v, n, "%s", tr("Coupés"));
    break;
  case SR_SFXPACK: snprintf(v, n, "%s", tr(PACK_NAMES[S.menu.sfx_pack])); break;
  case SR_BOOT: snprintf(v, n, "%s", tr(BOOT_NAMES[S.menu.boot_snd])); break;
  case SR_RETURN: *toggle = plat_auto_return(-1); break;
  case SR_HIDEIP: *toggle = S.menu.hide_ip; break;
  case SR_ONLINE: *toggle = S.menu.covers_online; break;
  case SR_UPDATE:
    if (SDL_AtomicGet(&UPC.busy)) snprintf(v, n, "%s", tr("Vérification…"));
    else if (UPC.res == 2) snprintf(v, n, tr("v%s disponible"), UPC.ver);
    else if (UPC.res == 1) snprintf(v, n, tr("À jour (v%s)"), run_version());
    else snprintf(v, n, "v%s", run_version());
    break;
  case SR_PLDMGR: {
    PmInfo p;
    pm_get(&p);
    if (SDL_AtomicGet(&PM.busy)) snprintf(v, n, "%s", tr("Téléchargement…"));
    else if (p.state == PM_RELIE) snprintf(v, n, "v%s", p.ver);
    else snprintf(v, n, "%s", tr(p.state == PM_LIBRE ? "Ajouter" : "Absent"));
    break;
  }
  default: v[0] = 0;
  }
}

static const char *settings_hint(void) {
  if (tw_stat) return "○  Retour";
  return set_cat < 0 ? "▲▼  Choisir      ✕  Ouvrir      ○  Retour      L1 R1  Pages"
                     : "▲▼  Choisir      ◀ ▶  Modifier      ✕  Valider      ○  Retour      L1 R1  Sections";
}

/* ------------------------------------------------------------------ */
/* Espace libre des stockages (page Etat de la console)                */
/* ------------------------------------------------------------------ */
#ifdef L5_GPU
int l5_df(const char *path, long long *avail, long long *total);
int l5_du(const char *path, long long *size, long long *files);
#else
#include <sys/statvfs.h>
static int l5_df(const char *path, long long *avail, long long *total) {
  struct statvfs v;
  if (statvfs(path, &v)) return -1;
  *avail = (long long)v.f_bavail * (long long)v.f_frsize;
  *total = (long long)v.f_blocks * (long long)v.f_frsize;
  return 0;
}
#endif

static void xpl_full(char *out, size_t n, const char *p) { snprintf(out, n, "%s%s", plat_root(), p[0] ? p : "/"); }   /* "" : racine */
static void xpl_size_str(long long b, char *out, size_t n) {
  if (b < 0) snprintf(out, n, "—");
  else if (b >= 1000LL * 1000 * 1000) snprintf(out, n, "%.1f Go", b / 1e9);
  else if (b >= 1000LL * 1000) snprintf(out, n, "%.0f Mo", b / 1e6);
  else if (b >= 1000) snprintf(out, n, "%.0f Ko", b / 1e3);
  else snprintf(out, n, "%lld o", b);
}

static void draw_status_page(void);
static void draw_settings(void) {
  if (tw_stat) { draw_status_page(); return; }   /* menu Reglages : etat de la console */
  static const char *ICON[SR_COUNT] = { "▣", "⇄", "∞", "⬇", "☾", "♪", "♫", "★", "♬", "↺", "⊘", "↻", "✚", "⌂", "✖", "⬆" };
  static const char *LABEL[SR_COUNT] = {
    "Mes images", "Défilement des jaquettes", "Cover Flow infini", "Jaquettes officielles", "Économiseur d'écran", "Sons d'interface", "Style des sons", "Son de démarrage",
    "Ma musique", "Retour automatique", "Masquer l'IP", "Vérifier les mises à jour",
    "Commandes de la manette", "Quitter vers l'accueil PS5", "Désinstaller Launcher5",
    "Ajouter le dépôt Launcher5 dans Payload Manager",
  };
  static const char *HELP[SR_COUNT] = {
    "Remplace un fond par ton image",
    "Normal, Doux, Rapide ou Élastique (petit rebond à l'arrivée)",
    "Après le dernier jeu, on repart au premier, sans fin",
    "Téléchargées depuis la base Launcher5 sur Internet",
    "Diaporama des fonds",
    "Volume des clics et du lancement de jeu",
    "Néon, Rétro 8-bit, Doux, Sci-fi, Cristal",
    "Joué à l'ouverture  ·  écoute en changeant",
    "Tes musiques en fond",
    "Revenir au launcher tout seul quand tu fermes un jeu",
    "Pour tes captures et tes lives",
    "✕ demande à Payload Manager si une nouvelle version est prête",
    "✕ affiche la manette et les raccourcis du launcher",
    "Ferme le launcher et revient à l'accueil de la PS5",
    "Retire la tuile, et Launcher5 de Payload Manager",
    "✕ y ajoute Launcher5, avec son icône et ses mises à jour",
  };
  int home = set_cat < 0, count = home ? NSCAT + 1 : SCAT[set_cat].n;
  int px = CAR_X, py = 165, pw = 1010, rh = home ? 96 : 90, y = py + 26 - rh;
  char title[160];
  if (home) snprintf(title, sizeof title, "%s", tr("PARAMÈTRES"));
  else snprintf(title, sizeof title, "%s   ›   %s", tr("PARAMÈTRES"), tr(SCAT[set_cat].label));
  draw_text(S.f22, title, px + 4, py - 8, S.th->accent, 0, pw);
  for (int i = 0; i < count; i++) {
    int r = home ? (i == NSCAT ? SR_QUIT : SR_COUNT) : SCAT[set_cat].it[i].row;
    int on = i == (home ? set_home : set_pos), quit = r == SR_QUIT || r == SR_UNINSTALL;
    const char *head = home ? NULL : SCAT[set_cat].it[i].head;
    const char *icon = r < SR_COUNT ? ICON[r] : SCAT[i].icon, *label = r < SR_COUNT ? LABEL[r] : SCAT[i].label;
    const char *help = r < SR_COUNT ? HELP[r] : SCAT[i].help;
    y += rh;
    if (head) { draw_text(S.f22, head, px + 8, y + 8, 0x9aa4b5, 0, pw - 20); y += 40; }   /* sous-categorie */
    if (r == SR_QUIT) y += 14;
    uint32_t ac = quit ? 0xff4d6a : S.th->accent;
    if (on) {
      if (!S.lite) glow(px + 70, y + rh / 2 - 4, 140, ac, 70);
      fill_round(px, y, pw, rh - 10, 18, ac, 46);
      fill_round(px, y + 14, 6, rh - 38, 3, ac, 255);
    } else fill_round(px, y, pw, rh - 10, 18, 0x05070b, menu_alpha(165));
    /* icone ronde */
    fill_round(px + 26, y + 15, 56, 56, 28, on ? ac : 0x1a2030, 255);
    draw_text(S.f30, icon, px + 54, y + 22, on ? 0x05070b : ac, 1, 0);
    draw_text(S.f30, tr(label), px + 106, y + (home ? 12 : 8), quit ? 0xff8a9a : 0xffffff, 0, 560);
    draw_text(S.f22, tr(help), px + 108, y + (home ? 52 : 46), 0x9aa4b5, 0, 600);
    /* valeur */
    char v[96]; int tog;
    Uint64 sv0 = SDL_GetPerformanceCounter();
    settings_value(r, v, sizeof v, &tog);
    if (home && r == SR_COUNT && !strcmp(icon, "↻") && UPC.res == 2)
      settings_value(SR_UPDATE, v, sizeof v, &tog);   /* nouvelle version signalee des l'accueil */
    double svms = (SDL_GetPerformanceCounter() - sv0) * 1000.0 / SDL_GetPerformanceFrequency();
    if (svms > 30) plat_log("lenteur : parametre %d en %.0f ms", r, svms);
    int right = px + pw - 30, my = y + (rh - 10) / 2;
    if (r == SR_COUNT) {                         /* categorie : fleche, ✕ pour ouvrir */
      draw_text(S.f36, "›", right, my - 26, on ? ac : 0x9aa4b5, 2, 0);
      if (v[0]) draw_text(S.f26, v, right - 40, my - 17, ac, 2, 300);
    } else if (tog >= 0) {                       /* interrupteur */
      int sw = 92, sh = 44, sx = right - sw;
      fill_round(sx, my - sh / 2, sw, sh, sh / 2, tog ? ac : 0x2a3142, 255);
      fill_round(tog ? sx + sw - sh + 4 : sx + 4, my - sh / 2 + 4, sh - 8, sh - 8, (sh - 8) / 2, 0xffffff, 255);
      draw_text(S.f22, tr(tog ? "OUI" : "NON"), sx - 16, my - 14, tog ? 0xffffff : 0x9aa4b5, 2, 0);
    } else if (v[0]) {
      int vw = text_w(S.f26, v);
      if (on && r != SR_UPDATE) {
        draw_text(S.f26, "▶", right, my - 17, ac, 2, 0);
        draw_text(S.f26, v, right - 40, my - 17, 0xffffff, 2, 300);
        draw_text(S.f26, "◀", right - 54 - (vw < 300 ? vw : 300), my - 17, ac, 2, 0);
      } else draw_text(S.f26, v, right, my - 17, ac, 2, 300);
    }
  }
  /* carte de droite : apercu de l'affichage, sinon infos */
  int cx = px + pw + 50, cw = W - CAR_X - cx, cy = py + 26, ch = 772;
  fill_round(cx, cy, cw, ch, 22, 0x05070b, 185);
  outline_round(cx, cy, cw, ch, 22, 1, 0xffffff, 30);
  if (set_row == SR_MYIMG || set_row == SR_MUSIC) {   /* comment ajouter les siennes */
    static const char *const IMG[] = {
      "Tes images de fond", "",
      "Copie ton image en FTP dans :",
      "/data/launcher5/mes-fonds",
      "", "Nomme-la comme la section :",
      "ps5 · ps4 · ps2 · wii · wiiu · xbox360",
      "switch · switch2 · 3ds · ds",
      "payloads · mods · homebrews · parametres",
      "launcher5 : Favoris et tes catégories",
      "", "jpg ou png, 1920 × 1080",
      "✕ ici pour l'appliquer.",
    };
    static const char *const MUS[] = {
      "Ta musique", "",
      "Copie tes musiques en FTP dans :",
      "/data/launcher5/musique",
      "", "mp3, ogg, flac ou wav",
      "Choisis-la ici avec ◀ ▶.",
    };
    const char *const *L = set_row == SR_MYIMG ? IMG : MUS;
    int nl = set_row == SR_MYIMG ? (int)(sizeof IMG / sizeof *IMG) : (int)(sizeof MUS / sizeof *MUS);
    draw_text(S.f36, tr(L[0]), cx + 40, cy + 40, 0xffffff, 0, cw - 80);
    for (int i = 2; i < nl; i++) draw_text(S.f22, tr(L[i]), cx + 40, cy + 70 + i * 44, 0xc9d1dc, 0, cw - 80);
    return;
  }
  int tx = cx + 40, ty = cy + 36;
  draw_text(S.f48, "LAUNCHER", tx, ty, 0xffffff, 0, 0);
  draw_text(S.f48, "5", tx + text_w(S.f48, "LAUNCHER") + 6, ty, S.th->accent, 0, 0);
  draw_text(S.f26, "v" L5_VERSION "  ·  by " L5_AUTHOR, tx + 2, ty + 70, 0x9aa4b5, 0, 0);
  fill_round(tx, ty + 116, 120, 5, 2, S.th->accent2, 255);

  static char ip[64]; static long long mb = -1; static int tc = -1; static Uint32 t0;
  if (!t0 || SDL_GetTicks() - t0 > 5000) {
    Uint64 i0 = SDL_GetPerformanceCounter();
    plat_sysinfo(ip, sizeof ip, &mb, &tc); t0 = SDL_GetTicks();
    double ims = (SDL_GetPerformanceCounter() - i0) * 1000.0 / SDL_GetPerformanceFrequency();
    if (ims > 30) plat_log("lenteur : infos console en %.0f ms", ims);
  }
  long total = 0; int napps = 0;
  for (int i = 0; i < S.menu.napps; i++) if (S.menu.apps[i].kind != KIND_SYSTEM) napps++;
  for (int i = 0; i < S.menu.nstats; i++) total += S.menu.stats[i].playtime;
  static const char *LANGS[L_COUNT] = { "Français", "English", "Español", "Deutsch", "Italiano", "Português" };
  char val[6][64];
  if (S.menu.hide_ip) snprintf(val[0], 64, "%s", tr("Masquée"));
  else snprintf(val[0], 64, "%s", ip[0] ? ip : "—");
  {                                              /* espace libre de /data (lu comme la page Etat) */
    static long long av = -1; static Uint32 dt;
    if (!dt || SDL_GetTicks() - dt > 10000) {
      long long tot = 0; char f[300];
      dt = SDL_GetTicks() | 1;
      xpl_full(f, sizeof f, "/data");
      if (l5_df(f, &av, &tot)) av = -1;
    }
    char sz[32];
    xpl_size_str(av, sz, sizeof sz);
    if (av >= 0) snprintf(val[1], 64, tr("%s libres"), sz);
    else if (mb >= 0) snprintf(val[1], 64, mb >= 10240 ? tr("%lld Go libres") : tr("%lld Mo libres"), mb >= 10240 ? mb / 1024 : mb);
    else snprintf(val[1], 64, "—");
  }
  if (tc > 0) snprintf(val[2], 64, "%d°C", tc); else snprintf(val[2], 64, "%s", tr("Non lue"));
  snprintf(val[3], 64, "%s", LANGS[i18n_lang()]);
  snprintf(val[4], 64, "%d", napps);
  if (total > 0) playtime_str(total, val[5], 64); else snprintf(val[5], 64, "—");
  static const char *KEYS[6] = { "Adresse IP (FTP)", "Stockage", "Température", "Langue", "Jeux et applications", "Temps de jeu total" };
  for (int i = 0; i < 6; i++) {
    int y = ty + 160 + i * 86;
    draw_text(S.f22, tr(KEYS[i]), tx, y, 0x9aa4b5, 0, cw - 80);
    draw_text(S.f30, val[i], tx, y + 30, i == 0 && S.menu.hide_ip ? 0x9aa4b5 : 0xffffff, 0, cw - 80);
  }
}


/* ------------------------------------------------------------------ */
/* Section Mods : patchs de jeux pris directement chez leur auteur     */
/* (releases GitHub, empreintes verifiees). Le payload va dans          */
/* /data/payloads, le fichier XML eventuel dans le dossier de           */
/* PS Patch System. « Jouer avec le patch » l'envoie puis lance le jeu. */
/* ------------------------------------------------------------------ */
/* La liste vient de mods.json (depot Launcher5-covers) : un patch peut etre ajoute sans nouvelle
   version. Chaque champ est verifie ; sans reseau, la derniere liste connue, sinon celle-ci. */
#define MODS_MAX 24
#define MOD_XML_DIR "/data/user/patches/xml_prospero"
typedef struct {
  char name[48], game[64], title_id[12], game_ver[64], repo[80], elf[40], xml[40], cfg[96], desc[200];
} ModDef;
static int nmods = 1;
static ModDef MODS[MODS_MAX] = {
  { "VI-Patch", "Grand Theft Auto VI", "PPSA38500", "01.002.001 / 01.002.002", "ZiZc3/VI-Patch", "vi-patch.elf", "PPSA38500.xml", "/data/vi-patch/vipatch.txt",
    "60 FPS, 1080p, météo, vue à la première personne, effets de l'image…" },
};

enum { MV_LIST, MV_CFG };
enum { MA_INSTALL, MA_PLAY, MA_SEND, MA_CFG, MA_REMOVE };
static struct {
  int sel, top, focus, act_sel, view, cfg_sel, cfg_top;
  int nacts, acts[8];
  SDL_atomic_t busy, done;                       /* fil en cours, resultat pret */
  int checked[MODS_MAX];                            /* 0 rien, 1 en cours, 2 connu, 3 echec */
  char latest[MODS_MAX][24], url_elf[MODS_MAX][300], sha_elf[MODS_MAX][72], url_xml[MODS_MAX][300], sha_xml[MODS_MAX][72];
  char msg[160];
  int job_ok, job_mod;
  Uint32 play_at;                                /* « Jouer avec le patch » : lancement du jeu differe */
  int play_mod;
  char iv[MODS_MAX][24], gv[MODS_MAX][24];             /* versions installee / du jeu (cache) */
  int game[MODS_MAX];
  Uint32 seen_at;
  char cfg_key[40][64];
  char cfg_val[40];
  int ncfg;
} MD;

static void mods_refresh(int force);
static void mod_payload_path(int m, char *out, size_t n) { snprintf(out, n, "%s/data/payloads/%s", plat_root(), MODS[m].elf); }

/* version installee (fiche posee a cote du payload), "" si absent */
static void mod_installed(int m, char *ver, size_t n) {
  char p[PATH_LEN + 8];
  ver[0] = 0;
  mod_payload_path(m, p, sizeof p - 6);
  if (access(p, R_OK)) return;
  strcat(p, ".json");
  json_t *j = json_load_file(p, 0, NULL);
  const char *v = json_string_value(json_object_get(j, "version"));
  snprintf(ver, n, "%s", v ? v : "?");
  json_decref(j);
}

/* le patch connait-il cette version du jeu ? (game_ver : une ou plusieurs, "01.002.001 / 01.002.002") */
static int mod_ver_ok(int m, const char *gv) {
  char v[11];
  snprintf(v, sizeof v, "%s", gv);               /* les 10 premiers caracteres : 01.002.001 */
  return !v[0] || (strlen(v) == 10 && strstr(MODS[m].game_ver, v) != NULL);
}

/* le jeu est-il installe, et dans quelle version ? */
static int mod_game(int m, char *ver, size_t n) {
  char p[PATH_LEN];
  ver[0] = 0;
  snprintf(p, sizeof p, "%s/user/appmeta/%s/param.json", plat_root(), MODS[m].title_id);   /* jeux installes ou montes */
  json_t *j = json_load_file(p, 0, NULL);
  if (!j) {
    snprintf(p, sizeof p, "%s/user/app/%s/sce_sys/param.json", plat_root(), MODS[m].title_id);
    j = json_load_file(p, 0, NULL);
  }
  if (!j) return menu_find_app(&S.menu, MODS[m].title_id) != NULL;
  const char *v = json_string_value(json_object_get(j, "contentVersion"));
  if (v) snprintf(ver, n, "%s", v);
  json_decref(j);
  return 1;
}

static int mod_check_thread(void *u) {
  int m = (int)(intptr_t)u;
  char api[200];
  snprintf(api, sizeof api, "https://api.github.com/repos/%s/releases/latest", MODS[m].repo);
  unsigned char *d; size_t n;
  int ok = 0;
  if (plat_https_get(api, &d, &n, 1 << 20) == 200) {
    json_t *j = json_loadb((const char *)d, n, 0, NULL), *a;
    free(d);
    const char *tag = json_string_value(json_object_get(j, "tag_name"));
    size_t k;
    MD.url_elf[m][0] = MD.url_xml[m][0] = 0;
    json_array_foreach(json_object_get(j, "assets"), k, a) {
      const char *nm = json_string_value(json_object_get(a, "name"));
      const char *url = json_string_value(json_object_get(a, "browser_download_url"));
      const char *dg = json_string_value(json_object_get(a, "digest"));
      if (!nm || !url || !dg || strncmp(dg, "sha256:", 7) || strncmp(url, "https://github.com/", 19)) continue;
      if (!strcmp(nm, MODS[m].elf)) { snprintf(MD.url_elf[m], 300, "%s", url); snprintf(MD.sha_elf[m], 72, "%s", dg + 7); }
      else if (MODS[m].xml[0] && !strcmp(nm, MODS[m].xml)) { snprintf(MD.url_xml[m], 300, "%s", url); snprintf(MD.sha_xml[m], 72, "%s", dg + 7); }
    }
    snprintf(MD.latest[m], sizeof MD.latest[m], "%s", tag ? tag : "");
    ok = MD.url_elf[m][0] != 0;
    json_decref(j);
  }
  MD.checked[m] = ok ? 2 : 3;
  if (!ok) plat_log("mods : %s introuvable sur GitHub", MODS[m].name);
  SDL_AtomicSet(&MD.busy, 0);
  return 0;
}

static void mod_check(int m) {
  if (SDL_AtomicGet(&MD.busy) || MD.checked[m] == 1 || MD.checked[m] == 2) return;
  MD.checked[m] = 1;
  SDL_AtomicSet(&MD.busy, 1);
  SDL_Thread *t = SDL_CreateThread(mod_check_thread, "l5mods", (void *)(intptr_t)m);
  if (t) SDL_DetachThread(t); else { MD.checked[m] = 3; SDL_AtomicSet(&MD.busy, 0); }
}

/* fichier telecharge, empreinte verifiee, ecrit sans jamais laisser de fichier a moitie */
static int mod_fetch(const char *url, const char *sha, const char *dir, const char *name) {
  unsigned char *d; size_t n;
  if (plat_https_get(url, &d, &n, 64 << 20) != 200) return -1;
  char hex[65];
  sha256_hex(d, n, hex);
  if (strcasecmp(hex, sha)) { free(d); plat_log("mods : empreinte incorrecte pour %s, fichier refuse", name); return -2; }
  char m[PATH_LEN], dst[PATH_LEN + 80], tmp[PATH_LEN + 90];
  snprintf(m, sizeof m, "%s%s", plat_root(), dir);
  for (char *q = m + 1; *q; q++) if (*q == '/') { *q = 0; mkdir(m, 0777); *q = '/'; }
  mkdir(m, 0777);
  snprintf(dst, sizeof dst, "%s/%s", m, name);
  snprintf(tmp, sizeof tmp, "%s.tmp", dst);
  FILE *f = fopen(tmp, "wb");
  size_t w = f ? fwrite(d, 1, n, f) : 0;
  if (f) fclose(f);
  free(d);
  if (w != n || rename(tmp, dst)) { remove(tmp); return -1; }
  return 0;
}

static int mod_install_thread(void *u) {
  int m = (int)(intptr_t)u;
  PCat c;
  memset(&c, 0, sizeof c);
  snprintf(c.name, sizeof c.name, "%s", MODS[m].name);
  snprintf(c.file, sizeof c.file, "%s", MODS[m].elf);
  snprintf(c.url, sizeof c.url, "%s", MD.url_elf[m]);
  snprintf(c.sha, sizeof c.sha, "%s", MD.sha_elf[m]);
  snprintf(c.ver, sizeof c.ver, "%s", MD.latest[m]);
  snprintf(c.cat, sizeof c.cat, "Mods");
  snprintf(c.desc, sizeof c.desc, "%s", MODS[m].desc);
  MD.msg[0] = 0;
  int ok = !pcat_download(&c, "github", MD.msg, sizeof MD.msg);   /* payload + sa fiche, empreinte verifiee */
  if (ok && MD.url_xml[m][0] && mod_fetch(MD.url_xml[m], MD.sha_xml[m], MOD_XML_DIR, MODS[m].xml)) {
    ok = 0;
    snprintf(MD.msg, sizeof MD.msg, "%s", tr("Fichier XML du patch non installé"));
  }
  MD.job_ok = ok;
  MD.job_mod = m;
  plat_log("mods : %s %s %s", MODS[m].name, MD.latest[m], ok ? "installe (empreintes verifiees)" : "non installe");
  SDL_AtomicSet(&MD.done, 1);
  SDL_AtomicSet(&MD.busy, 0);
  return 0;
}

static void mod_install(int m) {
  if (SDL_AtomicGet(&MD.busy)) { toast("Un téléchargement est déjà en cours"); return; }
  if (MD.checked[m] != 2) { mod_check(m); toast("Recherche de la dernière version…"); return; }
  SDL_AtomicSet(&MD.busy, 1);
  SDL_Thread *t = SDL_CreateThread(mod_install_thread, "l5modinst", (void *)(intptr_t)m);
  if (t) { SDL_DetachThread(t); toast("Téléchargement du patch…"); }
  else { SDL_AtomicSet(&MD.busy, 0); toast("Pas de fil disponible"); }
}

static void mod_remove(int m) {
  char p[PATH_LEN + 8];
  mod_payload_path(m, p, sizeof p - 6);
  remove(p);
  strcat(p, ".json");
  remove(p);
  if (MODS[m].xml[0]) {
    char x[PATH_LEN + 80];
    snprintf(x, sizeof x, "%s%s/%s", plat_root(), MOD_XML_DIR, MODS[m].xml);
    remove(x);
  }
  mods_refresh(1);
  plat_log("mods : %s desinstalle", MODS[m].name);
  toast("Patch désinstallé");
}

static App *mod_app(int m) {
  char id[ID_LEN];
  snprintf(id, sizeof id, "elf:%.35s", MODS[m].elf);
  return menu_find_app(&S.menu, id);
}

static int mod_send(int m) {                     /* 0 : patch envoye */
  App *a = mod_app(m);
  static App tmp;                                /* pas encore dans la liste : envoye depuis son fichier */
  if (!a) {
    char p[PATH_LEN];
    mod_payload_path(m, p, sizeof p);
    if (access(p, R_OK)) { sfx(SFX_ERROR); toast("Installe d'abord le patch"); return -1; }
    memset(&tmp, 0, sizeof tmp);
    tmp.kind = KIND_PAYLOAD;
    snprintf(tmp.id, sizeof tmp.id, "elf:%.35s", MODS[m].elf);
    snprintf(tmp.title, sizeof tmp.title, "%s", MODS[m].name);
    snprintf(tmp.path, sizeof tmp.path, "%s", p);
    a = &tmp;
  }
  launch(a);
  return 0;
}

/* reglages du patch (fichier « Nom=0/1 » cree par le patch a son premier envoi) */
static void mod_cfg_load(int m) {
  char p[PATH_LEN];
  snprintf(p, sizeof p, "%s%s", plat_root(), MODS[m].cfg);
  MD.ncfg = 0;
  FILE *f = fopen(p, "r");
  char l[256];
  while (f && MD.ncfg < 40 && fgets(l, sizeof l, f)) {
    char *eq = strchr(l, '=');
    if (!eq || eq == l || (eq[1] != '0' && eq[1] != '1') || isdigit((unsigned char)eq[2])) continue;   /* oui / non seulement, pas « =100 » */
    snprintf(MD.cfg_key[MD.ncfg], sizeof MD.cfg_key[0], "%.*s", (int)(eq - l), l);
    MD.cfg_val[MD.ncfg] = eq[1];
    MD.ncfg++;
  }
  if (f) fclose(f);
}
static int mod_cfg_toggle(int m, int i) {        /* change un seul chiffre, le reste du fichier est garde */
  char p[PATH_LEN], t[PATH_LEN + 8];
  snprintf(p, sizeof p, "%s%s", plat_root(), MODS[m].cfg);
  snprintf(t, sizeof t, "%s.tmp", p);
  FILE *f = fopen(p, "r"), *o = f ? fopen(t, "w") : NULL;
  if (!o) { if (f) fclose(f); return -1; }
  char l[256];
  while (fgets(l, sizeof l, f)) {
    char *eq = strchr(l, '=');
    if (eq && (size_t)(eq - l) == strlen(MD.cfg_key[i]) && !strncmp(l, MD.cfg_key[i], (size_t)(eq - l)) && (eq[1] == '0' || eq[1] == '1') && !isdigit((unsigned char)eq[2]))
      eq[1] = eq[1] == '1' ? '0' : '1';
    fputs(l, o);
  }
  fclose(f);
  if (fclose(o) || rename(t, p)) { remove(t); return -1; }
  mod_cfg_load(m);
  return 0;
}

/* versions relues au plus toutes les 2 s (pas a chaque image) ; 0 force la relecture */
static void mods_refresh(int force) {
  if (!force && MD.seen_at && SDL_GetTicks() - MD.seen_at < 2000) return;
  MD.seen_at = SDL_GetTicks();
  for (int m = 0; m < nmods; m++) {
    mod_installed(m, MD.iv[m], sizeof MD.iv[m]);
    MD.game[m] = mod_game(m, MD.gv[m], sizeof MD.gv[m]);
  }
}

static void mod_actions(int m) {
  const char *iv = MD.iv[m];
  MD.nacts = 0;
  MD.acts[MD.nacts++] = MA_INSTALL;
  if (iv[0]) {
    if (MD.game[m]) MD.acts[MD.nacts++] = MA_PLAY;
    MD.acts[MD.nacts++] = MA_SEND;
    if (MODS[m].cfg[0]) MD.acts[MD.nacts++] = MA_CFG;
    MD.acts[MD.nacts++] = MA_REMOVE;
  }
  if (MD.act_sel >= MD.nacts) MD.act_sel = MD.nacts - 1;
}

static const char *mod_act_label(int i) {
  static char b[120];
  int m = MD.sel;
  const char *iv = MD.iv[m];
  switch (MD.acts[i]) {
  case MA_INSTALL:
    if (!iv[0]) return tr("Installer");
    if (MD.checked[m] == 2 && strcmp(iv, MD.latest[m])) { snprintf(b, sizeof b, tr("Mettre à jour (%s)"), MD.latest[m]); return b; }
    return tr("Réinstaller");
  case MA_PLAY: return tr("Jouer avec le patch");
  case MA_SEND: return tr("Envoyer le patch maintenant");
  case MA_CFG: return tr("Réglages du patch");
  default: return tr("Désinstaller le patch");
  }
}

/* ---- liste des patchs en ligne ---- */
static ModDef mods_new[MODS_MAX];
static int nmods_new;
static SDL_atomic_t mods_list;                   /* 0 pas demandee, 1 en cours, 2 recue, 3 en place ou absente */

static int mod_word(const char *s, size_t max, const char *extra) {   /* lettres, chiffres et quelques signes */
  if (!s || !*s || strlen(s) >= max || *s == '.') return 0;
  for (; *s; s++) if (!isalnum((unsigned char)*s) && !strchr(extra, *s)) return 0;
  return 1;
}
static int mod_ext(const char *s, const char *e) {
  size_t a = strlen(s), b = strlen(e);
  return a > b && !strcasecmp(s + a - b, e);
}
static int mod_text(const char *s, size_t max) {
  if (!s || !*s || strlen(s) >= max) return 0;
  for (; *s; s++) if ((unsigned char)*s < 32) return 0;
  return 1;
}
static int mods_parse(json_t *j, ModDef *out) {
  static const char *const LG[L_COUNT] = { "fr", "en", "es", "de", "it", "pt" };
  json_t *v; size_t i; int n = 0;
  json_array_foreach(json_object_get(j, "mods"), i, v) {
    if (n >= MODS_MAX) break;
#define F(k) json_string_value(json_object_get(v, k))
    const char *name = F("nom"), *game = F("jeu"), *tid = F("id"), *ver = F("versions"), *repo = F("depot"),
               *elf = F("elf"), *xml = F("xml"), *cfg = F("reglages");
#undef F
    json_t *ds = json_object_get(v, "description");
    const char *desc = json_is_string(ds) ? json_string_value(ds) : json_string_value(json_object_get(ds, LG[i18n_lang()]));
    if (!desc) desc = json_string_value(json_object_get(ds, "en"));
    if (!desc && json_is_object(ds)) { const char *dk; json_t *dv; json_object_foreach(ds, dk, dv) if (json_is_string(dv)) { desc = json_string_value(dv); break; } }
    const char *sl = repo ? strchr(repo, '/') : NULL;
    if (!mod_text(name, 48) || !mod_text(game, 64) || !mod_word(tid, 10, "") || strlen(tid) != 9 || !mod_text(ver, 64) ||
        !mod_word(repo, 80, "-_./") || !sl || !sl[1] || strchr(sl + 1, '/') || strstr(repo, "..") ||
        !mod_word(elf, 36, "-_.") || !mod_ext(elf, ".elf") || !mod_text(desc, 200)) {
      plat_log("mods : ligne %d de la liste ignoree", (int)i + 1);
      continue;
    }
    if (xml && (!mod_word(xml, 40, "-_.") || !mod_ext(xml, ".xml"))) xml = NULL;
    if (cfg && (strncmp(cfg, "/data/", 6) || !mod_word(cfg + 6, 80, "-_./") || strstr(cfg, "..") || strstr(cfg, "//") ||
                !strncasecmp(cfg, "/data/launcher5/", 16) || !strncasecmp(cfg, "/data/ps5_autoloader", 20) ||
                !(mod_ext(cfg, ".txt") || mod_ext(cfg, ".ini") || mod_ext(cfg, ".cfg")))) cfg = NULL;
    char low[40];
    snprintf(low, sizeof low, "%s", elf);
    for (char *q = low; *q; q++) *q = (char)tolower((unsigned char)*q);
    int no = payload_excluded(elf) || strstr(low, "kstuff") || strstr(low, "shadowmount") || strstr(low, "launcher5");
    for (int k = 0; k < n; k++) if (!strcasecmp(out[k].elf, elf)) no = 1;   /* un payload ne sert pas a deux patchs */
    if (no) { plat_log("mods : %s refuse dans la liste", elf); continue; }
    ModDef *m = &out[n++];
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "%s", name);
    snprintf(m->game, sizeof m->game, "%s", game);
    snprintf(m->title_id, sizeof m->title_id, "%s", tid);
    snprintf(m->game_ver, sizeof m->game_ver, "%s", ver);
    snprintf(m->repo, sizeof m->repo, "%s", repo);
    snprintf(m->elf, sizeof m->elf, "%s", elf);
    snprintf(m->xml, sizeof m->xml, "%s", xml ? xml : "");
    snprintf(m->cfg, sizeof m->cfg, "%s", cfg ? cfg : "");
    snprintf(m->desc, sizeof m->desc, "%s", desc);
  }
  return n;
}
static int mods_list_thread(void *u) {
  (void)u;
  char path[PATH_LEN];
  data_path(path, sizeof path, "cache/mods.json");
  const char *e = getenv("L5_MODS_URL");         /* liste locale pour les essais */
  unsigned char *d; size_t n;
  json_error_t err;
  json_t *j = NULL;
  if (plat_https_get(e && *e ? e : "https://raw.githubusercontent.com/cedsaill3/Launcher5-covers/main/mods.json", &d, &n, 256 << 10) == 200) {
    j = json_loadb((const char *)d, n, 0, &err);
    nmods_new = j ? mods_parse(j, mods_new) : 0;
    if (nmods_new) write_atomic(path, d, n);
    free(d);
  }
  if (!nmods_new) {                              /* hors ligne : derniere liste connue */
    if (j) json_decref(j);
    j = json_load_file(path, 0, &err);
    nmods_new = j ? mods_parse(j, mods_new) : 0;
  }
  if (j) json_decref(j);
  SDL_AtomicSet(&mods_list, nmods_new ? 2 : 3);
  return 0;
}
static void mods_list_tick(void) {
  int st = SDL_AtomicGet(&mods_list);
  if (!st) {
    SDL_AtomicSet(&mods_list, 1);
    SDL_Thread *t = SDL_CreateThread(mods_list_thread, "l5modlist", NULL);
    if (t) SDL_DetachThread(t); else SDL_AtomicSet(&mods_list, 3);
    return;
  }
  /* mise en place quand rien n'est en cours : les numeros des patchs changent */
  if (st != 2 || MD.focus || MD.view != MV_LIST || MD.play_at || SDL_AtomicGet(&MD.busy) || SDL_AtomicGet(&MD.done)) return;
  SDL_AtomicSet(&mods_list, 3);
  char keep[40];
  snprintf(keep, sizeof keep, "%s", MODS[MD.sel].elf);
  memcpy(MODS, mods_new, sizeof MODS);
  nmods = nmods_new;
  memset(MD.checked, 0, sizeof MD.checked);
  MD.sel = MD.top = 0;
  for (int i = 0; i < nmods; i++) if (!strcmp(MODS[i].elf, keep)) MD.sel = i;
  mods_refresh(1);
  plat_log("mods : liste a jour, %d patch(s)", nmods);
}

static void mods_tick(void) {
  if (S.sec == SEC_MODS) mods_list_tick();
  if (SDL_AtomicGet(&MD.done)) {
    SDL_AtomicSet(&MD.done, 0);
    mods_refresh(1);                             /* (pas de relecture complete de la liste : 5 s figees) */
    if (MD.job_ok) { sfx(SFX_OK); toast("Patch installé  ·  empreintes vérifiées"); }
    else { sfx(SFX_ERROR); toast(MD.msg[0] ? MD.msg : "Installation impossible"); }
  }
  if (MD.play_at && SDL_GetTicks() > MD.play_at) {   /* le patch a eu le temps de demarrer : le jeu */
    MD.play_at = 0;
    App *g = menu_find_app(&S.menu, MODS[MD.play_mod].title_id);
    if (g) launch(g); else toast("Jeu introuvable sur la console");
  }
}

static const char *mods_hint(void) {
  if (MD.view == MV_CFG) return "▲▼  Choisir      ✕  Activer / Désactiver      ○  Retour";
  if (!MD.focus) return "▲▼  Choisir      ✕  Ouvrir      ○  Retour      L1 R1  Pages";
  return "▲▼  Choisir      ✕  Valider      ○  Retour      L1 R1  Sections";
}

static void mods_input(int in) {
  int m = MD.sel;
  if (MD.view == MV_CFG) {
    if (in == IN_UP && MD.cfg_sel > 0) { MD.cfg_sel--; sfx(SFX_MOVE); }
    else if (in == IN_DOWN && MD.cfg_sel < MD.ncfg - 1) { MD.cfg_sel++; sfx(SFX_MOVE); }
    else if (in == IN_OK && MD.ncfg) {
      if (mod_cfg_toggle(m, MD.cfg_sel)) { sfx(SFX_ERROR); toast("Écriture des réglages impossible"); }
      else sfx(SFX_OK);
    } else if (in == IN_BACK || in == IN_LEFT) { MD.view = MV_LIST; sfx(SFX_BACK); }
    return;
  }
  if (!MD.focus) {
    if (in == IN_UP && MD.sel > 0) { MD.sel--; sfx(SFX_MOVE); }
    else if (in == IN_DOWN && MD.sel < nmods - 1) { MD.sel++; sfx(SFX_MOVE); }
    else if (in == IN_OK || in == IN_RIGHT) { MD.focus = 1; MD.act_sel = 0; mod_check(MD.sel); sfx(SFX_OK); }
    return;
  }
  mod_actions(m);
  if (in == IN_UP && MD.act_sel > 0) { MD.act_sel--; sfx(SFX_MOVE); }
  else if (in == IN_DOWN && MD.act_sel < MD.nacts - 1) { MD.act_sel++; sfx(SFX_MOVE); }
  else if (in == IN_BACK || in == IN_LEFT) { MD.focus = 0; sfx(SFX_BACK); }
  else if (in == IN_OK) {
    switch (MD.acts[MD.act_sel]) {
    case MA_INSTALL: mod_install(m); break;
    case MA_PLAY:
      if (!mod_send(m)) { MD.play_mod = m; MD.play_at = SDL_GetTicks() + 3000; toast("Patch envoyé : lancement du jeu…"); }
      break;
    case MA_SEND: mod_send(m); break;
    case MA_CFG:
      mod_cfg_load(m);
      MD.view = MV_CFG; MD.cfg_sel = MD.cfg_top = 0;
      sfx(SFX_OK);
      break;
    case MA_REMOVE: mod_remove(m); MD.act_sel = 0; break;
    }
  }
}

static void draw_mods(void) {
  WHERE("dessin : mods");
  int px = CAR_X, py = 165, sw = 560, sh = 150;
  mods_refresh(0);
  draw_text(S.f22, "MODS", px + 4, py - 8, S.th->accent, 0, 0);
  int vis = (H - py - 26 - 120) / (sh + 14);      /* la liste defile quand elle est longue */
  if (MD.sel < MD.top) MD.top = MD.sel;
  if (MD.sel >= MD.top + vis) MD.top = MD.sel - vis + 1;
  for (int i = MD.top; i < nmods && i < MD.top + vis; i++) {
    int y = py + 26 + (i - MD.top) * (sh + 14), on = i == MD.sel, act = on && !MD.focus;
    uint32_t ac = S.th->accent;
    if (act) {
      if (!S.lite) glow(px + 80, y + sh / 2, 160, ac, 70);
      fill_round(px, y, sw, sh, 20, 0x05070b, 215);
      fill_round(px, y, sw, sh, 20, ac, 46);
      fill_round(px, y + 18, 6, sh - 36, 3, ac, 255);
    } else fill_round(px, y, sw, sh, 20, 0x05070b, on ? 230 : 215);
    if (on && MD.focus) outline_round(px, y, sw, sh, 20, 2, ac, 160);
    fill_round(px + 26, y + 24, 60, 60, 30, act ? ac : 0x1a2030, 255);
    draw_text(S.f22, "MOD", px + 56, y + 42, act ? 0x05070b : ac, 1, 0);
    draw_text(S.f30, MODS[i].name, px + 108, y + 20, 0xffffff, 0, sw - 130);
    draw_text(S.f22, MODS[i].game, px + 110, y + 60, 0x9aa4b5, 0, sw - 130);
    const char *iv = MD.iv[i];
    draw_text(S.f22, iv[0] ? iv : tr("Pas installé"), px + sw - 26, y + 104, iv[0] ? ac : 0x7d8799, 2, 0);
  }
  /* fiche du mod */
  int m = MD.sel;
  int cx = px + sw + 40, cw = W - CAR_X - cx, cy = py + 26, ch = H - cy - 120;
  fill_round(cx, cy, cw, ch, 22, 0x05070b, 215);
  outline_round(cx, cy, cw, ch, 22, 1, 0xffffff, MD.focus ? 60 : 30);
  int tx = cx + 50, ty = cy + 50;
  draw_text(S.f48, MODS[m].name, tx, ty, 0xffffff, 0, cw - 100);
  draw_text(S.f26, MODS[m].desc, tx, ty + 76, 0xd0d6e0, 0, cw - 100);
  char line[200];
  const char *iv = MD.iv[m], *gv = MD.gv[m];
  int game = MD.game[m];
  const char *lat = MD.checked[m] == 2 ? MD.latest[m] : MD.checked[m] == 1 ? "…" : MD.checked[m] == 3 ? tr("introuvable") : "—";
  snprintf(line, sizeof line, tr("Installé : %s      Dernière version : %s"), iv[0] ? iv : tr("non"), lat);
  draw_text(S.f26, line, tx, ty + 140, S.th->accent, 0, cw - 100);
  if (!game) snprintf(line, sizeof line, tr("%s (%s) n'est pas installé"), MODS[m].game, MODS[m].title_id);
  else if (!mod_ver_ok(m, gv))
    snprintf(line, sizeof line, tr("⚠ Jeu en version %s : le patch est fait pour la %s"), gv, MODS[m].game_ver);
  else snprintf(line, sizeof line, tr("Jeu installé : %s %s"), MODS[m].game, gv);
  draw_text(text_w(S.f26, line) > cw - 100 ? S.f22 : S.f26, line, tx, ty + 186, game && mod_ver_ok(m, gv) ? 0x9aa4b5 : 0xffb84d, 0, cw - 100);
  snprintf(line, sizeof line, tr("Source : github.com/%s"), MODS[m].repo);
  draw_text(S.f22, line, tx, ty + 232, 0x7d8799, 0, cw - 100);
  if (SDL_AtomicGet(&MD.busy) && MD.checked[m] == 2) draw_text(S.f26, tr("Téléchargement…"), tx, ty + 268, S.th->accent, 0, 0);
  if (MD.focus && MD.view == MV_LIST) {          /* actions */
    mod_actions(m);
    int ay = ty + 320, rh = 66;
    for (int i = 0; i < MD.nacts; i++) {
      int y = ay + i * rh, on = i == MD.act_sel;
      if (on) fill_round(tx - 20, y, cw - 60, rh - 10, 14, S.th->accent, 60);
      if (on) fill_round(tx - 20, y + 14, 5, rh - 38, 2, S.th->accent, 255);
      draw_text(S.f30, mod_act_label(i), tx + 10, y + 10, on ? 0xffffff : 0xd0d6e0, 0, cw - 140);
    }
  } else if (!MD.focus) {
    draw_text(S.f26, tr("✕ pour installer le patch, le régler ou jouer avec"), tx, ty + 320, 0x9aa4b5, 0, cw - 100);
  }
  if (MD.view == MV_CFG) {                       /* reglages : une ligne par option */
    int ox = cx + 30, oy = cy + 30, ow = cw - 60, oh = ch - 60, rh = 56;
    fill_round(ox, oy, ow, oh, 20, 0x0a0d16, 250);
    outline_round(ox, oy, ow, oh, 20, 1, S.th->accent, 120);
    draw_text(S.f36, tr("Réglages du patch"), ox + 40, oy + 26, 0xffffff, 0, ow - 80);
    if (!MD.ncfg) {
      draw_text(S.f26, tr("Les réglages apparaissent après le premier envoi du patch."), ox + 40, oy + 110, 0x9aa4b5, 0, ow - 80);
      return;
    }
    draw_text(S.f22, tr("Pris en compte au prochain envoi du patch"), ox + 40, oy + 80, 0x9aa4b5, 0, ow - 80);
    int ly = oy + 130, vis = (oh - 160) / rh;
    if (MD.cfg_sel < MD.cfg_top) MD.cfg_top = MD.cfg_sel;
    if (MD.cfg_sel >= MD.cfg_top + vis) MD.cfg_top = MD.cfg_sel - vis + 1;
    for (int i = MD.cfg_top; i < MD.ncfg && i < MD.cfg_top + vis; i++) {
      int y = ly + (i - MD.cfg_top) * rh, on = i == MD.cfg_sel, v = MD.cfg_val[i] == '1';
      if (on) fill_round(ox + 20, y, ow - 40, rh - 8, 12, S.th->accent, 60);
      draw_text(S.f26, MD.cfg_key[i], ox + 50, y + 10, on ? 0xffffff : 0xd0d6e0, 0, ow - 300);
      fill_round(ox + ow - 150, y + 8, 90, rh - 24, (rh - 24) / 2, v ? S.th->accent : 0x2a3040, 255);
      draw_text(S.f22, v ? tr("Oui") : tr("Non"), ox + ow - 105, y + 12, v ? 0x05070b : 0xd0d6e0, 1, 0);
    }
  }
}

/* ------------------------------------------------------------------ */
/* Panneau de gauche : onglets et sous-onglets vers tout le launcher.   */
/* Il s'ouvre au demarrage et avec ○ ; l'ecran choisi reste celui de    */
/* toujours (jeux, Xplorer, Mods, Parametres…), le panneau se referme.  */
/* ------------------------------------------------------------------ */
enum { NV_SEC, NV_SET, NV_STATUS, NV_POWER, NV_RESUME, NV_SEARCH, NV_GAMES, NV_ACT, NV_TOOLS, NV_PLAY };
typedef struct { const char *label; int kind, a, b; } NavSub;
typedef struct { const char *label, *icon; int n; NavSub sub[12]; int tool; } NavTab;   /* tool : 1 dans le menu Reglages */
static const NavTab NAV[] = {
  { "Reprendre", "recents", 1, { { "Reprendre", NV_RESUME, 0, 0 } }, 0 },     /* dernier jeu lance */
  { "Rechercher", NULL, 1, { { "Rechercher", NV_SEARCH, 0, 0 } }, 0 },
  { "Jeux", "ps5", 1, { { NULL, NV_GAMES, 0, 0 } }, 0 },                       /* rempli selon les jeux presents */
  { "Homebrews", "homebrews", 1, { { "Homebrews", NV_SEC, SEC_HB, 0 } }, 0 },
  { "Réglages", "systeme", 1, { { "Réglages", NV_TOOLS, 0, 0 } }, 0 },       /* le menu a part : payloads, fichiers, mods, systeme */
  { "Retour aux jeux", "ps5", 1, { { "Retour aux jeux", NV_PLAY, 0, 0 } }, 1 },
  { "Payloads", "payloads", 4, { { "Mes payloads", NV_SEC, SEC_PAYLOAD, 0 }, { "Catalogue de payloads", NV_ACT, ACT_Q_CATALOG, 0 },
                                 { "Ajouter le dépôt Launcher5 dans Payload Manager", NV_SET, 4, 1 }, { "Aide : payloads", NV_ACT, ACT_HELP_PAY, 0 } }, 1 },
  { "Mods", "mods", 1, { { "Mods", NV_SEC, SEC_MODS, 0 } }, 1 },
  { "Personnaliser", "themes", 3, { { "Apparence", NV_SET, 0, 0 }, { "Jeux", NV_SET, 1, 0 }, { "Sons", NV_SET, 2, 0 } }, 1 },
  { "Système", "systeme", 8, { { "Alimentation", NV_POWER, 0, 0 }, { "État de la console", NV_STATUS, 0, 0 }, { "Mises à jour", NV_SET, 4, 0 }, { "Démarrage", NV_SET, 3, 0 },
                               { "Console et aide", NV_SET, 5, 0 }, { "Relancer le launcher", NV_ACT, ACT_Q_RESTART, 0 },
                               { "Vider le cache des jaquettes", NV_ACT, ACT_Q_CACHE, 0 }, { "Tous les paramètres", NV_SET, -1, 0 } }, 1 },
};
#define NAV_TOOLS (SEC_TOOL(S.sec) ? 1 : 0)       /* le panneau des reglages quand un outil est affiche */
#define NNAV (int)(sizeof NAV / sizeof NAV[0])
static const int NAV_GAMES[] = { SEC_FAV, SEC_PS5, SEC_PS4, SEC_PS2, SEC_WII, SEC_WIIU, SEC_X360, SEC_NX, SEC_NX2, SEC_N3DS, SEC_NDS,
                                 SEC_USER, SEC_USER + 1, SEC_USER + 2, SEC_USER + 3, SEC_USER + 4, SEC_USER + 5, SEC_USER + 6, SEC_USER + 7,
                                 SEC_HOME };
static int nav_open_tab = -1, nav_cur = 0;       /* onglet deplie (-1 : aucun), ligne choisie */
static int nav_home_sec = -1, nav_home_tab = -1, nav_home_sub = -1;   /* ecran affiche a l'ouverture du panneau */
static float nav_scroll;
typedef struct { int tab, sub; NavSub it; } NavRow;  /* sub -1 : la ligne de l'onglet */

static App *nav_last_app(void) { return nav_last_id[0] ? menu_find_app(&S.menu, nav_last_id) : NULL; }

static int nav_tab_subs(int t, NavSub *out) {    /* sous-onglets visibles d'un onglet */
  int n = 0;
  if (NAV[t].sub[0].kind == NV_GAMES) {
    for (size_t i = 0; i < sizeof NAV_GAMES / sizeof NAV_GAMES[0]; i++) {
      int s = NAV_GAMES[i];
      if (s >= SEC_COUNT || !S.sec_has[s]) continue;
      out[n++] = (NavSub){ NULL, NV_SEC, s, 0 };
    }
    return n;
  }
  for (int i = 0; i < NAV[t].n; i++) {
    const NavSub *it = &NAV[t].sub[i];
    if (it->kind == NV_SEC && !S.sec_has[it->a]) continue;
    if (it->kind == NV_RESUME && !nav_last_app()) continue;
    out[n++] = *it;
  }
  return n;
}

static int nav_rows(NavRow *r) {
  int n = 0;
  NavSub sub[24];
  for (int t = 0; t < NNAV; t++) {
    if (NAV[t].tool != NAV_TOOLS) continue;
    int ns = nav_tab_subs(t, sub);
    if (!ns) continue;
    r[n++] = (NavRow){ t, -1, sub[0] };
    if (t == nav_open_tab && ns > 1) for (int i = 0; i < ns; i++) r[n++] = (NavRow){ t, i, sub[i] };
  }
  return n;
}

static int nav_row_h(const NavRow *r) { return r->sub >= 0 ? 52 : r->it.kind == NV_RESUME ? 96 : 66; }

static const char *nav_label(const NavRow *r) {
  if (r->sub < 0) return NAV[r->tab].label;
  return r->it.label ? r->it.label : sec_name(r->it.a);
}

static int nav_tr_dirty;                         /* transparence changee avec la barre du panneau */
static int nav_pw;                               /* bouton d'alimentation choisi */
static void nav_close(void) {
  nav_on = 0;
  if (nav_tr_dirty) { nav_tr_dirty = 0; apply_theme(&S.cur); }   /* gardee dans le theme */
}
static void nav_cancel(void) {                   /* ○ : l'ecran d'avant revient (l'apercu est annule) */
  if (nav_home_sec >= 0 && S.sec != nav_home_sec) { search_q[0] = 0; S.sec = nav_home_sec; S.scroll = (float)*cur_sel(); }
  nav_close();
}

/* Etat de la console : services, temperature, stockages, reseau */
static void status_card(int x, int y, int w, int h) { fill_round(x, y, w, h, 14, 0x262a31, 255); }
static void status_bar(int x, int y, int w, double k, uint32_t c) {
  fill_round(x, y, w, 10, 5, 0x3a3f48, 255);
  if (k > 0) fill_round(x, y, (int)(w * (k > 1 ? 1 : k)), 10, 5, c, 255);
}
static void draw_status_page(void) {
  static char ip[64]; static long long mb = -1; static int tc = -1; static Uint32 t0;
  static struct { const char *name, *path; long long av, tot; int ok; } ST[] = {
    { "Stockage interne", "/data", 0, 0, 0 }, { "Disque USB 1", "/mnt/usb0", 0, 0, 0 }, { "Disque USB 2", "/mnt/usb1", 0, 0, 0 },
    { "Stockage étendu", "/mnt/ext0", 0, 0, 0 }, { "Stockage étendu", "/mnt/ext1", 0, 0, 0 } };
  const int NST = (int)(sizeof ST / sizeof ST[0]);
  if (!t0 || SDL_GetTicks() - t0 > 5000) {       /* relu toutes les 5 s */
    plat_sysinfo(ip, sizeof ip, &mb, &tc);
    for (int i = 0; i < NST; i++) {
      char f[300];
      xpl_full(f, sizeof f, ST[i].path);
      ST[i].ok = !l5_df(f, &ST[i].av, &ST[i].tot) && ST[i].tot > 256LL * 1024 * 1024;   /* rien de branche : dossier vide */
    }
    status_refresh();
    t0 = SDL_GetTicks();
  }
  const int x0 = CAR_X, y0 = 150, cw = (W - 2 * CAR_X - 40) / 2;
  /* colonne de gauche : services */
  int y = y0;
  draw_text(S.f22, tr("SERVICES"), x0, y, 0x9aa4b5, 0, 0);
  y += 40;
  for (int i = 0; i < nstl; i++) {
    uint32_t c = STL[i].lvl == ST_OK ? 0x2ecc71 : STL[i].lvl == ST_WARN ? 0xf5a623 : 0xe74c3c;
    status_card(x0, y, cw, 96);
    fill_round(x0 + 28, y + 34, 28, 28, 14, c, 255);
    draw_text(S.f26, STL[i].what, x0 + 80, y + 16, 0xffffff, 0, cw - 110);
    draw_text(S.f22, STL[i].detail, x0 + 80, y + 54, 0xb4bcc8, 0, cw - 110);
    y += 110;
  }
  /* colonne de droite : console */
  int x1 = x0 + cw + 40;
  y = y0;
  draw_text(S.f22, tr("CONSOLE"), x1, y, 0x9aa4b5, 0, 0);
  y += 40;
  char v[96];
  int half = (cw - 20) / 2;
  status_card(x1, y, half, 120);                 /* temperature */
  draw_text(S.f22, tr("Température"), x1 + 24, y + 18, 0x9aa4b5, 0, half - 40);
  if (tc > 0) snprintf(v, sizeof v, "%d°C", tc); else snprintf(v, sizeof v, "%s", tr("Non lue"));
  draw_text(tc > 0 ? S.f48 : S.f30, v, x1 + 24, y + 46, tc >= 80 ? 0xe74c3c : tc >= 70 ? 0xf5a623 : 0xffffff, 0, half - 40);
  status_card(x1 + half + 20, y, half, 120);     /* reseau */
  draw_text(S.f22, tr("Adresse IP (FTP)"), x1 + half + 44, y + 18, 0x9aa4b5, 0, half - 40);
  snprintf(v, sizeof v, "%s", S.menu.hide_ip ? tr("Masquée") : ip[0] ? ip : "—");
  draw_text(S.f30, v, x1 + half + 44, y + 58, 0xffffff, 0, half - 40);
  y += 140;
  for (int i = 0; i < NST; i++) {                /* stockages : libre et occupe */
    if (!ST[i].ok) continue;
    status_card(x1, y, cw, 104);
    char a[32], t[32];
    xpl_size_str(ST[i].av, a, sizeof a);
    xpl_size_str(ST[i].tot, t, sizeof t);
    draw_text(S.f26, tr(ST[i].name), x1 + 24, y + 14, 0xffffff, 0, cw / 2);
    snprintf(v, sizeof v, tr("%s libres sur %s"), a, t);
    draw_text(S.f22, v, x1 + cw - 24, y + 18, 0xb4bcc8, 2, cw / 2);
    double used = 1.0 - (double)ST[i].av / (double)ST[i].tot;
    status_bar(x1 + 24, y + 66, cw - 48, used, used > 0.9 ? 0xe74c3c : S.th->accent);
    y += 118;
    if (y > H - 220) break;
  }
  long total = 0; int napps = 0;                 /* bibliotheque */
  for (int i = 0; i < S.menu.napps; i++) if (S.menu.apps[i].kind != KIND_SYSTEM) napps++;
  for (int i = 0; i < S.menu.nstats; i++) total += S.menu.stats[i].playtime;
  char pt[48];
  if (total > 0) playtime_str(total, pt, sizeof pt); else snprintf(pt, sizeof pt, "—");
  snprintf(v, sizeof v, tr("%d jeux et applications  ·  %s  ·  Launcher5 v%s"), napps, pt, L5_VERSION);
  if (y < H - 170) draw_text(S.f22, v, x1, y + 8, 0x9aa4b5, 0, cw);
}

/* Menu Reglages : plein ecran, sobre, sa liste a gauche (payloads, fichiers,
   mods, personnaliser, systeme), la page a droite ; ○ ramene aux jeux */
typedef struct { NavSub it; const char *label, *icon; int head; } TwRow;
static int tw_cur = -1, tw_focus, tw_cat = -2;   /* ligne choisie, 1 : dans la page, categorie ouverte depuis la liste */
static int nav_tab_subs(int t, NavSub *out);
static int tw_rows(TwRow *r) {
  int n = 0;
  for (int t = 0; t < NNAV; t++) {
    if (NAV[t].tool != 1 || NAV[t].sub[0].kind == NV_PLAY) continue;
    NavSub sub[24];
    int ns = nav_tab_subs(t, sub);
    if (!ns) continue;
    if (ns == 1) { r[n++] = (TwRow){ sub[0], NAV[t].label, NAV[t].icon, 0 }; continue; }
    r[n++] = (TwRow){ sub[0], NAV[t].label, NAV[t].icon, 1 };
    for (int i = 0; i < ns; i++) r[n++] = (TwRow){ sub[i], sub[i].label ? sub[i].label : sec_name(sub[i].a), NULL, 0 };
  }
  return n;
}
static int tw_page(const NavSub *it) { return it->kind == NV_SEC || it->kind == NV_SET || it->kind == NV_STATUS; }
static void status_refresh(void);
static void tw_preview(const NavSub *it) {       /* la page de la ligne choisie, a droite */
  tw_stat = it->kind == NV_STATUS;
  if (tw_stat) { S.sec = SEC_SYS; set_cat = -1; set_sync(); tw_cat = -2; status_refresh(); return; }
  if (it->kind == NV_SEC) {
    if (S.sec != it->a) { S.sec = it->a; S.scroll = (float)*cur_sel(); }
    if (it->a == SEC_SYS) { set_cat = -1; set_sync(); }
    tw_cat = -2;
  } else if (it->kind == NV_SET) {
    S.sec = SEC_SYS;
    if (it->a < 0) { set_cat = -1; set_home = 0; }
    else { set_home = set_cat = it->a; set_pos = it->b < SCAT[it->a].n ? it->b : 0; }
    set_sync();
    tw_cat = it->a;
  }
}
static void tw_step(int d, int pages) {          /* ligne suivante (pages : seulement celles qui ont une page) */
  TwRow r[64];
  int n = tw_rows(r), c = tw_cur;
  if (!n) return;
  for (int k = 0; k < n; k++) {
    c = (c + d + n) % n;
    if (!r[c].head && (!pages || tw_page(&r[c].it))) break;
  }
  tw_cur = c;
  tw_preview(&r[c].it);
}
static void tw_open(void) {
  search_q[0] = 0;
  nav_on = 0;
  if (!SEC_TOOL(S.sec)) { S.sec = SEC_SYS; set_cat = -1; set_sync(); }
  tw_focus = 0; tw_cur = -1;
  tw_step(1, 1);
  transition(90, 0);
}
static void nav_go(const NavSub *it);
static void tw_input(int in) {
  TwRow r[64];
  int n = tw_rows(r);
  if (!n) return;
  if (tw_cur < 0 || tw_cur >= n || r[tw_cur].head) tw_step(1, 0);
  switch (in) {
  case IN_UP: tw_step(-1, 0); break;
  case IN_DOWN: tw_step(1, 0); break;
  case IN_L1: case IN_R1: tw_step(in == IN_L1 ? -1 : 1, 1); break;
  case IN_OK: case IN_RIGHT:
    if (tw_page(&r[tw_cur].it)) { tw_preview(&r[tw_cur].it); tw_focus = 1; }
    else if (in == IN_OK) nav_go(&r[tw_cur].it);   /* catalogue, aide, alimentation… */
    break;
  case IN_BACK:                                  /* retour aux jeux */
    tw_focus = 0; tw_stat = 0;
    S.sec = S.sec_has[last_play_sec] && !SEC_TOOL(last_play_sec) ? last_play_sec : SEC_PS5;
    S.scroll = (float)*cur_sel();
    transition(-90, 0);
    break;
  case IN_START: tw_focus = 0; break;
  }
}
static void draw_tools_side(void) {
  TwRow r[64];
  int n = tw_rows(r);
  set_color(0x16181c, 255);
  SDL_Rect side = { 0, 0, TW_W, H };
  SDL_RenderFillRect(S.r, &side);
  set_color(0xffffff, 18);
  SDL_Rect sep = { TW_W - 1, 0, 1, H };
  SDL_RenderFillRect(S.r, &sep);
  draw_icon_tex(icon_tex("systeme"), 76, 78, 54, 0xffffff, 255);
  draw_text(S.f36, tr("Réglages"), 118, 52, 0xffffff, 0, 0);
  char clk[16];
  time_t now = time(NULL);
  strftime(clk, sizeof clk, S.th->clock == CLOCK_12 ? "%I:%M" : "%H:%M", localtime(&now));
  draw_text(S.f30, clk, TW_W - 40, 56, 0x9aa4b5, 2, 0);
  int y = 150, sel_y = 0;
  for (int i = 0; i < n; i++) { if (i == tw_cur) sel_y = y; y += 54; }
  static float scr;
  int top = 140, bottom = H - 110, want = sel_y - (bottom - top) / 2;
  if (want < 0) want = 0;
  scr += (want - scr) * ease(0.25f);
  SDL_Rect clip = { 0, top, TW_W, bottom - top };
  SDL_RenderSetClipRect(S.r, &clip);
  y = 150 - (int)scr;
  for (int i = 0; i < n; i++) {
    int h = 54;
    if (y + h > top && y < bottom) {
      int on = i == tw_cur, big = r[i].icon != NULL, tx = big ? 108 : 108;
      if (on) {
        fill_round(24, y, TW_W - 48, h - 6, 10, tw_focus ? 0x262a32 : 0x2f3542, 255);
        fill_round(24, y + 12, 5, h - 30, 2, S.th->accent, 255);
      }
      if (big) draw_icon_tex(icon_tex(r[i].icon), 70, y + (h - 6) / 2, 30, 0xffffff, 230);
      draw_text(big ? S.f26 : S.f22, tr(r[i].label), tx, y + (h - 6) / 2 - (big ? 17 : 14),
                r[i].head ? 0xc9d1dc : on ? 0xffffff : 0xb4bcc8, 0, TW_W - tx - 50);
    }
    y += h;
  }
  SDL_RenderSetClipRect(S.r, NULL);
  draw_text_a(S.f22, tw_focus ? "○  Liste" : "✕  Ouvrir      ○  Jeux", 48, H - 70, 0x9aa4b5, 0, 0, 200);
}

static void nav_sync(void);
static void nav_go(const NavSub *it) {           /* ouvre l'ecran du sous-onglet, panneau ferme */
  nav_close();
  switch (it->kind) {
  case NV_SEC:
    if (S.sec != it->a) { search_q[0] = 0; S.sec = it->a; S.scroll = (float)*cur_sel(); transition(90, 0); }
    if (it->a == SEC_SYS) { set_cat = -1; set_sync(); }
    break;
  case NV_SET:
    S.sec = SEC_SYS;
    if (it->a < 0) { set_cat = -1; set_home = 0; }
    else { set_home = set_cat = it->a; set_pos = it->b < SCAT[it->a].n ? it->b : 0; }
    set_sync();
    break;
  case NV_TOOLS: tw_open(); break;              /* le menu Reglages, en plein ecran, a part des jeux */
  case NV_PLAY:                                  /* retour aux jeux */
    search_q[0] = 0;
    S.sec = S.sec_has[last_play_sec] && !SEC_TOOL(last_play_sec) ? last_play_sec : SEC_PS5;
    S.scroll = (float)*cur_sel();
    transition(-90, 0);
    break;
  case NV_STATUS: break;
  case NV_POWER:
    S.nchoices = 0; S.csel = 0; S.quick = 0;
    snprintf(S.ctx_title, sizeof S.ctx_title, "%s", tr("Alimentation"));
    add_choice("Éteindre la console", ACT_PW_OFF);
    add_choice("Mode repos", ACT_PW_REST);
    add_choice("Redémarrer", ACT_PW_REBOOT);
    S.mode = MODE_CONTEXT;
    break;
  case NV_RESUME: { App *a = nav_last_app(); if (a) launch(a); break; }
  case NV_ACT: quick_action(it->a); break;       /* actions de l'ancien menu rapide */
  case NV_SEARCH:                                /* la recherche s'affiche dans un ecran de jeux */
    if (SEC_TOOL(S.sec))
      for (int k = 0; k < SEC_COUNT; k++) {
        int s = SEC_ORDER[k];
        if (!S.sec_has[s] || SEC_TOOL(s)) continue;
        S.sec = s; S.scroll = (float)*cur_sel();
        break;
      }
    open_keyboard("Rechercher", search_q, ACT_SEARCH);
    break;
  }
}

static void nav_preview(const NavRow *r) {       /* apercu derriere le panneau : la section choisie */
  if (r->sub >= 0 && r->it.kind == NV_SEC && S.sec != r->it.a && r->it.a != SEC_SYS) { search_q[0] = 0; S.sec = r->it.a; S.scroll = (float)*cur_sel(); }
}

static void nav_tab_jump(NavRow *r, int *n, int dir) {   /* L1 / R1 : onglet precedent / suivant */
  int t = nav_cur < *n ? r[nav_cur].tab : -1;
  nav_open_tab = -1;
  *n = nav_rows(r);                              /* tout replie : une ligne par onglet */
  if (t < 0) { if (dir < 0) nav_cur = *n - 1; return; }
  for (int i = 0; i < *n; i++)
    if (r[i].tab == t) { int to = i + dir; nav_cur = to < 0 ? 0 : to >= *n ? *n - 1 : to; return; }
}

static void nav_input(int in) {
  NavRow r[64];
  int n = nav_rows(r);
  if (nav_cur > n + 1) nav_cur = n + 1;
  if (nav_cur < 0) nav_cur = 0;
  if (in == IN_BACK || in == IN_START) { nav_cancel(); return; }
  if (in == IN_L1 || in == IN_R1) { nav_tab_jump(r, &n, in == IN_L1 ? -1 : 1); return; }
  if (nav_cur == n + 1) {                        /* boutons d'alimentation, tout en bas */
    static const char *const Q[3] = { "Éteindre la console ?", "Mettre en mode repos ?", "Redémarrer la console ?" };
    static const char *const L[3] = { "Éteindre", "Mode repos", "Redémarrer" };
    switch (in) {
    case IN_UP: nav_cur = n; break;
    case IN_DOWN: nav_cur = 0; break;            /* on revient en haut */
    case IN_LEFT: if (nav_pw > 0) nav_pw--; break;
    case IN_RIGHT: if (nav_pw < 2) nav_pw++; break;
    case IN_OK:                                  /* toujours une confirmation : pas d'extinction par erreur */
      S.nchoices = 0; S.csel = 0; S.quick = 0;
      snprintf(S.ctx_title, sizeof S.ctx_title, "%s", tr(Q[nav_pw]));
      add_choice(L[nav_pw], ACT_PW_OFF + nav_pw);
      add_choice("Annuler", ACT_PW_NO);
      S.mode = MODE_CONTEXT;
      break;
    }
    return;
  }
  if (nav_cur == n) {                            /* barre de transparence, en bas du panneau */
    switch (in) {
    case IN_UP: nav_cur = n - 1; break;
    case IN_DOWN: nav_cur = n + 1; break;
    case IN_LEFT: case IN_RIGHT: {
      int v = S.cur.menu_tr + (in == IN_RIGHT ? 10 : -10);
      v = v < 0 ? 0 : v > 80 ? 80 : v;
      if (v != S.cur.menu_tr) { S.cur.menu_tr = v; nav_tr_dirty = 1; theme_changed(); }
      break;
    }
    }
    return;
  }
  NavRow *c = &r[nav_cur];
  switch (in) {
  case IN_UP: if (nav_cur > 0) nav_cur--; else { nav_cur = n + 1; return; }   /* tout en haut : l'alimentation */
    break;
  case IN_DOWN: nav_cur++; if (nav_cur == n) return; break;
  case IN_LEFT:
    if (c->sub >= 0) {                           /* retour sur l'onglet, replie */
      int t = c->tab;
      nav_open_tab = -1;
      n = nav_rows(r);
      for (int i = 0; i < n; i++) if (r[i].tab == t && r[i].sub < 0) nav_cur = i;
    } else nav_open_tab = -1;
    return;
  case IN_OK: case IN_RIGHT:
    if (c->sub < 0) {
      NavSub sub[24];
      if (nav_tab_subs(c->tab, sub) == 1) {      /* ▶ n'ouvre pas un jeu par erreur */
        if (in == IN_OK || sub[0].kind != NV_RESUME) nav_go(&sub[0]);
        return;
      }
      if (nav_open_tab == c->tab && in == IN_OK) { nav_open_tab = -1; return; }
      nav_open_tab = c->tab;
      nav_cur++;                                 /* sur le premier sous-onglet */
    } else { nav_go(&c->it); return; }
    break;
  default: return;
  }
  n = nav_rows(r);
  if (nav_cur >= n) nav_cur = n - 1;
  nav_preview(&r[nav_cur]);
}

static int nav_is_home_sub(const NavSub *it) {   /* le sous-onglet de l'ecran affiche */
  if (it->kind == NV_SEC) return S.sec != SEC_SYS && it->a == S.sec;
  if (it->kind == NV_SET) return S.sec == SEC_SYS && it->a == set_cat;
  return 0;
}

static void nav_sync(void) {                     /* a l'ouverture : l'onglet de l'ecran affiche, deplie, curseur dessus */
  NavSub sub[24];
  NavRow r[64];
  nav_open_tab = nav_home_tab = nav_home_sub = -1;
  nav_home_sec = S.sec;
  for (int t = 0; t < NNAV && nav_home_tab < 0; t++) {
    if (NAV[t].tool != NAV_TOOLS) continue;
    int ns = nav_tab_subs(t, sub);
    for (int i = 0; i < ns; i++)
      if (nav_is_home_sub(&sub[i])) { nav_home_tab = t; nav_home_sub = ns > 1 ? i : -1; break; }
  }
  if (nav_home_sub >= 0) nav_open_tab = nav_home_tab;
  int n = nav_rows(r);
  for (int k = 0; k < n; k++)
    if (r[k].tab == nav_home_tab && r[k].sub == nav_home_sub) { nav_cur = k; return; }
  if (nav_cur >= n) nav_cur = 0;
}

static void draw_loupe(int cx, int cy, int alpha) {   /* icone de la recherche */
  outline_round(cx - 15, cy - 15, 24, 24, 12, 3, 0xffffff, alpha);
  for (int k = 0; k < 4; k++) fill_round(cx + 4 + k * 3, cy + 4 + k * 3, 7, 7, 3, 0xffffff, alpha);
}

static SDL_Texture *nav_frost(void) {           /* fond d'ecran en tout petit : etire, il devient flou */
  static SDL_Texture *fz, *from;
  SDL_Texture *wall = wallpaper();
  if (wall == from) return fz;
  from = wall;
  if (fz) { SDL_DestroyTexture(fz); fz = NULL; }
  if (!wall) return NULL;
  int iw, ih;
  SDL_QueryTexture(wall, NULL, NULL, &iw, &ih);
  SDL_Rect src = { 0, 0, iw, ih };               /* meme cadrage que le fond */
  if ((long)iw * H > (long)ih * W) { src.w = (int)((long)ih * W / H); src.x = (iw - src.w) / 2; }
  else { src.h = (int)((long)iw * H / W); src.y = (ih - src.h) / 2; }
  fz = SDL_CreateTexture(S.r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 64, 36);
  if (!fz) return NULL;
  SDL_Texture *prev = SDL_GetRenderTarget(S.r);
  SDL_SetRenderTarget(S.r, fz);
  SDL_SetTextureAlphaMod(wall, 255);
  SDL_RenderCopy(S.r, wall, &src, NULL);
  SDL_SetRenderTarget(S.r, prev);
  SDL_SetTextureScaleMode(fz, SDL_ScaleModeLinear);   /* etire en douceur */
  return fz;
}

static void draw_nav(void) {
  static float slide;
  if (!nav_on) { slide = 0; return; }
  if (S.mode != MODE_BROWSE) return;             /* choix ouvert par-dessus (alimentation…) : le panneau garde sa place */
  if (slide == 0) {
    static int first = 1;
    nav_sync();
    if (first) {                                 /* ouverture du launcher : le menu replie, curseur sur « Jeux » */
      first = 0;
      if (nav_open_tab >= 0) {
        int t = nav_open_tab;
        nav_open_tab = -1;
        NavRow rr[64];
        int nn = nav_rows(rr);
        for (int k = 0; k < nn; k++) if (rr[k].tab == t && rr[k].sub < 0) { nav_cur = k; break; }
      }
    }
  }
  slide += (1 - slide) * ease(0.25f);
  int ox = (int)((slide - 1) * NAV_W);
  NavRow r[64];
  int n = nav_rows(r);
  if (nav_cur > n + 1) nav_cur = n + 1;
  /* verre depoli : le fond flou passe a travers, les jeux de derriere non */
  SDL_Rect pr = { ox, 0, NAV_W, H };
  if (!S.lite) {
    SDL_Texture *fz = nav_frost();
    set_color(S.th->top, 255);
    SDL_RenderFillRect(S.r, &pr);
    if (fz) { SDL_RenderSetClipRect(S.r, &pr); SDL_RenderCopy(S.r, fz, NULL, NULL); SDL_RenderSetClipRect(S.r, NULL); }
  }
  if (S.lite) SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_NONE);
  set_color(0x121722, S.lite ? 255 : menu_alpha(240));
  SDL_RenderFillRect(S.r, &pr);
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
  set_color(0xffffff, 18);
  SDL_Rect edge = { ox + NAV_W - 1, 0, 1, H };
  SDL_RenderFillRect(S.r, &edge);
  {                                              /* titre, heure et place libre */
    static Uint32 df_t;
    static char df_txt[48];
    if (!df_t || SDL_GetTicks() - df_t > 10000) {
      long long av = -1, tot = 0;
      char f[300], sz[32];
      df_t = SDL_GetTicks() | 1;
      xpl_full(f, sizeof f, "/data");
      df_txt[0] = 0;
      if (!l5_df(f, &av, &tot) && av >= 0) { xpl_size_str(av, sz, sizeof sz); snprintf(df_txt, sizeof df_txt, tr("%s libres"), sz); }
    }
    char clk[16];
    time_t now = time(NULL);
    strftime(clk, sizeof clk, S.th->clock == CLOCK_12 ? "%I:%M" : "%H:%M", localtime(&now));
    int cw = draw_text(S.f30, clk, ox + NAV_W - 40, 38, 0xffffff, 2, 0);
    draw_text(S.f36, NAV_TOOLS ? tr("Réglages") : "Launcher5", ox + 40, 34, 0xffffff, 0, NAV_W - 100 - cw);
    if (df_txt[0]) draw_text(S.f22, df_txt, ox + 40, 84, 0x8a94a6, 0, NAV_W - 80);
  }
  /* lignes : onglets 66 px, sous-onglets 52 px, defilement pour garder la ligne choisie visible */
  int top = 130, bottom = H - 296, y_sel = 0, y = 0;
  for (int i = 0; i < n; i++) { if (i == nav_cur) y_sel = y; y += nav_row_h(&r[i]); }
  float want = (float)(y_sel - (bottom - top) / 2);
  if (want > y - (bottom - top)) want = (float)(y - (bottom - top));
  if (want < 0) want = 0;
  nav_scroll += (want - nav_scroll) * ease(0.25f);
  SDL_Rect clip = { ox, top, NAV_W, bottom - top };
  SDL_RenderSetClipRect(S.r, &clip);
  y = top - (int)nav_scroll;
  for (int i = 0; i < n; i++) {
    int tab = r[i].sub < 0, h = nav_row_h(&r[i]), on = i == nav_cur;
    if (y + h > top - 100 && y < bottom + 100) {
      if (on) {
        fill_round(ox + 16, y + 4, NAV_W - 32, h - 8, 10, 0xffffff, 26);
        fill_round(ox + 16, y + h / 2 - 14, 5, 28, 2, S.th->accent, 255);
      }
      uint32_t col = on ? 0xffffff : tab ? 0xd6dde8 : 0xaab4c4;
      /* repere de l'ecran affiche : sur sa ligne, ou sur son onglet replie */
      int home = r[i].tab == nav_home_tab && (r[i].sub == nav_home_sub || (tab && nav_open_tab != r[i].tab));
      if (home) fill_round(ox + (tab ? 26 : 72), y + h / 2 - 4, 8, 8, 4, S.th->accent, 255);
      if (tab && r[i].it.kind == NV_RESUME) {    /* dernier jeu : jaquette et nom */
        App *a = nav_last_app();
        SDL_Texture *t = a ? cover(a) : NULL;
        if (t) { SDL_Rect d = { ox + 40, y + 10, h - 20, h - 20 }; SDL_RenderCopy(S.r, t, NULL, &d); }
        else draw_icon_tex(icon_tex(NAV[r[i].tab].icon), ox + 62, y + h / 2, 44, 0xffffff, on ? 255 : 210);
        char rl[96], pts[48] = "";
        Stat *st = a ? menu_stat(&S.menu, a->id, 0) : NULL;
        long pt = st ? st->playtime : 0;
        if (pt >= 3600) snprintf(pts, sizeof pts, tr("%ld h %02ld de jeu"), pt / 3600, pt % 3600 / 60);
        else if (pt >= 60) snprintf(pts, sizeof pts, tr("%ld min de jeu"), pt / 60);
        if (pts[0]) snprintf(rl, sizeof rl, "%s  ·  %s", tr("Reprendre"), pts);
        else snprintf(rl, sizeof rl, "%s", tr("Reprendre"));
        draw_text(S.f22, rl, ox + 132, y + 14, S.th->accent, 0, NAV_W - 172);
        draw_text(S.f26, a ? menu_display_name(&S.menu, a) : "", ox + 132, y + 44, col, 0, NAV_W - 172);
      } else if (tab) {
        if (NAV[r[i].tab].icon) draw_icon_tex(icon_tex(NAV[r[i].tab].icon), ox + 62, y + h / 2, 44, 0xffffff, on ? 255 : 210);
        else draw_loupe(ox + 62, y + h / 2, on ? 255 : 210);
        draw_text(S.f30, nav_label(&r[i]), ox + 100, y + h / 2 - 19, col, 0, NAV_W - 170);
        NavSub sub[24];
        if (nav_tab_subs(r[i].tab, sub) > 1)
          draw_text(S.f26, nav_open_tab == r[i].tab ? "▾" : "▸", ox + NAV_W - 50, y + h / 2 - 17, 0x8a94a6, 1, 0);
      } else {
        int s = r[i].it.a, cnt = r[i].it.kind == NV_SEC && s != SEC_MODS && s != SEC_SYS;
        int ic = r[i].it.kind == NV_SEC && draw_sec_icon(s, ox + 104, y + h / 2, 32, 0xffffff, on ? 255 : 190);
        if (cnt) {                        /* nombre de jeux de la section */
          char nb[16];
          snprintf(nb, sizeof nb, "%d", sec_cnt[s]);
          draw_text(S.f22, nb, ox + NAV_W - 44, y + h / 2 - 15, on ? 0xd6dde8 : 0x8a94a6, 2, 0);
        }
        draw_text(S.f26, nav_label(&r[i]), ox + (ic ? 134 : 104), y + h / 2 - 17, col, 0, NAV_W - (ic ? 134 : 104) - (cnt ? 100 : 50));
      }
    }
    y += h;
  }
  SDL_RenderSetClipRect(S.r, NULL);
  {                                              /* lignes cachees en haut ou en bas : fondu et fleche */
    int more_up = nav_scroll > 2, more_down = y > bottom + 2;
    for (int k = 0; k < 8; k++) {
      int a = (8 - k) * 26;
      if (more_up) { set_color(0x121722, a); SDL_Rect f = { ox, top + k * 6, NAV_W - 1, 6 }; SDL_RenderFillRect(S.r, &f); }
      if (more_down) { set_color(0x121722, a); SDL_Rect f = { ox, bottom - (k + 1) * 6, NAV_W - 1, 6 }; SDL_RenderFillRect(S.r, &f); }
    }
    if (more_up) draw_text(S.f22, "▴", ox + NAV_W / 2, top - 4, 0xaab4c4, 1, 0);
    if (more_down) draw_text(S.f22, "▾", ox + NAV_W / 2, bottom - 30, 0xaab4c4, 1, 0);
  }
  {                                              /* transparence sur une ligne, comme la luminosite d'un telephone */
    int on = nav_cur == n, by = H - 282, bw = 150, bx = ox + NAV_W - 40 - bw, v = S.cur.menu_tr;
    set_color(0xffffff, 18);
    SDL_Rect sep = { ox + 24, by - 10, NAV_W - 48, 1 };
    SDL_RenderFillRect(S.r, &sep);
    if (on) fill_round(ox + 16, by, NAV_W - 32, 60, 10, 0xffffff, 26);
    char lab[48];
    snprintf(lab, sizeof lab, "%s  %d %%", tr("Transparence"), v);
    draw_text(S.f22, "◐", ox + 40, by + 14, on ? S.th->accent : 0x8a94a6, 0, 0);
    draw_text(S.f22, lab, ox + 74, by + 14, on ? 0xffffff : 0xaab4c4, 0, bx - 16 - (ox + 74));
    int ty = by + 30, kx = bx + bw * v / 80;
    fill_round(bx, ty - 4, bw, 8, 4, 0xffffff, 40);
    fill_round(bx, ty - 4, kx - bx, 8, 4, S.th->accent, 255);
    if (on && !S.lite) glow(kx, ty, 34, S.th->accent, 120);
    fill_round(kx - 11, ty - 11, 22, 22, 11, on ? 0xffffff : 0xc9d1dc, 255);
  }
  {                                              /* alimentation : eteindre, repos, redemarrer */
    static const char *const G[3] = { NULL, "☾", "↻" }, *const L[3] = { "Éteindre", "Repos", "Redémarrer" };
    int on = nav_cur == n + 1, cy = H - 178, step = (NAV_W - 80) / 3;
    for (int i = 0; i < 3; i++) {
      int cx = ox + 40 + step * i + step / 2, sel = on && nav_pw == i;
      uint32_t ring = i == 0 ? 0xff4d6a : S.th->accent;
      if (sel && !S.lite) glow(cx, cy, 90, ring, 110);
      fill_round(cx - 34, cy - 34, 68, 68, 34, sel ? ring : 0x1c2230, 255);
      if (!sel) outline_round(cx - 34, cy - 34, 68, 68, 34, 2, ring, 200);
      if (i || !draw_icon_tex(icon_tex("alimentation"), cx, cy, 52, 0xffffff, 255))
        draw_text(S.f30, G[i] ? G[i] : "⏻", cx, cy - 20, 0xffffff, 1, 0);
      draw_text(S.f22, L[i], cx, cy + 42, sel ? 0xffffff : 0xaab4c4, 1, step);
    }
  }
  {                                              /* aide selon la ligne choisie */
    const char *hint = "✕ Ouvrir    ◀ Replier    ○ Fermer";
    if (nav_cur == n + 1) hint = "◀ ▶ Choisir    ✕ Valider    ○ Fermer";
    else if (nav_cur == n) hint = "◀ ▶ Régler    ○ Fermer";
    else if (nav_cur < n && r[nav_cur].sub < 0) {
      NavSub sub[24];
      if (nav_tab_subs(r[nav_cur].tab, sub) > 1) hint = nav_open_tab == r[nav_cur].tab ? "✕ Replier    ○ Fermer" : "✕ Déplier    ○ Fermer";
      else hint = r[nav_cur].it.kind == NV_RESUME ? "✕ Jouer    ○ Fermer" : "✕ Ouvrir    ○ Fermer";
    }
    draw_text(S.f22, hint, ox + NAV_W / 2, H - 76, 0x8a94a6, 1, NAV_W - 40);
    draw_text(S.f22, "L1 R1 Onglets", ox + NAV_W / 2, H - 44, 0x5c6678, 1, NAV_W - 40);
  }
}

static void handle_inner(int in);

/* Chaque appui : sortie de l'intro / de l'economiseur, puis son selon ce qui a change */
static void handle(int in) {
  if (S.no_bootstrap) { if (in == IN_OK || in == IN_BACK) S.running = 0; return; }   /* ecran d'aide : quitter */
  S.last_input = SDL_GetTicks();
  if (!S.boot_done) { S.boot_done = 1; return; }
  if (S.saver_on) { S.saver_on = 0; S.saver_t = 0; saver_free(); return; }
  if (S.launching) return;
  struct { int mode, sec, sel, csel, kbr, kbc, row; size_t len; } a, b;
#define SNAP(x) x.mode = S.mode; x.sec = S.sec; x.sel = *cur_sel(); x.csel = S.csel; \
  x.kbr = S.kb_row; x.kbc = S.kb_col; x.row = set_row + (set_cat + 1) * 8192 + set_home * 131072; x.len = strlen(S.kb_buf)
  SNAP(a);
  handle_inner(in);
  SNAP(b);
#undef SNAP
  if (S.launching) return;                       /* son de lancement deja joue */
  if (b.mode != a.mode) sfx(in == IN_BACK ? SFX_BACK : SFX_OK);
  else if (b.sec != a.sec) sfx(SFX_SECTION);
  else if (memcmp(&a, &b, sizeof a)) sfx(in == IN_OK ? SFX_OK : SFX_MOVE);
}

static void handle_inner(int in) {
  if (S.mode == MODE_PLDMGR) { pm_input(in); return; }
  if (S.mode == MODE_BROWSE && SEC_TOOL(S.sec)) {   /* menu Reglages */
    if (nav_on) nav_on = 0;
    if (!tw_focus || in == IN_START) { tw_input(in); return; }
    if (in == IN_L1 || in == IN_R1) { tw_step(in == IN_L1 ? -1 : 1, 1); return; }
    if (in == IN_BACK && S.sec == SEC_SYS && set_cat >= 0 && set_cat == tw_cat) { tw_focus = 0; return; }   /* la page ouverte depuis la liste */
    if (tw_stat) {                               /* etat de la console : ○ revient a la liste */
      if (in == IN_BACK) tw_focus = 0;
      return;
    }
  }
  if (S.mode == MODE_BROWSE && nav_on) { nav_input(in); return; }
  if (S.mode == MODE_BROWSE && in == IN_START) { nav_on = 1; return; }   /* Options : le panneau, de partout */
  if (S.mode == MODE_BROWSE && in == IN_BACK && !search_q[0]
      && (S.sec != SEC_MODS || (MD.view == MV_LIST && !MD.focus))
      && (S.sec != SEC_SYS || set_cat < 0)) {
    if (SEC_TOOL(S.sec)) tw_focus = 0;           /* reglages : retour a leur liste */
    else nav_on = 1;                             /* ○ a la racine d'un ecran de jeux : le panneau revient */
    return;
  }
  if (S.mode == MODE_BROWSE && S.sec == SEC_MODS && in != IN_L1 && in != IN_R1 && in != IN_START) {
    mods_input(in);                              /* patchs de jeux */
    return;
  }
  if (S.mode == MODE_BROWSE && S.sec == SEC_SYS) {     /* menu Parametres */
    if (settings_input(in)) return;
    if (in == IN_MENU || in == IN_START || in == IN_MOVE) return;
  }
  if (S.mode == MODE_CATALOG) { catalog_input(in); return; }   /* avant la navigation normale */
  if (S.mode == MODE_KEYBOARD) {
    switch (in) {
    case IN_UP: move_cursor(0, -1); break;
    case IN_DOWN: move_cursor(0, 1); break;
    case IN_LEFT: move_cursor(-1, 0); break;
    case IN_RIGHT: move_cursor(1, 0); break;
    case IN_BACK: keyboard_done(0); break;
    case IN_MOVE: kb_backspace(); break;
    case IN_MENU: kb_type(" "); break;
    case IN_START: keyboard_done(1); break;
    case IN_OK:
      if (S.kb_row == KB_SPECIAL_ROW) {
        if (S.kb_col == 0) S.kb_shift = !S.kb_shift;
        else if (S.kb_col == 1) kb_type(" ");
        else if (S.kb_col == 2) kb_backspace();
        else keyboard_done(1);
      } else {
        char ch[8];
        utf8_at(KB_ROWS[S.kb_shift][S.kb_row], S.kb_col, ch);
        kb_type(ch);
        if (S.kb_shift && strlen(S.kb_buf) == strlen(ch)) S.kb_shift = 0;
      }
      break;
    }
    return;
  }
  switch (in) {
  case IN_UP: move_cursor(0, -1); return;
  case IN_DOWN: move_cursor(0, 1); return;
  case IN_LEFT: if (S.mode == MODE_BROWSE) move_cursor(-1, 0); return;
  case IN_RIGHT: if (S.mode == MODE_BROWSE) move_cursor(1, 0); return;
  }
  if (S.mode == MODE_CONTEXT) {
    if (in == IN_OK) do_action(S.choices[S.csel].action);
    else if (in == IN_BACK || in == IN_MENU) S.mode = MODE_BROWSE;
    return;
  }
  if (S.mode == MODE_HELP) {
    if (in == IN_BACK || in == IN_OK || in == IN_MENU) S.mode = MODE_BROWSE;
    return;
  }
  if (S.mode == MODE_INFO) {
    if (in == IN_OK && info_app) { S.mode = MODE_BROWSE; launch(info_app); }
    else if (in == IN_BACK || in == IN_MENU) S.mode = MODE_BROWSE;
    return;
  }
  Entry *e = selected();
  switch (in) {
  case IN_OK:
    if (e) launch(e->app);
    else if (sec_is_console(S.sec)) { App *ps = prospero_store(); if (ps) launch(ps); }   /* section vide : ouvre Prospero Store */
    break;
  case IN_BACK:
    if (search_q[0]) { search_q[0] = 0; *cur_sel() = 0; S.scroll = 0; toast("Recherche effacée"); break; }
    break;
  case IN_SEARCH: if (S.sec != SEC_SYS) open_keyboard("Rechercher", search_q, ACT_SEARCH); break;
  case IN_MENU: S.quick = 0; open_context(); break;
  case IN_L1: change_section(-1); break;
  case IN_R1: change_section(1); break;
  case IN_VIEW: if (!SEC_TOOL(S.sec)) disp_cycle(1); break;   /* affichage suivant */
  case IN_L2: jump_letter(-1); break;
  case IN_R2: jump_letter(1); break;
  }
}

static int key_to_input(SDL_Keycode k) {
  switch (k) {
  case SDLK_UP: return IN_UP;
  case SDLK_DOWN: return IN_DOWN;
  case SDLK_LEFT: return IN_LEFT;
  case SDLK_RIGHT: return IN_RIGHT;
  case SDLK_RETURN: case SDLK_KP_ENTER: return IN_OK;
  case SDLK_ESCAPE: case SDLK_BACKSPACE: return IN_BACK;
  case SDLK_TAB: return IN_MENU;
  case SDLK_SPACE: return IN_MOVE;
  case SDLK_PAGEUP: return IN_L1;
  case SDLK_PAGEDOWN: return IN_R1;
  case SDLK_v: case SDLK_F2: return IN_VIEW;
  case SDLK_HOME: return IN_L2;
  case SDLK_END: return IN_R2;
  case SDLK_f: case SDLK_F3: return IN_SEARCH;
  }
  return -1;
}

static int button_to_input(int b) {
  switch (b) {
  case SDL_CONTROLLER_BUTTON_DPAD_UP: return IN_UP;
  case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return IN_DOWN;
  case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return IN_LEFT;
  case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return IN_RIGHT;
  case SDL_CONTROLLER_BUTTON_A: return IN_OK;
  case SDL_CONTROLLER_BUTTON_B: return IN_BACK;
  case SDL_CONTROLLER_BUTTON_Y: return IN_MENU;
  case SDL_CONTROLLER_BUTTON_X: return IN_MOVE;
  case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return IN_L1;
  case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return IN_R1;
  case SDL_CONTROLLER_BUTTON_START: return IN_START;
  case SDL_CONTROLLER_BUTTON_LEFTSTICK: case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return IN_SEARCH;
  case SDL_CONTROLLER_BUTTON_TOUCHPAD: case SDL_CONTROLLER_BUTTON_BACK: return IN_VIEW;
  }
  return -1;
}

static struct { int input; Uint32 next; } held = { -1, 0 };

static void poll(void) {
  SDL_Event ev;
  while (SDL_PollEvent(&ev)) {
    switch (ev.type) {
    case SDL_QUIT: S.running = 0; break;
    case SDL_TEXTINPUT: if (S.mode == MODE_KEYBOARD) kb_type(ev.text.text); break;
    case SDL_KEYDOWN: {
      SDL_Keycode k = ev.key.keysym.sym;
      if (S.mode == MODE_KEYBOARD) {
        if (k == SDLK_BACKSPACE) kb_backspace();
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) keyboard_done(1);
        else if (k == SDLK_ESCAPE) keyboard_done(0);
        else if (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT) handle(key_to_input(k));
        break;
      }
      int in = key_to_input(k);
      if (in >= 0) handle(in);
      break;
    }
    case SDL_CONTROLLERDEVICEADDED: {
      SDL_GameController *c = SDL_GameControllerOpen(ev.cdevice.which);
      for (int i = 0; i < 4 && c; i++) if (!S.pads[i] || S.pads[i] == c) { S.pads[i] = c; break; }
      break;
    }
    case SDL_CONTROLLERBUTTONDOWN: {
      int in = button_to_input(ev.cbutton.button);
      if (in >= 0) {
        handle(in);
        if (in <= IN_RIGHT) { held.input = in; held.next = SDL_GetTicks() + 380; }
      }
      break;
    }
    case SDL_CONTROLLERBUTTONUP:
      if (button_to_input(ev.cbutton.button) == held.input) held.input = -1;
      break;
    case SDL_CONTROLLERAXISMOTION: {
      /* une direction par axe : un axe au repos n'annule pas le mouvement de l'autre
         (certaines versions de SDL envoient les deux axes en continu) */
      static int axis_dir[2] = { -1, -1 };
      int v = ev.caxis.value, dir = -1;
      if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX || ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
        int ax = ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY;
        int lo = axis_dir[ax] >= 0 ? 12000 : 16000;   /* hysteresis : pas de clignotement au seuil */
        dir = !ax ? (v < -lo ? IN_LEFT : v > lo ? IN_RIGHT : -1) : (v < -lo ? IN_UP : v > lo ? IN_DOWN : -1);
        if (dir == axis_dir[ax]) break;               /* rien de nouveau sur cet axe */
        if (axis_dir[ax] >= 0 && held.input == axis_dir[ax]) held.input = -1;   /* axe relache ou inverse */
        axis_dir[ax] = dir;
        if (dir >= 0) { handle(dir); held.input = dir; held.next = SDL_GetTicks() + 380; }
        break;
      }
      else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT || ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
        static int down[2];                      /* L2 / R2 : gachettes, un appui = un saut */
        int k = ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
        if (v > 20000 && !down[k]) { down[k] = 1; handle(k ? IN_R2 : IN_L2); }
        else if (v < 8000) down[k] = 0;
        break;
      }
      break;
    }
    }
  }
  if (held.input >= 0 && SDL_GetTicks() >= held.next) {
    handle(held.input);
    held.next = SDL_GetTicks() + 90;
  }
}

/* ------------------------------------------------------------------ */
/* ------------------------------------------------------------------ */
/* Affichage : ouvert au demarrage, libere quand la PS5 passe le        */
/* launcher en arriere-plan (profil, parametres…) et repris au retour.  */
/* ------------------------------------------------------------------ */
static int video_open(void) {
#if defined(L5_GPU)
  /* application native : dessin par la carte graphique (OpenGL) */
  SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengl");
  /* moteur impose : SDL coupe alors le regroupement des dessins ; on le remet (chaque
     envoi au GPU coute cher sur PS5, le regroupement en fait beaucoup moins) */
  if (!getenv("L5_NOBATCH")) SDL_SetHint(SDL_HINT_RENDER_BATCHING, "1");
  /* fenetre a la taille de l'ecran (4K) ; le dessin reste en 1920x1080, agrandi par le GPU */
  SDL_DisplayMode dm;
  int ww = W, wh = H;
  if (!SDL_GetDesktopDisplayMode(0, &dm) && dm.w >= W) { ww = dm.w; wh = dm.h; }
  S.win = SDL_CreateWindow("Launcher5", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, ww, wh, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN);
#elif defined(__PS5__)
  S.win = SDL_CreateWindow("Launcher5", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, W, H, SDL_WINDOW_FULLSCREEN);
#else
  if (getenv("L5_SOFTWARE"))  /* meme taille que la TV pour mesurer comme sur la PS5 */
    S.win = SDL_CreateWindow("Launcher5", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H, 0);
  else
    S.win = SDL_CreateWindow("Launcher5", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720, SDL_WINDOW_RESIZABLE);
#endif
  if (!S.win) { plat_log("SDL_CreateWindow : %s", SDL_GetError()); return 1; }
  static int first = 1;
  if (first) { plat_after_window(); first = 0; }
  if (!getenv("L5_SOFTWARE"))   /* L5_SOFTWARE=1 : simule la PS5 (dessin sans carte graphique) */
    S.r = SDL_CreateRenderer(S.win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_TARGETTEXTURE);
  if (!S.r) S.r = SDL_CreateRenderer(S.win, -1, SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE);
  if (!S.r) S.r = SDL_CreateRenderer(S.win, -1, SDL_RENDERER_SOFTWARE);
  if (!S.r) { plat_log("SDL_CreateRenderer : %s", SDL_GetError()); return 1; }
  {
    SDL_RendererInfo info;
    SDL_GetRendererInfo(S.r, &info);
    plat_log("rendu : %s (flags %x)", info.name, info.flags);
    S.lite = (info.flags & SDL_RENDERER_SOFTWARE) != 0 && !getenv("L5_FULL");   /* L5_FULL : test du rendu complet */
    if (S.lite) plat_log("mode leger active (dessin sans carte graphique)");
    int ow = W, oh = H;
    SDL_GetRendererOutputSize(S.r, &ow, &oh);
    hidpi = !S.lite && ow >= W * 3 / 2;
    plat_log("ecran : %dx%d%s", ow, oh, hidpi ? " (textes en double resolution)" : "");
  }
  SDL_RenderSetLogicalSize(S.r, W, H);
  SDL_SetRenderDrawBlendMode(S.r, SDL_BLENDMODE_BLEND);
  S.glow = make_glow();
  S.tile_glow = make_glow_n(TILE_SEL * 8 / 5);
  S.btn_glow = make_glow_n(360);
  S.shade_left = make_shade(1);
  S.shade_bottom = make_shade(0);
  return 0;
}

__attribute__((unused)) static void video_close(void) {   /* plus utilise : l'arriere-plan ferme l'interface par le systeme */
  /* detruire le moteur de rendu libere toutes ses textures : on oublie les pointeurs */
  for (int i = 0; i < S.menu.napps; i++) {
    App *a = &S.menu.apps[i];
    a->tex = a->bgtex = a->tex_s = a->tex_l = a->tex_xl = NULL;
    a->tex_failed = a->bg_failed = 0;
  }
  for (size_t i = 0; i < sizeof tcache / sizeof tcache[0]; i++) tcache[i].tex = NULL;
  S.glow = S.tile_glow = S.btn_glow = S.shade_left = S.shade_bottom = S.bgcache = NULL;
  S.bg_cur = S.bg_prev = NULL;
  S.bg_key_app = NULL;
  for (int i = 0; i < 36; i++) S.glyph[i] = NULL;                 /* lettres de la pluie de code */
  S.wall = NULL; S.wall_key[0] = 0;
  warp_forget(NULL);                                      /* caches du cover flow */
  SDL_DestroyRenderer(S.r);
  SDL_DestroyWindow(S.win);
  S.r = NULL;
  S.win = NULL;
}

/* Menu ou theme modifie depuis le PC (par FTP) : on recharge sans redemarrer */
static void import_sessions(void) {
  char path[PATH_LEN];
  data_path(path, sizeof path, "sessions.txt");
  int n = menu_import_sessions(&S.menu, path);
  if (n > 0) { plat_log("temps de jeu : %d partie(s) ajoutee(s)", n); save(); }
}

/* liste des jeux reecrite par le bootstrap (jeu installe, FPKG, dump monte par
   ShadowMount ou Kraken) : les nouveaux arrivent sans relancer le launcher */
static long long apps_sig;
static long long games_sig(void) {               /* applications, puis jeux Wii (disque branche) */
  char p[PATH_LEN];
  snprintf(p, sizeof p, "%s/apps.json", plat_data_dir());
  long long s = file_sig(p);
  snprintf(p, sizeof p, "%s/cache/wii.txt", plat_data_dir());
  return s ? s * 31 + file_sig(p) : 0;
}

static void check_new_games(void) {
  long long sig = games_sig();
  wii_names_tick();
  if (!sig || sig == apps_sig || S.mode != MODE_BROWSE || S.launching) return;
  apps_sig = sig;
  int before = S.menu.napps;
  scan_all(&S.menu);
  int added = 0;
  const char *name = NULL;
  for (int i = before; i < S.menu.napps; i++)
    if (S.menu.apps[i].kind == KIND_PS5 || S.menu.apps[i].kind == KIND_PS4 || S.menu.apps[i].kind == KIND_WII) { added++; name = S.menu.apps[i].title; }
  if (S.menu.napps == before) return;
  menu_merge_new_apps(&S.menu);
  plat_log("liste des jeux : %d application(s) ajoutee(s)", S.menu.napps - before);
  if (!added) return;
  char msg[200];
  if (added == 1) snprintf(msg, sizeof msg, tr("« %s » ajouté"), name);
  else snprintf(msg, sizeof msg, tr("%d nouveaux jeux ajoutés"), added);
  toast(msg);
  sfx(SFX_OK);
}

static void check_external_changes(void) {
  check_new_games();
  import_sessions();
  box_check_custom();
  long long sig = file_sig(S.menu_path);
  if (sig && sig != S.menu_sig && S.mode == MODE_BROWSE) {
    /* nouveau menu lu a part : si le fichier est illisible (envoi en cours),
       on garde le menu actuel et on reessaie un peu plus tard */
    Menu tmp = S.menu;           /* memes applications trouvees sur la console */
    memset(&tmp.root, 0, sizeof tmp.root);
    tmp.names = NULL; tmp.nnames = 0;
    tmp.stats = NULL; tmp.nstats = 0;
    tmp.cats = NULL; tmp.ncats = 0;
    memset(tmp.ucats, 0, sizeof tmp.ucats);
    tmp.view = VIEW_FLOW; tmp.theme[0] = 0;
    tmp.favs = NULL; tmp.nfavs = 0; tmp.saver = 5;
    tmp.sfx_pack = 0; tmp.boot_snd = 0; tmp.hide_ip = 0; tmp.covers_online = 1;
    if (!menu_load(&tmp, S.menu_path)) {
      S.menu_sig = sig;
      menu_reset(&S.menu);       /* libere l'ancien menu (pas les applications) */
      S.menu = tmp;
      for (int i = 0; i < S.menu.napps; i++) drop_tiles(&S.menu.apps[i]);   /* noms et categories ont pu changer */
      menu_prune_missing(&S.menu);
      menu_merge_new_apps(&S.menu);
      S.grid_top = 0; S.grid_scroll = 0;
      plat_log("menu recharge (modifie depuis le PC)");
      toast("Menu mis à jour depuis le PC");
    } else {
      menu_reset(&tmp);
      static long long warned;
      if (warned != sig) { warned = sig; plat_log("menu.json illisible pour l'instant, nouvel essai bientot"); }
    }
  }
}

int main(int argc, char **argv) {
#ifdef L5_GPU
  /* application lancee par le bootstrap : il lui donne les droits complets juste apres le
     demarrage (sortie du bac a sable). Sans lui (tuile ouverte seule), on reste limite. */
  plat_log("attente des droits (pid %d)", (int)getpid());   /* signal lu par le bootstrap */
  struct stat est;
  int elevated = 0;
  for (int i = 0; i < 150 && !elevated; i++) {
    elevated = geteuid() == 0 || !stat("/user/app", &est);   /* hors du bac a sable */
    if (!elevated) SDL_Delay(100);
    /* tout au debut, le journal n'est pas toujours accessible : le signal est redit */
    if (!elevated && i % 10 == 9) plat_log("attente des droits (pid %d)", (int)getpid());
  }
#else
  int elevated = 1;
#endif
  if (plat_init()) return 1;
  if (!elevated) plat_log("interface GPU sans droits complets (bootstrap absent ?)");
  S.no_bootstrap = !elevated;
  i18n_init(plat_sys_lang());   /* langue de la console */
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
  if (getenv("L5_NOBATCH")) SDL_SetHint(SDL_HINT_RENDER_BATCHING, "0");   /* mesures precises */
#if defined(L5_GPU)
  SDL_SetMainReady();
#elif defined(__PS5__)
  SDL_SetHint("SDL_VIDEODRIVER", "ps5");
#endif
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_EVENTS)) {
    plat_log("SDL_Init : %s", SDL_GetError());
    return 1;
  }
  TTF_Init();
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);

  if (video_open()) return 1;

#define FONT(var, data, size) do { var = TTF_OpenFontRW(SDL_RWFromConstMem(data, data##_len), 1, size);     if (hidpi) for (int fi = 0; fi < 8; fi++) if (!HIFONT[fi].lo) {       HIFONT[fi].lo = var; HIFONT[fi].hi = TTF_OpenFontRW(SDL_RWFromConstMem(data, data##_len), 1, (size) * 2); break; } } while (0)
  FONT(S.f22, font_regular, 22);
  FONT(S.f26, font_regular, 26);
  FONT(S.f30, font_bold, 30);
  FONT(S.f36, font_bold, 36);
  FONT(S.f48, font_bold, 56);
  FONT(S.f84, font_bold, 88);
  FONT(S.fbig, font_bold, 120);

  for (int i = 0; i < 70; i++) {
    S.part[i].x = (float)(rand() % W); S.part[i].y = (float)(rand() % H);
    S.part[i].s = 2 + rand() % 3; S.part[i].v = 0.2f + (rand() % 100) / 160.0f;
  }

  scan_all(&S.menu);
  apps_sig = games_sig();
  snprintf(S.menu_path, sizeof S.menu_path, "%s/menu.json", plat_data_dir());
  S.menu.saver = 5;                     /* economiseur apres 5 min par defaut */
  S.menu.covers_online = 1;
  S.menu.flow_loop = 1;                 /* Cover Flow infini par defaut */
  menu_load(&S.menu, S.menu_path);
  menu_prune_missing(&S.menu);
  menu_merge_new_apps(&S.menu);
  {
    int n[KIND_COUNT] = { 0 };
    for (int i = 0; i < S.menu.napps; i++) if (S.menu.apps[i].kind >= 0 && S.menu.apps[i].kind < KIND_COUNT) n[S.menu.apps[i].kind]++;
    plat_log("liste : %d jeux PS5, %d jeux PS4, %d homebrews, %d payloads, %d jeux Switch, %d jeux Switch 2, %d jeux PS2, %d jeux Wii, %d jeux Xbox 360, %d jeux Wii U, %d jeux 3DS, %d jeux DS", n[KIND_PS5], n[KIND_PS4], n[KIND_HOMEBREW],
             n[KIND_PAYLOAD], n[KIND_SWITCH], n[KIND_SWITCH2], n[KIND_PS2], n[KIND_WII], n[KIND_X360], n[KIND_WIIU], n[KIND_N3DS], n[KIND_NDS]);
  }
  /* theme : theme.json (complet), sinon le theme fourni du meme nom */
  {
    char dir[PATH_LEN];
    static const char *const SUBS[] = { "mes-fonds", "musique", "jaquettes", "cache" };
    for (int i = 0; i < 4; i++) { data_path(dir, sizeof dir, SUBS[i]); mkdir(dir, 0755); }
    data_path(dir, sizeof dir, "theme.json");
    S.theme_sig = file_sig(dir);
    if (theme_load(dir, &S.cur)) S.cur.name[0] = 0;
    base_theme();
    S.base = &S.cur;
    S.th = S.base;
    S.tiles_corners = S.cur.corners;
    scan_media_files();
    data_path(dir, sizeof dir, "catalog.json");
    if (menu_export_catalog(&S.menu, dir)) plat_log("impossible d'ecrire %s", dir);
  }
  save();

  for (int i = 0; i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)) SDL_GameControllerOpen(i);
  SDL_StopTextInput();

  /* Mode test : L5_SCRIPT="R,R,D,OK,TXT:texte,..." puis capture dans L5_SHOT */
  const char *script = getenv("L5_SCRIPT"), *shot = getenv("L5_SHOT");
  char *steps = script ? strdup(script) : NULL, *cursor = steps;
  int wait = 0;
  /* Essai sur la console : un scenario depose dans cache/essai.txt est joue une fois
     (touches separees par des virgules, PAUSE:n images, MESURE:nom), puis supprime.
     Les mesures (images/s, pire image) vont dans le journal. */
  int test_mode = 0;
  if (!steps) {
    char tp[PATH_LEN];
    data_path(tp, sizeof tp, "cache/essai.txt");
    FILE *tf = fopen(tp, "r");
    if (tf) {
      static char tbuf[8192];
      size_t tn = fread(tbuf, 1, sizeof tbuf - 1, tf);
      fclose(tf);
      remove(tp);
      tbuf[tn] = 0;
      for (char *q = tbuf; *q; q++) if (*q == '\n' || *q == '\r' || *q == ' ') *q = ',';
      steps = strdup(tbuf); cursor = steps; test_mode = 1;
      plat_log("essai : scenario lance");
    }
  }
  Uint64 m_t0 = 0; double m_worst = 0; int m_frames = 0, pause_left = 0;

  import_sessions();
  S.running = 1;
  S.boot_t0 = S.last_input = SDL_GetTicks();
  S.boot_done = steps && !getenv("L5_INTRO");    /* pas d'intro pendant les tests automatiques */
  if (!S.boot_done) sfx(SFX_BOOT);
  int saver_secs = getenv("L5_SAVER") ? atoi(getenv("L5_SAVER")) : 0;   /* test : economiseur plus rapide */
  Uint64 last = SDL_GetPerformanceCounter();
  if (elevated) pm_boot();                       /* Payload Manager : la question, puis les mises a jour */
  { SDL_Thread *wd = SDL_CreateThread(watchdog, "surveillance", NULL); if (wd) SDL_DetachThread(wd); }
  while (S.running) {
    loop_ticks++;
    WHERE("jaquettes (box_poll)"); box_poll();
    WHERE("Payload Manager (pm_poll)"); pm_poll();
    WHERE("catalogue (pcat_poll)"); pcat_poll();
    WHERE("evenements systeme");
    Uint64 now = SDL_GetPerformanceCounter();
    S.dt = (float)(now - last) / SDL_GetPerformanceFrequency();
    if (S.dt > 0.1f) S.dt = 0.1f;
    last = now;
    /* menu PS ouvert ou launcher en arriere-plan : on laisse la main au systeme */
    int overlaid = 0;
    plat_poll_system(&overlaid);
    static int in_bg, closing;
    static Uint32 bg_since;
    if (overlaid == 1) {
      /* la PS5 affiche son propre ecran (profil, parametres, accueil) : l'application
         relais ne sait pas lui ceder l'ecran (ecran noir). Apres une demi-seconde en
         arriere-plan, on se fait fermer proprement par le systeme ; la tuile Launcher5
         rouvre le launcher. */
      music_pause(1);
      if (!in_bg) { plat_log("arriere-plan : dessin suspendu"); in_bg = 1; bg_since = SDL_GetTicks(); }
      if (!closing && SDL_GetTicks() - bg_since > 500) {
        save();
        if (!plat_close_ui()) { closing = 1; plat_log("arriere-plan : fermeture par le systeme, la tuile rouvrira le launcher"); }
      }
      SDL_Delay(50); SDL_Event ev; while (SDL_PollEvent(&ev)) {}
      continue;
    }
    if (in_bg) { plat_log("retour au premier plan : dessin repris"); in_bg = 0; }
    if (!S.r) {
      plat_log("retour au premier plan : affichage repris");
      if (video_open()) { plat_log("reprise de l'affichage impossible"); break; }
    }
    WHERE("musique");
    music_pause(0);
    music_update();
    WHERE("changements exterieurs");
    if (S.frame % 90 == 45) check_external_changes();
    {
      Uint32 limit = saver_secs ? (Uint32)saver_secs * 1000 : (Uint32)S.menu.saver * 60000;
      if (!S.saver_on && limit && S.mode == MODE_BROWSE && !S.launching && S.boot_done &&
          SDL_GetTicks() - S.last_input > limit) { S.saver_on = 1; S.saver_t = 0; }
    }   /* environ toutes les 1,5 s */
    if (overlaid == 2) SDL_Delay(30);                                                          /* menu PS ouvert */
    WHERE("manette (poll)");
    poll();
    WHERE("dessin");
    if (test_mode) {                             /* mesures de l'essai : duree de chaque image */
      static Uint64 prev;
      Uint64 nowc = SDL_GetPerformanceCounter();
      if (prev) { double ms = (nowc - prev) * 1000.0 / SDL_GetPerformanceFrequency(); if (ms > m_worst) m_worst = ms; }
      prev = nowc;
      if (!m_t0) m_t0 = nowc;
      m_frames++;
    }
    if (pause_left > 0) pause_left--;
    else if (steps && S.frame % 6 == 5) {
      char *tok = cursor ? strsep(&cursor, ",") : NULL;
      while (tok && !*tok && cursor) tok = strsep(&cursor, ",");
      if (tok && !strncmp(tok, "PAUSE:", 6)) { pause_left = atoi(tok + 6); }
      else if (tok && !strncmp(tok, "MESURE:", 7)) {
        double sec = (SDL_GetPerformanceCounter() - m_t0) / (double)SDL_GetPerformanceFrequency();
        plat_log("mesure %s : %.1f images/s, pire image %.1f ms (%d images)", tok + 7, sec > 0 ? m_frames / sec : 0, m_worst, m_frames);
        m_t0 = SDL_GetPerformanceCounter(); m_worst = 0; m_frames = 0;
      }
      else if (tok) {
        static const char *names[IN_COUNT] = { "U", "D", "L", "R", "OK", "BACK", "MENU", "MOVE", "L1", "R1", "START", "VIEW",
                                               "L2", "R2", "SEARCH" };
        if (!strncmp(tok, "TXT:", 4)) kb_type(tok + 4);
        else if (!strcmp(tok, "CATALOGUE")) { S.mode = MODE_BROWSE; open_catalog(); }
        else if (!strncmp(tok, "CATINST:", 8)) {   /* installe un payload du catalogue par son nom */
          int i = 0;
          if (S.mode == MODE_CATALOG && PCT.state == 2)
            for (; i < PCT.n; i++) if (!strcasecmp(PCT.it[i].name, tok + 8)) { pcat_install(i); break; }
          plat_log("essai : installation de %s (ecran %d, catalogue %d, %d/%d)", tok + 8, S.mode, PCT.state, i, PCT.n);
        }
        else if (!strcmp(tok, "VEILLE")) { S.saver_on = 1; S.saver_t = 0; }
        else if (!strcmp(tok, "CATMAJ")) { if (S.mode == MODE_CATALOG && PCT.state == 2) pcat_update_first(); }
        else if (!strncmp(tok, "SEC:", 4)) { int sc = atoi(tok + 4); if (sc >= 0 && sc < SEC_COUNT && S.sec_has[sc]) S.sec = sc; }
        else for (int i = 0; i < IN_COUNT; i++) if (!strcmp(tok, names[i])) handle(i);
      } else if (test_mode) {
        plat_log("essai : termine");
        free(steps); steps = NULL; cursor = NULL; test_mode = 0;
      } else if (++wait > 8) {
        draw();
        if (shot) {
          int ow, oh;
          SDL_GetRendererOutputSize(S.r, &ow, &oh);
          SDL_Surface *full = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32, SDL_PIXELFORMAT_ARGB8888);
          SDL_RenderReadPixels(S.r, NULL, SDL_PIXELFORMAT_ARGB8888, full->pixels, full->pitch);
          IMG_SavePNG(full, shot);
          SDL_FreeSurface(full);
        }
        S.running = 0;
      }
    }
    draw();
    S.frame++;
#ifdef L5_GPU
    if (S.frame == 30) {                         /* le bootstrap sait que le dessin GPU marche */
      char p[PATH_LEN];
      data_path(p, sizeof p, "cache/gpu_ok");
      FILE *f = fopen(p, "w");
      if (f) fclose(f);
    }
#endif
    /* mesure de fluidite (images par seconde) dans le journal */
    static Uint32 t0 = 0;
    if (!t0) t0 = SDL_GetTicks();
    if (S.frame % 600 == 0) {
      Uint32 t1 = SDL_GetTicks();
      double fps = 600000.0 / (t1 - t0 + 1);
      plat_log("fluidite : %.1f images/s", fps);
      if (getenv("L5_FPS")) { printf("fluidite : %.1f images/s\n", fps); fflush(stdout); }
      t0 = t1;
    }
  }
  free(steps);

  save();
  plat_quit();
  /* sortie directe : les fils (jaquettes, musique, mises a jour) peuvent encore tourner,
     un nettoyage complet de SDL pourrait les faire planter. Le systeme libere tout. */
  fflush(NULL);
  _exit(0);
}
