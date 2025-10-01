/*
 * Robo Soccer Bot - ESP8266 Wemos D1 mini Pro
 * ----------------------------------------------------
 * Features:
 * - Runs as Wi-Fi hotspot at IP 192.168.4.1
 * - HTTP endpoints for movement, start/stop, speed, emoji, status
 * - Controls 4 DC motors via 2x BTS7960D motor drivers
 * - Displays emoji patterns on 4 cascaded MAX7219 LED matrices
 * - Reads battery voltage and reports percentage
 *
 * ----------------------------------------------------
 * Required libraries:
 * - ESP8266WiFi
 * - ESP8266WebServer
 * - LedControl (install via Library Manager)
 */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <LedControl.h>

// ====================================================
// -------- USER CONFIGURABLE SETTINGS ----------------
// ====================================================

// TODO: Change these to your own SSID and password
const char* apSSID = "RoboBot"; //StrikerX, MechaKick, GoalDroid, Standby
const char* apPASS = "12345678";//Kick4Win!, MK2025bot, Droid4Gol!, Cnge_Time?  

IPAddress apIP(192,168,4,1);
IPAddress apGateway(192,168,4,1);
IPAddress apSubnet(255,255,255,0);

const char* botName = "Robo1";//StrikerX, MechaKick, GoalDroid, Standby

// Motor driver pins (BTS7960D)
// Each BTS7960 uses R_PWM and L_PWM for speed/direction control
// Left side motors (two motors in parallel)
const int LEFT_RPWM = D1;   // Right PWM input of left driver
const int LEFT_LPWM = D2;   // Left PWM input of left driver
// Right side motors (two motors in parallel)
const int RIGHT_RPWM = D3;  // Right PWM input of right driver
const int RIGHT_LPWM = D4;  // Left PWM input of right driver

// MAX7219 pins
const int MAX_DIN = D5;
const int MAX_CLK = D6;
const int MAX_CS  = D7;
const int NUM_MATRICES = 1;   // cascaded modules

// Battery measurement
// ESP8266 ADC range: 0-1.0V (on Wemos D1 mini → has onboard divider → A0 maps 0-3.3V)
// Add external divider for higher voltage batteries (e.g., 12V)
// Adjust dividerMultiplier according to your divider
const float Vbat_full = 12.6;   // full battery voltage (3S Li-ion/Lipo)
const float Vbat_empty = 9.0;   // empty battery cutoff
const float dividerMultiplier = 4.2;  // adjust after measuring! (multiplier to scale ADC reading to actual Vbat)

// ====================================================
// -------- GLOBAL VARIABLES --------------------------
// ====================================================
ESP8266WebServer server(80);
LedControl lc = LedControl(MAX_DIN, MAX_CLK, MAX_CS, NUM_MATRICES);

int globalSpeed = 50;         // Speed percentage (0-100)
String systemState = "OFF";   // "ON" or "OFF"

// ====================================================
// -------- MOTOR CONTROL -----------------------------
// ====================================================

// Helper: set motor driver outputs
// speed: -100..100, sign = direction
void setMotorPair(int pinRPWM, int pinLPWM, int speedPercent) {
  int pwm = map(abs(speedPercent), 0, 100, 0, 1023); // ESP8266 PWM: 0..1023
  if (speedPercent > 0) {
    analogWrite(pinRPWM, pwm);
    analogWrite(pinLPWM, 0);
  } else if (speedPercent < 0) {
    analogWrite(pinRPWM, 0);
    analogWrite(pinLPWM, pwm);
  } else {
    analogWrite(pinRPWM, 0);
    analogWrite(pinLPWM, 0);
  }
}

// Direction control
void moveDirection(String dir) {
  if (systemState != "ON") {
    // ignore commands if bot is OFF
    setMotorPair(LEFT_RPWM, LEFT_LPWM, 0);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, 0);
    Serial.println("[MOVE] Ignored command, system is OFF");
    return;
  }
  int s = globalSpeed;
  if (dir == "forward") {
    setMotorPair(LEFT_RPWM, LEFT_LPWM, s);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, s);
  } else if (dir == "backward") {
    setMotorPair(LEFT_RPWM, LEFT_LPWM, -s);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, -s);
  } else if (dir == "left") {
    setMotorPair(LEFT_RPWM, LEFT_LPWM, -s);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, s);
  } else if (dir == "right") {
    setMotorPair(LEFT_RPWM, LEFT_LPWM, s);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, -s);
  } else if (dir == "leftup") {
    setMotorPair(LEFT_RPWM, LEFT_LPWM, s/2);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, s);
  } else if (dir == "rightup") {
    setMotorPair(LEFT_RPWM, LEFT_LPWM, s);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, s/2);
  } else if (dir == "leftdown") {
    setMotorPair(LEFT_RPWM, LEFT_LPWM, -s/2);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, -s);
  } else if (dir == "rightdown") {
    setMotorPair(LEFT_RPWM, LEFT_LPWM, -s);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, -s/2);
  } else { // stop
    setMotorPair(LEFT_RPWM, LEFT_LPWM, 0);
    setMotorPair(RIGHT_RPWM, RIGHT_LPWM, 0);
    dir = "stop";
  }
  Serial.println("[MOVE] Direction: " + dir + " | Speed: " + String(s));
}

// ====================================================
// -------- BATTERY MONITOR ---------------------------
// ====================================================
int readBatteryPercent() {
  int raw = analogRead(A0);  // 0..1023
  float vMeasured = (raw / 1023.0) * 3.3 * dividerMultiplier;
  if (vMeasured >= Vbat_full) return 100;
  if (vMeasured <= Vbat_empty) return 0;
  float pct = (vMeasured - Vbat_empty) / (Vbat_full - Vbat_empty) * 100.0;
  return constrain((int)pct, 0, 100);
}

// ====================================================
// -------- LED MATRIX (EMOJIS) -----------------------
// ====================================================
const byte SMILEY[8] = {
  B00111100,
  B01000010,
  B10100101,
  B10000001,
  B10100101,
  B10011001,
  B01000010,
  B00111100
};

const byte SAD[8] = {
  B00111100,
  B01000010,
  B10100101,
  B10000001,
  B10011001,
  B10100101,
  B01000010,
  B00111100
};

const byte SOCCER[8] = {
  B00111100,
  B01100110,
  B11011011,
  B11011011,
  B11011011,
  B01100110,
  B00111100,
  B00000000
};

void displayPattern(const byte *pattern) {
  for (int m = 0; m < NUM_MATRICES; m++) {
    for (int row = 0; row < 8; row++) {
      lc.setRow(m, row, pattern[row]);
    }
  }
}

// ====================================================
// -------- HTTP HANDLERS -----------------------------
// ====================================================

// Movement handler
void handleMove() {
  String dir = server.arg("dir");
  Serial.println("[HTTP] /move called, dir=" + dir);
  moveDirection(dir);
  server.send(200, "text/plain", "OK");
}

// Start/Stop handler
void handleState() {
  String val = server.arg("val");
  // accept alternate parameter names too
  if (val == "") val = server.arg("State");  
  // shortcut URIs
  if (server.uri() == "/start") val = "START";
  if (server.uri() == "/shutdown") val = "STOP";

  Serial.println("[HTTP] /state called, URI=" + server.uri() + " | val=" + val);

  if (val == "START") {
    systemState = "ON";
    Serial.println("=================================");
    Serial.println(" BOT POWERED ON ✅");
    Serial.println("=================================");
    server.send(200, "application/json", "{\"result\":\"STARTED\"}");
  } else if (val == "STOP") {
    moveDirection("stop");
    systemState = "OFF";
    Serial.println("=================================");
    Serial.println(" BOT POWERED OFF ❌");
    Serial.println("=================================");
    server.send(200, "application/json", "{\"result\":\"STOPPED\"}");
  } else {
    server.send(400, "application/json", "{\"error\":\"Bad state\"}");
  }
}

// Emoji handler
void handleEmoji() {
  int val = server.arg("val").toInt();
  Serial.println("[HTTP] /emoji called, val=" + String(val));
  if (val == 1) displayPattern(SMILEY);
  else if (val == 2) displayPattern(SAD);
  else if (val == 3) displayPattern(SOCCER);
  else {
    for (int m=0; m<NUM_MATRICES; m++) lc.clearDisplay(m);
    Serial.println("[EMOJI] Cleared display");
  }
  server.send(200, "application/json", "{\"result\":\"OK\"}");
}

// Speed handler
void handleSpeed() {
  globalSpeed = constrain(server.arg("val").toInt(), 0, 100);
  Serial.println("[HTTP] /speed called, new speed=" + String(globalSpeed));
  server.send(200, "application/json", "{\"result\":\"OK\"}");
}

// Status handler
void handleStatus() {
  int batt = readBatteryPercent();
  // --- JSON response ---
  String json = "{";
  json += "\"speed\":" + String(globalSpeed) + ",";
  json += "\"battery\":" + String(batt) + ",";
  json += "\"name\":\"" + String(botName) + "\"";
  json += "}";
  Serial.println("[STATUS] Sending JSON: " + json);
  server.send(200, "application/json", json);
}

// ====================================================
// -------- SETUP & LOOP ------------------------------
// ====================================================
void setup() {
  Serial.begin(115200);
  Serial.println("\n[BOOT] Starting RoboBot...");

  // Motor pins
  pinMode(LEFT_RPWM, OUTPUT);
  pinMode(LEFT_LPWM, OUTPUT);
  pinMode(RIGHT_RPWM, OUTPUT);
  pinMode(RIGHT_LPWM, OUTPUT);
  Serial.println("[INIT] Motor pins ready");

  // LED matrix
  for (int i=0; i<NUM_MATRICES; i++) {
    lc.shutdown(i, false);
    lc.setIntensity(i, 8);   // brightness 0-15
    lc.clearDisplay(i);
  }
  Serial.println("[INIT] LED Matrix ready");

  // Wi-Fi AP
  WiFi.softAP(apSSID, apPASS);
  WiFi.softAPConfig(apIP, apGateway, apSubnet);
  Serial.print("[WIFI] AP started: ");
  Serial.print(apSSID);
  Serial.print(" | IP: ");
  Serial.println(WiFi.softAPIP());

  // Routes
  server.on("/move", handleMove);
  server.on("/state", handleState);
  server.on("/start", handleState);
  server.on("/shutdown", handleState);
  server.on("/emoji", handleEmoji);
  server.on("/speed", handleSpeed);
  server.on("/status", handleStatus);

  server.begin();
  Serial.println("[HTTP] Server started on port 80");
}

void loop() {
  server.handleClient();
  yield(); // allow background tasks
}
