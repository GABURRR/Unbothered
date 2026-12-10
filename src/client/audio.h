#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>

/* Audio via l'API core de SDL3 (pas besoin de SDL_mixer).
 * Le device n'est ouvert qu'au premier geste utilisateur (autoplay navigateur) :
 * appeler audio_try_init() dans le handler d'événements. */

void audio_try_init(void);          /* ouvre le device au 1er appel effectif */
bool audio_ready(void);

/* Charge tous les WAV de assets/sounds (appelé au démarrage, sans ouvrir le device) */
void audio_load_all(void);

/* Joue un bruitage (assets/sounds/<name>.wav), ex. audio_play("pickup") */
void audio_play(const char *name);

/* Son procédural : balayage de fréquence à volume décroissant (lancement,
 * survoltage, impact...) */
void audio_play_sweep(float f0, float f1, float dur_s);

/* Sifflement de météore : balayage montant dont le volume augmente jusqu'à l'impact */
void audio_play_whistle(float f0, float f1, float dur_s);

/* Souffle de neige d'écran (brouillage) : bruit blanc, volume croissant (1)
 * ou décroissant (0) pendant dur_s secondes */
void audio_play_static(float dur_s, int rising);

/* Musique en boucle : audio_music("music_muffled") au menu, audio_music("music") en jeu */
void audio_music(const char *name);
void audio_music_stop(void);

#endif
