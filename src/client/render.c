/**
 * @file render.c
 * @brief Dessin du monde, de la mini-map, du HUD et des effets (voir render.h).
 */
#include "client/render.h"

#include <stdlib.h>
#include <SDL3/SDL.h>

#include "assets.h"

/*
 * render.c — rendu SDL du jeu (séparé de main.c) : monde, mini-map, HUD,
 * overlay Météore, textures BMP pixel-art et effets visuels.
 *
 * Le jeu est dessiné dans la zone de rendu (st->view_*) : plein écran en
 * local, écran de la télé en ligne (cible en demi-résolution, agrandie ensuite).
 * La caméra couvre cam_w x cam_h unités monde ; toute coordonnée monde passe
 * donc par l'échelle s = view_w / cam_w avant d'être affichée.
 */

float clampf(float v, float min_v, float max_v) {
    if (v < min_v) return min_v;
    if (v > max_v) return max_v;
    return v;
}

/* ---------- textures ---------- */

static struct {
    SDL_Texture *player[2];
    SDL_Texture *gem;
    SDL_Texture *card;
    SDL_Texture *tile_grass;
    SDL_Texture *tile_dirt;
    SDL_Texture *tile_platform;
    SDL_Texture *icon[5]; /* index = card_id (1..4) */
    SDL_Texture *hand;
    SDL_Texture *hand_grab;
    SDL_Texture *tv_target; /* écran de la télé en demi-résolution (effet pixélisé) */
    int loaded;
} T;

static SDL_Texture *load_bmp_ckey(SDL_Renderer *r, const char *rel) {
    char path[512];
    if (!asset_path(rel, path, sizeof path)) {
        SDL_Log("[render] asset introuvable: %s", rel);
        return NULL;
    }
    SDL_Surface *s = SDL_LoadBMP(path);
    if (!s) {
        SDL_Log("[render] SDL_LoadBMP a echoue: %s (%s)", path, SDL_GetError());
        return NULL;
    }
    SDL_SetSurfaceColorKey(s, true, SDL_MapSurfaceRGB(s, 255, 0, 255)); /* magenta = transparent */
    SDL_Texture *t = SDL_CreateTextureFromSurface(r, s);
    if (t) SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
    SDL_DestroySurface(s);
    return t;
}

int render_load_textures(SDL_Renderer *r) {
    T.player[0]     = load_bmp_ckey(r, "assets/images/player_blue.bmp");
    T.player[1]     = load_bmp_ckey(r, "assets/images/player_orange.bmp");
    T.gem           = load_bmp_ckey(r, "assets/images/gem.bmp");
    T.card          = load_bmp_ckey(r, "assets/images/card.bmp");
    T.tile_grass    = load_bmp_ckey(r, "assets/images/tile_solid.bmp");
    T.tile_dirt     = load_bmp_ckey(r, "assets/images/tile_dirt.bmp");
    T.tile_platform = load_bmp_ckey(r, "assets/images/tile_platform.bmp");
    T.icon[CARD_SURVOLTAGE] = load_bmp_ckey(r, "assets/images/icon_survoltage.bmp");
    T.icon[CARD_BROUILLAGE] = load_bmp_ckey(r, "assets/images/icon_brouillage.bmp");
    T.icon[CARD_ONDE_CHOC]  = load_bmp_ckey(r, "assets/images/icon_onde.bmp");
    T.icon[CARD_METEORE]    = load_bmp_ckey(r, "assets/images/icon_meteore.bmp");
    T.hand          = load_bmp_ckey(r, "assets/images/hand.bmp");
    T.hand_grab     = load_bmp_ckey(r, "assets/images/hand_grab.bmp");
    T.loaded = 1;
    return 0;
}

static void destroy_tex(SDL_Texture **t) {
    if (*t) SDL_DestroyTexture(*t);
    *t = NULL;
}

void render_free_textures(void) {
    for (int i = 0; i < 2; i++) destroy_tex(&T.player[i]);
    destroy_tex(&T.gem);
    destroy_tex(&T.card);
    destroy_tex(&T.tile_grass);
    destroy_tex(&T.tile_dirt);
    destroy_tex(&T.tile_platform);
    for (int i = 0; i < 5; i++) destroy_tex(&T.icon[i]);
    destroy_tex(&T.hand);
    destroy_tex(&T.hand_grab);
    destroy_tex(&T.tv_target);
    T.loaded = 0;
}

SDL_Texture *render_tv_target(SDL_Renderer *r, int w, int h) {
    if (!T.tv_target) {
        T.tv_target = SDL_CreateTexture(r, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
        if (T.tv_target) {
            SDL_SetTextureScaleMode(T.tv_target, SDL_SCALEMODE_NEAREST);
        } else {
            SDL_Log("[render] cible demi-resolution indisponible: %s", SDL_GetError());
        }
    }
    return T.tv_target;
}

SDL_Texture *render_tex_icon(uint8_t card_id) {
    if (card_id >= 1 && card_id <= 4) return T.icon[card_id];
    return NULL;
}

SDL_Texture *render_tex_hand(int grab) {
    return grab ? T.hand_grab : T.hand;
}

/* ---------- échelle monde -> vue ---------- */

/* 1 en plein écran, 0,5 dans la cible en demi-résolution de la télé */
static float world_scale(const AppState *st) {
    return (st->cam_w > 0.0f) ? st->view_w / st->cam_w : 1.0f;
}

static float to_screen_x(const AppState *st, float wx, float s) {
    return st->view_ox + (wx - st->cam_x) * s;
}

static float to_screen_y(const AppState *st, float wy, float s) {
    return st->view_oy + (wy - st->cam_y) * s;
}

/* ---------- helpers d'interpolation ---------- */

/* Facteur d'échelle de l'interface (mini-map, HUD) : 1 en plein écran
 * (1280 de large), plus petit dans la cible en demi-résolution. */
static float ui_k(const AppState *st) {
    return st->view_w / SCREEN_W;
}

void render_collectible(const AppState *st, int i, float *x, float *y,
                        uint8_t *type, uint8_t *cstate, uint16_t *timer) {
    if (st->online && st->snap_count > 0) {
        float a = st->interp_alpha;
        *x = st->snap_prev.gem_x[i] + (st->snap_curr.gem_x[i] - st->snap_prev.gem_x[i]) * a;
        *y = st->snap_prev.gem_y[i] + (st->snap_curr.gem_y[i] - st->snap_prev.gem_y[i]) * a;
        *type = st->snap_curr.gem_type[i];
        *cstate = st->snap_curr.gem_state[i];
        *timer = st->snap_curr.gem_timer[i];
    } else {
        const Collectible *item = &st->game.collectibles[i];
        *x = item->x;
        *y = item->y;
        *type = item->type;
        *cstate = item->state;
        *timer = item->pickup_timer;
    }
}

void render_player(const AppState *st, int i, float *x, float *y,
                   int8_t *facing, uint8_t *score, uint8_t *card_id,
                   uint8_t *status_flags) {
    if (st->online && st->snap_count > 0 && i == 1 - st->local_player) {
        float a = st->interp_alpha;
        *x = st->snap_prev.x + (st->snap_curr.x - st->snap_prev.x) * a;
        *y = st->snap_prev.y + (st->snap_curr.y - st->snap_prev.y) * a;
        *facing = st->snap_curr.facing;
        *score = st->snap_curr.score;
        *card_id = st->snap_curr.card_id;
        *status_flags = st->snap_curr.status_flags;
    } else {
        const PlayerState *p = &st->game.players[i];
        *x = p->x;
        *y = p->y;
        *facing = p->facing;
        *score = p->score;
        *card_id = p->card_id;
        *status_flags = p->status_flags;
    }
}

void card_color(uint8_t card_id, uint8_t *r, uint8_t *g, uint8_t *b) {
    switch (card_id) {
    case CARD_SURVOLTAGE:  *r = 255; *g = 220; *b = 60;  break;
    case CARD_BROUILLAGE:  *r = 180; *g = 80;  *b = 255; break;
    case CARD_ONDE_CHOC:   *r = 90;  *g = 220; *b = 255; break;
    case CARD_METEORE:     *r = 255; *g = 80;  *b = 80;  break;
    default:               *r = 60;  *g = 70;  *b = 90;  break;
    }
}

void overlay_rect(const AppState *st, float *ox, float *oy, float *w, float *h) {
    float ow = st->view_w * 0.8f;
    float oh = ow * MAP_HEIGHT / MAP_WIDTH;
    if (oh > st->view_h * 0.8f) {
        oh = st->view_h * 0.8f;
        ow = oh * MAP_WIDTH / MAP_HEIGHT;
    }
    *w = ow;
    *h = oh;
    *ox = st->view_ox + (st->view_w - ow) * 0.5f;
    *oy = st->view_oy + (st->view_h - oh) * 0.5f;
}

/* ---------- monde ---------- */

/* Lit l'état d'une zone Météore : snapshots interpolés en ligne, sinon simulation locale */
static void zone_state(const AppState *st, int i, float *zx, float *zy, uint8_t *zs, uint16_t *zt) {
    if (st->online && st->snap_count > 0) {
        *zx = st->snap_curr.zone_x[i];
        *zy = st->snap_curr.zone_y[i];
        *zs = st->snap_curr.zone_state[i];
        *zt = st->snap_curr.zone_timer[i];
    } else {
        *zx = st->game.zones[i].x;
        *zy = st->game.zones[i].y;
        *zs = st->game.zones[i].state;
        *zt = st->game.zones[i].timer;
    }
}

void render_world(const AppState *state) {
    SDL_Renderer *r = state->renderer;
    const float s = world_scale(state);
    const float ts = TILE_SIZE * s;

    /* 0. Météores en approche, en arrière-plan : elles descendent du haut de
     *    l'écran vers leur point d'impact pendant la phase d'alerte */
    for (int i = 0; i < MAX_ZONES; i++) {
        float zx, zy;
        uint8_t zs;
        uint16_t zt;
        zone_state(state, i, &zx, &zy, &zs, &zt);
        if (zs != 1 || !T.icon[CARD_METEORE]) continue;
        float p = 1.0f - (float)zt / (float)METEOR_ALERT_TICKS; /* 0 -> 1 */
        float sz = (20.0f + 20.0f * p) * s;
        SDL_FRect m = {
            to_screen_x(state, zx, s) - sz * 0.5f,
            to_screen_y(state, zy, s) - sz * 0.5f - 260.0f * (1.0f - p) * s,
            sz, sz
        };
        SDL_RenderTexture(r, T.icon[CARD_METEORE], NULL, &m);
    }

    /* 1. Tuiles visibles (culling sur l'étendue couverte par la caméra) */
    int c_start = (int)(state->cam_x / TILE_SIZE);
    int c_end   = (int)((state->cam_x + state->cam_w) / TILE_SIZE) + 1;
    int r_start = (int)(state->cam_y / TILE_SIZE);
    int r_end   = (int)((state->cam_y + state->cam_h) / TILE_SIZE) + 1;

    if (c_start < 0) c_start = 0;
    if (r_start < 0) r_start = 0;
    if (c_end >= MAP_COLS) c_end = MAP_COLS - 1;
    if (r_end >= MAP_ROWS) r_end = MAP_ROWS - 1;

    for (int rr = r_start; rr <= r_end; rr++) {
        for (int c = c_start; c <= c_end; c++) {
            uint8_t tile = state->game.map.tiles[rr][c];
            if (tile == TILE_EMPTY) continue;

            SDL_FRect rect = {
                to_screen_x(state, c * TILE_SIZE, s),
                to_screen_y(state, rr * TILE_SIZE, s),
                ts, ts
            };
            if (tile == TILE_SOLID) {
                /* herbe si la tuile du dessus est libre, sinon terre */
                SDL_Texture *tex = (rr > 0 && state->game.map.tiles[rr - 1][c] == TILE_SOLID)
                                       ? T.tile_dirt : T.tile_grass;
                if (tex) {
                    SDL_RenderTexture(r, tex, NULL, &rect);
                } else {
                    SDL_SetRenderDrawColor(r, 60, 160, 70, 255);
                    SDL_RenderFillRect(r, &rect);
                }
            } else if (tile == TILE_PLATFORM) {
                SDL_FRect plat = { rect.x, rect.y, ts, 10.0f * s };
                if (T.tile_platform) {
                    SDL_RenderTexture(r, T.tile_platform, NULL, &rect);
                } else {
                    SDL_SetRenderDrawColor(r, 150, 100, 55, 255);
                    SDL_RenderFillRect(r, &plat);
                }
            }
        }
    }

    /* 2. Collectibles (gemmes et cartes) */
    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        float ix, iy;
        uint8_t itype, istate;
        uint16_t itimer;
        render_collectible(state, i, &ix, &iy, &itype, &istate, &itimer);
        if (istate == COLLECTIBLE_INACTIVE) continue;

        /* Clignotement pendant l'invulnérabilité qui suit une éjection */
        if (itimer > 0 && ((itimer / 4) % 2 == 0)) {
            continue;
        }

        SDL_FRect gem = {
            to_screen_x(state, ix, s),
            to_screen_y(state, iy, s),
            COLLECTIBLE_SIZE * s,
            COLLECTIBLE_SIZE * s
        };
        SDL_Texture *tex = (itype == COLLECTIBLE_CARD) ? T.card : T.gem;
        if (tex) {
            SDL_RenderTexture(r, tex, NULL, &gem);
        } else {
            if (itype == COLLECTIBLE_CARD) SDL_SetRenderDrawColor(r, 150, 80, 220, 255);
            else                           SDL_SetRenderDrawColor(r, 50, 235, 165, 255);
            SDL_RenderFillRect(r, &gem);
        }
    }

    /* 2b. Projectiles (Onde de choc : boule bleue) */
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        float px, py;
        uint8_t active;
        if (state->online && state->snap_count > 0) {
            px = state->snap_curr.proj_x[i];
            py = state->snap_curr.proj_y[i];
            active = state->snap_curr.proj_active[i];
        } else {
            px = state->game.projectiles[i].x;
            py = state->game.projectiles[i].y;
            active = state->game.projectiles[i].active;
        }
        if (!active) continue;

        float sz = PROJECTILE_W * 1.5f * s;
        SDL_FRect pr = {
            to_screen_x(state, px + PROJECTILE_W * 0.5f, s) - sz * 0.5f,
            to_screen_y(state, py + PROJECTILE_H * 0.5f, s) - sz * 0.5f,
            sz, sz
        };
        if (T.icon[CARD_ONDE_CHOC]) {
            SDL_RenderTexture(r, T.icon[CARD_ONDE_CHOC], NULL, &pr);
        } else {
            SDL_SetRenderDrawColor(r, 90, 220, 255, 255);
            SDL_RenderFillRect(r, &pr);
        }
    }

    /* 2c. Zones de la Frappe Météore : alerte au sol, puis explosion */
    for (int i = 0; i < MAX_ZONES; i++) {
        float zx, zy;
        uint8_t zs;
        uint16_t zt;
        zone_state(state, i, &zx, &zy, &zs, &zt);
        if (zs == 0) continue;

        SDL_FRect zr = {
            to_screen_x(state, zx - METEOR_RADIUS, s),
            to_screen_y(state, zy - METEOR_RADIUS, s),
            METEOR_RADIUS * 2.0f * s,
            METEOR_RADIUS * 2.0f * s
        };
        if (zs == 1) {
            SDL_SetRenderDrawColor(r, 255, 70, 70, 200);
            SDL_RenderRect(r, &zr);
        } else {
            SDL_SetRenderDrawColor(r, 255, 140, 40, 230);
            SDL_RenderFillRect(r, &zr);
        }
    }

    /* 3. Joueurs */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        float px, py;
        int8_t facing;
        uint8_t score, card_id, status_flags;
        render_player(state, i, &px, &py, &facing, &score, &card_id, &status_flags);
        (void)score; (void)card_id;

        SDL_FRect body = {
            to_screen_x(state, px, s),
            to_screen_y(state, py, s),
            PLAYER_W * s,
            PLAYER_H * s
        };

        if (T.player[i]) {
            SDL_RenderTextureRotated(r, T.player[i], NULL, &body, 0.0,
                                     NULL, facing < 0 ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
        } else {
            if (i == 0) SDL_SetRenderDrawColor(r, 70, 165, 255, 255);
            else        SDL_SetRenderDrawColor(r, 255, 145, 65, 255);
            SDL_RenderFillRect(r, &body);
            float eye_x = (facing > 0) ? (body.x + body.w - 8.0f * s) : (body.x + 2.0f * s);
            SDL_FRect eye = { eye_x, body.y + 10.0f * s, 6.0f * s, 6.0f * s };
            SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
            SDL_RenderFillRect(r, &eye);
        }

        /* Contour rouge bref quand le joueur vient de se prendre un coup */
        if (state->hit_flash[i] > 0) {
            SDL_SetRenderDrawColor(r, 255, 60, 50, 255);
            SDL_RenderRect(r, &body);
        }

        /* Contours d'effets : avertissement brouillage (clignote), survoltage,
         * brouillage actif, étourdi */
        if ((status_flags & STATUS_BROUILLAGE_WARN) && ((state->game.tick / 6) % 2 == 0)) {
            SDL_SetRenderDrawColor(r, 180, 80, 255, 255);
            SDL_RenderRect(r, &body);
        } else if (status_flags & STATUS_SURVOLTAGE) {
            SDL_SetRenderDrawColor(r, 255, 220, 60, 255);
            SDL_RenderRect(r, &body);
        } else if (status_flags & STATUS_BROUILLAGE) {
            SDL_SetRenderDrawColor(r, 180, 80, 255, 255);
            SDL_RenderRect(r, &body);
        } else if (status_flags & STATUS_STUN) {
            SDL_SetRenderDrawColor(r, 200, 200, 210, 255);
            SDL_RenderRect(r, &body);
        }
    }
}

void render_minimap(const AppState *state) {
    SDL_Renderer *r = state->renderer;
    float k = ui_k(state);
    float mm_w = MINIMAP_W * k;
    float mm_h = MINIMAP_H * k;
    float mm_m = MINIMAP_MARGIN * k;
    float mm_x = state->view_ox + state->view_w - mm_w - mm_m;
    float mm_y = state->view_oy + mm_m;
    float scale_x = mm_w / MAP_WIDTH;
    float scale_y = mm_h / MAP_HEIGHT;
    float dot_g = 4.0f * k + 0.5f;
    float dot_p = 6.0f * k + 0.5f;

    SDL_FRect bg = { mm_x, mm_y, mm_w, mm_h };
    SDL_SetRenderDrawColor(r, 12, 16, 24, 210);
    SDL_RenderFillRect(r, &bg);

    float tile_w = TILE_SIZE * scale_x;
    float tile_h = TILE_SIZE * scale_y;

    for (int rr = 0; rr < MAP_ROWS; rr++) {
        for (int c = 0; c < MAP_COLS; c++) {
            uint8_t tile = state->game.map.tiles[rr][c];
            if (tile == TILE_EMPTY) continue;

            SDL_FRect tr = {
                mm_x + c * tile_w,
                mm_y + rr * tile_h,
                tile_w + 0.5f,
                (tile == TILE_PLATFORM) ? (tile_h * 0.5f + 0.5f) : (tile_h + 0.5f)
            };

            if (tile == TILE_SOLID) SDL_SetRenderDrawColor(r, 85, 160, 90, 255);
            else                    SDL_SetRenderDrawColor(r, 190, 140, 85, 255);
            SDL_RenderFillRect(r, &tr);
        }
    }

    /* Points des collectibles (gemmes vertes, cartes violettes) */
    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        float ix, iy;
        uint8_t itype, istate;
        uint16_t itimer;
        render_collectible(state, i, &ix, &iy, &itype, &istate, &itimer);
        if (istate == COLLECTIBLE_INACTIVE) continue;

        SDL_FRect gdot = {
            mm_x + (ix + COLLECTIBLE_SIZE * 0.5f) * scale_x - dot_g * 0.5f,
            mm_y + (iy + COLLECTIBLE_SIZE * 0.5f) * scale_y - dot_g * 0.5f,
            dot_g, dot_g
        };
        if (itype == COLLECTIBLE_CARD) SDL_SetRenderDrawColor(r, 190, 110, 255, 255);
        else                           SDL_SetRenderDrawColor(r, 50, 245, 175, 255);
        SDL_RenderFillRect(r, &gdot);
    }

    /* cadre de la caméra */
    SDL_FRect cam_rect = {
        mm_x + state->cam_x * scale_x,
        mm_y + state->cam_y * scale_y,
        state->cam_w * scale_x,
        state->cam_h * scale_y
    };
    SDL_SetRenderDrawColor(r, 255, 255, 255, 110);
    SDL_RenderRect(r, &cam_rect);

    for (int i = 0; i < MAX_PLAYERS; i++) {
        float px, py;
        int8_t facing;
        uint8_t score, card_id, status_flags;
        render_player(state, i, &px, &py, &facing, &score, &card_id, &status_flags);
        (void)facing; (void)score; (void)card_id; (void)status_flags;

        SDL_FRect dot = {
            mm_x + (px + PLAYER_W * 0.5f) * scale_x - dot_p * 0.5f,
            mm_y + (py + PLAYER_H * 0.5f) * scale_y - dot_p * 0.5f,
            dot_p, dot_p
        };
        if (i == 0) SDL_SetRenderDrawColor(r, 70, 185, 255, 255);
        else        SDL_SetRenderDrawColor(r, 255, 145, 65, 255);
        SDL_RenderFillRect(r, &dot);
    }

    SDL_SetRenderDrawColor(r, 160, 180, 210, 255);
    SDL_RenderRect(r, &bg);
}

void render_meteor_overlay(const AppState *state) {
    if (!state->meteor_targeting) return;
    SDL_Renderer *r = state->renderer;

    float ox, oy, ow, oh;
    overlay_rect(state, &ox, &oy, &ow, &oh);

    SDL_FRect bg = { ox, oy, ow, oh };
    SDL_SetRenderDrawColor(r, 8, 10, 18, 240);
    SDL_RenderFillRect(r, &bg);

    float sx = ow / MAP_WIDTH;
    float sy = oh / MAP_HEIGHT;

    for (int rr = 0; rr < MAP_ROWS; rr++) {
        for (int c = 0; c < MAP_COLS; c++) {
            uint8_t t = state->game.map.tiles[rr][c];
            if (t == TILE_EMPTY) continue;
            SDL_FRect tr = {
                ox + c * TILE_SIZE * sx,
                oy + rr * TILE_SIZE * sy,
                TILE_SIZE * sx + 0.5f,
                (t == TILE_PLATFORM ? TILE_SIZE * sy * 0.5f : TILE_SIZE * sy) + 0.5f
            };
            if (t == TILE_SOLID) SDL_SetRenderDrawColor(r, 85, 160, 90, 255);
            else                SDL_SetRenderDrawColor(r, 190, 140, 85, 255);
            SDL_RenderFillRect(r, &tr);
        }
    }

    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        float ix, iy;
        uint8_t itype, istate;
        uint16_t itimer;
        render_collectible(state, i, &ix, &iy, &itype, &istate, &itimer);
        if (istate == COLLECTIBLE_INACTIVE) continue;
        SDL_FRect g = {
            ox + (ix + COLLECTIBLE_SIZE * 0.5f) * sx - 2.0f,
            oy + (iy + COLLECTIBLE_SIZE * 0.5f) * sy - 2.0f,
            4.0f, 4.0f
        };
        SDL_SetRenderDrawColor(r, itype == COLLECTIBLE_CARD ? 220 : 50,
                               itype == COLLECTIBLE_CARD ? 130 : 245,
                               itype == COLLECTIBLE_CARD ? 255 : 175, 255);
        SDL_RenderFillRect(r, &g);
    }

    /* zones déjà annoncées */
    for (int i = 0; i < MAX_ZONES; i++) {
        float zx, zy;
        uint8_t zs;
        uint16_t zt;
        zone_state(state, i, &zx, &zy, &zs, &zt);
        if (zs == 0) continue;
        SDL_FRect zr = { ox + (zx - METEOR_RADIUS) * sx, oy + (zy - METEOR_RADIUS) * sy,
                         METEOR_RADIUS * 2.0f * sx, METEOR_RADIUS * 2.0f * sy };
        SDL_SetRenderDrawColor(r, 255, 70, 70, 220);
        SDL_RenderRect(r, &zr);
    }

    /* rayon d'impact que l'on va déclencher */
    float rad_x = METEOR_RADIUS * sx;
    float rad_y = METEOR_RADIUS * sy;
    if (rad_x < 3.0f) rad_x = 3.0f;
    if (rad_y < 3.0f) rad_y = 3.0f;

    for (int i = 0; i < MAX_PLAYERS; i++) {
        float px, py;
        int8_t facing;
        uint8_t score, card_id, status_flags;
        render_player(state, i, &px, &py, &facing, &score, &card_id, &status_flags);
        (void)facing; (void)score; (void)card_id; (void)status_flags;
        SDL_FRect d = {
            ox + (px + PLAYER_W * 0.5f) * sx - 4.0f,
            oy + (py + PLAYER_H * 0.5f) * sy - 4.0f,
            8.0f, 8.0f
        };
        if (i == 0) SDL_SetRenderDrawColor(r, 70, 185, 255, 255);
        else        SDL_SetRenderDrawColor(r, 255, 145, 65, 255);
        SDL_RenderFillRect(r, &d);
    }

    SDL_SetRenderDrawColor(r, 255, 80, 80, 255);
    SDL_RenderRect(r, &bg);
}

void render_hud(const AppState *state) {
    SDL_Renderer *r = state->renderer;
    float k = ui_k(state);

    /* Jauge de 10 gemmes en haut à gauche de la vue, pour chaque joueur */
    for (int p_idx = 0; p_idx < MAX_PLAYERS; p_idx++) {
        float row_y = state->view_oy + (16.0f + p_idx * 26.0f) * k;
        float bx = state->view_ox + 16.0f * k;

        SDL_FRect badge = { bx, row_y, 18.0f * k, 18.0f * k };
        if (p_idx == 0) SDL_SetRenderDrawColor(r, 70, 165, 255, 255);
        else            SDL_SetRenderDrawColor(r, 255, 145, 65, 255);
        SDL_RenderFillRect(r, &badge);

        float pscore_x, pscore_y;
        int8_t pscore_facing;
        uint8_t pscore, pcard, pstatus;
        render_player(state, p_idx, &pscore_x, &pscore_y, &pscore_facing, &pscore, &pcard, &pstatus);
        (void)pscore_x; (void)pscore_y; (void)pscore_facing; (void)pstatus;
        {
            uint8_t cr, cg, cb;
            card_color(pcard, &cr, &cg, &cb);
            SDL_FRect cardc = { bx, row_y, 8.0f * k, 8.0f * k };
            SDL_SetRenderDrawColor(r, cr, cg, cb, 255);
            SDL_RenderFillRect(r, &cardc);
        }

        for (int s = 0; s < TARGET_SCORE; s++) {
            SDL_FRect slot = { bx + (26.0f + s * 22.0f) * k, row_y, 18.0f * k, 18.0f * k };
            if (s < pscore) {
                SDL_SetRenderDrawColor(r, 50, 235, 165, 255);
                SDL_RenderFillRect(r, &slot);
            } else {
                SDL_SetRenderDrawColor(r, 160, 180, 210, 140);
                SDL_RenderRect(r, &slot);
            }
        }
    }
}

/* ---------- effets plein écran de la vue (dans le clip) ---------- */

void render_effects(const AppState *state) {
    SDL_Renderer *r = state->renderer;
    const PlayerState *me = &state->game.players[state->local_player];
    const float k = ui_k(state);

    /* Brouillage : carrés violets aléatoires, de plus en plus nombreux pendant
     * l'avertissement de 2 s, puis soutenus pendant l'inversion */
    float glitch = 0.0f;
    if (me->status_flags & STATUS_BROUILLAGE_WARN) {
        glitch = 1.0f - (float)me->t_brouillage_warn / (float)BROUILLAGE_WARN_TICKS;
    } else if (me->status_flags & STATUS_BROUILLAGE) {
        glitch = (me->t_brouillage < 30) ? (float)me->t_brouillage / 30.0f : 1.0f;
    }
    if (glitch > 0.0f) {
        int n = (int)(2.0f + glitch * 24.0f);
        int vw = (int)state->view_w;
        int vh = (int)state->view_h;
        for (int i = 0; i < n; i++) {
            float gs = (6.0f + (float)(rand() % 18)) * k;
            SDL_FRect gr = {
                state->view_ox + (float)(rand() % vw),
                state->view_oy + (float)(rand() % vh),
                gs, gs * 0.6f
            };
            SDL_SetRenderDrawColor(r, 170, 70, 255, (Uint8)(70.0f + glitch * 110.0f));
            SDL_RenderFillRect(r, &gr);
        }
    }

    /* Survoltage : voile orange + petits éclairs jaunes */
    if (me->status_flags & STATUS_SURVOLTAGE) {
        SDL_FRect view = { state->view_ox, state->view_oy, state->view_w, state->view_h };
        SDL_SetRenderDrawColor(r, 255, 140, 0, 40);
        SDL_RenderFillRect(r, &view);
        SDL_SetRenderDrawColor(r, 255, 230, 80, 220);
        int vw = (int)state->view_w;
        int vh = (int)state->view_h;
        for (int i = 0; i < 8; i++) {
            float ex = state->view_ox + (float)(rand() % vw);
            float ey = state->view_oy + (float)(rand() % vh);
            for (int seg = 0; seg < 4; seg++) {
                SDL_FRect e = { ex, ey, (3.0f + (float)(rand() % 5)) * k, 3.0f * k };
                SDL_RenderFillRect(r, &e);
                ex += (6.0f + (float)(rand() % 8)) * k;
                ey += (float)((rand() % 9) - 4) * k;
            }
        }
    }
}
