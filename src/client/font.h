#ifndef FONT_H
#define FONT_H

#include <SDL3/SDL.h>

/* Police bitmap 5x7 (rétro pixel) — remplace SDL_ttf (non vendored).
 * draw_text : échelle en pixels entiers (1 = 5x7, 2 = 10x14, ...). */
void draw_text(SDL_Renderer *r, float x, float y, int scale,
               uint8_t cr, uint8_t cg, uint8_t cb, const char *text);

/* Largeur en pixels d'un texte à l'échelle donnée */
int text_width(int scale, const char *text);

/* Dessine le texte centré horizontalement autour de cx */
void draw_text_centered(SDL_Renderer *r, float cx, float y, int scale,
                        uint8_t cr, uint8_t cg, uint8_t cb, const char *text);

#endif
