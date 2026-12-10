#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <string.h>
#include "shared/game_state.h"
#include "shared/physics.h"
#include "client/network.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#define SCREEN_W 1280.0f
#define SCREEN_H 720.0f

#define MINIMAP_W      260.0f
#define MINIMAP_H      146.0f
#define MINIMAP_MARGIN 16.0f

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    GameState game;
    Uint64 last_ticks_ns;
    float accumulator;
    float cam_x;
    float cam_y;
    int focus_player;
    /* --- Réseau (Étape 7) --- */
    int online;          /* 1 si connecté à un serveur */
    int started;         /* 1 quand le serveur a lancé la partie */
    int local_player;    /* index du joueur local (0 ou 1) */
    uint32_t client_tick;
    SentInput history[NET_HISTORY_SIZE]; /* inputs envoyés, pour la réconciliation */
    uint8_t remote_buttons;               /* derniers boutons connus de l'adversaire */
    SnapshotView snap_prev;               /* 2 derniers snapshots reçus */
    SnapshotView snap_curr;
    int snap_count;
    Uint64 snap_curr_time_ns;
    float interp_alpha;                   /* alpha d'interpolation [0..1] */
    char room_code[8];
    char want_action[16];                 /* "create" ou "join" (paramètres d'URL) */
    char want_code[8];
    /* --- Étape 8 : ciblage Frappe Météore --- */
    int meteor_targeting;                 /* mini-map agrandie ouverte */
    int targeting_player;                 /* joueur qui choisit la cible */
    int fire_player;                      /* one-shot : tick portant BTN_USE_CARD + cible (-1 = aucun) */
    uint16_t fire_tx, fire_ty;
} AppState;

static float clampf(float v, float min_v, float max_v) {
    if (v < min_v) return min_v;
    if (v > max_v) return max_v;
    return v;
}

static void read_local_inputs(PlayerInput inputs[MAX_PLAYERS]) {
    const bool *keys = SDL_GetKeyboardState(NULL);

    inputs[0].buttons = 0;
    if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_Q]) inputs[0].buttons |= BTN_LEFT;
    if (keys[SDL_SCANCODE_D])                         inputs[0].buttons |= BTN_RIGHT;
    if (keys[SDL_SCANCODE_S])                         inputs[0].buttons |= BTN_DOWN;
    if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_Z] || keys[SDL_SCANCODE_SPACE]) {
        inputs[0].buttons |= BTN_JUMP;
    }
    if (keys[SDL_SCANCODE_E])                         inputs[0].buttons |= BTN_USE_CARD;

    inputs[1].buttons = 0;
    if (keys[SDL_SCANCODE_LEFT])  inputs[1].buttons |= BTN_LEFT;
    if (keys[SDL_SCANCODE_RIGHT]) inputs[1].buttons |= BTN_RIGHT;
    if (keys[SDL_SCANCODE_DOWN])  inputs[1].buttons |= BTN_DOWN;
    if (keys[SDL_SCANCODE_UP])    inputs[1].buttons |= BTN_JUMP;
    if (keys[SDL_SCANCODE_RSHIFT]) inputs[1].buttons |= BTN_USE_CARD;
}

static void update_camera(AppState *state, float dt, bool instant) {
    const PlayerState *target = &state->game.players[state->focus_player];
    float desired_x = (target->x + PLAYER_W * 0.5f) - SCREEN_W * 0.5f;
    float desired_y = (target->y + PLAYER_H * 0.5f) - SCREEN_H * 0.5f;

    desired_x = clampf(desired_x, 0.0f, MAP_WIDTH - SCREEN_W);
    desired_y = clampf(desired_y, 0.0f, MAP_HEIGHT - SCREEN_H);

    if (instant) {
        state->cam_x = desired_x;
        state->cam_y = desired_y;
    } else {
        float smooth = 1.0f - SDL_expf(-10.0f * dt);
        state->cam_x += (desired_x - state->cam_x) * smooth;
        state->cam_y += (desired_y - state->cam_y) * smooth;
    }
}

/* --- Réseau (Étape 7) : paramètres d'URL ?host=&create=1 ou ?code=XXXX --- */

#ifdef __EMSCRIPTEN__
static void read_query_string(char *out, int maxlen) {
    EM_ASM({
        var qs = location.search || "";
        if (qs.charAt(0) === "?") qs = qs.substring(1); /* query_param attend sans '?' */
        var n = Math.min(qs.length, $1 - 1);
        for (var i = 0; i < n; i++) HEAPU8[$0 + i] = qs.charCodeAt(i);
        HEAPU8[$0 + n] = 0;
    }, out, maxlen);
}

static void read_hostname(char *out, int maxlen) {
    EM_ASM({
        var h = location.hostname || 'localhost';
        var n = Math.min(h.length, $1 - 1);
        for (var i = 0; i < n; i++) HEAPU8[$0 + i] = h.charCodeAt(i);
        HEAPU8[$0 + n] = 0;
    }, out, maxlen);
}

static void set_tab_title(const char *txt) {
    EM_ASM({
        var s = "";
        for (var i = 0; HEAPU8[$0 + i]; i++) s += String.fromCharCode(HEAPU8[$0 + i]);
        document.title = s;
    }, txt);
}
#endif

static void query_param(const char *qs, const char *key, char *out, int out_max) {
    size_t klen = strlen(key);
    const char *p = qs;
    out[0] = 0;
    while ((p = strstr(p, key)) != NULL) {
        if ((p == qs || p[-1] == '&') && p[klen] == '=') {
            p += klen + 1;
            int i = 0;
            while (*p && *p != '&' && i < out_max - 1) {
                out[i++] = *p++;
            }
            out[i] = 0;
            return;
        }
        p += klen;
    }
}

/* --- Callbacks WebSocket (thread principal) --- */

static void on_net_open(void *ctx) {
    AppState *st = (AppState *)ctx;
    if (strcmp(st->want_action, "create") == 0) {
        net_send_text("{\"type\":\"create\"}");
    } else {
        char msg[64];
        snprintf(msg, sizeof msg, "{\"type\":\"join\",\"code\":\"%s\"}", st->want_code);
        net_send_text(msg);
    }
}

static void on_net_text(void *ctx, const char *msg, int len) {
    AppState *st = (AppState *)ctx;
    char buf[256];
    if (len <= 0 || len >= (int)sizeof buf) return;
    memcpy(buf, msg, (size_t)len);
    buf[len] = 0;
    SDL_Log("[net] << %s", buf);

    if (strstr(buf, "\"type\":\"room\"")) {
        const char *c = strstr(buf, "\"code\":\"");
        if (c && strlen(c) >= 12) {
            memcpy(st->room_code, c + 8, 4);
            st->room_code[4] = 0;
        }
        const char *p = strstr(buf, "\"player\":");
        if (p && p[9] >= '0' && p[9] <= '9') {
            st->local_player = p[9] - '0';
        }
        st->online = 1;
#ifdef __EMSCRIPTEN__
        char title[48];
        snprintf(title, sizeof title, "Unbothered - salon %s", st->room_code);
        set_tab_title(title);
#endif
    } else if (strstr(buf, "\"type\":\"start\"")) {
        st->started = 1;
        physics_init(&st->game);
        st->client_tick = 0;
        st->snap_count = 0;
        st->remote_buttons = 0;
        update_camera(st, 0.0f, true);
        SDL_Log("[net] partie démarrée, joueur local = %d", st->local_player);
    } else if (strstr(buf, "\"type\":\"error\"")) {
        SDL_Log("[net] erreur de salon, retour en mode local");
        st->online = 0;
        st->started = 0;
    } else if (strstr(buf, "\"type\":\"opponent_left\"")) {
        SDL_Log("[net] l'adversaire a quitté la salle");
        st->started = 0;
    }
}

static void on_net_binary(void *ctx, const uint8_t *data, int len) {
    AppState *st = (AppState *)ctx;
    if (!st->started) return;
    if (len < SNAPSHOT_SIZE || data[0] != SNAPSHOT_MSG_TYPE) return;

    /* 1. Vues d'interpolation pour le joueur adverse et les gemmes */
    st->snap_prev = st->snap_curr;
    uint32_t ack = net_unpack_snapshot(data, len, &st->game, &st->snap_curr, 1 - st->local_player);
    if (st->snap_count == 0) {
        st->snap_prev = st->snap_curr;
    }
    st->snap_count++;
    st->snap_curr_time_ns = SDL_GetTicksNS();

    /* 2. Derniers boutons connus de l'adversaire (rejoués pendant la prédiction) */
    st->remote_buttons = data[SNAP_OFF_INPUTS + (1 - st->local_player)];

    /* 3. Réconciliation : net_unpack_snapshot a restauré l'état serveur dans
     *    st->game ; on rejoue les inputs locaux non acquittés (ack+1 .. client_tick-1) */
    uint32_t first = ack + 1;
    uint32_t max_replay = (st->client_tick > NET_HISTORY_SIZE) ? st->client_tick - NET_HISTORY_SIZE : 0;
    if (first < max_replay) first = max_replay;
    for (uint32_t t = first; t < st->client_tick; t++) {
        PlayerInput ins[MAX_PLAYERS];
        memset(ins, 0, sizeof ins);
        const SentInput *s = &st->history[t % NET_HISTORY_SIZE];
        ins[st->local_player].buttons = s->buttons;
        ins[st->local_player].target_x = s->target_x;
        ins[st->local_player].target_y = s->target_y;
        ins[1 - st->local_player].buttons = st->remote_buttons;
        physics_step(&st->game, ins, FIXED_DT);
    }
}

static void on_net_close(void *ctx, int code) {
    (void)ctx;
    SDL_Log("[net] connexion fermée (code %d)", code);
}

/* --- Helpers de rendu : interpolation en ligne, prédiction locale sinon --- */

static void render_collectible(const AppState *st, int i, float *x, float *y,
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

static void render_player(const AppState *st, int i, float *x, float *y,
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

/* Couleur associée à chaque carte (badge HUD) */
static void card_color(uint8_t card_id, uint8_t *r, uint8_t *g, uint8_t *b) {
    switch (card_id) {
    case CARD_SURVOLTAGE:  *r = 255; *g = 220; *b = 60;  break; /* jaune */
    case CARD_BROUILLAGE:  *r = 180; *g = 80;  *b = 255; break; /* violet */
    case CARD_ONDE_CHOC:   *r = 90;  *g = 220; *b = 255; break; /* cyan */
    case CARD_METEORE:     *r = 255; *g = 80;  *b = 80;  break; /* rouge */
    default:               *r = 60;  *g = 70;  *b = 90;  break; /* aucune */
    }
}

static void render_world(const AppState *state) {
    /* 1. Tuiles visibles */
    int c_start = (int)(state->cam_x / TILE_SIZE);
    int c_end   = (int)((state->cam_x + SCREEN_W) / TILE_SIZE) + 1;
    int r_start = (int)(state->cam_y / TILE_SIZE);
    int r_end   = (int)((state->cam_y + SCREEN_H) / TILE_SIZE) + 1;

    if (c_start < 0) c_start = 0;
    if (r_start < 0) r_start = 0;
    if (c_end >= MAP_COLS) c_end = MAP_COLS - 1;
    if (r_end >= MAP_ROWS) r_end = MAP_ROWS - 1;

    for (int r = r_start; r <= r_end; r++) {
        for (int c = c_start; c <= c_end; c++) {
            uint8_t tile = state->game.map.tiles[r][c];
            if (tile == TILE_EMPTY) continue;

            float screen_x = c * TILE_SIZE - state->cam_x;
            float screen_y = r * TILE_SIZE - state->cam_y;

            if (tile == TILE_SOLID) {
                SDL_FRect rect = { screen_x, screen_y, TILE_SIZE, TILE_SIZE };
                SDL_SetRenderDrawColor(state->renderer, 58, 72, 92, 255);
                SDL_RenderFillRect(state->renderer, &rect);
            } else if (tile == TILE_PLATFORM) {
                SDL_FRect plat = { screen_x, screen_y, TILE_SIZE, 10.0f };
                SDL_SetRenderDrawColor(state->renderer, 118, 152, 186, 255);
                SDL_RenderFillRect(state->renderer, &plat);
            }
        }
    }

    /* 2. Collectibles (gemmes) */
    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        float ix, iy;
        uint8_t itype, istate;
        uint16_t itimer;
        render_collectible(state, i, &ix, &iy, &itype, &istate, &itimer);
        if (istate == COLLECTIBLE_INACTIVE) continue;

        /* Clignotement visuel pendant le délai d'invulnérabilité après éjection */
        if (itimer > 0 && ((itimer / 4) % 2 == 0)) {
            continue;
        }

        SDL_FRect gem = {
            ix - state->cam_x,
            iy - state->cam_y,
            COLLECTIBLE_SIZE,
            COLLECTIBLE_SIZE
        };
        SDL_SetRenderDrawColor(state->renderer, 50, 235, 165, 255);
        SDL_RenderFillRect(state->renderer, &gem);

        SDL_FRect shine = { gem.x + 5.0f, gem.y + 5.0f, COLLECTIBLE_SIZE - 10.0f, COLLECTIBLE_SIZE - 10.0f };
        SDL_SetRenderDrawColor(state->renderer, 210, 255, 240, 255);
        SDL_RenderFillRect(state->renderer, &shine);
    }

    /* 2b. Projectiles (Onde de choc) et zones (Frappe Météore) — Étape 8 */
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

        SDL_FRect r = { px - state->cam_x, py - state->cam_y, PROJECTILE_W, PROJECTILE_H };
        SDL_SetRenderDrawColor(state->renderer, 90, 220, 255, 255);
        SDL_RenderFillRect(state->renderer, &r);
    }

    for (int i = 0; i < MAX_ZONES; i++) {
        float zx, zy;
        uint8_t zs;
        if (state->online && state->snap_count > 0) {
            zx = state->snap_curr.zone_x[i];
            zy = state->snap_curr.zone_y[i];
            zs = state->snap_curr.zone_state[i];
        } else {
            zx = state->game.zones[i].x;
            zy = state->game.zones[i].y;
            zs = state->game.zones[i].state;
        }
        if (zs == 0) continue;

        SDL_FRect r = {
            zx - METEOR_RADIUS - state->cam_x,
            zy - METEOR_RADIUS - state->cam_y,
            METEOR_RADIUS * 2.0f,
            METEOR_RADIUS * 2.0f
        };
        if (zs == 1) { /* alerte au sol */
            SDL_SetRenderDrawColor(state->renderer, 255, 70, 70, 200);
            SDL_RenderRect(state->renderer, &r);
        } else { /* explosion */
            SDL_SetRenderDrawColor(state->renderer, 255, 140, 40, 230);
            SDL_RenderFillRect(state->renderer, &r);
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
            px - state->cam_x,
            py - state->cam_y,
            PLAYER_W,
            PLAYER_H
        };

        if (i == 0) {
            SDL_SetRenderDrawColor(state->renderer, 70, 165, 255, 255);
        } else {
            SDL_SetRenderDrawColor(state->renderer, 255, 145, 65, 255);
        }
        SDL_RenderFillRect(state->renderer, &body);

        float eye_x = (facing > 0) ? (body.x + PLAYER_W - 8.0f) : (body.x + 2.0f);
        SDL_FRect eye = { eye_x, body.y + 10.0f, 6.0f, 6.0f };
        SDL_SetRenderDrawColor(state->renderer, 255, 255, 255, 255);
        SDL_RenderFillRect(state->renderer, &eye);

        if (state->game.players[i].standing_on >= 0) {
            SDL_SetRenderDrawColor(state->renderer, 255, 255, 255, 255);
            SDL_RenderRect(state->renderer, &body);
        }

        /* Contours d'effets (Étape 8) : survoltage / brouillage / étourdi */
        if (status_flags & STATUS_SURVOLTAGE) {
            SDL_SetRenderDrawColor(state->renderer, 255, 220, 60, 255);
            SDL_RenderRect(state->renderer, &body);
        } else if (status_flags & STATUS_BROUILLAGE) {
            SDL_SetRenderDrawColor(state->renderer, 180, 80, 255, 255);
            SDL_RenderRect(state->renderer, &body);
        } else if (status_flags & STATUS_STUN) {
            SDL_SetRenderDrawColor(state->renderer, 200, 200, 210, 255);
            SDL_RenderRect(state->renderer, &body);
        }
    }
}

static void render_minimap(const AppState *state) {
    float mm_x = SCREEN_W - MINIMAP_W - MINIMAP_MARGIN;
    float mm_y = MINIMAP_MARGIN;
    float scale_x = MINIMAP_W / MAP_WIDTH;
    float scale_y = MINIMAP_H / MAP_HEIGHT;

    SDL_FRect bg = { mm_x, mm_y, MINIMAP_W, MINIMAP_H };
    SDL_SetRenderDrawColor(state->renderer, 12, 16, 24, 210);
    SDL_RenderFillRect(state->renderer, &bg);

    float tile_w = TILE_SIZE * scale_x;
    float tile_h = TILE_SIZE * scale_y;

    for (int r = 0; r < MAP_ROWS; r++) {
        for (int c = 0; c < MAP_COLS; c++) {
            uint8_t tile = state->game.map.tiles[r][c];
            if (tile == TILE_EMPTY) continue;

            SDL_FRect tr = {
                mm_x + c * tile_w,
                mm_y + r * tile_h,
                tile_w + 0.5f,
                (tile == TILE_PLATFORM) ? (tile_h * 0.5f + 0.5f) : (tile_h + 0.5f)
            };

            if (tile == TILE_SOLID) {
                SDL_SetRenderDrawColor(state->renderer, 85, 102, 128, 255);
            } else {
                SDL_SetRenderDrawColor(state->renderer, 140, 175, 210, 220);
            }
            SDL_RenderFillRect(state->renderer, &tr);
        }
    }

    /* Points des gemmes sur la mini-map */
    for (int i = 0; i < MAX_COLLECTIBLES; i++) {
        float ix, iy;
        uint8_t itype, istate;
        uint16_t itimer;
        render_collectible(state, i, &ix, &iy, &itype, &istate, &itimer);
        if (istate == COLLECTIBLE_INACTIVE) continue;

        SDL_FRect gdot = {
            mm_x + (ix + COLLECTIBLE_SIZE * 0.5f) * scale_x - 2.0f,
            mm_y + (iy + COLLECTIBLE_SIZE * 0.5f) * scale_y - 2.0f,
            4.0f,
            4.0f
        };
        SDL_SetRenderDrawColor(state->renderer, 50, 245, 175, 255);
        SDL_RenderFillRect(state->renderer, &gdot);
    }

    SDL_FRect cam_rect = {
        mm_x + state->cam_x * scale_x,
        mm_y + state->cam_y * scale_y,
        SCREEN_W * scale_x,
        SCREEN_H * scale_y
    };
    SDL_SetRenderDrawColor(state->renderer, 255, 255, 255, 110);
    SDL_RenderRect(state->renderer, &cam_rect);

    for (int i = 0; i < MAX_PLAYERS; i++) {
        float px, py;
        int8_t facing;
        uint8_t score, card_id, status_flags;
        render_player(state, i, &px, &py, &facing, &score, &card_id, &status_flags);
        (void)facing; (void)score; (void)card_id; (void)status_flags;

        SDL_FRect dot = {
            mm_x + (px + PLAYER_W * 0.5f) * scale_x - 3.0f,
            mm_y + (py + PLAYER_H * 0.5f) * scale_y - 3.0f,
            6.0f,
            6.0f
        };
        if (i == 0) {
            SDL_SetRenderDrawColor(state->renderer, 70, 185, 255, 255);
        } else {
            SDL_SetRenderDrawColor(state->renderer, 255, 145, 65, 255);
        }
        SDL_RenderFillRect(state->renderer, &dot);
    }

    SDL_SetRenderDrawColor(state->renderer, 160, 180, 210, 255);
    SDL_RenderRect(state->renderer, &bg);
}

/* --- Étape 8 : mini-map agrandie pour le ciblage de la Frappe Météore --- */

#define METEOR_OV_W 640.0f
#define METEOR_OV_H 360.0f

static void overlay_rect(float *ox, float *oy) {
    *ox = (SCREEN_W - METEOR_OV_W) * 0.5f;
    *oy = (SCREEN_H - METEOR_OV_H) * 0.5f;
}

static void render_meteor_overlay(const AppState *state) {
    if (!state->meteor_targeting) return;

    float ox, oy;
    overlay_rect(&ox, &oy);

    SDL_FRect bg = { ox, oy, METEOR_OV_W, METEOR_OV_H };
    SDL_SetRenderDrawColor(state->renderer, 8, 10, 18, 240);
    SDL_RenderFillRect(state->renderer, &bg);

    float sx = METEOR_OV_W / MAP_WIDTH;
    float sy = METEOR_OV_H / MAP_HEIGHT;

    for (int r = 0; r < MAP_ROWS; r++) {
        for (int c = 0; c < MAP_COLS; c++) {
            uint8_t t = state->game.map.tiles[r][c];
            if (t == TILE_EMPTY) continue;
            SDL_FRect tr = {
                ox + c * TILE_SIZE * sx,
                oy + r * TILE_SIZE * sy,
                TILE_SIZE * sx + 0.5f,
                (t == TILE_PLATFORM ? TILE_SIZE * sy * 0.5f : TILE_SIZE * sy) + 0.5f
            };
            if (t == TILE_SOLID) SDL_SetRenderDrawColor(state->renderer, 85, 102, 128, 255);
            else                SDL_SetRenderDrawColor(state->renderer, 140, 175, 210, 220);
            SDL_RenderFillRect(state->renderer, &tr);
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
        SDL_SetRenderDrawColor(state->renderer, itype == COLLECTIBLE_CARD ? 255 : 50,
                               itype == COLLECTIBLE_CARD ? 120 : 245,
                               itype == COLLECTIBLE_CARD ? 220 : 175, 255);
        SDL_RenderFillRect(state->renderer, &g);
    }

    for (int i = 0; i < MAX_ZONES; i++) {
        float zx, zy;
        uint8_t zs;
        if (state->online && state->snap_count > 0) {
            zx = state->snap_curr.zone_x[i]; zy = state->snap_curr.zone_y[i]; zs = state->snap_curr.zone_state[i];
        } else {
            zx = state->game.zones[i].x; zy = state->game.zones[i].y; zs = state->game.zones[i].state;
        }
        if (zs == 0) continue;
        SDL_FRect r = { ox + (zx - METEOR_RADIUS) * sx, oy + (zy - METEOR_RADIUS) * sy,
                        METEOR_RADIUS * 2.0f * sx, METEOR_RADIUS * 2.0f * sy };
        SDL_SetRenderDrawColor(state->renderer, 255, 70, 70, 220);
        SDL_RenderRect(state->renderer, &r);
    }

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
        if (i == 0) SDL_SetRenderDrawColor(state->renderer, 70, 185, 255, 255);
        else        SDL_SetRenderDrawColor(state->renderer, 255, 145, 65, 255);
        SDL_RenderFillRect(state->renderer, &d);
    }

    SDL_SetRenderDrawColor(state->renderer, 255, 80, 80, 255);
    SDL_RenderRect(state->renderer, &bg);
}

static void render_hud(const AppState *state) {
    /* Jauge de 10 gemmes en haut à gauche pour chaque joueur */
    for (int p_idx = 0; p_idx < MAX_PLAYERS; p_idx++) {
        float row_y = 16.0f + p_idx * 26.0f;

        /* Pastille couleur du joueur */
        SDL_FRect badge = { 16.0f, row_y, 18.0f, 18.0f };
        if (p_idx == 0) SDL_SetRenderDrawColor(state->renderer, 70, 165, 255, 255);
        else            SDL_SetRenderDrawColor(state->renderer, 255, 145, 65, 255);
        SDL_RenderFillRect(state->renderer, &badge);

        /* Pastille de la carte en main (coin supérieur gauche du badge) */
        float pscore_x, pscore_y;
        int8_t pscore_facing;
        uint8_t pscore, pcard, pstatus;
        render_player(state, p_idx, &pscore_x, &pscore_y, &pscore_facing, &pscore, &pcard, &pstatus);
        (void)pscore_x; (void)pscore_y; (void)pscore_facing; (void)pstatus;
        {
            uint8_t cr, cg, cb;
            card_color(pcard, &cr, &cg, &cb);
            SDL_FRect cardc = { 16.0f, row_y, 8.0f, 8.0f };
            SDL_SetRenderDrawColor(state->renderer, cr, cg, cb, 255);
            SDL_RenderFillRect(state->renderer, &cardc);
        }

        /* 10 emplacements de gemmes */
        for (int s = 0; s < TARGET_SCORE; s++) {
            SDL_FRect slot = { 42.0f + s * 22.0f, row_y, 18.0f, 18.0f };
            if (s < pscore) {
                SDL_SetRenderDrawColor(state->renderer, 50, 235, 165, 255);
                SDL_RenderFillRect(state->renderer, &slot);
            } else {
                SDL_SetRenderDrawColor(state->renderer, 160, 180, 210, 140);
                SDL_RenderRect(state->renderer, &slot);
            }
        }
    }

    /* Bannière de victoire quand un joueur atteint 10 gemmes */
    if (state->game.phase == PHASE_GAME_OVER) {
        SDL_FRect banner = { SCREEN_W * 0.5f - 220.0f, SCREEN_H * 0.5f - 60.0f, 440.0f, 120.0f };
        SDL_SetRenderDrawColor(state->renderer, 12, 16, 24, 235);
        SDL_RenderFillRect(state->renderer, &banner);

        if (state->game.winner == 0) {
            SDL_SetRenderDrawColor(state->renderer, 70, 165, 255, 255);
        } else {
            SDL_SetRenderDrawColor(state->renderer, 255, 145, 65, 255);
        }
        SDL_RenderRect(state->renderer, &banner);

        SDL_FRect crown = { SCREEN_W * 0.5f - 30.0f, SCREEN_H * 0.5f - 30.0f, 60.0f, 60.0f };
        SDL_RenderFillRect(state->renderer, &crown);
    }
}

SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("Erreur SDL_Init : %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    AppState *state = SDL_calloc(1, sizeof(AppState));
    if (!state) {
        return SDL_APP_FAILURE;
    }

    if (!SDL_CreateWindowAndRenderer("Platformer MP - Etape 5 (Gemmes & Score)",
                                     (int)SCREEN_W, (int)SCREEN_H, 0,
                                     &state->window, &state->renderer)) {
        SDL_Log("Erreur creation fenetre : %s", SDL_GetError());
        SDL_free(state);
        return SDL_APP_FAILURE;
    }

    SDL_SetRenderVSync(state->renderer, 1);
    SDL_SetRenderDrawBlendMode(state->renderer, SDL_BLENDMODE_BLEND);

    physics_init(&state->game);
    state->focus_player = 0;
    update_camera(state, 0.0f, true);

    state->last_ticks_ns = SDL_GetTicksNS();
    state->accumulator = 0.0f;

#ifdef __EMSCRIPTEN__
    /* Mode en ligne si l'URL contient ?create=1 ou ?code=XXXX (host= optionnel,
     * défaut : <hostname de la page>:8090). Sans paramètre : mode local 2 joueurs. */
    if (net_available()) {
        char qs[256];
        read_query_string(qs, sizeof qs);
        char host[128], code[8], create[4];
        query_param(qs, "host", host, sizeof host);
        query_param(qs, "code", code, sizeof code);
        query_param(qs, "create", create, sizeof create);
        SDL_Log("[net] query='%s' -> host='%s' code='%s' create='%s'", qs, host, code, create);
        if (code[0] || create[0]) {
            if (!host[0]) {
                char hostname[64];
                read_hostname(hostname, sizeof hostname);
                snprintf(host, sizeof host, "%s:8090", hostname);
            }
            char url[192];
            snprintf(url, sizeof url, "ws://%s", host);
            snprintf(state->want_action, sizeof state->want_action, "%s", create[0] ? "create" : "join");
            snprintf(state->want_code, sizeof state->want_code, "%s", code);
            NetHandlers h = { state, on_net_open, on_net_text, on_net_binary, on_net_close };
            net_set_handlers(&h);
            if (net_connect(url) == 0) {
                SDL_Log("[net] connexion à %s (action=%s, code=%s)", url, state->want_action, state->want_code);
            } else {
                SDL_Log("[net] échec de connexion à %s", url);
            }
        }
    }
#endif

    *appstate = state;
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
    AppState *state = (AppState *)appstate;

    if (event->type == SDL_EVENT_QUIT) {
        return SDL_APP_SUCCESS;
    }
    /* Étape 8 : clic sur la mini-map agrandie = cible de la Frappe Météore */
    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && state->meteor_targeting &&
        event->button.button == SDL_BUTTON_LEFT) {
        float ox, oy;
        overlay_rect(&ox, &oy);
        float wx = (event->button.x - ox) / METEOR_OV_W * MAP_WIDTH;
        float wy = (event->button.y - oy) / METEOR_OV_H * MAP_HEIGHT;
        if (wx < 0.0f) wx = 0.0f;
        if (wx >= MAP_WIDTH) wx = MAP_WIDTH - 1.0f;
        if (wy < 0.0f) wy = 0.0f;
        if (wy >= MAP_HEIGHT) wy = MAP_HEIGHT - 1.0f;
        state->fire_player = state->targeting_player;
        state->fire_tx = (uint16_t)wx;
        state->fire_ty = (uint16_t)wy;
        state->meteor_targeting = 0;
        SDL_Log("[card] cible météore (%d, %d) pour joueur %d",
                state->fire_tx, state->fire_ty, state->fire_player);
    }

    if (event->type == SDL_EVENT_KEY_DOWN) {
        if (state->online) {
            /* En ligne, le serveur est autoritaire : pas de raccourcis locaux */
            return SDL_APP_CONTINUE;
        }
        if (event->key.scancode == SDL_SCANCODE_R) {
            physics_init(&state->game);
            update_camera(state, 0.0f, true);
        } else if (event->key.scancode == SDL_SCANCODE_TAB) {
            state->focus_player = 1 - state->focus_player;
        }
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
    AppState *state = (AppState *)appstate;

    Uint64 now_ns = SDL_GetTicksNS();
    float frame_dt = (float)(now_ns - state->last_ticks_ns) / 1000000000.0f;
    state->last_ticks_ns = now_ns;

    if (frame_dt > 0.25f) {
        frame_dt = 0.25f;
    }

    state->accumulator += frame_dt;

    PlayerInput inputs[MAX_PLAYERS];
    read_local_inputs(inputs);

    /* Étape 8 : ouvrir la mini-map agrandie si un joueur a la carte Météore + USE_CARD */
    if (!state->meteor_targeting) {
        for (int p = 0; p < MAX_PLAYERS; p++) {
            if (state->online && p != state->local_player) continue;
            if ((inputs[p].buttons & BTN_USE_CARD) && state->game.players[p].card_id == CARD_METEORE) {
                state->meteor_targeting = 1;
                state->targeting_player = p;
                SDL_Log("[card] ciblage météore ouvert pour joueur %d", p);
            }
        }
    }

    while (state->accumulator >= FIXED_DT) {
        if (state->online && state->started) {
            /* Prédiction côté client : le joueur local joue WASD ou flèches,
             * l'input est historisé puis envoyé au serveur à chaque tick */
            int lp = state->local_player;
            uint8_t b = (uint8_t)(inputs[0].buttons | inputs[1].buttons);
            uint16_t tx = 0, ty = 0;
            if (state->fire_player == lp) { /* one-shot : Frappe Météore ciblée */
                b |= BTN_USE_CARD;
                tx = state->fire_tx;
                ty = state->fire_ty;
            }
            state->history[state->client_tick % NET_HISTORY_SIZE] = (SentInput){ b, tx, ty };
            inputs[lp].buttons = b;
            inputs[lp].target_x = tx;
            inputs[lp].target_y = ty;
            inputs[1 - lp].buttons = state->remote_buttons;
            physics_step(&state->game, inputs, FIXED_DT);
            net_send_input(state->client_tick, b, tx, ty);
            state->client_tick++;
            if (state->fire_player == lp) state->fire_player = -1;
        } else {
            /* Mode local : injecte la cible du clic dans l'input du joueur concerné */
            for (int p = 0; p < MAX_PLAYERS; p++) {
                if (state->fire_player == p) {
                    inputs[p].buttons |= BTN_USE_CARD;
                    inputs[p].target_x = state->fire_tx;
                    inputs[p].target_y = state->fire_ty;
                }
            }
            physics_step(&state->game, inputs, FIXED_DT);
            if (state->fire_player >= 0) state->fire_player = -1;
        }
        state->accumulator -= FIXED_DT;
    }

    if (state->online) {
        state->focus_player = state->local_player; /* caméra toujours sur le joueur local */
    }
    update_camera(state, frame_dt, false);

    /* Alpha d'interpolation entre les 2 derniers snapshots (30 Hz = 2 ticks locaux) */
    if (state->snap_count >= 2) {
        float interval_ns = 2.0f * FIXED_DT * 1000000000.0f;
        state->interp_alpha = clampf((float)(SDL_GetTicksNS() - state->snap_curr_time_ns) / interval_ns, 0.0f, 1.0f);
    } else {
        state->interp_alpha = 1.0f;
    }

    SDL_SetRenderDrawColor(state->renderer, 24, 32, 48, 255);
    SDL_RenderClear(state->renderer);

    render_world(state);
    render_minimap(state);
    render_hud(state);
    render_meteor_overlay(state); /* Étape 8 : mini-map agrandie par-dessus le reste */

    SDL_RenderPresent(state->renderer);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
    (void)result;
    AppState *state = (AppState *)appstate;

    if (state) {
        net_close();
        SDL_DestroyRenderer(state->renderer);
        SDL_DestroyWindow(state->window);
        SDL_free(state);
    }
}