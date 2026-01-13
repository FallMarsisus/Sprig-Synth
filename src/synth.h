#ifndef SYNTH_H
#define SYNTH_H

#include <Arduino.h>
#include <I2S.h>
#include "config.h"

void setupAudio();
void updateAudio(); // Appelé dans la loop pour remplir le buffer
void playNote(float freq);
void playNotes(const float* freqs, int count); // Polyphonie simple (count <= MAX_VOICES)
void stopNote();

// Réglages globaux (0.0..1.0)
void setMasterVolume(float volume01);
void setTone(float tone01); // 0 = doux/pur, 1 = plus riche/brillant

// 0 = sine (doux), 1 = triangle (rond), 2 = soft-square (plus présent)
void setWaveform(int waveform);

#endif