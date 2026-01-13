#include "synth.h"

#include <math.h>
#include <pico/mutex.h>

I2S i2s(OUTPUT);

// --- Synth polyphonique simple ---
static constexpr int MAX_VOICES = 3;

struct Voice {
    float phase;
    float inc;
    float env;
    bool gate;
};

static Voice voices[MAX_VOICES];

static mutex_t g_voiceMutex;

static float g_masterVolume01 = 0.90f;
static float g_tone01 = 0.50f;
static int g_waveform = 0;

static float g_lpState = 0.0f;
static float g_lpAlpha = 0.0f;

static constexpr float g_invSqrtNorm[7] = {
    0.0f,
    1.0f,
    0.70710678f,
    0.57735027f,
    0.5f,
    0.44721360f,
    0.40824829f,
};

// Table plus grande => moins de "grésillement"/quantification audible sur un sinus pur.
static constexpr int SINE_TABLE_SIZE = 2048; // puissance de 2
static float g_sineTable[SINE_TABLE_SIZE + 1];
static constexpr float TWO_PI_F = 2.0f * (float)PI;
static constexpr float INV_TWO_PI_F = 1.0f / (2.0f * (float)PI);

static inline float fastSin(float phase) {
    // phase supposée dans [0, 2pi)
    float idx = phase * (INV_TWO_PI_F * (float)SINE_TABLE_SIZE);
    // Sécurité numérique (évite i==SINE_TABLE_SIZE si phase ~ 2pi)
    if (idx >= (float)SINE_TABLE_SIZE) idx -= (float)SINE_TABLE_SIZE;
    int i = (int)idx;
    float frac = idx - (float)i;
    i &= (SINE_TABLE_SIZE - 1);
    float a = g_sineTable[i];
    float b = g_sineTable[i + 1];
    return a + (b - a) * frac;
}

static inline float softClip(float x) {
    // Soft clip cheap (évite saturation agressive)
    float ax = fabsf(x);
    return x / (1.0f + ax);
}

static inline float clamp01(float x) {
    if (x < 0.0f) return 0.0f;
    if (x > 1.0f) return 1.0f;
    return x;
}

void setMasterVolume(float volume01) {
    g_masterVolume01 = clamp01(volume01);
}

void setTone(float tone01) {
    g_tone01 = clamp01(tone01);

    // Pré-calcule le lowpass (évite expf() dans la boucle audio)
    float cutoffHz = 700.0f + (g_tone01 * 3500.0f);
    float alpha = 1.0f - expf(-2.0f * (float)PI * cutoffHz / (float)SAMPLE_RATE);
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    g_lpAlpha = alpha;
}

void setWaveform(int waveform) {
    if (waveform < 0) waveform = 0;
    if (waveform > 2) waveform = 2;
    g_waveform = waveform;
}

void setupAudio() {
    i2s.setBCLK(PIN_I2S_BCLK);
    i2s.setDATA(PIN_I2S_DATA);
    i2s.setBitsPerSample(16);
    // Important sur arduino-pico: ajuste sys_clk pour les familles 44.1k/48k
    i2s.setSysClk(SAMPLE_RATE);
    // Buffering I2S: trop grand => grosse latence (ressentie comme ~1 temps à 120 BPM).
    // On garde assez pour éviter les underruns, sans ajouter ~0.7s de délai.
    i2s.setBuffers(8, 256, 0);
    
    // ATTENTION : Si LRCLK n'est pas défini, I2S prendra BCLK+1 (donc 11)
    // i2s.setSysClk(SAMPLE_RATE); // Pas besoin sur cette lib
    
    // Démarrage I2S
    if (!i2s.begin(SAMPLE_RATE)) {
        Serial.println("Erreur Init I2S");
    }

    mutex_init(&g_voiceMutex);

    // Table de sinus (pré-calcul) pour éviter sinf() en temps réel
    for (int i = 0; i <= SINE_TABLE_SIZE; i++) {
        float p = ((float)i / (float)SINE_TABLE_SIZE) * TWO_PI_F;
        g_sineTable[i] = sinf(p);
    }

    // Initialise alpha du lowpass via le tone par défaut
    setTone(g_tone01);

    for (int v = 0; v < MAX_VOICES; v++) {
        voices[v].phase = 0.0f;
        voices[v].inc = 0.0f;
        voices[v].env = 0.0f;
        voices[v].gate = false;
    }

    g_lpState = 0.0f;
}

void playNote(float freq) {
    playNotes(&freq, 1);
}

void playNotes(const float* freqs, int count) {
    if (count < 0) count = 0;
    if (count > MAX_VOICES) count = MAX_VOICES;

    // Protège contre data-race si updateAudio() tourne sur un autre coeur.
    mutex_enter_blocking(&g_voiceMutex);

    // Active les N premières voix, relâche le reste.
    for (int v = 0; v < MAX_VOICES; v++) {
        if (v < count) {
            float f = freqs[v];
            if (f < 1.0f) f = 1.0f;
            voices[v].inc = (f * 2.0f * (float)PI) / (float)SAMPLE_RATE;
            // Reset de phase uniquement si la voix était éteinte (évite clicks)
            if (!voices[v].gate && voices[v].env < 0.001f) {
                voices[v].phase = 0.0f;
            }
            voices[v].gate = true;
        } else {
            voices[v].gate = false;
        }
    }

    mutex_exit(&g_voiceMutex);
}

void stopNote() {
    mutex_enter_blocking(&g_voiceMutex);
    // Relâche toutes les voix (enveloppe fera un fade-out)
    for (int v = 0; v < MAX_VOICES; v++) {
        voices[v].gate = false;
    }
    mutex_exit(&g_voiceMutex);
}

void updateAudio() {
    // Si le buffer I2S a de la place, on le remplit
    // On génère par petits blocs pour rester réactif
    // Sur arduino-pico, availableForWrite() renvoie des BYTES disponibles
    // (4 bytes par mot 32-bit). En 16-bit stéréo, 1 frame = 4 bytes.
    float alpha = g_lpAlpha;

    // Écriture par blocs (réduit énormément l'overhead CPU)
    static int32_t outBuf[128];
    while (true) {
        // Sur arduino-pico, availableForWrite() renvoie des BYTES disponibles
        // (4 bytes par mot 32-bit). En 16-bit stéréo, 1 frame = 4 bytes.
        int bytesAvail = i2s.availableForWrite();
        int framesToGen = bytesAvail / 4;

        // Si presque rien de dispo, inutile de calculer
        if (framesToGen < 16) break;

        int chunk = framesToGen;
        if (chunk > (int)(sizeof(outBuf) / sizeof(outBuf[0]))) chunk = (int)(sizeof(outBuf) / sizeof(outBuf[0]));

        // On verrouille pendant la génération du chunk pour éviter toute
        // incohérence (gate/inc/phase/env) si le thread UI change un accord.
        mutex_enter_blocking(&g_voiceMutex);

        for (int i = 0; i < chunk; i++) {
            // Enveloppe globale approximative via somme des voix
            // Attack/Release rapides mais doux
            const float attack = 0.0012f;  // un peu plus progressif
            const float release = 0.0003f; // release plus long => meilleur fondu

            float mix = 0.0f;
            int activeCount = 0;

            for (int v = 0; v < MAX_VOICES; v++) {
                // Envelope
                if (voices[v].gate) {
                    voices[v].env += attack;
                    if (voices[v].env > 1.0f) voices[v].env = 1.0f;
                } else {
                    voices[v].env -= release;
                    if (voices[v].env < 0.0f) voices[v].env = 0.0f;
                }

                if (voices[v].env > 0.0005f) {
                    activeCount++;

                    float raw = 0.0f;
                    if (g_waveform == 0) {
                        // Sine (doux) + un soupçon de 2e harmonique selon tone
                        float s1 = fastSin(voices[v].phase);
                        float p2 = voices[v].phase * 2.0f;
                        if (p2 >= TWO_PI_F) p2 -= TWO_PI_F;
                        float s2 = fastSin(p2);
                        float h2 = 0.01f + (0.10f * g_tone01);   // 1% .. 11%
                        float h1 = 1.0f - h2;
                        raw = (s1 * h1) + (s2 * h2);
                    } else if (g_waveform == 1) {
                        // Triangle (rond, sans trig)
                        float p = voices[v].phase * INV_TWO_PI_F; // 0..1
                        float tri = 1.0f - 4.0f * fabsf(p - 0.5f); // -1..1
                        raw = tri;
                    } else {
                        // Soft-square: plus présent mais lissé (évite aliasing brutal)
                        float s1 = fastSin(voices[v].phase);
                        float k = 2.0f + 8.0f * g_tone01;
                        raw = softClip(s1 * k);
                    }

                    mix += raw * voices[v].env;

                    voices[v].phase += voices[v].inc;
                    if (voices[v].phase >= 2.0f * (float)PI) voices[v].phase -= 2.0f * (float)PI;
                }
            }

            if (activeCount > 1) {
                // Normalisation plus musicale: garde les accords audibles
                int n = activeCount;
                if (n > 6) n = 6;
                mix *= g_invSqrtNorm[n];
            }

            // Passe-bas (adoucit). Pour la SINE on évite la saturation/softclip
            // qui crée des harmoniques (perçues comme "grésillement" sur un sinus pur).
            g_lpState += alpha * (mix - g_lpState);

            float post = g_lpState;
            if (g_waveform != 0) {
                float drive = 1.02f + (0.35f * g_tone01);
                if (g_waveform == 2) {
                    // Déjà compressé dans l'oscillateur
                    drive *= 0.85f;
                }
                post = softClip(post * drive);
            }

            // Headroom
            float amp = 15000.0f * g_masterVolume01;
            float s = post * amp;
            if (s > 32767.0f) s = 32767.0f;
            if (s < -32768.0f) s = -32768.0f;
            int16_t sample = (int16_t)s;

            // Pack stéréo 16-bit: (L << 16) | R
            outBuf[i] = ((int32_t)sample << 16) | ((uint16_t)sample);
        }

        mutex_exit(&g_voiceMutex);

        // Write bloc en 32-bit words => DMA-friendly
        size_t wanted = (size_t)chunk * sizeof(outBuf[0]);
        size_t wrote = i2s.write((const uint8_t*)outBuf, wanted);
        // Sécurité: si rien n'a été écrit (devrait être rare), on sort.
        if (wrote == 0) break;
    }
}