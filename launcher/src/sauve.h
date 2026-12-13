/*
 * Launcher5 - sauvegarde et restauration des reglages sur un disque USB.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#pragma once
#include <stddef.h>

#define SAUVE_DIR  "Launcher5-sauvegarde"
#define SAUVE_LIST "contenu.txt"                 /* date, version, puis « empreinte taille chemin » */

typedef void (*SauveProg)(long long done, long long total, int files, const char *file);

/* 0 : termine. Sinon *err recoit la raison (texte francais, a traduire).
   data : dossier du launcher ; disk : racine du disque ; *skipped : fichiers au nom refuse par le disque. */
int sauve_backup(const char *data, const char *disk, const char *version, SauveProg prog, int *skipped, const char **err);
int sauve_restore(const char *data, const char *disk, SauveProg prog, const char **err);

/* sauvegarde presente sur ce disque ? 0 si oui (date en secondes, version) */
int sauve_info(const char *disk, long long *when, char *version, size_t n);
