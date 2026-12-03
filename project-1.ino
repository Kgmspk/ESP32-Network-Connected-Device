#include <WiFi.h>
#include <PubSubClient.h>

// ================= USER CONFIG =================
const char* WIFI_SSID   = "Redmi 12 5G";
const char* WIFI_PASS   = "qwerty123";
const char* MQTT_BROKER = "broker.hivemq.com";
const int   MQTT_PORT   = 1883;
// Change "kpk_01" to something unique to you
const char* MQTT_TOPIC  = "iot_task03/kpk_01/readings";

// Set to true if using an HC-SR04 ultrasonic sensor (with 3.3V divider on ECHO)
#define USE_ULTRASONIC false
const int TRIG_PIN = 5;
const int ECHO_PIN = 18;
// ===============================================

// Timing intervals (non-blocking)
const unsigned long SAMPLE_INTERVAL_MS     = 5000;  // Take a reading every 5s
const unsigned long WIFI_RETRY_INTERVAL_MS = 8000;  // Retry WiFi every 8s
const unsigned long MQTT_RETRY_INTERVAL_MS = 5000;  // Retry MQTT every 5s
const unsigned long FLUSH_INTERVAL_MS      = 300;   // Pace buffered flushes

// Circular Ring Buffer for offline readings
struct Reading {
  uint32_t seq;
  uint32_t uptimeMs;
  float value;
};

const int BUFFER_CAPACITY = 50;
Reading ringBuffer[BUFFER_CAPACITY];
int bufHead = 0;   // Oldest unread item
int bufCount = 0;  // Number of stored items

WiFiClient espClient;
PubSubClient mqttClient(espClient);

uint32_t seqCounter = 0;
unsigned long lastSampleTime  = 0;
unsigned long lastWifiAttempt = 0;
unsigned long lastMqttAttempt = 0;
unsigned long lastFlushTime   = 0;

// ---------- Ring Buffer Helpers ----------
void pushBuffer(const Reading& r) {
  int tail = (bufHead + bufCount) % BUFFER_CAPACITY;
  ringBuffer[tail] = r;
  if (bufCount < BUFFER_CAPACITY) {
    bufCount++;
  } else {
    // Buffer full: drop oldest reading safely
    bufHead = (bufHead + 1) % BUFFER_CAPACITY;
  }
}

bool peekBuffer(Reading& out) {
  if (bufCount == 0) return false;
  out = ringBuffer[bufHead];
  return true;
}

void dropOldest() {
  if (bufCount > 0) {
    bufHead = (bufHead + 1) % BUFFER_CAPACITY;
    bufCount--;
  }
}

// ---------- Sensor Reading ----------
float readSensor() {
#if USE_ULTRASONIC
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  long duration = pulseIn(ECHO_PIN, HIGH, 30000);
  if (duration == 0) return -1.0;
  return (duration * 0.0343f) / 2.0f;  // Distance in cm
#else
  // Zero-wiring fallback: ESP32 internal temperature sensor (°C)
  return temperatureRead();
#endif
}

// ---------- MQTT Publishing ----------
bool publishReading(const Reading& r, bool wasBuffered) {
  if (!mqttClient.connected()) return false;

  char payload[128];
  snprintf(payload, sizeof(payload),
           "{\"seq\":%lu,\"uptime_ms\":%lu,\"value\":%.2f,\"buffered\":%s}",
           (unsigned long)r.seq,
           (unsigned long)r.uptimeMs,
           r.value,
           wasBuffered ? "true" : "false");

  bool ok = mqttClient.publish(MQTT_TOPIC, payload);
  if (ok) {
    Serial.printf("[MQTT] Sent %s -> %s\n", wasBuffered ? "(FLUSH)" : "(LIVE)", payload);
  }
  return ok;
}

// ---------- Non-Blocking Reconnect Logic ----------
void maintainConnectivity() {
  unsigned long now = millis();

  // 1. Check WiFi
  if (WiFi.status() != WL_CONNECTED) {
    if (now - lastWifiAttempt >= WIFI_RETRY_INTERVAL_MS) {
      lastWifiAttempt = now;
      Serial.println("[WiFi] Disconnected. Attempting reconnect...");
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASS);
    }
    return;
  }

  // 2. Check MQTT
  if (!mqttClient.connected()) {
    if (now - lastMqttAttempt >= MQTT_RETRY_INTERVAL_MS) {
      lastMqttAttempt = now;
      String clientId = "ESP32-Task03-" + String((uint32_t)ESP.getEfuseMac(), HEX);
      Serial.printf("[MQTT] Connecting as %s... ", clientId.c_str());
      if (mqttClient.connect(clientId.c_str())) {
        Serial.println("CONNECTED!");
      } else {
        Serial.printf("failed (rc=%d)\n", mqttClient.state());
      }
    }
  } else {
    mqttClient.loop();
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);

#if USE_ULTRASONIC
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
#endif

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  lastWifiAttempt = millis();

  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setBufferSize(256);

  Serial.println("\n--- ESP32 Network-Connected Device Started ---");
}

void loop() {
  unsigned long now = millis();

  // Always maintain WiFi + MQTT without blocking sensor sampling
  maintainConnectivity();

  // 1. Take a reading on schedule
  if (now - lastSampleTime >= SAMPLE_INTERVAL_MS) {
    lastSampleTime = now;
    Reading r = { ++seqCounter, now, readSensor() };

    // Keep strict order: only send live if online AND nothing is waiting in buffer
    if (WiFi.status() == WL_CONNECTED && mqttClient.connected() && bufCount == 0) {
      if (!publishReading(r, false)) {
        pushBuffer(r);
        Serial.printf("[BUFFER] Publish failed -> queued seq #%lu (%d/%d)\n",
                      (unsigned long)r.seq, bufCount, BUFFER_CAPACITY);
      }
    } else {
      pushBuffer(r);
      Serial.printf("[BUFFER] Offline -> queued seq #%lu (%d/%d)\n",
                    (unsigned long)r.seq, bufCount, BUFFER_CAPACITY);
    }
  }

  // 2. Flush buffered readings one by one when back online
  if (bufCount > 0 && WiFi.status() == WL_CONNECTED && mqttClient.connected()) {
    if (now - lastFlushTime >= FLUSH_INTERVAL_MS) {
      lastFlushTime = now;
      Reading oldest;
      if (peekBuffer(oldest) && publishReading(oldest, true)) {
        dropOldest();
      }
    }
  }
}