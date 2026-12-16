/*
 * Launcher5 - lien avec Payload Manager (port 8084 de la console).
 *
 * Launcher5 (c) 2026 cedsaill
 */
#include "pldmgr.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <jansson.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define MAX_REPLY (8u << 20)

void plat_log(const char *fmt, ...);             /* journal : interface ou bootstrap */

/* une demande, une reponse. Code HTTP (0 : pas de reponse) ; *js : objet JSON ou NULL */
static int ask(const char *method, const char *path, const char *body, int secs, json_t **js) {
  if (js) *js = NULL;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return 0;
  const char *pt = getenv("L5_PM_PORT");         /* essais sur PC */
  struct timeval tv = { .tv_sec = secs };
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  struct sockaddr_in a = { 0 };
  a.sin_family = AF_INET;
  a.sin_port = htons((unsigned short)(pt ? atoi(pt) : 8084));
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); return 0; }
  char q[2048];
  int n = snprintf(q, sizeof q, "%s %s HTTP/1.1\r\nHost: 127.0.0.1:8084\r\nX-PLDMGR-Request: 1\r\n%s"
                   "Content-Length: %zu\r\nConnection: close\r\n\r\n%s", method, path,
                   body ? "Content-Type: application/json\r\n" : "", body ? strlen(body) : 0, body ? body : "");
  int ok = n > 0 && (size_t)n < sizeof q;
  for (int o = 0; ok && o < n;) {
    ssize_t w = send(fd, q + o, (size_t)(n - o), 0);
    if (w <= 0) ok = 0; else o += (int)w;
  }
  char *r = NULL;
  size_t len = 0, cap = 0;
  while (ok && len < MAX_REPLY) {
    if (cap - len < 16385) {
      char *t = realloc(r, cap += 65536);
      if (!t) { ok = 0; break; }
      r = t;
    }
    ssize_t g = recv(fd, r + len, 16384, 0);
    if (g < 0) ok = 0;
    if (g <= 0) break;
    len += (size_t)g;
  }
  close(fd);
  int code = 0;
  if (ok && r) {
    r[len] = 0;
    if (sscanf(r, "HTTP/1.%*d %d", &code) != 1) code = 0;
    char *b = strstr(r, "\r\n\r\n");
    if (b && js) *js = json_loads(b + 4, 0, NULL);
  }
  free(r);
  return code;
}

static void url_enc(const char *s, char *out, size_t n) {
  size_t k = 0;
  for (; *s && k + 4 < n; s++) {
    if (isalnum((unsigned char)*s) || strchr("-_.~", *s)) out[k++] = *s;
    else k += (size_t)snprintf(out + k, n - k, "%%%02X", (unsigned char)*s);
  }
  out[k] = 0;
}

static const char *str(json_t *o, const char *k) {
  const char *s = json_string_value(json_object_get(o, k));
  return s ? s : "";
}

void pm_look(PmInfo *p) {
  memset(p, 0, sizeof *p);
  json_t *j = NULL, *it;
  size_t i;
  /* « enabled » : l'utilisateur peut interdire ces demandes dans Payload Manager */
  int ok = ask("GET", "/api/v1/info", NULL, 5, &j) == 200 && json_is_true(json_object_get(j, "enabled"));
  json_decref(j);
  if (!ok) return;
  ok = ask("GET", "/list_payloads", NULL, 15, &j) == 200 && json_is_array(json_object_get(j, "items"));
  if (ok) p->state = PM_LIBRE;
  json_array_foreach(json_object_get(j, "items"), i, it) {
    const char *slot = str(it, "slot"), *file = str(it, "filename"), *v = str(it, "version");
    size_t fl = strlen(file);
    if (!*slot || strlen(slot) >= sizeof p->slot) continue;
    if (!strcmp(str(it, "kind"), "repo") && !strcmp(str(it, "id"), "launcher5")) {
      if (p->state == PM_RELIE && strcmp(str(it, "source_url"), PM_SOURCE)) continue;   /* notre source d'abord */
      p->state = PM_RELIE;
      snprintf(p->slot, sizeof p->slot, "%s", slot);
      snprintf(p->ver, sizeof p->ver, "%s", *v == 'v' ? v + 1 : v);
    } else if (p->state == PM_LIBRE && !p->slot[0] && !strcmp(str(it, "kind"), "local") && fl > 12 &&
               !strncasecmp(file, "launcher5", 9) && !strcasecmp(file + fl - 4, ".elf"))
      snprintf(p->slot, sizeof p->slot, "%s", slot);
  }
  json_decref(j);
}

/* sa copie en fin de liste de demarrage (apres kstuff et les autres), si elle n'y est pas.
   1 : ajoutee, 0 : deja dedans, -1 : impossible */
static int pm_autostart(void) {
  json_t *j = NULL, *it;
  size_t i;
  char slot[200] = "";
  if (ask("GET", "/list_payloads", NULL, 15, &j) != 200) { json_decref(j); return -1; }
  json_array_foreach(json_object_get(j, "items"), i, it)
    if (!*slot && !strcmp(str(it, "kind"), "repo") && !strcmp(str(it, "id"), "launcher5"))
      snprintf(slot, sizeof slot, "%s", str(it, "slot"));
  json_decref(j);
  if (!*slot || ask("GET", "/get_config", NULL, 15, &j) != 200) { json_decref(j); return -1; }
  const char *cur = str(j, "AUTOLOAD_LIST");
  size_t sl = strlen(slot);
  int in = 0;
  for (const char *p = cur; *p; ) {              /* entree exacte, separee par des virgules */
    const char *e = strchr(p, ',');
    size_t l = e ? (size_t)(e - p) : strlen(p);
    if (l == sl && !strncmp(p, slot, sl)) in = 1;
    p += l + (e != NULL);
  }
  char list[4096];
  snprintf(list, sizeof list, "%s%s%s", cur, *cur ? "," : "", slot);
  json_decref(j);
  if (in) return 0;
  json_t *b = json_pack("{s:s}", "AUTOLOAD_LIST", list);
  char *body = b ? json_dumps(b, JSON_COMPACT) : NULL;
  int code = body ? ask("POST", "/set_config", body, 15, NULL) : 0;
  free(body);
  json_decref(b);
  plat_log("Payload Manager : %s ajoutee au demarrage (%d)", slot, code);
  return code == 200 ? 1 : -1;
}

const char *pm_link(const char *old_slot, int autostart) {
  static const char REFUSE[] = "Payload Manager n'a pas accepté la demande";
  char src[400], slot[500], path[1200];
  json_t *j = NULL, *it;
  size_t i;
  url_enc(PM_SOURCE, src, sizeof src);
  url_enc(old_slot, slot, sizeof slot);
  /* 1) la source, si elle n'y est pas deja */
  if (ask("GET", "/sources_list", NULL, 15, &j) != 200) { json_decref(j); return REFUSE; }
  int have = 0;
  json_array_foreach(json_object_get(j, "sources"), i, it) have |= !strcmp(str(it, "url"), PM_SOURCE);
  json_decref(j);
  if (!have) {
    snprintf(path, sizeof path, "/sources_add?url=%s", src);
    int code = ask("POST", path, NULL, 60, &j);
    if (code != 200) plat_log("Payload Manager : source refusee (%d %s)", code, str(j, "message"));
    json_decref(j);
    if (code != 200) return REFUSE;
  }
  /* 2) sans « plusieurs sources », il ne montre ni l'icone ni les mises a jour de la notre */
  if (ask("POST", "/set_config", "{\"MULTI_SOURCES_ENABLED\":true}", 15, NULL) != 200)
    plat_log("Payload Manager : option « plusieurs sources » non activee");
  /* 3) l'installation : il telecharge, verifie l'empreinte, puis retire l'ancienne copie */
  int n = snprintf(path, sizeof path, "/repository_install?id=launcher5&source_url=%s", src);
  if (*slot) snprintf(path + n, sizeof path - (size_t)n, "&mode=replace&replace_slot=%s", slot);
  int code = ask("POST", path, NULL, 900, &j);
  int ok = code == 200 && json_is_true(json_object_get(j, "ok"));
  plat_log("Payload Manager : installation %s (%d %s%s)", ok ? "reussie" : "refusee", code, str(j, "version"), str(j, "message"));
  json_decref(j);
  if (!ok) return "Payload Manager n'a pas pu télécharger Launcher5";
  /* 4) au demarrage de la console, comme annonce dans la question */
  if (autostart && pm_autostart() < 0) return "Launcher5 est dans Payload Manager, mais pas dans son démarrage";
  return NULL;
}

int pm_update(const char *slot) {
  char s[500], path[600];
  json_t *j = NULL, *it;
  size_t i;
  int todo = 0;
  if (ask("GET", "/api/v1/status?id=launcher5&refresh=1", NULL, 120, &j) != 200) { json_decref(j); return -1; }
  json_array_foreach(json_object_get(j, "slots"), i, it)
    if (!strcmp(str(it, "slot"), slot)) todo = json_is_true(json_object_get(it, "update_available"));
  json_decref(j);
  if (!todo) return 0;
  url_enc(slot, s, sizeof s);
  snprintf(path, sizeof path, "/api/v1/update?slot=%s", s);
  int code = ask("POST", path, NULL, 900, &j);
  int ok = code == 200 && json_is_true(json_object_get(j, "updated"));
  plat_log("Payload Manager : mise a jour de sa copie %s (%d %s%s)", ok ? "faite" : "refusee", code, str(j, "version"), str(j, "message"));
  json_decref(j);
  return ok ? 1 : -1;
}

/* Desinstallation : Launcher5 retire tout ce qu'il a mis dans Payload Manager, par ses propres
   demandes (celles de sa page) : ses copies (avec leur ligne de demarrage et leurs favoris), sa
   source, puis l'option « plusieurs sources » s'il ne reste aucune autre source ajoutee.
   Nombre de choses retirees, -1 si Payload Manager ne repond pas. */
int pm_unlink(void) {
  json_t *j = NULL, *it;
  size_t i;
  char s[500], path[600];
  int n = 0, others = 0, idx = -1;
  if (ask("GET", "/list_payloads", NULL, 15, &j) != 200) { json_decref(j); return -1; }
  json_array_foreach(json_object_get(j, "items"), i, it) {
    const char *slot = str(it, "slot"), *file = str(it, "filename");
    size_t fl = strlen(file);
    int ours = (!strcmp(str(it, "kind"), "repo") && !strcmp(str(it, "id"), "launcher5")) ||
               (!strcmp(str(it, "kind"), "local") && fl > 12 && !strncasecmp(file, "launcher5", 9) && !strcasecmp(file + fl - 4, ".elf"));
    if (!ours || !*slot) continue;
    url_enc(slot, s, sizeof s);
    snprintf(path, sizeof path, "/manage:delete?slot=%s", s);
    int code = ask("POST", path, NULL, 30, NULL);
    plat_log("Payload Manager : copie %s retiree (%d)", slot, code);
    n += code == 200;
  }
  json_decref(j);
  if (ask("GET", "/sources_list", NULL, 15, &j) == 200)
    json_array_foreach(json_object_get(j, "sources"), i, it) {
      if (!strcmp(str(it, "url"), PM_SOURCE)) { if (idx < 0) idx = (int)i; }
      else if (json_is_true(json_object_get(it, "removable"))) others++;
    }
  json_decref(j);
  if (idx > 0) {
    snprintf(path, sizeof path, "/sources_remove?index=%d", idx);
    int code = ask("POST", path, NULL, 30, NULL);
    plat_log("Payload Manager : source retiree (%d)", code);
    n += code == 200;
    if (code == 200 && !others && ask("POST", "/set_config", "{\"MULTI_SOURCES_ENABLED\":false}", 15, NULL) == 200)
      plat_log("Payload Manager : option « plusieurs sources » remise comme avant");
  }
  return n;
}
