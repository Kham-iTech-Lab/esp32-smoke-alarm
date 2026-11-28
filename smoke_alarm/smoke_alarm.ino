/*
  ESP32 + MQ-2 แจ้งเตือนควันเข้า Telegram
  K iTech Review (TikTok) · Kham iTech Lab (YouTube / Facebook)

  ⚠️ ใช้แจ้งเตือนเสริมเท่านั้น บ้านจริงต้องมีเครื่องตรวจควันมาตรฐานติดไว้ด้วย

  ต่อสาย
    MQ-2 VCC -> 5V (VIN)     MQ-2 GND -> GND
    MQ-2 AO  -> ตัวต้านทาน 10k -> GPIO 34 -> ตัวต้านทาน 20k -> GND
               (แบ่งแรงดัน 5V ให้เหลือราว 3.3V ก่อนเข้า ESP32)
    บัซเซอร์ (ไม่ใส่ก็ได้) ขาบวก -> GPIO 25   ขาลบ -> GND

  การทำงาน
    1. เปิดเครื่อง รออุ่นเซนเซอร์ 2 นาที
    2. วัดค่าอากาศสะอาด 10 วินาที -> ตั้ง LIMIT = ค่าอากาศสะอาด + MARGIN
    3. ค่าเกิน LIMIT ติดกัน 3 ครั้ง -> ส่ง Telegram + บัซเซอร์ดัง
    4. ควันยังอยู่ -> เตือนซ้ำทุก 1 นาที
    5. ควันหาย -> ส่งข้อความ "ควันหายแล้ว"

  ไม่ต้องลงไลบรารีเพิ่ม (ใช้ WiFi / HTTPClient ที่มากับบอร์ด ESP32)
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

// ---------- ตั้งค่า ----------
const char* WIFI_SSID = "ชื่อWiFi";
const char* WIFI_PASS = "รหัสWiFi";
const char* BOT_TOKEN = "123456:ABC...";   // จาก @BotFather
const char* CHAT_ID   = "123456789";       // จาก @userinfobot

const int  MQ2_PIN    = 34;
const int  BUZZER_PIN = 25;
const int  MARGIN     = 300;               // เกินค่าอากาศสะอาดเท่านี้ = มีควัน (ไวไป เพิ่ม / ช้าไป ลด)
const unsigned long WARMUP_MS = 120000;    // อุ่นเซนเซอร์ 2 นาที
const unsigned long REPEAT_MS = 60000;     // เตือนซ้ำทุก 1 นาที

// ---------- ตัวแปร ----------
int limitValue = 4095;
int overCount = 0, clearCount = 0;
bool smoke = false;
unsigned long lastAlert = 0;

int readMQ2() {                 // อ่าน 10 ครั้งเฉลี่ย ลดสัญญาณกระตุก
  long sum = 0;
  for (int i = 0; i < 10; i++) { sum += analogRead(MQ2_PIN); delay(5); }
  return sum / 10;
}

void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.print("[WiFi] Connecting");
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print("."); }
  Serial.println(WiFi.status() == WL_CONNECTED ? " OK" : " fail (จะลองใหม่)");
}

bool sendTelegram(const String& text) {
  connectWiFi();
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure client;
  client.setInsecure();                    // ข้ามการเช็คใบรับรอง (ง่ายสำหรับมือใหม่)
  HTTPClient http;
  http.begin(client, String("https://api.telegram.org/bot") + BOT_TOKEN + "/sendMessage");
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(String("{\"chat_id\":\"") + CHAT_ID + "\",\"text\":\"" + text + "\"}");
  http.end();
  Serial.printf("[Telegram] %d\n", code);
  return code == 200;
}

void setup() {
  Serial.begin(115200);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  analogSetPinAttenuation(MQ2_PIN, ADC_11db);   // อ่านได้ถึงราว 3.3V

  connectWiFi();

  Serial.println("[MQ-2] อุ่นเซนเซอร์ 2 นาที...");
  unsigned long t0 = millis();
  while (millis() - t0 < WARMUP_MS) { Serial.printf("  %d\n", readMQ2()); delay(5000); }

  long sum = 0;                                 // วัดค่าอากาศสะอาด 10 วินาที
  for (int i = 0; i < 20; i++) { sum += readMQ2(); delay(500); }
  int clean = sum / 20;
  limitValue = clean + MARGIN;
  Serial.printf("[MQ-2] อากาศสะอาด = %d  LIMIT = %d\n", clean, limitValue);

  sendTelegram("✅ เครื่องแจ้งเตือนควันพร้อมทำงาน (ค่าปกติ " + String(clean) + ")");
}

void loop() {
  int v = readMQ2();
  Serial.printf("MQ-2 = %d / %d\n", v, limitValue);

  if (v > limitValue) { overCount++; clearCount = 0; }
  else if (v < limitValue - 100) { clearCount++; overCount = 0; }

  if (!smoke && overCount >= 3) {               // เกินติดกัน 3 ครั้ง = มีควันจริง
    smoke = true;
    digitalWrite(BUZZER_PIN, HIGH);
    sendTelegram("🔥 ตรวจพบควัน! ค่า " + String(v) + " รีบไปดูด่วน");
    lastAlert = millis();
  } else if (smoke && millis() - lastAlert > REPEAT_MS) {
    sendTelegram("🔥 ยังมีควันอยู่ ค่า " + String(v));
    lastAlert = millis();
  }

  if (smoke && clearCount >= 20) {              // ต่ำกว่าค่าเตือนราว 10 วินาที = ควันหาย
    smoke = false;
    digitalWrite(BUZZER_PIN, LOW);
    sendTelegram("✅ ควันหายแล้ว ค่า " + String(v));
  }
  delay(500);
}
