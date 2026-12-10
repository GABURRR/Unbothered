/**
 * @file audio.c
 * @brief Lecture des sons : mixage de la musique, des bruitages et des effets calculés (voir audio.h).
 */
#include "audio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "assets.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/*
 * audio.c — mixeur minimal sur l'API audio core de SDL3 (pas de SDL_mixer) :
 *   - 1 canal musique en boucle, avec fondu de volume
 *   - jusqu'à 8 bruitages simultanés : WAV PCM16 mono ou sons procéduraux
 *     (balayages, sifflement de météore, souffle de neige d'écran)
 *
 * Sécurité threads : le callback ne fait que lire les canaux et remettre
 * samples à NULL en fin de lecture. Les malloc/free des sons procéduraux
 * restent sur le thread principal (dans sfx_push).
 */

#define AUDIO_SR      22050
#define MAX_SFX       8
#define MAX_WAVS      16

typedef struct {
    char name[32];
    int16_t *samples;
    uint32_t count;
} Wav;

typedef struct {
    const int16_t *samples; /* NULL = canal libre ; écrit en dernier (publication) */
    uint32_t pos;
    uint32_t count;
    float vol;
    int16_t *owned;          /* buffer procédural à libérer (thread principal) */
} Sfx;

static struct {
    bool device_open;
    SDL_AudioStream *stream;
    Wav wavs[MAX_WAVS];
    int wav_count;
    Sfx sfx[MAX_SFX];
    const int16_t *music;
    uint32_t music_len;
    uint32_t music_pos;
    float music_vol;
    float music_target;
} A;

/* ---------- chargement WAV (PCM16 mono 22050 Hz) ---------- */

static int wav_load(const char *name, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    long size = ftell(f);
    if (size < 44 || size > 8 * 1024 * 1024) { fclose(f); return -1; }
    rewind(f);
    uint8_t *buf = malloc((size_t)size);
    if (!buf || fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);

    /* parse RIFF minimal : on cherche le chunk "data" */
    if (memcmp(buf, "RIFF", 4) != 0 || memcmp(buf + 8, "WAVE", 4) != 0) {
        free(buf);
        return -1;
    }
    uint32_t off = 12;
    const uint8_t *data = NULL;
    uint32_t data_len = 0;
    while (off + 8 <= (uint32_t)size) {
        uint32_t chunk_len;
        memcpy(&chunk_len, buf + off + 4, 4);
        if (memcmp(buf + off, "data", 4) == 0) {
            data = buf + off + 8;
            data_len = chunk_len;
            break;
        }
        off += 8 + chunk_len + (chunk_len & 1);
    }
    if (!data || data_len < 4 || data_len > (uint32_t)size) {
        free(buf);
        return -1;
    }

    Wav *w = &A.wavs[A.wav_count];
    snprintf(w->name, sizeof w->name, "%s", name);
    w->count = data_len / 2;
    w->samples = malloc(w->count * 2);
    if (!w->samples) {
        free(buf);
        return -1;
    }
    memcpy(w->samples, data, w->count * 2);
    free(buf);
    A.wav_count++;
    SDL_Log("[audio] wav charge: %s (%u echantillons)", name, w->count);
    return 0;
}

void audio_load_all(void) {
    static const char *names[] = {
        "pickup", "jump", "hit", "explosion", "click", "win",
        "music", "music_muffled"
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        char rel[128], path[512];
        snprintf(rel, sizeof rel, "assets/sounds/%s.wav", names[i]);
        if (asset_path(rel, path, sizeof path)) {
            if (wav_load(names[i], path) != 0) {
                SDL_Log("[audio] wav illisible: %s", rel);
            }
        } else {
            SDL_Log("[audio] asset introuvable: %s", rel);
        }
    }
}

static Wav *wav_find(const char *name) {
    for (int i = 0; i < A.wav_count; i++) {
        if (strcmp(A.wavs[i].name, name) == 0) return &A.wavs[i];
    }
    return NULL;
}

/* ---------- device + callback ---------- */

static void audio_callback(void *userdata, SDL_AudioStream *stream, int additional, int total) {
    (void)userdata;
    (void)total;
    if (additional <= 0) return;
    int frames = additional / 2; /* S16 mono */
    int16_t *out = malloc((size_t)additional);
    if (!out) return;

    for (int i = 0; i < frames; i++) {
        float s = 0.0f;
        /* musique en boucle, fondu de volume (~0,5 s) */
        if (A.music && A.music_len > 0) {
            A.music_vol += (A.music_target - A.music_vol) * 0.0001f;
            s += (float)A.music[A.music_pos] * A.music_vol;
            A.music_pos = (A.music_pos + 1) % A.music_len;
        }
        /* bruitages */
        for (int k = 0; k < MAX_SFX; k++) {
            Sfx *sfx = &A.sfx[k];
            if (sfx->samples) {
                if (sfx->pos < sfx->count) {
                    s += (float)sfx->samples[sfx->pos] * sfx->vol;
                    sfx->pos++;
                } else {
                    sfx->samples = NULL; /* terminé : canal libéré */
                }
            }
        }
        if (s > 32767.0f) s = 32767.0f;
        if (s < -32768.0f) s = -32768.0f;
        out[i] = (int16_t)s;
    }
    SDL_PutAudioStreamData(stream, out, additional);
    free(out);
}

void audio_try_init(void) {
    if (A.device_open) return;
    /* le client n'initialise que la vidéo au démarrage : l'audio est lancé au
     * premier geste utilisateur (politique de lecture automatique des navigateurs) */
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_Log("[audio] echec initialisation du sous-systeme audio: %s", SDL_GetError());
        return;
    }
    SDL_AudioSpec spec = { SDL_AUDIO_S16, 1, AUDIO_SR };
    A.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, audio_callback, NULL);
    if (!A.stream) {
        SDL_Log("[audio] echec ouverture du peripherique: %s", SDL_GetError());
        return;
    }
    SDL_ResumeAudioStreamDevice(A.stream);
    A.device_open = true;
    A.music_vol = 0.0f;
    SDL_Log("[audio] peripherique ouvert (%d Hz)", AUDIO_SR);
}

bool audio_ready(void) {
    return A.device_open;
}

/* ---------- API publique ---------- */

/* Place un son dans un canal libre (thread principal uniquement) */
static void sfx_push(const int16_t *samples, uint32_t count, float vol, int16_t *owned) {
    if (!A.device_open) {
        free(owned);
        return;
    }
    for (int k = 0; k < MAX_SFX; k++) {
        Sfx *sfx = &A.sfx[k];
        if (sfx->samples) continue;
        free(sfx->owned); /* reste du son procédural précédent de ce canal */
        sfx->pos = 0;
        sfx->count = count;
        sfx->vol = vol;
        sfx->owned = owned;
        sfx->samples = samples; /* publié en dernier */
        return;
    }
    free(owned); /* tous les canaux sont occupés */
}

void audio_play(const char *name) {
    Wav *w = wav_find(name);
    if (w) sfx_push(w->samples, w->count, 0.7f, NULL);
}

void audio_play_sweep(float f0, float f1, float dur_s) {
    uint32_t n = (uint32_t)(AUDIO_SR * dur_s);
    if (n == 0) return;
    int16_t *buf = malloc(n * 2);
    if (!buf) return;
    float phase = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float t = (float)i / (float)n;
        phase += (f0 + (f1 - f0) * t) / AUDIO_SR;
        float env = 1.0f - t; /* décroissance linéaire */
        buf[i] = (int16_t)(sinf(2.0f * (float)M_PI * phase) * env * 0.5f * 32767.0f);
    }
    sfx_push(buf, n, 1.0f, buf);
}

void audio_play_whistle(float f0, float f1, float dur_s) {
    uint32_t n = (uint32_t)(AUDIO_SR * dur_s);
    if (n == 0) return;
    int16_t *buf = malloc(n * 2);
    if (!buf) return;
    float phase = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float t = (float)i / (float)n;
        phase += (f0 + (f1 - f0) * t) / AUDIO_SR;
        float env = t * t; /* volume croissant jusqu'à l'impact */
        buf[i] = (int16_t)(sinf(2.0f * (float)M_PI * phase) * env * 0.55f * 32767.0f);
    }
    sfx_push(buf, n, 1.0f, buf);
}

void audio_play_static(float dur_s, int rising) {
    uint32_t n = (uint32_t)(AUDIO_SR * dur_s);
    if (n == 0) return;
    int16_t *buf = malloc(n * 2);
    if (!buf) return;
    uint32_t lcg = 0x9E3779B9u;
    float last = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float t = (float)i / (float)n;
        lcg = lcg * 1664525u + 1013904223u;
        float white = (float)(int32_t)lcg / 2147483648.0f;
        last += 0.35f * (white - last); /* souffle un peu filtré, façon neige d'écran */
        float env = rising ? t : (1.0f - t);
        buf[i] = (int16_t)(last * env * 0.6f * 32767.0f);
    }
    sfx_push(buf, n, 1.0f, buf);
}

void audio_music(const char *name) {
    Wav *w = wav_find(name);
    if (!w) return;
    if (A.music == w->samples) return; /* déjà la bonne piste */
    A.music = w->samples;
    A.music_len = w->count;
    A.music_pos = 0;
    A.music_target = 0.55f;
    if (A.device_open) SDL_Log("[audio] musique: %s", name);
}

void audio_music_stop(void) {
    A.music = NULL;
    A.music_len = 0;
    A.music_target = 0.0f;
}
