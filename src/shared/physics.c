#include "physics.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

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

/* PRNG déterministe (xorshift32) identique entre client C et serveur Node/WASM */
static uint32_t rng_next(GameState *state) {
    uint32_t x = state->rng_state;
    if (x == 0) x = 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state->rng_state = x;
    return x;
}

static int find_free_collectible_slot(const GameState *state) {
    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        if (state->collectibles[i].state == COLLECTIBLE_INACTIVE) {
            return i;
        }
    }
    return -1;
}

static int count_active_collectibles(const GameState *state) {
    int count = 0;
    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        if (state->collectibles[i].state != COLLECTIBLE_INACTIVE) {
            count++;
        }
    }
    return count;
}

static void spawn_periodic_gem(GameState *state) {
    if (count_active_collectibles(state) >= MAX_AUTO_SPAWN_ACTIVE) {
        return;
    }

    int slot = find_free_collectible_slot(state);
    if (slot < 0) {
        return;
    }

    /* Liste les points d'apparition actuellement libres */
    int free_spawns[MAX_SPAWN_POINTS];
    int free_count = 0;

    for (int s = 0; s < MAX_SPAWN_POINTS; s++) {
        bool occupied = false;
        for (int i = 0; i < MAX_COLLECTIBLES; i++) {
            if (state->collectibles[i].state != COLLECTIBLE_INACTIVE &&
                state->collectibles[i].spawn_index == s) {
                occupied = true;
                break;
            }
        }
        if (!occupied) {
            free_spawns[free_count++] = s;
        }
    }

    if (free_count == 0) {
        return;
    }

    int chosen_spawn = free_spawns[rng_next(state) % (uint32_t)free_count];
    float sx, sy;
    map_get_spawn_point(chosen_spawn, COLLECTIBLE_SIZE, &sx, &sy);

    state->collectibles[slot] = (Collectible){
        .x = sx,
        .y = sy,
        .vx = 0.0f,
        .vy = 0.0f,
        .type = COLLECTIBLE_GEM,
        .state = COLLECTIBLE_STATIC,
        .pickup_timer = 0,
        .spawn_index = (int8_t)chosen_spawn
    };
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
                if (p->vy >= 0.0f && prev_y + PLAYER_H <= tile_top + 6.0f) {
                    p->y = tile_top - PLAYER_H;
                    p->vy = 0.0f;
                    p->on_ground = 1;
                }
            }
        }
    }
}

static void update_collectibles(GameState *state, float dt) {
    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        Collectible *item = &state->collectibles[i];
        if (item->state == COLLECTIBLE_INACTIVE) {
            continue;
        }

        if (item->pickup_timer > 0) {
            item->pickup_timer--;
        }

        /* 1. Physique des gemmes éjectées (gravité et rebonds) */
        if (item->state == COLLECTIBLE_BOUNCING) {
            float prev_y = item->y;

            /* Déplacement horizontal + rebond sur murs solides */
            item->x += item->vx * dt;
            int c_min = (int)floorf(item->x / TILE_SIZE);
            int c_max = (int)floorf((item->x + COLLECTIBLE_SIZE - 0.001f) / TILE_SIZE);
            int r_min = (int)floorf(item->y / TILE_SIZE);
            int r_max = (int)floorf((item->y + COLLECTIBLE_SIZE - 0.001f) / TILE_SIZE);

            bool hit_x = false;
            for (int r = r_min; r <= r_max && !hit_x; r++) {
                for (int c = c_min; c <= c_max && !hit_x; c++) {
                    if (map_get_tile(&state->map, c, r) == TILE_SOLID) {
                        float tile_left = c * TILE_SIZE;
                        float tile_right = tile_left + TILE_SIZE;
                        if (item->vx > 0.0f) {
                            item->x = tile_left - COLLECTIBLE_SIZE;
                        } else if (item->vx < 0.0f) {
                            item->x = tile_right;
                        }
                        item->vx = -item->vx * GEM_BOUNCE;
                        hit_x = true;
                    }
                }
            }

            /* Gravité + déplacement vertical + rebond sur sols et passerelles */
            item->vy += GRAVITY * dt;
            if (item->vy > MAX_FALL_SPEED) {
                item->vy = MAX_FALL_SPEED;
            }
            item->y += item->vy * dt;

            c_min = (int)floorf((item->x + 1.0f) / TILE_SIZE);
            c_max = (int)floorf((item->x + COLLECTIBLE_SIZE - 1.001f) / TILE_SIZE);
            r_min = (int)floorf(item->y / TILE_SIZE);
            r_max = (int)floorf((item->y + COLLECTIBLE_SIZE - 0.001f) / TILE_SIZE);

            bool hit_y = false;
            for (int r = r_min; r <= r_max && !hit_y; r++) {
                for (int c = c_min; c <= c_max && !hit_y; c++) {
                    uint8_t tile = map_get_tile(&state->map, c, r);
                    float tile_top = r * TILE_SIZE;
                    float tile_bottom = tile_top + TILE_SIZE;

                    if (tile == TILE_SOLID || tile == TILE_PLATFORM) {
                        if (item->vy >= 0.0f && prev_y + COLLECTIBLE_SIZE <= tile_top + 8.0f) {
                            item->y = tile_top - COLLECTIBLE_SIZE;
                            item->vy = -item->vy * GEM_BOUNCE;
                            item->vx *= 0.82f;
                            if (fabsf(item->vy) < 55.0f) {
                                item->vy = 0.0f;
                                item->vx = 0.0f;
                                item->state = COLLECTIBLE_STATIC;
                            }
                            hit_y = true;
                        } else if (tile == TILE_SOLID && item->vy < 0.0f && prev_y >= tile_bottom - 8.0f) {
                            item->y = tile_bottom;
                            item->vy = -item->vy * GEM_BOUNCE;
                            hit_y = true;
                        }
                    }
                }
            }
        }

        /* 2. Ramassage par un joueur */
        if (item->pickup_timer == 0) {
            for (int p_idx = 0; p_idx < MAX_PLAYERS; p_idx++) {
                PlayerState *p = &state->players[p_idx];
                if (aabb_overlap(p->x, p->y, PLAYER_W, PLAYER_H,
                                 item->x, item->y, COLLECTIBLE_SIZE, COLLECTIBLE_SIZE)) {
                    if (item->type == COLLECTIBLE_GEM) {
                        p->score++;
                        if (p->score >= TARGET_SCORE) {
                            p->score = TARGET_SCORE;
                            state->phase = PHASE_GAME_OVER;
                            state->winner = (int8_t)p_idx;
                        }
                    }
                    item->type = COLLECTIBLE_NONE;
                    item->state = COLLECTIBLE_INACTIVE;
                    item->spawn_index = -1;
                    break;
                }
            }
        }
    }
}

void physics_eject_gems(GameState *state, int player_idx, int count) {
    if (player_idx < 0 || player_idx >= MAX_PLAYERS) {
        return;
    }

    PlayerState *p = &state->players[player_idx];

    for (int n = 0; n < count; n++) {
        if (p->score == 0) {
            break;
        }

        int slot = find_free_collectible_slot(state);
        if (slot < 0) {
            break;
        }

        p->score--;

        /* Vélocité horizontale aléatoire entre -200 et +200 px/s */
        float rand_vx = (float)((int)(rng_next(state) % 401u) - 200);
        if (fabsf(rand_vx) < 60.0f) {
            rand_vx = (rand_vx >= 0.0f) ? 90.0f : -90.0f;
        }

        state->collectibles[slot] = (Collectible){
            .x = p->x + (PLAYER_W - COLLECTIBLE_SIZE) * 0.5f,
            .y = p->y,
            .vx = rand_vx,
            .vy = -450.0f,
            .type = COLLECTIBLE_GEM,
            .state = COLLECTIBLE_BOUNCING,
            .pickup_timer = GEM_PICKUP_COOLDOWN,
            .spawn_index = -1
        };
    }
}

void physics_init(GameState *state) {
    memset(state, 0, sizeof(GameState));
    state->tick = 0;
    state->rng_state = 0x12345678u;
    state->phase = PHASE_PLAYING;
    state->winner = -1;
    state->spawn_timer = SPAWN_INTERVAL_TICKS;

    map_init(&state->map);

    float spawn_y = (MAP_ROWS - 1) * TILE_SIZE - PLAYER_H;

    state->players[0] = (PlayerState){
        .x = 34.0f * TILE_SIZE,
        .y = spawn_y,
        .vx = 0.0f,
        .vy = 0.0f,
        .score = 0,
        .on_ground = 1,
        .standing_on = -1,
        .facing = 1
    };

    state->players[1] = (PlayerState){
        .x = 65.0f * TILE_SIZE,
        .y = spawn_y,
        .vx = 0.0f,
        .vy = 0.0f,
        .score = 0,
        .on_ground = 1,
        .standing_on = -1,
        .facing = -1
    };

    /* Fait apparaître 3 premières gemmes dès le début de la manche */
    for (int i = 0; i < 3; i++) {
        spawn_periodic_gem(state);
    }
}

void physics_step(GameState *state, const PlayerInput inputs[MAX_PLAYERS], float dt) {
    if (state->phase != PHASE_PLAYING) {
        return;
    }

    float prev_y[MAX_PLAYERS];

    /* 1. Entraînement horizontal si un joueur est sur la tête de l'autre */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        int carrier = state->players[i].standing_on;
        if (carrier >= 0 && carrier < MAX_PLAYERS) {
            state->players[i].x += state->players[carrier].vx * dt;
        }
    }

    /* 2. Déplacement horizontal + collisions murs */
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

    /* 3. Collisions horizontales joueur-contre-joueur */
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

    /* 5. Résolution verticale joueur-contre-joueur */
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

    /* 6. Apparition périodique des gemmes toutes les 5 secondes */
    if (state->spawn_timer > 0) {
        state->spawn_timer--;
    } else {
        spawn_periodic_gem(state);
        state->spawn_timer = SPAWN_INTERVAL_TICKS;
    }

    /* 7. Mise à jour physique et ramassage des collectibles */
    update_collectibles(state, dt);

    state->tick++;
}