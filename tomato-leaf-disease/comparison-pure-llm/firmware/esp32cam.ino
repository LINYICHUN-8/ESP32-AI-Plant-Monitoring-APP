/*
 * 番茄葉病害辨識系統 - ESP32-CAM 韌體（組員2）
 * 板子：AI-Thinker ESP32-CAM (OV2640)
 * Arduino IDE：開發板選 "AI Thinker ESP32-CAM"
 *
 * 功能：
 *   1. ESP32 自己開 Wi-Fi 熱點（現場沒有網路也能用）
 *   2. HTTP 伺服器
 *        GET /            測試網頁（用瀏覽器就能看照片）
 *        GET /capture     拍一張新照片，回傳 JPEG（?flash=1 開閃光燈）
 *        GET /status      回傳 JSON 狀態（測試 30 分鐘穩定度用）
 */
#include <WiFi.h>
#include <WebServer.h>
#include "esp_camera.h"

// ---------- 可調整參數 ----------
const char *AP_SSID = "TomatoCam";
const char *AP_PASS = "tomato1234";   // WPA2 至少 8 碼
const int   AP_CHANNEL = 6;           // 現場干擾嚴重時改 1 或 11
const int   MAX_CAPTURE_FAILS = 3;    // 連續失敗幾次就重開機

// ---------- AI-Thinker 腳位 ----------
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22
#define FLASH_LED_PIN      4

WebServer server(80);
uint32_t shotCount = 0;
uint32_t failCount = 0;
int consecutiveFails = 0;

bool initCamera() {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  if (psramFound()) {
    // VGA 640x480：裁成正方形後是 480x480，仍大於模型需要的 224x224
    config.frame_size   = FRAMESIZE_VGA;
    config.jpeg_quality = 10;               // 數字越小畫質越好
    config.fb_count     = 2;
    config.fb_location  = CAMERA_FB_IN_PSRAM;
    config.grab_mode    = CAMERA_GRAB_LATEST;
  } else {
    config.frame_size   = FRAMESIZE_CIF;    // 400x296
    config.jpeg_quality = 12;
    config.fb_count     = 1;
    config.fb_location  = CAMERA_FB_IN_DRAM;
    config.grab_mode    = CAMERA_GRAB_WHEN_EMPTY;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed: 0x%x\n", err);
    return false;
  }

  sensor_t *s = esp_camera_sensor_get();
  s->set_whitebal(s, 1);       // 自動白平衡：病斑顏色很重要
  s->set_awb_gain(s, 1);
  s->set_exposure_ctrl(s, 1);  // 自動曝光
  s->set_gain_ctrl(s, 1);
  s->set_vflip(s, 0);          // 畫面顛倒時改 1
  s->set_hmirror(s, 0);
  return true;
}

// 丟掉緩衝區裡的舊畫面，確保拿到「現在」的葉子
camera_fb_t *grabFreshFrame() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (fb) esp_camera_fb_return(fb);
  return esp_camera_fb_get();
}

void handleCapture() {
  bool useFlash = server.arg("flash") == "1";
  if (useFlash) {
    digitalWrite(FLASH_LED_PIN, HIGH);
    delay(250);                 // 讓自動曝光跟上
  }
  uint32_t t0 = millis();
  camera_fb_t *fb = grabFreshFrame();
  if (useFlash) digitalWrite(FLASH_LED_PIN, LOW);

  if (!fb) {
    failCount++;
    consecutiveFails++;
    server.send(503, "text/plain", "capture failed");
    Serial.println("Capture failed");
    if (consecutiveFails >= MAX_CAPTURE_FAILS) {
      delay(200);
      ESP.restart();            // 相機卡住時自動復原
    }
    return;
  }
  consecutiveFails = 0;
  shotCount++;

  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(fb->len);
  server.send(200, "image/jpeg", "");
  server.client().write(fb->buf, fb->len);
  Serial.printf("Shot #%u  %u bytes  %lu ms\n", shotCount, fb->len, millis() - t0);
  esp_camera_fb_return(fb);
}

void handleStatus() {
  char json[200];
  snprintf(json, sizeof(json),
           "{\"uptime_s\":%lu,\"shots\":%u,\"fails\":%u,\"free_heap\":%u,\"clients\":%d}",
           millis() / 1000, shotCount, failCount, ESP.getFreeHeap(),
           WiFi.softAPgetStationNum());
  server.send(200, "application/json", json);
}

void handleRoot() {
  server.send(200, "text/html; charset=utf-8",
              "<!doctype html><meta charset=utf-8><title>TomatoCam</title>"
              "<h3>TomatoCam</h3><img id=p src=/capture width=320><br>"
              "<button onclick=\"p.src='/capture?t='+Date.now()\">拍照</button> "
              "<a href=/status>status</a>");
}

void setup() {
  Serial.begin(115200);
  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, LOW);

  if (!initCamera()) {
    delay(3000);
    ESP.restart();
  }

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL);
  WiFi.setSleep(false);         // 關省電模式，降低延遲
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());   // 預設 192.168.4.1

  server.on("/", handleRoot);
  server.on("/capture", HTTP_GET, handleCapture);
  server.on("/status", HTTP_GET, handleStatus);
  server.begin();
}

void loop() {
  server.handleClient();
  delay(2);
}
