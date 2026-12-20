/*
 * Launcher5 - lien avec Payload Manager (port 8084 de la console).
 *
 * Launcher5 ne touche jamais aux fichiers de Payload Manager : il lui demande d'ajouter sa
 * source, d'installer Launcher5 depuis cette source, et s'il existe une nouvelle version.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#pragma once
#include <stddef.h>

#define PM_SOURCE "https://raw.githubusercontent.com/cedsaill3/Launcher5/main/pldmgr/payloads.json"

enum { PM_ABSENT, PM_LIBRE, PM_RELIE };          /* ne repond pas ; pas encore relie ; installe depuis une source */

typedef struct {
  int state;
  char slot[160];                                /* relie : sa copie ; libre : copie ajoutee a la main ("" : aucune) */
  char ver[40];                                  /* relie : version rangee, sans « v » */
} PmInfo;

void pm_look(PmInfo *p);

/* ajoute la source, active « plusieurs sources », installe Launcher5 a la place de old_slot
   ("" : rien a remplacer) et, si autostart, le met en fin de liste de demarrage. Long (telechargement). NULL si tout va bien, sinon le message. */
const char *pm_link(const char *old_slot, int autostart);

/* Launcher5 dans Payload Manager : 2 nouvelle version (latest), 1 a jour, 0 absent, -1 pas de reponse */
int pm_check(char *latest, size_t n);

/* desinstallation : retire de Payload Manager les copies de Launcher5, leur ligne de demarrage
   et sa source. Nombre de choses retirees, -1 si Payload Manager ne repond pas. */
int pm_unlink(void);
