# Smart Automated Medicine Dispensing Box (ESP32 + IoT + GSM)

An intelligent, non-blocking embedded healthcare system designed to improve medication adherence for elderly patients and individuals on strict regimens. Built around an **ESP32** microcontroller, the device automates three servo-locked medicine compartments using a **DS3231 Real-Time Clock**, verifies physical intake via **magnetic reed switches**, synchronizes schedules remotely over **Blynk IoT**, and dispatches **SIM800L GSM SMS alerts** for missed doses, low tablet stock, and patient SOS events.

---

## System Architecture & Prototype

### Block Diagram
![Block Diagram](media/block_diagram.png)

### Hardware & IoT Interface
| Completed 3-Slot Prototype | Blynk IoT Cloud Dashboard |
| :---: | :---: |
| ![Prototype](media/prototype_full.jpg) | ![Blynk Dashboard](media/blynk_dashboard.png) |

| EasyEDA Circuit Schematic | Zero-PCB Hardware Assembly |
| :---: | :---: |
| ![Schematic](media/schematic_easyeda.png) | ![PCB Assembly](media/pcb_assembly.jpg) |

---

## Key Features
* **3-Compartment Automated Locking:** Individual SG90/MG90S servo latches unlock only the scheduled compartment at dose time, preventing accidental double-dosing or wrong-medicine intake.
* **Dual-Verification Intake Tracking:** Requires both a magnetic reed switch lid-open interrupt (`ISR`) and an explicit tactile button confirmation within a 5-minute watchdog window before decrementing tablet inventory.
* **Offline-First NVS Persistence:** Schedules, medicine names, and tablet counts are stored in ESP32 Non-Volatile Storage (`Preferences`), surviving power cycles without internet access.
* **Blynk IoT Remote Management:** Caregivers can update dose times (`V10–V21`), rename medicines, monitor live device states (`V4`), and trigger remote emergency unlocks (`V5`) from anywhere.
* **Dual-Channel GSM SMS Alerts:** Automatically sends SMS notifications via SIM800L (`AT` command stack) upon dose confirmation, missed-dose timeout, low tablet threshold (`<= 5`), refill completion, or a 2-second patient SOS hold.

---

## Hardware Components & Pinout

### Major Components
* **Microcontroller:** ESP32-WROOM-32 DevKit (Dual-Core 240 MHz)
* **Timekeeping & Display:** DS3231 High-Precision RTC ($\pm 2\text{ ppm}$) & 0.96" SSD1306 I2C OLED (`128x64`)
* **Actuators & Sensors:** 3 × SG90/MG90S Servo Motors, 3 × Magnetic Reed Switches + Neodymium Magnets
* **Communication:** SIM800L Quad-Band GSM Module (with $4700\mu\text{F}$ decoupling capacitor)
* **Power Management:** 2S 18650 Li-Ion Battery Pack (`7.4V–8.4V`), BMS Protection Board, TP5100 Charger, LM2596 DC-DC Buck Converter, and 5V/2A SMPS

### ESP32 Pin Mapping
| Peripheral / Module | ESP32 GPIO Pin | Protocol / Signal Type |
| :--- | :--- | :--- |
| **DS3231 RTC & SSD1306 OLED** | `GPIO 21` (SDA), `GPIO 22` (SCL) | I2C Bus (`0x3C` OLED) |
| **SIM800L GSM Module** | `GPIO 16` (RX2), `GPIO 17` (TX2) | UART Serial (`115200 baud`) |
| **Servo Motors (Slots A, B, C)** | `GPIO 25`, `GPIO 26`, `GPIO 27` | 50 Hz PWM (`500–2500 µs`) |
| **Reed Switches (Slots A, B, C)** | `GPIO 32`, `GPIO 33`, `GPIO 34` | Hardware Interrupt (`FALLING`) |
| **Slot Status LEDs (A, B, C)** | `GPIO 18`, `GPIO 19`, `GPIO 23` | Digital Output |
| **Alert Red LED & Buzzer (2N2222)** | `GPIO 13` (LED), `GPIO 14` (Buzzer) | Digital Output |
| **Buttons (Confirm, Emerg, SOS)** | `GPIO 4`, `GPIO 5`, `GPIO 15` | Digital Input (`INPUT_PULLUP`) |

---

## Firmware Setup & Compilation

1. **Install ESP32 Board Support:** In Arduino IDE 2.x, add the Espressif ESP32 board manager URL and select **ESP32 Dev Module** (`240 MHz`, `4MB Flash`).
2. **Install Required Libraries:**
   * `RTClib` (Adafruit)
   * `Adafruit SSD1306` & `Adafruit GFX`
   * `ESP32Servo` (Kevin Harrington)
   * `Blynk` (Volodymyr Shymanskyy)
3. **Configure Credentials:** Open `code/MedicineDispenser_Final.ino` and enter your own `BLYNK_TEMPLATE_ID`, `BLYNK_AUTH_TOKEN`, `WIFI_SSID`, `WIFI_PASS`, and `CARETAKER_NUM`.
4. **Upload:** Connect the ESP32 via USB and upload the sketch.

---

## Project Report
Complete system design, mathematical state modeling, EasyEDA schematics, and performance test logs are available in [`docs/Project_Report.pdf`](docs/Project_Report.pdf).