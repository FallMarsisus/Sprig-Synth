#include "hardware.h"

static bool s_now[8]  = {false};
static bool s_prev[8] = {false};

static int keyToPin(Key key) {
    switch (key) {
        case KEY_W: return PIN_BTN_UP;    // GPIO 5
        case KEY_S: return PIN_BTN_DOWN;  // GPIO 7
        case KEY_A: return PIN_BTN_LEFT;  // GPIO 6
        case KEY_D: return PIN_BTN_RIGHT; // GPIO 8
        case KEY_I: return PIN_BTN_A;     // GPIO 12
        case KEY_K: return PIN_BTN_B;     // GPIO 14
        case KEY_J: return PIN_BTN_X;     // GPIO 13
        case KEY_L: return PIN_BTN_Y;     // GPIO 15
        default:        return -1;
    }
}

static int keyIndex(Key key) {
    switch (key) {
        case KEY_W: return 0;
        case KEY_S: return 1;
        case KEY_A: return 2;
        case KEY_D: return 3;
        case KEY_I: return 4;
        case KEY_K: return 5;
        case KEY_J: return 6;
        case KEY_L: return 7;
        default:        return -1;
    }
}

// Définition de l'écran (128x160 ou 128x128 selon modele Sprig)
Adafruit_ST7735 tft = Adafruit_ST7735(PIN_LCD_CS, PIN_LCD_DC, PIN_LCD_RST);

void setupHardware() {
    // Boutons en Input Pullup
    pinMode(PIN_BTN_RIGHT, INPUT_PULLUP);
    pinMode(PIN_BTN_LEFT, INPUT_PULLUP);
    pinMode(PIN_BTN_UP, INPUT_PULLUP);
    pinMode(PIN_BTN_DOWN, INPUT_PULLUP);
    pinMode(PIN_BTN_A, INPUT_PULLUP);
    pinMode(PIN_BTN_B, INPUT_PULLUP);
    pinMode(PIN_BTN_X, INPUT_PULLUP);
    pinMode(PIN_BTN_Y, INPUT_PULLUP);

    // Init Écran
    tft.initR(INITR_BLACKTAB); // Essaie INITR_GREENTAB si couleurs bizarres
    // L'écran était à l'envers: rotation 3 (paysage retourné 180°)
    tft.setRotation(3);
    tft.fillScreen(ST77XX_BLACK);
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(1);
    tft.setCursor(10, 10);
    tft.print("Sprig Synth");

    // Init états boutons
    updateButtons();
}

bool isButtonPressed(int pin) {
    return digitalRead(pin) == LOW; // LOW parce que PULLUP
}

void updateButtons() {
    // Copie l'état courant vers l'état précédent
    for (int i = 0; i < 8; i++) s_prev[i] = s_now[i];

    // Lit le nouvel état (W S A D I K J L)
    s_now[0] = isButtonPressed(PIN_BTN_UP);    // W
    s_now[1] = isButtonPressed(PIN_BTN_DOWN);  // S
    s_now[2] = isButtonPressed(PIN_BTN_LEFT);  // A
    s_now[3] = isButtonPressed(PIN_BTN_RIGHT); // D
    s_now[4] = isButtonPressed(PIN_BTN_A);     // I
    s_now[5] = isButtonPressed(PIN_BTN_B);     // K
    s_now[6] = isButtonPressed(PIN_BTN_X);     // J
    s_now[7] = isButtonPressed(PIN_BTN_Y);     // L
}

bool keyDown(Key key) {
    int idx = keyIndex(key);
    if (idx < 0) return false;
    return s_now[idx];
}

bool keyPressed(Key key) {
    int idx = keyIndex(key);
    if (idx < 0) return false;
    return s_now[idx] && !s_prev[idx];
}

bool keyReleased(Key key) {
    int idx = keyIndex(key);
    if (idx < 0) return false;
    return !s_now[idx] && s_prev[idx];
}

Key getKey() {
    // Priorité simple (utile pour menus)
    if (keyDown(KEY_W)) return KEY_W;
    if (keyDown(KEY_S)) return KEY_S;
    if (keyDown(KEY_A)) return KEY_A;
    if (keyDown(KEY_D)) return KEY_D;
    if (keyDown(KEY_I)) return KEY_I;
    if (keyDown(KEY_K)) return KEY_K;
    if (keyDown(KEY_J)) return KEY_J;
    if (keyDown(KEY_L)) return KEY_L;
    return KEY_NONE;
}

Key getKeyPressed() {
    // Même priorité, mais sur front montant (évite que ça défile trop vite)
    if (keyPressed(KEY_W)) return KEY_W;
    if (keyPressed(KEY_S)) return KEY_S;
    if (keyPressed(KEY_A)) return KEY_A;
    if (keyPressed(KEY_D)) return KEY_D;
    if (keyPressed(KEY_I)) return KEY_I;
    if (keyPressed(KEY_K)) return KEY_K;
    if (keyPressed(KEY_J)) return KEY_J;
    if (keyPressed(KEY_L)) return KEY_L;
    return KEY_NONE;
}