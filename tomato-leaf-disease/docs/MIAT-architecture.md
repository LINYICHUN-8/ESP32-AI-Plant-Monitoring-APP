# Group project: tomato leaf disease recognition, MIAT architecture v0 (draft, 2026-12-08)

Division of work: 1 model (Keras MobileNetV2 converted to Core ML), 2 ESP32 camera (now an ESP32-CAM), 3 iPhone App plus final integration (Dan).
Sources: the three planning screenshots from the group (spec table, input/output dependencies, schedule).

---

## 1. Requirement formalization (MIAT step A1)

| # | Requirement (measurable) | How to accept it |
|---|---|---|
| R1 | Recognize 10 classes of tomato leaf (names are case-sensitive): `healthy`, `Bacterial_spot`, `Early_blight`, `Late_blight`, `Leaf_Mold`, `Septoria_leaf_spot`, `Spider_mites`, `Target_Spot`, `Tomato_mosaic_virus`, `Tomato_Yellow_Leaf_Curl_Virus` | The App shows the Chinese name for each class correctly |
| R2 | ESP32-CAM takes one 640×480 JPEG every 10 s, with a fixed orientation | `GET http://192.168.4.1/latest` returns `image/jpeg` |
| R3 | The App fetches `/latest` every 10 s; no answer within 5 s counts as a failure | When unplugged, the App shows「未連線」 within 5 s |
| R4 | Center-crop to a square before inference (same as in training) | The cropped image looks the same as a training photo |
| R5 | Confidence < 0.6 shows「無法判斷」 (the threshold is retuned on day 4; photos used to tune it are not used for the final accuracy) | Test with a blank or blurry photo |
| R6 | A result appears within 20 s after the leaf is placed | Timed with a stopwatch, 10 runs |
| R7 | Accuracy is measured on ESP32 real photos (≥ 30), not only on PlantVillage (91.33% there, 2,734 images) | Accuracy report |
| R8 | Continuous capture for 30 minutes without crashing | Day 5 test log |

**R6 does not hold (fix this with the team).**
- Worst case for capture plus fetch:
  - the leaf is placed just after a photo, so it waits 10 s for the next one;
  - the App fetched just before that photo, so it waits up to 10 s more;
  - a fetch timeout adds up to 5 s, and inference adds more.
- That totals 20 s and more, which breaks the requirement.
- Fixes, pick one:
  - **The App fetches every 5 s (recommended; a one-line change).**
  - Or the ESP32 captures on request: `/latest` takes a fresh photo.

**Spec gap: the App cannot tell whether a photo is new.** If the ESP32 stops capturing, `/latest` keeps returning the old photo, and the App keeps showing an old result as if it were new.
- Recommendation: the ESP32 adds a header `X-Frame-Id: <counter>` (or a timestamp) to its response.
- If the id has not changed for 3 fetches in a row, the App shows「相機沒有更新」.

---

## 2. Physical architecture

```
[Tomato leaf + white background, 20 cm]
        │ light
[ESP32-CAM (OV2640)] ──Wi-Fi AP 192.168.4.1── HTTP GET /latest ──> [iPhone App (Core ML)] ──> screen
        ▲ flash via ESP32-CAM-MB or USB-TTL
[Mac: Keras + coremltools] ── TomatoDiseaseClassifier.mlpackage ──> (built into the App)
```

What changes with the ESP32-CAM (compared with the OV7725 in class):
- The OV2640 **outputs JPEG in hardware**: set `PIXFORMAT_JPEG` and `FRAMESIZE_VGA` (640×480). The ESP32 no longer converts with frame2jpg, which saves memory and time.
- The board has no USB port, so it needs an **ESP32-CAM-MB** base board (or a USB-TTL adapter) to flash. Check that one was bought.
- It has 4 MB PSRAM: put the frame buffer there (`CAMERA_FB_IN_PSRAM`).
- The flash LED on GPIO4 can help with the "fixed lighting" in R7. If you use it, use it the same way when shooting training photos.
- The App is connected to the ESP32's hotspot, so the iPhone has no internet. Everything has to run offline (Core ML is fine).

---

## 3. IDEF0 functional architecture (MIAT step A2)

### A-0 (the whole system as one box)
- **Function:** recognize tomato leaf diseases and show the result
- **I:** leaf image (light)
- **C:** class names, image format 640×480 JPEG, capture and fetch period, 5 s timeout, 0.6 threshold, 20 s response time
- **O:** on-screen result (photo, disease name, confidence) or a status message (無法判斷 / 未連線 / 相機沒有更新)
- **M:** ESP32-CAM, iPhone, Mac (coremltools), three team members

### A0 split (3 boxes, one per person)

| Box | Function (verb) | I | C | O | M |
|---|---|---|---|---|---|
| A1 | Train the classification model (offline, done before runs) | Training photos per class (PlantVillage), ≥ 30 ESP32 real photos | Class names, center-square crop, training/test split | TomatoDiseaseClassifier.mlpackage, accuracy report | Keras, coremltools, Mac, member 1 |
| A2 | Capture and serve leaf images | Leaf image | 640×480 JPEG, 10 s capture period, AP name and password | JPEG at `/latest` (+ X-Frame-Id), real test photos | ESP32-CAM, member 2 |
| A3 | Recognize and show the result | JPEG at `/latest` | Fetch period, 5 s timeout, crop method, 0.6 threshold, class → Chinese mapping | On-screen result or status message | iPhone, Core ML, **TomatoDiseaseClassifier.mlpackage**, Dan |

> MIAT point: A1 does not run while the system is running; it produces something in advance. That is why TomatoDiseaseClassifier.mlpackage goes into A3 as a **Mechanism** (a tool A3 uses), not an Input. This also shows that a model swap (day 5) does not change any of A3's I/C/O.

### A2 split (member 2; draw it for them or have them draw it)
| Box | Function | I | O | C |
|---|---|---|---|---|
| A21 | Initialize the camera and hotspot | Configuration | cam_ok, ap_ok | Pin table, SSID/password |
| A22 | Take a photo on a timer | Leaf image, tick_10s | JPEG frame buffer | VGA, JPEG quality |
| A23 | Update the latest photo | Frame buffer | latest photo + frame id | Keep only one photo |
| A24 | Answer HTTP requests | GET /latest | JPEG or 503 | Return 503 while there is no photo yet |

### A3 split (yours)
| Box | Function | I | O | C | M |
|---|---|---|---|---|---|
| A31 | Fetch the image | Timer event | JPEG data, frame id, http_ok / timeout | Period, 5 s timeout, URL | URLSession |
| A32 | Preprocess | JPEG | 3-channel square image | Center-square crop, model input size | Core Image / Vision |
| A33 | Classify | Square image | Class, confidence | — | Core ML, **TomatoDiseaseClassifier.mlpackage**, Neural Engine |
| A34 | Decide | Class, confidence, frame id | Display state (result / 無法判斷 / 相機沒有更新) | 0.6 threshold, Chinese mapping | Program |
| A35 | Display | Display state, photo | Screen | Layout | SwiftUI |

---

## 4. Discrete-event models (GRAFCET, MIAT step A3)

### Grafcet0: the whole system (AND parallelism)
- X0 power on → `start` → **AND divergence**: X1 (ESP32: Grafcet2) and X2 (App: Grafcet3) run at the same time.
- The two branches never wait for each other. Their only synchronization point is the `/latest` data, so there is no AND convergence. Write this in the report as a design decision: "the two devices are decoupled; their only interface is the HTTP contract."
- System-level exception: the App sees「未連線」 or「相機沒有更新」, and someone checks the ESP32.

### Grafcet2: ESP32-CAM (member 2)
| Step | Action | Transition → next |
|---|---|---|
| X20 | init_camera(); start_ap(); start_http() | cam_ok · ap_ok → X21; init_fail → X2E |
| X21 | Wait | tick_10s → X22 |
| X22 | fb = esp_camera_fb_get() | fb_ok → X23; fb_fail → X21 (count failures) |
| X23 | Replace latest with the new photo; frame_id++ | stored → X21 |
| X2E | Blink the LED, print the error | reset → X20 |

The HTTP handler is an independent parallel branch: `request_arrived` → reply with latest (or 503) → back to waiting. **Shared resource: latest.** Capture (X23) and HTTP replies read and write it at the same time, so they need a mutex or double buffering. This is the "shared resources need arbitration" point from chapter 3.

### Grafcet3: iPhone App (yours)
| Step | Action | Transition → next |
|---|---|---|
| X30 | Load TomatoDiseaseClassifier.mlpackage; start the timer | model_ok → X31; model_fail → X3E |
| X31 | Wait | tick (5 s, see R6) → X32 |
| X32 | GET /latest | http_ok · jpeg_ok → X33; timeout_5s + http_err → X38 |
| X33 | Center-square crop, resize | crop_done → X34 |
| X34 | Run Core ML inference | infer_done → X35 |
| X35 | Decide (compare frame id, threshold) | conf ≥ 0.6 → X36; conf < 0.6 → X37; same frame id 3 times → X39 |
| X36 | Show photo + Chinese disease name + confidence | shown → X31 |
| X37 | Show「無法判斷」 + photo | shown → X31 |
| X38 | Show「未連線」 | shown → X31 |
| X39 | Show「相機沒有更新」 | shown → X31 |
| X3E | Show「模型載入失敗」 | — (stop) |

Model checklist:
- Every transition that takes time is a completion event (http_ok, crop_done, infer_done), never True.
- A timeout leads to X38.
- There is only one OR branch, in X35. Its conditions are mutually exclusive, and the "same id" check is checked first.

---

## 5. Synthesis (MIAT step A4): how the App is written

iOS is event-driven, and network and inference are asynchronous. The way to keep MIAT's controller/datapath split:
- the controller is a `grafcet()` driven by a short timer (for example 0.1 s) that only checks flags and switches steps;
- async completions only set flags (`httpOK`, `inferDone`, …); they never switch steps themselves.

```swift
// Controller: synthesized by the rules, only does transitions
func grafcet() {
    if X31 && tick            { X31 = false; X32 = true; startFetch() }
    else if X32 && httpOK     { X32 = false; X33 = true; startCrop() }
    else if X32 && (timeout || httpErr) { X32 = false; X38 = true }
    else if X33 && cropDone   { X33 = false; X34 = true; startInfer() }
    else if X34 && inferDone  { X34 = false; X35 = true }
    else if X35 && sameFrame3 { X35 = false; X39 = true }
    else if X35 && conf >= 0.6 { X35 = false; X36 = true }
    else if X35 && conf < 0.6  { X35 = false; X37 = true }
    else if (X36 || X37 || X38 || X39) && shown { X36 = false; X37 = false; X38 = false; X39 = false; X31 = true }
    clearEventFlags()
}
// Datapath/Action: may be AI-generated, one function at a time
// startFetch()  -> URLSession, 5 s timeout, sets httpOK / timeout / httpErr, frameId
// startCrop()   -> center-square crop, sets cropDone
// startInfer()  -> VNCoreMLRequest(TomatoDiseaseClassifier), sets inferDone, label, conf
```

> To keep the report simple, write `startFetch()` and the like as actions on entering the step (the same as `if(X32==1){...}` in a MIAT `action()`). Add a guard so each one runs only once.

**Hardware-acceleration point (required in the report):**
- A33 inference runs on the iPhone's **Neural Engine**: this is the hardware-accelerated module.
- A32 crop and resize can run on the GPU (Core Image).
- On the ESP32 side, the OV2640's **hardware JPEG encoder** is also hardware acceleration.

---

## 6. Verification (MIAT step A5) and integration (you)

| Level | What to do | Pass criterion |
|---|---|---|
| Model | Walk the token through 1 normal path and 3 exception paths (unplugged, low confidence, camera not updating) | Every step is reached |
| Controller | Print a log line on every step change | The step sequence in the log matches the table |
| Action | Fixed test images (one per class, one blank) | The class names are correct |
| Integration | Fake URL (a fixed JPEG on the computer) + fake model (fixed "healthy, 0.9") → swap in the real ones | The App never needs changes to swap |
| System | 10 response-time measurements; 30 min of continuous capture; ≥ 30 real photos for accuracy | R6, R7, R8 pass |

Interface contracts (one-way doors: changing them requires telling everyone):
1. `GET /latest` → `200 image/jpeg`, 640×480, header `X-Frame-Id`; returns `503` before the first photo exists.
2. `TomatoDiseaseClassifier.mlpackage`: input is a square 224×224 RGB image (the App does not normalize); the output labels are exactly the 10 strings in R1.
3. The crop method is shared by A1 and A32.
