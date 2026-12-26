// Productivity Buddy: Arduino Uno R4 Minima (also works on Uno R3 / Nano) + 128x64 OLED (I2C)
// No buttons. Everything is controlled from task_manager.html over USB.
//
// Wiring: OLED GND -> GND, VCC -> 5V (or 3V3), SDA -> A4, SCL -> A5
//
// Uno R4 Minima only: a Bluetooth module (HC-05 / HC-06) on Serial1 also works.
// HC-05 TXD -> D0, HC-05 RXD <- D1 (through a voltage divider), VCC -> 5V, GND -> GND.

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(ARDUINO_UNOR4_MINIMA) || defined(ARDUINO_UNOR4_WIFI) || defined(ARDUINO_ARCH_RENESAS_UNO)
  #define HAS_BT 1
  #define BT Serial1
#endif

const unsigned long BT_BAUD = 9600;   // default speed of HC-05 / HC-06 in data mode

// --------------------------------
// OLED
// --------------------------------

const int SCREEN_W = 128;
const int SCREEN_H = 64;
const uint8_t OLED_ADDR = 0x3C;   // some modules use 0x3D

Adafruit_SSD1306 display(SCREEN_W, SCREEN_H, &Wire, -1);

// --------------------------------
// SETTINGS
// --------------------------------

const int SESSIONS_PER_CYCLE = 4;           // long break after this many focus sessions

const unsigned long messageInterval = 3000;
const unsigned long displayInterval = 200;
const unsigned long statusInterval = 1000;
const unsigned long reactionTime = 4000;

const unsigned long ninjaDisplayInterval = 50;
const unsigned long ninjaMoveInterval = 900;
const unsigned long ninjaBlinkInterval = 3500;
const unsigned long ninjaBlinkDuration = 160;
const unsigned long NINJA_CUTOFF = 5UL * 60UL * 1000UL;   // no ninja eyes in the last 5 minutes

// --------------------------------
// STATE
// --------------------------------

const int TASK_LEN = 19;          // longest task name shown on the OLED

char inBuf[64];
int inLen = 0;

#ifdef HAS_BT
char btBuf[64];
int btLen = 0;
#endif

char currentTask[TASK_LEN + 1] = "";

// Timer (minutes are set from the web page)
int focusMin = 50;
int breakMin = 10;
int longMin = 30;

unsigned long phaseDuration = 50UL * 60UL * 1000UL;
unsigned long remainingTime = 50UL * 60UL * 1000UL;
unsigned long previousMillis = 0;

bool running = false;
bool paused = false;
bool isBreak = false;
bool longBreak = false;

int sessionsToday = 0;            // finished focus sessions since the board started
int cycleCount = 0;               // finished sessions toward the next long break

bool breakMessage = false;        // flips every few seconds to alternate bottom messages
unsigned long lastMessageChange = 0;

unsigned long lastDisplay = 0;
unsigned long lastStatus = 0;

// Eyes that react to events
bool reactions = true;
int reactStyle = -1;              // -1 = no reaction on screen
const __FlashStringHelper* reactLabel = nullptr;
unsigned long reactUntil = 0;
int nextStyle = -1;
const __FlashStringHelper* nextLabel = nullptr;

// Ninja mode
const int EYE_STYLES = 6;         // 0 Classic, 1 Angry, 2 Happy, 3 Round, 4 Sleepy, 5 Heart
int eyeStyle = 0;
bool ninjaWanted = false;         // switched on from the web page
bool ninjaShown = false;          // eyes are on the screen right now
bool ninjaBlinking = false;
int eyeDirection = 0;             // -1 left, 0 centre, 1 right
int eyeMovementStep = 0;
unsigned long ninjaLastMove = 0;
unsigned long ninjaLastBlink = 0;
unsigned long ninjaBlinkStart = 0;


// --------------------------------
// OLED HELPERS
// --------------------------------

void centerF(const __FlashStringHelper* message, int y) {

  int len = strlen_P((PGM_P)message);

  display.setTextSize(1);
  display.setCursor((SCREEN_W - len * 6) / 2, y);
  display.print(message);

}

void centerRam(const char* message, int y) {

  int len = strlen(message);

  display.setTextSize(1);
  display.setCursor((SCREEN_W - len * 6) / 2, y);
  display.print(message);

}

void drawEye(int x, int y, bool isLeft, int style, int dir) {

  int off = dir * 5;

  switch (style) {

    case 1:   // ANGRY
      display.fillRoundRect(x, y, 22, 22, 7, SSD1306_WHITE);
      display.fillCircle(x + 11 + off, y + 13, 5, SSD1306_BLACK);
      if (isLeft) {
        display.fillTriangle(x - 1, y - 1, x + 23, y - 1, x + 23, y + 9, SSD1306_BLACK);
      }
      else {
        display.fillTriangle(x - 1, y - 1, x + 23, y - 1, x - 1, y + 9, SSD1306_BLACK);
      }
      break;

    case 2:   // HAPPY
      display.drawLine(x, y + 16, x + 11, y + 4, SSD1306_WHITE);
      display.drawLine(x + 11, y + 4, x + 22, y + 16, SSD1306_WHITE);
      display.drawLine(x, y + 17, x + 11, y + 5, SSD1306_WHITE);
      display.drawLine(x + 11, y + 5, x + 22, y + 17, SSD1306_WHITE);
      break;

    case 3:   // ROUND
      display.fillCircle(x + 11, y + 11, 12, SSD1306_WHITE);
      display.fillCircle(x + 11 + off, y + 11, 6, SSD1306_BLACK);
      display.fillCircle(x + 9 + off, y + 8, 2, SSD1306_WHITE);
      break;

    case 4:   // SLEEPY
      display.fillRoundRect(x, y, 22, 22, 7, SSD1306_WHITE);
      display.fillCircle(x + 11 + off, y + 14, 5, SSD1306_BLACK);
      display.fillRect(x - 1, y - 1, 24, 11, SSD1306_BLACK);
      display.drawLine(x, y + 10, x + 22, y + 10, SSD1306_WHITE);
      break;

    case 5:   // HEART
      display.fillCircle(x + 6, y + 8, 6, SSD1306_WHITE);
      display.fillCircle(x + 16, y + 8, 6, SSD1306_WHITE);
      display.fillTriangle(x, y + 11, x + 22, y + 11, x + 11, y + 23, SSD1306_WHITE);
      break;

    default:  // CLASSIC
      display.fillRoundRect(x, y, 22, 22, 7, SSD1306_WHITE);
      display.fillCircle(x + 11 + off, y + 11, 5, SSD1306_BLACK);
      break;

  }

}

// Headband, two eyes and a line. Used by ninja mode and by the reactions.
void drawEyesFrame(int style, int dir, bool blink) {

  display.fillRect(0, 5, 128, 5, SSD1306_WHITE);

  int leftX = 30;
  int rightX = 78;
  int eyeY = 24;

  if (blink) {
    display.drawLine(leftX, eyeY + 10, leftX + 22, eyeY + 10, SSD1306_WHITE);
    display.drawLine(rightX, eyeY + 10, rightX + 22, eyeY + 10, SSD1306_WHITE);
  }
  else {
    drawEye(leftX, eyeY, true, style, dir);
    drawEye(rightX, eyeY, false, style, dir);
  }

  display.drawLine(0, 48, 128, 48, SSD1306_WHITE);

}

void showNinjaEyes() {

  drawEyesFrame(eyeStyle, eyeDirection, ninjaBlinking);

  centerF(F("NINJA MODE"), 55);

}

void showReaction() {

  drawEyesFrame(reactStyle, 0, false);

  if (reactLabel) {
    centerF(reactLabel, 55);
  }

}

void showTimer() {

  // Top row: sessions finished, and the dots toward the long break
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(F("DONE "));
  display.print(sessionsToday);

  int filled = longBreak ? SESSIONS_PER_CYCLE : cycleCount;

  for (int i = 0; i < SESSIONS_PER_CYCLE; i++) {

    int cx = SCREEN_W - 5 - (SESSIONS_PER_CYCLE - 1 - i) * 10;

    if (i < filled) {
      display.fillCircle(cx, 3, 3, SSD1306_WHITE);
    }
    else {
      display.drawCircle(cx, 3, 3, SSD1306_WHITE);
    }

  }

  // Big countdown
  unsigned long totalSeconds = remainingTime / 1000;

  char timeText[8];

  snprintf(timeText, sizeof(timeText), "%02d:%02d", (int)(totalSeconds / 60), (int)(totalSeconds % 60));

  display.setTextSize(4);
  display.setCursor((SCREEN_W - 120) / 2, 10);
  display.print(timeText);

  // Progress bar
  display.drawRect(4, 45, 120, 6, SSD1306_WHITE);

  if (running) {

    unsigned long elapsed = phaseDuration - remainingTime;

    int w = (int)((elapsed * 118UL) / phaseDuration);

    if (w > 118) w = 118;

    display.fillRect(5, 46, w, 4, SSD1306_WHITE);

  }

  // Bottom line
  if (!running) {
    centerF(F("PRESS TO START"), 55);
  }
  else if (paused) {
    centerF(F("PAUSED"), 55);
  }
  else if (isBreak) {
    if (breakMessage) centerF(F("REWARD YOURSELF"), 55);
    else if (longBreak) centerF(F("LONG BREAK, RELAX"), 55);
    else centerF(F("STRETCH A BIT"), 55);
  }
  else if (currentTask[0] != '\0' && !breakMessage) {

    char line[TASK_LEN + 3];

    snprintf(line, sizeof(line), "> %s", currentTask);

    centerRam(line, 55);

  }
  else if (remainingTime <= 10UL * 60UL * 1000UL) {
    centerF(F("ALMOST THERE!!!!"), 55);
  }
  else {
    centerF(F("KEEP GOING!"), 55);
  }

}

void showDisplay() {

  display.clearDisplay();

  if (reactions && reactStyle >= 0) {
    showReaction();
  }
  else if (ninjaShown) {
    showNinjaEyes();
  }
  else {
    showTimer();
  }

  display.display();

}


// --------------------------------
// REACTIONS
// --------------------------------

void startReaction(int style, const __FlashStringHelper* label, int thenStyle = -1, const __FlashStringHelper* thenLabel = nullptr) {

  if (!reactions) return;

  reactStyle = style;
  reactLabel = label;
  reactUntil = millis() + reactionTime;

  nextStyle = thenStyle;
  nextLabel = thenLabel;

  lastDisplay = 0;

}

void updateReaction() {

  if (reactStyle < 0) return;

  if (millis() < reactUntil) return;

  if (nextStyle >= 0) {
    reactStyle = nextStyle;
    reactLabel = nextLabel;
    reactUntil = millis() + reactionTime;
    nextStyle = -1;
  }
  else {
    reactStyle = -1;
  }

  lastDisplay = 0;

}


// --------------------------------
// TIMER
// --------------------------------

void startTimer(int focus, int shortBreak, int longBrk) {

  focusMin = focus;
  breakMin = shortBreak;
  longMin = longBrk;

  isBreak = false;
  longBreak = false;
  cycleCount = 0;

  phaseDuration = (unsigned long)focusMin * 60000UL;
  remainingTime = phaseDuration;

  running = true;
  paused = false;

  previousMillis = millis();

  breakMessage = false;
  lastMessageChange = millis();

}

void pauseTimer() {

  if (running && !paused) {
    paused = true;
  }

}

void resumeTimer() {

  if (running && paused) {
    paused = false;
    previousMillis = millis();
  }

}

void resetTimer() {

  // Giving up in the middle of a focus session makes the eyes angry
  if (running && !isBreak) {
    startReaction(1, F("RESET!"));
  }

  running = false;
  paused = false;
  isBreak = false;
  longBreak = false;
  cycleCount = 0;

  phaseDuration = (unsigned long)focusMin * 60000UL;
  remainingTime = phaseDuration;

  breakMessage = false;

}

void switchPhase() {

  if (!isBreak) {

    // A focus session just finished
    sessionsToday++;
    cycleCount++;

    longBreak = (cycleCount >= SESSIONS_PER_CYCLE);

    if (longBreak) {
      cycleCount = 0;
    }

    isBreak = true;

    phaseDuration = (unsigned long)(longBreak ? longMin : breakMin) * 60000UL;

    if (longBreak) {
      startReaction(5, F("CYCLE COMPLETE!"), 4, F("LONG BREAK"));
    }
    else {
      startReaction(2, F("SESSION DONE!"), 4, F("BREAK TIME"));
    }

  }
  else {

    // The break is over
    isBreak = false;
    longBreak = false;

    phaseDuration = (unsigned long)focusMin * 60000UL;

    startReaction(3, F("BACK TO WORK"));

  }

  remainingTime = phaseDuration;

  previousMillis = millis();

  breakMessage = false;
  lastMessageChange = millis();

}

void updateTimer() {

  if (!running || paused) return;

  unsigned long now = millis();

  unsigned long elapsed = now - previousMillis;

  previousMillis = now;

  if (elapsed >= remainingTime) {
    switchPhase();
  }
  else {
    remainingTime -= elapsed;
  }

}

void updateMessages() {

  if (running && !paused) {

    if (millis() - lastMessageChange >= messageInterval) {
      breakMessage = !breakMessage;
      lastMessageChange = millis();
    }

  }

}


// --------------------------------
// NINJA MODE
// --------------------------------

void updateNinjaEyes() {

  if (!ninjaShown) return;

  unsigned long now = millis();

  if (now - ninjaLastMove >= ninjaMoveInterval) {

    eyeMovementStep++;

    if (eyeMovementStep == 1)      eyeDirection = 1;
    else if (eyeMovementStep == 2) eyeDirection = 0;
    else if (eyeMovementStep == 3) eyeDirection = -1;
    else {
      eyeMovementStep = 0;
      eyeDirection = 0;
    }

    ninjaLastMove = now;

  }

  if (!ninjaBlinking && now - ninjaLastBlink >= ninjaBlinkInterval) {
    ninjaBlinking = true;
    ninjaBlinkStart = now;
    ninjaLastBlink = now;
  }

  if (ninjaBlinking && now - ninjaBlinkStart >= ninjaBlinkDuration) {
    ninjaBlinking = false;
  }

}

// Eyes only show during focus time, and never in the last 5 minutes
bool ninjaAllowed() {

  if (!running) return true;

  if (isBreak) return false;

  return remainingTime > NINJA_CUTOFF;

}

void updateNinjaState() {

  bool show = ninjaWanted && ninjaAllowed();

  if (show && !ninjaShown) {
    ninjaBlinking = false;
    eyeDirection = 0;
    eyeMovementStep = 0;
    ninjaLastMove = millis();
    ninjaLastBlink = millis();
  }

  if (show != ninjaShown) {
    lastDisplay = 0;
  }

  ninjaShown = show;

}

void setNinjaMode(bool on) {

  ninjaWanted = on;

  updateNinjaState();

  lastDisplay = 0;

}


// --------------------------------
// SERIAL: REPORTS TO THE WEB PAGE
// --------------------------------

// S|focus min|break min|running|paused|phase (0 focus, 1 break, 2 long)|seconds left|phase seconds|
//   ninja wanted|ninja shown|sessions finished|sessions toward long break
void writeStatus(Print& out) {

  out.print(F("S|"));
  out.print(focusMin);
  out.print('|');
  out.print(breakMin);
  out.print('|');
  out.print(running ? 1 : 0);
  out.print('|');
  out.print(paused ? 1 : 0);
  out.print('|');
  out.print(!isBreak ? 0 : (longBreak ? 2 : 1));
  out.print('|');
  out.print(remainingTime / 1000);
  out.print('|');
  out.print(phaseDuration / 1000);
  out.print('|');
  out.print(ninjaWanted ? 1 : 0);
  out.print('|');
  out.print(ninjaShown ? 1 : 0);
  out.print('|');
  out.print(sessionsToday);
  out.print('|');
  out.println(longBreak ? SESSIONS_PER_CYCLE : cycleCount);

}

// E|eye style, then the status line
void writeSync(Print& out) {

  out.print(F("E|"));
  out.println(eyeStyle);

  writeStatus(out);

}

void printStatus() {

  if (Serial) {   // on the R4 this is false until the web page opens the USB port
    writeStatus(Serial);
  }

#ifdef HAS_BT
  writeStatus(BT);
#endif

}

void printSync() {

  if (Serial) {
    writeSync(Serial);
  }

#ifdef HAS_BT
  writeSync(BT);
#endif

}


// --------------------------------
// SERIAL: COMMANDS FROM THE WEB PAGE
// --------------------------------

char* trim(char* s) {

  while (*s == ' ' || *s == '\t') s++;

  int len = strlen(s);

  while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t')) {
    s[--len] = '\0';
  }

  return s;

}

void handleCommand(char* line) {

  line = trim(line);

  // task <name>   (a bare "task" clears the current task)
  if (strncasecmp(line, "task", 4) == 0 && (line[4] == '\0' || line[4] == ' ')) {

    strncpy(currentTask, trim(line + 4), TASK_LEN);
    currentTask[TASK_LEN] = '\0';

  }

  // timer 50 | timer 25 | timer <focus> <break> <long break>   (minutes)
  else if (strncasecmp(line, "timer ", 6) == 0) {

    int f = 0;
    int b = 0;
    int l = 0;

    int n = sscanf(trim(line + 6), "%d %d %d", &f, &b, &l);

    if (n == 1 && f == 50) {
      b = 10;
      l = 30;
    }
    else if (n == 1 && f == 25) {
      b = 5;
      l = 15;
    }
    else if (n != 3) {
      Serial.println(F("Usage: timer 50 | timer 25 | timer <focus> <break> <long>"));
      return;
    }

    if (f < 1 || f > 180 || b < 1 || b > 60 || l < 1 || l > 90) {
      Serial.println(F("Minutes out of range."));
      return;
    }

    startTimer(f, b, l);

    printStatus();

  }

  else if (strncasecmp(line, "eyes ", 5) == 0) {

    int n = atoi(trim(line + 5));

    if (n < 0 || n >= EYE_STYLES) {
      Serial.println(F("Eyes: choose 0 to 5"));
      return;
    }

    eyeStyle = n;

    printSync();

  }

  else if (strncasecmp(line, "react ", 6) == 0) {

    reactions = atoi(trim(line + 6)) != 0;

    if (!reactions) {
      reactStyle = -1;
      nextStyle = -1;
    }

  }

  else if (strcasecmp(line, "pause") == 0) {

    pauseTimer();
    printStatus();

  }

  else if (strcasecmp(line, "resume") == 0) {

    resumeTimer();
    printStatus();

  }

  else if (strcasecmp(line, "reset") == 0) {

    resetTimer();
    printStatus();

  }

  else if (strcasecmp(line, "ninja") == 0) {

    setNinjaMode(!ninjaWanted);

    printStatus();

  }

  else if (strcasecmp(line, "sync") == 0) {

    printSync();

  }

  else {

    Serial.println(F("Unknown command."));

  }

  lastDisplay = 0;   // redraw the OLED right away

}

void readStream(Stream& port, char* buf, int cap, int& len) {

  while (port.available()) {

    char c = port.read();

    if (c == '\n' || c == '\r') {

      if (len > 0) {
        buf[len] = '\0';
        handleCommand(buf);
        len = 0;
      }

    }
    else if (len < cap - 1) {

      buf[len++] = c;

    }

  }

}

void readSerial() {

  readStream(Serial, inBuf, sizeof(inBuf), inLen);

#ifdef HAS_BT
  readStream(BT, btBuf, sizeof(btBuf), btLen);
#endif

}


// --------------------------------
// SETUP AND LOOP
// --------------------------------

void setup() {

  Serial.begin(115200);

#ifdef HAS_BT
  BT.begin(BT_BAUD);
#endif

  Wire.begin();
  Wire.setClock(400000);

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println(F("OLED not found. Check wiring and address."));
  }

  display.setTextWrap(false);
  display.setTextColor(SSD1306_WHITE);
  display.clearDisplay();
  display.display();

  Serial.println();
  Serial.println(F("Productivity Buddy ready."));

  showDisplay();

}

void loop() {

  readSerial();

  updateTimer();

  updateMessages();

  updateReaction();

  updateNinjaState();

  updateNinjaEyes();

  unsigned long now = millis();

  unsigned long interval = displayInterval;

  if (ninjaShown) {
    interval = ninjaDisplayInterval;
  }

  if (now - lastDisplay >= interval) {
    lastDisplay = now;
    showDisplay();
  }

  if (now - lastStatus >= statusInterval) {
    lastStatus = now;
    printStatus();
  }

}