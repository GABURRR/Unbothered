#ifndef RENDER_H
#define RENDER_H

#include "client/app.h"

float clampf(float v, float min_v, float max_v);

/* Textures BMP (dossier assets/images, clef de couleur magenta) — pixel art,
 * mise à l'échelle au plus proche voisin (SCALEMODE_NEAREST) */
int  render_load_textures(SDL_Renderer *r); /* 0 = ok (partiel accepté) */
void render_free_textures(void);
SDL_Texture *render_tex_icon(uint8_t card_id); /* icône de cassette, NULL si aucune */
SDL_Texture *render_tex_hand(int grab);

/* Helpers d'interpolation : en ligne, joueur adverse + collectibles viennent des
 * snapshots (interpolés), le reste de la prédiction locale. */
void render_collectible(const AppState *st, int i, float *x, float *y,
                        uint8_t *type, uint8_t *cstate, uint16_t *timer);
void render_player(const AppState *st, int i, float *x, float *y,
                   int8_t *facing, uint8_t *score, uint8_t *card_id,
                   uint8_t *status_flags);
void card_color(uint8_t card_id, uint8_t *r, uint8_t *g, uint8_t *b);

/* Rectangle de la mini-map agrandie (centré sur la vue), pour le ciblage Météore */
void overlay_rect(const AppState *st, float *ox, float *oy, float *w, float *h);

/* Cible de rendu en demi-résolution pour l'écran de la télé (créée à la
 * demande ; NULL si le moteur de rendu ne supporte pas les render targets).
 * Renvoyée avec le plus proche voisin : agrandie x2, l'image est pixélisée. */
SDL_Texture *render_tv_target(SDL_Renderer *r, int w, int h);

/* Rendu du jeu dans la zone vue (view_ox/oy/w/h) — le clip est posé par l'appelant */
void render_world(const AppState *state);
void render_minimap(const AppState *state);
void render_hud(const AppState *state);
void render_meteor_overlay(const AppState *state);

/* Effets visuels par-dessus le jeu (dans le clip vue) : glitch brouillage,
 * teinte orange survoltage, éclairs, météores entrants gérés dans render_world */
void render_effects(const AppState *state);

#endif
