#include "map.h"
#include <string.h>

static void fill_rect(TileMap *map, int col_start, int row_start, int width, int height, uint8_t type) {
    for (int r = row_start; r < row_start + height; r++) {
        for (int c = col_start; c < col_start + width; c++) {
            if (r >= 0 && r < MAP_ROWS && c >= 0 && c < MAP_COLS) {
                map->tiles[r][c] = type;
            }
        }
    }
}

void map_init(TileMap *map) {
    memset(map->tiles, TILE_EMPTY, sizeof(map->tiles));

    /* 1. Enceinte extérieure solide (sol, plafond, murs gauche/droite) */
    fill_rect(map, 0, 0, MAP_COLS, 1, TILE_SOLID);
    fill_rect(map, 0, MAP_ROWS - 1, MAP_COLS, 1, TILE_SOLID);
    fill_rect(map, 0, 0, 1, MAP_ROWS, TILE_SOLID);
    fill_rect(map, MAP_COLS - 1, 0, 1, MAP_ROWS, TILE_SOLID);

    /* 2. Zone basse : podium central et bunkers latéraux */
    fill_rect(map, 42, 51, 16, 4, TILE_SOLID);      /* Podium central */
    fill_rect(map, 38, 52, 4, 1, TILE_PLATFORM);    /* Marches d'accès */
    fill_rect(map, 58, 52, 4, 1, TILE_PLATFORM);

    fill_rect(map, 10, 49, 14, 1, TILE_PLATFORM);   /* Passerelles basses gauche/droite */
    fill_rect(map, 76, 49, 14, 1, TILE_PLATFORM);
    fill_rect(map, 26, 46, 10, 1, TILE_PLATFORM);
    fill_rect(map, 64, 46, 10, 1, TILE_PLATFORM);

    /* 3. Étage intermédiaire : tours latérales et pont central */
    fill_rect(map, 14, 34, 4, 12, TILE_SOLID);      /* Pilier gauche */
    fill_rect(map, 82, 34, 4, 12, TILE_SOLID);      /* Pilier droit */

    /* Escaliers de passerelles autour des piliers (espacement vertical = 3 tuiles) */
    for (int i = 0; i < 4; i++) {
        int row = 43 - i * 3;
        fill_rect(map, 6 + (i % 2) * 12, row, 7, 1, TILE_PLATFORM);
        fill_rect(map, 87 - (i % 2) * 12, row, 7, 1, TILE_PLATFORM);
    }

    /* Grand pont central suspendu */
    fill_rect(map, 36, 40, 28, 2, TILE_SOLID);
    fill_rect(map, 30, 37, 8, 1, TILE_PLATFORM);
    fill_rect(map, 62, 37, 8, 1, TILE_PLATFORM);
    fill_rect(map, 43, 34, 14, 1, TILE_PLATFORM);

    /* 4. Étage supérieur : parcours aérien exigeant vers le sommet */
    for (int i = 0; i < 5; i++) {
        int row = 31 - i * 3;
        int offset = (i % 2 == 0) ? 0 : 8;
        fill_rect(map, 20 + offset, row, 9, 1, TILE_PLATFORM);
        fill_rect(map, 71 - offset, row, 9, 1, TILE_PLATFORM);
    }

    /* Îlots centraux hauts */
    fill_rect(map, 44, 26, 12, 2, TILE_SOLID);
    fill_rect(map, 37, 22, 8, 1, TILE_PLATFORM);
    fill_rect(map, 55, 22, 8, 1, TILE_PLATFORM);
    fill_rect(map, 43, 18, 14, 1, TILE_PLATFORM);
    fill_rect(map, 28, 15, 10, 1, TILE_PLATFORM);
    fill_rect(map, 62, 15, 10, 1, TILE_PLATFORM);

    /* Plateforme sommitale */
    fill_rect(map, 41, 12, 18, 1, TILE_PLATFORM);
}

uint8_t map_get_tile(const TileMap *map, int col, int row) {
    if (col < 0 || col >= MAP_COLS || row < 0 || row >= MAP_ROWS) {
        return TILE_SOLID;
    }
    return map->tiles[row][col];
}