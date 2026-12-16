/*
 * Launcher5 - reserve sur le compteur d'utilisation du dossier racine.
 *
 * L'interface recoit la vraie racine du disque a la place de son espace isole. Le pointeur
 * est ecrit sans que le systeme le compte : a chaque fermeture de l'interface, il rend une
 * reference qui n'a jamais ete prise, et le compteur de la racine descend d'une unite. Au
 * bout du compte la console plante en s'eteignant. On ajoute donc une reserve, une seule
 * fois par allumage, avant d'ouvrir l'interface.
 *
 * La place du compteur est reconnue en ouvrant puis fermant la racine plusieurs fois (elle
 * change selon la version du systeme). Au moindre doute, rien n'est ecrit.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#include <fcntl.h>
#include <stdint.h>
#include <unistd.h>
#include <ps5/kernel.h>

#include "racine.h"

#define TAILLE   512
#define OUVERTS  24
#define MARGE    6                               /* autres programmes au meme moment */
#define RESERVE  1024

static int lire(intptr_t a, int *v) { return kernel_copyout(a, v, sizeof *v) ? -1 : 0; }

/* valeur au repos : la plus basse de 50 lectures */
static int repos(intptr_t a) {
  int bas = -1;
  for (int i = 0; i < 50; i++) {
    int v;
    if (lire(a, &v)) return -1;
    if (bas < 0 || v < bas) bas = v;
    usleep(1000);
  }
  return bas;
}

int racine_reserve(int *avant, int *apres) {
  intptr_t racine = kernel_get_root_vnode();
  int a[TAILLE / 4], b[TAILLE / 4], c[TAILLE / 4], fd[OUVERTS];
  char bon[TAILLE / 4];
  *avant = *apres = -1;
  if (!racine) return -1;
  for (int i = 0; i < TAILLE / 4; i++) bon[i] = 1;
  for (int t = 0; t < 3; t++) {
    int n = 0;
    if (kernel_copyout(racine, a, sizeof a)) return -1;
    for (int i = 0; i < OUVERTS; i++) if ((fd[i] = open("/", O_RDONLY | O_DIRECTORY)) >= 0) n++;
    int e = kernel_copyout(racine, b, sizeof b);
    for (int i = 0; i < OUVERTS; i++) if (fd[i] >= 0) close(fd[i]);
    if (e || n != OUVERTS || kernel_copyout(racine, c, sizeof c)) return -1;
    for (int i = 0; i < TAILLE / 4; i++) {
      int64_t plus = (int64_t)b[i] - a[i], moins = (int64_t)b[i] - c[i];
      if (plus < n - MARGE || plus > n + MARGE || moins < n - MARGE || moins > n + MARGE) bon[i] = 0;
    }
  }
  /* exactement deux compteurs voisins : maintien, puis utilisation */
  int k = -1, nb = 0;
  for (int i = 0; i < TAILLE / 4; i++) if (bon[i]) { if (k < 0) k = i; nb++; }
  if (nb != 2 || !bon[k + 1]) return -1;
  intptr_t m = racine + k * 4, u = m + 4;
  int rm = repos(m), ru = repos(u);
  if (ru < 2 || rm < ru || rm > 100000) return -1;
  *avant = *apres = ru;
  if (ru >= RESERVE) return 1;                   /* deja fait depuis l'allumage */
  int v;
  if (lire(m, &v)) return -1;
  v += RESERVE;
  if (kernel_copyin(&v, m, sizeof v)) return -1;
  if (lire(u, &v)) return -1;                    /* le maintien seul est plus haut : sans effet */
  v += RESERVE;
  if (kernel_copyin(&v, u, sizeof v)) return -1;
  *apres = repos(u);
  return 0;
}
