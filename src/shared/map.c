/**
 * @file map.c
 * @brief Construction de la carte de l'arène et recherche du sol (voir map.h).
 */
#include "map.h"
#include <math.h>
#include <string.h>

/* Coordonnées en tuiles (colonne, ligne) juste au-dessus des plateformes */
static const float SPAWN_COORDS[MAX_SPAWN_POINTS][2] = {
    { 49.5f, 50.0f }, /* 0 : Podium central bas */
    { 16.0f, 48.0f }, /* 1 : Passerelle basse gauche */
    { 83.0f, 48.0f }, /* 2 : Passerelle basse droite */
    { 30.0f, 45.0f }, /* 3 : Palier intermédiaire bas gauche */
    { 69.0f, 45.0f }, /* 4 : Palier intermédiaire bas droite */
    { 49.5f, 39.0f }, /* 5 : Grand pont central */
    {  9.0f, 36.0f }, /* 6 : Tour gauche */
    { 90.0f, 36.0f }, /* 7 : Tour droite */
    { 49.5f, 25.0f }, /* 8 : Îlot central haut */
    { 32.0f, 14.0f }, /* 9 : Parcours aérien gauche */
    { 67.0f, 14.0f }, /* 10 : Parcours aérien droite */
    { 49.5f, 11.0f }  /* 11 : Sommet de l'arène */
};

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
    fill_rect(map, 42, 51, 16, 4, TILE_SOLID);
    fill_rect(map, 38, 52, 4, 1, TILE_PLATFORM);
    fill_rect(map, 58, 52, 4, 1, TILE_PLATFORM);

    fill_rect(map, 10, 49, 14, 1, TILE_PLATFORM);
    fill_rect(map, 76, 49, 14, 1, TILE_PLATFORM);
    fill_rect(map, 26, 46, 10, 1, TILE_PLATFORM);
    fill_rect(map, 64, 46, 10, 1, TILE_PLATFORM);

    /* 3. Étage intermédiaire : tours latérales et pont central */
    fill_rect(map, 14, 34, 4, 12, TILE_SOLID);
    fill_rect(map, 82, 34, 4, 12, TILE_SOLID);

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

void map_get_spawn_point(int index, float item_size, float *out_x, float *out_y) {
    int safe_idx = ((index % MAX_SPAWN_POINTS) + MAX_SPAWN_POINTS) % MAX_SPAWN_POINTS;
    float col = SPAWN_COORDS[safe_idx][0];
    float row = SPAWN_COORDS[safe_idx][1];

    *out_x = col * TILE_SIZE + (TILE_SIZE - item_size) * 0.5f;
    *out_y = (row + 1.0f) * TILE_SIZE - item_size;
}

float map_ground_y(const TileMap *map, float x, float y_hint) {
    int c = (int)floorf(x / TILE_SIZE);
    if (c < 0) c = 0;
    if (c >= MAP_COLS) c = MAP_COLS - 1;

    int r_start;
    if (y_hint > 0.0f) {
        r_start = (int)floorf(y_hint / TILE_SIZE);
    } else {
        r_start = MAP_ROWS - 2; /* juste au-dessus du sol, pour éviter le plafond */
    }
    if (r_start < 0) r_start = 0;
    if (r_start >= MAP_ROWS) r_start = MAP_ROWS - 1;

    for (int r = r_start; r < MAP_ROWS; r++) {
        uint8_t t = map->tiles[r][c];
        if (t == TILE_SOLID || t == TILE_PLATFORM) {
            return r * TILE_SIZE;
        }
    }
    return (MAP_ROWS - 1) * TILE_SIZE;
}