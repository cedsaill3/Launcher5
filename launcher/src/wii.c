/*
 * Launcher5 - jeux Wii.
 *
 * Un disque dur de Wii au format WBFS n'a pas de fichiers : chaque jeu est une table de blocs
 * au debut de la partition. Il est lu ici directement, secteur par secteur, comme le font les
 * chargeurs USB de la Wii, toujours en lecture seule : rien n'est jamais ecrit sur le disque.
 *
 * L'emulateur (Porpoise, GPL) demande un fichier, mais sait aussi lire un partage NFS. Le jeu
 * choisi lui est donc presente comme une image .iso dans un petit partage NFS version 3, en
 * lecture seule et ouvert a la console seulement (127.0.0.1), le temps de la partie.
 *
 * Les fichiers .wbfs, .iso, .rvz… ranges dans un dossier sont ouverts sans cet intermediaire.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "wii.h"

#ifndef WII_ROOT
#define WII_ROOT ""                              /* essais sur PC : autre racine */
#endif
#define PORPOISE   WII_ROOT "/data/porpoise"
#define SHARE_NAME "Launcher5"
#define SHARE_LINE SHARE_NAME "\t127.0.0.1\t/wii\t\t\t\tnfs\n"
#define NDEV       10
#define NGAMES     1024
#define WII_SEC    0x8000u
#define SIZE_1     4699979776ull                 /* disque simple */
#define SIZE_2     8511160320ull                 /* double couche */

typedef struct { char id[8], title[96], path[512]; int disc; } Game;

static void (*say)(const char *fmt, ...);
static char list_path[256];

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]; }

/* ------------------------------------------------------------------ */
/* Lecture d'un disque                                                 */
/* ------------------------------------------------------------------ */
/* un disque se lit par secteurs entiers, dans une memoire alignee */
#define ALIGN 4096u
static int dev_read(int fd, uint64_t off, void *out, size_t n) {
  if (!(off % ALIGN) && !(n % ALIGN) && !((uintptr_t)out % ALIGN)) {
    for (size_t d = 0; d < n;) {
      ssize_t r = pread(fd, (char *)out + d, n - d, (off_t)(off + d));
      if (r <= 0) return -1;
      d += (size_t)r;
    }
    return 0;
  }
  uint64_t from = off / ALIGN * ALIGN;
  size_t skip = (size_t)(off - from), len = (skip + n + ALIGN - 1) / ALIGN * ALIGN, d = 0;
  void *b = NULL;
  if (posix_memalign(&b, ALIGN, len)) return -1;
  while (d < skip + n) {
    ssize_t r = pread(fd, (char *)b + d, len - d, (off_t)(from + d));
    if (r <= 0) break;
    d += (size_t)r;
  }
  int ok = d >= skip + n;
  if (ok) memcpy(out, (char *)b + skip, n);
  free(b);
  return ok ? 0 : -1;
}

/* en-tete d'un disque Wii : identifiant et nom. 0 si ce n'en est pas un */
static int disc_head(const uint8_t *h, Game *g) {
  if (be32(h + 0x18) != 0x5D1C9EA3) return 0;
  for (int i = 0; i < 6; i++) if (!isalnum(h[i])) return 0;
  memcpy(g->id, h, 6); g->id[6] = 0;
  g->disc = h[6] <= 4 ? h[6] : 0;
  size_t k = 0;
  for (int i = 0x20; i < 0x60 && h[i]; i++) if (h[i] >= 32 && h[i] < 127) g->title[k++] = (char)h[i];
  while (k && g->title[k - 1] == ' ') k--;
  g->title[k] = 0;
  if (!k) snprintf(g->title, sizeof g->title, "%s", g->id);
  return 1;
}

/* une partition WBFS */
typedef struct { uint64_t base, hd, ws; uint32_t per, info; } Part;

static int wbfs_open(int fd, uint64_t base, Part *p) {
  uint8_t h[12];
  if (dev_read(fd, base, h, sizeof h) || memcmp(h, "WBFS", 4) || h[8] < 9 || h[8] > 16 || h[9] < 15 || h[9] > 31) return -1;
  p->base = base; p->hd = 1ull << h[8]; p->ws = 1ull << h[9];
  p->per = (uint32_t)((143432ull * 2 * WII_SEC + p->ws - 1) / p->ws);
  p->info = (uint32_t)((0x100 + p->per * 2ull + p->hd - 1) / p->hd * p->hd);
  return 0;
}

/* partitions d'un disque : debuts, en octets (le disque entier aussi) */
static int partitions(int fd, uint64_t *at, int max) {
  uint8_t b[512];
  int n = 0;
  at[n++] = 0;
  if (dev_read(fd, 0, b, sizeof b) || b[510] != 0x55 || b[511] != 0xaa) return n;
  int gpt = 0;
  for (int i = 0; i < 4 && n < max; i++) {
    const uint8_t *e = b + 446 + 16 * i;
    if (e[4] == 0xee) gpt = 1;
    else if (e[4] && le32(e + 8)) at[n++] = le32(e + 8) * 512ull;
  }
  if (gpt) {
    uint8_t *t = malloc(128 * 128);
    if (t && !dev_read(fd, 1024, t, 128 * 128))
      for (int i = 0; i < 128 && n < max; i++) {
        uint64_t l = le32(t + i * 128 + 32) | (uint64_t)le32(t + i * 128 + 36) << 32;
        if (l) at[n++] = l * 512;
      }
    free(t);
  }
  return n;
}

/* parcourt les jeux des partitions WBFS ; f rend 1 pour s'arreter (le disque reste alors ouvert) */
static int each_wbfs(int (*f)(int fd, const Part *p, uint32_t slot, const Game *g, void *u), void *u) {
  for (int i = 0; i < NDEV; i++) {
    char dev[300];
    snprintf(dev, sizeof dev, WII_ROOT "/dev/da%d", i);
    int fd = open(dev, O_RDONLY);
    if (fd < 0) continue;
    uint64_t at[16];
    int n = partitions(fd, at, 16);
    for (int k = 0; k < n; k++) {
      Part p;
      if (wbfs_open(fd, at[k], &p)) continue;
      uint8_t *h = malloc(p.hd);
      if (h && !dev_read(fd, p.base, h, p.hd))
        for (uint32_t s = 0; s + 12 < p.hd; s++) {
          uint8_t d[0x100];
          Game g;
          if (!h[12 + s] || dev_read(fd, p.base + p.hd + (uint64_t)s * p.info, d, sizeof d) || !disc_head(d, &g)) continue;
          snprintf(g.path, sizeof g.path, "wbfs:%s%s%c", g.id, g.disc ? "-" : "", g.disc ? '1' + g.disc : 0);
          if (f(fd, &p, s, &g, u)) { free(h); return fd; }
        }
      free(h);
    }
    close(fd);
  }
  return -1;
}

/* ------------------------------------------------------------------ */
/* Liste des jeux                                                      */
/* ------------------------------------------------------------------ */
typedef struct { Game *g; int n; } List;

static void add(List *l, const Game *g) {
  for (int i = 0; i < l->n; i++) if (!strcmp(l->g[i].id, g->id) && l->g[i].disc == g->disc) return;   /* le premier trouve */
  if (l->n < NGAMES) l->g[l->n++] = *g;
}

static int add_raw(int fd, const Part *p, uint32_t slot, const Game *g, void *u) {
  (void)fd; (void)p; (void)slot;
  add(u, g);
  return 0;
}

/* fichier image : 1 si c'est un jeu Wii */
static int file_head(const char *path, Game *g) {
  uint8_t h[0x100];
  int fd = open(path, O_RDONLY), ok = 0;
  if (fd < 0) return 0;
  if (pread(fd, h, sizeof h, 0) == (ssize_t)sizeof h) {
    off_t at = 0;
    if (!memcmp(h, "WBFS", 4)) at = h[8] >= 9 && h[8] <= 16 ? (off_t)1 << h[8] : -1;
    else if (!memcmp(h, "CISO", 4)) at = 0x8000;
    else if (!memcmp(h, "RVZ\1", 4) || !memcmp(h, "WIA\1", 4)) { memmove(h, h + 0x58, 0x80); memset(h + 0x80, 0, 0x80); }
    if (at >= 0 && (!at || pread(fd, h, sizeof h, at) == (ssize_t)sizeof h)) ok = disc_head(h, g);
  }
  close(fd);
  return ok;
}

static void add_dir(List *l, const char *dir, int depth) {
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && l->n < NGAMES) {
    if (e->d_name[0] == '.' || e->d_name[0] == '$') continue;
    char p[512];
    if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p || strpbrk(p, "\r\n\t")) continue;
    static const char *const X[] = { ".wbfs", ".iso", ".rvz", ".wia", ".ciso" };
    const char *x = strrchr(e->d_name, '.');
    int img = 0;
    for (size_t i = 0; x && i < sizeof X / sizeof *X; i++) img |= !strcasecmp(x, X[i]);
    struct stat st;
    if ((!img && !depth) || stat(p, &st)) continue;
    if (S_ISDIR(st.st_mode)) { if (depth) add_dir(l, p, depth - 1); continue; }
    Game g;
    if (!img || st.st_size < 65536 || !file_head(p, &g)) continue;
    snprintf(g.path, sizeof g.path, "%s", p);
    add(l, &g);
  }
  closedir(d);
}

static const char *const HOME[] = { PORPOISE "/games", WII_ROOT "/data/games", WII_ROOT "/data/Wii", WII_ROOT "/data/wii",
                                    WII_ROOT "/data/roms", WII_ROOT "/data/iso" };
static const char *const DRV[] = { "usb0", "usb1", "usb2", "usb3", "usb4", "usb5", "usb6", "usb7", "ext0", "ext1" };
#define COUNT(a) (int)(sizeof (a) / sizeof *(a))

static void scan(void) {
  List l = { calloc(NGAMES, sizeof(Game)), 0 };
  if (!l.g) return;
  each_wbfs(add_raw, &l);
  int raw = l.n;
  char p[300];
  for (int i = 0; i < COUNT(HOME); i++) add_dir(&l, HOME[i], 3);
  for (int i = 0; i < COUNT(DRV); i++) {
    static const char *const SUB[] = { "", "/wbfs", "/games", "/Wii", "/wii", "/roms", "/iso" };
    for (int k = 0; k < COUNT(SUB); k++) {
      snprintf(p, sizeof p, WII_ROOT "/mnt/%s%s", DRV[i], SUB[k]);
      add_dir(&l, p, k ? 3 : 0);
    }
  }
  /* la liste n'est reecrite que si elle change : l'interface la surveille */
  size_t cap = (size_t)l.n * 700 + 1, k = 0;
  char *txt = malloc(cap), *old = calloc(1, cap + 1);
  if (txt && old) {
    txt[0] = 0;
    for (int i = 0; i < l.n; i++) {
      char part[4] = "";
      if (l.g[i].disc) snprintf(part, sizeof part, "-%d", l.g[i].disc + 1);
      k += (size_t)snprintf(txt + k, cap - k, "%s%s\t%s\t%s\n", l.g[i].id, part, l.g[i].title, l.g[i].path);
    }
    FILE *f = fopen(list_path, "r");
    size_t got = f ? fread(old, 1, cap, f) : 0;
    if (f) fclose(f);
    if (!f || got != k || memcmp(old, txt, k)) {
      char tmp[300];
      snprintf(tmp, sizeof tmp, "%s.tmp", list_path);
      if ((f = fopen(tmp, "w"))) {
        int bad = fwrite(txt, 1, k, f) != k;
        bad |= fclose(f) != 0;
        if (bad || rename(tmp, list_path)) remove(tmp);
      }
      say("jeux Wii : %d sur disque WBFS, %d en fichiers", raw, l.n - raw);
    }
  }
  free(txt); free(old); free(l.g);
}

/* disques presents et dossiers de jeux : change quand on en branche ou retire un */
static uint64_t drives_sig(void) {
  uint64_t s = 1469598103934665603ull;
  char p[300];
  struct stat st;
  for (int i = 0; i < NDEV + COUNT(DRV) + COUNT(HOME); i++) {
    if (i < NDEV) snprintf(p, sizeof p, WII_ROOT "/dev/da%d", i);
    else if (i < NDEV + COUNT(DRV)) snprintf(p, sizeof p, WII_ROOT "/mnt/%s", DRV[i - NDEV]);
    else snprintf(p, sizeof p, "%s", HOME[i - NDEV - COUNT(DRV)]);
    uint64_t v = stat(p, &st) ? 0 : (uint64_t)st.st_dev * 31 + (uint64_t)st.st_ino * 7 + 1 + (i < NDEV ? (uint64_t)st.st_ctime
                 : i >= NDEV + COUNT(DRV) ? (uint64_t)st.st_mtime : 0);
    s = (s ^ v) * 1099511628211ull;
  }
  return s;
}

static void *watch(void *u) {
  (void)u;
  uint64_t done = 0;
  for (;;) {
    uint64_t s = drives_sig();
    if (s != done) {
      if (done) { sleep(3); s = drives_sig(); }  /* le temps que la console l'ouvre */
      scan();
      done = s;
    }
    sleep(3);
  }
  return NULL;
}

void wii_start(const char *list, void (*log)(const char *fmt, ...)) {
  say = log;
  snprintf(list_path, sizeof list_path, "%s", list);
  pthread_t t;
  if (!pthread_create(&t, NULL, watch, NULL)) pthread_detach(t);
}

/* ------------------------------------------------------------------ */
/* Le jeu choisi, vu comme une image .iso                              */
/* ------------------------------------------------------------------ */
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static struct { int fd; Part p; uint16_t *map; uint64_t size; uint32_t gen; char name[160]; } cur = { .fd = -1 };

/* n octets a partir de off ; les blocs absents du disque sont des zeros */
static int game_read(uint64_t off, uint8_t *out, size_t n) {
  while (n) {
    uint64_t c = off / cur.p.ws, in = off % cur.p.ws;
    size_t k = cur.p.ws - in < n ? (size_t)(cur.p.ws - in) : n;
    uint32_t b = c < cur.p.per ? cur.map[c] : 0;
    if (!b) memset(out, 0, k);
    else if (dev_read(cur.fd, cur.p.base + b * cur.p.ws + in, out, k)) return -1;
    off += k; out += k; n -= k;
  }
  return 0;
}

static int pick(int fd, const Part *p, uint32_t slot, const Game *g, void *u) {
  if (strcmp(g->path, u)) return 0;
  uint16_t *map = malloc(p->per * 2u);
  if (!map || dev_read(fd, p->base + p->hd + (uint64_t)slot * p->info + 0x100, map, p->per * 2u)) { free(map); return 0; }
  uint64_t last = 0;
  for (uint32_t i = 0; i < p->per; i++) if ((map[i] = ntohs(map[i]))) last = (i + 1ull) * p->ws;
  cur.p = *p;
  cur.map = map;
  cur.size = last > SIZE_1 + p->ws ? SIZE_2 : SIZE_1;
  cur.gen++;
  snprintf(cur.name, sizeof cur.name, "%s%s.iso", g->id, g->disc ? g->path + 11 : "");
  return 1;
}

/* ------------------------------------------------------------------ */
/* Partage NFS 3 en lecture seule, pour la console elle-meme           */
/* ------------------------------------------------------------------ */
#define READ_MAX (1u << 20)
typedef struct { uint8_t *b; size_t n; } Out;
typedef struct { const uint8_t *p, *end; int bad; } In;

static void o32(Out *o, uint32_t v) { v = htonl(v); memcpy(o->b + o->n, &v, 4); o->n += 4; }
static void o64(Out *o, uint64_t v) { o32(o, (uint32_t)(v >> 32)); o32(o, (uint32_t)v); }
static void obytes(Out *o, const void *d, uint32_t n) {
  o32(o, n);
  memcpy(o->b + o->n, d, n); o->n += n;
  while (n++ % 4) o->b[o->n++] = 0;
}
static uint32_t i32(In *i) {
  if (i->end - i->p < 4) { i->bad = 1; return 0; }
  uint32_t v = be32(i->p); i->p += 4; return v;
}
static uint64_t i64(In *i) { uint64_t h = i32(i); return h << 32 | i32(i); }
static const uint8_t *ibytes(In *i, uint32_t *n) {
  *n = i32(i);
  uint64_t pad = (*n + 3ull) & ~3ull;
  if (i->bad || (uint64_t)(i->end - i->p) < pad) { i->bad = 1; *n = 0; return i->p; }
  const uint8_t *r = i->p; i->p += pad; return r;
}

/* 0 : le dossier, 1 : le jeu, -1 : inconnu (partie precedente) */
static int in_fh(In *i) {
  uint32_t n;
  const uint8_t *b = ibytes(i, &n);
  if (n != 8 || memcmp(b, "L5W", 3)) return -1;
  return b[3] == 0 ? 0 : cur.fd >= 0 && be32(b + 4) == cur.gen ? 1 : -1;
}
static void o_fh(Out *o, int file) {
  uint8_t b[8] = { 'L', '5', 'W', (uint8_t)file };
  uint32_t g = file ? htonl(cur.gen) : 0;
  memcpy(b + 4, &g, 4);
  obytes(o, b, 8);
}
static void o_attr(Out *o, int file) {
  uint64_t size = file ? cur.size : 512;
  o32(o, file ? 1 : 2); o32(o, file ? 0444 : 0555); o32(o, file ? 1 : 2); o32(o, 0); o32(o, 0);
  o64(o, size); o64(o, size); o64(o, 0); o64(o, 0x4c35); o64(o, file ? 100 + cur.gen : 2);
  for (int i = 0; i < 3; i++) { o32(o, 1600000000); o32(o, 0); }
}
static void o_post(Out *o, int file) { o32(o, 1); o_attr(o, file); }

enum { NFS_OK = 0, NFS_NOENT = 2, NFS_IO = 5, NFS_NOTDIR = 20, NFS_ISDIR = 21, NFS_ROFS = 30, NFS_STALE = 70 };

/* une demande NFS. rend 0, ou 1 si elle n'existe pas */
static int nfs(uint32_t proc, In *in, Out *o) {
  if (!proc) return 0;
  if (proc > 21) return 1;
  int f = in_fh(in);
  if (in->bad || f < 0) {
    o32(o, NFS_STALE);
    if (proc != 1) o32(o, 0);
    if (proc == 2 || (proc >= 7 && proc <= 15) || proc == 21) o32(o, 0);
    return 0;
  }
  switch (proc) {
  case 1: o32(o, NFS_OK); o_attr(o, f); return 0;
  case 3: {
    uint32_t n;
    const char *s = (const char *)ibytes(in, &n);
    int dot = (n == 1 && s[0] == '.') || (n == 2 && !memcmp(s, "..", 2)), hit = n == strlen(cur.name) && !memcmp(s, cur.name, n);
    if (f || (!dot && (!hit || cur.fd < 0))) { o32(o, f ? NFS_NOTDIR : NFS_NOENT); o_post(o, f); return 0; }
    o32(o, NFS_OK); o_fh(o, !dot); o_post(o, !dot); o_post(o, 0);
    return 0;
  }
  case 4: { uint32_t m = i32(in); o32(o, NFS_OK); o_post(o, f); o32(o, m & (f ? 0x21 : 0x23)); return 0; }
  case 6: {
    uint64_t off = i64(in);
    uint32_t n = i32(in);
    if (!f) { o32(o, NFS_ISDIR); o_post(o, 0); return 0; }
    if (n > READ_MAX) n = READ_MAX;
    if (off >= cur.size) n = 0;
    else if (n > cur.size - off) n = (uint32_t)(cur.size - off);
    size_t back = o->n;
    o32(o, NFS_OK); o_post(o, 1); o32(o, n); o32(o, off + n >= cur.size); o32(o, n);
    if (game_read(off, o->b + o->n, n)) {        /* disque retire */
      static time_t told;
      if (time(NULL) - told > 30) { told = time(NULL); say("jeu Wii : lecture impossible a %llu (disque retire ?)", (unsigned long long)off); }
      o->n = back; o32(o, NFS_IO); o_post(o, 1);
      return 0;
    }
    o->n += n;
    while (n++ % 4) o->b[o->n++] = 0;
    return 0;
  }
  case 16: case 17: {
    if (f) { o32(o, NFS_NOTDIR); o_post(o, 1); return 0; }
    uint64_t from = i64(in);
    o32(o, NFS_OK); o_post(o, 0); o64(o, 0);
    if (!from && cur.fd >= 0) {
      o32(o, 1); o64(o, 100 + cur.gen); obytes(o, cur.name, (uint32_t)strlen(cur.name)); o64(o, 1);
      if (proc == 17) { o_post(o, 1); o32(o, 1); o_fh(o, 1); }
    }
    o32(o, 0); o32(o, 1);
    return 0;
  }
  case 18: o32(o, NFS_OK); o_post(o, f); o64(o, SIZE_2); for (int i = 0; i < 5; i++) o64(o, 0); o32(o, 0); return 0;
  case 19:
    o32(o, NFS_OK); o_post(o, f);
    o32(o, READ_MAX); o32(o, READ_MAX); o32(o, 4096); o32(o, 4096); o32(o, 4096); o32(o, 4096); o32(o, 4096);
    o64(o, 1ull << 62); o32(o, 0); o32(o, 1); o32(o, 0x18);
    return 0;
  case 20: o32(o, NFS_OK); o_post(o, f); o32(o, 1); o32(o, 255); o32(o, 1); o32(o, 1); o32(o, 0); o32(o, 1); return 0;
  case 5: o32(o, 22); o_post(o, f); return 0;    /* pas un lien */
  default: o32(o, NFS_ROFS); o32(o, 0); o32(o, 0); if (proc == 14 || proc == 15) { o32(o, 0); o32(o, 0); } return 0;   /* ecriture : refusee */
  }
}

static void call(In *in, Out *o) {
  uint32_t n, xid = i32(in), type = i32(in);
  o32(o, xid); o32(o, 1);
  if (type || i32(in) != 2) { o32(o, 1); o32(o, 0); o32(o, 2); o32(o, 2); return; }
  uint32_t prog = i32(in), vers = i32(in), proc = i32(in);
  i32(in); ibytes(in, &n); i32(in); ibytes(in, &n);   /* identite : sans objet, tout est en lecture seule */
  o32(o, 0); o32(o, 0); o32(o, 0);
  size_t at = o->n;
  o32(o, 0);
  uint32_t want = prog == 100000 ? 2 : prog == 100003 || prog == 100005 ? 3 : 0, err = 0;
  if (!want) err = 1;
  else if (vers != want) err = 2;
  else if (prog == 100000) {                     /* annuaire : tout est sur le port 2049 */
    if (proc == 3) { uint32_t p = i32(in); o32(o, p == 100003 || p == 100005 || p == 100000 ? 2049 : 0); }
    else if (proc) err = 3;
  } else if (prog == 100005) {                   /* montage */
    if (proc == 1) { o32(o, 0); o_fh(o, 0); o32(o, 1); o32(o, 1); }
    else if (proc == 5) { o32(o, 1); obytes(o, "/wii", 4); o32(o, 0); o32(o, 0); }
    else if (proc == 2) o32(o, 0);
    else if (proc > 5) err = 3;
  } else {
    pthread_mutex_lock(&mx);
    if (nfs(proc, in, o)) err = 3;
    pthread_mutex_unlock(&mx);
  }
  if (err) { o->n = at; o32(o, err); if (err == 2) { o32(o, want); o32(o, want); } }
}

static int all(int fd, void *b, size_t n, int out) {
  for (size_t d = 0; d < n;) {
    ssize_t r = out ? send(fd, (char *)b + d, n - d, MSG_NOSIGNAL) : recv(fd, (char *)b + d, n - d, 0);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) return -1;
    d += (size_t)r;
  }
  return 0;
}

static void *client(void *u) {
  int fd = (int)(intptr_t)u, one = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  uint8_t *in = malloc(65536), *out = malloc(READ_MAX + 4096);
  while (in && out) {
    uint32_t len = 0, h;
    int bad = 0, last = 0;
    while (!last && !bad) {                      /* une demande peut arriver en morceaux */
      bad = all(fd, &h, 4, 0);
      if (bad) break;
      h = ntohl(h);
      last = h >> 31; h &= 0x7fffffff;
      if (h > 65536 - len || all(fd, in + len, h, 0)) bad = 1;
      else len += h;
    }
    if (bad) break;
    In i = { in, in + len, 0 };
    Out o = { out, 4 };
    call(&i, &o);
    h = htonl(0x80000000u | (uint32_t)(o.n - 4));
    memcpy(out, &h, 4);
    if (all(fd, out, o.n, 1)) break;
  }
  free(in); free(out);
  close(fd);
  return NULL;
}

static void *server(void *u) {
  int s = (int)(intptr_t)u;
  for (;;) {
    int c = accept(s, NULL, NULL);
    if (c < 0) { if (errno == EBADF || errno == EINVAL) break; usleep(100 * 1000); continue; }
    pthread_t t;
    if (pthread_create(&t, NULL, client, (void *)(intptr_t)c)) close(c);
    else pthread_detach(t);
  }
  return NULL;
}

static int listen_on(int port) {
  int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
  if (s < 0) return -1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);    /* la console seulement */
  pthread_t t;
  if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 8) || pthread_create(&t, NULL, server, (void *)(intptr_t)s)) {
    say("jeu Wii : port %d indisponible (%d)", port, errno);
    close(s);
    return -1;
  }
  pthread_detach(t);
  return 0;
}

/* ------------------------------------------------------------------ */
/* Partages de l'emulateur : une ligne a nous, le temps de la partie   */
/* ------------------------------------------------------------------ */
static int set_share(int on) {
  char dir[512] = PORPOISE, where[512] = "", file[600], tmp[620];
  FILE *f = fopen(PORPOISE "/location.txt", "r");   /* dossier deplace sur un autre disque */
  if (f) {
    if (fgets(where, sizeof where, f)) where[strcspn(where, "\r\n")] = 0;
    fclose(f);
    if (where[0] == '/' && !access(where, W_OK)) snprintf(dir, sizeof dir, "%s", where);
  }
  snprintf(file, sizeof file, "%s/network-shares.txt", dir);
  snprintf(tmp, sizeof tmp, "%s.l5", file);
  FILE *in = fopen(file, "r");
  if (!in && !on) return 0;
  if (!in && errno != ENOENT) return -1;         /* illisible : on n'y touche pas */
  static char line[8192];
  int keep = 0, ours = 0;
  if (in) {
    while (fgets(line, sizeof line, in)) {
      if (!strncmp(line, SHARE_NAME "\t127.0.0.1\t", strlen(SHARE_NAME) + 11)) ours = 1;
      else if (line[0] != '#' && line[0] != '\n') keep++;
    }
    if (!on && !ours) { fclose(in); return 0; }
    if (!on && !keep) { fclose(in); return remove(file); }
    rewind(in);
  } else if (on) mkdir(dir, 0777);
  FILE *out = fopen(tmp, "w");
  if (!out) { if (in) fclose(in); return -1; }
  int nl = 1;
  while (in && fgets(line, sizeof line, in)) {
    if (!strncmp(line, SHARE_NAME "\t127.0.0.1\t", strlen(SHARE_NAME) + 11)) continue;
    fputs(line, out);
    nl = line[strlen(line) - 1] == '\n';
  }
  if (in) fclose(in);
  if (on) fprintf(out, "%s%s", nl ? "" : "\n", SHARE_LINE);
  int bad = ferror(out);
  bad |= fclose(out) != 0;
  if (bad || rename(tmp, file)) { remove(tmp); return -1; }
  chmod(file, 0666);
  return 0;
}

int wii_serve(const char *path, char *out, unsigned long n) {
  static int up;
  wii_unserve();
  pthread_mutex_lock(&mx);
  cur.fd = each_wbfs(pick, (void *)(uintptr_t)path);
  int ok = cur.fd >= 0;
  snprintf(out, n, "/net/" SHARE_NAME "/%s", cur.name);
  if (ok) say("jeu Wii : %s lu directement sur le disque WBFS (%llu Mo)", cur.name, (unsigned long long)(cur.size >> 20));
  pthread_mutex_unlock(&mx);
  if (!ok) { say("jeu Wii : %s introuvable (disque absent ?)", path); return -1; }
  if (!up) up = !listen_on(2049) && !listen_on(111);
  if (!up || set_share(1)) { say("jeu Wii : partage impossible"); wii_unserve(); return -1; }
  return 0;
}

void wii_unserve(void) {
  if (set_share(0)) { if (say) say("jeu Wii : partage non retire des reglages de l'emulateur"); }
  pthread_mutex_lock(&mx);
  if (cur.fd >= 0) close(cur.fd);
  cur.fd = -1;
  free(cur.map); cur.map = NULL;
  pthread_mutex_unlock(&mx);
}
