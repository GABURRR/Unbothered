#ifndef ASSETS_H
#define ASSETS_H

#include <stddef.h>

/**
 * @file assets.h
 * @brief Recherche des fichiers de ressources (images et sons).
 */

/**
 * @brief Donne le chemin utilisable pour ouvrir une ressource.
 *
 * La recherche dépend de la version du jeu :
 *   - en navigateur, la ressource est cherchée à son chemin relatif dans le
 *     système de fichiers virtuel d'Emscripten, puis à la racine de celui-ci ;
 *   - en version native, la ressource est cherchée dans le dossier courant,
 *     puis à la racine du projet, en remontant de deux dossiers depuis
 *     l'exécutable (ce qui convient à build-native/Debug/game_client.exe).
 *
 * Exemple : asset_path("assets/images/gem.bmp", tampon, taille) donne le
 * chemin du sprite d'une gemme.
 *
 * @param rel Chemin relatif de la ressource, par exemple "assets/images/gem.bmp".
 * @param out Tampon recevant le chemin trouvé, terminé par un zéro.
 * @param out_max Taille du tampon, en octets.
 * @return Pointeur vers @p out si la ressource est trouvée, NULL sinon.
 */
const char *asset_path(const char *rel, char *out, size_t out_max);

#endif
