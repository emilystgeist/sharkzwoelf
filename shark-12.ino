#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_NeoPixel.h>
#include <Adafruit_TinyUSB.h>
#include <MIDI.h>
#include <BLE.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire1, -1);

#define LED_PIN 16
#define LED_COUNT 6
Adafruit_NeoPixel strip(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);

Adafruit_USBD_MIDI usb_midi;
MIDI_CREATE_INSTANCE(Adafruit_USBD_MIDI, usb_midi, USB_MIDI);
MIDI_CREATE_INSTANCE(HardwareSerial, Serial1, TRS_MIDI);

BLEService *midiService;
BLECharacteristic *midiChar;

const uint8_t ROW_PINS[3] = {4, 5, 6};
const uint8_t COL_PINS[4] = {21, 9, 8, 7};
const uint8_t ENC_CLK = 26;
const uint8_t ENC_DT  = 27;
const uint8_t ENC_SW  = 28;

const uint8_t NOTES[12] = {
  56, 57, 58, 59,
  52, 53, 54, 55,
  48, 49, 50, 51
};

bool keyState[12] = {false};
int8_t octaveOffset = 0;
uint8_t midiChannel = 1;
int lastNote = -1;
int lastClk = HIGH;
bool lastSw = HIGH;
bool swUsedInCombo = false;

int batPercent = 100;
float batVoltage = 4.20f;
unsigned long lastBatRead = 0;

bool ledsOn = true;
uint8_t ledMode = 0;
uint8_t solidHue = 180;
uint8_t ledBrightness = 150;
uint16_t rainbowOffset = 0;
unsigned long lastRainbowStep = 0;

// --- Play / Arp / Step Sequencer State ---
enum PlayEngine { ENGINE_PLAY = 0, ENGINE_ARP, ENGINE_SEQ };
PlayEngine engineMode = ENGINE_PLAY;

uint16_t bpm = 120;
bool transportPlaying = true;
unsigned long lastStepMicros = 0;
int activeEngineNote = -1;

// Arp state
uint8_t arpPattern = 0; // 0=Up, 1=Down, 2=UpDown, 3=Rand
int arpIndex = 0;
int8_t arpDir = 1;

// 12-Step Sequencer state
uint8_t seqNotes[12] = {48, 51, 55, 58, 48, 53, 55, 60, 48, 51, 55, 58};
bool seqActive[12] = {true, false, true, true, true, false, true, false, true, true, false, true};
uint8_t seqStep = 0;
bool seqEditedWhileHeld = false;

// --- Scale Lock Definitions ---
const uint8_t NUM_SCALES = 11;
uint8_t scaleMode = 0; // 0 = Chromatic (Off)
uint8_t rootNote = 0;  // 0=C, 1=C#, ... 11=B

const char* scaleNames[11] = {
  "Chromatic", "Major", "Nat Minor", "Harm Minor", "Mel Minor",
  "Dorian", "Phrygian", "Lydian", "Mixolydian", "Min Pent", "Hirajoshi"
};

// 12 ascending scale degrees (semitone offsets from root) for each scale
const uint8_t scaleIntervals[11][12] = {
  {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11},      // Chromatic
  {0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19},  // Major
  {0, 2, 3, 5, 7, 8, 10, 12, 14, 15, 17, 19},  // Natural Minor
  {0, 2, 3, 5, 7, 8, 11, 12, 14, 15, 17, 19},  // Harmonic Minor
  {0, 2, 3, 5, 7, 9, 11, 12, 14, 15, 17, 19},  // Melodic Minor
  {0, 2, 3, 5, 7, 9, 10, 12, 14, 15, 17, 19},  // Dorian
  {0, 1, 3, 5, 7, 8, 10, 12, 13, 15, 17, 19},  // Phrygian
  {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19},  // Lydian
  {0, 2, 4, 5, 7, 9, 10, 12, 14, 16, 17, 19},  // Mixolydian
  {0, 3, 5, 7, 10, 12, 15, 17, 19, 22, 24, 27},// Minor Pentatonic
  {0, 2, 3, 7, 8, 12, 14, 15, 19, 20, 24, 26}  // Hirajoshi
};

// Maps physical pad index (0..11) to ascending scale degree (bottom-left=0 .. top-right=11)
uint8_t getMappedNote(uint8_t padIdx) {
  int base = 48 + rootNote + (octaveOffset * 12);
  if (scaleMode == 0) {
    return constrain(*(NOTES + padIdx) + rootNote + (octaveOffset * 12), 0, 127);
  }
  const uint8_t padToDeg[12] = {8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3};
  uint8_t deg = *(padToDeg + padIdx);
  return constrain(base + scaleIntervals[scaleMode][deg], 0, 127);
}

enum MenuScreen { MENU_NONE = 0, MENU_MAIN, MENU_LIGHTING, MENU_ENGINE, MENU_SCALE };
MenuScreen currentMenu = MENU_NONE;
uint8_t menuIndex = 0;
bool editingValue = false;

void sendBleMidiNote(uint8_t statusByte, uint8_t note, uint8_t velocity) {
  if (midiChar != nullptr) {
    uint8_t packet[5] = {0x80, 0x80, statusByte, note, velocity};
    midiChar->setValue(packet, 5);
  }
}

String noteToName(int note) {
  if (note < 0 || note > 127) return String("---");
  const char* names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  return String(*(names + (note % 12))) + String((note / 12) - 1);
}

void readBattery() {
  pinMode(25, OUTPUT);
  digitalWrite(25, HIGH);
  delayMicroseconds(100);
  analogReadResolution(12);
  uint32_t sum = 0;
  for (uint8_t i = 0; i < 16; i++) { sum += analogRead(29); delayMicroseconds(50); }
  digitalWrite(25, LOW);
  batVoltage = ((sum / 16.0f) * 3.3f / 4095.0f) * 3.0f;
  batPercent = constrain((int)((batVoltage - 3.30f) / (4.20f - 3.30f) * 100.0f), 0, 100);
}

void updateLEDs() {
  strip.setBrightness(ledBrightness);
  if (!ledsOn) {
    strip.clear();
  } else if (ledMode == 0) {
    uint32_t colors[4] = {
      strip.Color(120, 0, 200), strip.Color(0, 180, 200),
      strip.Color(0, 200, 60),  strip.Color(220, 110, 0)
    };
    strip.fill(*(colors + ((midiChannel - 1) % 4)));
  } else if (ledMode == 1) {
    strip.fill(strip.gamma32(strip.ColorHSV((uint16_t)solidHue * 257, 255, 255)));
  } else {
    for (uint8_t i = 0; i < LED_COUNT; i++) {
      uint16_t hue = rainbowOffset + (i * 65536L / LED_COUNT);
      strip.setPixelColor(i, strip.gamma32(strip.ColorHSV(hue)));
    }
  }
  strip.show();
}

void sendAllNoteOn(uint8_t note, uint8_t vel, uint8_t ch) {
  lastNote = note;
  USB_MIDI.sendNoteOn(note, vel, ch);
  TRS_MIDI.sendNoteOn(note, vel, ch);
  sendBleMidiNote(0x90 | ((ch - 1) & 0x0F), note, vel);
}

void sendAllNoteOff(uint8_t note, uint8_t vel, uint8_t ch) {
  USB_MIDI.sendNoteOff(note, vel, ch);
  TRS_MIDI.sendNoteOff(note, vel, ch);
  sendBleMidiNote(0x80 | ((ch - 1) & 0x0F), note, vel);
}

void stopActiveEngineNote() {
  if (activeEngineNote >= 0) {
    sendAllNoteOff((uint8_t)activeEngineNote, 0, midiChannel);
    activeEngineNote = -1;
  }
}

void updateOLED() {
  display.clearDisplay();
  display.setTextWrap(false);
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  if (currentMenu == MENU_NONE) {
    // Top bar: Mode tag + Battery
    display.setCursor(0, 0);
    if (engineMode == ENGINE_PLAY) display.print(F("PLAY MODE"));
    else if (engineMode == ENGINE_ARP) display.print(F("ARP  "));
    else display.print(F("SEQ  "));

    if (engineMode != ENGINE_PLAY) {
      display.print(bpm);
      display.print(F("BPM"));
    }

    display.setCursor(78, 0);
    display.print(batPercent);
    display.print(F("%"));
    display.drawRect(106, 0, 20, 8, SSD1306_WHITE);
    display.fillRect(126, 2, 2, 4, SSD1306_WHITE);
    int barW = map(batPercent, 0, 100, 0, 16);
    if (barW > 0) display.fillRect(108, 2, barW, 4, SSD1306_WHITE);

    if (engineMode == ENGINE_PLAY) {
      display.setCursor(0, 11);
      const char* rNames[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
      display.print(*(rNames + rootNote));
      display.print(F(" "));
      display.println(*(scaleNames + scaleMode));
      display.setTextSize(2);
      display.setCursor(0, 26);
      display.print(F("CH")); display.print(midiChannel);
      display.print(F(" OCT"));
      display.print(octaveOffset >= 0 ? "+" + String(octaveOffset) : String(octaveOffset));
      display.setTextSize(1);
      display.setCursor(0, 49);
      display.print(F("NOTE: "));
      if (lastNote >= 0) {
        display.print(noteToName(lastNote));
        display.print(F(" (")); display.print(lastNote); display.print(F(")"));
      } else display.print(F("---"));
    } else if (engineMode == ENGINE_ARP) {
      const char* patNames[4] = {"UP", "DOWN", "UP/DN", "RAND"};
      display.setCursor(0, 12);
      display.print(F("CH:")); display.print(midiChannel);
      display.print(F(" PAT:")); display.print(*(patNames + arpPattern));
      display.print(F(" OCT:")); display.println(octaveOffset);

      display.setTextSize(2);
      display.setCursor(0, 28);
      display.print(F("ARP: "));
      display.println(noteToName(lastNote));

      display.setTextSize(1);
      display.setCursor(0, 52);
      display.println(F("Hold keys | Turn=BPM"));
    } else if (engineMode == ENGINE_SEQ) {
      display.setCursor(0, 11);
      display.print(transportPlaying ? F("[RUN] ") : F("[STOP] "));
      display.print(F("CH:")); display.print(midiChannel);
      display.print(F(" STP:")); display.print(seqStep + 1);
      display.print(F(" ")); display.println(noteToName(*(seqNotes + seqStep)));

      // Draw 3x4 visual step grid matching your 12 physical keys!
      for (uint8_t r = 0; r < 3; r++) {
        for (uint8_t c = 0; c < 4; c++) {
          uint8_t idx = (r * 4) + c;
          int x = 4 + (c * 31);
          int y = 22 + (r * 13);
          if (*(seqActive + idx)) {
            display.fillRect(x, y, 27, 10, SSD1306_WHITE);
            if (idx == seqStep && transportPlaying) {
              display.drawRect(x - 1, y - 1, 29, 12, SSD1306_WHITE);
            }
          } else {
            display.drawRect(x, y, 27, 10, SSD1306_WHITE);
            if (idx == seqStep && transportPlaying) {
              display.fillRect(x + 10, y + 3, 7, 4, SSD1306_WHITE);
            }
          }
        }
      }
    }
  } else if (currentMenu == MENU_MAIN) {
    display.setCursor(0, 0);
    display.println(F("=== SETTINGS MENU ==="));
    display.drawLine(0, 10, 127, 10, SSD1306_WHITE);
    const char* items[6] = {"Engine (Play/Arp/Seq)", "Scale & Root", "Lighting Submenu", "Battery Info", "Enter Bootloader", "< Exit Menu >"};
    for (uint8_t i = 0; i < 6; i++) {
      display.setCursor(2, 12 + (i * 9));
      display.print(menuIndex == i ? F("> ") : F("  "));
      display.println(*(items + i));
    }
    if (menuIndex == 2) {
      display.setCursor(4, 56);
      display.print(F("VSYS: ")); display.print(batVoltage, 2); display.print(F("V"));
    }
  } else if (currentMenu == MENU_ENGINE) {
    display.setCursor(0, 0);
    display.println(F("=== ENGINE SETUP ==="));
    display.drawLine(0, 10, 127, 10, SSD1306_WHITE);
    const char* engNames[3] = {"Play", "Arp", "Seq"};
    const char* patNames[4] = {"Up", "Down", "Up/Dn", "Rand"};
    for (uint8_t i = 0; i < 5; i++) {
      display.setCursor(0, 13 + (i * 10));
      display.print(menuIndex == i ? (editingValue ? F("*") : F(">")) : F(" "));
      if (i == 0) { display.print(F("Mode:   ")); display.print(*(engNames + engineMode)); }
      if (i == 1) { display.print(F("BPM:    ")); display.print(bpm); }
      if (i == 2) { display.print(F("ArpPat: ")); display.print(*(patNames + arpPattern)); }
      if (i == 3) { display.print(F("MIDI CH:")); display.print(midiChannel); }
      if (i == 4) { display.print(F("< Back >")); }
    }
  } else if (currentMenu == MENU_SCALE) {
    display.setCursor(0, 0);
    display.println(F("=== SCALE & ROOT ==="));
    display.drawLine(0, 10, 127, 10, SSD1306_WHITE);
    const char* rNames[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    for (uint8_t i = 0; i < 3; i++) {
      display.setCursor(0, 16 + (i * 13));
      display.print(menuIndex == i ? (editingValue ? F("*") : F(">")) : F(" "));
      if (i == 0) { display.print(F("Scale: ")); display.print(*(scaleNames + scaleMode)); }
      if (i == 1) { display.print(F("Root:  ")); display.print(*(rNames + rootNote)); }
      if (i == 2) { display.print(F("< Back >")); }
    }
  } else if (currentMenu == MENU_LIGHTING) {
    display.setCursor(0, 0);
    display.println(F("== LIGHTING SETUP =="));
    display.drawLine(0, 10, 127, 10, SSD1306_WHITE);
    const char* modeNames[3] = {"Channel", "Solid", "Rainbow"};
    int briPct = map(ledBrightness, 25, 255, 10, 100);
    for (uint8_t i = 0; i < 5; i++) {
      display.setCursor(0, 13 + (i * 10));
      display.print(menuIndex == i ? (editingValue ? F("*") : F(">")) : F(" "));
      if (i == 0) { display.print(F("Power:  ")); display.print(ledsOn ? F("ON") : F("OFF")); }
      if (i == 1) { display.print(F("Mode:   ")); display.print(*(modeNames + ledMode)); }
      if (i == 2) { display.print(F("Hue:    ")); display.print(solidHue); }
      if (i == 3) { display.print(F("Bright: ")); display.print(briPct); display.print(F("%")); }
      if (i == 4) { display.print(F("< Back >")); }
    }
  }
  display.display();
}
void setup() {
  TinyUSBDevice.detach();
  USB_MIDI.begin(MIDI_CHANNEL_OMNI);
  delay(100);
  TinyUSBDevice.attach();
  Serial1.setTX(0);
  Serial1.setRX(1);
  Serial1.begin(31250);
  TRS_MIDI.begin(MIDI_CHANNEL_OMNI);
  Wire1.setSDA(2);
  Wire1.setSCL(3);
  Wire1.begin();
  display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  strip.begin();
  updateLEDs();
  auto server = BLE.server();
  midiService = new BLEService(BLEUUID("03B80E5A-EDE8-4B33-A751-6CE34EC4C700"));
  midiChar = new BLECharacteristic(BLEUUID("7772E5DB-3868-4112-A1A9-F2669D106BF3"), BLERead | BLEWrite | BLENotify);
  midiService->addCharacteristic(midiChar);
  server->addService(midiService);
  BLE.begin("Sharkropad 2W");
  for (uint8_t c = 0; c < 4; c++) { pinMode(*(COL_PINS + c), OUTPUT); digitalWrite(*(COL_PINS + c), HIGH); }
  for (uint8_t r = 0; r < 3; r++) pinMode(*(ROW_PINS + r), INPUT_PULLUP);
  pinMode(ENC_CLK, INPUT_PULLUP);
  pinMode(ENC_DT, INPUT_PULLUP);
  pinMode(ENC_SW, INPUT_PULLUP);
  lastClk = digitalRead(ENC_CLK);
  readBattery();
  updateOLED();
}
void loop() {
  USB_MIDI.read();
  TRS_MIDI.read();
  bool rawPressed[12] = {false};

  for (uint8_t c = 0; c < 4; c++) { pinMode(*(COL_PINS + c), OUTPUT); digitalWrite(*(COL_PINS + c), HIGH); }
  for (uint8_t r = 0; r < 3; r++) pinMode(*(ROW_PINS + r), INPUT_PULLUP);
  for (uint8_t c = 0; c < 4; c++) {
    digitalWrite(*(COL_PINS + c), LOW); delayMicroseconds(50);
    for (uint8_t r = 0; r < 3; r++) if (digitalRead(*(ROW_PINS + r)) == LOW) *(rawPressed + (r * 4) + c) = true;
    digitalWrite(*(COL_PINS + c), HIGH);
  }
  for (uint8_t r = 0; r < 3; r++) { pinMode(*(ROW_PINS + r), OUTPUT); digitalWrite(*(ROW_PINS + r), HIGH); }
  for (uint8_t c = 0; c < 4; c++) pinMode(*(COL_PINS + c), INPUT_PULLUP);
  for (uint8_t r = 0; r < 3; r++) {
    digitalWrite(*(ROW_PINS + r), LOW); delayMicroseconds(50);
    for (uint8_t c = 0; c < 4; c++) if (digitalRead(*(COL_PINS + c)) == LOW) *(rawPressed + (r * 4) + c) = true;
    digitalWrite(*(ROW_PINS + r), HIGH);
  }

  if (digitalRead(ENC_SW) == LOW && *(rawPressed + 3) && !*(keyState + 3)) {
    swUsedInCombo = true; *(keyState + 3) = true; stopActiveEngineNote();
    currentMenu = (currentMenu == MENU_NONE) ? MENU_MAIN : MENU_NONE;
    menuIndex = 0; editingValue = false; updateOLED();
  }

  int heldStep = -1;
  for (uint8_t i = 0; i < 12; i++) {
    bool pressed = *(rawPressed + i);
    if (pressed) heldStep = i;
    if (pressed != *(keyState + i)) {
      *(keyState + i) = pressed;
      uint8_t note = getMappedNote(i);
      if (engineMode == ENGINE_PLAY) {
        if (pressed) { sendAllNoteOn(note, 110, midiChannel); if (currentMenu == MENU_NONE) updateOLED(); }
        else sendAllNoteOff(note, 0, midiChannel);
      } else if (engineMode == ENGINE_SEQ && currentMenu == MENU_NONE) {
        if (pressed) seqEditedWhileHeld = false;
        else if (!seqEditedWhileHeld) { *(seqActive + i) = !*(seqActive + i); updateOLED(); }
      }
    }
  }
  int currentClk = digitalRead(ENC_CLK);
  if (currentClk != lastClk && currentClk == LOW) {
    int dir = (digitalRead(ENC_DT) != currentClk) ? 1 : -1;
    if (currentMenu == MENU_NONE) {
      if (engineMode == ENGINE_PLAY) {
        if (digitalRead(ENC_SW) == LOW) { swUsedInCombo = true; midiChannel = ((midiChannel - 1 + dir + 4) % 4) + 1; if (ledMode == 0) updateLEDs(); }
        else octaveOffset = constrain(octaveOffset + dir, -3, 3);
      } else if (engineMode == ENGINE_ARP) {
        if (digitalRead(ENC_SW) == LOW) { swUsedInCombo = true; arpPattern = (arpPattern + dir + 4) % 4; }
        else bpm = constrain(bpm + (dir * 5), 50, 240);
      } else if (engineMode == ENGINE_SEQ) {
        if (heldStep >= 0) {
          seqEditedWhileHeld = true; *(seqActive + heldStep) = true;
          *(seqNotes + heldStep) = constrain(*(seqNotes + heldStep) + dir, 24, 96); seqStep = heldStep;
        } else if (digitalRead(ENC_SW) == LOW) { swUsedInCombo = true; midiChannel = ((midiChannel - 1 + dir + 4) % 4) + 1; if (ledMode == 0) updateLEDs(); }
        else bpm = constrain(bpm + (dir * 5), 50, 240);
      }
      updateOLED();
    } else if (currentMenu==MENU_MAIN) { menuIndex=(menuIndex+dir+6)%6; updateOLED(); }
    else if (currentMenu==MENU_ENGINE) {
      if (!editingValue) menuIndex=(menuIndex+dir+5)%5;
      else { if (menuIndex==0){stopActiveEngineNote();engineMode=(PlayEngine)((engineMode+dir+3)%3);} else if (menuIndex==1) bpm=constrain(bpm+(dir*5),50,240); else if (menuIndex==2) arpPattern=(arpPattern+dir+4)%4; else if (menuIndex==3){midiChannel=((midiChannel-1+dir+4)%4)+1;if(ledMode==0)updateLEDs();} }
      updateOLED();
    } else if (currentMenu==MENU_SCALE) {
      if (!editingValue) menuIndex=(menuIndex+dir+3)%3;
      else { if (menuIndex==0){stopActiveEngineNote();scaleMode=(scaleMode+dir+NUM_SCALES)%NUM_SCALES;} else if (menuIndex==1){stopActiveEngineNote();rootNote=(rootNote+dir+12)%12;} }
      updateOLED();
    } else if (currentMenu==MENU_LIGHTING) {
      if (!editingValue) menuIndex=(menuIndex+dir+5)%5;
      else { if (menuIndex==0) ledsOn=!ledsOn; else if (menuIndex==1) ledMode=(ledMode+dir+3)%3; else if (menuIndex==2) solidHue=(uint8_t)(solidHue+(dir*8)); else if (menuIndex==3) ledBrightness=constrain(ledBrightness+(dir*15),25,255); updateLEDs(); }
      updateOLED();
    }
  }
  lastClk = currentClk;
  bool currentSw = digitalRead(ENC_SW);
  if (lastSw==HIGH && currentSw==LOW) { swUsedInCombo=false; delay(20); }
  else if (lastSw==LOW && currentSw==HIGH && !swUsedInCombo) {
    if (currentMenu==MENU_NONE) { if (engineMode==ENGINE_SEQ){transportPlaying=!transportPlaying;if(!transportPlaying)stopActiveEngineNote();else seqStep=0;updateOLED();} else{ledsOn=!ledsOn;updateLEDs();} }
    else if (currentMenu==MENU_MAIN) { if (menuIndex==0){currentMenu=MENU_ENGINE;menuIndex=0;editingValue=false;} else if (menuIndex==1){currentMenu=MENU_SCALE;menuIndex=0;editingValue=false;} else if (menuIndex==2){currentMenu=MENU_LIGHTING;menuIndex=0;editingValue=false;} else if (menuIndex==4){display.clearDisplay();display.setCursor(0,20);display.setTextSize(2);display.println(F("BOOTLOADER"));display.display();delay(300);rp2040.rebootToBootloader();} else if (menuIndex==5) currentMenu=MENU_NONE; updateOLED(); }
    else if (currentMenu==MENU_ENGINE) { if (menuIndex==4){currentMenu=MENU_MAIN;menuIndex=0;editingValue=false;} else editingValue=!editingValue; updateOLED(); }
    else if (currentMenu==MENU_SCALE) { if (menuIndex==2){currentMenu=MENU_MAIN;menuIndex=0;editingValue=false;} else editingValue=!editingValue; updateOLED(); }
    else if (currentMenu==MENU_LIGHTING) { if (menuIndex==4){currentMenu=MENU_MAIN;menuIndex=0;editingValue=false;} else if (menuIndex==0){ledsOn=!ledsOn;updateLEDs();} else editingValue=!editingValue; updateOLED(); }
  }
  lastSw = currentSw;
  unsigned long stepIntervalMicros = (60000000UL / bpm) / 4;
  if (micros() - lastStepMicros >= stepIntervalMicros) {
    lastStepMicros = micros();
    if (engineMode == ENGINE_ARP && currentMenu == MENU_NONE) {
      uint8_t heldNotes[12] = {0}; uint8_t heldCount = 0;
      const uint8_t ascOrder[12] = {8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3};
      for (uint8_t k = 0; k < 12; k++) {
        uint8_t idx = *(ascOrder + k);
        if (*(keyState + idx)) { *(heldNotes + heldCount) = getMappedNote(idx); heldCount++; }
      }
      stopActiveEngineNote();
      if (heldCount > 0) {
        if (arpPattern == 0) arpIndex = (arpIndex + 1) % heldCount;
        else if (arpPattern == 1) arpIndex = (arpIndex - 1 + heldCount) % heldCount;
        else if (arpPattern == 2) {
          if (heldCount == 1) arpIndex = 0;
          else { arpIndex += arpDir; if (arpIndex >= heldCount) { arpIndex = heldCount - 2; arpDir = -1; } if (arpIndex < 0) { arpIndex = 1; arpDir = 1; } }
        } else arpIndex = random(0, heldCount);
        uint8_t n = *(heldNotes + constrain(arpIndex, 0, heldCount - 1));
        activeEngineNote = n; sendAllNoteOn(n, 110, midiChannel); updateOLED();
      }
    } else if (engineMode == ENGINE_SEQ && transportPlaying && currentMenu == MENU_NONE) {
      stopActiveEngineNote();
      if (*(seqActive + seqStep)) {
        uint8_t n = constrain(*(seqNotes + seqStep) + (octaveOffset * 12), 0, 127);
        activeEngineNote = n; sendAllNoteOn(n, 110, midiChannel);
      }
      updateOLED(); seqStep = (seqStep + 1) % 12;
    }
  }
  if (ledsOn && ledMode == 2 && millis() - lastRainbowStep >= 25) { lastRainbowStep = millis(); rainbowOffset += 256; updateLEDs(); }
  if (millis() - lastBatRead >= 5000) { lastBatRead = millis(); int p = batPercent; readBattery(); if (batPercent != p && currentMenu == MENU_NONE) updateOLED(); }
  delay(1);
}
