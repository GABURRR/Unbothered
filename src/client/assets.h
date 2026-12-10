#ifndef ASSETS_H
#define ASSETS_H

#include <stddef.h>

/* Résout un chemin relatif d'asset ("assets/images/gem.bmp") :
 * - web (Emscripten --preload-file) : "assets/..." fonctionne directement
 * - natif : essaie le cwd, puis <dossier de l'exe>/../../assets/...
 * Retourne out (rempli) si trouvé, sinon NULL. */
const char *asset_path(const char *rel, char *out, size_t out_max);

#endif
