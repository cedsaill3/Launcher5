/*
 * Launcher5 - version d'un launcher5.elf, lue dans le fichier.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#include "relais.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* debut du message de demarrage du bootstrap, present dans toutes les versions, suivi du numero */
static const char MARK[] = "--- demarrage --- Launcher5 v";

int relais_vercmp(const char *a, const char *b) {
  for (;;) {
    char *ea, *eb;
    long x = strtol(a, &ea, 10), y = strtol(b, &eb, 10);
    if (x != y) return x < y ? -1 : 1;
    a = *ea == '.' ? ea + 1 : "";
    b = *eb == '.' ? eb + 1 : "";
    if (!*a && !*b) return 0;
  }
}

int relais_version(const unsigned char *d, size_t len, char *ver, size_t n) {
  const unsigned char *p = d, *end = d + len;
  const size_t ml = sizeof MARK - 1;
  if (len < ml || memcmp(d, "\x7f" "ELF", 4)) return -1;
  while ((size_t)(end - p) > ml && (p = memchr(p, MARK[0], (size_t)(end - p) - ml))) {
    if (memcmp(p, MARK, ml)) { p++; continue; }
    p += ml;
    size_t k = 0;
    while (p + k < end && k + 1 < n && (isdigit(p[k]) || p[k] == '.')) k++;
    if (k && isdigit(p[0])) { memcpy(ver, p, k); ver[k] = 0; return 0; }
  }
  return -1;
}
