/*
 * Launcher5 - reserve sur le compteur d'utilisation du dossier racine.
 *
 * Launcher5 (c) 2026 cedsaill
 */
#pragma once

/* 0 : reserve ajoutee (avant et apres : valeurs du compteur) ; 1 : deja en place ; -1 : rien fait */
int racine_reserve(int *avant, int *apres);
