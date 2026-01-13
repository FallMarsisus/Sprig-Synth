#include <Arduino.h>
#include <LittleFS.h>
#include <math.h>
#include "ota_helper.h"
#include "config.h"
#include "hardware.h"
#include "synth.h"

// --- VOS VARIABLES GLOBALES ---
// Ajoutez ici l'état de votre application
int cursorX = 0; // index de colonne (step)
int cursorY = 0; // index de ligne (note)
bool buttonPressed = false;
int metronome = 80;
int measure_time = 8;
int nb_notes_vert = 12;
float masterVolume = 0.85f; // 0..1
float toneAmount = 0.25f;   // 0..1
int soundForm = 0;          // 0=SIN, 1=TRI, 2=SQR
bool pause = false;

bool menuOpen = false;
int menuIndex = 0; // 0=BPM, 1=FORM, 2=VOL, 3=TONE
// Notes (par ligne) calculées automatiquement en demi-tons (chromatique).
// Index 0 = ligne du haut (note la plus aiguë), index nb_notes_vert-1 = bas (plus grave).
float* notes_freqs = nullptr;
int** sequencer_data;
int last_step_time = 0;
int playStep = 0;
unsigned long noteStopTime = 0;
bool playingFlag = false;
bool setup1_finished = false;
// NOTE: Le système GetKey est dans `hardware.*`.
// Dans loop(): appeler updateButtons() puis utiliser keyDown()/keyPressed()/getKey().

// --- Helpers de layout (supprime les espaces dus aux divisions entières) ---
static inline int gridTop() { return 25; }
static inline int gridW() { return tft.width(); }
static inline int gridH() { return tft.height() - gridTop(); }

static inline int stepX0(int step) { return (step * gridW()) / measure_time; }
static inline int stepX1(int step) { return ((step + 1) * gridW()) / measure_time; }

static inline int noteY0(int note) { return gridTop() + (note * gridH()) / nb_notes_vert; }
static inline int noteY1(int note) { return gridTop() + ((note + 1) * gridH()) / nb_notes_vert; }

static inline int cellInnerX(int x0) { return x0 + 1; }
static inline int cellInnerY(int y0) { return y0 + 1; }
static inline int cellInnerW(int x0, int x1) { return max(0, (x1 - x0) - 2); }
static inline int cellInnerH(int y0, int y1) { return max(0, (y1 - y0) - 2); }

void drawCellFill(int step, int note);
void toggleCell(int step, int note);

static inline float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline int clampi(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline float midiToFreq(int midi) {
    // 12-TET: A4 = 440Hz, MIDI 69
    return 440.0f * powf(2.0f, (midi - 69) / 12.0f);
}

static inline bool isBlackKey(int midi) {
    // Do#, Ré#, Fa#, Sol#, La# (1,3,6,8,10)
    switch (midi % 12) {
        case 1:
        case 3:
        case 6:
        case 8:
        case 10:
            return true;
        default:
            return false;
    }
}

static inline int rowToMidi(int row) {
    // Choix simple: plage chromatique à partir de C4.
    // On veut que le haut soit le plus aigu => on inverse.
    const int baseMidi = 60; // C4
    return baseMidi + (nb_notes_vert - 1 - row);
}

static inline uint16_t noteRowColor(int row) {
    // (ancienne utilisation pour colorer des éléments) - gardée si besoin.
    int midi = rowToMidi(row);
    return isBlackKey(midi) ? ST77XX_CYAN : ST77XX_GREEN;
}

static inline uint16_t dim565(uint16_t c) {
    // Atténue une couleur RGB565 (approx /2) pour des lignes de grille plus discrètes
    return (c >> 1) & 0x7BEF;
}

static inline uint16_t rowBgColor(int row) {
    // FOND par rangée: notes naturelles = noir, demi-tons = bleu très sombre.
    // (ne change pas la couleur des lignes ni des cases)
    int midi = rowToMidi(row);
    if (isBlackKey(midi)) {
        // Bleu très sombre en RGB565 (subtil, lisible sous la grille)
        return 0x0010;
    }
    return ST77XX_BLACK;
}

void show_grid() {
    // Ne pas toucher à la bande du haut (0..gridTop-1): réservée à la barre d'infos
    tft.fillRect(0, gridTop(), tft.width(), tft.height() - gridTop(), ST77XX_BLACK);
    tft.setTextColor(ST77XX_CASET);

    // Fond par rangée (avant les lignes)
    for (int row = 0; row < nb_notes_vert; row++) {
        int y0 = noteY0(row);
        int y1 = noteY1(row);
        tft.fillRect(0, y0, tft.width(), y1 - y0, rowBgColor(row));
    }

    // Lignes verticales (steps)
    for (int s = 0; s <= measure_time; s++) {
        int x = (s * gridW()) / measure_time;
        tft.drawLine(x, gridTop(), x, tft.height() - 1, ST77XX_CASET);
    }

    // Lignes horizontales
    for (int n = 0; n <= nb_notes_vert; n++) {
        int y = gridTop() + (n * gridH()) / nb_notes_vert;
        tft.drawLine(0, y, tft.width() - 1, y, ST77XX_CASET);
    }

    // Remplissage des cases actives
    for (int s = 0; s < measure_time; s++) {
        for (int n = 0; n < nb_notes_vert; n++) {
            if (sequencer_data[s][n]) drawCellFill(s, n);
        }
    }
}

void drawCellFill(int step, int note) {
    int x0 = stepX0(step);
    int x1 = stepX1(step);
    int y0 = noteY0(note);
    int y1 = noteY1(note);
    // Case active: couleur unique (ne dépend pas du ton/demi-ton)
    tft.fillRect(cellInnerX(x0), cellInnerY(y0), cellInnerW(x0, x1), cellInnerH(y0, y1), ST77XX_GREEN);
}

void clearCellFill(int step, int note) {
    int x0 = stepX0(step);
    int x1 = stepX1(step);
    int y0 = noteY0(note);
    int y1 = noteY1(note);
    // Case inactive: restaurer le fond de la rangée (teinté)
    tft.fillRect(cellInnerX(x0), cellInnerY(y0), cellInnerW(x0, x1), cellInnerH(y0, y1), rowBgColor(note));
}

void toggleCell(int step, int note) {
    if (step < 0 || step >= measure_time) return;
    if (note < 0 || note >= nb_notes_vert) return;
    sequencer_data[step][note] = 1 - sequencer_data[step][note];
    if (sequencer_data[step][note]) drawCellFill(step, note);
    else clearCellFill(step, note);
}

void show_cursor(int x, int y) {
  static int lastX = -1;
  static int lastY = -1;

  // Effacer / restaurer l'ancien curseur en fonction de l'état de la cellule
    if (lastX != -1 && lastY != -1) {
        if (lastX != x || lastY != y) {
            // restaure l'ancien état de cellule
            if (sequencer_data[lastX][lastY] == 1) drawCellFill(lastX, lastY);
            else clearCellFill(lastX, lastY);
        }
    }

  // Dessiner le nouveau curseur (outline jaune)
    int x0 = stepX0(x);
    int x1 = stepX1(x);
    int y0 = noteY0(y);
    int y1 = noteY1(y);
    tft.drawRect(cellInnerX(x0), cellInnerY(y0), cellInnerW(x0, x1), cellInnerH(y0, y1), ST77XX_YELLOW);

  lastX = x;
  lastY = y;
}

static bool stepHasAnyNote(int step) {
    if (step < 0 || step >= measure_time) return false;
    for (int n = 0; n < nb_notes_vert; n++) {
        if (sequencer_data[step][n]) return true;
    }
    return false;
}

static void drawTopBar(bool force) {
    static int lastBpm = -1;
    static int lastPlayStep = -1;
    static float lastVol = -1.0f;
    static float lastTone = -1.0f;
    static int lastCursorX = -1;
    static int lastForm = -1;

    if (!force) {
        if (lastBpm == metronome && lastPlayStep == playStep && lastCursorX == cursorX &&
            fabsf(lastVol - masterVolume) < 0.001f && fabsf(lastTone - toneAmount) < 0.001f &&
            lastForm == soundForm) {
            return;
        }
    }

    tft.fillRect(0, 0, tft.width(), gridTop(), ST77XX_BLACK);

    // Mini-cases (une par step)
    const int boxY = 0;
    const int boxH = 12;
    for (int s = 0; s < measure_time; s++) {
        int x0 = stepX0(s);
        int x1 = stepX1(s);

        // Fond léger (gris) / playStep (rouge)
        uint16_t fill = (s == playStep) ? ST77XX_RED : 0x0841;
        tft.fillRect(x0 + 1, boxY + 1, max(0, x1 - x0 - 2), boxH - 2, fill);
        tft.drawRect(x0, boxY, max(0, x1 - x0), boxH, ST77XX_CASET);

        // Indicateur "il y a des notes" (petit point)
        if (stepHasAnyNote(s)) {
            int cx = (x0 + x1) / 2;
            tft.drawPixel(cx, boxY + boxH - 3, ST77XX_GREEN);
        }

        // Curseur édition = outline jaune
        if (s == cursorX) {
            tft.drawRect(x0 + 1, boxY + 1, max(0, x1 - x0 - 2), boxH - 2, ST77XX_YELLOW);
        }
    }

    // Texte infos (1 seule ligne, compact)
    tft.setTextSize(1);
    tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
    tft.setTextWrap(false);

    char line[32];
    int shownStep = playStep + 1;
    char wf = (soundForm == 0) ? 'S' : (soundForm == 1) ? 'T' : 'Q';
    // 1 ligne compacte
    snprintf(line, sizeof(line), "B%3d %02d/%d V%02d T%02d W%c",
             metronome,
             shownStep,
             measure_time,
             (int)(masterVolume * 100.0f + 0.5f),
             (int)(toneAmount * 100.0f + 0.5f),
             wf);
    tft.setCursor(2, 14);
    tft.print(line);

    lastBpm = metronome;
    lastPlayStep = playStep;
    lastVol = masterVolume;
    lastTone = toneAmount;
    lastCursorX = cursorX;
    lastForm = soundForm;
}

static void drawMenu(bool fullRedraw) {
    // Menu plein écran (plus de place, plus lisible)
    if (fullRedraw) {
        tft.fillScreen(ST77XX_BLACK);
    }

    tft.setTextSize(1);
    tft.setTextWrap(false);

    // Titre
    tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
    tft.setCursor(6, 6);
    tft.print("MENU");

    // Indications
    tft.setTextColor(ST77XX_CASET, ST77XX_BLACK);
    tft.setCursor(6, 18);
    tft.print("W/S: select  A/D: change  L: close");

    // Zone items
    const int top = 32;
    const int itemH = 20;
    const int left = 6;
    const int right = tft.width() - 6;

    auto drawSlider = [&](int x, int y, int w, int h, float value01, uint16_t color) {
        int innerW = max(0, w - 2);
        int fillW = (int)(innerW * clampf(value01, 0.0f, 1.0f) + 0.5f);
        tft.drawRect(x, y, w, h, ST77XX_CASET);
        tft.fillRect(x + 1, y + 1, fillW, max(0, h - 2), color);
        if (fillW < innerW) {
            tft.fillRect(x + 1 + fillW, y + 1, innerW - fillW, max(0, h - 2), ST77XX_BLACK);
        }
    };

    auto drawItemLine = [&](int idx, int y, const char* label, const char* value, bool slider, float sliderVal) {
        uint16_t bg = (idx == menuIndex) ? 0x0841 : ST77XX_BLACK;
        tft.fillRect(0, y, tft.width(), itemH, bg);

        // Indicateur de sélection
        tft.setTextColor(ST77XX_YELLOW, bg);
        tft.setCursor(left, y + 6);
        tft.print((idx == menuIndex) ? ">" : " ");

        // Label
        tft.setTextColor(ST77XX_WHITE, bg);
        tft.setCursor(left + 10, y + 6);
        tft.print(label);

        // Valeur à droite
        tft.setCursor(right - (int)strlen(value) * 6, y + 6);
        tft.print(value);

        // Slider optionnel
        if (slider) {
            int sx = left + 10;
            int sw = tft.width() - (sx + 6);
            int sy = y + itemH - 7;
            drawSlider(sx, sy, sw, 6, sliderVal, ST77XX_GREEN);
        }
    };

    char bpmStr[16];
    snprintf(bpmStr, sizeof(bpmStr), "%d", metronome);
    const char* formStr = (soundForm == 0) ? "SINE" : (soundForm == 1) ? "TRI" : "SQR";
    char volStr[16];
    snprintf(volStr, sizeof(volStr), "%d%%", (int)(masterVolume * 100.0f + 0.5f));
    char toneStr[16];
    snprintf(toneStr, sizeof(toneStr), "%d%%", (int)(toneAmount * 100.0f + 0.5f));

    drawItemLine(0, top + 0 * itemH, "Metronome", bpmStr, false, 0.0f);
    drawItemLine(1, top + 1 * itemH, "Forme", formStr, false, 0.0f);
    drawItemLine(2, top + 2 * itemH, "Volume", volStr, true, masterVolume);
    drawItemLine(3, top + 3 * itemH, "Timbre", toneStr, true, toneAmount);

    // Hint BPM
    if (menuIndex == 0) {
        tft.setTextColor(ST77XX_CASET, ST77XX_BLACK);
        tft.setCursor(6, tft.height() - 10);
        tft.print("BPM par pas de 5");
    } else if (menuIndex == 1) {
        tft.setTextColor(ST77XX_CASET, ST77XX_BLACK);
        tft.setCursor(6, tft.height() - 10);
        tft.print("SINE / TRI / SQR");
    }
}



void setup() {
    // 1. Initialisation Système
    if (!LittleFS.begin()) { LittleFS.format(); LittleFS.begin(); }
    
    setupHardware(); // Écran + Boutons
    setupAudio();    // Audio I2S
    setMasterVolume(masterVolume);
    setTone(toneAmount);
    setWaveform(soundForm);

    // 2. Votre Initialisation
    tft.fillScreen(ST77XX_BLACK);
    tft.setCursor(10, 50);
    tft.setTextSize(1);
    tft.setTextColor(ST77XX_WHITE);
    // Initialisation séquenceur
    sequencer_data = new int*[measure_time];
    for (int i = 0; i < measure_time; i++) {
        sequencer_data[i] = new int[nb_notes_vert];
        for (int j = 0; j < nb_notes_vert; j++) {
            sequencer_data[i][j] = 0; // Vide
        }
    }

    // Génère les fréquences (chromatique, demi-tons)
    // Exemple avec nb_notes_vert=8: C4..G4, affiché avec G4 en haut.
    notes_freqs = new float[nb_notes_vert];
    for (int row = 0; row < nb_notes_vert; row++) {
        notes_freqs[row] = midiToFreq(rowToMidi(row));
    }

    show_grid();
    drawTopBar(true);
    last_step_time = millis();
}

void loop() {
    // IMPORTANT: l'audio tourne sur le coeur 1 (loop1) via updateAudio().
    // Ne PAS appeler updateAudio() ici (sinon accès concurrent à l'I2S).
    updateButtons();
    if(!setup1_finished){
      updateAudio();
    }
    
    // IMPORTANT: pour les menus/curseurs, utilisez getKeyPressed() sinon ça "répète" trop vite.
    Key k = getKeyPressed();

    // Menu (toggle sur L)
    if (k == KEY_L) {
        menuOpen = !menuOpen;
        if (menuOpen) {
            menuIndex = 0;
            drawMenu(true);
        } else {
            show_grid();
            drawTopBar(true);
        }
        return;
    }

    // --- 1. LECTURE DES CONTRÔLES ---
    
    // --- PLAYBACK ---
    // IMPORTANT: avant, stopNote() était appelé en permanence => le séquenceur n'avait jamais le temps de sonner.
    int stepIntervalMs = 60000 / max(1, metronome);
    if (millis() - last_step_time >= stepIntervalMs) {
        last_step_time += stepIntervalMs;
        playStep++;
        if (playStep >= measure_time) playStep = 0;
        drawTopBar(false);

        // Polyphonie: joue toutes les notes actives du step
        float chord[8];
        int chordCount = 0;
        for (int n = 0; n < nb_notes_vert; n++) {
            if (sequencer_data[playStep][n] == 1) {
                chord[chordCount++] = notes_freqs[n];
                if (chordCount >= 8) break;
            }
        }

        if (chordCount > 0) {
            playNotes(chord, chordCount);
            // Pas de stop automatique: on laisse les notes tenir jusqu'au prochain step
            // (fondu géré par l'enveloppe dans le synth)
            playingFlag = true;
        } else {
            stopNote();
            playingFlag = false;
        }
    }

    // Exemple : Lecture "One Shot" (Un seul déclenchement par appui)
    
    // Exemple : GetKey (pratique pour menus)
    // Key k = getKey();
    // if (k != KEY_NONE) { ... }
    if (menuOpen) {
        bool changed = false;
        if (k == KEY_W) {
            menuIndex = (menuIndex + 3) % 4;
            changed = true;
        } else if (k == KEY_S) {
            menuIndex = (menuIndex + 1) % 4;
            changed = true;
        } else if (k == KEY_A || k == KEY_D) {
            int dir = (k == KEY_D) ? 1 : -1;
            if (menuIndex == 0) {
                metronome = clampi(metronome + dir * 5, 30, 300);
                changed = true;
            } else if (menuIndex == 1) {
                soundForm += dir;
                if (soundForm < 0) soundForm = 2;
                if (soundForm > 2) soundForm = 0;
                setWaveform(soundForm);
                changed = true;
            } else if (menuIndex == 2) {
                masterVolume = clampf(masterVolume + dir * 0.05f, 0.0f, 1.0f);
                setMasterVolume(masterVolume);
                changed = true;
            } else if (menuIndex == 3) {
                toneAmount = clampf(toneAmount + dir * 0.05f, 0.0f, 1.0f);
                setTone(toneAmount);
                changed = true;
            }
        }

        if (changed) {
            drawMenu(false);
            drawTopBar(false);
        }
        return;
    }

    if (k == KEY_I) {
        // Toggle la cellule (step/note)
        toggleCell(cursorX, cursorY);
    }
    if (k == KEY_D) {
        cursorX++;
        if (cursorX >= measure_time) cursorX = 0;
    }
    if (k == KEY_A) {
        cursorX--;
        if (cursorX < 0) cursorX = measure_time - 1;
    }
    if (k == KEY_S) {
        cursorY++;
        if (cursorY >= nb_notes_vert) cursorY = 0;
    }
    if (k == KEY_W) {
        cursorY--;
        if (cursorY < 0) cursorY = nb_notes_vert - 1;
    }
    if (k == KEY_K) {
      pause = !pause;
    }
    if(pause){
      stopNote();
      return;
    }
    // --- 2. VOTRE LOGIQUE ---
    // Mettez à jour vos variables, positions, scores ici...

    


    // --- 3. DESSIN ---
    // Mettez à jour l'écran ici
    // Astuce: Ne redessinez que ce qui change pour éviter le clignotement

    // Barre d'infos (après input)
    drawTopBar(false);

    // Curseur UI (à la fin pour être instantané après input)
    show_cursor(cursorX, cursorY);
}

void setup1(){
  setupOTA();      // Upload WiFi
  setup1_finished = true;
}

void loop1(){
    updateAudio();
    ArduinoOTA.handle(); // Pour l'upload sans fil
}
