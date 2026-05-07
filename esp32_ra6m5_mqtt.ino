/*
 * ESP32 - Nhận dữ liệu UART từ RA6M5 và publish lên MQTT
 * 
 * Định dạng UART nhận vào: (iaq:1.00,tvoc:0.039,etoh:0.021,eco2:400)
 * JSON publish lên MQTT:   {"iaq":1.00,"tvoc":0.039,"etoh":0.021,"eco2":400}
 * 
 * Thư viện cần cài (Arduino Library Manager):
 *   - PubSubClient by Nick O'Leary
 *   - ArduinoJson by Benoit Blanchon
 * 
 * Kết nối phần cứng:
 *   RA6M5 TX  --> ESP32 GPIO16 (RX2)
 *   RA6M5 RX  --> ESP32 GPIO17 (TX2)  [tuỳ chọn, nếu cần gửi ngược]
 *   GND       --> GND chung
 *   Lưu ý: RA6M5 dùng 3.3V, ESP32 cũng 3.3V → kết nối trực tiếp được
 */

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

// ==================== CẤU HÌNH WiFi ====================
const char* WIFI_SSID     = "123";       // <<< ĐỔI THÀNH SSID CỦA BẠN
const char* WIFI_PASSWORD = "1234567890";   // <<< ĐỔI THÀNH MẬT KHẨU WiFi

// ==================== CẤU HÌNH MQTT ====================
// Phải khớp với LTHTN.py
const char* MQTT_BROKER   = "mqtt-dashboard.com";
const int   MQTT_PORT     = 1883;
const char* MQTT_TOPIC    = "ra6m5/sensor/data";
const char* MQTT_CLIENT_ID = "ESP32_RA6M5_Client";

// ==================== CẤU HÌNH UART ====================
// UART2 của ESP32: RX=GPIO16, TX=GPIO17
#define UART_RX_PIN 16
#define UART_TX_PIN 17
#define UART_BAUD   115200  // Phải khớp với cấu hình UART của RA6M5 (new_thread1_entry.c dùng g_uart3)

// ==================== BIẾN TOÀN CỤC ====================
WiFiClient   espClient;
PubSubClient mqttClient(espClient);

String uartBuffer = "";  // Buffer tích lũy ký tự từ UART

unsigned long lastReconnectAttempt = 0;

// ==================== HÀM KẾT NỐI WiFi ====================
void connectWiFi() {
    Serial.println("\n[WiFi] Đang kết nối tới: " + String(WIFI_SSID));
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    int attempt = 0;
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
        attempt++;
        if (attempt > 30) {
            Serial.println("\n[WiFi] Kết nối thất bại! Khởi động lại...");
            ESP.restart();
        }
    }

    Serial.println("\n[WiFi] Đã kết nối!");
    Serial.println("[WiFi] IP: " + WiFi.localIP().toString());
}

// ==================== HÀM KẾT NỐI MQTT ====================
bool connectMQTT() {
    Serial.print("[MQTT] Đang kết nối tới broker: ");
    Serial.println(MQTT_BROKER);

    if (mqttClient.connect(MQTT_CLIENT_ID)) {
        Serial.println("[MQTT] Đã kết nối!");
        return true;
    } else {
        Serial.print("[MQTT] Thất bại, mã lỗi: ");
        Serial.println(mqttClient.state());
        return false;
    }
}

// ==================== PARSE & PUBLISH ====================
/*
 * Hàm phân tích chuỗi có dạng: (iaq:1.00,tvoc:0.039,etoh:0.021,eco2:400)
 * Trả về true nếu parse thành công và publish được lên MQTT
 */
bool parseAndPublish(String raw) {
    // Kiểm tra định dạng bắt đầu bằng '(' và kết thúc bằng ')'
    raw.trim();
    if (!raw.startsWith("(") || !raw.endsWith(")")) {
        return false;
    }

    // Bỏ dấu ngoặc
    String content = raw.substring(1, raw.length() - 1);
    // content = "iaq:1.00,tvoc:0.039,etoh:0.021,eco2:400"

    float iaq = NAN, tvoc = NAN, etoh = NAN, eco2 = NAN;

    // Tách từng cặp key:value theo dấu phẩy
    int start = 0;
    while (start < (int)content.length()) {
        int commaIdx = content.indexOf(',', start);
        String token = (commaIdx == -1)
                       ? content.substring(start)
                       : content.substring(start, commaIdx);

        int colonIdx = token.indexOf(':');
        if (colonIdx != -1) {
            String key   = token.substring(0, colonIdx);
            String value = token.substring(colonIdx + 1);
            key.trim();
            value.trim();

            if      (key == "iaq")  iaq  = value.toFloat();
            else if (key == "tvoc") tvoc = value.toFloat();
            else if (key == "etoh") etoh = value.toFloat();
            else if (key == "eco2") eco2 = value.toFloat();
        }

        if (commaIdx == -1) break;
        start = commaIdx + 1;
    }

    // Kiểm tra đủ 4 trường
    if (isnan(iaq) || isnan(tvoc) || isnan(etoh) || isnan(eco2)) {
        Serial.println("[PARSE] Thiếu trường dữ liệu!");
        return false;
    }

    // Tạo JSON payload
    StaticJsonDocument<128> doc;
    doc["iaq"]  = serialized(String(iaq,  2));   // 2 chữ số thập phân
    doc["tvoc"] = serialized(String(tvoc, 3));   // 3 chữ số thập phân
    doc["etoh"] = serialized(String(etoh, 3));
    doc["eco2"] = (int)eco2;                     // eco2 là số nguyên

    char payload[128];
    serializeJson(doc, payload);

    Serial.print("[MQTT] Publish: ");
    Serial.println(payload);

    bool ok = mqttClient.publish(MQTT_TOPIC, payload, /*retained=*/false);
    if (!ok) {
        Serial.println("[MQTT] Publish thất bại!");
    }
    return ok;
}

// ==================== SETUP ====================
void setup() {
    // Serial monitor debug
    Serial.begin(115200);
    delay(200);

    // UART2 nhận từ RA6M5
    Serial2.begin(UART_BAUD, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);
    Serial.println("[UART2] Khởi động thành công, đang lắng nghe RA6M5...");

    // Kết nối WiFi
    connectWiFi();

    // Cấu hình MQTT
    mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
    mqttClient.setKeepAlive(60);

    // Kết nối MQTT lần đầu
    connectMQTT();
}

// ==================== LOOP ====================
void loop() {
    // --- Duy trì kết nối MQTT ---
    if (!mqttClient.connected()) {
        unsigned long now = millis();
        if (now - lastReconnectAttempt > 5000) {  // Thử lại mỗi 5 giây
            lastReconnectAttempt = now;
            if (connectMQTT()) {
                lastReconnectAttempt = 0;
            }
        }
    } else {
        mqttClient.loop();  // Xử lý heartbeat MQTT
    }

    // --- Đọc dữ liệu UART từ RA6M5 ---
    while (Serial2.available()) {
        char c = (char)Serial2.read();

        if (c == '(') {
            // Bắt đầu frame mới, reset buffer
            uartBuffer = "(";
        } else if (c == ')') {
            // Kết thúc frame, xử lý
            uartBuffer += ')';
            Serial.print("[UART] Nhận: ");
            Serial.println(uartBuffer);
            parseAndPublish(uartBuffer);
            uartBuffer = "";
        } else if (uartBuffer.length() > 0) {
            // Đang trong frame, tích lũy ký tự
            uartBuffer += c;

            // Chống tràn buffer (frame hợp lệ không quá 64 ký tự)
            if (uartBuffer.length() > 64) {
                Serial.println("[UART] Buffer overflow, reset.");
                uartBuffer = "";
            }
        }
    }
}
