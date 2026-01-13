#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// --- PINOUT ---
// Boutons (Pull-up, mapping demandé)
// Gauche de l'écran (W S A D) => Haut, Bas, Gauche, Droite
#define PIN_BTN_UP    5   // W
#define PIN_BTN_DOWN  7   // S
#define PIN_BTN_LEFT  6   // A
#define PIN_BTN_RIGHT 8   // D

// Droite de l'écran (I K J L) mappés sur A/B/X/Y dans cet ordre
// I -> A, K -> B, J -> X, L -> Y
#define PIN_BTN_A     12  // I
#define PIN_BTN_B     14  // K
#define PIN_BTN_X     13  // J
#define PIN_BTN_Y     15  // L

// Écran ST7735
#define PIN_LCD_CS   20
#define PIN_LCD_DC   22
#define PIN_LCD_RST  26
#define PIN_LCD_MOSI 19
#define PIN_LCD_SCLK 18
// Note: LED Ecran souvent sur 28 ou direct 3.3v

// Audio I2S (MAX98357A)
#define PIN_I2S_DATA  9
#define PIN_I2S_BCLK  10 
#define PIN_I2S_LRCK  11 // <--- VERIFIER CE PIN (Souvent à coté du 10)

// --- REGLAGES SYNTH ---
#define SAMPLE_RATE 22050
#define NUM_STEPS 8

#endif