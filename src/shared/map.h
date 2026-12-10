#ifndef MAP_H
#define MAP_H

#include <stdint.h>

/**
 * @file map.h
 * @brief Carte en tuiles de l'arène et points d'apparition.
 *
 * L'arène mesure MAP_COLS x MAP_ROWS tuiles de TILE_SIZE pixels. Ce module ne
 * dépend pas de SDL.
 */

#define TILE_SIZE        32.0f /**< Côté d'une tuile, en pixels. */
#define MAP_COLS         100   /**< Nombre de colonnes de la carte. */
#define MAP_ROWS         56    /**< Nombre de lignes de la carte. */
#define MAP_WIDTH        (MAP_COLS * TILE_SIZE)  /**< Largeur de la carte en pixels. */
#define MAP_HEIGHT       (MAP_ROWS * TILE_SIZE)  /**< Hauteur de la carte en pixels. */
#define MAX_SPAWN_POINTS 12    /**< Nombre de points d'apparition des collectibles. */

/** @brief Type de tuile de la carte. */
typedef enum {
    TILE_EMPTY    = 0, /**< Vide. */
    TILE_SOLID    = 1, /**< Bloc plein (murs, sols, piliers). */
    TILE_PLATFORM = 2  /**< Passerelle : on la traverse par en dessous et on peut en descendre avec BTN_DOWN. */
} TileType;

/** @brief Carte complète, une valeur TileType par tuile. */
typedef struct {
    uint8_t tiles[MAP_ROWS][MAP_COLS]; /**< Tuiles, indexées [ligne][colonne]. */
} TileMap;

/**
 * @brief Construit la carte de l'arène.
 *
 * Remplit entièrement la carte : enceinte, podium, tours, passerelles et
 * parcours aérien.
 *
 * @param map Carte à remplir ; son contenu précédent est ignoré.
 */
void map_init(TileMap *map);

/**
 * @brief Lit le type d'une tuile.
 * @param map Carte consultée.
 * @param col Colonne de la tuile.
 * @param row Ligne de la tuile.
 * @return Type de la tuile ; TILE_SOLID pour toute tuile située hors de la carte.
 */
uint8_t map_get_tile(const TileMap *map, int col, int row);

/**
 * @brief Donne la position d'un objet posé sur un point d'apparition.
 *
 * L'objet est centré horizontalement sur le point et posé juste au-dessus du
 * sol. L'index est ramené dans l'intervalle des points existants par modulo,
 * ce qui accepte aussi les valeurs négatives.
 *
 * @param index Point d'apparition (0 à MAX_SPAWN_POINTS - 1).
 * @param item_size Côté de l'objet à poser, en pixels.
 * @param out_x Reçoit l'abscisse du coin supérieur gauche de l'objet.
 * @param out_y Reçoit l'ordonnée du coin supérieur gauche de l'objet.
 */
void map_get_spawn_point(int index, float item_size, float *out_x, float *out_y);

/**
 * @brief Cherche le sol situé sous un point.
 *
 * Parcourt la colonne de @p x vers le bas, à partir de la ligne de @p y_hint
 * (ou depuis le bas de la carte si @p y_hint vaut 0 ou moins), et renvoie le
 * dessus de la première tuile solide ou passerelle rencontrée. Sert à poser la
 * zone d'impact de la Frappe Météore au sol.
 *
 * @param map Carte consultée.
 * @param x Abscisse du point, en pixels.
 * @param y_hint Ordonnée à partir de laquelle chercher, en pixels.
 * @return Ordonnée du dessus du sol trouvé, en pixels ; à défaut, le sol de l'arène.
 */
float map_ground_y(const TileMap *map, float x, float y_hint);

#endif
