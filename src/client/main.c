#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "shared/game_state.h"
#include "shared/physics.h"

#define SCREEN_W 1280.0f
#define SCREEN_H 720.0f

/* Dimensions de la mini-map en haut à droite (conserve le ratio 3200:1792) */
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
    int focus_player; /* 0 = Joueur 1, 1 = Joueur 2 (basculable avec Tab en test) */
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

    inputs[1].buttons = 0;
    if (keys[SDL_SCANCODE_LEFT])  inputs[1].buttons |= BTN_LEFT;
    if (keys[SDL_SCANCODE_RIGHT]) inputs[1].buttons |= BTN_RIGHT;
    if (keys[SDL_SCANCODE_DOWN])  inputs[1].buttons |= BTN_DOWN;
    if (keys[SDL_SCANCODE_UP])    inputs[1].buttons |= BTN_JUMP;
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

static void render_world(const AppState *state) {
    /* Culling : on ne dessine que les tuiles visibles dans la caméra */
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
                /* Passerelle fine en haut de la tuile pour bien la distinguer des blocs pleins */
                SDL_FRect plat = { screen_x, screen_y, TILE_SIZE, 10.0f };
                SDL_SetRenderDrawColor(state->renderer, 118, 152, 186, 255);
                SDL_RenderFillRect(state->renderer, &plat);
            }
        }
    }

    /* Joueurs */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const PlayerState *p = &state->game.players[i];
        SDL_FRect body = {
            p->x - state->cam_x,
            p->y - state->cam_y,
            PLAYER_W,
            PLAYER_H
        };

        if (i == 0) {
            SDL_SetRenderDrawColor(state->renderer, 70, 165, 255, 255);
        } else {
            SDL_SetRenderDrawColor(state->renderer, 255, 145, 65, 255);
        }
        SDL_RenderFillRect(state->renderer, &body);

        float eye_x = (p->facing > 0) ? (body.x + PLAYER_W - 8.0f) : (body.x + 2.0f);
        SDL_FRect eye = { eye_x, body.y + 10.0f, 6.0f, 6.0f };
        SDL_SetRenderDrawColor(state->renderer, 255, 255, 255, 255);
        SDL_RenderFillRect(state->renderer, &eye);

        if (p->standing_on >= 0) {
            SDL_SetRenderDrawColor(state->renderer, 255, 255, 255, 255);
            SDL_RenderRect(state->renderer, &body);
        }
    }
}

static void render_minimap(const AppState *state) {
    float mm_x = SCREEN_W - MINIMAP_W - MINIMAP_MARGIN;
    float mm_y = MINIMAP_MARGIN;
    float scale_x = MINIMAP_W / MAP_WIDTH;
    float scale_y = MINIMAP_H / MAP_HEIGHT;

    /* Fond semi-transparent */
    SDL_FRect bg = { mm_x, mm_y, MINIMAP_W, MINIMAP_H };
    SDL_SetRenderDrawColor(state->renderer, 12, 16, 24, 210);
    SDL_RenderFillRect(state->renderer, &bg);

    /* Tuiles sur la mini-map */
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

    /* Cadre représentant le champ de vision de la caméra actuelle */
    SDL_FRect cam_rect = {
        mm_x + state->cam_x * scale_x,
        mm_y + state->cam_y * scale_y,
        SCREEN_W * scale_x,
        SCREEN_H * scale_y
    };
    SDL_SetRenderDrawColor(state->renderer, 255, 255, 255, 110);
    SDL_RenderRect(state->renderer, &cam_rect);

    /* Points des joueurs */
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const PlayerState *p = &state->game.players[i];
        SDL_FRect dot = {
            mm_x + (p->x + PLAYER_W * 0.5f) * scale_x - 3.0f,
            mm_y + (p->y + PLAYER_H * 0.5f) * scale_y - 3.0f,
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

    /* Bordure de la mini-map */
    SDL_SetRenderDrawColor(state->renderer, 160, 180, 210, 255);
    SDL_RenderRect(state->renderer, &bg);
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

    if (!SDL_CreateWindowAndRenderer("Platformer MP - Etape 4 (Carte & Mini-map)",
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

    *appstate = state;
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
    AppState *state = (AppState *)appstate;

    if (event->type == SDL_EVENT_QUIT) {
        return SDL_APP_SUCCESS;
    }
    if (event->type == SDL_EVENT_KEY_DOWN) {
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

    while (state->accumulator >= FIXED_DT) {
        physics_step(&state->game, inputs, FIXED_DT);
        state->accumulator -= FIXED_DT;
    }

    update_camera(state, frame_dt, false);

    SDL_SetRenderDrawColor(state->renderer, 24, 32, 48, 255);
    SDL_RenderClear(state->renderer);

    render_world(state);
    render_minimap(state);

    SDL_RenderPresent(state->renderer);
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
    (void)result;
    AppState *state = (AppState *)appstate;

    if (state) {
        SDL_DestroyRenderer(state->renderer);
        SDL_DestroyWindow(state->window);
        SDL_free(state);
    }
}