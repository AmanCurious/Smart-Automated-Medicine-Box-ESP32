/*
 * ╔══════════════════════════════════════════════════════════════════╗
 *  SMART AUTOMATED MEDICINE DISPENSING BOX — FINAL COMPLETE CODE
 *  Platform  : ESP32 WROOM-32 (Arduino IDE)
 *  Version   : 3.0  —  All features integrated
 * ══════════════════════════════════════════════════════════════════
 *
 *  FEATURES:
 *   - 3-slot servo locking with per-slot scheduling
 *   - DS3231 RTC for accurate time-keeping
 *   - SSD1306 OLED display (clock / next dose / counts)
 *   - Reed switch + confirm button dual-verification
 *   - Tablet count tracking with low-stock SMS alert
 *   - GSM (SIM800L) SMS — dose taken / missed / low / emergency
 *   - SOS front-panel button (2s hold → SMS to 2 numbers)
 *   - Hidden emergency button (short=status, 3s=unlock, 8s=refill)
 *   - Blynk IoT — remote monitoring AND remote schedule setting
 *   - Schedules set from Blynk app (V10–V21) and saved to NVS flash
 *   - WiFi smart-connect (only when needed to save battery)
 *   - Auto-reconnect if WiFi drops
 *   - Full offline operation — all features work without WiFi
 *
 * ══════════════════════════════════════════════════════════════════
 *  LIBRARIES  (Sketch → Include Library → Manage Libraries)
 *   RTClib                by Adafruit
 *   Adafruit SSD1306      by Adafruit
 *   Adafruit GFX Library  by Adafruit
 *   ESP32Servo            by Kevin Harrington
 *   Blynk                 by Volodymyr Shymanskyy
 *   Preferences           built-in ESP32 core
 *   Wire                  built-in
 *
 *  BOARD: "ESP32 Dev Module"
 *
 * ══════════════════════════════════════════════════════════════════
 *  PIN MAP
 *   GPIO 21  SDA  (DS3231 + SSD1306 shared I2C)
 *   GPIO 22  SCL
 *   GPIO 25  Servo A
 *   GPIO 26  Servo B
 *   GPIO 27  Servo C
 *   GPIO 32  Reed switch A  (INPUT_PULLUP)
 *   GPIO 33  Reed switch B  (INPUT_PULLUP)
 *   GPIO 34  Reed switch C  (INPUT_PULLUP — input only pin)
 *   GPIO 18  LED green A    (via 220Ω)
 *   GPIO 19  LED green B    (via 220Ω)
 *   GPIO 23  LED green C    (via 220Ω)
 *   GPIO 13  LED red shared (via 220Ω)
 *   GPIO 14  Buzzer         (via 2N2222 NPN transistor)
 *   GPIO 4   Confirm button (INPUT_PULLUP)
 *   GPIO 5   Emergency button (INPUT_PULLUP, hidden)
 *   GPIO 15  SOS button     (INPUT_PULLUP, front panel)
 *   GPIO 16  UART2 RX  ← GSM TX
 *   GPIO 17  UART2 TX  → GSM RX (via 2N2222 level shift)
 * ╚══════════════════════════════════════════════════════════════════╝
 */

// ─── Blynk — MUST come before BlynkSimpleEsp32.h ────────────────
#define BLYNK_TEMPLATE_ID    "YOUR_BLYNK_TEMPLATE_ID "
#define BLYNK_TEMPLATE_NAME  "MedicineDispenser"
#define BLYNK_AUTH_TOKEN     "YOUR_BLYNK_AUTH_TOKEN"
#define BLYNK_PRINT          Serial

// ─────────────────────────────────────────────────────────────────
//  INCLUDES
// ─────────────────────────────────────────────────────────────────
#include <Wire.h>
#include <RTClib.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>
#include <Preferences.h>
#include <WiFi.h>
#include <BlynkSimpleEsp32.h>

// ================================================================
//  USER CONFIG  —  edit these before uploading
// ================================================================
const char* WIFI_SSID        = "YOUR_WIFI_SSID ";
const char* WIFI_PASS        = "YOUR_WIFI_PASSWORD";
const char* CARETAKER_NUM    = "+91XXXXXXXXXX";   // primary

// ─────────────────────────────────────────────────────────────────
//  PIN DEFINITIONS
// ─────────────────────────────────────────────────────────────────
#define PIN_SERVO_A       25
#define PIN_SERVO_B       26
#define PIN_SERVO_C       27

#define PIN_REED_A        32
#define PIN_REED_B        33
#define PIN_REED_C        34     // input-only — external 10kΩ pullup to 3.3V

#define PIN_LED_A         18
#define PIN_LED_B         19
#define PIN_LED_C         23
#define PIN_LED_RED       13

#define PIN_BUZZER        14
#define PIN_BTN_CONFIRM    4
#define PIN_BTN_EMERGENCY  5
#define PIN_BTN_SOS       15

#define GSM_RX_PIN        16
#define GSM_TX_PIN        17

// ─────────────────────────────────────────────────────────────────
//  OLED
// ─────────────────────────────────────────────────────────────────
#define OLED_WIDTH   128
#define OLED_HEIGHT   64
#define OLED_ADDR   0x3C

// ─────────────────────────────────────────────────────────────────
//  SERVO ANGLES
//  LOCKED   =   0° → arm presses against latch, compartment closed
//  UNLOCKED =  90° → arm rotates away,  compartment can open
//  Swap these two values if your physical latch works in reverse.
// ─────────────────────────────────────────────────────────────────
#define SERVO_LOCKED      90
#define SERVO_UNLOCKED   0
#define SERVO_SETTLE_MS 400   // time (ms) for servo to physically reach position

// ─────────────────────────────────────────────────────────────────
//  TIMING CONSTANTS  (milliseconds)
// ─────────────────────────────────────────────────────────────────
#define PREALERT_MS        10000UL
#define CONFIRM_TIMEOUT   300000UL   // 5 minutes
#define DEBOUNCE_MS           50UL
#define EMERG_UNLOCK_MS     3000UL
#define EMERG_REFILL_MS     8000UL
#define SOS_HOLD_MS         2000UL
#define SOS_REPEAT_MS      60000UL
#define OLED_PAGE_MS        3000UL
#define BLYNK_SYNC_MS      30000UL
#define WIFI_RETRY_MS      30000UL
#define WIFI_SYNC_INTERVAL  300000UL // sync Blynk every 5 min

// ─────────────────────────────────────────────────────────────────
//  DEFAULT THRESHOLD
// ─────────────────────────────────────────────────────────────────
#define DEFAULT_THRESHOLD    5
#define MAX_SCHEDULES      3
// ─────────────────────────────────────────────────────────────────
//  DATA STRUCTURE — one entry per dose slot
// ─────────────────────────────────────────────────────────────────
struct DoseSchedule {
    uint8_t  slot;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  tabletCount;
    uint8_t  threshold;
    bool     enabled;
    char     medicineName[16];
};


DoseSchedule schedule[MAX_SCHEDULES];
uint8_t      numSchedules = 0;

// ─────────────────────────────────────────────────────────────────
//  STATE MACHINE
// ─────────────────────────────────────────────────────────────────
enum DeviceState {
    STATE_IDLE,
    STATE_PREALERT,
    STATE_DISPENSING,
    STATE_WAITING_CONFIRM,
    STATE_CONFIRMED,
    STATE_MISSED,
    STATE_EMERGENCY,
    STATE_REFILL,
    STATE_SOS
};

DeviceState currentState = STATE_IDLE;
int         activeIdx    = -1;

// ─────────────────────────────────────────────────────────────────
//  GLOBAL OBJECTS
// ─────────────────────────────────────────────────────────────────
RTC_DS3231          rtc;
Adafruit_SSD1306    oled(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Servo               servos[3];
Preferences         prefs;

// ─────────────────────────────────────────────────────────────────
//  VOLATILE ISR FLAGS
// ─────────────────────────────────────────────────────────────────
volatile bool          reedFlag[3]  = {false, false, false};
volatile unsigned long reedTime[3]  = {0, 0, 0};

// ─────────────────────────────────────────────────────────────────
//  TIMING TRACKERS
// ─────────────────────────────────────────────────────────────────
unsigned long dispenseStart   = 0;
unsigned long lastBlynkSync   = 0;
unsigned long lastOledUpdate  = 0;
unsigned long lastWifiRetry   = 0;
unsigned long sosLastSent     = 0;
unsigned long prealertStart   = 0;

uint8_t oledPage       = 0;
uint8_t sosSentCount   = 0;
bool    waitingConfirm = false;
bool    lidOpened      = false;
bool    sosActive      = false;
bool    gsmAvailable   = false;
bool    prealertInit   = false;

// Last triggered minute — prevents re-fire in same minute
int lastTriggeredIdx    = -1;
int lastTriggeredMinute = -1;

// ─────────────────────────────────────────────────────────────────
//  ISR — REED SWITCHES
// ─────────────────────────────────────────────────────────────────
void IRAM_ATTR isr_reedA() {
    unsigned long now = millis();
    if (now - reedTime[0] > DEBOUNCE_MS) { reedFlag[0] = true; reedTime[0] = now; }
}
void IRAM_ATTR isr_reedB() {
    unsigned long now = millis();
    if (now - reedTime[1] > DEBOUNCE_MS) { reedFlag[1] = true; reedTime[1] = now; }
}
void IRAM_ATTR isr_reedC() {
    unsigned long now = millis();
    if (now - reedTime[2] > DEBOUNCE_MS) { reedFlag[2] = true; reedTime[2] = now; }
}

// ─────────────────────────────────────────────────────────────────
//  FORWARD DECLARATIONS
// ─────────────────────────────────────────────────────────────────
void loadSchedules();
void saveSchedules();
void buildDefaultSchedules();
void checkSchedule();
void confirmDose(int idx);
void markMissed(int idx);
void lockAll();
void unlockSlot(int slot);
void emergencyUnlock();
void enterRefillMode();
void handleEmergencyButton();
void handleSOSButton();
void updateSOSRepeat();
void updateWatchdog();
void updateOLED();
void showClockPage();
void showNextDosePage();
void showCountsPage();
void showMessage(const char* l1, const char* l2 = "", const char* l3 = "");
void buzzerAlert(uint8_t pattern);
void setSlotLED(int slot, bool green, bool red);
void allLEDsOff();
bool sendSMS(const char* number, const char* message);
bool gsmInit();
bool buttonPressed(uint8_t pin);
void connectWiFiAndBlynk();
void syncBlynk();
String getNextDoseString();

// ─────────────────────────────────────────────────────────────────
//  BLYNK WRITE HANDLERS — schedule setting from app
// ─────────────────────────────────────────────────────────────────

// ── Slot A ──────────────────────────────────────────────────────
BLYNK_WRITE(V10) {
    schedule[0].hour = (uint8_t)constrain(param.asInt(), 0, 23);
    saveSchedules();
    Serial.printf("[Blynk] Slot A hour = %d\n", schedule[0].hour);
}
BLYNK_WRITE(V11) {
    schedule[0].minute = (uint8_t)constrain(param.asInt(), 0, 59);
    saveSchedules();
    Serial.printf("[Blynk] Slot A minute = %d\n", schedule[0].minute);
}
BLYNK_WRITE(V12) {
    String n = param.asStr();
    n.toCharArray(schedule[0].medicineName, 16);
    saveSchedules();
    Serial.printf("[Blynk] Slot A name = %s\n", schedule[0].medicineName);
}
BLYNK_WRITE(V13) {
    schedule[0].enabled = (param.asInt() == 1);
    saveSchedules();
    Serial.printf("[Blynk] Slot A enabled = %d\n", schedule[0].enabled);
}

// ── Slot B ──────────────────────────────────────────────────────
BLYNK_WRITE(V14) {
    schedule[1].hour = (uint8_t)constrain(param.asInt(), 0, 23);
    saveSchedules();
}
BLYNK_WRITE(V15) {
    schedule[1].minute = (uint8_t)constrain(param.asInt(), 0, 59);
    saveSchedules();
}
BLYNK_WRITE(V16) {
    String n = param.asStr();
    n.toCharArray(schedule[1].medicineName, 16);
    saveSchedules();
}
BLYNK_WRITE(V17) {
    schedule[1].enabled = (param.asInt() == 1);
    saveSchedules();
}

// ── Slot C ──────────────────────────────────────────────────────
BLYNK_WRITE(V18) {
    schedule[2].hour = (uint8_t)constrain(param.asInt(), 0, 23);
    saveSchedules();
}
BLYNK_WRITE(V19) {
    schedule[2].minute = (uint8_t)constrain(param.asInt(), 0, 59);
    saveSchedules();
}
BLYNK_WRITE(V20) {
    String n = param.asStr();
    n.toCharArray(schedule[2].medicineName, 16);
    saveSchedules();
}
BLYNK_WRITE(V21) {
    schedule[2].enabled = (param.asInt() == 1);
    saveSchedules();
}

// ── Remote emergency unlock from app (V5) ───────────────────────
BLYNK_WRITE(V5) {
    if (param.asInt() == 1) {
        Serial.println("[Blynk] Remote emergency unlock");
        emergencyUnlock();
    }
}

// ─────────────────────────────────────────────────────────────────
//  SETUP
// ─────────────────────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    Serial2.begin(115200, SERIAL_8N1, GSM_RX_PIN, GSM_TX_PIN);

    // GPIO
    pinMode(PIN_LED_A,         OUTPUT);
    pinMode(PIN_LED_B,         OUTPUT);
    pinMode(PIN_LED_C,         OUTPUT);
    pinMode(PIN_LED_RED,       OUTPUT);
    pinMode(PIN_BUZZER,        OUTPUT);
    pinMode(PIN_BTN_CONFIRM,   INPUT_PULLUP);
    pinMode(PIN_BTN_EMERGENCY, INPUT_PULLUP);
    pinMode(PIN_BTN_SOS,       INPUT_PULLUP);
    pinMode(PIN_REED_A,        INPUT_PULLUP);
    pinMode(PIN_REED_B,        INPUT_PULLUP);
    pinMode(PIN_REED_C,        INPUT_PULLUP);

    allLEDsOff();
    digitalWrite(PIN_BUZZER, LOW);

    // Servo init
    // Allocate all 4 hardware timers — WiFi uses timers internally,
    // so all 4 must be declared or servo PWM becomes unstable.
    ESP32PWM::allocateTimer(0);
    ESP32PWM::allocateTimer(1);
    ESP32PWM::allocateTimer(2);
    ESP32PWM::allocateTimer(3);
    servos[0].setPeriodHertz(50);
    servos[1].setPeriodHertz(50);
    servos[2].setPeriodHertz(50);
    // SG90/MG90S standard pulse range: 500–2500 µs
    // 544–2400 causes some cheap SG90 to not reach full travel
    servos[0].attach(PIN_SERVO_A, 500, 2500);
    servos[1].attach(PIN_SERVO_B, 500, 2500);
    servos[2].attach(PIN_SERVO_C, 500, 2500);
    delay(100);
    lockAll();
    delay(SERVO_SETTLE_MS);

    // Servo self-test — each servo sweeps once on boot
    // Confirms PWM signal is reaching the motor
   // Serial.println("[SERVO] Self-test starting...");
    //for (int i = 0; i < 3; i++) {
      //  Serial.printf("[SERVO] Testing servo %d\n", i);
       // servos[i].write(SERVO_UNLOCKED);
      //  delay(600);
        //servos[i].write(SERVO_LOCKED);
        //delay(600);
    //}
    //Serial.println("[SERVO] Self-test done — all locked");
// Servo self-test removed
delay(100);
lockAll();
delay(SERVO_SETTLE_MS);
Serial.println("[SERVO] All locked");
    // I2C + RTC
    Wire.begin(21, 22);
    if (!rtc.begin()) {
        Serial.println("[RTC] DS3231 not found!");
    }
    {
    //if (rtc.lostPower()) {
        // Remove this line after first upload or it resets clock every boot
      //  rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
       // Serial.println("[RTC] Reset to compile time");
    }

    // OLED
    if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
        Serial.println("[OLED] SSD1306 not found!");
    }
    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    showMessage("MediBox v3.0", "Initialising...", "");
    delay(1200);

    // NVS — load saved schedules
    prefs.begin("medibox", false);
    loadSchedules();
    if (schedule[0].medicineName[0] == '\0') {
        buildDefaultSchedules();
        saveSchedules();
    }

    // Reed switch interrupts
    attachInterrupt(digitalPinToInterrupt(PIN_REED_A), isr_reedA, FALLING);
    attachInterrupt(digitalPinToInterrupt(PIN_REED_B), isr_reedB, FALLING);
    attachInterrupt(digitalPinToInterrupt(PIN_REED_C), isr_reedC, FALLING);

    // GSM
    showMessage("MediBox", "GSM init...", "");
    gsmAvailable = gsmInit();
    Serial.printf("[GSM] %s\n", gsmAvailable ? "Ready" : "Not available");

    // WiFi + Blynk
    showMessage("MediBox", "WiFi...", "");
    connectWiFiAndBlynk();

    // Sync schedule from Blynk cloud (pulls saved app values)
    if (WiFi.status() == WL_CONNECTED) {
        Blynk.syncVirtual(V10, V11, V12, V13);
        Blynk.syncVirtual(V14, V15, V16, V17);
        Blynk.syncVirtual(V18, V19, V20, V21);
        delay(2000); // wait for BLYNK_WRITE callbacks
    }

    showMessage("MediBox", "System Ready!", "");
    buzzerAlert(1);
    delay(800);
    currentState = STATE_IDLE;
    Serial.println("[SYSTEM] Boot complete.");
}

// ─────────────────────────────────────────────────────────────────
//  MAIN LOOP
// ─────────────────────────────────────────────────────────────────
void loop() {

    // Blynk run
    if (WiFi.status() == WL_CONNECTED) {
        Blynk.run();
    }

    // WiFi auto-reconnect
    if (WiFi.status() != WL_CONNECTED) {
        if (millis() - lastWifiRetry > WIFI_RETRY_MS) {
            lastWifiRetry = millis();
            Serial.println("[WiFi] Retrying...");
            connectWiFiAndBlynk();
        }
    }

    // Periodic Blynk data sync
    if (WiFi.status() == WL_CONNECTED &&
        millis() - lastBlynkSync > BLYNK_SYNC_MS) {
        syncBlynk();
        lastBlynkSync = millis();
    }

    // OLED rotation (idle only)
    if (currentState == STATE_IDLE) {
        if (millis() - lastOledUpdate > OLED_PAGE_MS) {
            oledPage = (oledPage + 1) % 3;
            updateOLED();
            lastOledUpdate = millis();
        }
    }

    // Schedule check every second
    static unsigned long lastSec = 0;
    if (millis() - lastSec >= 1000) {
        lastSec = millis();
        if (currentState == STATE_IDLE) checkSchedule();
    }

    // Button handlers
    handleSOSButton();
    updateSOSRepeat();
    if (currentState != STATE_SOS) handleEmergencyButton();

if (currentState == STATE_WAITING_CONFIRM)
    digitalWrite(PIN_BUZZER, HIGH);
else
    digitalWrite(PIN_BUZZER, LOW);
    // ── State machine ─────────────────────────────────────────────
    switch (currentState) {

        case STATE_IDLE:
            break;

        case STATE_PREALERT: {
            if (!prealertInit) {
                prealertStart = millis();
                prealertInit  = true;
                char buf[20];
                snprintf(buf, sizeof(buf), "%s", schedule[activeIdx].medicineName);
                showMessage("DOSE SOON", buf, "in 10 seconds...");
                buzzerAlert(2);
                Serial.printf("[PREALERT] Slot %d in %lums\n",
                              activeIdx, PREALERT_MS);
            }
            // Blink red LED every 500ms during pre-alert
            digitalWrite(PIN_LED_RED, (millis() / 500) % 2);
            if (millis() - prealertStart >= PREALERT_MS) {
                prealertInit = false;
                digitalWrite(PIN_LED_RED, LOW);
                currentState = STATE_DISPENSING;
            }
            break;
        }

        case STATE_DISPENSING:
            unlockSlot(schedule[activeIdx].slot);
            dispenseStart  = millis();
            waitingConfirm = false;
            lidOpened      = false;
            currentState   = STATE_WAITING_CONFIRM;
            break;

        case STATE_WAITING_CONFIRM: {
            int s = schedule[activeIdx].slot;
            if (reedFlag[s]) {
                reedFlag[s] = false;
                lidOpened   = true;
                showMessage("Lid opened!", "Press OK button", "to confirm dose");
                //buzzerAlert(3);
            }
            if (lidOpened && buttonPressed(PIN_BTN_CONFIRM)) {
                confirmDose(activeIdx);
                currentState = STATE_CONFIRMED;
            }
            updateWatchdog();
            break;
        }

        case STATE_CONFIRMED:
            showMessage("Dose confirmed!", schedule[activeIdx].medicineName, "Thank you :)");
            buzzerAlert(4);
            delay(2000);
            lockAll();
            allLEDsOff();
            digitalWrite(PIN_LED_RED, LOW);
            activeIdx    = -1;
            currentState = STATE_IDLE;
            break;

        case STATE_MISSED:
            showMessage("DOSE MISSED!", schedule[activeIdx].medicineName, "Caretaker alerted");
            buzzerAlert(5);
            lockAll();
            allLEDsOff();
            delay(3000);
            activeIdx    = -1;
            currentState = STATE_IDLE;
            break;

        case STATE_EMERGENCY:
            break;

        case STATE_REFILL:
            break;

        case STATE_SOS:
            break;
    }
}

// ─────────────────────────────────────────────────────────────────
//  SCHEDULE FUNCTIONS
// ─────────────────────────────────────────────────────────────────
void buildDefaultSchedules() {
    // Defaults — overwritten by Blynk app values on first WiFi connect
    schedule[0] = {0, 8,  0, 30, DEFAULT_THRESHOLD, true, "Digene"};
    schedule[1] = {1, 14, 0, 20, DEFAULT_THRESHOLD, true, "Aspirin"};
    schedule[2] = {2, 21, 0, 25, DEFAULT_THRESHOLD, true, "Ibuprofen"};
    Serial.println("[SCHED] Defaults loaded.");
}

void checkSchedule() {
    DateTime now = rtc.now();
    int curMin   = now.hour() * 60 + now.minute();

    for (int i = 0; i < MAX_SCHEDULES; i++) {
        if (!schedule[i].enabled)          continue;
        if (schedule[i].tabletCount == 0)  continue;
        if (schedule[i].hour   != now.hour())   continue;
        if (schedule[i].minute != now.minute()) continue;

        // Prevent re-trigger in same minute
        if (lastTriggeredIdx == i && lastTriggeredMinute == curMin) continue;

        lastTriggeredIdx    = i;
        lastTriggeredMinute = curMin;
        activeIdx    = i;
        currentState = STATE_PREALERT;
        Serial.printf("[SCHED] Triggered slot %d (%s) at %02d:%02d\n",
                      i, schedule[i].medicineName,
                      schedule[i].hour, schedule[i].minute);
        return;
    }
}

void confirmDose(int idx) {
    if (schedule[idx].tabletCount > 0) schedule[idx].tabletCount--;
    saveSchedules();
    syncBlynk();

    char msg[160];
    snprintf(msg, sizeof(msg),
        "[MediBox] Dose TAKEN: %s at %02d:%02d. %d tablets left.",
        schedule[idx].medicineName,
        rtc.now().hour(), rtc.now().minute(),
        schedule[idx].tabletCount);
    sendSMS(CARETAKER_NUM, msg);

    if (WiFi.status() == WL_CONNECTED)
        Blynk.logEvent("dose_taken",
            String(schedule[idx].medicineName) + " taken.");

    if (schedule[idx].tabletCount <= schedule[idx].threshold) {
        char low[160];
        snprintf(low, sizeof(low),
            "[MediBox] LOW STOCK: %s has %d tablets left. Please refill.",
            schedule[idx].medicineName, schedule[idx].tabletCount);
        sendSMS(CARETAKER_NUM, low);
        if (WiFi.status() == WL_CONNECTED)
            Blynk.logEvent("low_count",
                String(schedule[idx].medicineName) + " low!");
    }
    Serial.printf("[DOSE] Confirmed: %s\n", schedule[idx].medicineName);
}

void markMissed(int idx) {
    char msg[160];
    snprintf(msg, sizeof(msg),
        "[MediBox] MISSED DOSE: %s scheduled at %02d:%02d. Check patient!",
        schedule[idx].medicineName,
        schedule[idx].hour, schedule[idx].minute);
    sendSMS(CARETAKER_NUM, msg);

    if (WiFi.status() == WL_CONNECTED) {
        Blynk.logEvent("missed_dose",
            String(schedule[idx].medicineName) + " missed!");
        syncBlynk();
    }
    Serial.printf("[DOSE] MISSED: %s\n", schedule[idx].medicineName);
}

// ─────────────────────────────────────────────────────────────────
//  SERVO FUNCTIONS
// ─────────────────────────────────────────────────────────────────
void lockAll() {
    servos[0].write(SERVO_LOCKED);
    servos[1].write(SERVO_LOCKED);
    servos[2].write(SERVO_LOCKED);
    Serial.println("[SERVO] All locked");
}

void unlockSlot(int slot) {
    // Lock the OTHER two slots first, leave target alone
    for (int i = 0; i < 3; i++) {
        if (i != slot) servos[i].write(SERVO_LOCKED);
    }
    delay(SERVO_SETTLE_MS);  // wait for other servos to lock
    // Now unlock only the target slot
    servos[slot].write(SERVO_UNLOCKED);
    delay(SERVO_SETTLE_MS);  // wait for target servo to reach unlocked position
    setSlotLED(slot, true, false);
    char l2[20], l3[20];
    snprintf(l2, sizeof(l2), "Slot %c open", 'A' + slot);
    snprintf(l3, sizeof(l3), "Count: %d", schedule[activeIdx].tabletCount);
    showMessage("TAKE MEDICINE", l2, l3);
    Serial.printf("[SERVO] Slot %c unlocked\n", 'A' + slot);
}

// ─────────────────────────────────────────────────────────────────
//  EMERGENCY BUTTON  (hidden inside)
// ─────────────────────────────────────────────────────────────────
void handleEmergencyButton() {
    if (digitalRead(PIN_BTN_EMERGENCY) != LOW) return;

    unsigned long pressStart = millis();
    while (digitalRead(PIN_BTN_EMERGENCY) == LOW) delay(10);
    unsigned long held = millis() - pressStart;

    if (held < 500) {
        // Brief tap — show status
        char wf[16];
        snprintf(wf, sizeof(wf), "%s", WiFi.status()==WL_CONNECTED ? "WiFi:OK" : "WiFi:OFF");
        showMessage("System Status", "Servos locked", wf);
        delay(2000);
    } else if (held < EMERG_REFILL_MS) {
        emergencyUnlock();
    } else {
        enterRefillMode();
    }
}

void emergencyUnlock() {
    Serial.println("[EMERG] Emergency unlock!");
    currentState = STATE_EMERGENCY;
    for (int i = 0; i < 3; i++) {
        servos[i].write(SERVO_UNLOCKED);
        setSlotLED(i, true, false);
    }
    showMessage("EMERGENCY", "All slots open", "Press again lock");
    buzzerAlert(5);

    char msg[120];
    snprintf(msg, sizeof(msg),
        "[MediBox] ALERT: Emergency unlock at %02d:%02d.",
        rtc.now().hour(), rtc.now().minute());
    sendSMS(CARETAKER_NUM, msg);
    if (WiFi.status() == WL_CONNECTED)
        Blynk.logEvent("emergency", "Emergency unlock activated!");

    // Wait for button press to re-lock
    while (digitalRead(PIN_BTN_EMERGENCY) != LOW) delay(50);
    delay(300);
    lockAll();
    allLEDsOff();
    showMessage("Re-locked.", "", "");
    delay(800);
    currentState = STATE_IDLE;
}

void enterRefillMode() {
    Serial.println("[REFILL] Refill mode");
    currentState = STATE_REFILL;
    lockAll();

    for (int slot = 0; slot < 3; slot++) {
        servos[slot].write(SERVO_UNLOCKED);
        setSlotLED(slot, true, false);
        char l1[20], l2[20], l3[20];
        snprintf(l1, sizeof(l1), "Refill Slot %c", 'A' + slot);
        snprintf(l2, sizeof(l2), "%s", schedule[slot].medicineName);
        snprintf(l3, sizeof(l3), "Now: %d tabs", schedule[slot].tabletCount);
        showMessage(l1, l2, l3);

        unsigned long waitStart = millis();
        while (true) {
            if (buttonPressed(PIN_BTN_CONFIRM)) {
                schedule[slot].tabletCount =
                    min((int)schedule[slot].tabletCount + 5, 99);
                snprintf(l3, sizeof(l3), "New: %d tabs",
                         schedule[slot].tabletCount);
                showMessage(l1, l2, l3);
                delay(300);
            }
            if (digitalRead(PIN_BTN_EMERGENCY) == LOW) {
                delay(300); break;
            }
            if (millis() - waitStart > 30000UL) break;
            delay(50);
        }
        servos[slot].write(SERVO_LOCKED);
        setSlotLED(slot, false, false);
        delay(300);
    }

    saveSchedules();
    syncBlynk();
    sendSMS(CARETAKER_NUM, "[MediBox] Refill done. Counts updated.");
    showMessage("Refill done!", "All re-locked.", "");
    buzzerAlert(4);
    delay(1200);
    currentState = STATE_IDLE;
}

// ─────────────────────────────────────────────────────────────────
//  SOS BUTTON  (front panel — 2s hold to fire)
// ─────────────────────────────────────────────────────────────────
void handleSOSButton() {
    if (digitalRead(PIN_BTN_SOS) != LOW) {
        if (sosActive) {
            sosActive    = false;
            sosSentCount = 0;
            showMessage("SOS cancelled", "Button released", "");
            delay(1200);
        }
        return;
    }

    unsigned long pressStart = millis();
    while (digitalRead(PIN_BTN_SOS) == LOW) {
        unsigned long held = millis() - pressStart;
        char buf[20];
        snprintf(buf, sizeof(buf), "Hold: %lus / 2s", held / 1000UL);
        showMessage("SOS BUTTON", buf, "Release to cancel");
        if (held >= SOS_HOLD_MS) {
            sosActive = true;
            triggerSOS();
            break;
        }
        delay(100);
    }

    if (!sosActive) {
        showMessage("SOS cancelled", "Not held long enough", "");
        delay(1200);
    }
}

void triggerSOS() {
    currentState = STATE_SOS;
    lockAll();
    // Rapid alarm
    for (int i = 0; i < 6; i++) {
        digitalWrite(PIN_BUZZER, HIGH); delay(200);
        digitalWrite(PIN_BUZZER, LOW);  delay(100);
    }
    // All LEDs on
    digitalWrite(PIN_LED_A,   HIGH);
    digitalWrite(PIN_LED_B,   HIGH);
    digitalWrite(PIN_LED_C,   HIGH);
    digitalWrite(PIN_LED_RED, HIGH);

    DateTime now = rtc.now();
    char msg[160];
    snprintf(msg, sizeof(msg),
        "[SOS ALERT] Patient needs EMERGENCY HELP! "
        "MediBox SOS at %02d:%02d on %02d/%02d. "
        "Please respond immediately!",
        now.hour(), now.minute(), now.day(), now.month());

    sendSMS(CARETAKER_NUM,   msg);
    

    if (WiFi.status() == WL_CONNECTED) {
        Blynk.logEvent("sos_alert", "Patient pressed SOS!");
        Blynk.virtualWrite(V4, "SOS ACTIVE");
    }

    sosLastSent  = millis();
    sosSentCount++;
    showMessage("SOS SENT!", "Help is coming", "Hold to resend");
    Serial.println("[SOS] Alert sent!");
    currentState = STATE_IDLE;
}

void updateSOSRepeat() {
    if (!sosActive)                              return;
    if (sosSentCount >= 5)                       return;
    if (digitalRead(PIN_BTN_SOS) != LOW)         return;
    if (millis() - sosLastSent < SOS_REPEAT_MS)  return;
    triggerSOS();
}

// ─────────────────────────────────────────────────────────────────
//  WATCHDOG — MISSED DOSE DETECTOR
// ─────────────────────────────────────────────────────────────────
void updateWatchdog() {
    if (currentState != STATE_WAITING_CONFIRM) return;
    if (millis() - dispenseStart > CONFIRM_TIMEOUT) {
        markMissed(activeIdx);
        currentState = STATE_MISSED;
    }
}

// ─────────────────────────────────────────────────────────────────
//  OLED DISPLAY
// ─────────────────────────────────────────────────────────────────
void updateOLED() {
    switch (oledPage) {
        case 0: showClockPage();    break;
        case 1: showNextDosePage(); break;
        case 2: showCountsPage();   break;
    }
}

void showClockPage() {
    DateTime now = rtc.now();
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.print("MediBox  ");
    oled.print(WiFi.status() == WL_CONNECTED ? "WiFi:OK" : "WiFi:--");
    oled.setTextSize(2);
    oled.setCursor(4, 14);
    char t[9];
    snprintf(t, sizeof(t), "%02d:%02d:%02d",
             now.hour(), now.minute(), now.second());
    oled.print(t);
    oled.setTextSize(1);
    oled.setCursor(0, 38);
    char d[12];
    snprintf(d, sizeof(d), "%02d/%02d/%04d",
             now.day(), now.month(), now.year());
    oled.print(d);
    oled.setCursor(0, 52);
    oled.print(getNextDoseString());
    oled.display();
}

void showNextDosePage() {
    DateTime now = rtc.now();
    int nextIdx = -1, minDiff = 1500;
    for (int i = 0; i < MAX_SCHEDULES; i++) {
        if (!schedule[i].enabled || schedule[i].tabletCount == 0) continue;
        int diff = (schedule[i].hour * 60 + schedule[i].minute)
                 - (now.hour() * 60 + now.minute());
        if (diff < 0) diff += 1440;
        if (diff < minDiff) { minDiff = diff; nextIdx = i; }
    }
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setCursor(0, 0); oled.print("-- Next dose --");
    if (nextIdx >= 0) {
        oled.setCursor(0, 14); oled.print(schedule[nextIdx].medicineName);
        char buf[20];
        snprintf(buf, sizeof(buf), "Time : %02d:%02d",
                 schedule[nextIdx].hour, schedule[nextIdx].minute);
        oled.setCursor(0, 26); oled.print(buf);
        snprintf(buf, sizeof(buf), "Slot : %c  Left: %d",
                 'A' + schedule[nextIdx].slot,
                 schedule[nextIdx].tabletCount);
        oled.setCursor(0, 38); oled.print(buf);
        snprintf(buf, sizeof(buf), "In   : %dh %dm",
                 minDiff / 60, minDiff % 60);
        oled.setCursor(0, 52); oled.print(buf);
    } else {
        oled.setCursor(0, 28); oled.print("No doses scheduled");
    }
    oled.display();
}

void showCountsPage() {
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setCursor(0, 0); oled.print("-- Tablet counts --");
    for (int i = 0; i < MAX_SCHEDULES; i++) {
        char buf[22];
        snprintf(buf, sizeof(buf), "%c: %-12s %2d%s",
                 'A' + i,
                 schedule[i].medicineName,
                 schedule[i].tabletCount,
                 schedule[i].tabletCount <= schedule[i].threshold ? "!" : " ");
        oled.setCursor(0, 14 + i * 16);
        oled.print(buf);
    }
    oled.display();
}

void showMessage(const char* l1, const char* l2, const char* l3) {
    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setCursor(0, 10); oled.print(l1);
    oled.setCursor(0, 28); oled.print(l2);
    oled.setCursor(0, 46); oled.print(l3);
    oled.display();
}

// ─────────────────────────────────────────────────────────────────
//  LED HELPERS
// ─────────────────────────────────────────────────────────────────
void setSlotLED(int slot, bool green, bool red) {
    const uint8_t gp[3] = {PIN_LED_A, PIN_LED_B, PIN_LED_C};
    digitalWrite(gp[slot],  green ? HIGH : LOW);
    digitalWrite(PIN_LED_RED, red ? HIGH : LOW);
}

void allLEDsOff() {
    digitalWrite(PIN_LED_A,   LOW);
    digitalWrite(PIN_LED_B,   LOW);
    digitalWrite(PIN_LED_C,   LOW);
    digitalWrite(PIN_LED_RED, LOW);
}

// ─────────────────────────────────────────────────────────────────
//  BUZZER PATTERNS
//  1=startup  2=pre-alert  3=lid open  4=confirmed  5=missed/SOS
// ─────────────────────────────────────────────────────────────────
void buzzerAlert(uint8_t pattern) {
    switch (pattern) {
        case 1:
            for (int i = 0; i < 2; i++) {
                digitalWrite(PIN_BUZZER, HIGH); delay(100);
                digitalWrite(PIN_BUZZER, LOW);  delay(100);
            }
            break;
        case 2:
            for (int i = 0; i < 3; i++) {
                digitalWrite(PIN_BUZZER, HIGH); delay(150);
                digitalWrite(PIN_BUZZER, LOW);  delay(150);
            }
            break;
        case 3:
            digitalWrite(PIN_BUZZER, HIGH); delay(300);
            digitalWrite(PIN_BUZZER, LOW);
            break;
        case 4:
            for (int i = 0; i < 2; i++) {
                digitalWrite(PIN_BUZZER, HIGH); delay(400);
                digitalWrite(PIN_BUZZER, LOW);  delay(200);
            }
            break;
        case 5:
            for (int i = 0; i < 5; i++) {
                digitalWrite(PIN_BUZZER, HIGH); delay(500);
                digitalWrite(PIN_BUZZER, LOW);  delay(200);
            }
            break;
        default:
            break;
    }
}

// ─────────────────────────────────────────────────────────────────
//  BUTTON HELPER
// ─────────────────────────────────────────────────────────────────
bool buttonPressed(uint8_t pin) {
    if (digitalRead(pin) == LOW) {
        delay(DEBOUNCE_MS);
        if (digitalRead(pin) == LOW) {
            while (digitalRead(pin) == LOW) delay(10);
            return true;
        }
    }
    return false;
}

// ─────────────────────────────────────────────────────────────────
//  GSM / SMS
// ─────────────────────────────────────────────────────────────────
// ─────────────────────────────────────────────────────────────────
//  GSM / SMS  — SIM800L direct TX/RX (no level shift)
//
//  ROOT CAUSE OF SMS FAILURE when TX2/RX2 connected directly:
//  1. Serial2.find() consumes and DISCARDS all bytes looking for a
//     pattern — if the pattern arrives split across two reads or
//     with a prefix like "\r\nOK\r\n" the match fails silently.
//  2. Delays after AT commands were too short. SIM800L needs up to
//     1000ms after AT+CMGS before it is ready for the message body.
//  3. gsmInit() used Serial2.find() which eats the buffer — so
//     by the time sendSMS() runs, responses are already gone.
//  4. Network registration was never checked — module could be
//     "OK" on AT but not yet registered on the network.
//
//  FIXES:
//  - gsmSend()  helper: sends command, waits, reads full response
//    into a buffer, checks for expected reply string manually.
//  - gsmInit()  now checks registration (+CREG: 0,1 or 0,5).
//  - sendSMS()  waits for the ">" prompt explicitly before sending
//    the message body, uses longer timeouts.
//  - All Serial2 buffers flushed before each command.
// ─────────────────────────────────────────────────────────────────

// Internal helper: flush RX buffer, send command, wait ms, read
// response into buf. Returns true if wantReply found in response.
bool gsmCmd(const char* cmd, const char* wantReply,
            uint16_t waitMs, char* buf = nullptr, uint8_t bufLen = 0) {
    // Flush anything in RX buffer first
    while (Serial2.available()) Serial2.read();

    Serial2.println(cmd);
    delay(waitMs);

    // Read all available bytes into local buffer
    char local[128] = {0};
    uint8_t idx = 0;
    unsigned long t = millis();
    while (millis() - t < (unsigned long)waitMs + 200) {
        while (Serial2.available() && idx < 127) {
            local[idx++] = (char)Serial2.read();
        }
        if (idx > 0 && !Serial2.available()) break;
        delay(10);
    }
    local[idx] = '\0';

    // Echo to Serial for debugging
    if (idx > 0) {
        Serial.printf("[GSM RX] %s\n", local);
    }

    // Copy to caller buffer if provided
    if (buf && bufLen > 0) {
        strncpy(buf, local, bufLen - 1);
        buf[bufLen-1] = '\0';
    }

    // Check for wanted reply
    if (wantReply && strlen(wantReply) > 0) {
        return (strstr(local, wantReply) != nullptr);
    }
    return true;
}

bool gsmInit() {
    Serial.println("[GSM] Initialising SIM800L...");
    Serial2.begin(115200, SERIAL_8N1, GSM_RX_PIN, GSM_TX_PIN);
    delay(2000); // SIM800L needs ~2s after power-on before AT works

    // 1. Basic AT handshake — try up to 5 times
    bool atOk = false;
    for (int i = 0; i < 5; i++) {
        if (gsmCmd("AT", "OK", 1000)) { atOk = true; break; }
        Serial.printf("[GSM] AT attempt %d failed, retrying...\n", i+1);
        delay(500);
    }
    if (!atOk) {
        Serial.println("[GSM] No response — check wiring!");
        return false;
    }
    Serial.println("[GSM] AT OK");

    // 2. Disable command echo (makes response parsing cleaner)
    gsmCmd("ATE0", "OK", 500);

    // 3. Set SMS text mode
    if (!gsmCmd("AT+CMGF=1", "OK", 1000)) {
        Serial.println("[GSM] CMGF=1 failed");
        return false;
    }

    // 4. Set character set
    gsmCmd("AT+CSCS=\"GSM\"", "OK", 500);

    // 5. Check network registration — wait up to 30s
    Serial.println("[GSM] Waiting for network registration...");
    bool registered = false;
    for (int i = 0; i < 15; i++) {
        char resp[64];
        gsmCmd("AT+CREG?", "", 1000, resp, sizeof(resp));
        // Registered = stat 1 (home) or 5 (roaming)
        if (strstr(resp, "+CREG: 0,1") || strstr(resp, "+CREG: 0,5") ||
            strstr(resp, "+CREG: 1")   || strstr(resp, "+CREG: 5")) {
            registered = true;
            Serial.println("[GSM] Network registered!");
            break;
        }
        Serial.printf("[GSM] Not registered yet (%d/15)...\n", i+1);
        delay(2000);
    }
    if (!registered) {
        Serial.println("[GSM] WARNING: network not registered. SMS may fail.");
        // Return true anyway — module is alive, network may register later
    }

    // 6. Check signal quality
    char sigResp[64];
    gsmCmd("AT+CSQ", "", 500, sigResp, sizeof(sigResp));
    Serial.printf("[GSM] Signal: %s\n", sigResp);

    Serial.println("[GSM] Init complete.");
    return true;
}

bool sendSMS(const char* number, const char* message) {
    if (!gsmAvailable) {
        Serial.printf("[SMS SKIP — GSM not ready] %s\n", message);
        return false;
    }

    Serial.printf("[SMS] Sending to %s\n", number);
    Serial.printf("[SMS] Message: %s\n", message);

    // Step 1: Re-confirm text mode before every SMS
    if (!gsmCmd("AT+CMGF=1", "OK", 1000)) {
        Serial.println("[SMS] CMGF=1 failed — aborting");
        return false;
    }

    // Step 2: Send AT+CMGS with phone number
    char cmd[48];
    snprintf(cmd, sizeof(cmd), "AT+CMGS=\"%s\"", number);

    // Flush RX before sending
    while (Serial2.available()) Serial2.read();
    Serial2.println(cmd);

    // Step 3: Wait for ">" prompt — SIM800L sends this when ready
    // for message body. Timeout = 8 seconds.
    bool gotPrompt = false;
    unsigned long t = millis();
    while (millis() - t < 8000) {
        if (Serial2.available()) {
            char c = Serial2.read();
            Serial.print(c); // echo to debug
            if (c == '>') {
                gotPrompt = true;
                delay(100); // small pause after prompt
                break;
            }
        }
        delay(10);
    }

    if (!gotPrompt) {
        Serial.println("\n[SMS] No '>' prompt received — check number format");
        Serial.println("[SMS] Number must be in format +91XXXXXXXXXX");
        // Send ESC to cancel any pending command
        Serial2.write(27);
        delay(500);
        return false;
    }

    Serial.println("\n[SMS] Got '>' — sending message body...");

    // Step 4: Send message body then Ctrl+Z (ASCII 26) to submit
    Serial2.print(message);
    delay(100);
    Serial2.write(26); // Ctrl+Z

    // Step 5: Wait for "+CMGS:" confirmation — timeout 15 seconds
    // SIM800L can take up to 10s to actually send the SMS
    char resp[128] = {0};
    uint8_t ri = 0;
    unsigned long t2 = millis();
    bool sent = false;
    bool failed = false;

    while (millis() - t2 < 15000) {
        while (Serial2.available() && ri < 127) {
            resp[ri] = (char)Serial2.read();
            Serial.print(resp[ri]); // echo
            ri++;
        }
        resp[ri] = '\0';
        if (strstr(resp, "+CMGS:"))  { sent   = true;  break; }
        if (strstr(resp, "ERROR"))   { failed = true;  break; }
        delay(50);
    }
    Serial.println();

    if (sent) {
        Serial.println("[SMS] Sent successfully!");
        return true;
    }
    if (failed) {
        Serial.println("[SMS] Module returned ERROR");
    } else {
        Serial.println("[SMS] Timeout — no +CMGS response");
    }

    // Send ESC to clean up any stuck state
    Serial2.write(27);
    delay(300);
    return false;
}
// ─────────────────────────────────────────────────────────────────
//  NVS PERSISTENCE
// ─────────────────────────────────────────────────────────────────
void saveSchedules() {
    for (int i = 0; i < MAX_SCHEDULES; i++) {
        char key[6];
        snprintf(key, sizeof(key), "sc%d", i);
        prefs.putBytes(key, &schedule[i], sizeof(DoseSchedule));
    }
    prefs.putBool("init", true);
    Serial.println("[NVS] Saved.");
}

void loadSchedules() {
    if (!prefs.getBool("init", false)) {
        Serial.println("[NVS] No saved data — using defaults.");
        buildDefaultSchedules();
        return;
    }
    for (int i = 0; i < MAX_SCHEDULES; i++) {
        char key[6];
        snprintf(key, sizeof(key), "sc%d", i);
        prefs.getBytes(key, &schedule[i], sizeof(DoseSchedule));
    }
    Serial.println("[NVS] Loaded schedules.");
}

// ─────────────────────────────────────────────────────────────────
//  WIFI + BLYNK
// ─────────────────────────────────────────────────────────────────
void connectWiFiAndBlynk() {
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    uint8_t tries = 0;
    while (WiFi.status() != WL_CONNECTED && tries < 20) {
        delay(500);
        tries++;
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[WiFi] Connected. IP: %s\n",
                      WiFi.localIP().toString().c_str());
        Blynk.config(BLYNK_AUTH_TOKEN);
        Blynk.connect(3000);
    } else {
        Serial.println("[WiFi] Not connected — offline mode.");
    }
}

// ─────────────────────────────────────────────────────────────────
//  BLYNK SYNC — push status / counts to app
// ─────────────────────────────────────────────────────────────────
void syncBlynk() {
    if (WiFi.status() != WL_CONNECTED) return;
    Blynk.virtualWrite(V0, schedule[0].tabletCount);
    Blynk.virtualWrite(V1, schedule[1].tabletCount);
    Blynk.virtualWrite(V2, schedule[2].tabletCount);
    DateTime now = rtc.now();
    char ts[18];
    snprintf(ts, sizeof(ts), "%02d:%02d  %02d/%02d",
             now.hour(), now.minute(), now.day(), now.month());
    Blynk.virtualWrite(V3, ts);
    const char* stateNames[] = {
        "IDLE","PREALERT","DISPENSING","WAITING",
        "CONFIRMED","MISSED","EMERGENCY","REFILL","SOS"
    };
    Blynk.virtualWrite(V4, stateNames[currentState]);
}

// ─────────────────────────────────────────────────────────────────
//  UTILITY
// ─────────────────────────────────────────────────────────────────
String getNextDoseString() {
    DateTime now = rtc.now();
    int nextIdx = -1, minDiff = 1500;
    for (int i = 0; i < MAX_SCHEDULES; i++) {
        if (!schedule[i].enabled) continue;
        int diff = (schedule[i].hour * 60 + schedule[i].minute)
                 - (now.hour() * 60 + now.minute());
        if (diff < 0) diff += 1440;
        if (diff < minDiff) { minDiff = diff; nextIdx = i; }
    }
    if (nextIdx < 0) return "No doses today";
    char buf[22];
    snprintf(buf, sizeof(buf), "Nxt:%02d:%02d %s",
             schedule[nextIdx].hour,
             schedule[nextIdx].minute,
             schedule[nextIdx].medicineName);
    return String(buf);
}

/*
 * ╔══════════════════════════════════════════════════════════════╗
 *  BLYNK VIRTUAL PIN REFERENCE
 * ──────────────────────────────────────────────────────────────
 *  MONITORING (read-only from app)
 *   V0  Slot A tablet count        Integer
 *   V1  Slot B tablet count        Integer
 *   V2  Slot C tablet count        Integer
 *   V3  Last dose timestamp        String
 *   V4  Device state string        String
 *   V5  Remote emergency unlock    Integer (write 1 to trigger)
 *
 *  SCHEDULE SETTING (writable from app)
 *   V10 Slot A hour   0-23         Integer
 *   V11 Slot A minute 0-59         Integer
 *   V12 Slot A medicine name       String
 *   V13 Slot A enable 0/1          Integer
 *   V14 Slot B hour                Integer
 *   V15 Slot B minute              Integer
 *   V16 Slot B medicine name       String
 *   V17 Slot B enable              Integer
 *   V18 Slot C hour                Integer
 *   V19 Slot C minute              Integer
 *   V20 Slot C medicine name       String
 *   V21 Slot C enable              Integer
 *
 *  BLYNK EVENTS (create in template → Events tab)
 *   dose_taken   Info      Patient confirmed dose
 *   missed_dose  Warning   Dose not taken in time
 *   low_count    Warning   Tablets below threshold
 *   emergency    Critical  Emergency unlock triggered
 *   sos_alert    Critical  SOS button pressed
 * ╚══════════════════════════════════════════════════════════════╝
                               //Designed By Aman Kumar//
