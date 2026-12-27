/*
 * ============================================================
 *  番茄葉病害辨識：組員 2 ESP32-CAM 程式（Grafcet / datapath 寫法）
 * ============================================================
 *  對應架構圖（方塊和步驟編號和架構圖一致）
 *
 *  圖 5  IDEF0 A2 擷取並提供影像
 *    A21 初始化相機與熱點 → init_camera()、start_ap()、start_http()
 *    A22 定時拍照         → X21 等待、X22 拍照
 *    A23 更新最新照片     → X23 update_latest()
 *    A24 回覆 HTTP        → latest_handler()（並行支線）
 *
 *  圖 9  Grafcet2
 *    X20  init_camera(); start_ap(); start_http()
 *           init_fail → X2E          cam_ok · ap_ok → X21
 *    X21  等待
 *           tick_5s → X22
 *    X22  fb = esp_camera_fb_get()
 *           fb_fail → X21（計數）    fb_ok → X23
 *    X23  更新最新照片；frame_id++
 *           stored → X21
 *    X2E  閃燈、印錯誤
 *    並行支線（A24）：收到請求 → 回最新照片（還沒有照片時回 503）→ 回到等待
 *
 *  圖 7  Grafcet0：X0 上電 = setup()；X1 Grafcet2 = loop() 一直循環
 *
 *  介面契約（組員 2 → 組員 3）
 *    熱點：PlantCam / plant1234
 *    GET http://192.168.4.1/latest
 *    200 image/jpeg，640×480，header X-Frame-Id；第一張拍好前回 503；逾時 5 秒
 *
 *  測試用網址
 *    /          測試網頁：看照片、連續預覽、下載測試照（檔名會加類別）
 *    /capture   立刻拍一張並回傳
 *    /status    狀態 JSON：frame_id、失敗次數、開機秒數、剩餘記憶體
 *
 *  腳位表（AI-Thinker ESP32-CAM + OV2640）
 *    訊號    GPIO        訊號    GPIO
 *    PWDN    32          Y9      35
 *    RESET   -1（沒接）  Y8      34
 *    XCLK    0           Y7      39
 *    SIOD    26          Y6      36
 *    SIOC    27          Y5      21
 *    VSYNC   25          Y4      19
 *    HREF    23          Y3      18
 *    PCLK    22          Y2      5
 *    紅色 LED 33（低電位亮，X2E 閃燈用）
 *
 *  Arduino IDE：開發板選 AI Thinker ESP32-CAM，用 ESP32-CAM-MB 底板燒錄
 * ============================================================
 */

#include <WiFi.h>             // Wi-Fi 熱點
#include "esp_camera.h"       // ESP32 攝影機
#include "esp_http_server.h"  // HTTP 伺服器

// ===== 熱點（介面契約，改了要通知組員 3）=====
const char* AP_SSID = "PlantCam";
const char* AP_PASSWORD = "plant1234";  // 至少 8 個字元，否則熱點開不起來

// ===== 拍照設定 =====
// 架構圖寫 tick_10s，這裡用 5 秒，原因：
//   App 每 5 秒抓一次，同一個 frame_id 連續 3 次就顯示「相機沒有更新」。
//   相機 10 秒一張：App 有機會在同一張的 10 秒內剛好抓到 3 次 → 誤報。
//   相機 5 秒一張：要相機真的停了，才會連續 3 次一樣。
const uint32_t CAPTURE_INTERVAL_MS = 5000;  // 團隊決定用 10 秒就改成 10000
const int JPEG_QUALITY = 12;                // 0~63，數字越小畫質越好、檔案越大
const size_t PHOTO_BUF_SIZE = 128 * 1024;   // 最新照片的空間（640×480 JPEG 約 20~80 KB）

// ===== AI-Thinker ESP32-CAM 腳位（見上方腳位表）=====
#define PWDN_GPIO_NUM 32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 0
#define SIOD_GPIO_NUM 26
#define SIOC_GPIO_NUM 27
#define Y9_GPIO_NUM 35
#define Y8_GPIO_NUM 34
#define Y7_GPIO_NUM 39
#define Y6_GPIO_NUM 36
#define Y5_GPIO_NUM 21
#define Y4_GPIO_NUM 19
#define Y3_GPIO_NUM 18
#define Y2_GPIO_NUM 5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM 23
#define PCLK_GPIO_NUM 22
#define LED_GPIO_NUM 33  // 背面紅色小燈，低電位亮

// ============================================================
//  Grafcet2 步驟（編號和圖 9 一致，同一時間只有一個是 true）
// ============================================================
bool X20 = true;   // 初始步驟：初始化相機、熱點、HTTP
bool X21 = false;  // 等待
bool X22 = false;  // 拍照
bool X23 = false;  // 更新最新照片
bool X2E = false;  // 初始化失敗：閃燈、印錯誤

// ============================================================
//  轉移條件（名稱和圖 9 一致，由 datapath 算出來）
// ============================================================
bool cam_ok = false;     // 相機啟動成功
bool ap_ok = false;      // 熱點和網頁伺服器都開好
bool init_fail = false;  // 初始化有任何一項失敗
bool tick_5s = false;    // 拍照時間到（或網頁要求立刻拍）
bool fb_ok = false;      // 拍到一張完整的 JPEG
bool fb_fail = false;    // 沒拍到
bool stored = false;     // 已更新最新照片

// ============================================================
//  datapath 用到的資料
// ============================================================
camera_fb_t* fb = NULL;             // X22 拍到的影格，X23 用完歸還
uint32_t lastTickMs = 0;            // 上次開始拍照的時間
volatile uint32_t failCount = 0;    // fb_fail 計數
volatile bool snapRequest = false;  // /capture 要求立刻拍
const char* errorMsg = "";          // X2E 要印的錯誤

// 最新照片：A23 寫、A24 讀，是共享資源，用 mutex 保護（App 不會抓到寫一半的照片）
uint8_t* photoBuf = NULL;
size_t photoLen = 0;               // 0 代表還沒有照片 → /latest 回 503
volatile uint32_t frameId = 0;     // X-Frame-Id，每存一張 +1
uint32_t photoTimeMs = 0;          // 存照片當下的 millis()
SemaphoreHandle_t photoLock = NULL;

httpd_handle_t server = NULL;

// ============================================================
//  A21 初始化相機與熱點
// ============================================================
bool init_camera() {
    if (!psramFound()) {
        errorMsg = "找不到 PSRAM（開發板要選 AI Thinker ESP32-CAM）";
        return false;
    }
    photoBuf = (uint8_t*)ps_malloc(PHOTO_BUF_SIZE);
    photoLock = xSemaphoreCreateMutex();
    if (!photoBuf || !photoLock) {
        errorMsg = "記憶體不足";
        return false;
    }

    camera_config_t config = {};  // 先全部歸零，沒設到的欄位才不會是亂數
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;
    config.pin_d0 = Y2_GPIO_NUM;
    config.pin_d1 = Y3_GPIO_NUM;
    config.pin_d2 = Y4_GPIO_NUM;
    config.pin_d3 = Y5_GPIO_NUM;
    config.pin_d4 = Y6_GPIO_NUM;
    config.pin_d5 = Y7_GPIO_NUM;
    config.pin_d6 = Y8_GPIO_NUM;
    config.pin_d7 = Y9_GPIO_NUM;
    config.pin_xclk = XCLK_GPIO_NUM;
    config.pin_pclk = PCLK_GPIO_NUM;
    config.pin_vsync = VSYNC_GPIO_NUM;
    config.pin_href = HREF_GPIO_NUM;
    config.pin_sccb_sda = SIOD_GPIO_NUM;
    config.pin_sccb_scl = SIOC_GPIO_NUM;
    config.pin_pwdn = PWDN_GPIO_NUM;
    config.pin_reset = RESET_GPIO_NUM;
    config.xclk_freq_hz = 10000000;           // 10MHz（降低可減少條紋）
    config.pixel_format = PIXFORMAT_JPEG;     // OV2640 硬體 JPEG
    config.frame_size = FRAMESIZE_VGA;        // 640×480（介面契約）
    config.jpeg_quality = JPEG_QUALITY;
    config.fb_count = 2;                      // 雙緩衝
    config.fb_location = CAMERA_FB_IN_PSRAM;  // 緩衝放 PSRAM
    config.grab_mode = CAMERA_GRAB_LATEST;    // 永遠保留最新的畫面

    if (esp_camera_init(&config) != ESP_OK) {
        errorMsg = "攝影機啟動失敗，請檢查排線";
        return false;
    }

    // 照片方向固定：上下顛倒就把 vflip 改 1，左右相反就把 hmirror 改 1
    // 定下來之後就不要再改，訓練資料和 App 都依照這個方向
    sensor_t* s = esp_camera_sensor_get();
    s->set_vflip(s, 0);
    s->set_hmirror(s, 0);

    // 暖機：剛開機前幾張的曝光、白平衡還沒調好，丟掉
    for (int i = 0; i < 10; i++) {
        camera_fb_t* f = esp_camera_fb_get();
        if (f) esp_camera_fb_return(f);
    }
    return true;
}

bool start_ap() {
    WiFi.mode(WIFI_AP);
    if (!WiFi.softAP(AP_SSID, AP_PASSWORD)) {  // ESP32 熱點預設 IP 就是 192.168.4.1
        errorMsg = "熱點啟動失敗";
        return false;
    }
    WiFi.setSleep(false);  // 關閉省電模式，傳照片更穩定
    return true;
}

bool start_http();  // 在檔案後面，和 A24 放一起

// ============================================================
//  A23 更新最新照片（只留一張，放在 PSRAM）
// ============================================================
void update_latest() {
    xSemaphoreTake(photoLock, portMAX_DELAY);
    memcpy(photoBuf, fb->buf, fb->len);
    photoLen = fb->len;
    frameId = frameId + 1;
    photoTimeMs = millis();
    xSemaphoreGive(photoLock);

    // 序列埠印出影格大小（第 1 天驗收）
    Serial.printf("[X23] frame_id=%lu  %ux%u  %u bytes  已連線 %d 台\n", (unsigned long)frameId,
                  (unsigned)fb->width, (unsigned)fb->height, (unsigned)fb->len, WiFi.softAPgetStationNum());
}

void print_banner() {
    String ip = WiFi.softAPIP().toString();
    Serial.println("=========================================");
    Serial.printf("  熱點名稱：%s\n", AP_SSID);
    Serial.printf("  熱點密碼：%s\n", AP_PASSWORD);
    Serial.printf("  照片網址：http://%s/latest\n", ip.c_str());
    Serial.printf("  測試網頁：http://%s/\n", ip.c_str());
    Serial.printf("  每 %lu 秒拍一張\n", (unsigned long)(CAPTURE_INTERVAL_MS / 1000));
    Serial.println("=========================================");
}

// ============================================================
//  Grafcet2：轉移
//  先用這一輪開始時的步驟算出所有轉移，再一起更新，
//  這樣同一輪不會連跳兩步，每一步的動作一定先做過一次才判斷它的轉移
// ============================================================
void grafcet2() {
    bool t20_2E = X20 && init_fail;
    bool t20_21 = X20 && cam_ok && ap_ok;
    bool t21_22 = X21 && tick_5s;
    bool t22_21 = X22 && fb_fail;
    bool t22_23 = X22 && fb_ok;
    bool t23_21 = X23 && stored;

    if (t20_2E) { X20 = false; X2E = true; }
    if (t20_21) { X20 = false; X21 = true; }
    if (t21_22) { X21 = false; X22 = true; }
    if (t22_21) { X22 = false; X21 = true; }
    if (t22_23) { X22 = false; X23 = true; }
    if (t23_21) { X23 = false; X21 = true; }
}

// ============================================================
//  Grafcet2：datapath（每個步驟的動作，並算出它的轉移條件）
// ============================================================
void datapath2() {
    if (X20) {  // A21：init_camera(); start_ap(); start_http()
        cam_ok = init_camera();
        ap_ok = cam_ok && start_ap() && start_http();
        init_fail = !(cam_ok && ap_ok);
        lastTickMs = millis() - CAPTURE_INTERVAL_MS;  // 進 X21 後馬上拍第一張
        if (!init_fail) print_banner();
    }

    if (X21) {  // A22：等待
        tick_5s = (millis() - lastTickMs >= CAPTURE_INTERVAL_MS) || snapRequest;
    }

    if (X22) {  // A22：fb = esp_camera_fb_get()
        lastTickMs = millis();
        snapRequest = false;
        camera_fb_t* old = esp_camera_fb_get();  // 緩衝裡可能是舊畫面，丟掉一張
        if (old) esp_camera_fb_return(old);
        fb = esp_camera_fb_get();
        if (fb && fb->len > PHOTO_BUF_SIZE) {  // 太大存不下，當作失敗
            esp_camera_fb_return(fb);
            fb = NULL;
        }
        fb_ok = (fb != NULL);
        fb_fail = !fb_ok;
        if (fb_fail) {
            failCount = failCount + 1;
            Serial.printf("[X22] 拍照失敗，累計 %lu 次\n", (unsigned long)failCount);
        }
    }

    if (X23) {  // A23：更新最新照片；frame_id++
        update_latest();
        esp_camera_fb_return(fb);  // 用完歸還
        fb = NULL;
        stored = true;
    }

    if (X2E) {  // 閃燈、印錯誤（修好後按 RST 重開）
        digitalWrite(LED_GPIO_NUM, (millis() / 300) % 2 ? LOW : HIGH);
        static uint32_t lastPrintMs = 0;
        if (millis() - lastPrintMs >= 2000) {
            lastPrintMs = millis();
            Serial.printf("[X2E] 初始化失敗：%s（修好後按 RST 重開）\n", errorMsg);
        }
    }
}

// ============================================================
//  A24 回覆 HTTP（並行支線）
//  esp_http_server 在自己的工作裡執行，和 Grafcet2 同時跑：
//  收到請求 → 回最新照片（還沒有照片時回 503）→ 回到等待
// ============================================================
esp_err_t sendPhoto(httpd_req_t* req) {
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");  // 叫 iPhone 不要拿快取裡的舊照片

    xSemaphoreTake(photoLock, portMAX_DELAY);
    if (photoLen == 0) {
        xSemaphoreGive(photoLock);
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_sendstr(req, "no photo yet");
    }

    char id[12], age[12];
    snprintf(id, sizeof(id), "%lu", (unsigned long)frameId);
    snprintf(age, sizeof(age), "%lu", (unsigned long)(millis() - photoTimeMs));
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "X-Frame-Id", id);        // 介面契約
    httpd_resp_set_hdr(req, "X-Frame-Age-Ms", age);   // 額外：這張是幾毫秒前拍的
    esp_err_t res = httpd_resp_send(req, (const char*)photoBuf, photoLen);
    xSemaphoreGive(photoLock);
    return res;
}

// GET /latest：給 iPhone
esp_err_t latest_handler(httpd_req_t* req) {
    return sendPhoto(req);
}

// GET /capture：請 Grafcet2 立刻拍一張（tick 提早成立），等新照片存好再回傳
esp_err_t capture_handler(httpd_req_t* req) {
    uint32_t before = frameId;
    snapRequest = true;
    uint32_t start = millis();
    while (frameId == before && millis() - start < 3000) delay(20);

    if (frameId == before) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_sendstr(req, "capture failed");
    }
    return sendPhoto(req);
}

// GET /status：狀態 JSON（連續 30 分鐘測試時看這裡）
esp_err_t status_handler(httpd_req_t* req) {
    xSemaphoreTake(photoLock, portMAX_DELAY);
    uint32_t id = frameId;
    uint32_t ageMs = photoLen ? millis() - photoTimeMs : 0;
    size_t len = photoLen;
    xSemaphoreGive(photoLock);

    char json[300];
    snprintf(json, sizeof(json),
             "{\"frame_id\":%lu,\"age_ms\":%lu,\"size\":%u,\"interval_ms\":%lu,\"fail_count\":%lu,"
             "\"uptime_s\":%lu,\"clients\":%d,\"free_heap\":%lu,\"free_psram\":%lu}",
             (unsigned long)id, (unsigned long)ageMs, (unsigned)len, (unsigned long)CAPTURE_INTERVAL_MS,
             (unsigned long)failCount, (unsigned long)(millis() / 1000), WiFi.softAPgetStationNum(),
             (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getFreePsram());
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

// GET /：測試網頁
static const char INDEX_HTML[] = R"rawliteral(
<!DOCTYPE html>
<html lang="zh-Hant">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>PlantCam 植物拍照器</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
body{background:#111;color:#eee;font-family:Arial,sans-serif;text-align:center;padding:8px}
h1{font-size:20px;padding:6px 0;color:#4caf50}
#info{font-size:13px;color:#aaa;min-height:18px}
img{width:100%;max-width:640px;aspect-ratio:4/3;background:#222;display:block;margin:6px auto;border-radius:6px}
.row{margin:8px 0}
button,select{font-size:15px;padding:8px 12px;margin:3px;border:0;border-radius:6px;background:#333;color:#eee}
button.on{background:#4caf50;color:#111}
.tip{font-size:12px;color:#777;margin-top:10px;line-height:1.7}
</style>
</head>
<body>
<h1>PlantCam 植物拍照器</h1>
<div id="info">連線中…</div>
<img id="photo" alt="">
<div class="row">
<button onclick="snap()">立刻拍一張</button>
<button id="pv" onclick="togglePreview()">連續預覽</button>
</div>
<div class="row">
<select id="cls">
<option>healthy</option>
<option>early_blight</option>
<option>late_blight</option>
</select>
<button onclick="save()">下載這張</button>
</div>
<p class="tip">
iPhone 抓照片：http://192.168.4.1/latest<br>
拍攝方式：一張一片葉子、葉子在畫面中間、白背景、距離約 20 cm<br>
連續預覽用來對準葉子；下載的檔名會加上類別，方便給組員 1 測試
</p>
<script>
var $=function(id){return document.getElementById(id)};
var sleep=function(ms){return new Promise(function(r){setTimeout(r,ms)})};
var shown=-1, url=null, preview=false, busy=false;

// 抓一張照片顯示出來（path 是 /latest 或 /capture）
async function load(path){
  var r=await fetch(path+'?t='+Date.now(),{cache:'no-store'});
  if(!r.ok) throw new Error(r.status);
  var blob=await r.blob();
  shown=+r.headers.get('X-Frame-Id');
  if(url) URL.revokeObjectURL(url);
  url=URL.createObjectURL(blob);
  $('photo').src=url;
}

// 同一時間只抓一張；成功回傳 true
async function show(path){
  if(busy) return false;
  busy=true;
  try{ await load(path); return true; }
  catch(e){ $('info').textContent='拍照失敗，再試一次'; return false; }
  finally{ busy=false; }
}

function snap(){ show('/capture'); }

async function togglePreview(){
  preview=!preview;
  $('pv').className=preview?'on':'';
  $('pv').textContent=preview?'停止預覽':'連續預覽';
  while(preview){
    var ok=await show('/capture');
    await sleep(ok?100:1000);
  }
}

// 下載畫面上這張，檔名例如 healthy_20261205_143012.jpg
function save(){
  if(!url) return;
  var d=new Date(), p=function(n){return String(n).padStart(2,'0')};
  var a=document.createElement('a');
  a.href=url;
  a.download=$('cls').value+'_'+d.getFullYear()+p(d.getMonth()+1)+p(d.getDate())+'_'
            +p(d.getHours())+p(d.getMinutes())+p(d.getSeconds())+'.jpg';
  document.body.appendChild(a); a.click(); a.remove();
}

// 每 2 秒問一次狀態，有新照片就換上去
async function refresh(){
  try{
    var s=await (await fetch('/status',{cache:'no-store'})).json();
    $('info').textContent = s.frame_id
      ? 'frame_id '+s.frame_id+' · '+Math.round(s.age_ms/1000)+' 秒前拍的 · '+Math.round(s.size/1024)+' KB · 失敗 '
        +s.fail_count+' 次 · 已連線 '+s.clients+' 台 · 開機 '+Math.floor(s.uptime_s/60)+' 分鐘'
      : '還沒拍到照片';
    if(s.frame_id && s.frame_id!=shown && !preview) await show('/latest');
  }catch(e){
    $('info').textContent='連不到 ESP32（確認有連上 PlantCam 熱點）';
  }
}
refresh();
setInterval(refresh,2000);
</script>
</body>
</html>
)rawliteral";

esp_err_t index_handler(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_sendstr(req, INDEX_HTML);
}

void addRoute(const char* uri, esp_err_t (*handler)(httpd_req_t*)) {
    httpd_uri_t u = {};  // 先全部歸零
    u.uri = uri;
    u.method = HTTP_GET;
    u.handler = handler;
    httpd_register_uri_handler(server, &u);
}

// A21 的一部分：啟動網頁伺服器（port 80）
bool start_http() {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.stack_size = 8192;
    cfg.lru_purge_enable = true;  // 連線數滿了就踢掉最舊的，長時間跑不會卡住
    if (httpd_start(&server, &cfg) != ESP_OK) {
        errorMsg = "網頁伺服器啟動失敗";
        return false;
    }
    addRoute("/", index_handler);
    addRoute("/latest", latest_handler);
    addRoute("/capture", capture_handler);
    addRoute("/status", status_handler);
    return true;
}

// ============================================================
//  Grafcet0：X0 上電 → X1 啟動 Grafcet2（一直循環）
// ============================================================
void setup() {
    Serial.begin(115200);
    pinMode(LED_GPIO_NUM, OUTPUT);
    digitalWrite(LED_GPIO_NUM, HIGH);  // 低電位亮，先關掉
    Serial.println("\n\nPlantCam 上電，Grafcet2 從 X20 開始");
}

void loop() {
    grafcet2();   // 1. 判斷轉移，更新步驟
    datapath2();  // 2. 執行目前步驟的動作
    delay(10);
}
