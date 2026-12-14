/*
 * Launcher5 - version d'un launcher5.elf, lue dans le fichier.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#pragma once
#include <stddef.h>

/* a < b : negatif ; a == b : 0 ; a > b : positif (« 2.5.9 » < « 2.5.18 ») */
int relais_vercmp(const char *a, const char *b);

/* 0 si d contient bien Launcher5 (toutes versions), ver recoit alors son numero */
int relais_version(const unsigned char *d, size_t len, char *ver, size_t n);
