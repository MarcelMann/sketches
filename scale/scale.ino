#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include "HX711.h"
#include <EEPROM.h>
#include <PubSubClient.h> // Im Bibliotheksverwalter installieren!
#include <ESP8266WiFiMulti.h>
#include "secrets.h" // Datei secrets.h mit WLAN-Zugangsdaten erstellen

#if !defined(SSID_1) || !defined(PASSWORD_1)
#error "Add your WiFi credentials in secrets.h"
#endif

#define ADDR_SCALE 0x40
#define ADDR_OFFSET 0x44
#define MQTT_INTERVAL 2000
HX711 myScale;
uint8_t dataPin = 13;
uint8_t clockPin = 12;

// MQTT Konfiguration
const char* mqtt_server = "192.168.178.230"; // IP des PCs/Raspberry Pi angeben
const int mqtt_port = 1883;
const char* mqtt_topic = "sensor/weight";

ESP8266WebServer server(80);
WiFiClient espClient;
ESP8266WiFiMulti wifiMulti;
PubSubClient mqttClient(espClient);

unsigned long lastMqttPublish = 0;

float eep_read_float(uint16_t address) {
  union {
    uint8_t u8[4];
    float f;
  } eep32;

  eep32.u8[0] = EEPROM.read(address);
  eep32.u8[1] = EEPROM.read(address + 1);
  eep32.u8[2] = EEPROM.read(address + 2);
  eep32.u8[3] = EEPROM.read(address + 3);

  return eep32.f;
}

void eep_write_float(uint16_t address, float value) {
  union {
    uint8_t u8[4];
    float f;
  } eep32;

  eep32.f = value;

  EEPROM.write(address, eep32.u8[0]);
  EEPROM.write(address + 1, eep32.u8[1]);
  EEPROM.write(address + 2, eep32.u8[2]);
  EEPROM.write(address + 3, eep32.u8[3]);

  EEPROM.commit();
}

// Funktion zur Ermittlung des aktuellen Gewichts
float getWeightValue() {
  return myScale.get_units();
}

// Hauptseite: Liefert das HTML-Gerüst mit integriertem Live-Update per JavaScript
void handleRoot() {
  String html = "<!DOCTYPE html><html><head><meta charset='UTF-8'><title>Gewichtssensor</title>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  html += "<style>body{font-family:sans-serif;text-align:center;padding-top:50px;}h1{color:#333;}</style>";
  html += "<script>";
  html += "function updateWeight() {";
  html += "  fetch('/weight')";
  html += "    .then(response => response.json())";
  html += "    .then(data => {";
  html += "      document.getElementById('weight-display').innerText = data.weight.toFixed(3) + ' kg';";
  html += "    })";
  html += "    .catch(err => console.error('Fehler beim Abrufen des Gewichts:', err));";
  html += "}";
  html += "setInterval(updateWeight, 1000);"; // Aktualisierung jede Sekunde (1000ms)
  html += "</script>";
  html += "</head><body>";
  html += "<h1>Aktuelles Gewicht</h1>";
  // Startwert direkt beim ersten Laden anzeigen
  html += "<p id='weight-display' style='font-size:48px;font-weight:bold;color:#007BFF;'>" + String(getWeightValue(), 2) + " kg</p>";
  html += "<p><a href='/cal'>Zur Kalibrierung</a></p>";
  html += "</body></html>";
  
  server.send(200, "text/html", html);
}
// Neuer API-Endpunkt: Liefert nur das aktuelle Gewicht als reines JSON-Objekt
void handleGetWeight() {
  float weight = getWeightValue();
  String json = "{\"weight\":" + String(weight, 3) + "}";
  server.send(200, "application/json", json);
}

// Kalibrierungsseite: Passwortgeschützt mit Buttons für calz und caln
void handleCalibration() {
  // HTTP Basic Authentication prüfen
  if (!server.authenticate(WWW_USER, WWW_PASS)) {
    return server.requestAuthentication();
  }

  String html = "<!DOCTYPE html><html><head><meta charset='UTF-8'><title>Kalibrierung</title>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  html += "<style>body{font-family:sans-serif;margin:30px;}button,input{padding:10px;font-size:16px;margin:5px;}button{background:#007BFF;color:white;border:none;cursor:pointer;}button:hover{background:#0056b3;}</style></head><body>";
  html += "<h1>Sensor-Kalibrierung</h1>";
  
  // Bereich für CALZ
  html += "<div style='margin-bottom:30px;'>";
  html += "<h3>Nullpunkt kalibrieren (CALZ)</h3>";
  html += "<form action='/calz' method='POST'><button type='submit'>calz auslösen</button></form>";
  html += "</div>";

  // Bereich für CALN
  html += "<div>";
  html += "<h3>Gewicht kalibrieren (CALN)</h3>";
  html += "<form action='/caln' method='POST'>";
  html += "<input type='number' step='any' name='weight_val' placeholder='z.B. 5.00' required> ";
  html += "<button type='submit'>caln senden</button>";
  html += "</form>";
  html += "</div>";

  html += "<p style='margin-top:40px;'><a href='/'>Zurück zur Hauptseite</a></p>";
  html += "</body></html>";

  server.send(200, "text/html", html);
}

// Aktion: Nullpunkt-Kalibrierung (calz)
void handleCalz() {
  if (!server.authenticate(WWW_USER, WWW_PASS)) {
    return server.requestAuthentication();
  }
  
  Serial.println("Aktion 'calz' wurde ausgelöst (Nullpunkt).");
  myScale.tare(20);
  int32_t offset = myScale.get_offset();
  Serial.print("Neuer Offset: ");
  Serial.println(offset);
  myScale.set_offset(offset);  
  Serial.println("Offset wurde gesetzt.");
  eep_write_float(ADDR_OFFSET, offset);
  Serial.println("Offset in EEPROM gespeichert.");
  // Benutzer zurück zur Kalibrierungsseite leiten
  server.sendHeader("Location", "/cal");
  server.send(303);
}

// Aktion: Gewichts-Kalibrierung (caln) mit Übergabewert
void handleCaln() {
  if (!server.authenticate(WWW_USER, WWW_PASS)) {
    return server.requestAuthentication();
  }

  if (server.hasArg("weight_val")) {
    String valStr = server.arg("weight_val");
    float cal_weight = valStr.toFloat();
    
    Serial.print("Aktion 'caln' wurde ausgelöst. Eingegebener Wert: ");
    Serial.println(cal_weight);
    Serial.println("Kalibrierung wird durchgeführt...");
    myScale.calibrate_scale(cal_weight, 20);
    float scale = myScale.get_scale();
    Serial.print("Neuer Scale-Faktor: ");
    Serial.println(scale, 6);
    myScale.set_scale(scale);
    Serial.println("Scale-Faktor wurde gesetzt.");
    eep_write_float(ADDR_SCALE, scale);
    Serial.println("Scale-Faktor in EEPROM gespeichert.");
  }

  // Benutzer zurück zur Kalibrierungsseite leiten
  server.sendHeader("Location", "/cal");
  server.send(303);
}

void reconnectMqtt() {
  while (!mqttClient.connected()) {
    Serial.print("Versuche MQTT-Verbindung...");
    if (mqttClient.connect("ESP8266_WeightClient")) {
      Serial.println("verbunden");
    } else {
      Serial.print("Fehler, rc="); Serial.print(mqttClient.state());
      Serial.println(" Nächster Versuch in 5 Sekunden");
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println();

  Serial.println(__FILE__);
  Serial.print("HX711_LIB_VERSION: ");
  Serial.println(HX711_LIB_VERSION);
  Serial.println();

  EEPROM.begin(512);
  float offset = eep_read_float(ADDR_OFFSET);
  float scale = eep_read_float(ADDR_SCALE);
  
  myScale.begin(dataPin, clockPin);
  myScale.set_gain(HX711_CHANNEL_A_GAIN_64);
  myScale.set_offset(offset);
  myScale.set_scale(scale);

  // WLAN Verbindung aufbauen
  
  wifiMulti.addAP(SSID_1, PASSWORD_1);
#if defined(SSID_2) && defined(PASSWORD_2)
  wifiMulti.addAP(SSID_2, PASSWORD_2);
#endif
  Serial.print("Verbinde mit bestem verfügbaren WLAN...");
  while (wifiMulti.run() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nVerbunden mit: " + WiFi.SSID());
  Serial.print("Erfolgreich verbunden! IP-Adresse: ");
  Serial.println(WiFi.localIP());

  // Routing definieren
  server.on("/", HTTP_GET, handleRoot);
  server.on("/weight", HTTP_GET, handleGetWeight); // Neuer Endpunkt für JavaScript
  server.on("/cal", HTTP_GET, handleCalibration);
  server.on("/calz", HTTP_POST, handleCalz);
  server.on("/caln", HTTP_POST, handleCaln);

  // Server starten
  server.begin();
  Serial.println("HTTP-Server gestartet.");
  mqttClient.setServer(mqtt_server, mqtt_port);
  Serial.println("MQTT-Server gestartet.");

}

void loop() {
  server.handleClient();

  if (!mqttClient.connected()) {
    reconnectMqtt();
  }
  mqttClient.loop();

  // Zyklischer MQTT-Versand ohne blockierendes delay()
  unsigned long now = millis();
  if (now - lastMqttPublish > MQTT_INTERVAL) {
    lastMqttPublish = now;
    float currentWeight = getWeightValue();
    
    // Wert als reinen Text oder Zahl publishen (wichtig für Telegraf)
    String payload = String(currentWeight, 3);
    mqttClient.publish(mqtt_topic, payload.c_str());
    Serial.println("MQTT-Payload gesendet: " + payload);
  }}
