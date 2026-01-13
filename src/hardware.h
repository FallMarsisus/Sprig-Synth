#ifndef HARDWARE_H
#define HARDWARE_H

#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include "config.h"

extern Adafruit_ST7735 tft;

void setupHardware();
bool isButtonPressed(int pin);

// --- GETKEY (API simple) ---
// Vocabulaire physique des boutons:
// Gauche écran: W S A D  |  Droite écran: I K J L
// Appeler updateButtons() une fois par loop() avant d'utiliser keyPressed()/keyReleased().
enum Key : uint8_t {
	KEY_NONE = 0,
	KEY_W,
	KEY_S,
	KEY_A,
	KEY_D,
	KEY_I,
	KEY_K,
	KEY_J,
	KEY_L,
};

// Alias compat (si vous aviez déjà du code avec ces noms)
#define KEY_UP    KEY_W
#define KEY_DOWN  KEY_S
#define KEY_LEFT  KEY_A
#define KEY_RIGHT KEY_D
#define KEY_BTN_A KEY_I
#define KEY_BTN_B KEY_K
#define KEY_BTN_X KEY_J
#define KEY_BTN_Y KEY_L

void updateButtons();
bool keyDown(Key key);        // true tant que la touche est maintenue
bool keyPressed(Key key);     // true uniquement au front montant
bool keyReleased(Key key);    // true uniquement au relâchement
Key  getKey();                // première touche enfoncée (priorité fixe), sinon KEY_NONE
Key  getKeyPressed();         // première touche "just pressed" (évite l'auto-repeat)

#endif