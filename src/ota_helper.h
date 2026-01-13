#ifndef OTA_HELPER_H
#define OTA_HELPER_H

#include <Arduino.h>
#include <WiFi.h>
#include <ArduinoOTA.h>

// --- CONFIGURATION WIFI ---
const char* ssid = "Numericable-9413";      // <--- MODIFIER ICI
const char* password = "7hjr35eec5tw"; // <--- MODIFIER ICI
const char* deviceName = "Sprig-Console";   // Nom visible sur le réseau

void setupOTA() {
  Serial.begin(115200);
  
  // 1. Connexion WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  
  // Attente de connexion (max 10 secondes)
  unsigned long startAttempt = millis();
  while (WiFi.waitForConnectResult() != WL_CONNECTED) {
    Serial.print(".");
    delay(500);
    // Si pas de wifi après 10s, on reboot pour réessayer
    if (millis() - startAttempt > 10000) {
        Serial.println("\nEchec WiFi -> Reboot");
    }
  }

  Serial.println("\nWiFi Connecte !");
  Serial.print("Adresse IP : ");
  Serial.println(WiFi.localIP()); // NOTEZ CETTE IP pour platformio.ini

  // 2. Configuration OTA
  ArduinoOTA.setHostname(deviceName);

  ArduinoOTA.onStart([]() {
    String type;
    if (ArduinoOTA.getCommand() == U_FLASH) {
      type = "sketch";
    } else { // U_FS
      type = "filesystem";
    }
    // NOTE : Si vous codez l'écran plus tard, affichez "MISE A JOUR..." ici
    Serial.println("Start updating " + type);
  });

  ArduinoOTA.onEnd([]() {
    Serial.println("\nFin de la mise a jour !");
  });

  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("Progression: %u%%\r", (progress / (total / 100)));
  });

  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("Erreur[%u]: ", error);
    if (error == OTA_AUTH_ERROR) Serial.println("Auth Failed");
    else if (error == OTA_BEGIN_ERROR) Serial.println("Begin Failed");
    else if (error == OTA_CONNECT_ERROR) Serial.println("Connect Failed");
    else if (error == OTA_RECEIVE_ERROR) Serial.println("Receive Failed");
    else if (error == OTA_END_ERROR) Serial.println("End Failed");
  });

  ArduinoOTA.begin();
  Serial.println("Prêt pour OTA");
}

#endif