/*
 * Launcher5 - sauvegarde et restauration des reglages sur un disque USB.
 *
 * Sauvegarde : tout est ecrit dans un dossier provisoire, relu et compare ; l'ancienne
 * sauvegarde n'est remplacee qu'ensuite. Restauration : toutes les empreintes sont verifiees
 * avant de toucher au moindre fichier ; rien n'est efface, les fichiers en plus restent.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#include "sauve.h"
#include "sha256.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#define P_MAX   1200
#define F_MAX   4000                             /* fichiers au plus */
#define F_BIG   (256LL << 20)                    /* un fichier plus gros n'a rien a faire ici */

static const char *const DIRS[] = { "themes", "fonds", "musique", "boitiers", "jaquettes" };
static const char *const FILES[] = { "autostart.json", "theme.json", "menu.json" };   /* le menu en dernier */
#define NDIRS  (sizeof DIRS / sizeof DIRS[0])
#define NFILES (sizeof FILES / sizeof FILES[0])

typedef struct { char sha[65], rel[300]; long long size; } Item;

static int name_ok(const char *s) {
  size_t l = strlen(s);
  if (!l || l > 200 || s[0] == '.' || (l > 4 && !strcmp(s + l - 4, ".tmp"))) return 0;
  for (; *s; s++) if (*s == '/' || *s == '\\' || (unsigned char)*s < 32) return 0;
  return 1;
}
/* « menu.json » ou « fonds/nom.jpg », rien d'autre : une sauvegarde modifiee ne sort jamais du dossier */
static int rel_ok(const char *rel) {
  for (size_t i = 0; i < NFILES; i++) if (!strcmp(rel, FILES[i])) return 1;
  const char *sl = strchr(rel, '/');
  if (!sl) return 0;
  for (size_t i = 0; i < NDIRS; i++)
    if (strlen(DIRS[i]) == (size_t)(sl - rel) && !strncmp(rel, DIRS[i], (size_t)(sl - rel))) return name_ok(sl + 1);
  return 0;
}

static unsigned char *slurp(const char *path, long long *size) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  struct stat st;
  unsigned char *d = NULL;
  if (!fstat(fileno(f), &st) && S_ISREG(st.st_mode) && st.st_size <= F_BIG && (d = malloc((size_t)st.st_size + 1))) {
    if (fread(d, 1, (size_t)st.st_size, f) != (size_t)st.st_size) { free(d); d = NULL; }
    *size = st.st_size;
  }
  fclose(f);
  return d;
}
/* ecrit a cote puis remplace : jamais de fichier a moitie ecrit */
static int spit(const char *path, const void *d, long long n) {
  char tmp[P_MAX + 8];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) return -1;
  int bad = fwrite(d, 1, (size_t)n, f) != (size_t)n;
  if (fflush(f) || fsync(fileno(f))) bad = 1;
  if (fclose(f)) bad = 1;
  if (bad || rename(tmp, path)) { remove(tmp); return -1; }
  return 0;
}
static int same_hash(const char *path, const Item *it) {
  long long n = 0;
  unsigned char *d = slurp(path, &n);
  char hex[65] = "";
  if (d && n == it->size) sha256_hex(d, (size_t)n, hex);
  free(d);
  return hex[0] && !strcmp(hex, it->sha);
}
/* efface un dossier de sauvegarde : seulement ce que ce fichier sait y mettre */
static void wipe(const char *dir) {
  char p[P_MAX];
  for (size_t i = 0; i < NDIRS; i++) {
    snprintf(p, sizeof p, "%s/%s", dir, DIRS[i]);
    DIR *d = opendir(p);
    struct dirent *e;
    while (d && (e = readdir(d))) {
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
      char c[P_MAX + 300];
      snprintf(c, sizeof c, "%s/%s", p, e->d_name);
      unlink(c);
    }
    if (d) closedir(d);
    rmdir(p);
  }
  static const char *const PC[] = { ".DS_Store", "desktop.ini", "Thumbs.db" };   /* poses par un ordinateur */
  for (size_t i = 0; i < 3; i++) { snprintf(p, sizeof p, "%s/%s", dir, PC[i]); unlink(p); }
  for (size_t i = 0; i < NFILES; i++) { snprintf(p, sizeof p, "%s/%s", dir, FILES[i]); unlink(p); }
  snprintf(p, sizeof p, "%s/%s", dir, SAUVE_LIST);
  unlink(p);
  rmdir(dir);
}

/* un disque FAT / exFAT refuse ces caracteres */
static int disk_name_ok(const char *s) { return !strpbrk(s, "<>:\"|?*"); }

static void add(Item *it, int *n, long long *total, int *skipped, const char *data, const char *rel) {
  char p[P_MAX];
  struct stat st;
  snprintf(p, sizeof p, "%s/%s", data, rel);
  if (lstat(p, &st) || !S_ISREG(st.st_mode)) return;
  if (*n >= F_MAX || st.st_size > F_BIG || !disk_name_ok(rel)) { (*skipped)++; return; }
  snprintf(it[*n].rel, sizeof it[0].rel, "%s", rel);
  it[*n].size = st.st_size;
  *total += st.st_size;
  (*n)++;
}

int sauve_backup(const char *data, const char *disk, const char *version, SauveProg prog, int *skipped, const char **err) {
  char root[P_MAX], tmp[P_MAX], old[P_MAX], p[P_MAX + 320];
  int n = 0, rc = -1;
  long long total = 0, done = 0;
  *skipped = 0;
  *err = "copie impossible (disque plein ou retiré ?)";
  snprintf(root, sizeof root, "%s/" SAUVE_DIR, disk);
  snprintf(tmp, sizeof tmp, "%s/" SAUVE_DIR ".nouveau", disk);
  snprintf(old, sizeof old, "%s/" SAUVE_DIR ".ancien", disk);
  Item *it = calloc(F_MAX, sizeof *it);
  if (!it) return -1;
  for (size_t i = 0; i < NFILES; i++) add(it, &n, &total, skipped, data, FILES[i]);
  for (size_t i = 0; i < NDIRS; i++) {
    snprintf(p, sizeof p, "%s/%s", data, DIRS[i]);
    DIR *d = opendir(p);
    struct dirent *e;
    while (d && (e = readdir(d))) {
      char rel[300];
      if (!name_ok(e->d_name)) continue;
      snprintf(rel, sizeof rel, "%s/%s", DIRS[i], e->d_name);
      add(it, &n, &total, skipped, data, rel);
    }
    if (d) closedir(d);
  }
  if (!n) { *err = "rien à sauvegarder"; goto end; }
  struct statvfs v;
  if (!statvfs(disk, &v) && (long long)v.f_bavail * (long long)v.f_frsize < total + (4 << 20)) { *err = "pas assez de place"; goto end; }
  struct stat st;
  if (!lstat(old, &st) && lstat(root, &st)) rename(old, root);   /* coupure pendant un remplacement : l'ancienne revient */
  wipe(tmp);
  if (mkdir(tmp, 0777)) { *err = "écriture impossible sur ce disque"; goto end; }
  for (size_t i = 0; i < NDIRS; i++) { snprintf(p, sizeof p, "%s/%s", tmp, DIRS[i]); mkdir(p, 0777); }
  prog(0, total, 0, "");
  for (int i = 0; i < n; i++) {
    long long sz = 0;
    snprintf(p, sizeof p, "%s/%s", data, it[i].rel);
    unsigned char *d = slurp(p, &sz);
    if (!d) goto fail;
    it[i].size = sz;
    sha256_hex(d, (size_t)sz, it[i].sha);
    snprintf(p, sizeof p, "%s/%s", tmp, it[i].rel);
    int w = spit(p, d, sz);
    free(d);
    if (w || !same_hash(p, &it[i])) goto fail;   /* relu sur le disque : la copie est bonne */
    done += sz;
    prog(done < total ? done : total, total, i + 1, strrchr(it[i].rel, '/') ? strrchr(it[i].rel, '/') + 1 : it[i].rel);
  }
  snprintf(p, sizeof p, "%s/%s", tmp, SAUVE_LIST);
  FILE *f = fopen(p, "wb");
  if (!f) goto fail;
  fprintf(f, "LAUNCHER5 1 %lld %s %d\n", (long long)time(NULL), version, n);
  for (int i = 0; i < n; i++) fprintf(f, "%s %lld %s\n", it[i].sha, it[i].size, it[i].rel);
  int bad = fflush(f) || fsync(fileno(f)) || ferror(f);
  if (fclose(f) || bad) goto fail;
  /* la nouvelle est complete : elle prend la place de l'ancienne */
  wipe(old);
  if (!lstat(old, &st)) {                        /* fichiers ajoutes par quelqu'un : gardes sous un autre nom */
    snprintf(p, sizeof p, "%s-%lld", old, (long long)time(NULL));
    rename(old, p);
  }
  int had = !lstat(root, &st);
  if (had && rename(root, old)) goto fail;
  if (rename(tmp, root)) { if (had) rename(old, root); goto fail; }
  wipe(old);
  rc = 0;
  goto end;
fail:
  wipe(tmp);
end:
  free(it);
  return rc;
}

/* premiere ligne de la liste, puis les fichiers (it peut etre NULL). Nombre de fichiers, -1 si illisible */
static int read_list(const char *disk, long long *when, char *version, size_t vn, Item *it) {
  char p[P_MAX], l[420], v[24] = "";
  long long t = 0;
  int n = 0, k = 0;
  snprintf(p, sizeof p, "%s/" SAUVE_DIR "/" SAUVE_LIST, disk);
  FILE *f = fopen(p, "r");
  if (!f) return -1;
  if (!fgets(l, sizeof l, f) || sscanf(l, "LAUNCHER5 1 %lld %23s %d", &t, v, &n) != 3 || n < 1 || n > F_MAX) { fclose(f); return -1; }
  if (when) *when = t;
  if (version) snprintf(version, vn, "%s", v);
  while (it && k < n && fgets(l, sizeof l, f)) {
    int off = 0;
    l[strcspn(l, "\r\n")] = 0;
    if (sscanf(l, "%64s %lld %n", it[k].sha, &it[k].size, &off) != 2 || !off || strlen(it[k].sha) != 64 ||
        it[k].size < 0 || it[k].size > F_BIG || !rel_ok(l + off)) break;
    snprintf(it[k].rel, sizeof it[k].rel, "%s", l + off);
    k++;
  }
  fclose(f);
  return it && k != n ? -1 : n;
}

int sauve_info(const char *disk, long long *when, char *version, size_t n) {
  return read_list(disk, when, version, n, NULL) > 0 ? 0 : -1;
}

int sauve_restore(const char *data, const char *disk, SauveProg prog, const char **err) {
  char p[P_MAX + 320], q[P_MAX + 320];
  long long total = 0, done = 0;
  int rc = -1;
  Item *it = calloc(F_MAX, sizeof *it);
  *err = "sauvegarde illisible";
  if (!it) return -1;
  int n = read_list(disk, NULL, NULL, 0, it);
  if (n < 1) goto end;
  for (int i = 0; i < n; i++) total += it[i].size;
  struct statvfs v;
  if (!statvfs(data, &v) && (long long)v.f_bavail * (long long)v.f_frsize < total + (16 << 20)) { *err = "pas assez de place"; goto end; }
  /* 1) tout verifier : rien n'est change si un seul fichier est abime */
  for (int i = 0; i < n; i++) {
    snprintf(p, sizeof p, "%s/" SAUVE_DIR "/%s", disk, it[i].rel);
    if (!same_hash(p, &it[i])) { *err = "sauvegarde abîmée, rien n'a été changé"; goto end; }
    done += it[i].size;
    prog(done / 2, total, 0, "");
  }
  /* 2) les reglages actuels sont gardes de cote */
  snprintf(p, sizeof p, "%s/cache", data);
  mkdir(p, 0777);
  snprintf(p, sizeof p, "%s/cache/avant-restauration", data);
  mkdir(p, 0777);
  for (size_t i = 0; i < NFILES; i++) {
    long long sz = 0;
    snprintf(p, sizeof p, "%s/%s", data, FILES[i]);
    unsigned char *d = slurp(p, &sz);
    if (!d) continue;
    snprintf(q, sizeof q, "%s/cache/avant-restauration/%s", data, FILES[i]);
    spit(q, d, sz);
    free(d);
  }
  /* 3) les images et la musique d'abord, les reglages a la fin */
  for (size_t i = 0; i < NDIRS; i++) { snprintf(p, sizeof p, "%s/%s", data, DIRS[i]); mkdir(p, 0777); }
  *err = "restauration incomplète, recommence";
  done = 0;
  int files = 0;
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < n; i++) {
      if ((strchr(it[i].rel, '/') == NULL) != pass) continue;
      long long sz = 0;
      snprintf(p, sizeof p, "%s/" SAUVE_DIR "/%s", disk, it[i].rel);
      snprintf(q, sizeof q, "%s/%s", data, it[i].rel);
      unsigned char *d = slurp(p, &sz);
      int bad = !d || sz != it[i].size || spit(q, d, sz);
      free(d);
      if (bad) goto end;
      done += sz;
      prog(total / 2 + done / 2, total, ++files, strrchr(it[i].rel, '/') ? strrchr(it[i].rel, '/') + 1 : it[i].rel);
    }
  rc = 0;
end:
  free(it);
  return rc;
}
