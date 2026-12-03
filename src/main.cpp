#include <Arduino.h>
#include <WiFi.h>
#include <FirebaseESP32.h>
#include <DHT.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// --- THÔNG TIN WIFI & FIREBASE ---
// Portfolio packaging: opt-in cloud settings, never commit secrets.h.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#define ENABLE_CLOUD 0
#define WIFI_SSID "Wokwi-GUEST"
#define WIFI_PASSWORD ""
#define FIREBASE_HOST ""
#define FIREBASE_AUTH ""
#endif

// --- KHAI BÁO CHÂN ---
#define DHTPIN     4
#define DHTTYPE    DHT22
#define GAS_AOUT   34
#define TRIG_PIN   5
#define ECHO_PIN   18
#define LED_PIN    2
#define STEP_PIN   25
#define DIR_PIN    26
#define ENABLE_PIN 27

// --- CẤU HÌNH TỐC ĐỘ ĐỘNG CƠ BƯỚC ---
// Tăng MOTOR_STEP_FREQ_HZ để động cơ quay nhanh hơn.
// Gợi ý: 600 = chậm, 1000 = vừa, 1500 = nhanh hơn.
#define MOTOR_STEP_FREQ_HZ 1000
#define MOTOR_PWM_CHANNEL 0
#define MOTOR_PWM_RESOLUTION 8
#define MOTOR_PWM_DUTY 128

#ifndef ESP_ARDUINO_VERSION_MAJOR
#define ESP_ARDUINO_VERSION_MAJOR 2
#endif

DHT dht(DHTPIN, DHTTYPE);
Adafruit_SSD1306 display(128, 64, &Wire, -1);

FirebaseData firebaseData;   // dùng để đọc stream lệnh từ web
FirebaseData fbdoData;       // dùng để gửi dữ liệu sensor lên Firebase
FirebaseData fbdoLatency;    // dùng riêng cho đo độ trễ
FirebaseData fbdoCommand;    // dùng riêng để đọc dự phòng nút LED/MOTOR
FirebaseData fbdoControl;    // dùng riêng để đọc gói lệnh có ID từ web
FirebaseConfig config;
FirebaseAuth auth;
String path = "/";

// --- BIẾN TRẠNG THÁI NHẬN TỪ WEB ---
int webLedState = 0;
int webMotorState = 0;

// --- GIỚI HẠN AN TOÀN THEO KHOẢNG CÁCH ---
// Nếu khoảng cách nhỏ hơn MOTOR_STOP_DISTANCE_CM thì xem như có vật cản gần.
// Khi có vật cản gần, motor phải dừng để tránh va chạm.
// Motor chỉ được chạy khi web bấm Chạy, không có cảnh báo gas/nhiệt độ và không có vật cản gần.
const float MOTOR_STOP_DISTANCE_CM = 60.0;
bool motorManualStop = false;

// --- THỜI GIAN GỬI FIREBASE ---
unsigned long previousFirebaseMillis = 0;
const unsigned long firebaseInterval = 5000;

int stepCount = 0;
bool motorPulseEnabled = false;
unsigned long motorStepCounterMicros = 0;

// --- BIẾN HIỂN THỊ OLED ---
String wifiStatusStr = "DISCONNECTED";
String fbStatusStr = "READY";

// ======================================================
// PHẦN ĐO ĐỘ TRỄ ESP32 -> WEB -> ESP32
// Cách đo:
// ESP32 gửi gói test lên Firebase
// Web nhận gói test rồi gửi ACK lại Firebase
// ESP32 nhận ACK, tính:
// RTT = thời điểm nhận ACK - thời điểm gửi gói
// Độ trễ một chiều xấp xỉ = RTT / 2
// Đồng thời tính số bit:
// - espSendBits: số bit ESP32 gửi lên Firebase
// - webReceiveBits: số bit web nhận được
// - webAckBits: số bit web phản hồi về ESP32
// - espAckReceiveBits: số bit ESP32 đọc được từ gói ACK
// ======================================================
unsigned long previousLatencyMillis = 0;
unsigned long latencySendMillis = 0;
unsigned long previousLatencyPollMillis = 0;

const unsigned long latencyInterval = 10000;     // 10 giây gửi 1 gói đo độ trễ
const unsigned long latencyPollInterval = 300;   // 0.3 giây kiểm tra ACK 1 lần
const unsigned long latencyTimeout = 8000;       // quá 8 giây không có ACK thì bỏ qua

// Poll dự phòng để chắc chắn ESP32 đọc được lệnh điều khiển từ web
// Lý do: đôi khi Firebase stream chỉ trả về path con, nên ta đọc trực tiếp /CommandLatency/request định kỳ.
unsigned long previousCommandPollMillis = 0;
const unsigned long commandPollInterval = 100;

// Poll dự phòng đường dẫn nút gốc để nút web không bị hụt lệnh
unsigned long previousLegacyControlPollMillis = 0;
const unsigned long legacyControlPollInterval = 100;

bool latencyWaitingAck = false;
uint32_t latencyPacketId = 0;
uint32_t lastAckPacketId = 0;

unsigned long lastLatencyRTT = 0;
float lastLatencyOneWay = 0;
float latencyOneWaySum = 0;
int latencySampleCount = 0;
float latencyOneWayAverage = 0;

uint32_t espSendBits = 0;
uint32_t webReceiveBits = 0;
uint32_t webAckBits = 0;
uint32_t espAckReceiveBits = 0;

// ======================================================
// PHẦN ĐO ĐỘ TRỄ LỆNH ĐIỀU KHIỂN WEB -> ESP32 -> WEB
// Cách đo:
// Web bấm nút LED/MOTOR, gửi lệnh kèm packet ID lên Firebase
// ESP32 nhận lệnh, thực hiện điều khiển thiết bị
// ESP32 gửi ACK về Firebase
// Web nhận ACK, tính:
// RTT = thời điểm web nhận ACK - thời điểm web gửi lệnh
// Độ trễ một chiều xấp xỉ = RTT / 2
// Đồng thời ghi lại số bit:
// - web_command_bits: số bit web gửi xuống ESP32
// - esp_received_bits: số bit ESP32 nhận được
// - esp_ack_bits: số bit ESP32 phản hồi ACK
// - web_ack_receive_bits: số bit web nhận lại từ ACK
// ======================================================
uint32_t lastCommandRequestId = 0;
uint32_t commandWebSendBits = 0;
uint32_t commandEspReceiveBits = 0;
uint32_t commandEspAckBits = 0;

String lastCommandDevice = "--";
String lastCommandAction = "--";
int lastCommandValue = 0;
int lastCommandExecutedState = 0;

bool currentDanger = false;
bool currentMotorRunning = false;
bool currentObstacleClose = false;
bool currentLedOn = false;
int lastReportedLedState = -1;
String lastReportedLedSource = "";

uint32_t jsonToBits(FirebaseJson &json) {
  String payload;
  json.toString(payload, false);
  return payload.length() * 8;
}

void updateCalculatedBits(FirebaseJson &json, const char *fieldName) {
  uint32_t bits = 0;

  // Tính lặp vài lần vì khi điền số bit vào JSON thì kích thước JSON có thể thay đổi nhẹ
  for (int i = 0; i < 4; i++) {
    json.set(fieldName, bits);
    bits = jsonToBits(json);
  }

  json.set(fieldName, bits);
}

int getJsonInt(FirebaseJson &json, const char *key, int defaultValue = 0) {
  FirebaseJsonData result;
  json.get(result, key);

  if (result.success) {
    return result.to<int>();
  }

  return defaultValue;
}

String getJsonString(FirebaseJson &json, const char *key, String defaultValue = "") {
  FirebaseJsonData result;
  json.get(result, key);

  if (result.success) {
    return result.to<String>();
  }

  return defaultValue;
}

void initMotorPWM() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(STEP_PIN, MOTOR_STEP_FREQ_HZ, MOTOR_PWM_RESOLUTION);
  ledcWrite(STEP_PIN, 0);
#else
  ledcSetup(MOTOR_PWM_CHANNEL, MOTOR_STEP_FREQ_HZ, MOTOR_PWM_RESOLUTION);
  ledcAttachPin(STEP_PIN, MOTOR_PWM_CHANNEL);
  ledcWrite(MOTOR_PWM_CHANNEL, 0);
#endif
}

void setMotorPWM(uint8_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(STEP_PIN, duty);
#else
  ledcWrite(MOTOR_PWM_CHANNEL, duty);
#endif
}

void updateStepCounterByTime() {
  if (!motorPulseEnabled) return;

  unsigned long now = micros();
  unsigned long elapsed = now - motorStepCounterMicros;
  unsigned long addSteps = (elapsed * (unsigned long)MOTOR_STEP_FREQ_HZ) / 1000000UL;

  if (addSteps > 0) {
    stepCount += addSteps;
    motorStepCounterMicros += (addSteps * 1000000UL) / (unsigned long)MOTOR_STEP_FREQ_HZ;
  }
}

void startMotorNow() {
  // Với A4988/DRV8825: ENABLE LOW = bật driver
  digitalWrite(DIR_PIN, HIGH);
  digitalWrite(ENABLE_PIN, LOW);

  if (!motorPulseEnabled) {
    motorPulseEnabled = true;
    motorStepCounterMicros = micros();
  }

  // Tạo xung STEP bằng PWM phần cứng để motor quay đều,
  // không bị chậm bởi delay/Firebase trong loop.
  setMotorPWM(MOTOR_PWM_DUTY);
}

void stopMotorNow() {
  updateStepCounterByTime();
  setMotorPWM(0);
  digitalWrite(STEP_PIN, LOW);
  digitalWrite(ENABLE_PIN, HIGH);
  motorPulseEnabled = false;
}

void applyMotorOutput(bool shouldRun) {
  if (shouldRun) {
    startMotorNow();
    updateStepCounterByTime();
  } else {
    stopMotorNow();
  }
}

bool getLedShouldOn(bool danger) {
  // Đèn có 2 nguồn điều khiển:
  // 1) Web: nut_nhan_led = 1 thì đèn sáng.
  // 2) ESP32 tự động: nếu có cảnh báo nguy hiểm thì đèn luôn sáng, dù web đang tắt.
  return danger || (webLedState == 1);
}

String getLedSource(bool danger, bool ledOn) {
  if (danger) return "AUTO_CANH_BAO";
  if (ledOn && webLedState == 1) return "WEB";
  return "OFF";
}

void applyLedOutput(bool ledOn) {
  digitalWrite(LED_PIN, ledOn ? HIGH : LOW);
  currentLedOn = ledOn;
}

void reportLedStateIfChanged(bool ledOn, bool danger) {
  if (!Firebase.ready() || WiFi.status() != WL_CONNECTED) return;

  int ledState = ledOn ? 1 : 0;
  String source = getLedSource(danger, ledOn);

  // Chỉ gửi riêng khi trạng thái thay đổi để web cập nhật nhanh hơn,
  // tránh phải chờ chu kỳ gửi toàn bộ sensor 5 giây.
  if (ledState != lastReportedLedState || source != lastReportedLedSource) {
    lastReportedLedState = ledState;
    lastReportedLedSource = source;

    Firebase.setInt(fbdoData, "/HeThongGiamSat/trang_thai_den", ledState);
    Firebase.setString(fbdoData, "/HeThongGiamSat/nguon_den", source);
    Firebase.setInt(fbdoData, "/HeThongGiamSat/lenh_den_web", webLedState);
  }
}

void handleWebCommandLatency(FirebaseJson &cmdJson) {
  if (!Firebase.ready() || WiFi.status() != WL_CONNECTED) return;

  uint32_t commandId = (uint32_t)getJsonInt(cmdJson, "id", 0);
  if (commandId == 0) return;

  // Tránh xử lý lại cùng một lệnh do stream có thể gọi lại dữ liệu cũ
  if (commandId == lastCommandRequestId) return;
  lastCommandRequestId = commandId;

  String device = getJsonString(cmdJson, "device", "");
  String action = getJsonString(cmdJson, "action", "");
  String buttonKey = getJsonString(cmdJson, "button_key", "");
  String buttonLabel = getJsonString(cmdJson, "button_label", "");
  int value = getJsonInt(cmdJson, "value", 0);

  device.toUpperCase();
  action.toUpperCase();

  commandWebSendBits = (uint32_t)getJsonInt(cmdJson, "web_command_bits", 0);
  commandEspReceiveBits = jsonToBits(cmdJson);

  bool commandValid = true;

  if (device == "LED") {
    webLedState = value;

    bool ledShouldOn = getLedShouldOn(currentDanger);
    applyLedOutput(ledShouldOn);
    reportLedStateIfChanged(ledShouldOn, currentDanger);

    // executed_state là trạng thái ĐÈN THẬT sau khi ESP32 đã xử lý.
    // Nếu web bấm Tắt nhưng đang cảnh báo nguy hiểm thì executed_state vẫn = 1.
    lastCommandExecutedState = ledShouldOn ? 1 : 0;
  }
  else if (device == "MOTOR") {
    webMotorState = value;

    // Bấm Chạy: chỉ cho chạy nếu không có cảnh báo và không có vật cản gần.
    // Bấm Dừng: motor dừng ngay.
    motorManualStop = (webMotorState == 0);

    if (webMotorState == 1 && !currentDanger && !currentObstacleClose) {
      // Bật driver, xung STEP vẫn được tạo trong vòng loop chính
      digitalWrite(ENABLE_PIN, LOW);
      lastCommandExecutedState = 1;
    } else {
      stopMotorNow();
      lastCommandExecutedState = 0;
    }
  }
  else {
    commandValid = false;
    lastCommandExecutedState = 0;
  }

  lastCommandDevice = device;
  lastCommandAction = action;
  lastCommandValue = value;

  FirebaseJson ack;
  ack.set("id", (int)commandId);
  ack.set("type", "ESP32_COMMAND_ACK");
  ack.set("button_key", buttonKey);
  ack.set("button_label", buttonLabel);
  ack.set("device", device);
  ack.set("action", action);
  ack.set("value", value);
  ack.set("valid", commandValid ? 1 : 0);
  ack.set("executed_state", lastCommandExecutedState);
  ack.set("danger_at_execute", currentDanger ? 1 : 0);
  ack.set("obstacle_at_execute", currentObstacleClose ? 1 : 0);
  ack.set("esp_ack_millis", (int)millis());
  ack.set("web_command_bits_echo", (int)commandWebSendBits);
  ack.set("esp_received_bits", (int)commandEspReceiveBits);
  ack.set("esp_ack_bits", 0);

  updateCalculatedBits(ack, "esp_ack_bits");
  commandEspAckBits = jsonToBits(ack);

  if (Firebase.setJSON(fbdoLatency, "/CommandLatency/ack", ack)) {
    Serial.println();
    Serial.println("========== ACK LENH WEB -> ESP32 =========");
    Serial.print("Command ID: " );
    Serial.println(commandId);
    Serial.print("Nut dieu khien: " );
    Serial.println(buttonLabel);
    Serial.print("Thiet bi: " );
    Serial.println(device);
    Serial.print("Lenh: " );
    Serial.println(action);
    Serial.print("Trang thai thuc hien: " );
    Serial.println(lastCommandExecutedState);
    Serial.print("So bit web gui lenh: " );
    Serial.print(commandWebSendBits);
    Serial.println(" bit");
    Serial.print("So bit ESP32 nhan lenh: " );
    Serial.print(commandEspReceiveBits);
    Serial.println(" bit");
    Serial.print("So bit ESP32 phan hoi ACK: " );
    Serial.print(commandEspAckBits);
    Serial.println(" bit");
    Serial.println("=========================================");
  } else {
    Serial.print("Khong gui duoc ACK lenh dieu khien. Loi: " );
    Serial.println(fbdoLatency.errorReason());
  }
}



void pollLegacyControlState() {
  if (!Firebase.ready() || WiFi.status() != WL_CONNECTED) return;

  unsigned long now = millis();
  if (now - previousLegacyControlPollMillis < legacyControlPollInterval) return;
  previousLegacyControlPollMillis = now;

  // Đọc trực tiếp /nut_nhan_motor để tránh trường hợp Firebase Stream bị hụt lệnh.
  // Đây là đường dẫn nút motor gốc trên web: 1 = quay, 0 = dừng.
  if (Firebase.getInt(fbdoCommand, "/nut_nhan_motor")) {
    int motorValue = fbdoCommand.intData();
    if (motorValue != webMotorState) {
      webMotorState = motorValue;
      motorManualStop = (webMotorState == 0);
      Serial.print("[POLL] Lenh MOTOR tu /nut_nhan_motor = ");
      Serial.println(webMotorState);

      if (webMotorState == 0) {
        stopMotorNow();  // dừng ngay lập tức khi web bấm Dừng
      }
    }
  }

  // Đọc trực tiếp /nut_nhan_led để đồng bộ nút đèn gốc.
  if (Firebase.getInt(fbdoCommand, "/nut_nhan_led")) {
    int ledValue = fbdoCommand.intData();
    if (ledValue != webLedState) {
      webLedState = ledValue;
      Serial.print("[POLL] Lenh LED tu /nut_nhan_led = ");
      Serial.println(webLedState);

      bool ledShouldOn = getLedShouldOn(currentDanger);
      applyLedOutput(ledShouldOn);
      reportLedStateIfChanged(ledShouldOn, currentDanger);
    }
  }
}

void pollWebCommandRequest() {
  if (!Firebase.ready() || WiFi.status() != WL_CONNECTED) return;

  unsigned long now = millis();
  if (now - previousCommandPollMillis < commandPollInterval) return;
  previousCommandPollMillis = now;

  // Đọc trực tiếp gói lệnh mới nhất do web gửi xuống.
  // handleWebCommandLatency() có kiểm tra ID nên sẽ không xử lý lặp cùng một lệnh.
  if (Firebase.getJSON(fbdoLatency, "/CommandLatency/request")) {
    FirebaseJson &cmdJson = fbdoLatency.jsonObject();
    handleWebCommandLatency(cmdJson);
  }
}

void pollControlCommandLatest() {
  if (!Firebase.ready() || WiFi.status() != WL_CONNECTED) return;

  // Đường dẫn này có ID riêng nên mỗi lần bấm nút đều là một lệnh mới,
  // không phụ thuộc vào việc giá trị motor đang là 0 hay 1.
  if (Firebase.getJSON(fbdoControl, "/ControlCommand/latest")) {
    FirebaseJson &cmdJson = fbdoControl.jsonObject();
    handleWebCommandLatency(cmdJson);
  }
}

void sendLatencyPacket() {
  if (!Firebase.ready() || WiFi.status() != WL_CONNECTED) return;
  if (latencyWaitingAck) return;

  latencyPacketId++;
  latencySendMillis = millis();

  FirebaseJson packet;
  packet.set("id", (int)latencyPacketId);
  packet.set("type", "ESP32_TO_WEB_LATENCY_TEST");
  packet.set("esp_send_millis", (int)latencySendMillis);
  packet.set("esp_payload_bits", 0);

  updateCalculatedBits(packet, "esp_payload_bits");
  espSendBits = jsonToBits(packet);

  if (Firebase.setJSON(fbdoLatency, "/LatencyTest/esp_to_web/request", packet)) {
    latencyWaitingAck = true;

    Serial.println();
    Serial.println("========== GUI GOI DO DO TRE ==========");
    Serial.print("ESP32 da gui packet ID: ");
    Serial.println(latencyPacketId);
    Serial.print("So bit ESP32 gui len Firebase: ");
    Serial.print(espSendBits);
    Serial.println(" bit");
    Serial.println("Dang cho web nhan va phan hoi ACK...");
  } else {
    Serial.print("Khong gui duoc goi latency. Loi: ");
    Serial.println(fbdoLatency.errorReason());
  }
}

void checkLatencyAck() {
  if (!latencyWaitingAck) return;
  if (!Firebase.ready() || WiFi.status() != WL_CONNECTED) return;

  unsigned long now = millis();

  if (now - previousLatencyPollMillis < latencyPollInterval) return;
  previousLatencyPollMillis = now;

  if (now - latencySendMillis > latencyTimeout) {
    latencyWaitingAck = false;
    Serial.println("Qua thoi gian cho ACK, bo qua lan do nay.");
    return;
  }

  if (Firebase.getJSON(fbdoLatency, "/LatencyTest/esp_to_web/ack")) {
    FirebaseJson &ackJson = fbdoLatency.jsonObject();
    FirebaseJsonData result;

    ackJson.get(result, "id");
    if (!result.success) return;

    uint32_t ackId = result.to<int>();

    // Chỉ xử lý ACK đúng với gói đang chờ và chưa xử lý trước đó
    if (ackId != latencyPacketId || ackId == lastAckPacketId) return;

    lastAckPacketId = ackId;
    latencyWaitingAck = false;

    unsigned long receiveAckMillis = millis();
    lastLatencyRTT = receiveAckMillis - latencySendMillis;
    lastLatencyOneWay = lastLatencyRTT / 2.0;

    webReceiveBits = getJsonInt(ackJson, "web_received_bits", 0);
    webAckBits = getJsonInt(ackJson, "web_ack_bits", 0);
    espAckReceiveBits = jsonToBits(ackJson);

    latencySampleCount++;
    latencyOneWaySum += lastLatencyOneWay;
    latencyOneWayAverage = latencyOneWaySum / latencySampleCount;

    // Gửi kết quả đo lên Firebase để web hiển thị lại
    FirebaseJson resultJson;
    resultJson.set("id", (int)latencyPacketId);
    resultJson.set("rtt_ms", (int)lastLatencyRTT);
    resultJson.set("one_way_ms", lastLatencyOneWay);
    resultJson.set("average_one_way_ms", latencyOneWayAverage);
    resultJson.set("sample_count", latencySampleCount);
    resultJson.set("esp_send_bits", (int)espSendBits);
    resultJson.set("web_receive_bits", (int)webReceiveBits);
    resultJson.set("web_ack_bits", (int)webAckBits);
    resultJson.set("esp_ack_receive_bits", (int)espAckReceiveBits);

    Firebase.setJSON(fbdoLatency, "/LatencyTest/esp_to_web/result", resultJson);
  }
}

void initFirebase() {
  config.database_url = FIREBASE_HOST;
  config.signer.tokens.legacy_token = FIREBASE_AUTH;

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

  if (!Firebase.beginStream(firebaseData, path)) {
    Serial.println("Loi Stream: " + firebaseData.errorReason());
    fbStatusStr = "STREAM ERROR";
  } else {
    Serial.println("Ket noi Firebase va san sang nhan lenh!");
    fbStatusStr = "CONNECTED";
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(LED_PIN, OUTPUT);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(ENABLE_PIN, OUTPUT);
  pinMode(STEP_PIN, OUTPUT);
  pinMode(DIR_PIN, OUTPUT);

  // Trạng thái ban đầu: motor DỪNG
  // Với A4988/DRV8825: ENABLE LOW = bật driver, ENABLE HIGH = tắt driver
  digitalWrite(ENABLE_PIN, HIGH);
  digitalWrite(DIR_PIN, HIGH);
  initMotorPWM();
  stopMotorNow();
  digitalWrite(LED_PIN, LOW);

  dht.begin();

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    for (;;);
  }

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 10);
  display.println("HE THONG DIEU KHIEN");
  display.println("Connecting WiFi...");
  display.display();

#if ENABLE_CLOUD
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  int counter = 0;

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");

    display.clearDisplay();
    display.setCursor(0, 10);
    display.println("Connecting WiFi");
    for (int i = 0; i < counter % 4; i++) display.print(".");
    display.display();
    counter++;
  }

  wifiStatusStr = "CONNECTED";
  Serial.println("\nWiFi Connected!");

  initFirebase();
#else
  wifiStatusStr = "LOCAL";
  fbStatusStr = "OFF";
  Serial.println("Local demo: m=run request, s=stop, l=LED on, o=LED off");
#endif
}

void loop() {
#if ENABLE_CLOUD
  // 1. ĐỌC LỆNH TỪ WEB QUA FIREBASE STREAM
  if (Firebase.ready() && Firebase.readStream(firebaseData)) {
    if (firebaseData.streamTimeout()) {
      Serial.println("Stream timeout...");
    }
    else if (firebaseData.streamAvailable()) {
      String dataPath = firebaseData.dataPath();

      if (dataPath == "/nut_nhan_led") {
        webLedState = firebaseData.intData();
        Serial.print("Lenh LED tu web: ");
        Serial.println(webLedState);

        bool ledShouldOn = getLedShouldOn(currentDanger);
        applyLedOutput(ledShouldOn);
        reportLedStateIfChanged(ledShouldOn, currentDanger);
      }

      if (dataPath == "/nut_nhan_motor") {
        webMotorState = firebaseData.intData();
        motorManualStop = (webMotorState == 0);
        Serial.print("Lenh MOTOR tu web: ");
        Serial.println(webMotorState);
        if (webMotorState == 0) {
          stopMotorNow();  // dừng ngay khi bắt được lệnh Dừng từ stream
        }
      }

      // Lệnh điều khiển có đo độ trễ: Web -> ESP32 -> Web
      // Bắt cả trường hợp stream trả về đúng path hoặc path con của object.
      if (dataPath == "/CommandLatency/request" || dataPath.startsWith("/CommandLatency/request/")) {
        if (Firebase.getJSON(fbdoLatency, "/CommandLatency/request")) {
          FirebaseJson &cmdJson = fbdoLatency.jsonObject();
          handleWebCommandLatency(cmdJson);
        }
      }

      // Đường dẫn lệnh ổn định hơn cho 4 nút điều khiển.
      if (dataPath == "/ControlCommand/latest" || dataPath.startsWith("/ControlCommand/latest/")) {
        if (Firebase.getJSON(fbdoControl, "/ControlCommand/latest")) {
          FirebaseJson &cmdJson = fbdoControl.jsonObject();
          handleWebCommandLatency(cmdJson);
        }
      }
    }
  }

  // Đọc dự phòng gói lệnh có ID riêng từ web.
  // Đây là phần quan trọng giúp bấm Quay/Dừng không bị lúc nhận lúc không.
  pollControlCommandLatest();

  // Đọc dự phòng đường dẫn nút gốc /nut_nhan_motor và /nut_nhan_led.
  // Phần này làm cho nút Quay/Dừng hoạt động ổn định hơn, kể cả khi Stream bị hụt.
  pollLegacyControlState();

  // Đọc dự phòng lệnh điều khiển có đo độ trễ từ web.
  pollWebCommandRequest();

  if (WiFi.status() == WL_CONNECTED) {
    wifiStatusStr = "OK";
  } else {
    wifiStatusStr = "LOST!";
  }

#else
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'm') webMotorState = 1;
    if (c == 's') webMotorState = 0;
    if (c == 'l') webLedState = 1;
    if (c == 'o') webLedState = 0;
  }
#endif

  // 2. ĐỌC CẢM BIẾN
  float temp = dht.readTemperature();
  int gasADC = analogRead(GAS_AOUT);

  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 30000);
  float distance = duration * 0.0343 / 2.0;

  // Nếu DHT lỗi đọc ra NaN thì không cho nhiệt độ làm sai logic cảnh báo
  bool tempDanger = (!isnan(temp) && temp > 50.0);
  bool gasDanger = (gasADC > 1800);
  bool danger = (tempDanger || gasDanger);

  /*
    LOGIC MOTOR:
    - Nếu khoảng cách < 60 cm  => có vật cản gần, motor phải dừng.
    - Nếu web bấm Chạy        => motor chỉ quay khi không có vật cản gần và không có cảnh báo gas/nhiệt độ.
    - Nếu web bấm Dừng        => motor dừng ngay.
    - Có nguy hiểm nhiệt độ/gas => motor dừng để an toàn.
  */
  bool objectClose = (distance > 0 && distance < MOTOR_STOP_DISTANCE_CM);

  bool motorRunning = (webMotorState == 1) && !objectClose && !danger;
  currentDanger = danger;
  currentMotorRunning = motorRunning;
  currentObstacleClose = objectClose;

  // 3. ĐIỀU KHIỂN ĐÈN LED
  // Đèn sáng nếu web bật HOẶC ESP32 phát hiện điều kiện cảnh báo.
  // Trạng thái thật của đèn được lưu vào currentLedOn và gửi lên Firebase
  // để web hiển thị đúng với phần cứng.
  bool ledShouldOn = getLedShouldOn(danger);
  applyLedOutput(ledShouldOn);
  #if ENABLE_CLOUD
  reportLedStateIfChanged(ledShouldOn, danger);
  #endif

  // 4. ĐIỀU KHIỂN MOTOR
  // Không dùng delay(120) nữa vì làm động cơ quay rất chậm.
  // Motor được tạo xung STEP bằng PWM phần cứng nên quay đều hơn.
  applyMotorOutput(motorRunning);

  #if ENABLE_CLOUD
  // 5. GỬI DỮ LIỆU SENSOR & TRẠNG THÁI LÊN FIREBASE MỖI 5 GIÂY
  unsigned long currentMillis = millis();

  if (currentMillis - previousFirebaseMillis >= firebaseInterval) {
    previousFirebaseMillis = currentMillis;

    fbStatusStr = "SENDING..";
    Serial.println(">> Dang dong goi gui len Firebase...");

    FirebaseJson json;
    json.set("nhiet_do", isnan(temp) ? 0 : temp);
    json.set("khi_gas", gasADC);
    json.set("khoang_cach", distance);
    json.set("vat_can_gan", objectClose ? 1 : 0);
    json.set("so_buoc_quay", stepCount);
    json.set("canh_bao_nguy_hiem", danger ? 1 : 0);
    json.set("trang_thai_motor", motorRunning ? 1 : 0);
    json.set("trang_thai_den", currentLedOn ? 1 : 0);
    json.set("lenh_den_web", webLedState);
    json.set("nguon_den", getLedSource(danger, currentLedOn));

    if (Firebase.setJSON(fbdoData, "/HeThongGiamSat", json)) {
      Serial.println(">> Da gui len Firebase THANH CONG!");
      fbStatusStr = "SUCCESS";
    } else {
      Serial.print(">> That bai! Loi: ");
      Serial.println(fbdoData.errorReason());
      fbStatusStr = "FAILED";
    }
  }

  // 6. GỬI GÓI ĐO ĐỘ TRỄ ESP32 -> WEB -> ESP32 MỖI 10 GIÂY
  if (currentMillis - previousLatencyMillis >= latencyInterval) {
    previousLatencyMillis = currentMillis;
    sendLatencyPacket();
  }

  // 7. KIỂM TRA WEB ĐÃ PHẢN HỒI ACK CHƯA
  checkLatencyAck();
  #endif

  // 8. HIỂN THỊ OLED
  display.clearDisplay();
  display.setCursor(0, 0);

  display.printf("WiFi:%s | FB:%s\n", wifiStatusStr.c_str(), fbStatusStr.c_str());
  display.println("---------------------");

  if (isnan(temp)) {
    display.println("Nhiet do: LOI");
  } else {
    display.printf("Nhiet do: %.1f C\n", temp);
  }

  display.printf("Gas: %d\n", gasADC);
  display.printf("Dist: %.1f cm\n", distance);
  display.printf("Gan<60: %s\n", objectClose ? "CO" : "KHONG");
  display.printf("Canh bao: %s\n", danger ? "NGUY HIEM!" : "AN TOAN");
  display.printf("Motor: %s\n", motorRunning ? "QUAY" : "DUNG");
  display.printf("Den: %s\n", currentLedOn ? "SANG" : "TAT");
  display.printf("Latency: %.1fms\n", lastLatencyOneWay);
  display.printf("ESP bits:%lu\n", (unsigned long)espSendBits);
  display.printf("Cmd:%s %d\n", lastCommandDevice.c_str(), lastCommandExecutedState);
  display.display();

  if (fbStatusStr == "SUCCESS" || fbStatusStr == "FAILED") {
    delay(500);
    fbStatusStr = "OK";
  }

  delay(1);
}