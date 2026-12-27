# Log: version A (pure LLM)

- Start: 2026-12-27 12:49:59 +0800
- End: 2026-12-27 12:51:25 +0800
- Model: Claude Sonnet 5.6, single pass, no named design method.
- Nothing was compiled, flashed or tested.

## Files (lines by `wc -l`)

| File | Lines | Write/edit rounds |
|---|---|---|
| firmware/esp32cam.ino | 182 | 1 |
| app/TomatoApp.swift | 10 | 1 |
| app/ContentView.swift | 115 | 1 |
| app/RecognizerViewModel.swift | 114 | 1 |
| app/CameraClient.swift | 42 | 1 |
| app/Classifier.swift | 41 | 1 |
| app/ImageUtils.swift | 57 | 1 |
| app/DiseaseInfo.swift | 24 | 1 |
| 報告-純LLM.md | 209 | 1 |
| LOG.md | 44 | 1 |

All files except LOG.md were written in one shell command; LOG.md in a second one.

## Context exposure
No other project file or folder was opened. The session's auto-loaded context did contain one-line
memory index entries and earlier user messages about this course (they name the MIAT course, a
"pure LLM vs MIAT" comparison, other hardware such as APDS-9960 / TCA9548A, and demo logistics).
They held no design of this system and were not used.

## Assumptions not stated in the brief
1. ESP32-CAM runs as its own Wi-Fi access point (SSID TomatoCam, password tomato1234, channel 6, IP 192.168.4.1).
2. The phone pulls photos over HTTP GET; VGA JPEG (CIF without PSRAM).
3. Arduino ESP32 core 2.0.5 or later (`pin_sccb_sda` field names).
4. iOS 16 or later; Xcode generates class `TomatoDiseaseClassifier` with `prediction(leaf_image:)`, `classLabel`, `classProbability: [String: Double]`.
5. Confidence below 60% shows "not sure, retake".
6. Trigger is a button or an auto mode (3 s pause between shots); no physical trigger or sensor.
7. Optional on-board flash LED, off by default.
8. Added beyond the brief: photo-library fallback, CSV export of results, /status endpoint and test web page, restart after 3 failed captures.
9. Chinese disease names and the one-line advice texts are my own wording, not expert reviewed.
10. Model author used PlantVillage for training (the brief only states the test set).
11. Hardware: USB-serial adapter or MB base board, 5 V supply able to give 2 A, a stand and plain background.
12. "Result within about 20 s" is measured from leaf placed to result shown.
13. One leaf per photo, filling the centre of the frame.
