#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>
#include <BH1750.h>
#include <Wire.h>
#include <ArduinoJson.h>
#include <time.h>

// ================= WIFI =================
const char* ssid = "D.Poroyo";
const char* password = "Dung210104";

// ===== NTP TIME =====
const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = 7 * 3600;
const int daylightOffset_sec = 0;

// ================= THINGSBOARD =================
// #define TOKEN "pYp17ZhjaWdwOwXWpVnG"  // V1
// #define TOKEN "VJjKaRldcUIOA0Xq73wT"  // V2
#define TOKEN "svdQMW0WW4YXJ9HtNS2Y"  // V3
#define THINGSBOARD_SERVER "thingsboard.cloud"
#define THINGSBOARD_PORT 1883

WiFiClient espClient;
PubSubClient client(espClient);

// ====== DHT22 ======
#define DHTPIN 27
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);

// ====== Soil ======
#define SOIL_PIN 34

// ====== BH1750 ======
BH1750 lightMeter;

// ====== Flow ======
#define FLOW_PIN 25
volatile int flowPulseCount = 0;

void IRAM_ATTR flowISR() {
  flowPulseCount++;
}

// ====== Relay ======
#define RELAY_PUMP 26
#define RELAY_LED 33

bool autoMode = true;
bool ledState = false;
bool pumpState = false;

// ================= WIFI =================
void connectWiFi() {
  Serial.print("Connecting WiFi");
  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\nWiFi Connected!");
}

// ================= RPC CALLBACK =================
void callback(char* topic, byte* payload, unsigned int length) {

  Serial.print("RPC Topic: ");
  Serial.println(topic);

  String msg = "";
  for (int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }

  Serial.print("RPC Data: ");
  Serial.println(msg);

  // Parse JSON
  StaticJsonDocument<256> doc;
  if (deserializeJson(doc, msg)) {
    Serial.println("JSON ERROR");
    return;
  }

  String method = doc["method"];
  JsonVariant params = doc["params"];

  // ===== LẤY request ID từ topic =====
  String topicStr = String(topic);
  int lastSlash = topicStr.lastIndexOf('/');
  String requestId = topicStr.substring(lastSlash + 1);

  String responseTopic = "v1/devices/me/rpc/response/" + requestId;

  // ===== SET PUMP =====
  if (method == "setPump") {
    autoMode = false;

    pumpState = params.as<bool>();
    digitalWrite(RELAY_PUMP, pumpState ? HIGH : LOW);

    client.publish(responseTopic.c_str(),
      pumpState ? "{\"pump_status\":1}" : "{\"pump_status\":0}");

    client.publish("v1/devices/me/telemetry",
      pumpState ? "{\"pump_status\":1}" : "{\"pump_status\":0}");

    Serial.println(pumpState ? "Pump ON" : "Pump OFF");
  }

  // ===== SET LED =====
  else if (method == "setLED") {
    autoMode = false;

    ledState = params.as<bool>();
    digitalWrite(RELAY_LED, ledState ? HIGH : LOW);

    client.publish(responseTopic.c_str(),
      ledState ? "{\"led_status\":1}" : "{\"led_status\":0}");

    client.publish("v1/devices/me/telemetry",
      ledState ? "{\"led_status\":1}" : "{\"led_status\":0}");

    Serial.println(ledState ? "LED ON" : "LED OFF");
  }

  // ===== AUTO MODE =====
  else if (method == "setAuto") {
    autoMode = params.as<bool>();

    client.publish(responseTopic.c_str(),
      autoMode ? "{\"auto\":1}" : "{\"auto\":0}");

    Serial.println(autoMode ? "AUTO MODE" : "MANUAL MODE");
  }
}

// ================= MQTT =================
void reconnect() {
  while (!client.connected()) {
    Serial.print("Connecting to ThingsBoard...");

    if (client.connect("ESP32_CLIENT", TOKEN, NULL)) {
      Serial.println("CONNECTED");

      client.subscribe("v1/devices/me/rpc/request/+");

    } else {
      Serial.print("FAILED, rc=");
      Serial.println(client.state());
      delay(2000);
    }
  }
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);

  connectWiFi();

  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);

  client.setServer(THINGSBOARD_SERVER, THINGSBOARD_PORT);
  client.setCallback(callback);

  dht.begin();

  Wire.begin(17, 16);
  lightMeter.begin();

  pinMode(RELAY_PUMP, OUTPUT);
  pinMode(RELAY_LED, OUTPUT);

  pinMode(FLOW_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(FLOW_PIN), flowISR, RISING);
}

// ================= LOOP =================
void loop() {

  if (!client.connected()) {
    reconnect();
  }

  client.loop();

  // ===== SENSOR =====
  float t = dht.readTemperature();
  float h = dht.readHumidity();

  int soilRaw = analogRead(SOIL_PIN);

  float lux = lightMeter.readLightLevel();

  // ===== FLOW =====
  int pulseCount = flowPulseCount;
  flowPulseCount = 0;

  float flowRate = pulseCount / 4.5;

  // ===== SOIL TO PERCENT =====
  int dryValue = 3200; // đất khô
  int wetValue = 1400; // đất ướt

  int soilPercent = map(soilRaw, dryValue, wetValue, 0, 100);

  soilPercent = constrain(soilPercent, 0, 100);

  // ===== GET TIME =====
  struct tm timeinfo;

  int currentHour = 0;

  if (getLocalTime(&timeinfo)) {
    currentHour = timeinfo.tm_hour;
  }

  bool isDayTime = (currentHour >= 6 && currentHour < 18);

  // ===== AUTO CONTROL =====
  if (autoMode) {

    // ===== PUMP CONTROL =====
    // // Nóng + đất khô nhiều
    // if (t >= 30 && soilRaw > 3200) {
    //   pumpState = true;
    // }

    // // Nóng vừa + đất hơi khô
    // else if (t >= 28 && soilRaw > 3200) {
    //   pumpState = true;
    // }

    // // Đất đủ ẩm
    // else {
    //   pumpState = false;
    // }

    // digitalWrite(RELAY_PUMP, pumpState ? HIGH : LOW);

    pumpState = (soilRaw > 3200);
    digitalWrite(RELAY_PUMP, pumpState ? HIGH : LOW);


    // ===== LED CONTROL =====
    // Chỉ bật ban ngày và thiếu sáng
    if (isDayTime && lux < 500) {
      ledState = true;
    } else {
      ledState = false;
    }

    digitalWrite(RELAY_LED, ledState ? HIGH : LOW);
  }

  // ===== JSON =====
  StaticJsonDocument<256> doc;

  doc["temperature"] = t;
  doc["humidity"] = h;

  doc["soil_moisture"] = soilRaw;

  doc["light_level"] = lux;

  doc["water_flow"] = flowRate;

  doc["pump_status"] = pumpState;

  doc["led_status"] = ledState;

  doc["auto"] = autoMode;

  doc["hour"] = currentHour;

  char buffer[256];

  serializeJson(doc, buffer);

  Serial.println(buffer);

  client.publish("v1/devices/me/telemetry", buffer);

  Serial.println("=====================");

  delay(5000);
}