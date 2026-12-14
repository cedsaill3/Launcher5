/* Launcher5 - jeux Wii : disques durs WBFS et fichiers .wbfs - (c) 2026 cedsaill */
#ifndef L5_WII_H
#define L5_WII_H

/* cherche les jeux des maintenant, puis a chaque disque branche ou retire ; la liste est
   ecrite dans list (« identifiant <tab> nom <tab> chemin » par ligne) */
void wii_start(const char *list, void (*log)(const char *fmt, ...));

/* jeu d'une partition WBFS (chemin « wbfs:RMGP01 ») : le rend lisible par l'emulateur, sans
   copie. out : chemin a lui donner. 0 : pret, -1 : disque absent ou service indisponible */
int wii_serve(const char *path, char *out, unsigned long n);

/* enleve ce que wii_serve a ajoute aux reglages de l'emulateur */
void wii_unserve(void);

#endif
