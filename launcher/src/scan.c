/*
 * Launcher5 - recherche du contenu installe sur la console.
 *
 *   /user/app/<ID>/sce_sys/param.json   jeux et applications PS5
 *   /user/app/<ID>/sce_sys/param.sfo    jeux PS4
 *   /user/appmeta/<ID>/icon0.png        jaquettes
 *   /data/homebrew/<nom>/               homebrews
 *   /data/prosperoeden/roms/             jeux Switch (ouverts par ProsperoEden)
 *   /data/PCSX2/games/, disques USB      jeux PS2 (ouverts par PS5SX2)
 *   disque dur WBFS, fichiers .wbfs      jeux Wii (liste faite par wii.c, ouverts par Porpoise)
 *   (PS5X360)/assets/roms, xbox360        jeux Xbox 360 (ouverts par PS5X360)
 *   /data/cemu, azahar, melonds/games     jeux Wii U, 3DS, DS (ouverts par PS5-ECAM)
 *   /data/payloads/(nom).elf            payloads (et dossiers de Payload Manager, etaHEN)
 *
 * Launcher5 (c) 2026 cedsaill
 */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <strings.h>
#include <sys/stat.h>
#include <jansson.h>

#include "platform.h"
#include "i18n.h"

/* Applications systeme a ne pas montrer */
static const char *IGNORED[] = { "FAKE00000", "NPXS", NULL };

static void P(char *out, size_t n, const char *fmt, const char *a, const char *b) {
  char tmp[PATH_LEN];
  snprintf(tmp, sizeof tmp, fmt, a ? a : "", b ? b : "");
  snprintf(out, n, "%s%s", plat_root(), tmp);
}

static int exists(const char *p) {
  struct stat st;
  return stat(p, &st) == 0;
}

static int ignored(const char *id) {
  for (int i = 0; IGNORED[i]; i++)
    if (!strncmp(id, IGNORED[i], strlen(IGNORED[i]))) return 1;
  return 0;
}

/* Nom du jeu dans param.json (PS5) : langue de la console, sinon celle du jeu, sinon anglais */
static int read_param_json(const char *path, char *title, size_t n, int *media) {
  json_t *j = json_load_file(path, 0, NULL);
  if (!j) return -1;
  /* applicationCategoryType : 0 pour un jeu, autre valeur pour une appli (video, musique…) */
  if (media) *media = json_integer_value(json_object_get(j, "applicationCategoryType")) != 0;
  json_t *loc = json_object_get(j, "localizedParameters");
  const char *lang = json_string_value(json_object_get(loc, "defaultLanguage"));
  const char *langs[] = { i18n_locale(), lang, "en-US", "en-GB" };
  const char *name = NULL;
  for (int i = 0; i < 4; i++) {
    if (!langs[i]) continue;
    name = json_string_value(json_object_get(json_object_get(loc, langs[i]), "titleName"));
    if (name) break;
  }
  if (!name) name = json_string_value(json_object_get(j, "titleName"));
  if (name) snprintf(title, n, "%s", name);
  json_decref(j);
  return name ? 0 : -1;
}

/* Nom du jeu dans param.sfo (PS4) : format binaire « PSF » */
static int read_param_sfo(const char *path, char *title, size_t n);
/* nom du jeu contenu dans un dossier (PS5 : param.json, PS4 : param.sfo) */
int scan_folder_title(const char *dir, char *title, size_t n) {
  char p[1200];
  snprintf(p, sizeof p, "%s/sce_sys/param.json", dir);
  if (!access(p, F_OK)) return read_param_json(p, title, n, NULL);
  snprintf(p, sizeof p, "%s/sce_sys/param.sfo", dir);
  if (!access(p, F_OK)) return read_param_sfo(p, title, n);
  return -1;
}
static int read_param_sfo(const char *path, char *title, size_t n) {
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  unsigned char buf[65536];
  size_t len = fread(buf, 1, sizeof buf, f);
  fclose(f);
  if (len < 20 || memcmp(buf, "\0PSF", 4)) return -1;
  uint32_t keys = buf[8] | buf[9] << 8 | buf[10] << 16 | (uint32_t)buf[11] << 24;
  uint32_t data = buf[12] | buf[13] << 8 | buf[14] << 16 | (uint32_t)buf[15] << 24;
  uint32_t count = buf[16] | buf[17] << 8 | buf[18] << 16 | (uint32_t)buf[19] << 24;
  for (uint32_t i = 0; i < count && 20 + i * 16 + 16 <= len; i++) {
    unsigned char *e = buf + 20 + i * 16;
    uint16_t koff = e[0] | e[1] << 8;
    uint32_t dlen = e[4] | e[5] << 8 | e[6] << 16 | (uint32_t)e[7] << 24;
    uint32_t doff = e[12] | e[13] << 8 | e[14] << 16 | (uint32_t)e[15] << 24;
    if (keys + koff >= len || data + doff + dlen > len) continue;
    if (!strcmp((char *)buf + keys + koff, "TITLE")) {
      snprintf(title, n, "%.*s", (int)dlen, (char *)buf + data + doff);
      return 0;
    }
  }
  return -1;
}

/* Jaquette et illustration de fond d'une application installee */
static void set_images(App *a, const char *id) {
  P(a->icon, sizeof a->icon, "/user/appmeta/%s/icon0.png", id, NULL);
  if (!exists(a->icon)) P(a->icon, sizeof a->icon, "/user/app/%s/sce_sys/icon0.png", id, NULL);
  const char *pics[] = { "/user/appmeta/%s/pic1.png", "/user/appmeta/%s/pic0.png",
                         "/user/app/%s/sce_sys/pic1.png", "/user/app/%s/sce_sys/pic0.png" };
  for (int i = 0; i < 4 && !a->bg[0]; i++) {
    P(a->bg, sizeof a->bg, pics[i], id, NULL);
    if (!exists(a->bg)) a->bg[0] = 0;
  }
}

/* Catalogue ecrit par le bootstrap a partir de la base de la console :
   classement fiable (jeux PS5, PS4, medias, homebrews, emulateurs). */
static int scan_catalog(Menu *m) {
  char path[PATH_LEN];
  snprintf(path, sizeof path, "%s/apps.json", plat_data_dir());
  json_t *j = json_load_file(path, 0, NULL);
  if (!json_is_array(j)) { json_decref(j); return -1; }
  size_t i; json_t *v;
  json_array_foreach(j, i, v) {
    const char *id = json_string_value(json_object_get(v, "id"));
    const char *title = json_string_value(json_object_get(v, "title"));
    const char *kind = json_string_value(json_object_get(v, "kind"));
    if (!id || !title || !kind) continue;
    App a = {0};
    snprintf(a.id, sizeof a.id, "%s", id);
    snprintf(a.title, sizeof a.title, "%s", title);
    a.kind = !strcmp(kind, "ps4") ? KIND_PS4 : !strcmp(kind, "media") ? KIND_MEDIA
           : !strcmp(kind, "homebrew") ? KIND_HOMEBREW : KIND_PS5;
    a.flags = APPF_INSTALLED;
    if (json_is_true(json_object_get(v, "media"))) a.flags |= APPF_MEDIA;
    if (json_is_true(json_object_get(v, "emu"))) a.flags |= APPF_EMU;
    if (a.kind == KIND_MEDIA) a.flags |= APPF_MEDIA;
    set_images(&a, id);
    menu_add_app(m, &a);
  }
  json_decref(j);
  return 0;
}

static void scan_installed(Menu *m) {
  if (!scan_catalog(m)) return;
  char dir[PATH_LEN];
  P(dir, sizeof dir, "/user/app", NULL, NULL);
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (e->d_name[0] == '.' || ignored(e->d_name)) continue;
    App a = {0};
    char p[PATH_LEN];
    snprintf(a.id, sizeof a.id, "%s", e->d_name);
    P(p, sizeof p, "/user/app/%s/sce_sys/param.json", e->d_name, NULL);
    int media = 0;
    if (!read_param_json(p, a.title, sizeof a.title, &media)) {
      a.kind = media ? KIND_MEDIA : KIND_PS5;
    } else {
      P(p, sizeof p, "/user/app/%s/sce_sys/param.sfo", e->d_name, NULL);
      if (read_param_sfo(p, a.title, sizeof a.title)) continue;
      a.kind = KIND_PS4;
    }
    a.flags = APPF_INSTALLED | (a.kind == KIND_MEDIA ? APPF_MEDIA : 0);
    set_images(&a, e->d_name);
    menu_add_app(m, &a);
  }
  closedir(d);
}

static int param_string(const char *path, const char *key, char *out, size_t n) {
  json_t *j = json_load_file(path, 0, NULL);
  const char *s = json_string_value(json_object_get(j, key));
  snprintf(out, n, "%s", s ? s : "");
  json_decref(j);
  return out[0] != 0;
}

static int web_shortcut(const App *a) {          /* tuile sans programme : une adresse ouverte dans le navigateur */
  char p[PATH_LEN], uri[256];
  P(p, sizeof p, "/user/app/%s/sce_sys/param.json", a->id, NULL);
  if (!param_string(p, "deeplinkUri", uri, sizeof uri) || strncmp(uri, "http", 4)) return 0;
  P(p, sizeof p, "/user/app/%s/eboot.bin", a->id, NULL);
  return !exists(p);
}

/* Homebrews presents deux fois : une seule tuile est montree.
   - raccourci web du meme nom qu'une application installee (ex. PS5 Browser) : l'application reste ;
   - dossier de /data/homebrew vu avant que son application soit installee : l'application reste. */
static void mark_doubles(Menu *m) {
  for (int i = 0; i < m->napps; i++) {
    App *a = &m->apps[i];
    a->dup = 0;
    if (a->kind0 != KIND_HOMEBREW) continue;
    if (!(a->flags & APPF_INSTALLED)) {
      App *o = !strncmp(a->id, "hb:", 3) ? menu_find_app(m, a->id + 3) : NULL;
      if (!o && a->cat[0]) o = menu_find_app(m, a->cat);
      if (o) a->dup = (int)(o - m->apps) + 1;
      continue;
    }
    for (int k = 0; k < m->napps && !a->dup; k++) {
      App *o = &m->apps[k];
      if (k != i && o->kind0 == KIND_HOMEBREW && (o->flags & APPF_INSTALLED) && !strcasecmp(o->title, a->title))
        a->dup = web_shortcut(a) && !web_shortcut(o) ? k + 1 : 0;
    }
  }
}

static void scan_homebrew(Menu *m) {
  char dir[PATH_LEN];
  P(dir, sizeof dir, "/data/homebrew", NULL, NULL);
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (e->d_name[0] == '.') continue;
    /* deja present comme application installee (meme identifiant) : pas de doublon */
    if (menu_find_app(m, e->d_name)) continue;
    App a = {0};
    char p[PATH_LEN];
    snprintf(a.id, sizeof a.id, "hb:%.36s", e->d_name);
    P(a.path, sizeof a.path, "/data/homebrew/%s", e->d_name, NULL);
    struct stat st;
    if (stat(a.path, &st) || !S_ISDIR(st.st_mode)) continue;
    /* seuls les dossiers qui contiennent un programme (.elf) sont lancables */
    DIR *hd = opendir(a.path);
    int has_elf = 0;
    struct dirent *he;
    while (hd && (he = readdir(hd))) {
      size_t l = strlen(he->d_name);
      if (l > 4 && !strcasecmp(he->d_name + l - 4, ".elf")) has_elf = 1;
    }
    if (hd) closedir(hd);
    if (!has_elf) continue;
    P(p, sizeof p, "/data/homebrew/%s/sce_sys/param.json", e->d_name, NULL);
    if (read_param_json(p, a.title, sizeof a.title, NULL)) snprintf(a.title, sizeof a.title, "%s", e->d_name);
    param_string(p, "titleId", a.cat, sizeof a.cat);
    if (a.cat[0] && menu_find_app(m, a.cat)) continue;   /* installe sous son identifiant, dossier nomme autrement */
    P(a.icon, sizeof a.icon, "/data/homebrew/%s/sce_sys/icon0.png", e->d_name, NULL);
    a.kind = KIND_HOMEBREW;
    menu_add_app(m, &a);
  }
  closedir(d);
}

/* Icones des payloads : Payload Manager garde la liste de son depot (repo_cache_*.json :
   fichier, nom, icon_key) et les icones (repo_icons_*.json : icon_key -> PNG en base64).
   L'icone est extraite une fois dans cache/ et sert de jaquette. */
typedef struct { char file[96], name[64], key[72]; } RepoIcon;
static RepoIcon *RI;
static int nRI, ri_loaded;
static json_t *ICONS, *ICONS2;                   /* objets icon_key -> « data:image/png;base64,… » */

static int has_affix(const char *s, const char *pre, const char *suf) {
  size_t l = strlen(s), lp = strlen(pre), ls = strlen(suf);
  return l > lp + ls && !strncmp(s, pre, lp) && !strcmp(s + l - ls, suf);
}

static void repo_list_add(const char *path) {     /* liste au format du depot : payloads[] */
  json_t *j = json_load_file(path, 0, NULL);
  size_t i; json_t *v;
  json_array_foreach(json_object_get(j, "payloads"), i, v) {
    const char *f = json_string_value(json_object_get(v, "filename"));
    const char *n = json_string_value(json_object_get(v, "name"));
    const char *k = json_string_value(json_object_get(v, "icon_key"));
    if (!k || (!f && !n)) continue;
    RepoIcon *r = realloc(RI, sizeof *RI * (nRI + 1));
    if (!r) break;
    RI = r;
    snprintf(RI[nRI].file, sizeof RI[nRI].file, "%s", f ? f : "");
    snprintf(RI[nRI].name, sizeof RI[nRI].name, "%s", n ? n : "");
    snprintf(RI[nRI].key, sizeof RI[nRI].key, "%s", k);
    nRI++;
  }
  json_decref(j);
}

/* listes et icones a relire (apres une mise a jour du catalogue) */
void payload_icons_reset(void) {
  free(RI); RI = NULL; nRI = 0; ri_loaded = 0;
  if (ICONS) json_decref(ICONS);
  if (ICONS2) json_decref(ICONS2);
  ICONS = ICONS2 = NULL;
}

static void repo_icons_load(void) {
  ri_loaded = 1;
  char dir[PATH_LEN], p[PATH_LEN + 300];
  /* catalogue de Launcher5 (meme format que le depot de Payload Manager) */
  snprintf(p, sizeof p, "%s/cache/payloads_index.json", plat_data_dir());
  repo_list_add(p);
  snprintf(p, sizeof p, "%s/cache/payloads_icons.json", plat_data_dir());
  json_t *mine = json_load_file(p, 0, NULL);
  json_t *mic = json_object_get(mine, "icons");
  if (json_is_object(mic)) { ICONS2 = mic; json_incref(mic); }
  json_decref(mine);
  P(dir, sizeof dir, "/data/pldmgr", NULL, NULL);
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d))) {
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    if (has_affix(e->d_name, "repo_cache_", ".json")) repo_list_add(p);
    else if (has_affix(e->d_name, "repo_icons_", ".json") && !ICONS) {
      json_t *j = json_load_file(p, 0, NULL);
      json_t *ic = json_object_get(j, "icons");
      if (json_is_object(ic)) { ICONS = ic; json_incref(ic); }
      json_decref(j);
    }
  }
  closedir(d);
}

static int b64v(int c) {
  return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
       : c == '+' ? 62 : c == '/' ? 63 : -1;
}

/* icone d'un payload (meme fichier, sinon meme nom dans une liste) ; 0 si trouvee */
int payload_icon_path(const char *file, const char *id, char *res, size_t rn) {
  if (!ri_loaded) repo_icons_load();
  if ((!ICONS && !ICONS2) || !nRI) return -1;
  const char *key = NULL;
  for (int i = 0; i < nRI && !key; i++) if (RI[i].file[0] && !strcasecmp(RI[i].file, file)) key = RI[i].key;
  for (int i = 0; i < nRI && !key; i++) if (RI[i].name[0] && id && !strcasecmp(RI[i].name, id)) key = RI[i].key;
  if (!key) return -1;
  char out[PATH_LEN];
  snprintf(out, sizeof out, "%s/cache/pl_%.24s.png", plat_data_dir(), key);   /* PNG ou JPEG selon l'icone */
  if (!exists(out)) snprintf(out, sizeof out, "%s/cache/pl_%.24s.jpg", plat_data_dir(), key);
  if (!exists(out)) {
    const char *uri = json_string_value(json_object_get(ICONS, key));
    if (!uri) uri = json_string_value(json_object_get(ICONS2, key));
    const char *b = uri ? strstr(uri, "base64,") : NULL;
    if (!b) return -1;
    b += 7;
    size_t n = strlen(b);
    unsigned char *buf = malloc(n / 4 * 3 + 3);
    if (!buf) return -1;
    size_t k = 0;
    unsigned acc = 0;
    int bits = 0;
    for (size_t i = 0; i < n; i++) {
      int v = b64v((unsigned char)b[i]);
      if (v < 0) continue;
      acc = ((acc << 6) | (unsigned)v) & 0xffffffu;
      bits += 6;
      if (bits >= 8) { bits -= 8; buf[k++] = (unsigned char)((acc >> bits) & 0xff); }
    }
    int png = k > 8 && !memcmp(buf, "\x89PNG", 4), jpg = k > 8 && buf[0] == 0xff && buf[1] == 0xd8;
    int ok = png || jpg;
    snprintf(out, sizeof out, "%s/cache/pl_%.24s.%s", plat_data_dir(), key, png ? "png" : "jpg");
    if (ok) {
      char tmp[PATH_LEN + 8];
      snprintf(tmp, sizeof tmp, "%s.tmp", out);
      FILE *f = fopen(tmp, "wb");
      ok = f && fwrite(buf, 1, k, f) == k;
      if (f) fclose(f);
      ok = ok && !rename(tmp, out);
      if (!ok) remove(tmp);
    }
    free(buf);
    if (!ok) return -1;
  }
  snprintf(res, rn, "%s", out);
  return 0;
}

static int payload_icon(App *a, const char *file, const char *id) {
  return payload_icon_path(file, id, a->icon, sizeof a->icon);
}

/* Fiche d'un payload laissee par Payload Manager : meta.json dans son dossier
   (si elle parle bien de ce fichier) ou <fichier>.json a cote. */
static void payload_meta(App *a, const char *dir, const char *file) {
  char p[PATH_LEN];
  json_t *j = NULL;
  snprintf(p, sizeof p, "%s/meta.json", dir);
  json_t *m = json_load_file(p, 0, NULL);
  const char *fn = json_string_value(json_object_get(m, "filename"));
  if (m && fn && !strcmp(fn, file)) j = m; else json_decref(m);
  if (!j) { snprintf(p, sizeof p, "%s/%s.json", dir, file); j = json_load_file(p, 0, NULL); }
  if (!json_is_object(j)) { json_decref(j); payload_icon(a, file, NULL); return; }
  const char *name = json_string_value(json_object_get(j, "name"));
  const char *desc = json_string_value(json_object_get(j, "description"));
  const char *cat = json_string_value(json_object_get(j, "category"));
  const char *ver = json_string_value(json_object_get(j, "version"));
  const char *pid = json_string_value(json_object_get(j, "id"));
  payload_icon(a, file, pid ? pid : name);
  if (name && *name) snprintf(a->title, sizeof a->title, "%s", name);
  if (desc) snprintf(a->desc, sizeof a->desc, "%s", desc);
  if (cat) snprintf(a->cat, sizeof a->cat, "%s", cat);
  if (ver) snprintf(a->ver, sizeof a->ver, "%s", ver);
  json_decref(j);
}

/* Payloads : /data/payloads, puis les dossiers des gestionnaires courants (Payload
   Manager, etaHEN, autoloader), en lecture seule. Seuls les .elf sont gardes (le
   chargeur du port 9021 n'accepte que ce format) ; Launcher5 lui-meme est ignore. */
static int seen_payload(Menu *m, const char *file) {
  for (int i = 0; i < m->napps; i++) {
    const App *x = &m->apps[i];
    if (x->kind != KIND_PAYLOAD) continue;
    const char *b = strrchr(x->path, '/');
    if (b && !strcasecmp(b + 1, file)) return 1;
  }
  return 0;
}

static void scan_payload_dir(Menu *m, const char *dir, int depth) {
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (e->d_name[0] == '.') continue;
    char p[PATH_LEN];
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    struct stat st;
    if (stat(p, &st)) continue;
    if (S_ISDIR(st.st_mode)) { if (depth > 0) scan_payload_dir(m, p, depth - 1); continue; }
    size_t l = strlen(e->d_name);
    if (l < 5 || strcasecmp(e->d_name + l - 4, ".elf")) continue;
    char low[256];
    size_t k = 0;
    for (; e->d_name[k] && k + 1 < sizeof low; k++) low[k] = (char)tolower((unsigned char)e->d_name[k]);
    low[k] = 0;
    if (strstr(low, "launcher5")) continue;   /* Launcher5 lui-meme : pas dans la liste */
    if (seen_payload(m, e->d_name)) continue;    /* meme fichier deja trouve ailleurs */
    App a = {0};
    snprintf(a.id, sizeof a.id, "elf:%.35s", e->d_name);
    snprintf(a.title, sizeof a.title, "%.*s", (int)(l - 4), e->d_name);
    snprintf(a.path, sizeof a.path, "%s", p);
    a.kind = KIND_PAYLOAD;
    payload_meta(&a, dir, e->d_name);
    if (payload_hidden(e->d_name) || payload_hidden(a.title)) continue;   /* inutile dans un launcher */
    {                                            /* icone perso : image du meme nom a cote du payload */
      static const char *const EXT[] = { "png", "jpg", "jpeg", "webp" };
      char img[PATH_LEN];
      for (size_t x = 0; x < sizeof EXT / sizeof EXT[0]; x++) {
        snprintf(img, sizeof img, "%.*s.%s", (int)(strlen(p) - 4), p, EXT[x]);
        if (exists(img)) { snprintf(a.icon, sizeof a.icon, "%s", img); break; }
      }
    }
    /* meme nom deja trouve : ignore, sauf la copie de Launcher5 (/data/payloads), qui l'emporte */
    char mine[PATH_LEN];
    P(mine, sizeof mine, "/data/payloads/", NULL, NULL);
    int dup = 0;
    if (strncmp(p, mine, strlen(mine)))
      for (int i = 0; i < m->napps && !dup; i++)
        dup = m->apps[i].kind == KIND_PAYLOAD && !strcasecmp(m->apps[i].title, a.title);
    if (dup) continue;
    menu_add_app(m, &a);
  }
  closedir(d);
}

/* Payloads exclus : exploits de l'hyperviseur qui demandent le mode repos (byepervisor,
   HyperHEN, chargeur Linux). Ils n'ont rien a faire dans un launcher, ni au demarrage. */
int payload_excluded(const char *name) {
  static const char *const K[] = { "byepervisor", "hyperhen", "linuxloader", "ps5linux" };
  char n[256];
  size_t k = 0;
  for (const char *p = name ? name : ""; *p && k + 1 < sizeof n; p++)
    if (isalnum((unsigned char)*p)) n[k++] = (char)tolower((unsigned char)*p);
  n[k] = 0;
  for (size_t i = 0; i < sizeof K / sizeof K[0]; i++) if (strstr(n, K[i])) return 1;
  return 0;
}

/* Payloads sans interet pour un launcher (outils de developpement, debogage, statistiques,
   habillage de l'accueil, autre gestionnaire de payloads) : ni dans la section, ni dans le
   catalogue. Restent : jailbreak, monteurs de jeux, FTP et envoi de jeux, fichiers,
   sauvegardes, triche, correctifs, heure, DNS. */
int payload_hidden(const char *name) {
  static const char *const K[] = { "klogsrv", "gdbsrv", "shsrv", "ps5debug", "ps5exporter",
                                   "liveshell", "welcomehub", "pldmgr" };
  char n[256];
  size_t k = 0;
  for (const char *p = name ? name : ""; *p && k + 1 < sizeof n; p++)
    if (isalnum((unsigned char)*p)) n[k++] = (char)tolower((unsigned char)*p);
  n[k] = 0;
  for (size_t i = 0; i < sizeof K / sizeof K[0]; i++) if (strstr(n, K[i])) return 1;
  return 0;
}

static void scan_payloads(Menu *m) {
  static const struct { const char *dir; int depth; } DIRS[] = {
    { "/data/payloads", 1 }, { "/data/pldmgr/payloads", 3 }, { "/data/etaHEN/payloads", 1 }, { "/data/ps5_autoloader", 0 },
  };
  for (size_t i = 0; i < sizeof DIRS / sizeof DIRS[0]; i++) {
    char dir[PATH_LEN];
    P(dir, sizeof dir, DIRS[i].dir, NULL, NULL);
    scan_payload_dir(m, dir, DIRS[i].depth);
  }
}

static void add_system(Menu *m, const char *id, const char *title) {
  App a = {0};
  snprintf(a.id, sizeof a.id, "%s", id);
  snprintf(a.title, sizeof a.title, "%s", title);
  a.kind = KIND_SYSTEM;
  menu_add_app(m, &a);
}

/* ------------------------------------------------------------------ */
/* Jeux Switch : dossier « roms » de ProsperoEden                       */
/* ------------------------------------------------------------------ */
#define EDEN_DIR "/data/prosperoeden"
#define ROMS_MAX 512
typedef struct { char rel[300]; uint64_t tid; long ver; } Rom;   /* tid : identifiant entre crochets (0 : absent) */

static void scan_rom_dir(const char *root, const char *sub, int depth, Rom *r, int *n) {
  char dir[PATH_LEN];
  snprintf(dir, sizeof dir, "%s%s%s", root, sub[0] ? "/" : "", sub);
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && *n < ROMS_MAX) {
    if (e->d_name[0] == '.') continue;
    char p[PATH_LEN + 260], rel[600];
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    snprintf(rel, sizeof rel, "%s%s%s", sub, sub[0] ? "/" : "", e->d_name);
    if (strlen(rel) >= sizeof r->rel || strpbrk(rel, "\r\n")) continue;
    struct stat st;
    if (stat(p, &st)) continue;
    if (S_ISDIR(st.st_mode)) { if (depth > 0) scan_rom_dir(root, rel, depth - 1, r, n); continue; }
    size_t l = strlen(e->d_name);
    if (l < 5 || (strcasecmp(e->d_name + l - 4, ".nsp") && strcasecmp(e->d_name + l - 4, ".xci"))) continue;
    Rom *o = &r[(*n)++];
    memset(o, 0, sizeof *o);
    snprintf(o->rel, sizeof o->rel, "%s", rel);
    for (const char *b = strchr(e->d_name, '['); b; b = strchr(b + 1, '[')) {
      size_t k = strspn(b + 1, "0123456789abcdefABCDEF");
      if (k == 16 && b[17] == ']') o->tid = strtoull(b + 1, NULL, 16);
      else if ((b[1] == 'v' || b[1] == 'V') && b[2 + strspn(b + 2, "0123456789")] == ']') o->ver = atol(b + 2);
    }
  }
  closedir(d);
}

/* identifiant d'un .nsp sans crochets : nom de son ticket dans la liste des fichiers (en tete) */
static uint64_t nsp_title(const char *path) {
  size_t l = strlen(path);
  if (strcasecmp(path + l - 4, ".nsp")) return 0;
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  static char buf[65536];
  size_t n = fread(buf, 1, sizeof buf, f);
  fclose(f);
  if (n < 64 || memcmp(buf, "PFS0", 4)) return 0;
  for (size_t i = 48; i + 4 < n; i++)
    if (!memcmp(buf + i, ".tik", 4)) {
      char id[17];
      memcpy(id, buf + i - 32, 16); id[16] = 0;
      if (strspn(id, "0123456789abcdefABCDEF") == 16) return strtoull(id, NULL, 16);
    }
  return 0;
}

static int has_word(const char *s, const char *w) {   /* sans casse, points et tirets bas compris comme des espaces */
  size_t l = strlen(w);
  for (; *s; s++) {
    size_t i = 0;
    while (i < l && s[i] && (s[i] == '.' || s[i] == '_' ? ' ' : tolower((unsigned char)s[i])) == w[i]) i++;
    if (i == l && !isdigit((unsigned char)s[i])) return 1;
  }
  return 0;
}

/* ProsperoEden range nom et image d'un jeu sous ce numero (FNV-1a du chemin dans « roms ») */
static uint32_t rom_hash(const char *rel) {
  uint32_t h = 2166136261u;
  for (const unsigned char *c = (const unsigned char *)rel; *c; c++) h = (h ^ *c) * 16777619u;
  return h;
}

static int rom_known(const char *rel) {           /* ProsperoEden l'a reconnu comme un jeu */
  char num[16], p[PATH_LEN];
  snprintf(num, sizeof num, "%08x", (unsigned)rom_hash(rel));
  P(p, sizeof p, EDEN_DIR "/covers/%s.name", num, NULL);
  return exists(p);
}

/* Un dossier par jeu, avec sa mise a jour et ses DLC a cote : seul le jeu est montre. */
static int rom_extra(const Rom *r, int n, int i) {
  const char *sl = strrchr(r[i].rel, '/');
  if (!sl || strcasecmp(r[i].rel + strlen(r[i].rel) - 4, ".nsp") || rom_known(r[i].rel)) return 0;
  size_t l = (size_t)(sl - r[i].rel) + 1;
  int named = has_word(sl, "update") || has_word(sl, "upd") || has_word(sl, "dlc");
  for (int k = 0; k < n; k++) {
    if (k == i || strncmp(r[k].rel, r[i].rel, l) || strchr(r[k].rel + l, '/')) continue;
    if (rom_known(r[k].rel)) return 1;
    const char *o = r[k].rel + l;
    if (named && !has_word(o, "update") && !has_word(o, "upd") && !has_word(o, "dlc")) return 1;
  }
  return 0;
}

static void scan_switch(Menu *m) {
  const char *eden = NULL;                       /* ProsperoEden installe : c'est lui qui ouvre les jeux */
  for (int i = 0; i < m->napps && !eden; i++)
    if ((m->apps[i].flags & APPF_INSTALLED) && has_word(m->apps[i].title, "prosperoeden")) eden = m->apps[i].id;
  if (!eden) return;
  char who[ID_LEN], root[PATH_LEN], p[PATH_LEN + 320];
  snprintf(who, sizeof who, "%s", eden);
  /* dossier des jeux choisi dans ProsperoEden (Settings > Game files), sinon le sien */
  P(p, sizeof p, EDEN_DIR "/config/prosperoeden.json", NULL, NULL);
  json_t *j = json_load_file(p, 0, NULL);
  const char *gf = json_string_value(json_object_get(j, "game_files"));
  P(root, sizeof root, "%s/roms", gf && gf[0] == '/' && strlen(gf) < 240 ? gf : EDEN_DIR, NULL);
  json_decref(j);
  Rom *r = calloc(ROMS_MAX, sizeof *r);
  if (!r) return;
  int n = 0;
  scan_rom_dir(root, "", 3, r, &n);
  for (int i = 0; i < n; i++) {
    int skip = !strcasecmp(r[i].rel + strlen(r[i].rel) - 4, ".nsp") && (r[i].tid & 0xfff);   /* mise a jour ou DLC */
    for (int k = 0; k < n && !skip; k++)         /* meme jeu deux fois : le plus ancien est le jeu, l'autre sa mise a jour */
      skip = k != i && r[i].tid && r[k].tid == r[i].tid && (r[k].ver < r[i].ver || (r[k].ver == r[i].ver && k < i));
    if (skip || rom_extra(r, n, i)) continue;
    const char *file = strrchr(r[i].rel, '/');
    file = file ? file + 1 : r[i].rel;
    uint32_t h = rom_hash(r[i].rel);
    App a = {0};
    snprintf(a.id, sizeof a.id, "nx:%08x", (unsigned)h);
    snprintf(a.path, sizeof a.path, "%s/%s", root, r[i].rel);
    snprintf(a.cat, sizeof a.cat, "%s", who);
    char num[16];
    snprintf(num, sizeof num, "%08x", (unsigned)h);
    P(a.icon, sizeof a.icon, EDEN_DIR "/covers/%s.tga", num, NULL);
    if (!exists(a.icon)) a.icon[0] = 0;
    P(p, sizeof p, EDEN_DIR "/covers/%s.name", num, NULL);
    FILE *f = fopen(p, "r");
    if (f) {
      if (!fgets(a.title, sizeof a.title, f)) a.title[0] = 0;
      a.title[strcspn(a.title, "\r\n")] = 0;
      fclose(f);
    }
    if (!a.title[0]) {                           /* pas encore vu par ProsperoEden : nom du fichier, nettoye */
      size_t l = strcspn(file, "[(");
      if (l < 2) l = strlen(file);
      if (l > strlen(file) - 4) l = strlen(file) - 4;
      snprintf(a.title, sizeof a.title, "%.*s", (int)l, file);
      if (!strchr(a.title, ' ')) for (char *c = a.title; *c; c++) if (*c == '.' || *c == '_') *c = ' ';
      for (size_t k = strlen(a.title); k && strchr(" ._-", a.title[k - 1]); ) a.title[--k] = 0;
    }
    uint64_t tid = r[i].tid ? r[i].tid : nsp_title(a.path);
    /* les identifiants Switch 2 commencent par 04 (01 pour la Switch) */
    int nx2 = (tid >> 56) == 0x04 || has_word(r[i].rel, "switch 2") || has_word(r[i].rel, "switch2") ||
              has_word(r[i].rel, "nsw2") || has_word(r[i].rel, "ns2");
    a.kind = nx2 ? KIND_SWITCH2 : KIND_SWITCH;
    menu_add_app(m, &a);
  }
  free(r);
}

/* ------------------------------------------------------------------ */
/* Jeux PS2 : memes dossiers que PS5SX2, qui les ouvre                  */
/* ------------------------------------------------------------------ */
#define PS2_DIR "/data/PCSX2"
#define PS2_MAX 1024
typedef struct { char path[PATH_LEN]; long long size, mtime; } Iso;

/* numeros de disque deja lus : notre liste, et celle que PS5SX2 garde (meme format :
   chemin, taille, date, numero, separes par des tabulations) */
typedef struct { char *buf; } SerTab;
static void ser_load(SerTab *t, const char *path) {
  t->buf = NULL;
  FILE *f = fopen(path, "rb");
  if (!f) return;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n > 0 && n < (4 << 20) && (t->buf = malloc((size_t)n + 2))) {
    t->buf[0] = '\n';
    t->buf[1 + fread(t->buf + 1, 1, (size_t)n, f)] = 0;
  }
  fclose(f);
}
/* 1 : trouve (« - » : pas un jeu PS2), 0 : inconnu */
static int ser_find(const SerTab *t, const Iso *g, char *out, size_t n) {
  char key[PATH_LEN + 60];
  if (!t->buf) return 0;
  int k = snprintf(key, sizeof key, "\n%s\t%lld\t%lld\t", g->path, g->size, g->mtime);
  const char *p = k < (int)sizeof key ? strstr(t->buf, key) : NULL;
  if (!p) return 0;
  p += k;
  size_t l = strcspn(p, "\r\n");
  if (!l || l >= n) return 0;
  memcpy(out, p, l); out[l] = 0;
  return 1;
}

/* « SLES_503.30 », « SLES-50330 » : numero de disque au debut de s */
static int serial_at(const char *s, char out[16]) {
  for (int i = 0; i < 4; i++) if (!isalpha((unsigned char)s[i])) return 0;
  if (s[4] != '_' && s[4] != '-') return 0;
  char d[6];
  int n = 0, i = 5;
  for (; n < 5; i++) {
    if (isdigit((unsigned char)s[i])) d[n++] = s[i];
    else if (!(s[i] == '.' && n == 3)) return 0;
  }
  if (isdigit((unsigned char)s[i])) return 0;
  d[5] = 0;
  snprintf(out, 16, "%c%c%c%c-%s", toupper((unsigned char)s[0]), toupper((unsigned char)s[1]), toupper((unsigned char)s[2]), toupper((unsigned char)s[3]), d);
  return i;
}

/* un secteur de 2048 octets d'une image de disque, brute (2352) ou non */
static int iso_sector(FILE *f, uint32_t lba, int raw, int head, unsigned char *b) {
  if (fseeko(f, (off_t)lba * raw + head, SEEK_SET)) return -1;
  return fread(b, 1, 2048, f) == 2048 ? 0 : -1;
}
static uint32_t le32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* jeu PS2 : SYSTEM.CNF nomme son programme (BOOT2 = cdrom0:\SLES_503.30;1). 1 : oui, 0 : non */
static int iso_serial(const char *path, char out[16]) {
  unsigned char b[2049];
  int raw = 2048, head = 0, ok = 0;
  out[0] = 0;
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  static const unsigned char SYNC[12] = { 0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0 };
  if (fread(b, 1, 16, f) == 16 && !memcmp(b, SYNC, 12)) { raw = 2352; head = b[15] == 2 ? 24 : 16; }
  if (!iso_sector(f, 16, raw, head, b) && !memcmp(b + 1, "CD001", 5)) {
    uint32_t lba = le32(b + 158), len = le32(b + 166), cnf = 0;
    for (uint32_t s = 0; s < 32 && s * 2048 < len && !cnf; s++) {
      if (iso_sector(f, lba + s, raw, head, b)) break;
      for (int o = 0; o + 33 < 2048 && b[o] >= 34 && o + b[o] <= 2048; o += b[o])
        if (b[o + 32] >= 10 && o + 43 <= 2048 && !strncasecmp((char *)b + o + 33, "SYSTEM.CNF", 10)) { cnf = le32(b + o + 2); break; }
    }
    if (cnf && !iso_sector(f, cnf, raw, head, b)) {
      b[2048] = 0;
      char *p = strstr((char *)b, "BOOT2");
      if (p) {
        ok = 1;
        char *e = p + strcspn(p, "\r\n;");
        for (; p < e; p++) if ((p[-1] == '\\' || p[-1] == ':' || p[-1] == '/') && serial_at(p, out)) break;
      }
    }
  }
  fclose(f);
  return ok;
}

static void scan_iso_dir(const char *dir, int depth, Iso *g, int *n) {
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && *n < PS2_MAX) {
    if (e->d_name[0] == '.' || e->d_name[0] == '$') continue;
    char p[PATH_LEN + 260];
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    size_t l = strlen(e->d_name);
    const char *x = l > 4 ? e->d_name + l - 4 : "";
    int img = !strcasecmp(x, ".iso") || !strcasecmp(x, ".chd") || !strcasecmp(x, ".cso") || !strcasecmp(x, ".zso")
              || !strcasecmp(x, ".bin") || !strcasecmp(x, ".img");
    if (!img && !depth) continue;
    struct stat st;
    if (strlen(p) >= PATH_LEN || strpbrk(p, "\r\n\t") || stat(p, &st)) continue;
    if (S_ISDIR(st.st_mode)) { if (depth) scan_iso_dir(p, depth - 1, g, n); continue; }
    if (!img || st.st_size < (16 << 20)) { if (!img || !strcasecmp(x, ".bin") || !strcasecmp(x, ".img") || st.st_size < 65536) continue; }
    int seen = 0;                                /* meme nom dans deux dossiers : le premier, comme PS5SX2 */
    for (int i = 0; i < *n && !seen; i++) seen = !strcasecmp(strrchr(g[i].path, '/') + 1, e->d_name);
    if (seen) continue;
    Iso *o = &g[(*n)++];
    snprintf(o->path, sizeof o->path, "%s", p);
    o->size = (long long)st.st_size; o->mtime = (long long)st.st_mtime;
  }
  closedir(d);
}

/* reglage de PS5SX2 (gs.ini, partie [PS5SX2]) */
static void ps2_ini(const char *key, char *out, size_t n) {
  char path[PATH_LEN], line[2048];
  int in = 0;
  size_t k = strlen(key);
  out[0] = 0;
  P(path, sizeof path, PS2_DIR "/gs.ini", NULL, NULL);
  FILE *f = fopen(path, "r");
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    char *s = line + strspn(line, " \t");
    s[strcspn(s, "\r\n")] = 0;
    if (*s == '[') { in = !strncasecmp(s, "[PS5SX2]", 8); continue; }
    if (!in || strncasecmp(s, key, k)) continue;
    s += k;
    s += strspn(s, " \t");
    if (*s++ != '=') continue;
    s += strspn(s, " \t");
    for (size_t l = strlen(s); l && (s[l - 1] == ' ' || s[l - 1] == '\t'); ) s[--l] = 0;
    snprintf(out, n, "%s", s);
  }
  fclose(f);
}
static int ini_off(const char *v) { return !strcasecmp(v, "false") || !strcasecmp(v, "0") || !strcasecmp(v, "off") || !strcasecmp(v, "no"); }

/* nom du jeu d'apres son fichier : sans numero de disque, region ni langues ; « (Disc 2) » reste */
static void ps2_title(const char *file, App *a) {
  char s[300];
  snprintf(s, sizeof s, "%s", file);
  s[strlen(s) - 4] = 0;
  for (char *c = s; *c; c++) {                   /* « SLES_503.30.Jak and Daxter » */
    char num[16];
    int l = (c == s || !isalnum((unsigned char)c[-1])) ? serial_at(c, num) : 0;
    if (!l) continue;
    if (!a->serial[0]) snprintf(a->serial, sizeof a->serial, "%s", num);
    memmove(c, c + l, strlen(c + l) + 1);
    break;
  }
  char disc[16] = "", t[300];
  size_t o = 0;
  int in = 0;
  for (char *c = s; *c; c++) {
    if (*c == '(' || *c == '[') {
      if (!in && (!strncasecmp(c + 1, "disc ", 5) || !strncasecmp(c + 1, "disk ", 5)) && isdigit((unsigned char)c[6])) snprintf(disc, sizeof disc, " (Disc %c)", c[6]);
      in++;
    } else if (*c == ')' || *c == ']') { if (in) in--; }
    else if (!in) t[o++] = *c;
  }
  t[o] = 0;
  if (!strchr(t, ' ')) for (char *c = t; *c; c++) if (*c == '.' || *c == '_') *c = ' ';
  while (o && strchr(" ._-", t[o - 1])) t[--o] = 0;
  char *b = t + strspn(t, " ._-");
  {                                              /* numero de liste devant le nom : « 3DS0567 - Jeu » */
    size_t k = strspn(b, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"), d = 0;
    for (size_t i = 0; i < k; i++) d += isdigit((unsigned char)b[i]) != 0;
    if (k >= 4 && k <= 10 && d >= 3 && !strncmp(b + k, " - ", 3) && b[k + 3]) b += k + 3;
  }
  char the[300];
  char *art = strstr(b, ", The");                /* « Getaway, The » */
  if (art && (!art[5] || !strncmp(art + 5, " -", 2))) {
    snprintf(the, sizeof the, "The %.*s%s", (int)(art - b), b, art + 5);
    b = the;
  }
  snprintf(a->title, sizeof a->title - 12, "%s", *b ? b : a->serial[0] ? a->serial : s);
  strncat(a->title, disc, sizeof a->title - strlen(a->title) - 1);
}

static void scan_ps2(Menu *m) {
  const char *emu = NULL;                        /* PS5SX2 installe : c'est lui qui ouvre les jeux */
  for (int i = 0; i < m->napps && !emu; i++)
    if ((m->apps[i].flags & APPF_INSTALLED) && has_word(m->apps[i].title, "ps5sx")) emu = m->apps[i].id;
  for (int i = 0; i < m->napps && !emu; i++) if (!strcmp(m->apps[i].id, "PPSA99203")) emu = m->apps[i].id;
  if (!emu) return;
  char who[ID_LEN], p[PATH_LEN + 60], v[2048];
  snprintf(who, sizeof who, "%s", emu);
  Iso *g = calloc(PS2_MAX, sizeof *g);
  if (!g) return;
  int n = 0, depth;
  ps2_ini("ScanSubfolders", v, sizeof v);
  depth = !ini_off(v);
  ps2_ini("GameFolders", v, sizeof v);
  if (v[strspn(v, " ;|")]) {                     /* dossiers choisis dans PS5SX2 : ceux-la seulement */
    for (char *sv = NULL, *d = strtok_r(v, ";|", &sv); d; d = strtok_r(NULL, ";|", &sv)) {
      d += strspn(d, " \t");
      size_t l = strlen(d);
      while (l > 1 && strchr(" \t/", d[l - 1])) d[--l] = 0;
      if (d[0] != '/' || l >= 400) continue;
      P(p, PATH_LEN, "%s", d, NULL);
      scan_iso_dir(p, depth, g, &n);
    }
  } else {
    P(p, PATH_LEN, PS2_DIR "/games", NULL, NULL);
    scan_iso_dir(p, depth, g, &n);
    P(p, PATH_LEN, PS2_DIR, NULL, NULL);
    scan_iso_dir(p, 0, g, &n);
    ps2_ini("ScanUsb", v, sizeof v);
    static const char *const DRV[] = { "/mnt/usb0", "/mnt/usb1", "/mnt/usb2", "/mnt/usb3", "/mnt/usb4", "/mnt/usb5", "/mnt/usb6", "/mnt/usb7", "/mnt/ext0", "/mnt/ext1" };
    static const char *const SUB[] = { "", "/games", "/PCSX2/games", "/PS5SX2/games" };
    if (!ini_off(v))
      for (size_t i = 0; i < sizeof DRV / sizeof *DRV; i++)
        for (size_t k = 0; k < sizeof SUB / sizeof *SUB; k++) {
          P(p, PATH_LEN, "%s%s", DRV[i], SUB[k]);
          scan_iso_dir(p, depth, g, &n);
        }
  }
  SerTab ours, theirs;
  char list[PATH_LEN];
  snprintf(list, sizeof list, "%s/cache/ps2.txt", plat_data_dir());
  ser_load(&ours, list);
  P(p, PATH_LEN, PS2_DIR "/cache/chd-serials.txt", NULL, NULL);
  ser_load(&theirs, p);
  FILE *add = NULL;
  for (int i = 0; i < n; i++) {
    App a = {0};
    const char *file = strrchr(g[i].path, '/') + 1, *x = file + strlen(file) - 4;
    int plain = !strcasecmp(x, ".iso") || !strcasecmp(x, ".bin") || !strcasecmp(x, ".img");
    if (!ser_find(&ours, &g[i], a.serial, sizeof a.serial)) {
      if (plain) {
        char num[16];
        snprintf(a.serial, sizeof a.serial, "%s", iso_serial(g[i].path, num) ? num[0] ? num : "?" : "-");
        if (add || (add = fopen(list, "a"))) fprintf(add, "%s\t%lld\t%lld\t%s\n", g[i].path, g[i].size, g[i].mtime, a.serial);
      } else ser_find(&theirs, &g[i], a.serial, sizeof a.serial);
    }
    if (!strcmp(a.serial, "-")) continue;        /* image d'autre chose que la PS2 */
    if (strlen(a.serial) != 10) a.serial[0] = 0;
    snprintf(a.id, sizeof a.id, "ps2:%08x", (unsigned)rom_hash(file));   /* le nom : le jeu peut changer de disque dur */
    snprintf(a.path, sizeof a.path, "%s", g[i].path);
    snprintf(a.cat, sizeof a.cat, "%s", who);
    ps2_title(file, &a);
    char stem[300];
    snprintf(stem, sizeof stem, "%.*s", (int)(strlen(file) - 4), file);
    static const char *const WHERE[] = { PS2_DIR "/covers/%s.jpg", PS2_DIR "/covers/%s.png", PS2_DIR "/cache/covers/%s.jpg" };
    for (int k = 0; k < 5 && !a.icon[0]; k++) {  /* jaquette du joueur, puis celle que PS5SX2 a prise */
      if (k > 1 && !a.serial[0]) break;
      P(a.icon, sizeof a.icon, WHERE[k < 2 ? k : k - 2], k < 2 ? stem : a.serial, NULL);
      if (!exists(a.icon)) a.icon[0] = 0;
    }
    a.kind = KIND_PS2;
    menu_add_app(m, &a);
  }
  if (add) fclose(add);
  free(ours.buf);
  free(theirs.buf);
  free(g);
}

/* ------------------------------------------------------------------ */
/* Jeux Wii : liste ecrite par l'arriere-plan (wii.c), qui lit le disque */
/* ------------------------------------------------------------------ */
const char *wii_emulator(Menu *m) {
  for (int i = 0; i < m->napps; i++)
    if ((m->apps[i].flags & APPF_INSTALLED) && (!strcmp(m->apps[i].id, "PPSA99764") || has_word(m->apps[i].title, "porpoise"))) return m->apps[i].id;
  return NULL;
}

void wii_titles_path(char *out, size_t n) {
  static const char *const CODE[L_COUNT] = { "fr", "en", "es", "de", "it", "pt" };
  int l = i18n_lang();
  snprintf(out, n, "%s/cache/wii-noms-%s.txt", plat_data_dir(), CODE[l >= 0 && l < L_COUNT ? l : 1]);
}

/* « RMGP01 = Super Mario Galaxy » */
void scan_wii_titles(Menu *m) {
  char p[PATH_LEN], line[512];
  wii_titles_path(p, sizeof p);
  FILE *f = fopen(p, "r");
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    if (strncmp(line + strcspn(line, " "), " = ", 3) || line[6] != ' ') continue;
    line[6] = 0;
    char *t = line + 9;
    t[strcspn(t, "\r\n")] = 0;
    if (!*t) continue;
    for (int i = 0; i < m->napps; i++) {
      App *a = &m->apps[i];
      if (a->kind0 != KIND_WII || strcmp(a->serial, line)) continue;
      snprintf(a->title, sizeof a->title - 12, "%s", t);
      for (size_t k = strlen(a->title); k && (a->title[k - 1] & 0xc0) == 0x80 && strlen(t) >= sizeof a->title - 13; ) {   /* pas de lettre coupee */
        a->title[--k] = 0;
        if (k && (a->title[k - 1] & 0xc0) == 0xc0) { a->title[--k] = 0; break; }
      }
      if (a->id[10] == '-') strncat(a->title, a->id[11] == '2' ? " (Disc 2)" : " (Disc 3)", sizeof a->title - strlen(a->title) - 1);
    }
  }
  fclose(f);
}

static void scan_wii(Menu *m) {
  char p[PATH_LEN], line[1200];
  snprintf(p, sizeof p, "%s/cache/wii.txt", plat_data_dir());
  FILE *f = fopen(p, "r");
  if (!f) return;
  int n = m->napps;
  while (fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0;
    char *t = strchr(line, '\t'), *w = t ? strchr(t + 1, '\t') : NULL;
    if (!w || t - line < 6 || t - line > 8) continue;
    *t++ = 0; *w++ = 0;
    App a = {0};
    snprintf(a.id, sizeof a.id, "wii:%s", line);
    snprintf(a.title, sizeof a.title, "%s", t);
    snprintf(a.path, sizeof a.path, "%s", w);
    snprintf(a.serial, sizeof a.serial, "%.6s", line);
    P(a.icon, sizeof a.icon, "/data/porpoise/covers/%s.png", a.serial, NULL);
    if (!exists(a.icon)) a.icon[0] = 0;
    a.kind = KIND_WII;
    App *ex = menu_find_app(m, a.id);
    if (ex) snprintf(ex->path, sizeof ex->path, "%s", a.path);   /* le jeu a change de disque */
    else menu_add_app(m, &a);
  }
  fclose(f);
  if (m->napps > n) scan_wii_titles(m);
}

/* ------------------------------------------------------------------ */
/* Jeux Xbox 360 : memes dossiers et memes formats que PS5X360          */
/* ------------------------------------------------------------------ */
#define X360_ID  "PPSA50011"
#define X360_MAX 512
enum { X_ISO, X_XEX, X_PKG };
typedef struct { Iso f; int type; } XGame;

static uint32_t be32(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3]; }

static int read_at(FILE *f, long long at, void *b, size_t n) { return fseeko(f, (off_t)at, SEEK_SET) || fread(b, 1, n, f) != n ? -1 : 0; }

/* numero du jeu dans l'en-tete de son programme (default.xex), qui commence a « at » */
static void xex_id(FILE *f, long long at, char out[16]) {
  unsigned char h[24], e[8], x[16];
  if (read_at(f, at, h, 24) || memcmp(h, "XEX2", 4)) return;
  uint32_t n = be32(h + 0x14);
  for (uint32_t i = 0; i < n && i < 64; i++) {
    if (read_at(f, at + 24 + i * 8, e, 8)) return;
    if (be32(e) != 0x00040006) continue;
    uint32_t o = be32(e + 4);
    if (o < (1u << 20) && !read_at(f, at + o, x, 16) && be32(x + 12)) snprintf(out, 16, "%08X", (unsigned)be32(x + 12));
    return;
  }
}

/* image de disque : 1 = jeu Xbox 360, 0 = autre chose */
static int xiso_id(FILE *f, char out[16]) {
  static const long long BASE[4] = { 0, 0x18300000LL, 0xFD90000LL, 0x2080000LL };   /* debut de la partie « jeu » selon le pressage */
  unsigned char s[32];
  for (int b = 0; b < 4; b++) {
    if (read_at(f, BASE[b] + 32 * 2048, s, 32) || memcmp(s, "MICROSOFT*XBOX*MEDIA", 20)) continue;
    uint32_t root = le32(s + 20), len = le32(s + 24);
    unsigned char *t = len && len <= (1u << 20) ? malloc(len) : NULL;
    if (!t) return 1;
    if (read_at(f, BASE[b] + (long long)root * 2048, t, len)) { free(t); return 1; }   /* copie pas finie */
    int found = 0, top = 1;
    uint32_t todo[512] = { 0 };                  /* les noms du dossier sont ranges en arbre */
    for (int seen = 0; top && seen < 4096 && !found; seen++) {
      uint32_t at = todo[--top];
      if (at + 14 > len) continue;
      uint32_t l = t[at] | t[at + 1] << 8, r = t[at + 2] | t[at + 3] << 8, nl = t[at + 13];
      if (l == 0xffff || at + 14 + nl > len) continue;
      if (nl == 11 && !strncasecmp((char *)t + at + 14, "default.xex", 11)) {
        found = 1;
        xex_id(f, BASE[b] + (long long)le32(t + at + 4) * 2048, out);
      }
      if (l && top < 511) todo[top++] = l * 4;
      if (r && top < 511) todo[top++] = r * 4;
    }
    free(t);
    return found;                                /* sans default.xex : jeu de la premiere Xbox */
  }
  return 0;
}

/* texte UTF-16 d'un paquet -> UTF-8 */
static void utf16_text(const unsigned char *p, int max, char *o, size_t n) {
  size_t k = 0;
  for (int i = 0; i < max && k + 4 < n; i++) {
    unsigned c = (unsigned)p[i * 2] << 8 | p[i * 2 + 1];
    if (!c) break;
    if (c < 32 || (c >= 0xd800 && c < 0xe000)) continue;
    if (c < 0x80) o[k++] = (char)c;
    else if (c < 0x800) { o[k++] = (char)(0xc0 | c >> 6); o[k++] = (char)(0x80 | (c & 63)); }
    else { o[k++] = (char)(0xe0 | c >> 12); o[k++] = (char)(0x80 | (c >> 6 & 63)); o[k++] = (char)(0x80 | (c & 63)); }
  }
  o[k] = 0;
}

/* paquet (jeu a la demande, Xbox Live Arcade) : 1 = jeu, 0 = sauvegarde, extension, autre fichier */
static int xpkg_id(FILE *f, char out[16], char *name, size_t n) {
  static const uint32_t GAME[] = { 0xD0000, 0x80000, 0x7000, 0x4000, 0x5000, 0x2000000, 0x60000, 0xC0000 };
  unsigned char h[0x1712];
  if (read_at(f, 0, h, sizeof h) || (memcmp(h, "LIVE", 4) && memcmp(h, "PIRS", 4) && memcmp(h, "CON ", 4))) return 0;
  int ok = 0;
  for (size_t i = 0; i < sizeof GAME / sizeof *GAME; i++) ok |= be32(h + 0x344) == GAME[i];
  if (!ok) return 0;
  utf16_text(h + 0x411, 0x40, name, n);
  if (!name[0]) utf16_text(h + 0x1691, 0x40, name, n);
  if (be32(h + 0x360)) snprintf(out, 16, "%08X", (unsigned)be32(h + 0x360));
  return 1;
}

static void scan_x360_dir(const char *dir, int depth, int root, XGame *g, int *n) {
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  struct stat st;
  char p[PATH_LEN + 260], xex[PATH_LEN + 260] = "";
  int xn = 0;
  while ((e = readdir(d))) {                     /* jeu extrait : default.xex, ou le seul .xex du dossier */
    size_t l = strlen(e->d_name);
    if (l < 5 || strcasecmp(e->d_name + l - 4, ".xex")) continue;
    int def = !strcasecmp(e->d_name, "default.xex");
    if (def || !xn) snprintf(xex, sizeof xex, "%s/%s", dir, e->d_name);
    xn = def ? 1 : xn + 1;
    if (def) break;
  }
  if (xn == 1 && *n < X360_MAX && strlen(xex) < PATH_LEN && !strpbrk(xex, "\r\n\t") && !stat(xex, &st) && S_ISREG(st.st_mode)) {
    XGame *o = &g[(*n)++];
    snprintf(o->f.path, sizeof o->f.path, "%s", xex);
    o->f.size = (long long)st.st_size; o->f.mtime = (long long)st.st_mtime; o->type = X_XEX;
    if (!root) { closedir(d); return; }
  }
  rewinddir(d);
  while ((e = readdir(d)) && *n < X360_MAX) {
    if (e->d_name[0] == '.' || e->d_name[0] == '$') continue;
    const char *x = strrchr(e->d_name, '.');
    int iso = x && !strcasecmp(x, ".iso"), pkg = !x || !strcasecmp(x, ".god") || !strcasecmp(x, ".xbla");
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    if (strlen(p) >= PATH_LEN || strpbrk(p, "\r\n\t") || stat(p, &st)) continue;
    if (S_ISDIR(st.st_mode)) {
      if (depth && (!x || strcasecmp(x, ".data"))) scan_x360_dir(p, depth - 1, 0, g, n);
      continue;
    }
    if ((!iso && !pkg) || st.st_size < 65536) continue;
    XGame *o = &g[(*n)++];
    snprintf(o->f.path, sizeof o->f.path, "%s", p);
    o->f.size = (long long)st.st_size; o->f.mtime = (long long)st.st_mtime; o->type = iso ? X_ISO : X_PKG;
  }
  closedir(d);
}

/* dossier ou PS5X360 est installe (ShadowMount le note a cote de l'icone) */
static int x360_dir(char *out, size_t n) {
  char p[PATH_LEN], line[PATH_LEN] = "";
  P(p, sizeof p, "/user/app/" X360_ID "/mount.lnk", NULL, NULL);
  FILE *f = fopen(p, "r");
  if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
  line[strcspn(line, "\r\n")] = 0;
  P(out, n, "%s/assets", line, NULL);
  if (line[0] == '/' && exists(out)) { P(out, n, "%s", line, NULL); return 1; }
  P(out, n, "/data/homebrew/" X360_ID, NULL, NULL);
  return exists(out);
}

/* nom du jeu dans la liste de PS5X360 : « [415608C3] », puis « title=... » */
static void x360_name(char **db, const char *dir, const char *id, char *out, size_t n) {
  char p[PATH_LEN + 32];
  if (!*db) {
    SerTab t;
    snprintf(p, sizeof p, "%s/assets/gameinfo.txt", dir);
    ser_load(&t, p);
    *db = t.buf ? t.buf : calloc(1, 1);
    if (!*db) return;
  }
  snprintf(p, sizeof p, "\n[%s]", id);
  const char *s = strstr(*db, p), *e = s ? strstr(s + 2, "\n[") : NULL, *t = s ? strstr(s, "\ntitle=") : NULL;
  if (!t || (e && t > e)) return;
  t += 7;
  snprintf(out, n, "%.*s", (int)strcspn(t, "\r\n"), t);
}

static void scan_x360(Menu *m) {
  const char *emu = NULL;                        /* PS5X360 installe : c'est lui qui ouvre les jeux */
  for (int i = 0; i < m->napps && !emu; i++)
    if ((m->apps[i].flags & APPF_INSTALLED) && (!strcmp(m->apps[i].id, X360_ID) || has_word(m->apps[i].title, "ps5x360"))) emu = m->apps[i].id;
  char dir[PATH_LEN], p[PATH_LEN + 60], who[ID_LEN];
  if (!emu || !x360_dir(dir, sizeof dir)) return;
  snprintf(who, sizeof who, "%s", emu);
  XGame *g = calloc(X360_MAX, sizeof *g);
  if (!g) return;
  int n = 0;
  snprintf(p, sizeof p, "%s/assets/roms", dir);
  scan_x360_dir(p, 6, 1, g, &n);
  P(p, PATH_LEN, "/data/xbox360", NULL, NULL);
  scan_x360_dir(p, 6, 1, g, &n);
  static const char *const DRV[] = { "/mnt/usb0", "/mnt/usb1", "/mnt/usb2", "/mnt/usb3", "/mnt/usb4", "/mnt/usb5", "/mnt/usb6", "/mnt/usb7", "/mnt/ext0", "/mnt/ext1" };
  for (size_t i = 0; i < sizeof DRV / sizeof *DRV; i++) {
    P(p, PATH_LEN, "%s/xbox360", DRV[i], NULL);
    scan_x360_dir(p, 6, 1, g, &n);
  }
  SerTab ours;
  char list[PATH_LEN], *db = NULL;
  snprintf(list, sizeof list, "%s/cache/x360.txt", plat_data_dir());
  ser_load(&ours, list);
  FILE *add = NULL;
  for (int i = 0; i < n; i++) {
    App a = {0};
    char note[300] = "", id[16] = "", name[260] = "", file[300];
    if (!ser_find(&ours, &g[i].f, note, sizeof note)) {   /* « 415608C3 Call of Duty Black Ops II », « - » : pas un jeu */
      FILE *f = fopen(g[i].f.path, "rb");
      int ok = 0;
      if (f) {
        if (g[i].type == X_ISO) ok = xiso_id(f, id);
        else if (g[i].type == X_PKG) ok = xpkg_id(f, id, name, sizeof name);
        else { ok = 1; xex_id(f, 0, id); }
        fclose(f);
      }
      if (id[0] && !name[0]) x360_name(&db, dir, id, name, sizeof name);
      for (char *c = name; *c; c++) if (*c == '\t') *c = ' ';
      if (ok) snprintf(note, sizeof note, "%s %s", id[0] ? id : "00000000", name); else snprintf(note, sizeof note, "-");
      if (f && (add || (add = fopen(list, "a")))) fprintf(add, "%s\t%lld\t%lld\t%s\n", g[i].f.path, g[i].f.size, g[i].f.mtime, note);
    }
    if (strlen(note) < 9 || note[8] != ' ') continue;
    snprintf(a.serial, sizeof a.serial, "%.8s", note);
    if (!strcmp(a.serial, "00000000")) a.serial[0] = 0;
    snprintf(a.path, sizeof a.path, "%s", g[i].f.path);
    char *sl = strrchr(a.path, '/');
    if (g[i].type == X_XEX) {                    /* jeu extrait : le nom est celui du dossier */
      char up[PATH_LEN];
      snprintf(up, sizeof up, "%.*s", (int)(sl - a.path), a.path);
      snprintf(file, sizeof file, "%s.xex", strrchr(up, '/') + 1);
    } else snprintf(file, sizeof file, "%s%s", sl + 1, g[i].type == X_ISO ? "" : ".pkg");
    snprintf(a.id, sizeof a.id, "x360:%08x", (unsigned)rom_hash(file));   /* le nom : le jeu peut changer de disque dur */
    snprintf(a.cat, sizeof a.cat, "%s", who);
    ps2_title(file, &a);                         /* nom tire du fichier, garde si la liste ne connait pas le jeu */
    if (note[9]) {
      char disc[12] = "";
      const char *dk = strstr(a.title, " (Disc ");
      if (dk) snprintf(disc, sizeof disc, "%s", dk);
      snprintf(a.title, sizeof a.title - 12, "%s", note + 9);
      strncat(a.title, disc, sizeof a.title - strlen(a.title) - 1);
    }
    for (int k = 0; k < 2 && !a.icon[0]; k++) {  /* image posee par le joueur a cote du jeu, comme dans PS5X360 */
      if (g[i].type == X_XEX) snprintf(p, sizeof p, "%.*s/cover.%s", (int)(sl - a.path), a.path, k ? "png" : "jpg");
      else if (g[i].type == X_ISO) snprintf(p, sizeof p, "%.*s.%s", (int)strlen(a.path) - 4, a.path, k ? "png" : "jpg");
      else break;
      if (strlen(p) < sizeof a.icon && exists(p)) snprintf(a.icon, sizeof a.icon, "%s", p);
    }
    a.kind = KIND_X360;
    menu_add_app(m, &a);
  }
  if (add) fclose(add);
  free(db);
  free(ours.buf);
  free(g);
}

/* ------------------------------------------------------------------ */
/* Jeux Wii U, 3DS et DS : memes dossiers et memes formats que PS5-ECAM  */
/* (Cemu, Azahar, melonDS), qui les ouvre avec « --rom »                */
/* ------------------------------------------------------------------ */
#define ECAM_ID  "PPSA99360"
#define ECAM_MAX 1024

static int ext_in(const char *name, const char *const *list) {
  const char *x = strrchr(name, '.');
  if (!x) return 0;
  for (int i = 0; list[i]; i++) if (!strcasecmp(x + 1, list[i])) return 1;
  return 0;
}

/* balise d'un meta.xml de Wii U : « <longname_en type="string" length="512">Mario Kart 8</longname_en> » */
static int xml_tag(const char *x, const char *tag, char *out, size_t n) {
  char o[48];
  snprintf(o, sizeof o, "<%s", tag);
  const char *s = strstr(x, o);
  if (!s || !(s = strchr(s, '>'))) return 0;
  s++;
  size_t l = strcspn(s, "<");
  while (l && isspace((unsigned char)s[l - 1])) l--;
  while (l && isspace((unsigned char)*s)) { s++; l--; }
  if (l >= n) l = n - 1;
  for (size_t i = 0; i < l; i++) out[i] = s[i] == '\n' || s[i] == '\r' || s[i] == '\t' ? ' ' : s[i];
  out[l] = 0;
  return l > 0;
}

/* jeu Wii U extrait : dossiers code, content et meta ; 1 si c'est un jeu (pas une mise a jour ni un DLC) */
static int wiiu_folder(const char *dir, App *a) {
  char p[PATH_LEN + 32], x[8192], v[600];
  snprintf(p, sizeof p, "%s/code", dir);
  if (!exists(p)) return 0;
  snprintf(p, sizeof p, "%s/meta/meta.xml", dir);
  FILE *f = fopen(p, "rb");
  if (!f) return 0;
  size_t n = fread(x, 1, sizeof x - 1, f);
  fclose(f);
  x[n] = 0;
  if (xml_tag(x, "title_id", v, sizeof v) && strncmp(v, "00050000", 8)) return 0;   /* 0005000E : mise a jour */
  static const char *const LN[L_COUNT] = { "longname_fr", "longname_en", "longname_es", "longname_de", "longname_it", "longname_pt" };
  int l = i18n_lang();
  if (!xml_tag(x, LN[l >= 0 && l < L_COUNT ? l : 1], v, sizeof v)) xml_tag(x, "longname_en", v, sizeof v);
  if (v[0]) snprintf(a->title, sizeof a->title, "%s", v);
  char pc[64] = "", cc[16] = "";
  if (xml_tag(x, "product_code", pc, sizeof pc) && xml_tag(x, "company_code", cc, sizeof cc) && strlen(pc) >= 10 && strlen(cc) >= 2)
    snprintf(a->serial, sizeof a->serial, "%.4s%.2s", pc + strlen(pc) - 4, cc + strlen(cc) - 2);
  return 1;
}

/* numero du jeu sur sa boite (celui de GameTDB) lu dans le fichier */
static void ecam_serial(const char *path, int kind, char out[16]) {
  unsigned char h[0x200];
  out[0] = 0;
  FILE *f = fopen(path, "rb");
  if (!f) return;
  const char *x = strrchr(path, '.');
  if (kind == KIND_NDS && !strcasecmp(x, ".nds")) {
    if (!read_at(f, 0, h, 0x10) && isalnum(h[0x0c]) && isalnum(h[0x0d]) && isalnum(h[0x0e]) && isalnum(h[0x0f]))
      snprintf(out, 16, "%.4s", (const char *)h + 0x0c);
  } else if (kind == KIND_N3DS && (!strcasecmp(x, ".3ds") || !strcasecmp(x, ".cci") || !strcasecmp(x, ".cxi"))) {
    long long at = 0;                            /* .3ds / .cci : NCSD, le jeu est la premiere partition */
    if (strcasecmp(x, ".cxi") && !read_at(f, 0, h, 0x200) && !memcmp(h + 0x100, "NCSD", 4))
      at = (long long)(h[0x120] | h[0x121] << 8 | h[0x122] << 16 | (uint32_t)h[0x123] << 24) * 0x200;
    if (!read_at(f, at, h, 0x200) && !memcmp(h + 0x100, "NCCH", 4)) {
      const char *pc = (const char *)h + 0x150;  /* « CTR-P-AMKE » */
      size_t l = strnlen(pc, 16);
      if (l >= 10 && pc[3] == '-' && pc[5] == '-') snprintf(out, 16, "%.4s", pc + 6);
    }
  } else if (kind == KIND_WIIU && !strcasecmp(x, ".wud")) {
    if (!read_at(f, 0, h, 10) && !memcmp(h, "WUP-", 4)) snprintf(out, 16, "%.4s01", (const char *)h + 6);
  }
  fclose(f);
  for (char *c = out; *c; c++) if (!isalnum((unsigned char)*c)) { out[0] = 0; break; }
}

typedef struct { char path[PATH_LEN]; int kind, dir; } EGame;

static void scan_ecam_dir(const char *dir, int kind, int depth, EGame *g, int *n) {
  static const char *const WIIU[] = { "wua", "wud", "wux", "zip", "7z", "rar", "tar", NULL };
  static const char *const N3DS[] = { "3ds", "cci", "cxi", "app", "3dsx", "elf", "z3ds", "zcci", "zcxi", "z3dsx", NULL };
  static const char *const NDS[] = { "nds", "zip", "7z", "rar", "tar", NULL };
  const char *const *ok = kind == KIND_WIIU ? WIIU : kind == KIND_N3DS ? N3DS : NDS;
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  struct stat st;
  char p[PATH_LEN];
  while ((e = readdir(d)) && *n < ECAM_MAX) {
    if (e->d_name[0] == '.') continue;
    if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= sizeof p || stat(p, &st)) continue;
    if (S_ISDIR(st.st_mode)) {
      char c[PATH_LEN + 8];
      snprintf(c, sizeof c, "%s/code", p);
      if (kind == KIND_WIIU && exists(c)) { g[*n].kind = kind; g[*n].dir = 1; snprintf(g[(*n)++].path, PATH_LEN, "%s", p); }
      else if (depth) scan_ecam_dir(p, kind, depth - 1, g, n);
    } else if (S_ISREG(st.st_mode) && ext_in(e->d_name, ok)) {
      g[*n].kind = kind; g[*n].dir = 0;
      snprintf(g[(*n)++].path, PATH_LEN, "%s", p);
    }
  }
  closedir(d);
}

/* nom et numero de boite que PS5-ECAM a trouves pour ce jeu (/data/ps5cemu/library.json) */
static void ecam_known(json_t *lib, int kind, const char *path, App *a) {
  static const char *const SIDE[] = { "wiiu", "3ds", "ds" };
  size_t i;
  json_t *g;
  json_array_foreach(json_object_get(lib, SIDE[kind - KIND_WIIU]), i, g) {
    const char *gp = json_string_value(json_object_get(g, "path"));
    if (!gp || strcmp(gp, path)) continue;
    const char *nm = json_string_value(json_object_get(g, "name")), *id = json_string_value(json_object_get(g, "gameId"));
    if (nm && *nm) snprintf(a->title, sizeof a->title, "%s", nm);
    if (id && strlen(id) >= 4 && strlen(id) <= 6 && strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == strlen(id))
      snprintf(a->serial, sizeof a->serial, "%s", id);
    return;
  }
}

const char *ecam_emulator(Menu *m) {
  for (int i = 0; i < m->napps; i++)
    if ((m->apps[i].flags & APPF_INSTALLED) && (!strcmp(m->apps[i].id, ECAM_ID) || has_word(m->apps[i].title, "playtendoh") || has_word(m->apps[i].title, "ps5cemu")))
      return m->apps[i].id;
  return NULL;
}

static void scan_ecam(Menu *m) {
  const char *emu = ecam_emulator(m);
  if (!emu) return;
  char who[ID_LEN], p[PATH_LEN];
  snprintf(who, sizeof who, "%s", emu);
  EGame *g = calloc(ECAM_MAX, sizeof *g);
  if (!g) return;
  int n = 0;
  static const struct { const char *dir; int kind; } W[] = {
    { "/data/cemu/games", KIND_WIIU }, { "/data/azahar/games", KIND_N3DS }, { "/data/melonds/games", KIND_NDS } };
  for (size_t i = 0; i < sizeof W / sizeof *W; i++) {
    P(p, sizeof p, "%s", W[i].dir, NULL);
    scan_ecam_dir(p, W[i].kind, 4, g, &n);
  }
  static const char *const TAG[] = { "wiiu", "3ds", "ds" };
  P(p, sizeof p, "/data/ps5cemu/library.json", NULL, NULL);
  json_t *lib = json_load_file(p, 0, NULL);
  for (int i = 0; i < n; i++) {
    App a = {0};
    const char *sl = strrchr(g[i].path, '/'), *nm = sl ? sl + 1 : g[i].path;
    const char *dot = g[i].dir ? NULL : strrchr(nm, '.');
    char file[300];
    snprintf(file, sizeof file, "%.*s.rom", dot ? (int)(dot - nm) : (int)strlen(nm), nm);
    ps2_title(file, &a);                         /* nom tire du fichier ou du dossier */
    a.serial[0] = 0;
    if (g[i].dir) { if (!wiiu_folder(g[i].path, &a)) continue; }
    else ecam_serial(g[i].path, g[i].kind, a.serial);
    if (lib) ecam_known(lib, g[i].kind, g[i].path, &a);   /* deja reconnu par PS5-ECAM : son nom, son numero */
    snprintf(a.path, sizeof a.path, "%s", g[i].path);
    snprintf(a.id, sizeof a.id, "%s:%08x", TAG[g[i].kind - KIND_WIIU], (unsigned)rom_hash(nm));   /* le nom : le jeu peut changer de dossier */
    snprintf(a.cat, sizeof a.cat, "%s", who);
    for (int k = 0; k < 2 && !a.icon[0]; k++) {  /* image posee a cote du jeu (Jeu.png ou Jeu.jpg), comme dans PS5-ECAM */
      char c[PATH_LEN + 8];
      int l = g[i].dir ? (int)strlen(g[i].path) : dot ? (int)(strlen(g[i].path) - strlen(dot)) : (int)strlen(g[i].path);
      snprintf(c, sizeof c, "%.*s.%s", l, g[i].path, k ? "jpg" : "png");
      if (strlen(c) < sizeof a.icon && exists(c)) snprintf(a.icon, sizeof a.icon, "%s", c);
    }
    a.kind = g[i].kind;
    if (!menu_find_app(m, a.id)) menu_add_app(m, &a);
  }
  if (lib) json_decref(lib);
  free(g);
}

/* ------------------------------------------------------------------ */
/* Jeux Switch 2 : Mariachii les ouvre. ROMs .nup/.nro dans            */
/* /data/mariachii/roms (ou mariachii/roms sur cle USB). Lancement     */
/* direct par /data/mariachii/launch.txt (ecrit par le bootstrap).      */
/* ------------------------------------------------------------------ */
#define MARIACHII_DIR "/data/mariachii"

static int mar_rom_ext(const char *name) {
  size_t l = strlen(name);
  return l > 4 && (!strcasecmp(name + l - 4, ".nup") || !strcasecmp(name + l - 4, ".nro"));
}

static void scan_mar_dir(Menu *m, const char *who, const char *root, const char *sub, int depth) {
  char dir[PATH_LEN];
  snprintf(dir, sizeof dir, "%s%s%s", root, sub[0] ? "/" : "", sub);
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (e->d_name[0] == '.') continue;
    char rel[PATH_LEN], full[PATH_LEN];
    struct stat st;
    snprintf(rel, sizeof rel, "%s%s%s", sub, sub[0] ? "/" : "", e->d_name);
    snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
    if (stat(full, &st)) continue;
    if (S_ISDIR(st.st_mode)) { if (depth > 0) scan_mar_dir(m, who, root, rel, depth - 1); continue; }
    if (!mar_rom_ext(e->d_name)) continue;
    App a = {0};
    snprintf(a.id, sizeof a.id, "mar:%08x", (unsigned)rom_hash(rel));
    snprintf(a.path, sizeof a.path, "%s", full);   /* chemin absolu : launch.txt l'accepte */
    snprintf(a.cat, sizeof a.cat, "%s", who);
    size_t l = strcspn(e->d_name, "[(");
    if (l < 2) l = strlen(e->d_name);
    if (l > strlen(e->d_name) - 4) l = strlen(e->d_name) - 4;
    snprintf(a.title, sizeof a.title, "%.*s", (int)l, e->d_name);
    if (!strchr(a.title, ' ')) for (char *c = a.title; *c; c++) if (*c == '.' || *c == '_') *c = ' ';
    for (size_t k = strlen(a.title); k && strchr(" ._-", a.title[k - 1]); ) a.title[--k] = 0;
    a.kind = KIND_SWITCH2;
    if (!menu_find_app(m, a.id)) menu_add_app(m, &a);
  }
  closedir(d);
}

static void scan_mariachii(Menu *m) {
  const char *mar = NULL;                          /* Mariachii installe : c'est lui qui ouvre les jeux */
  for (int i = 0; i < m->napps && !mar; i++)
    if ((m->apps[i].flags & APPF_INSTALLED) && has_word(m->apps[i].title, "mariachii")) mar = m->apps[i].id;
  if (!mar) return;
  char who[ID_LEN], root[PATH_LEN];
  snprintf(who, sizeof who, "%s", mar);
  P(root, sizeof root, MARIACHII_DIR "/roms", NULL, NULL);
  scan_mar_dir(m, who, root, "", 3);
  static const char *const DRV[] = { "/mnt/usb0", "/mnt/usb1", "/mnt/usb2", "/mnt/usb3", "/mnt/usb4",
                                     "/mnt/usb5", "/mnt/usb6", "/mnt/usb7", "/mnt/ext0", "/mnt/ext1" };
  for (int i = 0; i < 10; i++) {
    char u[PATH_LEN];
    P(u, sizeof u, "%s/mariachii/roms", DRV[i], NULL);
    scan_mar_dir(m, who, u, "", 3);
  }
}

void scan_all(Menu *m) {
  /* sortie vers l'accueil de la console (Reglages > Quitter) */
  add_system(m, "sys:home", "Quitter vers l'accueil PS5");
  scan_installed(m);
  scan_homebrew(m);
  scan_switch(m);
  scan_mariachii(m);
  scan_ps2(m);
  scan_wii(m);
  scan_x360(m);
  scan_ecam(m);
  scan_payloads(m);
  mark_doubles(m);
}
