# 番茄葉病害辨識系統（嵌入式系統設計 期末專題）

ESP32-CAM 拍攝番茄葉 → iPhone App 透過 Wi-Fi 取得照片 → 在手機上以 Core ML 離線辨識 10 類病害。

Demo 影片：https://www.youtube.com/shorts/WFZHYD6pUbs

## 組員
| 組員 | 姓名 | 負責 |
|---|---|---|
| 組員 1（組長） | 林奕均 | 模型（`model/`） |
| 組員 2 | 李浩霆 | ESP32-CAM 韌體（`firmware/`） |
| 組員 3 | 林君耀 | iPhone App（`app/`）、MIAT 架構設計、整合 |

## 資料夾
| 資料夾 | 內容 |
|---|---|
| `app/` | iPhone App（SwiftUI + Core ML），Xcode 專案 |
| `firmware/` | ESP32-CAM 韌體：開熱點 192.168.4.1，提供 `GET /latest`（JPEG + `X-Frame-Id`） |
| `model/` | MobileNetV2 → Core ML 匯出包：轉換程式、標籤、輸入輸出契約、評估結果（PlantVillage 測試 91.33%） |
| `tools/` | 假相機伺服器 `fake_latest_server.py`，沒有 ESP32-CAM 時可以測試 App |
| `docs/` | MIAT 架構文件與架構圖（需求、IDEF0、Grafcet、合成、驗證） |
| `comparison-pure-llm/` | 對照組：純 LLM 一次產生的韌體與 App（未編譯、未實測），用於報告中的方法比較 |

## 介面契約
1. `GET http://192.168.4.1/latest` → `200 image/jpeg`，640×480，header `X-Frame-Id`；第一張照片前回 `503`。
2. `TomatoDiseaseClassifier.mlpackage`：輸入 224×224 RGB 正方形影像，輸出 10 個類別標籤（見 `model/labels.json`）。
