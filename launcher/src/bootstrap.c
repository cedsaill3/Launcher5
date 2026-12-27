/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Launcher5 (c) 2026 cedsaill
 * Chargeurs ELF et installation de l'application (gpl/, websrv) : (c) 2024 John Tornblom
 *
 * Launcher5 - bootstrap (le fichier a envoyer a la PS5).
 *
 *  1. installe la tuile « Launcher5 » (LNCH00005) sur l'accueil de la PS5
 *     si elle manque ou a ete supprimee (meme methode que websrv) ;
 *  2. lit la base des applications de la console (copie en lecture seule)
 *     et ecrit un catalogue classe : jeux PS5, PS4, medias, homebrews ;
 *  3. lance l'interface (integree a ce fichier) dans l'application relais ;
 *  4. reste en arriere-plan : execute les demandes de lancement, puis
 *     relance l'interface quand le jeu est ferme (retour automatique).
 */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/uio.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <sys/disk.h>
#include <sys/sysctl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include <sqlite3.h>
#include <ps5/kernel.h>

#include "../gpl/hbldr.h"
#include "../gpl/elfldr.h"
#include "i18n.h"
#include "wii.h"
#include "version.h"
#include "racine.h"
#include "pldmgr.h"
#include "relais.h"

#define DATA_DIR      "/data/launcher5"
#define UI_PATH       DATA_DIR "/launcher5-ui.elf"
#define REQUEST_PATH  DATA_DIR "/request"
#define LOG_PATH      DATA_DIR "/launcher.log"
#define CATALOG_PATH  DATA_DIR "/apps.json"
#define DB_COPY       DATA_DIR "/appinfo.db"
#define PID_PATH      DATA_DIR "/bootstrap.pid"
#define NO_RETURN     DATA_DIR "/no_auto_return"
#define MARIACHII_DIR "/data/mariachii"           /* emulateur Switch 2 : ouvre le jeu nomme dans launch.txt */
#define SESSIONS_PATH DATA_DIR "/sessions.txt"
#define TILE_MARK     DATA_DIR "/cache/tuile"   /* la tuile a ete posee par Launcher5 */
#define PM_MARK       DATA_DIR "/cache/payload-manager"   /* question Payload Manager deja posee */
#define AL_MARK       DATA_DIR "/cache/autoload_setup"    /* question du demarrage automatique deja posee */
#define APPINFO_DB    "/system_data/priv/mms/appinfo.db"
#define RELAY_ID      "LNCH00005"      /* tuile « Launcher5 » sur l'accueil de la PS5 */

/* Fichiers integres au moment de la compilation */
#define INCBIN(name, file)                                   \
  __asm__(".section .rodata\n.global " #name "\n.global " #name "_end\n" \
          ".align 16\n" #name ":\n.incbin \"" file "\"\n" #name "_end:\n.previous\n"); \
  extern const uint8_t name[], name##_end[];

INCBIN(ui_elf, "build/launcher5-ui.elf")
INCBIN(fake_param, "assets/relay/param.json")
INCBIN(fake_icon, "assets/relay/icon0.png")
/* fonds d'ecran fournis avec Launcher5 */
INCBIN(case_ps5, "assets/boitiers/ps5.png")
INCBIN(case_ps4, "assets/boitiers/ps4.png")
INCBIN(case_nx, "assets/boitiers/switch.png")
INCBIN(case_nx2, "assets/boitiers/switch2.png")
INCBIN(case_ps2, "assets/boitiers/ps2.png")
INCBIN(case_wii, "assets/boitiers/wii.png")
INCBIN(case_x360, "assets/boitiers/xbox360.png")
INCBIN(case_hb, "assets/boitiers/homebrew.png")
/* fonds des menus de console */
INCBIN(fm_ps5, "assets/fonds-menus/ps5.jpg")
INCBIN(fm_ps4, "assets/fonds-menus/ps4.jpg")
INCBIN(fm_ps2, "assets/fonds-menus/ps2.jpg")
INCBIN(fm_wii, "assets/fonds-menus/wii.jpg")
INCBIN(fm_wiiu, "assets/fonds-menus/wiiu.jpg")
INCBIN(fm_3ds, "assets/fonds-menus/3ds.jpg")
INCBIN(fm_ds, "assets/fonds-menus/ds.jpg")
INCBIN(fm_hb, "assets/fonds-menus/homebrews.jpg")
INCBIN(fm_param, "assets/fonds-menus/parametres.jpg")
INCBIN(fm_x360, "assets/fonds-menus/xbox360.jpg")
INCBIN(fm_nx, "assets/fonds-menus/switch.jpg")
INCBIN(fm_nx2, "assets/fonds-menus/switch2.jpg")
INCBIN(fm_pay, "assets/fonds-menus/payloads.jpg")
INCBIN(fm_mod, "assets/fonds-menus/mods.jpg")
/* icones des sections (pack « Launcher5 », recopie a chaque version ; les packs perso sont dans d'autres dossiers) */
INCBIN(ico_alimentation, "assets/icones/alimentation.png")
INCBIN(ico_dossiers, "assets/icones/dossiers.png")
INCBIN(ico_emulateurs, "assets/icones/emulateurs.png")
INCBIN(ico_favoris, "assets/icones/favoris.png")
INCBIN(ico_fichiers, "assets/icones/fichiers.png")
INCBIN(ico_homebrews, "assets/icones/homebrews.png")
INCBIN(ico_medias, "assets/icones/medias.png")
INCBIN(ico_mise_a_jour, "assets/icones/mise-a-jour.png")
INCBIN(ico_mods, "assets/icones/mods.png")
INCBIN(ico_payloads, "assets/icones/payloads.png")
INCBIN(ico_plus_joues, "assets/icones/plus-joues.png")
INCBIN(ico_ps2, "assets/icones/ps2.png")
INCBIN(ico_ps4, "assets/icones/ps4.png")
INCBIN(ico_ps5, "assets/icones/ps5.png")
INCBIN(ico_recents, "assets/icones/recents.png")
INCBIN(ico_retro, "assets/icones/retro.png")
INCBIN(ico_switch, "assets/icones/switch.png")
INCBIN(ico_switch2, "assets/icones/switch2.png")
INCBIN(ico_systeme, "assets/icones/systeme.png")
INCBIN(ico_themes, "assets/icones/themes.png")
INCBIN(ico_wii, "assets/icones/wii.png")
INCBIN(ico_wiiu, "assets/icones/wiiu.png")
INCBIN(ico_3ds, "assets/icones/3ds.png")
INCBIN(ico_ds, "assets/icones/ds.png")
INCBIN(ico_xbox360, "assets/icones/xbox360.png")
/* musique d'ambiance fournie (libre de droits) */

#ifdef L5_HAVE_GPU
/* interface dessinee par la carte graphique : une vraie application, installee sous l'identifiant
   de la tuile Launcher5 (une seule tuile sur l'accueil). LNCH00006 : ancienne tuile GPU, retiree. */
#define GPU_ID        "LNCH00005"
#define GPU_BUILD     "build/gpu"
#define OLD_GPU_ID    "LNCH00006"
/* fichiers ranges dans /data/homebrew (effaces par une reinitialisation) ; /system_ex/app ne
   recoit qu'un dossier vide, sur lequel ils sont montes a chaque demarrage du launcher */
#define HB_DIR        "/data/homebrew"
#define GPU_DIR       HB_DIR "/Launcher5"
#define GPU_MNT       "/system_ex/app/" GPU_ID
#define GPU_OK        DATA_DIR "/cache/gpu_ok"       /* ecrit par l'interface GPU apres ses premieres images */
#define GPU_FAILED    DATA_DIR "/cache/gpu_failed"   /* version ou l'interface GPU n'a pas demarre */
INCBIN(gpu_eboot, GPU_BUILD "/eboot.bin")
INCBIN(gpu_libc, GPU_BUILD "/sce_module/libc.prx")
INCBIN(gpu_param, GPU_BUILD "/sce_sys/param.json")
#endif

/* Plugin OnionHEN : description lue dans la section « .onion_plugin » (128 octets).
   Pose dans /data/OnionHEN/plugins/, le launcher est lance par OnionHEN au demarrage
   et apparait dans la page Plugins de sa Toolbox. Sans effet pour les autres chargeurs. */
struct onion_plugin_desc {
  uint32_t struct_size, abi_version, capabilities, flags;   /* flags : 2 = reste en marche */
  char id[32], version[16], name[64];
};
_Static_assert(sizeof(struct onion_plugin_desc) == 128, "description OnionHEN : 128 octets");
__attribute__((section(".onion_plugin"), used, aligned(8)))
static const struct onion_plugin_desc ONION_PLUGIN = { 128, 1, 0, 2, "LNCH00005", L5_PLUGIN_VERSION, "Launcher5" };

typedef struct app_launch_ctx {
  uint32_t structsize;
  uint32_t user_id;
  uint32_t app_opt;
  uint64_t crash_report;
  uint32_t check_flag;
} app_launch_ctx_t;

int  sceUserServiceInitialize(void *);
int  sceUserServiceGetForegroundUser(uint32_t *user_id);
void sceUserServiceTerminate(void);
int  sceSystemServiceGetAppIdOfRunningBigApp(void);
int  sceSystemServiceKillApp(int app_id, int how, int reason, int core_dump);
int  sceSystemServiceLaunchApp(const char *title_id, char **argv, app_launch_ctx_t *ctx);
int  sceAppInstUtilInitialize(void);
int  sceAppInstUtilAppInstallAll(void *);
int  sceAppInstUtilAppUnInstall(const char *title_id);
int  sceKernelSendNotificationRequest(int, void *, size_t, int);
int  sceSystemServiceGetAppTitleId(int app_id, char *title_id);
int  sceSystemServiceRequestPowerOff(void);
int  sceSystemServiceRequestReboot(void);
int  sceSystemStateMgrEnterStandby(void);
int  sceSystemServiceParamGetInt(int id, int *value);

static void logf(const char *fmt, ...) {
  FILE *f = fopen(LOG_PATH, "a");
  if (!f) return;
  va_list ap;
  va_start(ap, fmt);
  fprintf(f, "[bootstrap] ");
  vfprintf(f, fmt, ap);
  fprintf(f, "\n");
  va_end(ap);
  fclose(f);
}

void plat_log(const char *fmt, ...) {          /* journal de pldmgr.c */
  char m[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(m, sizeof m, fmt, ap);
  va_end(ap);
  logf("%s", m);
}

static void notify(const char *msg) {
  struct { char pad[45]; char message[3075]; } req;
  memset(&req, 0, sizeof req);
  snprintf(req.message, sizeof req.message, "%s", tr(msg));
  sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
  logf("%s", msg);
}

static int write_file(const char *path, const uint8_t *data, size_t size, int mode);

/* Images fournies (boitiers, icones, fonds des menus de console) : posees ou remises a jour */
static void install_wallpapers(void) {
  char path[256];
  struct stat st;
  mkdir(DATA_DIR "/boitiers", 0755);             /* les images deja la (perso) sont gardees ; l'ancien boitier PS5/PS4 fourni est remplace */
  if ((stat(DATA_DIR "/boitiers/ps5.png", &st) || st.st_size == 88545) && write_file(DATA_DIR "/boitiers/ps5.png", case_ps5, (size_t)(case_ps5_end - case_ps5), 0644))
    logf("boitier ps5 non installe");
  if ((stat(DATA_DIR "/boitiers/ps4.png", &st) || st.st_size == 86320) && write_file(DATA_DIR "/boitiers/ps4.png", case_ps4, (size_t)(case_ps4_end - case_ps4), 0644))
    logf("boitier ps4 non installe");
  if (stat(DATA_DIR "/boitiers/switch.png", &st) && write_file(DATA_DIR "/boitiers/switch.png", case_nx, (size_t)(case_nx_end - case_nx), 0644))
    logf("boitier switch non installe");
  if (stat(DATA_DIR "/boitiers/switch2.png", &st) && write_file(DATA_DIR "/boitiers/switch2.png", case_nx2, (size_t)(case_nx2_end - case_nx2), 0644))
    logf("boitier switch 2 non installe");
  if (stat(DATA_DIR "/boitiers/ps2.png", &st) && write_file(DATA_DIR "/boitiers/ps2.png", case_ps2, (size_t)(case_ps2_end - case_ps2), 0644))
    logf("boitier ps2 non installe");
  if (stat(DATA_DIR "/boitiers/wii.png", &st) && write_file(DATA_DIR "/boitiers/wii.png", case_wii, (size_t)(case_wii_end - case_wii), 0644))
    logf("boitier wii non installe");
  if (stat(DATA_DIR "/boitiers/xbox360.png", &st) && write_file(DATA_DIR "/boitiers/xbox360.png", case_x360, (size_t)(case_x360_end - case_x360), 0644))
    logf("boitier xbox 360 non installe");
  if (stat(DATA_DIR "/boitiers/homebrew.png", &st) && write_file(DATA_DIR "/boitiers/homebrew.png", case_hb, (size_t)(case_hb_end - case_hb), 0644))
    logf("boitier homebrew non installe");
  {                                              /* pack d'icones de Launcher5 : remis a jour s'il a change */
    static const struct { const char *name; const unsigned char *start, *end; } IC[] = {
      { "alimentation", ico_alimentation, ico_alimentation_end },
      { "dossiers", ico_dossiers, ico_dossiers_end },
      { "emulateurs", ico_emulateurs, ico_emulateurs_end },
      { "favoris", ico_favoris, ico_favoris_end },
      { "fichiers", ico_fichiers, ico_fichiers_end },
      { "homebrews", ico_homebrews, ico_homebrews_end },
      { "medias", ico_medias, ico_medias_end },
      { "mise-a-jour", ico_mise_a_jour, ico_mise_a_jour_end },
      { "mods", ico_mods, ico_mods_end },
      { "payloads", ico_payloads, ico_payloads_end },
      { "plus-joues", ico_plus_joues, ico_plus_joues_end },
      { "ps2", ico_ps2, ico_ps2_end },
      { "ps4", ico_ps4, ico_ps4_end },
      { "ps5", ico_ps5, ico_ps5_end },
      { "recents", ico_recents, ico_recents_end },
      { "retro", ico_retro, ico_retro_end },
      { "switch", ico_switch, ico_switch_end },
      { "switch2", ico_switch2, ico_switch2_end },
      { "systeme", ico_systeme, ico_systeme_end },
      { "themes", ico_themes, ico_themes_end },
      { "wii", ico_wii, ico_wii_end },
      { "wiiu", ico_wiiu, ico_wiiu_end },
      { "3ds", ico_3ds, ico_3ds_end },
      { "ds", ico_ds, ico_ds_end },
      { "xbox360", ico_xbox360, ico_xbox360_end },
    };
    mkdir(DATA_DIR "/icones", 0755);
    mkdir(DATA_DIR "/icones/Launcher5", 0755);
    for (size_t i = 0; i < sizeof IC / sizeof IC[0]; i++) {
      size_t n = (size_t)(IC[i].end - IC[i].start);
      snprintf(path, sizeof path, DATA_DIR "/icones/Launcher5/%s.png", IC[i].name);
      if ((stat(path, &st) || (size_t)st.st_size != n) && write_file(path, IC[i].start, n, 0644))
        logf("icone non installee : %s", IC[i].name);
    }
  }
  {                                              /* fonds des menus de console : recopies s'ils changent */
    static const struct { const char *name; const uint8_t *start, *end; } FM[] = {
      { "ps5", fm_ps5, fm_ps5_end },
      { "ps4", fm_ps4, fm_ps4_end },
      { "ps2", fm_ps2, fm_ps2_end },
      { "wii", fm_wii, fm_wii_end },
      { "wiiu", fm_wiiu, fm_wiiu_end },
      { "3ds", fm_3ds, fm_3ds_end },
      { "ds", fm_ds, fm_ds_end },
      { "homebrews", fm_hb, fm_hb_end },
      { "parametres", fm_param, fm_param_end },
      { "xbox360", fm_x360, fm_x360_end },
      { "switch", fm_nx, fm_nx_end },
      { "switch2", fm_nx2, fm_nx2_end },
      { "payloads", fm_pay, fm_pay_end },
      { "mods", fm_mod, fm_mod_end },
    };
    mkdir(DATA_DIR "/fonds-menus", 0755);
    for (size_t i = 0; i < sizeof FM / sizeof FM[0]; i++) {
      size_t n = (size_t)(FM[i].end - FM[i].start);
      snprintf(path, sizeof path, DATA_DIR "/fonds-menus/%s.jpg", FM[i].name);
      if ((stat(path, &st) || (size_t)st.st_size != n) && write_file(path, FM[i].start, n, 0644))
        logf("fond de menu non installe : %s", FM[i].name);
    }
  }
  mkdir(DATA_DIR "/musique", 0755);              /* la musique de l'utilisateur, s'il en ajoute */
  mkdir(DATA_DIR "/mes-fonds", 0755);            /* ses images de fond */
  remove(DATA_DIR "/sons/demarrage-techno.mp3");  /* son retire en 2.1.2 */
  rmdir(DATA_DIR "/sons");
}

static int write_file(const char *path, const uint8_t *data, size_t size, int mode) {
  int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, mode);
  if (fd < 0) return -1;
  size_t off = 0;
  while (off < size) {
    ssize_t w = write(fd, data + off, size - off);
    if (w <= 0) { close(fd); return -1; }
    off += (size_t)w;
  }
  close(fd);
  return 0;
}

static int copy_file(const char *src, const char *dst) {
  int in = open(src, O_RDONLY);
  if (in < 0) return -1;
  int out = open(dst, O_CREAT | O_TRUNC | O_WRONLY, 0644);
  if (out < 0) { close(in); return -1; }
  char buf[65536];
  ssize_t n;
  int rc = 0;
  while ((n = read(in, buf, sizeof buf)) > 0)
    if (write(out, buf, n) != n) { rc = -1; break; }
  close(in);
  close(out);
  return rc;
}

static int elevate_self(void) {
  static const uint8_t caps[16] = {
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
  };
  if (kernel_set_ucred_authid(-1, 0x4801000000000013L)) return -1;
  if (kernel_set_ucred_uid(-1, 0)) return -1;
  if (kernel_set_ucred_caps(-1, caps)) return -1;
  return 0;
}

/* ------------------------------------------------------------------ */
/* Application relais (repris de websrv)                               */
/* ------------------------------------------------------------------ */
static int install_app(const char *title_id, const char *dir) {
  int (*install_title_dir)(const char *, const char *, void *) = 0;
  uint32_t handle;
  if (!kernel_dynlib_handle(-1, "libSceAppInstUtil.sprx", &handle))
    install_title_dir = (void *)kernel_dynlib_resolve(-1, handle, "Wudg3Xe3heE");
  if (install_title_dir) return install_title_dir(title_id, dir, 0);
  return sceAppInstUtilAppInstallAll(0);
}

/* copie de la base des applications, avec son journal (WAL) s'il y en a un : un jeu tout
   juste installe ou monte peut n'etre encore que dans le journal */
static int copy_appinfo(void) {
  struct stat st;
  remove(DB_COPY "-wal");
  remove(DB_COPY "-shm");
  if (copy_file(APPINFO_DB, DB_COPY)) return -1;
  if (!stat(APPINFO_DB "-wal", &st) && st.st_size > 0 && copy_file(APPINFO_DB "-wal", DB_COPY "-wal"))
    remove(DB_COPY "-wal");
  return 0;
}

/* signature de la base : change quand une application est installee, montee ou supprimee */
static long long appinfo_sig(void) {
  struct stat a, w;
  long long s = 0;
  if (!stat(APPINFO_DB, &a)) s = (long long)a.st_mtime * 1000003LL + (long long)a.st_size;
  if (!stat(APPINFO_DB "-wal", &w)) s = s * 31 + (long long)w.st_mtime * 1000003LL + (long long)w.st_size;
  return s;
}
static long long catalog_sig;

/* La tuile est-elle enregistree dans la base des applications ? 1 oui, 0 non, -1 on ne sait pas */
static int app_registered(const char *id) {
  if (copy_appinfo()) return -1;
  sqlite3 *db;
  if (sqlite3_open_v2(DB_COPY, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) { sqlite3_close(db); return -1; }
  sqlite3_stmt *st;
  int found = -1;
  if (sqlite3_prepare_v2(db, "select 1 from tbl_appinfo where titleId = ? limit 1", -1, &st, NULL) == SQLITE_OK) {
    sqlite3_bind_text(st, 1, id, -1, SQLITE_STATIC);
    found = sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
  }
  sqlite3_close(db);
  return found;
}

/* vraie inscription de la tuile (celle que l'accueil sait supprimer), pas celle que le systeme
   ajoute pour /system_ex (« shellapp »). -1 : base illisible */
static int relay_installed(void) {
  if (copy_appinfo()) return -1;
  sqlite3 *db;
  if (sqlite3_open_v2(DB_COPY, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) { sqlite3_close(db); return -1; }
  sqlite3_stmt *st;
  int found = -1;
  if (sqlite3_prepare_v2(db, "SELECT 1 FROM tbl_appinfo WHERE titleId = ? AND metaDataId LIKE 'prior:internal%' LIMIT 1", -1, &st, NULL) == SQLITE_OK) {
    sqlite3_bind_text(st, 1, RELAY_ID, -1, SQLITE_STATIC);
    found = sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
  }
  sqlite3_close(db);
  return found;
}

/* marque posee seulement quand la vraie inscription est vue : si le systeme la nomme autrement
   (autre firmware), Launcher5 ne se croit jamais supprime et ne retire rien de lui-meme */
static void tile_mark_sync(void) {
  struct stat st;
  if (stat(TILE_MARK, &st) && relay_installed() == 1) {
    FILE *mk = fopen(TILE_MARK, "w");
    if (mk) fclose(mk);
  }
}

/* Desinstallation : une appli installee par dossier (sans PKG) n'est pas retiree par le systeme
   (il repond OK sans rien faire) et l'accueil refuse de la supprimer. On efface donc ses lignes
   des deux bases ; la tuile disparait au redemarrage suivant. Seul cet identifiant est vise. */
static int sql_run(sqlite3 *db, const char *sql, const char *a, const char *b) {
  sqlite3_stmt *st;
  if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) return 0;
  if (a) sqlite3_bind_text(st, 1, a, -1, SQLITE_TRANSIENT);
  if (b) sqlite3_bind_text(st, 2, b, -1, SQLITE_TRANSIENT);
  sqlite3_step(st);
  sqlite3_finalize(st);
  return sqlite3_changes(db);
}
static int forget_app(const char *id) {
  char loc[64], flag[64], cid[96] = "";
  snprintf(loc, sizeof loc, "cid:local:%s", id);
  snprintf(flag, sizeof flag, "nsx_content_flag_%s", id);
  int n = 0;
  sqlite3 *db;
  if (sqlite3_open_v2(APPINFO_DB, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK) {
    sqlite3_busy_timeout(db, 5000);
    n += sql_run(db, "DELETE FROM tbl_appinfo WHERE titleId = ?", id, NULL);
    n += sql_run(db, "DELETE FROM tbl_conceptinfo WHERE local_concept_id = ?", loc, NULL);
  }
  sqlite3_close(db);
  if (sqlite3_open_v2("/system_data/priv/mms/app.db", &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK) {
    sqlite3_busy_timeout(db, 5000);
    /* tables par utilisateur (suffixe) : on les trouve par leur nom */
    char tabs[16][64];
    int nt = 0;
    sqlite3_stmt *st;
    if (sqlite3_prepare_v2(db, "SELECT name FROM sqlite_master WHERE type='table' AND (name LIKE 'tbl_iconinfo_%' "
                           "OR name LIKE 'tbl_concepticoninfo_%' OR name LIKE 'tbl_info_%')", -1, &st, NULL) == SQLITE_OK) {
      while (nt < 16 && sqlite3_step(st) == SQLITE_ROW)
        snprintf(tabs[nt++], sizeof tabs[0], "%s", (const char *)sqlite3_column_text(st, 0));
      sqlite3_finalize(st);
    }
    char q[256];
    for (int i = 0; i < nt; i++) {               /* concept propre a l'icone (cid:scp:... des anciennes versions) */
      if (strncmp(tabs[i], "tbl_iconinfo_", 13)) continue;
      snprintf(q, sizeof q, "SELECT localConceptId FROM \"%s\" WHERE titleId = ?", tabs[i]);
      if (sqlite3_prepare_v2(db, q, -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW && sqlite3_column_text(st, 0))
          snprintf(cid, sizeof cid, "%s", (const char *)sqlite3_column_text(st, 0));
        sqlite3_finalize(st);
      }
      if (cid[0]) {                              /* concept partage avec une autre appli : on n'y touche pas */
        snprintf(q, sizeof q, "SELECT 1 FROM \"%s\" WHERE localConceptId = ? AND titleId <> ? LIMIT 1", tabs[i]);
        if (sqlite3_prepare_v2(db, q, -1, &st, NULL) == SQLITE_OK) {
          sqlite3_bind_text(st, 1, cid, -1, SQLITE_TRANSIENT);
          sqlite3_bind_text(st, 2, id, -1, SQLITE_TRANSIENT);
          if (sqlite3_step(st) == SQLITE_ROW) cid[0] = 0;
          sqlite3_finalize(st);
        }
      }
    }
    n += sql_run(db, "DELETE FROM tbl_contentinfo WHERE titleId = ?", id, NULL);
    n += sql_run(db, "DELETE FROM tbl_conceptmetadata WHERE localConceptId IN (?, ?)", loc, cid[0] ? cid : loc);
    for (int i = 0; i < nt; i++) {
      if (!strncmp(tabs[i], "tbl_iconinfo_", 13)) snprintf(q, sizeof q, "DELETE FROM \"%s\" WHERE titleId = ?", tabs[i]);
      else if (!strncmp(tabs[i], "tbl_concepticoninfo_", 20)) snprintf(q, sizeof q, "DELETE FROM \"%s\" WHERE localConceptId IN (?, ?)", tabs[i]);
      else snprintf(q, sizeof q, "DELETE FROM \"%s\" WHERE key = ?", tabs[i]);
      if (!strncmp(tabs[i], "tbl_iconinfo_", 13)) n += sql_run(db, q, id, NULL);
      else if (!strncmp(tabs[i], "tbl_concepticoninfo_", 20)) n += sql_run(db, q, loc, cid[0] ? cid : loc);
      else n += sql_run(db, q, flag, NULL);
    }
  }
  sqlite3_close(db);
  return n;
}

/* Tuile « Launcher5 » sur l'accueil de la PS5 : installee si elle manque,
   reinstallee si elle a ete supprimee de l'accueil */
/* remplace l'icone de la tuile si elle a change (fichier present uniquement) */
static int refresh_icon(const char *path) {
  size_t n = fake_icon_end - fake_icon;
  struct stat st;
  if (stat(path, &st)) return 0;
  if ((size_t)st.st_size == n) {
    FILE *f = fopen(path, "rb");
    if (f) {
      uint8_t *b = malloc(n);
      int same = b && fread(b, 1, n, f) == n && !memcmp(b, fake_icon, n);
      free(b);
      fclose(f);
      if (same) return 0;
    }
  }
  logf("icone de la tuile mise a jour : %s (%d)", path, write_file(path, fake_icon, n, 0644));
  return 1;
}

/* Les versions d'avant la 2.5.15 copiaient l'appli dans /system_ex : le systeme l'a aussi
   inscrite comme appli systeme (« normal:shellapp »). L'accueil ne sait pas supprimer cette
   inscription-la : la tuile restait en fantome. Seule celle de Launcher5 est retiree, et
   seulement si sa vraie inscription (comme les autres applis) existe. */
static int forget_shell_copy(const char *id) {
  sqlite3 *db;
  int n = 0;
  if (sqlite3_open_v2(APPINFO_DB, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK) {
    sqlite3_busy_timeout(db, 5000);
    sqlite3_stmt *st;
    int normal = 0;
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM tbl_appinfo WHERE titleId = ? AND metaDataId LIKE 'prior:internal%' LIMIT 1", -1, &st, NULL) == SQLITE_OK) {
      sqlite3_bind_text(st, 1, id, -1, SQLITE_TRANSIENT);
      normal = sqlite3_step(st) == SQLITE_ROW;
      sqlite3_finalize(st);
    }
    if (normal) n = sql_run(db, "DELETE FROM tbl_appinfo WHERE titleId = ? AND metaDataId LIKE '%shellapp%'", id, NULL);   /* normal: et prior: */
  }
  sqlite3_close(db);
  return n;
}

/* La tuile a ete supprimee depuis l'accueil : Launcher5 ne la remet pas. Seulement au
   demarrage automatique (un envoi a la main reinstalle, c'est un choix). */
static int tile_removed_by_user(int chain) {
  struct stat st;                                /* ShadowMount peut avoir deja recree les fichiers : seule l'inscription compte */
  return chain && !stat(TILE_MARK, &st) && relay_installed() == 0;
}

static int xp_delete(const char *p);
static int remount_system_ex_rw(void);
static void al_find(const char *root, char *out, size_t n);
static int in_boot_chain(void);
static int copy_file(const char *src, const char *dst);
/* fin de la desinstallation commencee depuis l'accueil : tout ce que Launcher5 a pose, sauf
   les reglages et les fichiers de l'utilisateur (/data/launcher5) */
static void finish_removal(void) {
  logf("tuile supprimee depuis l'accueil : desinstallation de Launcher5");
  logf("desinstallation : inscription retiree des bases (%d lignes)", forget_app(RELAY_ID));
#ifdef L5_HAVE_GPU
  struct statfs sf;
  if (!statfs(GPU_MNT, &sf) && !strcmp(sf.f_fstypename, "nullfs")) logf("desinstallation : demontage (%d)", unmount(GPU_MNT, MNT_FORCE) ? errno : 0);
  if (statfs(GPU_MNT, &sf) || strcmp(sf.f_fstypename, "nullfs")) {
    remount_system_ex_rw();
    xp_delete(GPU_MNT);
    xp_delete(GPU_DIR);
  }
#endif
  xp_delete("/user/app/" RELAY_ID);
  xp_delete("/user/appmeta/" RELAY_ID);
  struct stat st;
  if (!stat("/data/OnionHEN/plugins/LNCH00005.elf", &st)) logf("desinstallation : plugin OnionHEN retire (%d)", remove("/data/OnionHEN/plugins/LNCH00005.elf"));
  char dir[512], al[600], bak[620], tmp[620], l[512];
  al_find("", dir, sizeof dir);
  snprintf(al, sizeof al, "%s/autoload.txt", dir);
  snprintf(bak, sizeof bak, "%s/autoload.txt.l5bak", dir);
  snprintf(tmp, sizeof tmp, "%s/autoload.txt.l5tmp", dir);
  if (in_boot_chain()) {
    if (!stat(bak, &st) && !copy_file(bak, al)) remove(bak);   /* l'ancien fichier, tel quel */
    else {
      FILE *f = fopen(al, "r"), *o = f ? fopen(tmp, "w") : NULL;
      while (f && o && fgets(l, sizeof l, f)) {
        char *t = l;
        while (*t == ' ' || *t == '\t') t++;
        if (!strncmp(t, "launcher5.elf", 13) && (t[13] == 0 || t[13] == '\r' || t[13] == '\n' || t[13] == ' ')) continue;
        fputs(l, o);
      }
      if (f) fclose(f);
      if (!o || fclose(o) || rename(tmp, al)) remove(tmp);
    }
    snprintf(tmp, sizeof tmp, "%s/launcher5.elf", dir);
    remove(tmp);
    logf("desinstallation : autoload.txt remis");
  }
  int pm = pm_unlink();
  logf("desinstallation : Payload Manager, %d element(s) retire(s)", pm);
  remove(TILE_MARK);
  remove(PM_MARK);                               /* a la reinstallation, les questions seront reposees */
  remove(AL_MARK);
  notify(pm > 0 ? "Launcher5 supprimé, et retiré de Payload Manager" : "Launcher5 supprimé");
}

static int install_relay_app(void) {
  struct stat st;
  int files = !stat("/user/app/" RELAY_ID "/sce_sys/param.json", &st) || !stat("/user/appmeta/" RELAY_ID "/param.json", &st);
  int reg = relay_installed();                  /* l'inscription systeme seule ne suffit pas : on refait la vraie */
  if (files && reg != 0) {           /* deja installee : l'icone suit la version */
    int changed = refresh_icon("/user/app/" RELAY_ID "/sce_sys/icon0.png");
    changed |= refresh_icon("/user/app/" RELAY_ID "/icon0.png");
    if (changed) {                   /* l'accueil garde l'ancienne image : on reinscrit la tuile */
      sceAppInstUtilInitialize();
      logf("tuile reinscrite pour la nouvelle icone : %d", install_app(RELAY_ID, "/user/app/"));
    }
    tile_mark_sync();                /* la tuile est a nous : sa suppression depuis l'accueil sera respectee */
    return 0;
  }
  logf("installation de la tuile Launcher5 (" RELAY_ID ")");
  if (mkdir("/user/app/" RELAY_ID, 0755) && errno != EEXIST) return -1;
  if (mkdir("/user/app/" RELAY_ID "/sce_sys", 0755) && errno != EEXIST) return -1;
  if (write_file("/user/app/" RELAY_ID "/sce_sys/param.json", fake_param, fake_param_end - fake_param, 0644)) return -1;
  if (write_file("/user/app/" RELAY_ID "/sce_sys/icon0.png", fake_icon, fake_icon_end - fake_icon, 0644)) return -1;
  sceAppInstUtilInitialize();
  int r = install_app(RELAY_ID, "/user/app/");
  tile_mark_sync();
  return r;
}

#ifdef L5_HAVE_GPU
static pid_t pid_by_name(const char *name);
static int alive(pid_t pid);
/* fichier identique a celui integre ? */
static int same_content(const char *path, const uint8_t *d, size_t n) {
  struct stat st;
  if (stat(path, &st) || (size_t)st.st_size != n) return 0;
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  uint8_t *b = malloc(n);
  int same = b && fread(b, 1, n, f) == n && !memcmp(b, d, n);
  free(b);
  fclose(f);
  return same;
}

/* ecrit le fichier s'il a change : -1 erreur, 0 deja a jour, 1 ecrit */
static int put_file(const char *path, const uint8_t *d, size_t n, int mode) {
  if (same_content(path, d, n)) return 0;
  char tmp[256];
  snprintf(tmp, sizeof tmp, "%s.l5new", path);
  if (write_file(tmp, d, n, mode)) { remove(tmp); return -1; }
  if (rename(tmp, path)) { remove(tmp); return -1; }
  return 1;
}

/* /system_ex en ecriture (comme le fait le lanceur de homebrews) */
static int remount_system_ex_rw(void) {
#define IOV(s) { (void *)(s), (s) ? strlen(s) + 1 : 0 }
  struct iovec iov[] = {
    IOV("from"), IOV("/dev/ssd0.system_ex"), IOV("fspath"), IOV("/system_ex"),
    IOV("fstype"), IOV("exfatfs"), IOV("large"), IOV("yes"), IOV("timezone"), IOV("static"),
    IOV("async"), IOV(NULL), IOV("ignoreacl"), IOV(NULL),
  };
#undef IOV
  return nmount(iov, sizeof iov / sizeof iov[0], MNT_UPDATE);
}

static int xp_delete(const char *p);
/* ancienne tuile GPU (LNCH00006, versions precedentes) : desinstallee, une seule tuile reste */
static void remove_old_gpu_tile(void) {
  struct stat st;
  int reg = app_registered(OLD_GPU_ID);
  if (reg <= 0 && stat("/user/app/" OLD_GPU_ID, &st) && stat("/system_ex/app/" OLD_GPU_ID, &st)) return;
  int app = sceSystemServiceGetAppIdOfRunningBigApp();   /* encore ouverte (version precedente) : fermee d'abord */
  char tid[32] = { 0 };
  if (app > 0 && !sceSystemServiceGetAppTitleId(app, tid) && !strcmp(tid, OLD_GPU_ID)) {
    sceSystemServiceKillApp(app, -1, 0, 0);
    usleep(800 * 1000);
  }
  if (reg > 0) { sceAppInstUtilInitialize(); logf("ancienne tuile GPU retiree (%d)", sceAppInstUtilAppUnInstall(OLD_GPU_ID)); }
  xp_delete("/user/app/" OLD_GPU_ID);
  xp_delete("/system_ex/app/" OLD_GPU_ID);
  xp_delete("/user/appmeta/" OLD_GPU_ID);
}

/* Interface GPU : application native (eboot.bin) installee par le bootstrap, sous la tuile Launcher5 */
static int gpu_installed;
#define GPU_ICON fake_icon
#define GPU_ICON_END fake_icon_end
static int gpu_mounted(void) {
  struct statfs sf;
  return !statfs(GPU_MNT, &sf) && !strcmp(sf.f_fstypename, "nullfs");
}

/* point de montage vide dans /system_ex : les anciennes versions y copiaient l'appli, retiree ici */
static int gpu_mountpoint(void) {
  struct stat st;
  if (gpu_mounted()) return 0;
  int old = !stat(GPU_MNT "/eboot.bin", &st) || !stat(GPU_MNT "/sce_sys", &st);
  if (!old && !stat(GPU_MNT, &st)) return 0;
  if (remount_system_ex_rw()) { logf("interface GPU : /system_ex inaccessible (%d)", errno); return -1; }
  if (old) {                                     /* refaite au prochain demarrage si /system_ex reste en lecture seule */
    xp_delete(GPU_MNT);
    if (stat(GPU_MNT "/eboot.bin", &st)) logf("interface GPU : ancienne copie retiree de /system_ex");
    else logf("interface GPU : ancienne copie non retiree (%d), nouvel essai au prochain demarrage", errno);
  }
  if (mkdir(GPU_MNT, 0755) && errno != EEXIST) { logf("interface GPU : point de montage impossible (%d)", errno); return -1; }
  return 0;
}

static int gpu_mount(void) {
  if (gpu_mounted()) return 0;
#define IOV(s) { (void *)(s), (s) ? strlen(s) + 1 : 0 }
  struct iovec iov[] = { IOV("fstype"), IOV("nullfs"), IOV("from"), IOV(GPU_DIR), IOV("fspath"), IOV(GPU_MNT) };
#undef IOV
  int e = nmount(iov, sizeof iov / sizeof iov[0], 0);
  logf("interface GPU : %s monte sur %s (%d)", GPU_DIR, GPU_MNT, e ? errno : 0);
  return e;
}

static int install_gpu_app(void) {
  remove_old_gpu_tile();
  mkdir(HB_DIR, 0755);
  if (mkdir(GPU_DIR, 0755) && errno != EEXIST) {
    logf("interface GPU : %s impossible (%d)", GPU_DIR, errno);
    return -1;
  }
  if (gpu_mountpoint() || gpu_mount()) return -1;
  /* empreinte de la version installee : on ne relit pas les 35 Mo a chaque ouverture */
  char stamp[96], cur[96] = "";
  snprintf(stamp, sizeof stamp, "%s %zu %zu %s %s", L5_VERSION, (size_t)(gpu_eboot_end - gpu_eboot),
           (size_t)(gpu_libc_end - gpu_libc), __DATE__, __TIME__);
  struct stat st;
  FILE *sf = fopen(GPU_DIR "/l5stamp", "r");
  if (sf) { if (!fgets(cur, sizeof cur, sf)) cur[0] = 0; fclose(sf); }
  cur[strcspn(cur, "\r\n")] = 0;
  if (!strcmp(cur, stamp) && !stat(GPU_DIR "/eboot.bin", &st) && !stat("/user/app/" GPU_ID "/sce_sys/param.json", &st)
      && app_registered(GPU_ID) != 0) {
    gpu_installed = 1;
    return 0;
  }
  mkdir(GPU_DIR "/sce_module", 0755);
  mkdir(GPU_DIR "/sce_sys", 0755);
  mkdir("/user/app/" GPU_ID, 0755);
  mkdir("/user/app/" GPU_ID "/sce_sys", 0755);
  int r[6] = {
    put_file(GPU_DIR "/eboot.bin", gpu_eboot, gpu_eboot_end - gpu_eboot, 0755),
    put_file(GPU_DIR "/sce_module/libc.prx", gpu_libc, gpu_libc_end - gpu_libc, 0755),
    put_file(GPU_DIR "/sce_sys/param.json", gpu_param, gpu_param_end - gpu_param, 0644),
    put_file(GPU_DIR "/sce_sys/icon0.png", GPU_ICON, GPU_ICON_END - GPU_ICON, 0644),
    put_file("/user/app/" GPU_ID "/sce_sys/param.json", gpu_param, gpu_param_end - gpu_param, 0644),
    put_file("/user/app/" GPU_ID "/sce_sys/icon0.png", GPU_ICON, GPU_ICON_END - GPU_ICON, 0644),
  };
  int changed = 0;
  for (int i = 0; i < 6; i++) {
    if (r[i] < 0) { logf("interface GPU : ecriture impossible (fichier %d)", i); return -1; }
    changed |= r[i];
  }
  int reg = app_registered(GPU_ID);
  if (changed || reg == 0) {
    sceAppInstUtilInitialize();
    int e = install_app(GPU_ID, "/user/app/");
    logf("interface GPU : application %s (%d)", reg == 0 ? "installee" : "mise a jour", e);
  }
  sf = fopen(GPU_DIR "/l5stamp", "w");
  if (sf) { fprintf(sf, "%s\n", stamp); fclose(sf); }
  gpu_installed = 1;
  return 0;
}

/* l'interface est toujours l'appli GPU : plus de dessin classique en secours */
static int gpu_wanted(void) {
  remove(GPU_FAILED);                            /* marques des anciennes versions */
  remove(DATA_DIR "/no_gpu");
  return gpu_installed;
}

/* droits complets pour l'interface GPU (hors du bac a sable, comme l'interface logicielle) */
/* l'interface GPU ecrit « attente des droits » dans le journal une fois demarree : avant,
   elle charge encore ses modules depuis /app0 et ne les trouverait plus hors du bac a sable */
static long log_size(void) { struct stat st; return stat(LOG_PATH, &st) ? 0 : (long)st.st_size; }
static int ui_waiting(long from, pid_t pid) {
  FILE *f = fopen(LOG_PATH, "r");
  if (!f) return 0;
  fseek(f, from, SEEK_SET);
  char line[256], want[64];
  snprintf(want, sizeof want, "attente des droits (pid %d)", (int)pid);
  int found = 0;
  while (!found && fgets(line, sizeof line, f)) found = strstr(line, want) != NULL;
  fclose(f);
  return found;
}
static long gpu_log_from;
static int raise_app(pid_t pid) {
  /* jamais pendant le chargement des modules : console occupee (une autre appli se ferme),
     il peut durer plus de 10 s ; des droits donnes trop tot le font echouer */
  for (int i = 0; i < 600 && !ui_waiting(gpu_log_from, pid) && alive(pid); i++) usleep(100 * 1000);
  if (!ui_waiting(gpu_log_from, pid)) return -2;
  int e = elfldr_raise_privileges(pid);
  if (!e) e = kernel_set_ucred_authid(pid, 0x4801000000000013L);
  return e;
}

/* Lecture des dossiers pour l'interface GPU : une application n'a pas le droit de lister
   un dossier (appel refuse par le systeme). Elle demande la liste au bootstrap par une
   connexion locale (127.0.0.1 seulement) : chemin en entree, une ligne par element
   (« d nom » pour un dossier, « f nom » sinon) en sortie. */
#define DIR_PORT 5051
static long long xp_size(const char *p, int *files);
static int xp_allowed(const char *p);
static void *dir_client(void *arg) {
  int c = (int)(intptr_t)arg;
  struct timeval tv = { 3, 0 };                  /* jamais de fil bloque sans fin */
  setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  char path[1024];
  size_t n = 0;
  while (n + 1 < sizeof path) {
    ssize_t r = recv(c, path + n, 1, 0);
    if (r <= 0 || path[n] == '\n') break;
    n++;
  }
  path[n] = 0;
  if (!strncmp(path, "?df ", 4)) {              /* espace libre et taille d'un stockage */
    struct statvfs v;
    char out[64];
    int len = statvfs(path + 4, &v) ? snprintf(out, sizeof out, "-1 -1\n")
      : snprintf(out, sizeof out, "%lld %lld\n", (long long)v.f_bavail * (long long)v.f_frsize, (long long)v.f_blocks * (long long)v.f_frsize);
    send(c, out, len, 0);
    close(c);
    return NULL;
  }
  if (!strncmp(path, "?du ", 4)) {              /* taille d'un jeu ou d'un dossier, nombre de fichiers */
    struct timeval tv = { 60, 0 };
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    char out[64];
    int files = 0, len;
    const char *q = path + 4;
    if (!xp_allowed(q) || !strcmp(q, "/") || !strcmp(q, "/mnt"))   /* /dev compris */
      len = snprintf(out, sizeof out, "-1 -1\n");
    else { long long sz = xp_size(path + 4, &files); len = snprintf(out, sizeof out, "%lld %d\n", sz, files); }
    send(c, out, len, 0);
    close(c);
    return NULL;
  }
  DIR *d = n ? opendir(path) : NULL;
  if (d) {
    struct dirent *e;
    char line[600];
    while ((e = readdir(d))) {
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
      int isdir = e->d_type == DT_DIR;
      if (e->d_type == DT_UNKNOWN) {             /* certains disques (exFAT) ne le disent pas */
        char full[1400];
        struct stat st;
        snprintf(full, sizeof full, "%s/%s", path, e->d_name);
        isdir = !stat(full, &st) && S_ISDIR(st.st_mode);
      }
      int len = snprintf(line, sizeof line, "%c %s\n", isdir ? 'd' : 'f', e->d_name);
      if (send(c, line, len, 0) != len) break;
    }
    closedir(d);
  }
  close(c);
  return NULL;
}
static void *dir_server(void *arg) {
  (void)arg;
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0) return NULL;
  int one = 1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  struct sockaddr_in a = { 0 };
  a.sin_family = AF_INET;
  a.sin_port = htons(DIR_PORT);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int bound = 0;
  for (int i = 0; i < 40 && !(bound = !bind(s, (struct sockaddr *)&a, sizeof a)); i++) usleep(250 * 1000);   /* ancien bootstrap */
  if (!bound || listen(s, 16)) { logf("dossiers : service local indisponible (%d)", errno); close(s); return NULL; }
  for (;;) {
    int c = accept(s, NULL, NULL);
    if (c < 0) { usleep(100 * 1000); continue; }
    pthread_t t;
    if (pthread_create(&t, NULL, dir_client, (void *)(intptr_t)c)) close(c);
    else pthread_detach(t);
  }
  return NULL;
}

static pid_t gpu_pid(void) {
  int app = sceSystemServiceGetAppIdOfRunningBigApp();
  char tid[32] = { 0 };
  if (app <= 0 || sceSystemServiceGetAppTitleId(app, tid) || strcmp(tid, GPU_ID)) return -1;
  return pid_by_name("eboot.bin");
}
#endif

/* ------------------------------------------------------------------ */
/* Catalogue des applications (base appinfo.db de la console)          */
/* ------------------------------------------------------------------ */
typedef struct {
  char id[16], title[128], title_loc[128], cid[64], category[16];
  int app_type, cat_type, ps4;
} Rec;

static Rec *recs;
static int nrecs, caprecs;

static Rec *rec_get(const char *id) {
  for (int i = 0; i < nrecs; i++) if (!strcmp(recs[i].id, id)) return &recs[i];
  if (nrecs == caprecs) { caprecs = caprecs ? caprecs * 2 : 128; recs = realloc(recs, sizeof(Rec) * caprecs); }
  Rec *r = &recs[nrecs++];
  memset(r, 0, sizeof *r);
  snprintf(r->id, sizeof r->id, "%s", id);
  return r;
}

static int has_word(const char *title, const char *const *words) {
  char low[256];
  size_t i = 0;
  for (; title[i] && i < sizeof low - 1; i++) low[i] = (char)tolower((unsigned char)title[i]);
  low[i] = 0;
  for (int w = 0; words[w]; w++) if (strstr(low, words[w])) return 1;
  return 0;
}

static const char *const MEDIA_WORDS[] = {
  "tv", "radio", "video", "vidéo", "music", "musique", "player", "youtube", "netflix", "vlc", "jelly", "plex",
  "kodi", "stream", "twitch", "spotify", "disney", "prime", "crunchyroll", "ciné", "cine", "movie", "media", "cd ", NULL
};
static const char *const EMU_WORDS[] = {
  "emu", "pcsx", "ps5sx2", "dolphin", "porpoise", "retroarch", "eden", "switch", "xps", "mame", "fbneo", "snes",
  "nes", "gba", "genesis", "duck", "ppsspp", "mednafen", "scumm", "ryujinx", "citra", "cemu", "x360", "xenia", NULL
};

static void json_str(FILE *f, const char *s) {
  fputc('"', f);
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') fprintf(f, "\\%c", c);
    else if (c < 0x20) fprintf(f, "\\u%04x", c);
    else fputc(c, f);
  }
  fputc('"', f);
}

static int same_file(const char *a, const char *b) {
  FILE *x = fopen(a, "rb"), *y = fopen(b, "rb");
  int same = x && y;
  while (same) {
    int c = fgetc(x), d = fgetc(y);
    if (c != d) same = 0;
    if (c == EOF || d == EOF) break;
  }
  if (x) fclose(x);
  if (y) fclose(y);
  return same;
}

static int export_catalog(void) {
  catalog_sig = appinfo_sig();
  if (copy_appinfo()) { logf("copie de appinfo.db impossible"); return -1; }
  sqlite3 *db;
  if (sqlite3_open_v2(DB_COPY, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) { logf("ouverture appinfo.db impossible"); return -1; }
  sqlite3_stmt *st;
  const char *q = "select titleId, key, val from tbl_appinfo where key in "
                  "('TITLE',?1,'CONTENT_ID','APP_TYPE','CATEGORY_TYPE','CATEGORY','_ps_platform')";
  if (sqlite3_prepare_v2(db, q, -1, &st, NULL) != SQLITE_OK) { sqlite3_close(db); return -1; }
  sqlite3_bind_text(st, 1, i18n_title_key(), -1, SQLITE_STATIC);   /* nom dans la langue de la console */
  nrecs = 0;
  while (sqlite3_step(st) == SQLITE_ROW) {
    const char *id = (const char *)sqlite3_column_text(st, 0);
    const char *k = (const char *)sqlite3_column_text(st, 1);
    const char *v = (const char *)sqlite3_column_text(st, 2);
    if (!id || !k) continue;
    if (!v) v = "";
    Rec *r = rec_get(id);
    if (!strcmp(k, "TITLE")) snprintf(r->title, sizeof r->title, "%s", v);
    else if (!strcmp(k, i18n_title_key())) snprintf(r->title_loc, sizeof r->title_loc, "%s", v);
    else if (!strcmp(k, "CONTENT_ID")) snprintf(r->cid, sizeof r->cid, "%s", v);
    else if (!strcmp(k, "CATEGORY")) snprintf(r->category, sizeof r->category, "%s", v);
    else if (!strcmp(k, "APP_TYPE")) r->app_type = atoi(v);
    else if (!strcmp(k, "CATEGORY_TYPE")) r->cat_type = atoi(v);
    else if (!strcmp(k, "_ps_platform")) r->ps4 = atoi(v) == 1;
  }
  sqlite3_finalize(st);
  sqlite3_close(db);

  FILE *f = fopen(CATALOG_PATH ".tmp", "w");
  if (!f) return -1;
  fprintf(f, "[\n");
  int first = 1, count = 0;
  for (int i = 0; i < nrecs; i++) {
    Rec *r = &recs[i];
    if (!r->title[0] || !strncmp(r->id, "NPXS", 4) || !strcmp(r->id, "FAKE00000") || !strcmp(r->id, RELAY_ID)) continue;
    char pub[8] = "";
    snprintf(pub, sizeof pub, "%.6s", r->cid);
    int homebrew = !r->cid[0] || !strcmp(r->cid, "0") || !strcmp(pub, "IV9999") ||
                   (!strcmp(pub, "UP9000") && r->app_type == 5);
    int ps4 = r->ps4 || !strncmp(r->category, "gd", 2) || !strncmp(r->id, "CUSA", 4);
    const char *kind = homebrew ? "homebrew" : ps4 ? "ps4" : (r->app_type == 1 || r->cat_type == 0) ? "ps5" : "media";
    const char *title = r->title_loc[0] ? r->title_loc : r->title;
    int media = !strcmp(kind, "media") || (homebrew && has_word(title, MEDIA_WORDS));
    int emu = homebrew && has_word(title, EMU_WORDS);
    fprintf(f, "%s {\"id\": ", first ? "" : ",\n");
    json_str(f, r->id);
    fprintf(f, ", \"title\": ");
    json_str(f, title);
    fprintf(f, ", \"kind\": \"%s\", \"media\": %s, \"emu\": %s}", kind, media ? "true" : "false", emu ? "true" : "false");
    first = 0;
    count++;
  }
  fprintf(f, "\n]\n");
  fclose(f);
  if (same_file(CATALOG_PATH ".tmp", CATALOG_PATH)) { remove(CATALOG_PATH ".tmp"); return 0; }
  rename(CATALOG_PATH ".tmp", CATALOG_PATH);
  logf("catalogue : %d applications", count);
  return 0;
}

/* ------------------------------------------------------------------ */
/* Lancements                                                          */
/* ------------------------------------------------------------------ */
int sceSystemServiceLaunchWebBrowser(const char *uri, void *param);

/* Tuile « page web » (Payload Manager, ShadowMount+, WebKit Autoloader…) : pas de programme,
   seulement une adresse a ouvrir dans le navigateur. 1 si c'en est une. */
static int web_tile(const char *title_id, char *uri, size_t n) {
  static const char *const DIRS[] = { "/user/app/%s", "/system_ex/app/%s" };
  for (int i = 0; i < 2; i++) {
    char dir[128], path[192], buf[8192];
    snprintf(dir, sizeof dir, DIRS[i], title_id);
    snprintf(path, sizeof path, "%s/eboot.bin", dir);
    if (!access(path, F_OK)) return 0;
    snprintf(path, sizeof path, "%s/sce_sys/param.json", dir);
    FILE *f = fopen(path, "rb");
    if (!f) continue;
    buf[fread(buf, 1, sizeof buf - 1, f)] = 0;
    fclose(f);
    char *p = strstr(buf, "\"deeplinkUri\"");
    if (!p || !(p = strchr(p + 13, ':')) || !(p = strchr(p, '"'))) continue;
    size_t k = 0;
    for (p++; *p && *p != '"' && k + 1 < n; p++) if (*p != '\\') uri[k++] = *p;   /* « http:\/\/ » possible */
    uri[k] = 0;
    if (!strncmp(uri, "http://", 7) || !strncmp(uri, "https://", 8)) return 1;
  }
  return 0;
}

/* 0 : lance, 1 : page ouverte dans le navigateur, negatif : erreur */
static int launch_title_args(const char *title_id, char **argv) {
  app_launch_ctx_t ctx = { 0 };
  int app_id, err, closed = 0;
  if ((err = sceUserServiceGetForegroundUser(&ctx.user_id))) return err;
  time_t t0 = time(NULL);
  if ((app_id = sceSystemServiceGetAppIdOfRunningBigApp()) > 0) {
    closed = 1;
    sceSystemServiceKillApp(app_id, -1, 0, 0);
    do usleep(300 * 1000);
    while (sceSystemServiceGetAppIdOfRunningBigApp() == app_id && time(NULL) - t0 < 10);
  }
  char uri[512];
  if (web_tile(title_id, uri, sizeof uri)) {
    err = sceSystemServiceLaunchWebBrowser(uri, NULL);
    logf("ouverture de %s dans le navigateur (%s) : %d", title_id, uri, err);
    return err < 0 ? err : 1;
  }
  ctx.structsize = sizeof ctx;
  err = sceSystemServiceLaunchApp(title_id, argv, &ctx);
  /* l'application fermee met parfois plusieurs secondes a disparaitre : la console refuse
     le lancement tant qu'elle est encore la */
  for (int i = 1; (unsigned)err == 0x80940010u && closed && time(NULL) - t0 < 15; i++) {
    if (i == 1) logf("lancement de %s refuse (0x%x) : attente de la fermeture de l'application ouverte", title_id, (unsigned)err);
    sleep(1);
    err = sceSystemServiceLaunchApp(title_id, argv, &ctx);
  }
  logf("lancement de %s : %d (%ld s)", title_id, err, (long)(time(NULL) - t0));
  return err < 0 ? err : 0;
}

static int launch_title(const char *title_id) {
  char *argv[] = { NULL };
  return launch_title_args(title_id, argv);
}

/* Jeu Switch : ProsperoEden (GPL) demarre directement le jeu donne par « --rom », et se ferme
   quand on le quitte (« --exit-after-game ») : on revient alors au launcher. */
static int launch_switch(const char *eden_id, char *rom) {
  char *argv[] = { "--rom", rom, "--exit-after-game", NULL };
  logf("jeu Switch avec %s : %s", eden_id, rom);
  return launch_title_args(eden_id, argv);
}

/* Jeu Switch 2 : Mariachii n'a pas d'argument de lancement ; il lit /data/mariachii/launch.txt
   au demarrage (une ligne : le chemin du jeu) et ouvre ce jeu directement. On ecrit ce fichier
   puis on ouvre Mariachii ; le launcher efface launch.txt a sa prochaine ouverture. */
static int launch_mariachii(const char *mar_id, char *rom) {
  struct stat st;
  if (stat(rom, &st)) { logf("jeu Switch 2 introuvable : %s", rom); return -1; }
  FILE *f = fopen(MARIACHII_DIR "/launch.txt", "w");
  if (f) { fprintf(f, "%s\n", rom); fclose(f); }
  else { logf("jeu Switch 2 : launch.txt non ecrit"); return -1; }
  logf("jeu Switch 2 avec Mariachii : %s", rom);
  char *argv[] = { NULL };
  return launch_title_args(mar_id, argv);
}

/* Jeu Wii U, 3DS ou DS : PS5-ECAM demarre directement le jeu donne par « --rom » et se ferme
   quand on le quitte (« --exit-after-game ») : on revient alors au launcher. */
static int launch_ecam(const char *emu_id, char *rom) {
  struct stat st;
  if (stat(rom, &st)) { logf("jeu introuvable : %s", rom); return -1; }
  char *argv[] = { "--rom", rom, "--exit-after-game", NULL };
  logf("jeu Wii U / 3DS / DS avec %s : %s", emu_id, rom);
  return launch_title_args(emu_id, argv);
}

/* Jeu PS2 : PS5SX2 (GPL) demarre directement le jeu nomme dans logs/disc-launch.txt (lu puis
   efface a son demarrage). Son reglage « flags/menuclose » le fait se fermer quand on quitte le
   jeu (L1 + R1 + pave tactile) au lieu d'ouvrir sa liste : on revient alors au launcher. Il est
   pose pour la partie seulement, et jamais touche si l'utilisateur l'a mis lui-meme. */
#define PS2_DIR    "/data/PCSX2"
#define PS2_NOTE   PS2_DIR "/logs/disc-launch.txt"
#define PS2_CLOSE  PS2_DIR "/flags/menuclose"
#define PS2_MARK   "launcher5\n"

static void ps2_close_flag(int on) {
  struct stat st;
  if (on) {
    if (stat(PS2_CLOSE, &st)) write_file(PS2_CLOSE, (const uint8_t *)PS2_MARK, sizeof PS2_MARK - 1, 0666);
    return;
  }
  char b[32] = { 0 };
  FILE *f = fopen(PS2_CLOSE, "r");
  if (!f) return;
  size_t n = fread(b, 1, sizeof b - 1, f);
  fclose(f);
  if (n == sizeof PS2_MARK - 1 && !memcmp(b, PS2_MARK, n)) remove(PS2_CLOSE);   /* le notre seulement */
}

static int launch_ps2(const char *emu_id, const char *rom, int come_back) {
  char note[1100];
  struct stat st;
  if (stat(rom, &st)) { logf("jeu PS2 introuvable : %s", rom); return -1; }
  static const char *const D[] = { PS2_DIR, PS2_DIR "/logs", PS2_DIR "/flags" };
  for (int i = 0; i < 3; i++) if (stat(D[i], &st)) { mkdir(D[i], 0777); chmod(D[i], 0777); }
  int n = snprintf(note, sizeof note, "%s\n", rom);
  remove(PS2_NOTE);
  if (write_file(PS2_NOTE, (const uint8_t *)note, (size_t)n, 0666)) { logf("jeu PS2 : %s impossible a ecrire", PS2_NOTE); return -1; }
  if (come_back) ps2_close_flag(1);
  logf("jeu PS2 avec %s : %s", emu_id, rom);
  char *argv[] = { NULL };
  int r = launch_title_args(emu_id, argv);
  if (r < 0) { remove(PS2_NOTE); ps2_close_flag(0); }
  return r;
}

/* Jeu Wii : Porpoise (GPL) le demarre avec « --rom », comme ProsperoEden. Un jeu d'un disque dur
   WBFS lui est donne par wii.c, qui lit le disque sans rien copier. */
static int launch_wii(const char *emu_id, const char *path) {
  char rom[600];
  struct stat st;
  if (!strncmp(path, "wbfs:", 5)) {
    if (wii_serve(path, rom, sizeof rom)) return -1;
  } else {
    if (stat(path, &st)) { logf("jeu Wii introuvable : %s", path); return -1; }
    snprintf(rom, sizeof rom, "%s", path);
  }
  char *argv[] = { "--rom", rom, "--exit-after-game", NULL };
  logf("jeu Wii avec %s : %s", emu_id, rom);
  int r = launch_title_args(emu_id, argv);
  if (r < 0) wii_unserve();
  return r;
}

/* Jeu Xbox 360 : PS5X360 (MIT) demarre directement le jeu donne en argument. « Retour a la
   bibliotheque » le fait redemarrer sur sa liste : son journal le dit, et on le ferme alors
   pour revenir au launcher. Si le jeu n'a pas pu demarrer, sa liste reste ouverte, avec la raison. */
static struct { char log[300]; long long at; int run, ours; } x360;

static int launch_x360(const char *emu_id, const char *path, int come_back) {
  char rom[700], dir[256] = "", lnk[96];
  struct stat st;
  if (stat(path, &st)) { logf("jeu Xbox 360 introuvable : %s", path); return -1; }
  snprintf(lnk, sizeof lnk, "/user/app/%s/mount.lnk", emu_id);
  FILE *f = fopen(lnk, "r");
  if (f) { if (!fgets(dir, sizeof dir, f)) dir[0] = 0; fclose(f); }
  dir[strcspn(dir, "\r\n")] = 0;
  if (dir[0] != '/') snprintf(dir, sizeof dir, "/data/homebrew/%s", emu_id);
  size_t l = strlen(dir);
  /* dans son propre dossier, il voit ses jeux sous /app0 */
  if (!strncmp(path, dir, l) && path[l] == '/') snprintf(rom, sizeof rom, "/app0%s", path + l);
  else snprintf(rom, sizeof rom, "%s", path);
  memset(&x360, 0, sizeof x360);
  snprintf(x360.log, sizeof x360.log, "%s/logs/boot.log", dir);
  x360.at = stat(x360.log, &st) ? 0 : (long long)st.st_size;
  x360.ours = come_back;
  char *argv[] = { rom, rom, NULL };            /* il lit le deuxieme argument ; le premier peut etre son propre nom */
  logf("jeu Xbox 360 avec %s : %s", emu_id, rom);
  int r = launch_title_args(emu_id, argv);
  if (r < 0) x360.ours = 0;
  return r;
}

/* 1 : la partie est finie et PS5X360 a rouvert sa liste */
static int x360_back(void) {
  struct stat st;
  char b[8192 + 1];
  if (!x360.ours || stat(x360.log, &st)) return 0;
  if (st.st_size < x360.at) x360.at = 0;         /* journal recommence */
  if (st.st_size == x360.at) return 0;
  FILE *f = fopen(x360.log, "rb");
  if (!f) return 0;
  int back = 0;
  while (!back) {
    if (fseeko(f, (off_t)x360.at, SEEK_SET)) break;
    size_t n = fread(b, 1, sizeof b - 1, f);
    while (n && b[n - 1] != '\n') n--;           /* lignes entieres seulement */
    if (!n) break;
    b[n] = 0;
    x360.at += (long long)n;
    for (char *s = b, *e; *s && (e = strchr(s, '\n')); s = e + 1) {
      *e = 0;
      if (strstr(s, "BOOT launch returned")) x360.run = 1;
      else if (strstr(s, "BOOT launch threw")) x360.run = 0;
      else if (strstr(s, "BOOT launcher") && !strstr(s, "BOOT launcher font")) { if (x360.run) back = 1; else x360.ours = 0; }
    }
  }
  fclose(f);
  return back;
}

static int read_request(char *type, char *value, char *cwd, size_t n) {
  FILE *f = fopen(REQUEST_PATH, "r");
  if (!f) return -1;
  char *bufs[3] = { type, value, cwd };
  for (int i = 0; i < 3; i++) {
    if (!fgets(bufs[i], (int)n, f)) bufs[i][0] = 0;
    bufs[i][strcspn(bufs[i], "\r\n")] = 0;
  }
  fclose(f);
  remove(REQUEST_PATH);
  return type[0] && value[0] ? 0 : -1;
}

static int alive(pid_t pid) { return pid > 0 && (kill(pid, 0) == 0 || errno != ESRCH); }

/* Le Lecteur de disques reste ouvert, dans un etat instable, apres un exploit qui passe
   par le lecteur multimedia. Tant qu'il est la, un payload qui touche au noyau (kstuff)
   peut faire planter la console : on le ferme proprement avant tout le reste
   (suspension, arret du processus, puis fermeture par le systeme). */
#define DISC_PLAYER_ID "NPXS40140"
int sceLncUtilSuspendApp(uint32_t app_id);

static pid_t pid_by_name(const char *name) {      /* liste des processus du noyau */
  int mib[4] = { 1 /* CTL_KERN */, 14 /* KERN_PROC */, 8 /* KERN_PROC_PROC */, 0 };
  size_t len = 0;
  pid_t found = -1;
  for (int tries = 0; tries < 4; tries++) {
    if (sysctl(mib, 4, NULL, &len, NULL, 0)) return -1;
    len += len / 2 + 65536;                      /* la liste peut grandir entre les deux appels */
    unsigned char *buf = malloc(len);
    if (!buf) return -1;
    if (sysctl(mib, 4, buf, &len, NULL, 0)) { free(buf); continue; }
    for (unsigned char *p = buf; p + 460 < buf + len;) {
      int size = *(int *)p;
      if (size <= 0) break;
      if (!strcmp((const char *)p + 447, name)) found = *(pid_t *)(p + 72);
      p += size;
    }
    free(buf);
    break;
  }
  return found;
}

static void close_disc_player(void) {
  int app = sceSystemServiceGetAppIdOfRunningBigApp();
  char tid[16] = "";
  if (app <= 0 || sceSystemServiceGetAppTitleId(app, tid) || strcmp(tid, DISC_PLAYER_ID)) return;
  logf("lecteur de disques ouvert (exploit) : fermeture avant tout le reste");
  logf("lecteur de disques : suspension (%d)", sceLncUtilSuspendApp((uint32_t)app));
  sleep(2);                                       /* l'accueil se stabilise */
  pid_t p = pid_by_name("SceDiscPlayer");
  if (p > 0) {
    logf("lecteur de disques : arret du processus %d (%d)", p, kill(p, SIGKILL));
    sleep(1);
  }
  if (sceSystemServiceGetAppIdOfRunningBigApp() == app)
    logf("lecteur de disques : fermeture par le systeme (%d)", sceSystemServiceKillApp(app, -1, 0, 0));
  else logf("lecteur de disques : ferme");
}

/* Dossier de l'autoloader reellement lu au demarrage, dans l'ordre des autoloaders (Y2JB,
   WebKit, BD-JB) : cle USB d'abord, puis /data ; dans chacun, un dossier propre a une
   application (ps5_autoloader_PPSA01650…) avant ps5_autoloader. Le premier qui contient un
   autoload.txt gagne ; sinon /data/ps5_autoloader. */
static void al_find(const char *root, char *out, size_t n) {
  char bases[9][64];
  int nb = 0;
  for (int u = 0; u < 8; u++) snprintf(bases[nb++], sizeof bases[0], "%s/mnt/usb%d", root, u);
  snprintf(bases[nb++], sizeof bases[0], "%s/data", root);
  for (int b = 0; b < nb; b++) {
    char p[600];
    struct stat st;
    DIR *d = opendir(bases[b]);
    struct dirent *e;
    int found = 0;
    while (d && !found && (e = readdir(d))) {     /* dossier propre a une application */
      if (strncmp(e->d_name, "ps5_autoloader_", 15)) continue;
      snprintf(p, sizeof p, "%s/%s/autoload.txt", bases[b], e->d_name);
      if (!stat(p, &st)) { snprintf(out, n, "%s/%s", bases[b], e->d_name); found = 1; }
    }
    if (d) closedir(d);
    if (found) return;
    snprintf(p, sizeof p, "%s/ps5_autoloader/autoload.txt", bases[b]);
    if (!stat(p, &st)) { snprintf(out, n, "%s/ps5_autoloader", bases[b]); return; }
  }
  snprintf(out, n, "%s/data/ps5_autoloader", root);
}

/* autoload.txt ecrit par une ancienne version de Launcher5 : il empeche Payload Manager de
   demarrer avec la console. Si Payload Manager est installe, on remet l'ancien fichier
   (sauvegarde) ou, s'il ne contient que nos lignes (elfldr, Launcher5), on le retire.
   Seulement dans /data : une cle USB n'est jamais touchee. */
static int al_word(const char *l, const char *w) {
  while (*l == ' ' || *l == '\t') l++;
  size_t n = strlen(w);
  return !strncasecmp(l, w, n) && (l[n] == 0 || l[n] == '\r' || l[n] == '\n' || l[n] == ' ');
}
static void autoload_cleanup(void) {
  struct stat st;
  if (stat("/data/pldmgr", &st)) return;         /* sans Payload Manager : rien a changer */
  char found[512], dirs[2][512];
  al_find("", found, sizeof found);
  snprintf(dirs[0], sizeof dirs[0], "/data/ps5_autoloader");
  snprintf(dirs[1], sizeof dirs[1], "%s", found);
  for (int i = 0; i < 2; i++) {
    if (strncmp(dirs[i], "/data/", 6) || (i && !strcmp(dirs[1], dirs[0]))) continue;
    char al[600], bak[620], p[620], l[512];
    snprintf(al, sizeof al, "%s/autoload.txt", dirs[i]);
    snprintf(bak, sizeof bak, "%s/autoload.txt.l5bak", dirs[i]);
    FILE *f = fopen(al, "r");
    if (!f) continue;
    int ours = 0, other = 0;
    while (fgets(l, sizeof l, f)) {
      const char *t = l;
      while (*t == ' ' || *t == '\t') t++;
      if (!*t || *t == '#' || *t == '!' || *t == '\r' || *t == '\n') continue;
      if (al_word(t, "launcher5.elf")) ours = 1;
      else if (!al_word(t, "elfldr.elf")) other = 1;
    }
    fclose(f);
    if (!ours) continue;
    if (!stat(bak, &st)) { if (!copy_file(bak, al)) remove(bak); }
    else if (!other) { remove(al); snprintf(p, sizeof p, "%s/elfldr.elf", dirs[i]); remove(p); }
    else continue;                               /* fichier de l'utilisateur sans sauvegarde : on n'y touche pas */
    snprintf(p, sizeof p, "%s/launcher5.elf", dirs[i]);
    remove(p);
    logf("autoload : retire de %s, Payload Manager demarrera avec la console", dirs[i]);
    notify("Launcher5 : autoload.txt retiré, Payload Manager démarrera au prochain allumage");
  }
}

static FILE *open_autoload(void) {
  char dir[512], p[600];
  al_find("", dir, sizeof dir);
  snprintf(p, sizeof p, "%s/autoload.txt", dir);
  return fopen(p, "r");
}

static int in_boot_chain(void) {
  struct stat st;
  if (!stat("/data/OnionHEN/plugins/LNCH00005.elf", &st)) return 1;
  FILE *f = open_autoload();
  char l[512];
  int on = 0;
  while (f && fgets(l, sizeof l, f)) {
    char *t = l;
    while (*t == ' ' || *t == '\t') t++;
    if (!strncmp(t, "launcher5.elf", 13) && (t[13] == 0 || t[13] == '\r' || t[13] == '\n' || t[13] == ' ')) on = 1;
  }
  if (f) fclose(f);
  return on;
}

static time_t t_start;                           /* mesure du temps d'ouverture */
static int after_update;                          /* lance par une mise a jour (tuile peut-etre encore ouverte) */

#ifdef L5_HAVE_GPU
static int gpu_pending;                  /* interface GPU lancee : a-t-elle affiche ses images ? */
static time_t gpu_started;               /* heure du lancement de l'interface GPU */
#endif
static pid_t start_ui(void) {
  export_catalog();                      /* a jour a chaque ouverture */
  remove(REQUEST_PATH);
  remove(MARIACHII_DIR "/launch.txt");   /* lancement Switch 2 consomme : evite que Mariachii rouvre le meme jeu */
#ifdef L5_HAVE_GPU
  struct stat gs;
  if (gpu_pending && stat(GPU_OK, &gs)) logf("interface GPU : pas d'image au dernier lancement");
  gpu_pending = 0;
  if (!gpu_wanted()) {
    logf("interface GPU : appli absente");
    notify("Launcher5 : l'affichage n'a pas pu démarrer, renvoie launcher5.elf");
    return -1;
  }
  remove(GPU_OK);                                /* un seul lancement, comme une appli normale */
  gpu_log_from = log_size();
  if (gpu_mountpoint() || gpu_mount()) logf("interface GPU : branchement impossible");
  else if (launch_title(GPU_ID)) logf("interface GPU : lancement refuse");
  else {
    pid_t p = -1;
    for (int i = 0; i < 80 && p <= 0; i++) { usleep(100 * 1000); p = gpu_pid(); }
    if (p > 0) {
      int e = raise_app(p);
      gpu_pending = 1;
      gpu_started = time(NULL);
      logf("interface GPU lancee (pid %d, droits %d, %ld s apres le lancement)", p, e, (long)(time(NULL) - t_start));
      return p;
    }
    logf("interface GPU : pas de processus");
  }
  notify("Launcher5 : l'affichage n'a pas pu démarrer, rouvre la tuile");
  return -1;
#else
  char *argv[] = { (char *)UI_PATH, NULL };
  char *envp[] = { NULL };
  pid_t ui = -1;
  for (int tries = 0; tries < 4; tries++) {
    ui = hbldr_launch(DATA_DIR, UI_PATH, -1, argv, envp);
    if (ui >= 0) break;
    /* echec : souvent la tuile Launcher5 restee ouverte apres un plantage. On ne ferme
       que celle-la (jamais un jeu), puis on reessaie. */
    int app = sceSystemServiceGetAppIdOfRunningBigApp();
    char tid[16] = "";
    if (app > 0 && !sceSystemServiceGetAppTitleId(app, tid) && !strcmp(tid, RELAY_ID)) {
      logf("tuile Launcher5 bloquee : fermeture (%d)", sceSystemServiceKillApp(app, -1, 0, 0));
    } else if (app > 0) {
      logf("interface : une autre application est ouverte (%s), on ne la ferme pas", tid[0] ? tid : "?");
      break;
    }
    sleep(2);
  }
  logf("interface lancee (pid %d, %ld s apres le lancement)", ui, (long)(time(NULL) - t_start));
  return ui;
#endif
}


/* ------------------------------------------------------------------ */
/* Dossiers lus pour l'interface GPU et effacement (desinstallation)   */
/* ------------------------------------------------------------------ */
/* seulement les stockages des jeux, jamais le systeme, jamais « .. » */
static int xp_allowed(const char *p) {
  static const char *const ROOTS[] = { "/data/", "/mnt/usb", "/mnt/ext", "/user/data/" };
  if (!p || p[0] != '/' || strstr(p, "/../") || strstr(p, "/./") || strstr(p, "//")) return 0;
  size_t l = strlen(p);
  if (l >= 3 && !strcmp(p + l - 3, "/..")) return 0;
  for (size_t i = 0; i < sizeof ROOTS / sizeof ROOTS[0]; i++)
    if (!strncmp(p, ROOTS[i], strlen(ROOTS[i]))) return 1;
  return 0;
}


static long long xp_size(const char *p, int *files) {        /* taille totale (dossier : recursif) */
  struct stat st;
  if (lstat(p, &st)) return 0;
  if (!S_ISDIR(st.st_mode)) { (*files)++; return st.st_size; }
  long long t = 0;
  DIR *d = opendir(p);
  struct dirent *e;
  while (d && (e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    char c[1024];
    snprintf(c, sizeof c, "%s/%s", p, e->d_name);
    t += xp_size(c, files);
  }
  if (d) closedir(d);
  return t;
}

static int xp_delete(const char *p) {
  struct stat st;
  if (lstat(p, &st)) return 0;
  if (!S_ISDIR(st.st_mode)) return unlink(p);
  /* dossier aux droits fermes (cree par une appli sans droits complets) : on l'ouvre d'abord,
     sinon son contenu ne peut pas etre efface */
  if ((st.st_mode & 0700) != 0700 || access(p, W_OK | X_OK)) chmod(p, 0777);
  DIR *d = opendir(p);
  struct dirent *e;
  int rc = 0;
  while (d && (e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    char c[1024];
    snprintf(c, sizeof c, "%s/%s", p, e->d_name);
    rc |= xp_delete(c);
  }
  if (d) closedir(d);
  return rmdir(p) | rc;
}





/* arrete l'interface : l'application GPU est fermee par le systeme, l'interface logicielle tuee */
static void stop_ui(pid_t ui) {
#ifdef L5_HAVE_GPU
  int app = sceSystemServiceGetAppIdOfRunningBigApp();
  char tid[32] = { 0 };
  if (app > 0 && !sceSystemServiceGetAppTitleId(app, tid) && !strcmp(tid, GPU_ID) && gpu_pid() == ui) {
    sceSystemServiceKillApp(app, -1, 0, 0);
    for (int i = 0; i < 30 && alive(ui); i++) usleep(100 * 1000);
    if (!alive(ui)) return;
  }
#endif
  kill(ui, SIGKILL);
}

/* Un seul bootstrap a la fois : l'ancien s'arrete si on renvoie le launcher */
static void single_instance(void) {
  FILE *f = fopen(PID_PATH, "r");
  if (f) {
    int old = 0;
    if (fscanf(f, "%d", &old) == 1 && old > 0 && old != getpid()) {
      kill(old, SIGKILL);
      logf("ancien bootstrap arrete (pid %d)", old);
    }
    fclose(f);
  }
  f = fopen(PID_PATH, "w");
  if (f) { fprintf(f, "%d\n", getpid()); fclose(f); }
}

/* Une ancienne copie vient d'etre lancee (Payload Manager, USB, PC) alors qu'une version plus
   recente est deja sur la console : elle prend le relais avant d'afficher quoi que ce soit.
   1 : c'est fait, cette copie s'arrete ; 0 : on continue normalement. */
static int relay_newer(const char *base) {
  static const char NEWER[] = DATA_DIR "/launcher5.elf", FAILED[] = DATA_DIR "/cache/relais_rate";
  char v[24] = "", bad[24] = "", from[96];
  FILE *f = fopen(DATA_DIR "/launcher5.version", "r");
  if (f) { if (!fgets(v, sizeof v, f)) v[0] = 0; fclose(f); v[strcspn(v, "\r\n")] = 0; }
  if (!v[0] || relais_vercmp(v, L5_VERSION) <= 0) return 0;
  f = fopen(FAILED, "r");
  if (f) { if (!fgets(bad, sizeof bad, f)) bad[0] = 0; fclose(f); bad[strcspn(bad, "\r\n")] = 0; }
  if (!strcmp(bad, v)) return 0;                 /* elle n'a pas demarre la derniere fois */
  f = fopen(NEWER, "rb");
  if (!f) return 0;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *buf = n > 0 ? malloc((size_t)n) : NULL;
  size_t got = buf ? fread(buf, 1, (size_t)n, f) : 0;
  fclose(f);
  if (!buf || got != (size_t)n || relais_version(buf, got, v, sizeof v) || relais_vercmp(v, L5_VERSION) <= 0) { free(buf); return 0; }
  snprintf(from, sizeof from, "relais:%s", base);
  char *av[] = { (char *)NEWER, (char *)"--spawned", from, NULL }, *ev[] = { NULL };
  pid_t p = elfldr_spawn(DATA_DIR, -1, buf, av, ev);
  free(buf);
  logf("version %s deja sur la console : elle prend le relais (pid %d)", v, p);
  for (int i = 0; p > 0 && i < 150; i++) {       /* elle ecrit son numero de processus en demarrant */
    int now = 0;
    usleep(100 * 1000);
    if ((f = fopen(PID_PATH, "r"))) { if (fscanf(f, "%d", &now) != 1) now = 0; fclose(f); }
    if (now == p) return 1;
    if (!alive(p)) break;
  }
  if (p > 0 && alive(p)) kill(p, SIGKILL);
  if ((f = fopen(FAILED, "w"))) { fprintf(f, "%s\n", v); fclose(f); }
  logf("relais impossible : on garde la version " L5_VERSION);
  return 0;
}

static int boot_chain;                         /* lance par la chaine de demarrage */

int main(int argc, char **argv) {
  mkdir(DATA_DIR, 0755);
  t_start = time(NULL);
  /* relais.c lit la version dans ce texte : ne pas le changer */
  logf("--- demarrage --- Launcher5 v" L5_VERSION " par " L5_AUTHOR);
  ps2_close_flag(0);                             /* reste d'une partie PS2 interrompue */
  {
    int lang = 1;
    if (sceSystemServiceParamGetInt(1 /* langue */, &lang) < 0) lang = 1;
    i18n_init(lang);
    logf("langue du systeme : %d (%s)", lang, i18n_locale());
  }
  if (sceUserServiceInitialize(0)) { logf("UserService indisponible"); return EXIT_FAILURE; }
  if (elevate_self()) { notify("Launcher5 : droits insuffisants (jailbreak actif ?)"); return EXIT_FAILURE; }
  autoload_cleanup();                            /* avant tout : Payload Manager doit pouvoir demarrer */
  /* Mise a jour lancee par la v2.5.1 / 2.5.2 : elle demarrait dans la tuile (application)
     au lieu d'un payload, et ne pouvait pas ouvrir l'interface. Dans ce cas on s'arrete
     tout de suite : ces versions renvoient alors le fichier au chargeur ELF. */
  {
    int spawned = argc > 1 && argv[1] && !strcmp(argv[1], "--spawned");
    after_update = spawned;
    /* l'ancienne methode passait le chemin du fichier en argument ; le chargeur ELF, non */
    int in_tile = !spawned && argc > 0 && argv[0] && !strcmp(argv[0], DATA_DIR "/launcher5.elf");
    logf("lancement : %d argument(s), %s", argc, argc > 0 && argv[0] ? argv[0] : "-");
    if (in_tile) {                               /* l'ancienne version la relance par le chargeur ELF */
      logf("demarre dans la tuile : on laisse l'ancienne version relancer correctement");
      return EXIT_SUCCESS;
    }
    /* Lance par la chaine de demarrage (Payload Manager, autoloader) ou a la main (envoi au
       chargeur ELF : « payload.elf », mise a jour : --spawned) ? */
    const char *a0 = argc > 0 && argv[0] ? argv[0] : "";
    const char *base = strrchr(a0, '/');
    base = base ? base + 1 : a0;
    if (spawned && argc > 2 && argv[2] && !strncmp(argv[2], "relais:", 7)) {
      spawned = after_update = 0;                /* relais d'une ancienne copie : vrai demarrage, meme origine */
      base = argv[2] + 7;
    } else if (!spawned && relay_newer(base)) return EXIT_SUCCESS;
    int chain = !spawned && *base && strcmp(base, "payload.elf");
    boot_chain = chain;
    mkdir(DATA_DIR "/cache", 0755);
    if (chain) {
      FILE *cf = fopen(DATA_DIR "/cache/boot_chain", "w");
      if (cf) { fprintf(cf, "%s\n", base); fclose(cf); }
    } else remove(DATA_DIR "/cache/boot_chain");
    logf("lance %s", chain ? "par la chaine de demarrage" : "a la main");
  }
  single_instance();
  {                                              /* avant toute ouverture de l'interface */
    int av, ap, r = racine_reserve(&av, &ap);
    logf("compteur de la racine : %d -> %d (%d)", av, ap, r);
  }
  if (tile_removed_by_user(boot_chain)) { finish_removal(); goto fin; }
  logf("ancienne inscription systeme retiree (%d lignes)", forget_shell_copy(RELAY_ID));
  if (install_relay_app()) { notify("Launcher5 : impossible d'installer l'application relais"); return EXIT_FAILURE; }
  install_wallpapers();
  wii_start(DATA_DIR "/cache/wii.txt", logf);     /* jeux Wii : disques WBFS et fichiers */
  wii_unserve();                                 /* reste d'une partie interrompue */
#ifdef L5_HAVE_GPU
  if (after_update) {
    /* juste apres une mise a jour, la tuile de l'ancienne version peut etre encore ouverte : on
       la ferme avant d'installer la nouvelle appli (sinon pas d'interface GPU jusqu'au prochain
       lancement, et la tuile ouverte entre-temps finit en erreur) */
    for (int i = 0; i < 50; i++) {
      int app = sceSystemServiceGetAppIdOfRunningBigApp();
      char tid[32] = { 0 };
      if (app > 0) sceSystemServiceGetAppTitleId(app, tid);
      if (app <= 0 || strcmp(tid, GPU_ID)) break;
      if (i == 0) { logf("mise a jour : ancienne tuile fermee"); sceSystemServiceKillApp(app, -1, 0, 0); }
      usleep(100 * 1000);
    }
  }
  install_gpu_app();
  { pthread_t t; if (!pthread_create(&t, NULL, dir_server, NULL)) pthread_detach(t); }   /* dossiers pour l'interface GPU */
#endif
  if (write_file(UI_PATH, ui_elf, ui_elf_end - ui_elf, 0755)) {
    notify("Launcher5 : impossible d'écrire l'interface dans /data");
    return EXIT_FAILURE;
  }

  close_disc_player();                           /* avant l'interface */
  pid_t ui = start_ui();
  if (ui < 0) { notify("Launcher5 : impossible de lancer l'interface"); return EXIT_FAILURE; }

  char type[1024], value[1024], cwd[1024];
  struct stat st;
  for (;;) {
    /* 1) l'interface est ouverte : on attend une demande */
    int launched = 0, reopen = 0, tick = 0;
    while (ui > 0 && alive(ui)) {
      if (++tick % 30 == 0 && appinfo_sig() != catalog_sig) {   /* toutes les 3 s */
        logf("base des applications modifiee : liste des jeux mise a jour");
        int fs = forget_shell_copy(RELAY_ID);    /* revenue apres une reinstallation : sinon tuile fantome */
        if (fs) logf("ancienne inscription systeme retiree (%d lignes)", fs);
        if (tile_removed_by_user(1)) {           /* Options > Supprimer sur la tuile, comme une appli normale */
          if (alive(ui)) stop_ui(ui);
          finish_removal();
          goto fin;
        }
        tile_mark_sync();
        export_catalog();
      }
      if (!stat(REQUEST_PATH, &st) && !read_request(type, value, cwd, sizeof type)) {
        logf("demande : %s %s", type, value);
        if (!strcmp(type, "close")) {
          /* fermeture propre par le systeme : la PS5 revient a son accueil */
          int app = sceSystemServiceGetAppIdOfRunningBigApp();
          logf("fermeture du launcher par le systeme : %d", app > 0 ? sceSystemServiceKillApp(app, -1, 0, 0) : -1);
          break;
        }
        if (!strcmp(type, "power")) {            /* Systeme > Alimentation, depuis l'interface */
          int r = !strcmp(value, "repos") ? sceSystemStateMgrEnterStandby()
                : !strcmp(value, "redemarrer") ? sceSystemServiceRequestReboot() : sceSystemServiceRequestPowerOff();
          logf("alimentation : %s (%d)", value, r);
        }
        if (!strcmp(type, "uninstall")) {
          /* Parametres › Desinstaller : la tuile est fermee puis desinstallee (une appli de
             /system_ex ne peut pas etre supprimee depuis l'accueil de la PS5) */
          int app = sceSystemServiceGetAppIdOfRunningBigApp();
          char tid[32] = { 0 };
          if (app > 0) sceSystemServiceGetAppTitleId(app, tid);
          if (app > 0 && !strcmp(tid, RELAY_ID)) sceSystemServiceKillApp(app, -1, 0, 0);
          for (int i = 0; i < 30 && alive(ui); i++) usleep(100 * 1000);
          if (alive(ui)) stop_ui(ui);
          /* la tuile doit etre completement fermee : sinon le systeme refuse (0x80f50005) */
          for (int i = 0; i < 50; i++) {
            int a2 = sceSystemServiceGetAppIdOfRunningBigApp();
            char t2[32] = { 0 };
            if (a2 > 0) sceSystemServiceGetAppTitleId(a2, t2);
            if (a2 <= 0 || strcmp(t2, RELAY_ID)) break;
            usleep(100 * 1000);
          }
          usleep(1500 * 1000);
#ifdef L5_HAVE_GPU
          /* comme Options › Supprimer : d'abord plus de branchement ni d'inscription « shellapp »
             (celle que l'accueil ne sait pas retirer), puis le systeme retire la vraie */
          if (gpu_mounted()) logf("desinstallation : demontage (%d)", unmount(GPU_MNT, MNT_FORCE) ? errno : 0);
#endif
          logf("desinstallation : ancienne inscription systeme retiree (%d lignes)", forget_shell_copy(RELAY_ID));
          sceAppInstUtilInitialize();
          logf("desinstallation : demande au systeme (%d)", sceAppInstUtilAppUnInstall(RELAY_ID));
          int gone = 0;                          /* tuile retiree par le systeme, comme une appli normale */
          for (int i = 0; i < 20 && !gone; i++) { sleep(1); gone = relay_installed() == 0; }
          logf("desinstallation : tuile retiree par le systeme : %s", gone ? "oui" : "non");
          int pm = pm_unlink();                  /* ses copies, leur ligne de demarrage et sa source */
          logf("desinstallation : Payload Manager, %d element(s) retire(s)", pm);
          remove(PM_MARK);
          remove(AL_MARK);
          xp_delete("/user/app/" RELAY_ID);
          xp_delete("/user/appmeta/" RELAY_ID);
#ifdef L5_HAVE_GPU
          if (gpu_mounted()) logf("desinstallation : demontage (%d)", unmount(GPU_MNT, MNT_FORCE) ? errno : 0);
          if (!gpu_mounted()) {
            remount_system_ex_rw();
            xp_delete(GPU_MNT);
            xp_delete(GPU_DIR);
          }
#endif
          /* le systeme repond OK sans retirer une appli installee par dossier : on efface
             nous-memes son inscription, la tuile disparait au prochain redemarrage */
          logf("desinstallation : inscription retiree des bases (%d lignes)", forget_app(RELAY_ID));
          remove(TILE_MARK);                     /* desinstallation voulue : rien a terminer plus tard */
          if (!strcmp(value, "tout")) {
            /* tout ce qui vient du launcher, mais jamais les fichiers de l'utilisateur
               rangés à part (sauvegardes, captures) */
            DIR *dd = opendir(DATA_DIR);
            struct dirent *de;
            while (dd && (de = readdir(dd))) {
              if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..") ||
                  !strcmp(de->d_name, "sauvegardes") || !strcmp(de->d_name, "captures")) continue;
              char c[512];
              snprintf(c, sizeof c, DATA_DIR "/%s", de->d_name);
              xp_delete(c);
            }
            if (dd) closedir(dd);
            rmdir(DATA_DIR);                     /* seulement s'il ne reste rien */
            logf("desinstallation : dossier " DATA_DIR " vide (sauvegardes et captures gardees)");
          }
          if (gone) notify(pm > 0 ? "Launcher5 désinstallé, et retiré de Payload Manager" : "Launcher5 désinstallé");
          else notify(pm > 0 ? "Launcher5 désinstallé, et retiré de Payload Manager : redémarre la console pour retirer la tuile"
                             : "Launcher5 désinstallé : redémarre la console pour retirer la tuile");
          goto fin;
        }
        if (!strcmp(type, "stop")) {
          /* menu rapide « Fermer le launcher » : l'interface et ce bootstrap s'arretent ; la
             tuile rouvre plus rien tant que launcher5.elf n'est pas renvoye (ou l'allumage) */
          int app = sceSystemServiceGetAppIdOfRunningBigApp();
          char tid[32] = { 0 };
          if (app > 0) sceSystemServiceGetAppTitleId(app, tid);
          if (app > 0 && !strcmp(tid, RELAY_ID)) sceSystemServiceKillApp(app, -1, 0, 0);
          for (int i = 0; i < 30 && alive(ui); i++) usleep(100 * 1000);
          if (alive(ui)) stop_ui(ui);
          logf("launcher ferme depuis le menu rapide");
          goto fin;
        }
        if (!strcmp(type, "restart")) {
          /* menu rapide : l'interface se ferme, on la relance aussitot */
          for (int i = 0; i < 30 && alive(ui); i++) usleep(100 * 1000);
          if (alive(ui)) stop_ui(ui);
          logf("interface relancee");
          ui = start_ui();
          continue;
        }
        if (!strcmp(type, "title")) {
          int r = launch_title(value);
          if (r < 0) {                           /* on ne reste pas dehors : le launcher se rouvre */
            notify("Launcher5 : le lancement a échoué");
            reopen = 1;
          } else launched = !r;                  /* page web : pas de partie a attendre */
        } else if (!strcmp(type, "switch") || !strcmp(type, "mariachii") || !strcmp(type, "ps2") || !strcmp(type, "wii") || !strcmp(type, "x360") || !strcmp(type, "ecam")) {
          /* cwd : « <emulateur> <jeu> » ; le temps de jeu est compte pour le jeu */
          char *sp = strchr(cwd, ' ');
          int r = -1;
          if (sp) { *sp = 0; r = type[0] == 'e' ? launch_ecam(cwd, value) : type[0] == 'w' ? launch_wii(cwd, value) : type[0] == 'x' ? launch_x360(cwd, value, stat(NO_RETURN, &st) != 0) : type[0] == 'm' ? launch_mariachii(cwd, value) : type[0] == 's' ? launch_switch(cwd, value) : launch_ps2(cwd, value, stat(NO_RETURN, &st) != 0); }
          if (r < 0) {
            notify(type[0] == 'w' ? "Launcher5 : jeu Wii introuvable, vérifie le disque dur" : "Launcher5 : le lancement a échoué");
            reopen = 1;
          } else {
            launched = 1;
            snprintf(type, sizeof type, "title");
            snprintf(value, sizeof value, "%s", sp + 1);
          }
        } else if (!strcmp(type, "hb")) {
          char *hb_argv[] = { value, NULL };
          char *envp[] = { NULL };
          if (hbldr_launch(cwd, value, -1, hb_argv, envp) < 0) notify("Launcher5 : le homebrew n'a pas pu démarrer");
          else launched = 1;
        }
        break;
      }
      usleep(100 * 1000);
    }
#ifdef L5_HAVE_GPU
    {
      struct stat gk;
      if (gpu_pending && !launched && stat(GPU_OK, &gk) && time(NULL) - gpu_started < 60) {
        gpu_pending = 0;                         /* note pour comprendre, sans relance ni secours */
        logf("interface GPU arretee avant sa premiere image");
      }
    }
#endif
    ui = -1;

    if (reopen) { ui = start_ui(); continue; }

    /* 2) un jeu a ete lance : retour automatique quand il est ferme */
    if (launched) {
      time_t t0 = time(NULL);
      while (sceSystemServiceGetAppIdOfRunningBigApp() <= 0 && time(NULL) - t0 < 60) usleep(250 * 1000);
      time_t started = time(NULL), ended = 0;
      int idle = 0;
      for (int k = 0; idle < 12; k++) {         /* 3 s sans application ouverte */
        int app = sceSystemServiceGetAppIdOfRunningBigApp(), open = app > 0;
        if (open && k % 4 == 3 && x360_back()) {
          logf("jeu Xbox 360 quitte : fermeture de PS5X360");
          x360.ours = 0;
          sceSystemServiceKillApp(app, -1, 0, 0);
        }
        if (!open && !idle) ended = time(NULL);
        idle = open ? 0 : idle + 1;
        usleep(250 * 1000);
      }
      ps2_close_flag(0);
      wii_unserve();
      x360.ours = 0;
      /* temps de jeu : note pour l'interface (jeux et applications lances par leur identifiant) */
      if (!strcmp(type, "title") && ended > started) {
        FILE *f = fopen(SESSIONS_PATH, "a");
        if (f) { fprintf(f, "%s %ld\n", value, (long)(ended - started)); fclose(f); }
        logf("partie terminee : %s, %ld s", value, (long)(ended - started));
      }
      if (stat(NO_RETURN, &st)) {
        logf("jeu ferme : retour au launcher");
        ui = start_ui();
        continue;
      }
    }

    /* 3) en attente : la tuile « Launcher5 » de l'accueil rouvre le launcher */
    logf("en attente de la tuile Launcher5");
    for (int wt = 0; ui <= 0; wt++) {
      if (wt % 10 == 9 && appinfo_sig() != catalog_sig) {   /* toutes les 3 s : tuile supprimee ? */
        forget_shell_copy(RELAY_ID);
        if (tile_removed_by_user(1)) { finish_removal(); goto fin; }
        tile_mark_sync();
        export_catalog();
      }
      int app = sceSystemServiceGetAppIdOfRunningBigApp();
      if (app > 0) {
        char tid[32] = { 0 };
        sceSystemServiceGetAppTitleId(app, tid);
        if (!strcmp(tid, RELAY_ID)) {
#ifdef L5_HAVE_GPU
          pid_t p = gpu_wanted() ? gpu_pid() : -1;
          if (p > 0) {                           /* la tuile ouvre l'interface GPU elle-meme */
            gpu_log_from = log_size() > 65536 ? log_size() - 65536 : 0;   /* la fin du journal suffit */
            logf("tuile Launcher5 ouverte : interface GPU (pid %d, droits %d)", p, raise_app(p));
            gpu_pending = 1;
            gpu_started = time(NULL);
            ui = p;
          } else
#endif
          {
            logf("tuile Launcher5 ouverte : affichage du launcher");
            sceSystemServiceKillApp(app, -1, 0, 0);
            usleep(400 * 1000);
            ui = start_ui();
          }
        }
      }
      usleep(300 * 1000);
    }
  }
fin:
  logf("fin du bootstrap");
  remove(PID_PATH);
  sceUserServiceTerminate();
  return EXIT_SUCCESS;
}
