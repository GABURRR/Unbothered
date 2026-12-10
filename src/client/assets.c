/**
 * @file assets.c
 * @brief Recherche des fichiers de ressources (voir assets.h).
 */
#include "assets.h"

#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>

static int file_exists(const char *p) {
    FILE *f = fopen(p, "rb");
    if (f) {
        fclose(f);
        return 1;
    }
    return 0;
}

const char *asset_path(const char *rel, char *out, size_t out_max) {
    if (file_exists(rel)) {
        snprintf(out, out_max, "%s", rel);
        return out;
    }
#ifdef __EMSCRIPTEN__
    /* Emscripten : le cwd virtuel est "/", preload-file place les assets en /assets */
    if (rel[0] != '/') {
        char abs[512];
        snprintf(abs, sizeof abs, "/%s", rel);
        if (file_exists(abs)) {
            snprintf(out, out_max, "%s", abs);
            return out;
        }
    }
#endif
    /* Natif : dossier de l'exécutable + ../../ (build-native/Debug -> racine).
     * SDL_GetBasePath() renvoie une chaîne possédée par SDL : à ne pas libérer. */
    const char *base = SDL_GetBasePath();
    if (base) {
        char p[512];
        snprintf(p, sizeof p, "%s../../%s", base, rel);
        if (file_exists(p)) {
            snprintf(out, out_max, "%s", p);
            return out;
        }
    }
    return NULL;
}
