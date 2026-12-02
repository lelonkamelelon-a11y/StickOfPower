/*
  Stick Of Power - ESP32-S3 flight computer
  Rev A firmware - bring-up, logging, telemetry and apogee deployment

  Hardware notes:
    - 3.3 V logic only. Do not connect 5 V to any ESP32 pin.
    - The 12 V output is a direct low-side AO3400A MOSFET switch on IO11.
      There is NO optocoupler and NO galvanic isolation on this revision.
    - IO6 is shared by the battery divider and the ADXL375 INT1 pin.
      IO7 is tied to the same net. Do not enable ADXL interrupts.
    - The GPS 1PPS signal only drives LED2; it is not routed to a GPIO.

  Libraries (Arduino Library Manager):
    Adafruit LSM6DS            4.7.4
    Adafruit ADXL375           1.1.2
    Adafruit BMP3XX Library    2.1.6
    TinyGPSPlus                1.0.3
    LoRa                       0.8.0
    Adafruit BusIO / Unified Sensor (installed as dependencies)

  Board: ESP32S3 Dev Module, 16 MB flash, 8 MB OPI PSRAM,
  USB CDC On Boot: Enabled. Use the app3M_fat9M_16MB partition table.
  This sketch is a good-faith bring-up. It has not flown yet.
*/

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <math.h>

#include <Adafruit_LSM6DS3.h>
#include <Adafruit_ADXL375.h>
#include <Adafruit_BMP3XX.h>
#include <TinyGPSPlus.h>
#include <LoRa.h>

// ------------------------------------------------------------------ pins
// I2C
constexpr int PIN_SDA = 8;
constexpr int PIN_SCL = 9;

// Sensors / interrupts
constexpr int PIN_LSM_INT1 = 4;
constexpr int PIN_ADXL_INT1 = 6;   // shared with the battery divider
constexpr int PIN_BATT_SENSE = 6;  // ADC on the shared ADXL_INT1 net
constexpr int PIN_SPARE_TIED = 7;  // tied to IO6 on the PCB

// User I/O
constexpr int PIN_BUZZER = 10;
constexpr int PIN_IGNITER = 11;
constexpr int PIN_BOOT = 0;

// GNSS
constexpr int PIN_GPS_RX = 17;  // ESP32 RX <- GPS TX
constexpr int PIN_GPS_TX = 18;  // ESP32 TX -> GPS RX

// LoRa RFM95W
constexpr int PIN_LORA_CS = 5;
constexpr int PIN_LORA_SCK = 13;
constexpr int PIN_LORA_MISO = 14;
constexpr int PIN_LORA_MOSI = 21;
constexpr int PIN_LORA_DIO0 = 47;
constexpr int PIN_LORA_RST = 48;

// microSD
constexpr int PIN_SD_CS = 2;
constexpr int PIN_SD_SCK = 38;
constexpr int PIN_SD_MISO = 15;
constexpr int PIN_SD_MOSI = 16;

// ------------------------------------------------------------------ constants
constexpr float SEA_LEVEL_HPA = 1013.25f;
constexpr float BATTERY_DIVIDER = 5.545f;  // (100k + 22k) / 22k
constexpr uint32_t I2C_HZ = 400000;
constexpr uint32_t SD_HZ = 10000000;
constexpr uint32_t SERIAL_BAUD = 115200;
constexpr uint32_t GPS_BAUD = 9600;
constexpr float LORA_FREQ = 868E6f;

enum FlightState : uint8_t {
  ST_IDLE,
  ST_ARMED,
  ST_BOOST,
  ST_APOGEE,
  ST_FIRED,
  ST_LANDED,
};

const char *stateName(FlightState s) {
  switch (s) {
    case ST_IDLE: return "IDLE";
    case ST_ARMED: return "ARMED";
    case ST_BOOST: return "BOOST";
    case ST_APOGEE: return "APOGEE";
    case ST_FIRED: return "FIRED";
    case ST_LANDED: return "LANDED";
  }
  return "?";
}

// ------------------------------------------------------------------ devices
Adafruit_LSM6DS3 lsm;
Adafruit_ADXL375 adxl(375);
Adafruit_BMP3XX bmp;
TinyGPSPlus gps;
SPIClass loraSPI(HSPI);

File logFile;
bool sdOk = false;
bool loraOk = false;
bool lsmOk = false;
bool adxlOk = false;
bool bmpOk = false;

// ------------------------------------------------------------------ flight data
FlightState state = ST_IDLE;
bool armed = false;
bool autoDeploy = true;
bool deploymentFired = false;
uint32_t igniterOffAt = 0;

float groundAltitudeM = 0.0f;
float altitudeM = 0.0f;
float verticalSpeedMps = 0.0f;
float maxAltitudeM = 0.0f;

float ax = 0, ay = 0, az = 0;
float gx = 0, gy = 0, gz = 0;
float hgx = 0, hgy = 0, hgz = 0;
float pressureHpa = 0;
float temperatureC = 0;
float batteryV = 0;

uint32_t lastBaroMs = 0;
uint32_t lastImuMs = 0;
uint32_t lastLogMs = 0;
uint32_t lastTelemetryMs = 0;
uint32_t lastStatusMs = 0;
uint32_t launchDetectMs = 0;
uint32_t apogeeCandidateMs = 0;
uint32_t landedCandidateMs = 0;
uint32_t bootMs = 0;

char serialLine[64];
size_t serialLen = 0;

// ------------------------------------------------------------------ helpers
void beep(uint16_t freq, uint16_t ms) {
  tone(PIN_BUZZER, freq, ms);
}

void beepError() {
  for (int i = 0; i < 4; i++) {
    tone(PIN_BUZZER, 1800, 70);
    delay(110);
  }
}

float readBatteryVoltage() {
  // analogReadMilliVolts() returns the voltage at the pin.
  int mv = analogReadMilliVolts(PIN_BATT_SENSE);
  return (mv * BATTERY_DIVIDER) / 1000.0f;
}

void pulseIgniter(uint16_t durationMs) {
  if (durationMs == 0 || igniterOffAt != 0) return;
  digitalWrite(PIN_IGNITER, HIGH);
  igniterOffAt = millis() + durationMs;
  beep(2700, 250);
  Serial.printf("[OUT] igniter ON for %u ms\n", durationMs);
}

void fireIgniter(uint16_t durationMs) {
  if (deploymentFired || durationMs == 0) return;
  deploymentFired = true;
  armed = false;
  pulseIgniter(durationMs);
}

void stopIgniterIfDue() {
  if (igniterOffAt != 0 && (int32_t)(millis() - igniterOffAt) >= 0) {
    digitalWrite(PIN_IGNITER, LOW);
    igniterOffAt = 0;
    Serial.println("[OUT] igniter OFF");
  }
}

void printStatus() {
  Serial.printf("state=%s armed=%d fired=%d alt=%.1fm agl=%.1fm vz=%.2fm/s vbat=%.2fV\n",
                stateName(state), armed, deploymentFired, altitudeM,
                altitudeM - groundAltitudeM, verticalSpeedMps, batteryV);
  Serial.printf("accel=%.2f,%.2f,%.2f g  highG=%.1f,%.1f,%.1f g\n",
                ax, ay, az, hgx, hgy, hgz);
  Serial.printf("gps fix=%d sats=%u lat=%.6f lon=%.6f\n",
                gps.location.isValid(), gps.satellites.value(),
                gps.location.lat(), gps.location.lng());
  Serial.printf("buses: i2c lsm=%d adxl=%d bmp=%d  sd=%d  lora=%d\n",
                lsmOk, adxlOk, bmpOk, sdOk, loraOk);
}

void setArmed(bool value) {
  if (deploymentFired) {
    Serial.println("[CMD] refused: deployment already fired");
    beepError();
    return;
  }
  armed = value;
  if (armed) {
    state = ST_ARMED;
    groundAltitudeM = altitudeM;
    maxAltitudeM = altitudeM;
    beep(2200, 120);
    delay(150);
    beep(2200, 120);
    Serial.printf("[CMD] ARMED, ground altitude %.1f m\n", groundAltitudeM);
  } else {
    state = ST_IDLE;
    digitalWrite(PIN_IGNITER, LOW);
    igniterOffAt = 0;
    beep(900, 250);
    Serial.println("[CMD] DISARMED");
  }
}

void handleCommand(char *line) {
  for (char *p = line; *p; ++p) *p = (char)toupper((unsigned char)*p);

  if (!strcmp(line, "ARM")) {
    setArmed(true);
  } else if (!strcmp(line, "DISARM")) {
    setArmed(false);
  } else if (!strcmp(line, "FIRE")) {
    if (!armed) {
      Serial.println("[CMD] refused: not armed");
      beepError();
    } else {
      fireIgniter(1000);
    }
  } else if (!strcmp(line, "TEST")) {
    if (!armed) {
      Serial.println("[CMD] refused: not armed");
      beepError();
    } else {
      pulseIgniter(250);  // bench pulse; does not latch the deployment
    }
  } else if (!strcmp(line, "CAL")) {
    groundAltitudeM = altitudeM;
    Serial.printf("[CMD] ground altitude set to %.1f m\n", groundAltitudeM);
  } else if (!strcmp(line, "STATUS")) {
    printStatus();
  } else if (!strcmp(line, "HELP")) {
    Serial.println("commands: ARM DISARM FIRE TEST CAL STATUS HELP");
  } else if (line[0]) {
    Serial.printf("[CMD] unknown: %s\n", line);
  }
}

void pollSerial() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (serialLen > 0) {
        serialLine[serialLen] = '\0';
        handleCommand(serialLine);
        serialLen = 0;
      }
    } else if (serialLen < sizeof(serialLine) - 1) {
      serialLine[serialLen++] = c;
    }
  }
}

// ------------------------------------------------------------------ sensors
bool initI2C() {
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(I2C_HZ);

  lsmOk = lsm.begin_I2C(0x6A, &Wire);
  if (lsmOk) {
    lsm.setAccelRange(LSM6DS_ACCEL_RANGE_16_G);
    lsm.setGyroRange(LSM6DS_GYRO_RANGE_2000_DPS);
    lsm.setAccelDataRate(LSM6DS_RATE_104_HZ);
    lsm.setGyroDataRate(LSM6DS_RATE_104_HZ);
  }

  adxlOk = adxl.begin(0x53);
  bmpOk = bmp.begin_I2C(0x76, &Wire);
  if (bmpOk) {
    bmp.setTemperatureOversampling(BMP3_OVERSAMPLING_2X);
    bmp.setPressureOversampling(BMP3_OVERSAMPLING_8X);
    bmp.setIIRFilterCoeff(BMP3_IIR_FILTER_COEFF_3);
    bmp.setOutputDataRate(BMP3_ODR_50_HZ);
  }

  Serial.printf("[I2C] LSM6DS3TR=%d ADXL375=%d BMP388=%d\n", lsmOk, adxlOk, bmpOk);
  return lsmOk || adxlOk || bmpOk;
}

void readFastSensors() {
  uint32_t now = millis();
  if (now - lastImuMs < 20) return;  // 50 Hz
  lastImuMs = now;

  if (lsmOk) {
    sensors_event_t a, g, t;
    if (lsm.getEvent(&a, &g, &t)) {
      ax = a.acceleration.x / SENSORS_GRAVITY_STANDARD;
      ay = a.acceleration.y / SENSORS_GRAVITY_STANDARD;
      az = a.acceleration.z / SENSORS_GRAVITY_STANDARD;
      gx = g.gyro.x * 57.2958f;
      gy = g.gyro.y * 57.2958f;
      gz = g.gyro.z * 57.2958f;
    }
  }

  if (adxlOk) {
    sensors_event_t h;
    if (adxl.getEvent(&h)) {
      hgx = h.acceleration.x / SENSORS_GRAVITY_STANDARD;
      hgy = h.acceleration.y / SENSORS_GRAVITY_STANDARD;
      hgz = h.acceleration.z / SENSORS_GRAVITY_STANDARD;
    }
  }

  if (bmpOk && now - lastBaroMs >= 20) {
    uint32_t dtMs = now - lastBaroMs;
    lastBaroMs = now;
    if (bmp.performReading()) {
      pressureHpa = bmp.pressure / 100.0f;
      temperatureC = bmp.temperature;
      float newAltitude = bmp.readAltitude(SEA_LEVEL_HPA);
      if (dtMs > 0) {
        float instant = (newAltitude - altitudeM) / (dtMs / 1000.0f);
        verticalSpeedMps = verticalSpeedMps * 0.8f + instant * 0.2f;
      }
      altitudeM = newAltitude;
      if (altitudeM > maxAltitudeM) maxAltitudeM = altitudeM;
    }
  }
}

void updateFlightState() {
  uint32_t now = millis();
  float agl = altitudeM - groundAltitudeM;
  float totalG = sqrtf(hgx * hgx + hgy * hgy + hgz * hgz);
  if (!adxlOk) totalG = sqrtf(ax * ax + ay * ay + az * az);

  // Launch detect: 3 g for 200 ms while armed.
  if (state == ST_ARMED) {
    if (totalG > 3.0f) {
      if (launchDetectMs == 0) launchDetectMs = now;
      if (now - launchDetectMs >= 200) {
        state = ST_BOOST;
        launchDetectMs = 0;
        apogeeCandidateMs = 0;
        beep(2700, 200);
        Serial.printf("[FLIGHT] BOOST detected at %.1f m, %.1f g\n", agl, totalG);
      }
    } else {
      launchDetectMs = 0;
    }
  }

  // Apogee: descending for 1 s and at least 100 m above the pad.
  if (state == ST_BOOST) {
    if (verticalSpeedMps < -0.5f && agl > 100.0f) {
      if (apogeeCandidateMs == 0) apogeeCandidateMs = now;
      if (now - apogeeCandidateMs >= 1000) {
        state = ST_APOGEE;
        Serial.printf("[FLIGHT] APOGEE at %.1f m, vz %.2f m/s\n", agl, verticalSpeedMps);
        if (autoDeploy && armed) fireIgniter(1000);
        state = ST_FIRED;
      }
    } else {
      apogeeCandidateMs = 0;
    }
  }

  // Landed: low vertical speed for 5 s after deployment.
  if (state == ST_FIRED || state == ST_APOGEE) {
    if (fabsf(verticalSpeedMps) < 0.5f && agl < 50.0f) {
      if (landedCandidateMs == 0) landedCandidateMs = now;
      if (now - landedCandidateMs >= 5000) {
        state = ST_LANDED;
        Serial.println("[FLIGHT] LANDED");
        beep(1200, 500);
      }
    } else {
      landedCandidateMs = 0;
    }
  }
}

// ------------------------------------------------------------------ logging
void initSD() {
  SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  sdOk = SD.begin(PIN_SD_CS, SPI, SD_HZ);
  if (!sdOk) {
    Serial.println("[SD] mount failed");
    return;
  }
  bool fresh = !SD.exists("/flight.csv");
  logFile = SD.open("/flight.csv", FILE_APPEND);
  if (!logFile) {
    Serial.println("[SD] open failed");
    sdOk = false;
    return;
  }
  if (fresh) {
    logFile.println("ms,state,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,hgx_g,hgy_g,hgz_g,pressure_hpa,temp_c,alt_m,agl_m,vz_mps,vbat_v,lat,lon,sats,fix");
  }
  logFile.flush();
  Serial.printf("[SD] logging to /flight.csv (%s)\n", fresh ? "new" : "append");
}

void logRow() {
  if (!sdOk) return;
  uint32_t now = millis();
  if (now - lastLogMs < 100) return;  // 10 Hz
  lastLogMs = now;

  char row[320];
  snprintf(row, sizeof(row),
           "%lu,%s,%.2f,%.2f,%.2f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.2f,%.1f,%.1f,%.1f,%.2f,%.2f,%.6f,%.6f,%u,%d",
           (unsigned long)now, stateName(state), ax, ay, az, gx, gy, gz,
           hgx, hgy, hgz, pressureHpa, temperatureC, altitudeM,
           altitudeM - groundAltitudeM, verticalSpeedMps, batteryV,
           gps.location.lat(), gps.location.lng(),
           gps.satellites.value(), gps.location.isValid() ? 1 : 0);
  logFile.println(row);
  logFile.flush();  // small file, but this keeps rows on power loss
}

// ------------------------------------------------------------------ radio
void initLoRa() {
  loraSPI.begin(PIN_LORA_SCK, PIN_LORA_MISO, PIN_LORA_MOSI, PIN_LORA_CS);
  LoRa.setSPI(loraSPI);
  LoRa.setPins(PIN_LORA_CS, PIN_LORA_RST, PIN_LORA_DIO0);
  loraOk = LoRa.begin(LORA_FREQ);
  if (loraOk) {
    LoRa.setTxPower(17);
    LoRa.setSpreadingFactor(9);
    LoRa.setSignalBandwidth(125E3);
    LoRa.setCodingRate4(5);
    LoRa.enableCrc();
    Serial.println("[LORA] RFM95W ready at 868 MHz");
  } else {
    Serial.println("[LORA] init failed");
  }
}

void sendTelemetry() {
  if (!loraOk) return;
  uint32_t now = millis();
  if (now - lastTelemetryMs < 2000) return;
  lastTelemetryMs = now;

  char payload[220];
  snprintf(payload, sizeof(payload),
           "SOP,%lu,%s,%d,%.1f,%.1f,%.2f,%.2f,%u,%.6f,%.6f,%d",
           (unsigned long)(now / 1000), stateName(state), armed,
           altitudeM - groundAltitudeM, maxAltitudeM - groundAltitudeM,
           verticalSpeedMps, batteryV, gps.satellites.value(),
           gps.location.lat(), gps.location.lng(),
           gps.location.isValid() ? 1 : 0);

  LoRa.beginPacket();
  LoRa.print(payload);
  LoRa.endPacket();
  Serial.printf("[LORA] %s\n", payload);
}

// ------------------------------------------------------------------ setup / loop
void setup() {
  pinMode(PIN_IGNITER, OUTPUT);
  digitalWrite(PIN_IGNITER, LOW);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_BOOT, INPUT_PULLUP);
  analogSetPinAttenuation(PIN_BATT_SENSE, ADC_11db);

  Serial.begin(SERIAL_BAUD);
  uint32_t waitStart = millis();
  while (!Serial && millis() - waitStart < 2500) delay(10);

  Serial.println();
  Serial.println("Stick Of Power - ESP32-S3 flight computer");
  Serial.println("Rev A firmware - NOT FLIGHT TESTED");
  Serial.println("Type HELP for commands.");

  beep(1800, 100);
  delay(120);
  beep(2400, 100);

  initI2C();
  if (adxlOk) {
    Serial.println("[WARN] IO6/IO7 are shared with ADXL375 INT1;");
    Serial.println("[WARN] battery ADC is clamped unless the INT1 trace is cut.");
  }
  initSD();
  initLoRa();

  Serial1.begin(GPS_BAUD, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);

  if (bmpOk && bmp.performReading()) {
    altitudeM = bmp.readAltitude(SEA_LEVEL_HPA);
    groundAltitudeM = altitudeM;
    maxAltitudeM = altitudeM;
  }
  batteryV = readBatteryVoltage();

  bootMs = millis();
  lastBaroMs = bootMs;
  lastImuMs = bootMs;
  lastLogMs = bootMs;
  lastTelemetryMs = bootMs;

  Serial.printf("[BOOT] ground altitude %.1f m, battery %.2f V\n", groundAltitudeM, batteryV);
  printStatus();
}

void loop() {
  pollSerial();

  // GPS parser
  while (Serial1.available() > 0) {
    gps.encode((char)Serial1.read());
  }

  readFastSensors();
  updateFlightState();
  stopIgniterIfDue();

  // Battery is sampled slowly; the net is shared with ADXL INT1.
  static uint32_t lastBattMs = 0;
  if (millis() - lastBattMs >= 1000) {
    lastBattMs = millis();
    batteryV = readBatteryVoltage();
  }

  logRow();
  sendTelemetry();

  if (millis() - lastStatusMs >= 5000) {
    lastStatusMs = millis();
    Serial.printf("[%lus] %s alt=%.1fm agl=%.1fm vz=%.2f vbat=%.2f fix=%d sats=%u\n",
                  (unsigned long)((millis() - bootMs) / 1000), stateName(state),
                  altitudeM, altitudeM - groundAltitudeM, verticalSpeedMps,
                  batteryV, gps.location.isValid(), gps.satellites.value());
  }

  // Reset the ADC pin after the shared-net warning is no longer needed.
  // (Kept as a normal input; the ADXL375 interrupt is deliberately disabled.)
  delay(2);
}
