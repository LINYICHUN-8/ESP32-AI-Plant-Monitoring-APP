# Tomato MobileNetV2 → iPhone Core ML 匯出包

這份資料夾只處理**模型端**，不包含 iOS App。目的是把原始專案已訓練的 MobileNetV2 十類番茄葉片分類模型，轉成可由組員放進 Xcode 專案的 `TomatoDiseaseClassifier.mlpackage`。

## 1. 這份包使用哪個模型？

直接使用上傳 ZIP 中已存在的：

`model/plant_disease_subset.keras`

這是 TensorFlow/Keras MobileNetV2 Transfer Learning 模型，輸入 224×224 RGB，最後有 10 個 softmax 分類輸出。

### 重要：目前 ZIP 內實際附上的權重是哪一次訓練？

ZIP 有兩份評估紀錄：

- `outputs/results_summary.json`：測試準確率 **91.33%**，測試 2,734 張。這份有附 `plant_disease_subset.keras`，所以本匯出包使用它。
- `outputs_leaf_split/results_summary.json`：測試準確率 **91.96%**，但 ZIP 裡沒有 `outputs_leaf_split/plant_disease_subset.keras` 或其 weights 檔。只有評估紀錄，沒有可供轉換的模型權重。

因此，**本匯出包採用的模型成績是 91.33%，不是 91.96%**。如果想部署 leaf-level split 的模型，必須重新訓練並取得該次 `.keras` checkpoint，再替換本包的模型檔。

此外，現有 test report 中 Early Blight 的 Recall 為 0.62，表示此類別仍有明顯漏判可能；91.33% 是 PlantVillage 測試集結果，不代表真實田間照片可達同樣表現。

## 2. iPhone 組員會收到什麼介面？

轉換後的 Core ML 模型預期介面：

| 項目 | 規格 |
|---|---|
| Core ML 檔案 | `TomatoDiseaseClassifier.mlpackage` |
| 輸入名稱 | `leaf_image` |
| 輸入型態 | RGB Image |
| 輸入尺寸 | 224 × 224 |
| 輸入形狀 | 1 × 224 × 224 × 3 |
| 第一輸出 | `classLabel`：最可能的分類字串 |
| 第二輸出 | `classProbability`：各類別機率字典（介面可以不顯示） |

App 畫面只需顯示 `classLabel`，不必顯示信心分數、Top-3、Grad-CAM 或疾病建議。

輸出 label 順序已依照需求重排：

1. `healthy`
2. `Bacterial_spot`
3. `Early_blight`
4. `Late_blight`
5. `Leaf_Mold`
6. `Septoria_leaf_spot`
7. `Spider_mites`
8. `Target_Spot`
9. `Tomato_mosaic_virus`
10. `Tomato_Yellow_Leaf_Curl_Virus`

可查看 `labels.json` 和 `input_output_contract.json`。

## 3. 影像輸入規格與前處理

這個模型在原專案的訓練與推論流程中：

1. 把照片轉為 RGB。
2. 直接用 TensorFlow bilinear resize 到 224×224。
3. MobileNetV2 內部執行 `x / 127.5 - 1.0`。
4. 進行 10 類分類。

原始訓練樣本是正方形葉片影像；本匯出模型固定接收 **224×224 RGB 正方形影像**。

**本模型不負責葉片偵測、置中或中央裁切。** 這部分由 iPhone App 負責：拍照後先裁成正方形，再縮放為 224×224。因為影像預處理必須與訓練時一致，不能在 App 端先把像素正規化到 -1～1；模型內部已經做過正規化，否則會重複正規化。

`ImageType` 的 scale/bias 設為中性值（scale=1，bias=0），讓 Core ML 傳入一般 RGB 像素值，再交由模型內部完成 MobileNetV2 預處理。

## 4. 在 Mac 上產生 .mlpackage

建議使用 Mac 上的 Python 3.11 或 3.12，建立乾淨的虛擬環境。

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install --upgrade pip
pip install -r requirements-mac.txt
```

接著執行：

```bash
python export_coreml.py
```

預設會產生：

- `TomatoDiseaseClassifier.mlpackage/`
- `TomatoDiseaseClassifier_labels.json`

若要先以 Float32 轉換：

```bash
python export_coreml.py --precision float32
```

若要指定最低 iOS 版本：

```bash
python export_coreml.py --ios 15
```

預設使用 iOS 16、Float16 ML Program。若 Float16 和 Keras 的 top-1 預測不一致，可改用 Float32 再測試。

### TensorFlow / Core ML Tools 版本提醒

原始權重由 Keras 3.15.1 儲存，訓練紀錄使用 TensorFlow 2.21.0。Core ML Tools 官方目前的相依套件檢查程式將 TensorFlow 2.12.0 列為最近測試過的 TF 2 版本；較新的 TensorFlow 可能仍可轉換，但不在該版本檢查的測試範圍內。匯出腳本會印出警告，並先檢查重建的 Keras 推論圖是否與原模型一致。

若 Core ML 轉換因 TensorFlow/Keras 版本相容性失敗，請保留錯誤訊息；不要自行更換模型層或前處理，以免輸出結果與原權重不一致。

## 5. 匯出腳本做了哪些事？

`export_coreml.py` 會：

1. 讀取原始 `.keras` 模型及 `class_names.json`。
2. 找出原本的 MobileNetV2 backbone 和最後 Dense 分類層。
3. 移除只在訓練時使用的 RandomFlip、RandomRotation、RandomZoom；推論時這些增強層原本就是不啟用的。
4. 移除推論時不作用的 Dropout。
5. 保留模型內部的 MobileNetV2 正規化方式。
6. 把 Dense 分類層權重依照要求的十個 label 順序重排，不重新訓練模型。
7. 以 Core ML `ImageType` 建立固定 224×224 RGB 輸入。
8. 使用 `ClassifierConfig` 產生分類器輸出 `classLabel`。
9. 用隨附 20 張樣本圖先比對原 Keras 模型與重建推論模型；在 macOS 上再用 Core ML runtime 比較 top-1 label。

## 6. 給 iOS App 組員的介面約定

只需記住：

- 傳入：已裁成正方形的 RGB 影像（224×224）。
- 取得：`classLabel`。
- 顯示：`classLabel` 字串。
- 不要在 App 端再次執行 `x / 127.5 - 1`。
- 不要依賴原始 Keras 的類別索引順序；請使用本包的 `labels.json`／Core ML 模型內建 label。

Core ML classifier 會同時帶有 classLabel 和 classProbability。若畫面只需要疾病分類，組員只讀取 classLabel 即可。

## 7. 授權與引用注意事項

- 原始 GitHub 專案的程式碼授權請保留本包 `LICENSE`。
- MobileNetV2 使用 ImageNet 預訓練權重；架構／權重與 PlantVillage 圖片資料的授權應分開確認。
- Hugging Face PlantVillage 頁面雖有授權標示，但上游資料集授權需另外確認；本包不宣稱資料集授權已完全釐清。
- 報告建議引用原專案與 PlantVillage 原始論文。

## 8. 目前完成狀態

本工作環境已完成：模型檔檢查、原始輸入／前處理確認、輸出 label 對照、Core ML 匯出腳本及測試樣本整理。

**本環境沒有 TensorFlow / Core ML runtime，因此沒有在這裡產生或驗證 `.mlpackage`。** 請在 Mac 執行 `export_coreml.py` 產生 `.mlpackage`，再用 Xcode Model Preview 和實際 iPhone 做最後驗證。
