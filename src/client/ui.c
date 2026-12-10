/**
 * @file ui.c
 * @brief Écrans de l'interface, cadre « télé cathodique » et sons d'ambiance (voir ui.h).
 */
#include "client/ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "shared/physics.h"
#include "client/render.h"
#include "client/font.h"
#include "client/audio.h"
#include "client/network.h"

/*
 * ui.c — machine à états de l'interface (Étape 9) :
 *   UI_TITLE (menu) -> UI_LOBBY (code de salon) -> UI_GAME (partie)
 *   -> UI_OVER (rejouer / quitter).
 *
 * En ligne, tout se passe dans l'écran d'une télé cathodique beige posée sur
 * un fond verdâtre : les menus y sont dessinés en pleine résolution, et le jeu
 * y est rendu en demi-résolution puis agrandi (image plus pixélisée que le
 * cadre). Les cartes de compétences sont des cassettes à gauche de la télé :
 * un clic les insère dans la fente située sous l'écran.
 * En local (2 joueurs au clavier), le jeu occupe simplement tout l'écran.
 */

/* Géométrie de la télé sur un écran 1280x720 */
#define TV_X      140.0f
#define TV_Y      24.0f
#define TV_W      1010.0f
#define TV_H      672.0f
#define VIEW_X    172.0f
#define VIEW_Y    56.0f
#define VIEW_W    946.0f
#define VIEW_H    560.0f

#define CASSETTE_X 16.0f
#define CASSETTE_Y 220.0f
#define CASSETTE_W 104.0f
#define CASSETTE_H 66.0f

/* La télé est-elle affichée dans cet état ? Toujours dans les menus ; en jeu,
 * seulement en ligne (le mode local garde l'interface simple). */
static int ui_use_tv(const AppState *st) {
    if (st->ui_state == UI_GAME || st->ui_state == UI_OVER) return st->online;
    return 1;
}

void ui_set_game_view(AppState *st) {
    if (ui_use_tv(st)) {
        st->view_ox = VIEW_X;
        st->view_oy = VIEW_Y;
        st->view_w = VIEW_W;
        st->view_h = VIEW_H;
    } else {
        st->view_ox = 0.0f;
        st->view_oy = 0.0f;
        st->view_w = SCREEN_W;
        st->view_h = SCREEN_H;
    }
    /* la caméra couvre la vue en pleine résolution, même quand le jeu est
     * ensuite rendu dans une cible plus petite (demi-résolution de la télé) */
    st->cam_w = st->view_w;
    st->cam_h = st->view_h;
}

void ui_init(AppState *st) {
    srand(12345);
    st->ui_state = UI_TITLE;
    ui_set_game_view(st);
    st->input_len = 0;
    st->input_code[0] = 0;
    st->cassette_anim = 0;
    st->fire_player = -1;
    render_load_textures(st->renderer);
    audio_load_all();
    audio_music("music_muffled"); /* musique étouffée hors jeu */
}

/** @brief Quitte volontairement le mode en ligne : ferme la connexion et ramène à l'écran titre. */
static void leave_online(AppState *st) {
    app_disconnect(st);
    st->online = 0;
    st->started = 0;
    st->room_code[0] = 0;
    st->notice[0] = 0;
    st->meteor_targeting = 0;
    st->ui_state = UI_TITLE;
}

/* ---------- géométrie des boutons (relative à la zone de vue) ---------- */

static float view_cx(const AppState *st) {
    return st->view_ox + st->view_w * 0.5f;
}

static SDL_FRect title_button(const AppState *st, int i) {
    SDL_FRect b = { view_cx(st) - 210.0f, st->view_oy + st->view_h * 0.44f + i * 76.0f, 420.0f, 56.0f };
    return b;
}

static SDL_FRect over_button(const AppState *st, int i) {
    SDL_FRect b = { view_cx(st) - 320.0f + i * 340.0f, st->view_oy + st->view_h * 0.62f, 300.0f, 56.0f };
    return b;
}

static SDL_FRect code_box(const AppState *st) {
    SDL_FRect b = { view_cx(st) - 180.0f, st->view_oy + st->view_h * 0.36f, 360.0f, 64.0f };
    return b;
}

static SDL_FRect cassette_rect(const AppState *st) {
    SDL_FRect b = { CASSETTE_X, CASSETTE_Y, CASSETTE_W, CASSETTE_H };
    return b;
}

static SDL_FRect slot_rect(void) {
    SDL_FRect b = { TV_X + TV_W * 0.5f - 90.0f, TV_Y + TV_H - 60.0f, 180.0f, 26.0f };
    return b;
}

static int in_rect(float mx, float my, SDL_FRect b) {
    return mx >= b.x && mx < b.x + b.w && my >= b.y && my < b.y + b.h;
}

static void draw_button(SDL_Renderer *r, SDL_FRect b, const char *label, int hover) {
    SDL_SetRenderDrawColor(r, hover ? 70 : 40, hover ? 70 : 44, hover ? 90 : 56, 255);
    SDL_RenderFillRect(r, &b);
    SDL_SetRenderDrawColor(r, hover ? 255 : 190, hover ? 220 : 200, hover ? 120 : 220, 255);
    SDL_RenderRect(r, &b);
    draw_text_centered(r, b.x + b.w * 0.5f, b.y + (b.h - 21.0f) * 0.5f, 3, 240, 240, 245, label);
}

/* ---------- événements ---------- */

int ui_handle_event(AppState *st, SDL_Event *ev) {
    audio_try_init(); /* 1er geste utilisateur : ouvre l'audio (autoplay navigateur) */

    if (ev->type == SDL_EVENT_MOUSE_MOTION) {
        st->mouse_x = ev->motion.x;
        st->mouse_y = ev->motion.y;
    }
    /* position de départ du curseur si la souris n'a pas encore bougé */
    if (st->mouse_x == 0.0f && st->mouse_y == 0.0f) {
        st->mouse_x = SCREEN_W * 0.5f;
        st->mouse_y = SCREEN_H * 0.5f;
    }

    switch (st->ui_state) {
    case UI_TITLE:
        if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev->button.button == SDL_BUTTON_LEFT) {
            if (in_rect(st->mouse_x, st->mouse_y, title_button(st, 0))) {
                audio_play("click");
                st->ui_state = UI_LOBBY;
                st->lobby_mode = 0;
                app_connect_default(st, "create", "");
                return 1;
            }
            if (in_rect(st->mouse_x, st->mouse_y, title_button(st, 1))) {
                audio_play("click");
                st->ui_state = UI_LOBBY;
                st->lobby_mode = 1;
                st->input_len = 0;
                st->input_code[0] = 0;
                return 1;
            }
            if (in_rect(st->mouse_x, st->mouse_y, title_button(st, 2))) {
                audio_play("click");
                st->online = 0;
                st->started = 0;
                st->notice[0] = 0;
                physics_init(&st->game);
                st->ui_state = UI_GAME;
                ui_set_game_view(st);
                st->focus_player = 0;
                audio_music("music");
                return 1;
            }
        }
        return 0;

    case UI_LOBBY:
        if (ev->type == SDL_EVENT_TEXT_INPUT && st->lobby_mode == 1 && st->input_len < 4) {
            for (const char *p = ev->text.text; *p && st->input_len < 4; p++) {
                char c = *p;
                if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
                if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
                    st->input_code[st->input_len++] = c;
                    audio_play("click");
                }
            }
            st->input_code[st->input_len] = 0;
            return 1;
        }
        if (ev->type == SDL_EVENT_KEY_DOWN && st->lobby_mode == 1) {
            if (ev->key.scancode == SDL_SCANCODE_BACKSPACE && st->input_len > 0) {
                st->input_code[--st->input_len] = 0;
                return 1;
            }
            if ((ev->key.scancode == SDL_SCANCODE_RETURN || ev->key.scancode == SDL_SCANCODE_KP_ENTER)
                && st->input_len == 4) {
                audio_play("click");
                app_connect_default(st, "join", st->input_code);
                return 1;
            }
            if (ev->key.scancode == SDL_SCANCODE_ESCAPE) {
                audio_play("click");
                leave_online(st);
                return 1;
            }
        }
        if (ev->type == SDL_EVENT_KEY_DOWN && st->lobby_mode == 0 &&
            ev->key.scancode == SDL_SCANCODE_ESCAPE) {
            audio_play("click");
            leave_online(st);
            return 1;
        }
        return 0;

    case UI_GAME:
        /* Clic sur la cassette du joueur local = utiliser la carte */
        if (st->online && ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            ev->button.button == SDL_BUTTON_LEFT && !st->meteor_targeting) {
            uint8_t card = st->game.players[st->local_player].card_id;
            if (card != CARD_NONE && in_rect(st->mouse_x, st->mouse_y, cassette_rect(st))) {
                audio_play("click");
                if (card == CARD_METEORE) {
                    /* Météore : la mini-map agrandie s'ouvre pour choisir la cible */
                    st->meteor_targeting = 1;
                    st->targeting_player = st->local_player;
                } else {
                    st->cassette_anim = 24;
                    st->cassette_anim_card = card;
                    st->fire_player = st->local_player;
                    st->fire_tx = 0;
                    st->fire_ty = 0;
                }
                return 1;
            }
        }
        return 0; /* le reste (clic de ciblage Météore, touches) est géré par main.c */

    case UI_OVER:
        if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev->button.button == SDL_BUTTON_LEFT) {
            if (in_rect(st->mouse_x, st->mouse_y, over_button(st, 0))) { /* REJOUER */
                audio_play("click");
                if (st->online) {
                    net_send_text("{\"type\":\"rematch\"}");
                } else {
                    physics_init(&st->game);
                    st->ui_state = UI_GAME;
                    audio_music("music");
                }
                return 1;
            }
            if (in_rect(st->mouse_x, st->mouse_y, over_button(st, 1))) { /* QUITTER */
                audio_play("click");
                leave_online(st);
                ui_set_game_view(st);
                audio_music("music_muffled");
                return 1;
            }
        }
        return 0;
    }
    return 0;
}

/* ---------- cadre de la télé ---------- */

/* Fond verdâtre, halo lumineux, corps beige et écran noir. Laisse le clip
 * positionné sur l'écran. */
static void tv_begin(AppState *st) {
    SDL_Renderer *r = st->renderer;

    SDL_SetRenderDrawColor(r, 22, 44, 30, 255);
    SDL_RenderClear(r);

    /* halo : plusieurs cadres de plus en plus clairs autour de la télé */
    for (int i = 4; i >= 1; i--) {
        SDL_FRect h = { TV_X - 12.0f * i, TV_Y - 12.0f * i, TV_W + 24.0f * i, TV_H + 24.0f * i };
        Uint8 g = (Uint8)(30 + (5 - i) * 5);
        SDL_SetRenderDrawColor(r, 26 + (5 - i) * 3, g, 32 + (5 - i) * 3, 255);
        SDL_RenderFillRect(r, &h);
    }

    /* pieds */
    SDL_SetRenderDrawColor(r, 150, 138, 110, 255);
    SDL_FRect foot_l = { TV_X + 90.0f, TV_Y + TV_H, 46.0f, 12.0f };
    SDL_FRect foot_r = { TV_X + TV_W - 136.0f, TV_Y + TV_H, 46.0f, 12.0f };
    SDL_RenderFillRect(r, &foot_l);
    SDL_RenderFillRect(r, &foot_r);

    /* corps de la télé */
    SDL_FRect tv = { TV_X, TV_Y, TV_W, TV_H };
    SDL_SetRenderDrawColor(r, 236, 226, 200, 255);
    SDL_RenderFillRect(r, &tv);
    SDL_SetRenderDrawColor(r, 110, 98, 74, 255);
    SDL_RenderRect(r, &tv);
    SDL_FRect inner = { TV_X + 8.0f, TV_Y + 8.0f, TV_W - 16.0f, TV_H - 16.0f };
    SDL_SetRenderDrawColor(r, 214, 202, 172, 255);
    SDL_RenderRect(r, &inner);

    /* écran */
    SDL_FRect scr = { st->view_ox, st->view_oy, st->view_w, st->view_h };
    SDL_SetRenderDrawColor(r, 6, 8, 14, 255);
    SDL_RenderFillRect(r, &scr);
    SDL_SetRenderDrawColor(r, 60, 54, 42, 255);
    SDL_RenderRect(r, &scr);

    SDL_Rect clip = { (int)st->view_ox, (int)st->view_oy, (int)st->view_w, (int)st->view_h };
    SDL_SetRenderClipRect(r, &clip);
}

/* Éléments hors écran : fente à cassette, animation d'insertion, cassettes,
 * bandeau vertical à droite. Retire le clip. */
static void tv_end(AppState *st) {
    SDL_Renderer *r = st->renderer;
    SDL_SetRenderClipRect(r, NULL);

    /* fente à cassette sous l'écran */
    SDL_FRect slot = slot_rect();
    SDL_SetRenderDrawColor(r, 28, 24, 20, 255);
    SDL_RenderFillRect(r, &slot);
    SDL_SetRenderDrawColor(r, 96, 86, 66, 255);
    SDL_RenderRect(r, &slot);
    draw_text_centered(r, slot.x + slot.w * 0.5f, slot.y + slot.h + 8.0f, 1, 120, 108, 84, "CASSETTE");

    /* animation : la cassette glisse de son rack jusqu'à la fente */
    if (st->cassette_anim > 0) {
        float p = 1.0f - (float)st->cassette_anim / 24.0f;
        SDL_FRect from = cassette_rect(st);
        float x0 = from.x + from.w * 0.5f;
        float y0 = from.y + from.h * 0.5f;
        float x1 = slot.x + slot.w * 0.5f;
        float y1 = slot.y + slot.h * 0.5f;
        float cw = 60.0f, ch = 40.0f;
        SDL_FRect c = { x0 + (x1 - x0) * p - cw * 0.5f, y0 + (y1 - y0) * p - ch * 0.5f, cw, ch };
        SDL_SetRenderDrawColor(r, 48, 44, 54, 255);
        SDL_RenderFillRect(r, &c);
        SDL_SetRenderDrawColor(r, 20, 18, 24, 255);
        SDL_RenderRect(r, &c);
        SDL_Texture *icon = render_tex_icon((uint8_t)st->cassette_anim_card);
        if (icon) {
            SDL_FRect ic = { c.x + 14.0f, c.y + 4.0f, 32.0f, 32.0f };
            SDL_RenderTexture(r, icon, NULL, &ic);
        }
    }

    if (st->ui_state == UI_GAME || st->ui_state == UI_OVER) {
        /* rack : la cassette de la carte en main du joueur local */
        uint8_t card = st->game.players[st->local_player].card_id;
        SDL_FRect base = cassette_rect(st);
        int hover = (st->ui_state == UI_GAME && card != CARD_NONE &&
                     in_rect(st->mouse_x, st->mouse_y, base));
        float scale = hover ? 1.15f : 1.0f;
        float w = base.w * scale, h = base.h * scale;
        SDL_FRect c = { base.x + (base.w - w) * 0.5f, base.y + (base.h - h) * 0.5f, w, h };

        /* emplacement vide du rack */
        SDL_SetRenderDrawColor(r, 30, 38, 30, 255);
        SDL_RenderFillRect(r, &base);
        SDL_SetRenderDrawColor(r, 70, 86, 68, 255);
        SDL_RenderRect(r, &base);

        SDL_SetRenderDrawColor(r, hover ? 70 : 48, hover ? 66 : 52, hover ? 90 : 66, 255);
        SDL_RenderFillRect(r, &c);
        SDL_SetRenderDrawColor(r, 20, 18, 24, 255);
        SDL_RenderRect(r, &c);

        SDL_Texture *icon = render_tex_icon(card);
        if (icon) {
            SDL_FRect ic = { c.x + (c.w - 40.0f * scale) * 0.5f, c.y + 8.0f * scale,
                             40.0f * scale, 40.0f * scale };
            SDL_RenderTexture(r, icon, NULL, &ic);
        } else {
            draw_text_centered(r, c.x + c.w * 0.5f, c.y + 26.0f, 2, 120, 128, 112, "VIDE");
        }
        if (card != CARD_NONE) {
            uint8_t cr, cg, cb;
            card_color(card, &cr, &cg, &cb);
            SDL_SetRenderDrawColor(r, cr, cg, cb, 255);
            SDL_FRect strip = { c.x, c.y + c.h - 8.0f, c.w, 8.0f };
            SDL_RenderFillRect(r, &strip);
        }
    }

    /* bandeau de droite : UNBOTHERED en vertical + salon */
    const char *word = "UNBOTHERED";
    float y = 60.0f;
    for (const char *p = word; *p; p++) {
        char s[2] = { *p, 0 };
        draw_text(r, 1208.0f, y, 2, 235, 86, 70, s);
        y += 20.0f;
    }
    if (st->room_code[0]) {
        draw_text(r, 1158.0f, 300.0f, 3, 255, 220, 80, st->room_code);
        draw_text(r, 1158.0f, 340.0f, 2, 200, 205, 220, st->started ? "2/2" : "1/2");
    }
}

/* ---------- écrans ---------- */

static void ui_render_title(AppState *st) {
    SDL_Renderer *r = st->renderer;
    float cx = view_cx(st);
    float top = st->view_oy;

    SDL_SetRenderDrawColor(r, 8, 10, 16, 255);
    SDL_FRect scr = { st->view_ox, st->view_oy, st->view_w, st->view_h };
    SDL_RenderFillRect(r, &scr);

    draw_text_centered(r, cx, top + 70.0f, 8, 255, 160, 60, "UNBOTHERED");
    draw_text_centered(r, cx, top + 150.0f, 2, 150, 160, 180, "DUEL DE PLATEFORME - 10 GEMMES POUR GAGNER");

    static const char *labels[3] = { "CREER UN SALON", "REJOINDRE UN SALON", "JOUER EN LOCAL" };
    for (int i = 0; i < 3; i++) {
        SDL_FRect b = title_button(st, i);
        draw_button(r, b, labels[i], in_rect(st->mouse_x, st->mouse_y, b));
    }

    draw_text_centered(r, cx, top + st->view_h - 34.0f, 1, 110, 118, 135,
                       "ZQSD OU FLECHES: SE DEPLACER - ESPACE: SAUTER");

    /* Message à la suite d'un événement (départ de l'adversaire, coupure...) */
    if (st->notice[0]) {
        draw_text_centered(r, cx, top + st->view_h - 78.0f, 2, 255, 200, 90, st->notice);
    }
}

static void ui_render_lobby(AppState *st) {
    SDL_Renderer *r = st->renderer;
    float cx = view_cx(st);
    float top = st->view_oy;

    SDL_SetRenderDrawColor(r, 8, 10, 16, 255);
    SDL_FRect scr = { st->view_ox, st->view_oy, st->view_w, st->view_h };
    SDL_RenderFillRect(r, &scr);

    if (st->conn_failed) {
        draw_text_centered(r, cx, top + 300.0f, 3, 255, 110, 90, "IMPOSSIBLE DE JOINDRE LE SERVEUR");
        draw_text_centered(r, cx, top + 350.0f, 2, 160, 168, 185,
                           "LANCEZ LE SERVEUR DE JEU PUIS RECOMMENCEZ");
        draw_text_centered(r, cx, top + 385.0f, 2, 120, 128, 145, "ECHAP POUR REVENIR");
    } else if (st->lobby_mode == 0) {
        draw_text_centered(r, cx, top + 90.0f, 4, 200, 205, 220, "VOTRE SALON");
        draw_text_centered(r, cx, top + 180.0f, 12, 255, 220, 80, st->room_code);
        draw_text_centered(r, cx, top + 330.0f, 2, 160, 168, 185,
                           st->room_code[0] ? "EN ATTENTE D'UN ADVERSAIRE..." : "CONNEXION AU SERVEUR...");
        draw_text_centered(r, cx, top + 370.0f, 2, 120, 128, 145,
                           "COMMUNIQUEZ CE CODE A VOTRE ADVERSAIRE");
    } else {
        draw_text_centered(r, cx, top + 110.0f, 4, 200, 205, 220, "CODE DU SALON");
        SDL_FRect box = code_box(st);
        SDL_SetRenderDrawColor(r, 30, 34, 46, 255);
        SDL_RenderFillRect(r, &box);
        SDL_SetRenderDrawColor(r, 255, 220, 90, 255);
        SDL_RenderRect(r, &box);
        char shown[8];
        int n = 0;
        for (int i = 0; i < 4; i++) {
            shown[n++] = (i < st->input_len) ? st->input_code[i] : '_';
        }
        shown[n] = 0;
        draw_text_centered(r, cx, box.y + 18.0f, 4, 255, 240, 200, shown);
        draw_text_centered(r, cx, top + 330.0f, 2, 120, 128, 145,
                           "ENTREE POUR REJOINDRE - ECHAP POUR RETOUR");
    }
}

static void ui_render_countdown(AppState *st) {
    SDL_Renderer *r = st->renderer;
    float k = st->view_w / VIEW_W; /* 0,5 en demi-résolution */
    SDL_FRect view = { st->view_ox, st->view_oy, st->view_w, st->view_h };
    SDL_SetRenderDrawColor(r, 6, 8, 14, 200);
    SDL_RenderFillRect(r, &view);

    float cx = view_cx(st);
    int small = (int)(2.0f * k + 0.5f);
    if (small < 1) small = 1;

    /* les touches de déplacement, en premier plan */
    static const char *keys[4] = { "Z", "Q", "S", "D" };
    float ks = 64.0f * k;
    float step = 84.0f * k;
    float kx = cx - (3.0f * step + ks) * 0.5f;
    float ky = st->view_oy + st->view_h * 0.5f - 100.0f * k;
    for (int i = 0; i < 4; i++) {
        SDL_FRect kb = { kx + i * step, ky, ks, ks };
        SDL_SetRenderDrawColor(r, 40, 46, 64, 255);
        SDL_RenderFillRect(r, &kb);
        SDL_SetRenderDrawColor(r, 255, 220, 120, 255);
        SDL_RenderRect(r, &kb);
        draw_text_centered(r, kb.x + kb.w * 0.5f, kb.y + (kb.h - 7.0f * ks / 16.0f) * 0.5f,
                           (int)(4.0f * k + 0.5f) < 1 ? 1 : (int)(4.0f * k + 0.5f),
                           255, 240, 210, keys[i]);
    }
    draw_text_centered(r, cx, ky + ks + 14.0f * k, small, 220, 225, 235,
                       "DEPLACEZ-VOUS - ESPACE POUR SAUTER");

    int n = (int)(st->start_countdown + 59) / 60;
    if (n < 1) n = 1;
    if (n > 3) n = 3;
    char num[2] = { (char)('0' + n), 0 };
    int big = (int)(10.0f * k + 0.5f);
    if (big < 2) big = 2;
    draw_text_centered(r, cx, ky + ks + 40.0f * k, big, 255, 220, 80, num);
}

/* Le jeu, dans l'écran de la télé : rendu en demi-résolution puis agrandi */
static void ui_render_game_tv(AppState *st) {
    SDL_Renderer *r = st->renderer;
    SDL_Texture *half = render_tv_target(r, (int)(VIEW_W * 0.5f), (int)(VIEW_H * 0.5f));
    int scaled = 0;

    if (half && SDL_SetRenderTarget(r, half)) {
        scaled = 1;
        SDL_SetRenderClipRect(r, NULL);
        st->view_ox = 0.0f;
        st->view_oy = 0.0f;
        st->view_w = VIEW_W * 0.5f;
        st->view_h = VIEW_H * 0.5f;
    }

    SDL_SetRenderDrawColor(r, 135, 206, 250, 255); /* ciel */
    SDL_FRect fill = { st->view_ox, st->view_oy, st->view_w, st->view_h };
    SDL_RenderFillRect(r, &fill);
    render_world(st);
    render_minimap(st);
    render_hud(st);
    render_effects(st);
    render_meteor_overlay(st);
    if (st->start_countdown > 0) ui_render_countdown(st);

    if (scaled) {
        SDL_SetRenderTarget(r, NULL);
        st->view_ox = VIEW_X;
        st->view_oy = VIEW_Y;
        st->view_w = VIEW_W;
        st->view_h = VIEW_H;
        SDL_Rect clip = { VIEW_X, VIEW_Y, VIEW_W, VIEW_H };
        SDL_SetRenderClipRect(r, &clip);
        SDL_FRect dst = { VIEW_X, VIEW_Y, VIEW_W, VIEW_H };
        SDL_RenderTexture(r, half, NULL, &dst);
    }
}

static void ui_render_game_local(AppState *st) {
    SDL_Renderer *r = st->renderer;
    SDL_SetRenderDrawColor(r, 135, 206, 250, 255);
    SDL_RenderClear(r);
    render_world(st);
    render_minimap(st);
    render_hud(st);
    render_effects(st);
    render_meteor_overlay(st);
}

static void ui_render_over(AppState *st) {
    SDL_Renderer *r = st->renderer;
    SDL_FRect view = { st->view_ox, st->view_oy, st->view_w, st->view_h };
    SDL_SetRenderDrawColor(r, 5, 7, 12, 190);
    SDL_RenderFillRect(r, &view);

    float cx = view_cx(st);
    const char *msg;
    uint8_t cr, cg, cb;
    if (!st->online) {
        msg = (st->game.winner == 0) ? "JOUEUR BLEU GAGNE !" : "JOUEUR ORANGE GAGNE !";
    } else if (st->game.winner == st->local_player) {
        msg = "VICTOIRE !";
    } else {
        msg = "DEFAITE...";
    }
    if (st->game.winner == 0) { cr = 90;  cg = 180; cb = 255; }
    else                      { cr = 255; cg = 150; cb = 70;  }
    draw_text_centered(r, cx, st->view_oy + st->view_h * 0.3f, 5, cr, cg, cb, msg);

    int w0 = st->game.players[0].score, w1 = st->game.players[1].score;
    char score[32];
    snprintf(score, sizeof score, "%d - %d", w0, w1);
    draw_text_centered(r, cx, st->view_oy + st->view_h * 0.3f + 60.0f, 3, 230, 232, 240, score);

    static const char *labels[2] = { "REJOUER", "QUITTER" };
    for (int i = 0; i < 2; i++) {
        SDL_FRect b = over_button(st, i);
        draw_button(r, b, labels[i], in_rect(st->mouse_x, st->mouse_y, b));
    }
}

static void ui_render_cursor(AppState *st) {
    int grab = 0;
    if (st->online && st->ui_state == UI_GAME && !st->meteor_targeting &&
        st->game.players[st->local_player].card_id != CARD_NONE &&
        in_rect(st->mouse_x, st->mouse_y, cassette_rect(st))) {
        grab = 1;
    }
    SDL_Texture *hand = render_tex_hand(grab);
    if (hand) {
        SDL_FRect h = { st->mouse_x, st->mouse_y, 24.0f, 24.0f };
        SDL_RenderTexture(st->renderer, hand, NULL, &h);
    }
}

void ui_render(AppState *st) {
    int tv = ui_use_tv(st);

    if (tv) {
        tv_begin(st);
    } else {
        SDL_SetRenderClipRect(st->renderer, NULL);
    }

    switch (st->ui_state) {
    case UI_TITLE:
    case UI_LOBBY:
        if (!tv) { /* jamais en pratique : les menus sont toujours dans la télé */
            SDL_SetRenderDrawColor(st->renderer, 8, 10, 16, 255);
            SDL_RenderClear(st->renderer);
        }
        if (st->ui_state == UI_TITLE) ui_render_title(st);
        else                          ui_render_lobby(st);
        break;
    case UI_GAME:
    case UI_OVER:
        if (tv) ui_render_game_tv(st);
        else    ui_render_game_local(st);
        if (st->ui_state == UI_OVER) ui_render_over(st);
        break;
    }

    if (tv) tv_end(st);
    else    SDL_SetRenderClipRect(st->renderer, NULL);

    ui_render_cursor(st);
}

/* ---------- sons déclenchés par les changements d'état ---------- */

void ui_after_step(AppState *st) {
    if (st->ui_state != UI_GAME && st->ui_state != UI_OVER) return;

    for (int i = 0; i < MAX_PLAYERS; i++) {
        PlayerState *p = &st->game.players[i];
        int is_local = (i == st->local_player);
        uint8_t flags = p->status_flags;

        /* gemmes gagnées / perdues */
        if (is_local && p->score > st->prev_scores[i]) audio_play("pickup");
        if (p->score < st->prev_scores[i]) {
            if (is_local) audio_play("hit");
            st->hit_flash[i] = 20;
        }
        if (is_local && st->prev_ground[i] && !p->on_ground && p->vy < 0.0f) {
            audio_play("jump");
        }

        /* onde de choc : étourdi au moment de l'impact */
        if ((flags & STATUS_STUN) && !st->prev_stun[i]) {
            audio_play("hit");
            st->hit_flash[i] = 20;
        }
        /* survoltage : petit son aigu qui monte */
        if ((flags & STATUS_SURVOLTAGE) && !st->prev_survolt[i]) {
            audio_play_sweep(600.0f, 1800.0f, 0.45f);
        }
        /* brouillage : la neige d'écran enfle pendant l'avertissement de 2 s */
        if ((flags & STATUS_BROUILLAGE_WARN) && !st->prev_bwarn[i] && is_local) {
            audio_play_static((float)BROUILLAGE_WARN_TICKS / 60.0f, 1);
        }
        if ((flags & STATUS_BROUILLAGE) && !st->prev_brou[i]) {
            if (is_local) audio_play_static(0.5f, 0);
            if (i != st->local_player) audio_play("click");
        }
        if (is_local && p->card_id != st->prev_card[i] && p->card_id != CARD_NONE) {
            audio_play("click");
        }

        st->prev_scores[i] = p->score;
        st->prev_ground[i] = p->on_ground;
        st->prev_stun[i] = (flags & STATUS_STUN) ? 1 : 0;
        st->prev_card[i] = p->card_id;
        st->prev_survolt[i] = (flags & STATUS_SURVOLTAGE) ? 1 : 0;
        st->prev_bwarn[i] = (flags & STATUS_BROUILLAGE_WARN) ? 1 : 0;
        st->prev_brou[i] = (flags & STATUS_BROUILLAGE) ? 1 : 0;

        if (st->hit_flash[i] > 0) st->hit_flash[i]--;
    }

    /* onde de choc : son au lancement */
    int proj = 0;
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        if (st->game.projectiles[i].active) proj++;
    }
    if (proj > st->prev_proj_active) audio_play_sweep(400.0f, 1300.0f, 0.15f);
    st->prev_proj_active = (uint8_t)proj;

    /* météore : sifflement de plus en plus fort pendant l'alerte, puis explosion */
    for (int i = 0; i < MAX_ZONES; i++) {
        uint8_t zs = st->game.zones[i].state;
        if (zs == 1 && st->prev_zone_state[i] != 1) {
            audio_play_whistle(200.0f, 1400.0f, (float)METEOR_ALERT_TICKS / 60.0f);
        }
        if (zs == 2 && st->prev_zone_state[i] != 2) audio_play("explosion");
        st->prev_zone_state[i] = zs;
    }

    if (st->cassette_anim > 0) st->cassette_anim--;

    /* fin de partie */
    if (st->game.phase == PHASE_GAME_OVER && st->ui_state == UI_GAME) {
        st->ui_state = UI_OVER;
        st->meteor_targeting = 0;
        audio_play("win");
        audio_music("music_muffled");
    }
}
