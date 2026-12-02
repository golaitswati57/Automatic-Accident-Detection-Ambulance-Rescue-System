
#include <Wire.h>
#include <SoftwareSerial.h>
#include <TinyGPSPlus.h>
#include <LiquidCrystal_I2C.h>

// ---------------- PIN CONFIGURATION ----------------

#define VIBRATION_PIN 2
#define BUZZER_PIN 9
#define BUTTON_PIN 12

// GPS: Arduino RX, TX
SoftwareSerial gpsSerial(4, 3);

// GSM: Arduino RX, TX
SoftwareSerial gsmSerial(7, 8);

// ESP8266: Arduino RX, TX
SoftwareSerial espSerial(10, 11);

TinyGPSPlus gps;

// Change 0x27 to 0x3F if required
LiquidCrystal_I2C lcd(0x27, 16, 2);


const char PHONE_NUMBER[] = "+917507348037";

// SW-420 commonly triggers LOW.
// Change to HIGH if your module works oppositely.
const int VIBRATION_ACTIVE = LOW;

const float IMPACT_THRESHOLD = 2.5;

const unsigned long CANCEL_TIME = 10000;

// MPU6050 I2C address
const byte MPU_ADDR = 0x68;

// ---------------- SYSTEM VARIABLES ----------------

bool accidentPending = false;
bool alertSent = false;

unsigned long detectionTime = 0;
unsigned long resetButtonTime = 0;

double latitude = 0;
double longitude = 0;

bool locationAvailable = false;


// ---------------- MPU6050 INITIALIZATION ----------------

void initializeMPU() {

  // Wake up MPU6050
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);
  Wire.write(0x00);
  Wire.endTransmission();

  // Set accelerometer range to +/- 8g
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x1C);
  Wire.write(0x10);
  Wire.endTransmission();
}


// ---------------- READ ACCELERATION ----------------

float readAcceleration() {

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  Wire.endTransmission(false);

  Wire.requestFrom(MPU_ADDR, 6, true);

  if (Wire.available() < 6) {
    return -1.0;
  }

  int16_t rawX = ((int16_t)Wire.read() << 8) | Wire.read();
  int16_t rawY = ((int16_t)Wire.read() << 8) | Wire.read();
  int16_t rawZ = ((int16_t)Wire.read() << 8) | Wire.read();

  float x = rawX / 4096.0;
  float y = rawY / 4096.0;
  float z = rawZ / 4096.0;

  return sqrt(x*x + y*y + z*z);
}


// ---------------- READ GPS ----------------

void readGPS() {

  gpsSerial.listen();

  while (gpsSerial.available()) {
    gps.encode(gpsSerial.read());
  }

  if (gps.location.isValid() &&
      gps.location.age() < 10000) {

    latitude = gps.location.lat();
    longitude = gps.location.lng();

    locationAvailable = true;
  }
  else {
    locationAvailable = false;
  }
}


// ---------------- LCD DISPLAY ----------------

void showMessage(String line1, String line2) {

  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print(line1);

  lcd.setCursor(0, 1);
  lcd.print(line2);
}


// ---------------- GSM RESPONSE ----------------

bool waitForGSM(const char *expected,
                unsigned long timeout) {

  String response = "";
  unsigned long start = millis();

  while (millis() - start < timeout) {

    while (gsmSerial.available()) {

      char c = gsmSerial.read();
      response += c;

      if (response.indexOf(expected) >= 0) {
        return true;
      }

      if (response.indexOf("ERROR") >= 0) {
        return false;
      }
    }
  }

  return false;
}


bool sendGSMCommand(const char *command,
                    const char *expected) {

  gsmSerial.println(command);

  return waitForGSM(expected, 3000);
}


// ---------------- SEND SMS ----------------

bool sendEmergencySMS() {

  gsmSerial.listen();
  delay(300);

  if (!sendGSMCommand("AT", "OK")) {
    Serial.println("GSM not responding");
    gpsSerial.listen();
    return false;
  }

  if (!sendGSMCommand("AT+CMGF=1", "OK")) {
    Serial.println("SMS mode failed");
    gpsSerial.listen();
    return false;
  }

  gsmSerial.print("AT+CMGS=\"");
  gsmSerial.print(PHONE_NUMBER);
  gsmSerial.println("\"");

  if (!waitForGSM(">", 5000)) {
    Serial.println("SMS prompt not received");
    gpsSerial.listen();
    return false;
  }

  String message = "EMERGENCY: Possible vehicle accident!";

  if (locationAvailable) {

    message += "\nLatitude: ";
    message += String(latitude, 6);

    message += "\nLongitude: ";
    message += String(longitude, 6);

    message += "\nMap: https://maps.google.com/?q=";
    message += String(latitude, 6);
    message += ",";
    message += String(longitude, 6);

  } else {

    message += "\nGPS location unavailable";
  }

  gsmSerial.print(message);
  gsmSerial.write(26);  // Ctrl+Z

  bool success = waitForGSM("+CMGS:", 15000);

  if (success) {
    Serial.println("SMS submitted successfully");
  } else {
    Serial.println("SMS submission failed");
  }

  gpsSerial.listen();

  return success;
}


// ---------------- SEND DATA TO ESP8266 ----------------

void sendToESP8266() {

  espSerial.listen();
  delay(200);

  espSerial.print("ALERT,");

  if (locationAvailable) {
    espSerial.print(latitude, 6);
    espSerial.print(",");
    espSerial.println(longitude, 6);
  }
  else {
    espSerial.println("0,0");
  }

  Serial.println("Alert data sent to ESP8266");

  gpsSerial.listen();
}


// ---------------- ACCIDENT HANDLING ----------------

void handleAccident() {

  accidentPending = false;

  digitalWrite(BUZZER_PIN, LOW);

  readGPS();

  showMessage("ACCIDENT ALERT", "Sending alerts");

  Serial.println("Possible accident detected");

  sendEmergencySMS();

  sendToESP8266();

  alertSent = true;

  showMessage("Alert processed", "Check SMS/WiFi");

  Serial.println("Alert processing completed");
}


// ---------------- SETUP ----------------

void setup() {

  Serial.begin(9600);

  Wire.begin();

  gpsSerial.begin(9600);
  gsmSerial.begin(9600);
  espSerial.begin(9600);

  pinMode(VIBRATION_PIN, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  digitalWrite(BUZZER_PIN, LOW);

  lcd.init();
  lcd.backlight();

  initializeMPU();

  gpsSerial.listen();

  showMessage("Accident Rescue", "System Starting");

  delay(1500);

  showMessage("System Ready", "Monitoring...");

  Serial.println("Accident Rescue System Started");
}


// ---------------- MAIN LOOP ----------------

void loop() {

  readGPS();

  float acceleration = readAcceleration();

  bool vibrationDetected =
      (digitalRead(VIBRATION_PIN) == VIBRATION_ACTIVE);

  bool impactDetected =
      (acceleration >= IMPACT_THRESHOLD);

  // Detect a possible accident
  if (!alertSent &&
      !accidentPending &&
      (vibrationDetected || impactDetected)) {

    accidentPending = true;

    detectionTime = millis();

    digitalWrite(BUZZER_PIN, HIGH);

    showMessage("Possible Accident", "Press to cancel");

    Serial.println("Possible accident detected");
  }

  // Cancellation countdown
  if (accidentPending) {

    if (digitalRead(BUTTON_PIN) == LOW) {

      accidentPending = false;

      digitalWrite(BUZZER_PIN, LOW);

      showMessage("Alert Cancelled", "System Ready");

      Serial.println("Alert cancelled");

      delay(300);
    }

    else if (millis() - detectionTime >= CANCEL_TIME) {

      handleAccident();
    }
  }

  // Hold button for 3 seconds to re-arm after an alert
  if (alertSent) {

    if (digitalRead(BUTTON_PIN) == LOW) {

      if (resetButtonTime == 0) {
        resetButtonTime = millis();
      }

      if (millis() - resetButtonTime >= 3000) {

        alertSent = false;
        resetButtonTime = 0;

        showMessage("System Ready", "Monitoring...");

        Serial.println("System re-armed");
      }

    } else {

      resetButtonTime = 0;
    }
  }

  delay(50);
}
void setup() {
  // put your setup code here, to run once:

}

void loop() {
  // put your main code here, to run repeatedly:

}
