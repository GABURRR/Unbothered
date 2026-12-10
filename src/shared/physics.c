/**
 * @file physics.c
 * @brief Implémentation de la simulation (voir physics.h).
 */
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

    /* 70 % gemmes, 30 % cartes de compétence (Étape 8) */
    uint8_t ctype = (rng_next(state) % 10u < CARD_SPAWN_CHANCE) ? COLLECTIBLE_CARD : COLLECTIBLE_GEM;

    state->collectibles[slot] = (Collectible){
        .x = sx,
        .y = sy,
        .vx = 0.0f,
        .vy = 0.0f,
        .type = ctype,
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
                    } else if (item->type == COLLECTIBLE_CARD) {
                        /* Ramasser une carte remplace l'ancienne ; id tiré au hasard (RNG déterministe) */
                        p->card_id = (uint8_t)(1 + (rng_next(state) % CARD_COUNT));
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

/* --- Étape 8 : compétences --- */

/* Active la carte en main du joueur i (consommée sauf Météore sans cible valide) */
static void apply_card(GameState *state, int i, const PlayerInput *in) {
    PlayerState *p = &state->players[i];
    if (!(in->buttons & BTN_USE_CARD)) return;
    if (p->card_id == CARD_NONE) return;
    if (p->status_flags & STATUS_STUN) return;

    switch (p->card_id) {
    case CARD_SURVOLTAGE:
        p->status_flags |= STATUS_SURVOLTAGE;
        p->t_survoltage = SURVOLTAGE_TICKS;
        p->card_id = CARD_NONE;
        break;

    case CARD_BROUILLAGE: {
        int other = 1 - i;
        /* Avertissement de 0,5 s (le client clignote) PUIS inversion de 3,5 s */
        state->players[other].status_flags |= STATUS_BROUILLAGE_WARN;
        state->players[other].t_brouillage_warn = BROUILLAGE_WARN_TICKS;
        p->card_id = CARD_NONE;
        break;
    }

    case CARD_ONDE_CHOC: {
        int slot = -1;
        for (int k = 0; k < MAX_PROJECTILES; k++) {
            if (!state->projectiles[k].active) { slot = k; break; }
        }
        if (slot >= 0) {
            state->projectiles[slot] = (Projectile){
                .x = p->x + (p->facing > 0 ? PLAYER_W : -PROJECTILE_W),
                .y = p->y + PLAYER_H * 0.5f - PROJECTILE_H * 0.5f,
                .vx = (p->facing > 0 ? 1.0f : -1.0f) * PROJECTILE_SPEED,
                .life = PROJECTILE_LIFE,
                .active = 1,
                .bounces = 0,
                .owner = (int8_t)i
            };
        }
        p->card_id = CARD_NONE;
        break;
    }

    case CARD_METEORE: {
        /* Sans cible (clic mini-map) : on ne consomme pas la carte */
        if (in->target_x == 0 && in->target_y == 0) return;
        if (in->target_x >= MAP_WIDTH) return;

        int slot = -1;
        for (int k = 0; k < MAX_ZONES; k++) {
            if (state->zones[k].state == 0) { slot = k; break; }
        }
        if (slot >= 0) {
            float gx = in->target_x;
            float gy = map_ground_y(&state->map, gx, (float)in->target_y);
            state->zones[slot] = (Zone){
                .x = gx,
                .y = gy,
                .timer = METEOR_ALERT_TICKS,
                .state = 1, /* alerte */
                .owner = (int8_t)i
            };
        }
        p->card_id = CARD_NONE;
        break;
    }

    default:
        break;
    }
}

/* Projectiles de l'Onde de choc : déplacement, 1 rebond sur mur, touche joueur */
static void update_projectiles(GameState *state, float dt) {
    for (int k = 0; k < MAX_PROJECTILES; k++) {
        Projectile *pr = &state->projectiles[k];
        if (!pr->active) continue;

        if (pr->life > 0) {
            pr->life--;
        } else {
            pr->active = 0;
            continue;
        }

        pr->x += pr->vx * dt;

        int c_min = (int)floorf(pr->x / TILE_SIZE);
        int c_max = (int)floorf((pr->x + PROJECTILE_W - 0.001f) / TILE_SIZE);
        int r_min = (int)floorf(pr->y / TILE_SIZE);
        int r_max = (int)floorf((pr->y + PROJECTILE_H - 0.001f) / TILE_SIZE);

        bool hit = false;
        for (int r = r_min; r <= r_max && !hit; r++) {
            for (int c = c_min; c <= c_max && !hit; c++) {
                if (map_get_tile(&state->map, c, r) == TILE_SOLID) {
                    if (pr->vx > 0.0f) pr->x = c * TILE_SIZE - PROJECTILE_W;
                    else                pr->x = (c + 1) * TILE_SIZE;
                    hit = true;
                }
            }
        }
        if (hit) {
            pr->bounces++;
            pr->vx = -pr->vx;
            if (pr->bounces > 1) {
                pr->active = 0;
                continue;
            }
        }

        for (int i = 0; i < MAX_PLAYERS; i++) {
            if (i == pr->owner) continue;
            PlayerState *p = &state->players[i];
            if (aabb_overlap(pr->x, pr->y, PROJECTILE_W, PROJECTILE_H,
                             p->x, p->y, PLAYER_W, PLAYER_H)) {
                p->status_flags |= STATUS_STUN;
                p->t_stun = STUN_TICKS;
                physics_eject_gems(state, i, 1);
                pr->active = 0;
                break;
            }
        }
    }
}

/* Zones de la Frappe Météore : alerte 1,0 s -> explosion (rayon 96 px, 2 gemmes) */
static void update_zones(GameState *state) {
    for (int k = 0; k < MAX_ZONES; k++) {
        Zone *z = &state->zones[k];
        if (z->state == 0) continue;

        if (z->timer > 0) z->timer--;
        if (z->timer != 0) continue;

        if (z->state == 1) {
            z->state = 2; /* explosion */
            z->timer = METEOR_EXPLODE_TICKS;
            for (int i = 0; i < MAX_PLAYERS; i++) {
                PlayerState *p = &state->players[i];
                float cx = p->x + PLAYER_W * 0.5f;
                float cy = p->y + PLAYER_H * 0.5f;
                float dx = cx - z->x;
                float dy = cy - z->y;
                if (sqrtf(dx * dx + dy * dy) <= METEOR_RADIUS) {
                    physics_eject_gems(state, i, 2);
                }
            }
        } else {
            z->state = 0; /* fin de l'explosion */
        }
    }
}

/* Décrémente les timers d'effets et nettoie les flags */
static void tick_status_timers(GameState *state) {
    for (int i = 0; i < MAX_PLAYERS; i++) {
        PlayerState *p = &state->players[i];
        if (p->t_survoltage > 0 && --p->t_survoltage == 0) p->status_flags &= (uint8_t)~STATUS_SURVOLTAGE;
        if (p->t_brouillage > 0 && --p->t_brouillage == 0) p->status_flags &= (uint8_t)~STATUS_BROUILLAGE;
        if (p->t_stun > 0 && --p->t_stun == 0)             p->status_flags &= (uint8_t)~STATUS_STUN;
        if (p->kb_cd > 0) p->kb_cd--;
        /* Fin de l'avertissement -> l'inversion démarre vraiment */
        if (p->t_brouillage_warn > 0 && --p->t_brouillage_warn == 0) {
            p->status_flags &= (uint8_t)~STATUS_BROUILLAGE_WARN;
            p->status_flags |= STATUS_BROUILLAGE;
            p->t_brouillage = BROUILLAGE_TICKS;
        }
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

    /* Entrées effectives : étourdi = aucun input, brouillage = G/D inversés (Étape 8) */
    PlayerInput eff[MAX_PLAYERS];
    for (int i = 0; i < MAX_PLAYERS; i++) {
        eff[i] = inputs[i];
        const PlayerState *p = &state->players[i];
        if (p->status_flags & STATUS_STUN) {
            eff[i].buttons = 0;
        } else if (p->status_flags & STATUS_BROUILLAGE) {
            uint8_t b = eff[i].buttons;
            uint8_t l = (b & BTN_LEFT) ? BTN_RIGHT : 0;
            uint8_t r = (b & BTN_RIGHT) ? BTN_LEFT : 0;
            eff[i].buttons = (uint8_t)((b & (uint8_t)~(BTN_LEFT | BTN_RIGHT)) | l | r);
        }
    }

    /* Activation des cartes en main (Étape 8) */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        apply_card(state, i, &eff[i]);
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
        uint8_t btn = eff[i].buttons;

        float dir = 0.0f;
        if (btn & BTN_LEFT)  dir -= 1.0f;
        if (btn & BTN_RIGHT) dir += 1.0f;

        if (dir != 0.0f) {
            p->facing = (dir > 0.0f) ? 1 : -1;
            float accel = GROUND_ACCEL * (p->on_ground ? 1.0f : AIR_CONTROL);
            float max_speed = MAX_RUN_SPEED;
            if (p->status_flags & STATUS_SURVOLTAGE) {
                max_speed *= SURVOLTAGE_MULT; /* +45 % pendant 3,0 s */
            }
            p->vx = move_toward(p->vx, dir * max_speed, accel * dt);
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

        /* Survoltage (Étape 8) : percuter l'adversaire le projette en arrière + 1 gemme éjectée */
        for (int i = 0; i < MAX_PLAYERS; i++) {
            int other = 1 - i;
            PlayerState *att = &state->players[i];
            PlayerState *def = &state->players[other];
            if ((att->status_flags & STATUS_SURVOLTAGE) && def->kb_cd == 0) {
                float dir = (def->x >= att->x) ? 1.0f : -1.0f;
                def->vx = dir * KNOCKBACK_SPEED;
                def->kb_cd = KNOCKBACK_COOLDOWN;
                physics_eject_gems(state, other, 1);
            }
        }
    }

    /* 4. Saut, gravité et collisions verticales avec le décor */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        PlayerState *p = &state->players[i];
        prev_y[i] = p->y;

        if ((eff[i].buttons & BTN_JUMP) && p->on_ground) {
            p->vy = JUMP_IMPULSE;
        }

        p->on_ground = 0;
        p->standing_on = -1;

        p->vy += GRAVITY * dt;
        if (p->vy > MAX_FALL_SPEED) {
            p->vy = MAX_FALL_SPEED;
        }

        p->y += p->vy * dt;
        bool drop_through = (eff[i].buttons & BTN_DOWN) != 0;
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

    /* 8. Projectiles (Onde de choc), zones (Frappe Météore), timers d'effets (Étape 8) */
    update_projectiles(state, dt);
    update_zones(state);
    tick_status_timers(state);

    state->tick++;
}