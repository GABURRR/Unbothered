/**
 * @file font.c
 * @brief Dessin du texte avec la police bitmap (voir font.h).
 */
#include "font.h"

#include <string.h>
#include "font_data.h"

static int glyph_index(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A'); /* majuscules uniquement */
    for (int i = 0; FONT5X7_CHARS[i]; i++) {
        if (FONT5X7_CHARS[i] == c) return i;
    }
    return 0; /* inconnu -> espace */
}

int text_width(int scale, const char *text) {
    return (int)strlen(text) * 6 * scale - scale;
}

void draw_text(SDL_Renderer *r, float x, float y, int scale,
               uint8_t cr, uint8_t cg, uint8_t cb, const char *text) {
    SDL_SetRenderDrawColor(r, cr, cg, cb, 255);
    float cx = x;
    for (const char *p = text; *p; p++) {
        int gi = glyph_index(*p);
        for (int row = 0; row < 7; row++) {
            uint8_t bits = FONT5X7[gi][row];
            for (int col = 0; col < 5; col++) {
                if (bits & (1 << (4 - col))) {
                    SDL_FRect px = { cx + col * scale, y + row * scale, (float)scale, (float)scale };
                    SDL_RenderFillRect(r, &px);
                }
            }
        }
        cx += 6.0f * scale;
    }
}

void draw_text_centered(SDL_Renderer *r, float cx, float y, int scale,
                        uint8_t cr, uint8_t cg, uint8_t cb, const char *text) {
    draw_text(r, cx - text_width(scale, text) * 0.5f, y, scale, cr, cg, cb, text);
}
