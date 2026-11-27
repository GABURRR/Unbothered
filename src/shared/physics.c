#include "physics.h"
#include <math.h>
#include <stdbool.h>

static bool aabb_overlap(float ax, float ay, float aw, float ah,
                         float bx, float by, float bw, float bh) {
    return (ax < bx + bw) && (ax + aw > bx) &&
           (ay < by + bh) && (ay + ah > by);
}

static float move_toward(float current, float target, float max_delta) {
    if (fabsf(target - current) <= max_delta) {
        return target;
    }
    return current + (target > current ? max_delta : -max_delta);
}

static void resolve_solid_tiles_x(PlayerState *p, const TileMap *map) {
    int c_min = (int)floorf(p->x / TILE_SIZE);
    int c_max = (int)floorf((p->x + PLAYER_W - 0.001f) / TILE_SIZE);
    int r_min = (int)floorf(p->y / TILE_SIZE);
    int r_max = (int)floorf((p->y + PLAYER_H - 0.001f) / TILE_SIZE);

    for (int r = r_min; r <= r_max; r++) {
        for (int c = c_min; c <= c_max; c++) {
            if (map_get_tile(map, c, r) == TILE_SOLID) {
                float tile_left = c * TILE_SIZE;
                float tile_right = tile_left + TILE_SIZE;

                if (p->x + PLAYER_W * 0.5f < tile_left + TILE_SIZE * 0.5f) {
                    p->x = tile_left - PLAYER_W;
                    if (p->vx > 0.0f) p->vx = 0.0f;
                } else {
                    p->x = tile_right;
                    if (p->vx < 0.0f) p->vx = 0.0f;
                }
            }
        }
    }
}

static void resolve_tiles_y(PlayerState *p, const TileMap *map, float prev_y, bool drop_through) {
    int c_min = (int)floorf((p->x + 1.0f) / TILE_SIZE);
    int c_max = (int)floorf((p->x + PLAYER_W - 1.001f) / TILE_SIZE);
    int r_min = (int)floorf(p->y / TILE_SIZE);
    int r_max = (int)floorf((p->y + PLAYER_H - 0.001f) / TILE_SIZE);

    for (int r = r_min; r <= r_max; r++) {
        for (int c = c_min; c <= c_max; c++) {
            uint8_t tile = map_get_tile(map, c, r);
            float tile_top = r * TILE_SIZE;
            float tile_bottom = tile_top + TILE_SIZE;

            if (tile == TILE_SOLID) {
                if (p->vy >= 0.0f && prev_y + PLAYER_H <= tile_top + 8.0f) {
                    p->y = tile_top - PLAYER_H;
                    p->vy = 0.0f;
                    p->on_ground = 1;
                } else if (p->vy < 0.0f && prev_y >= tile_bottom - 8.0f) {
                    p->y = tile_bottom;
                    p->vy = 0.0f;
                }
            } else if (tile == TILE_PLATFORM && !drop_through) {
                /* Solide uniquement si le joueur descend et venait du dessus */
                if (p->vy >= 0.0f && prev_y + PLAYER_H <= tile_top + 6.0f) {
                    p->y = tile_top - PLAYER_H;
                    p->vy = 0.0f;
                    p->on_ground = 1;
                }
            }
        }
    }
}

void physics_init(GameState *state) {
    state->tick = 0;
    map_init(&state->map);

    /* Positionne les deux joueurs symétriquement de part et d'autre du podium central */
    float spawn_y = (MAP_ROWS - 1) * TILE_SIZE - PLAYER_H;

    state->players[0] = (PlayerState){
        .x = 34.0f * TILE_SIZE,
        .y = spawn_y,
        .vx = 0.0f,
        .vy = 0.0f,
        .on_ground = 1,
        .standing_on = -1,
        .facing = 1
    };

    state->players[1] = (PlayerState){
        .x = 65.0f * TILE_SIZE,
        .y = spawn_y,
        .vx = 0.0f,
        .vy = 0.0f,
        .on_ground = 1,
        .standing_on = -1,
        .facing = -1
    };
}

void physics_step(GameState *state, const PlayerInput inputs[MAX_PLAYERS], float dt) {
    float prev_y[MAX_PLAYERS];

    /* 1. Entraînement horizontal si un joueur est sur la tête de l'autre */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        int carrier = state->players[i].standing_on;
        if (carrier >= 0 && carrier < MAX_PLAYERS) {
            state->players[i].x += state->players[carrier].vx * dt;
        }
    }

    /* 2. Déplacement horizontal + collisions avec les murs */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        PlayerState *p = &state->players[i];
        uint8_t btn = inputs[i].buttons;

        float dir = 0.0f;
        if (btn & BTN_LEFT)  dir -= 1.0f;
        if (btn & BTN_RIGHT) dir += 1.0f;

        if (dir != 0.0f) {
            p->facing = (dir > 0.0f) ? 1 : -1;
            float accel = GROUND_ACCEL * (p->on_ground ? 1.0f : AIR_CONTROL);
            p->vx = move_toward(p->vx, dir * MAX_RUN_SPEED, accel * dt);
        } else if (p->on_ground) {
            p->vx = move_toward(p->vx, 0.0f, GROUND_FRICTION * dt);
        } else {
            p->vx = move_toward(p->vx, 0.0f, (GROUND_FRICTION * 0.35f) * dt);
        }

        p->x += p->vx * dt;
        resolve_solid_tiles_x(p, &state->map);
    }

    /* 3. Collisions horizontales joueur-contre-joueur + re-validation des murs */
    PlayerState *p0 = &state->players[0];
    PlayerState *p1 = &state->players[1];

    if (aabb_overlap(p0->x, p0->y, PLAYER_W, PLAYER_H,
                     p1->x, p1->y, PLAYER_W, PLAYER_H)) {
        float center0 = p0->x + PLAYER_W * 0.5f;
        float center1 = p1->x + PLAYER_W * 0.5f;
        float dx = center1 - center0;
        float overlap_x = PLAYER_W - fabsf(dx);
        float push = overlap_x * 0.5f;

        if (dx >= 0.0f) {
            p0->x -= push;
            p1->x += push;
        } else {
            p0->x += push;
            p1->x -= push;
        }

        float shared_vx = (p0->vx + p1->vx) * 0.5f;
        p0->vx = shared_vx;
        p1->vx = shared_vx;

        /* Empêche qu'un joueur soit poussé à l'intérieur d'un mur */
        resolve_solid_tiles_x(p0, &state->map);
        resolve_solid_tiles_x(p1, &state->map);

        if (aabb_overlap(p0->x, p0->y, PLAYER_W, PLAYER_H,
                         p1->x, p1->y, PLAYER_W, PLAYER_H)) {
            float new_dx = (p1->x + PLAYER_W * 0.5f) - (p0->x + PLAYER_W * 0.5f);
            float rem = PLAYER_W - fabsf(new_dx);
            if (new_dx >= 0.0f) p1->x += rem;
            else p0->x += rem;
            resolve_solid_tiles_x(p0, &state->map);
            resolve_solid_tiles_x(p1, &state->map);
        }
    }

    /* 4. Saut, gravité et collisions verticales avec le décor */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        PlayerState *p = &state->players[i];
        prev_y[i] = p->y;

        if ((inputs[i].buttons & BTN_JUMP) && p->on_ground) {
            p->vy = JUMP_IMPULSE;
        }

        p->on_ground = 0;
        p->standing_on = -1;

        p->vy += GRAVITY * dt;
        if (p->vy > MAX_FALL_SPEED) {
            p->vy = MAX_FALL_SPEED;
        }

        p->y += p->vy * dt;
        bool drop_through = (inputs[i].buttons & BTN_DOWN) != 0;
        resolve_tiles_y(p, &state->map, prev_y[i], drop_through);
    }

    /* 5. Résolution verticale joueur-contre-joueur (plateforme sur la tête) */
    if (aabb_overlap(p0->x, p0->y, PLAYER_W, PLAYER_H,
                     p1->x, p1->y, PLAYER_W, PLAYER_H)) {
        int top = -1;
        int bottom = -1;

        if (prev_y[0] + PLAYER_H <= prev_y[1] + 6.0f) {
            top = 0;
            bottom = 1;
        } else if (prev_y[1] + PLAYER_H <= prev_y[0] + 6.0f) {
            top = 1;
            bottom = 0;
        }

        if (top != -1) {
            PlayerState *pt = &state->players[top];
            PlayerState *pb = &state->players[bottom];

            pt->y = pb->y - PLAYER_H;
            if (pt->vy > pb->vy) {
                pt->vy = pb->vy;
            }
            pt->on_ground = 1;
            pt->standing_on = (int8_t)bottom;
        }
    }

    state->tick++;
}