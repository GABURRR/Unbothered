#ifndef MAP_H
#define MAP_H

#include <stdint.h>

#define TILE_SIZE        32.0f
#define MAP_COLS         100
#define MAP_ROWS         56
#define MAP_WIDTH        (MAP_COLS * TILE_SIZE)  /* 3200.0f px */
#define MAP_HEIGHT       (MAP_ROWS * TILE_SIZE)  /* 1792.0f px */
#define MAX_SPAWN_POINTS 12

typedef enum {
    TILE_EMPTY    = 0,
    TILE_SOLID    = 1, /* Bloc plein (murs, sols, piliers) */
    TILE_PLATFORM = 2  /* Passerelle traversable par le bas */
} TileType;

typedef struct {
    uint8_t tiles[MAP_ROWS][MAP_COLS];
} TileMap;

void map_init(TileMap *map);
uint8_t map_get_tile(const TileMap *map, int col, int row);
void map_get_spawn_point(int index, float item_size, float *out_x, float *out_y);

/* Renvoie le y du dessus de la première surface (solide ou passerelle) située
 * sous y_hint à la colonne de x — utilisé pour poser la zone de la Frappe Météore. */
float map_ground_y(const TileMap *map, float x, float y_hint);

#endif