import SwiftUI

/// 一次辨識的紀錄（測試時用來填報告數據）
struct Record: Identifiable {
    let id = UUID()
    let time = Date()
    let source: String
    let label: String
    let confidence: Double
    let fetchMs: Int
    let inferMs: Int
}

@MainActor
final class RecognizerViewModel: ObservableObject {
    @Published var host = "192.168.4.1"
    @Published var useFlash = false
    @Published var autoMode = false {
        didSet { autoMode ? startAuto() : stopAuto() }
    }
    @Published private(set) var photo: UIImage?
    @Published private(set) var prediction: Prediction?
    @Published private(set) var message = "請連上 Wi-Fi「TomatoCam」後按「拍照辨識」"
    @Published private(set) var busy = false
    @Published private(set) var records: [Record] = []

    /// 低於此信心值就不下結論
    let threshold = 0.6

    private let camera = CameraClient()
    private var classifier: Classifier?
    private var autoTask: Task<Void, Never>?

    init() {
        do {
            classifier = try Classifier()
        } catch {
            message = "模型載入失敗：\(error.localizedDescription)"
        }
    }

    func captureAndClassify() async {
        guard !busy else { return }
        busy = true
        defer { busy = false }
        let start = Date()
        do {
            let image = try await camera.capture(host: host, flash: useFlash)
            let fetchMs = Int(Date().timeIntervalSince(start) * 1000)
            try classify(image, source: "esp32", fetchMs: fetchMs)
        } catch {
            prediction = nil
            message = "取得照片失敗：\(error.localizedDescription)\n請確認已連上 TomatoCam"
        }
    }

    /// 備援：從相簿選照片
    func classifyFromLibrary(_ data: Data) {
        guard let image = UIImage(data: data) else {
            message = "無法讀取照片"
            return
        }
        autoMode = false
        do {
            try classify(image, source: "album", fetchMs: 0)
        } catch {
            message = "辨識失敗：\(error.localizedDescription)"
        }
    }

    private func classify(_ image: UIImage, source: String, fetchMs: Int) throws {
        guard let classifier, let square = image.centerSquare() else {
            throw Classifier.ClassifierError.imageConversion
        }
        let start = Date()
        let result = try classifier.predict(square)
        let inferMs = Int(Date().timeIntervalSince(start) * 1000)

        photo = square   // 畫面顯示的就是模型實際看到的範圍
        prediction = result
        message = "取圖 \(fetchMs) ms，推論 \(inferMs) ms"
        records.append(Record(source: source, label: result.label,
                              confidence: result.confidence,
                              fetchMs: fetchMs, inferMs: inferMs))
    }

    private func startAuto() {
        autoTask?.cancel()
        UIApplication.shared.isIdleTimerDisabled = true   // 螢幕不休眠
        autoTask = Task { [weak self] in
            while !Task.isCancelled {
                await self?.captureAndClassify()
                try? await Task.sleep(nanoseconds: 3_000_000_000)
            }
        }
    }

    private func stopAuto() {
        autoTask?.cancel()
        autoTask = nil
        UIApplication.shared.isIdleTimerDisabled = false
    }

    var csv: String {
        let formatter = ISO8601DateFormatter()
        formatter.timeZone = .current
        let rows = records.map {
            "\(formatter.string(from: $0.time)),\($0.source),\($0.label),"
            + String(format: "%.3f", $0.confidence)
            + ",\($0.fetchMs),\($0.inferMs)"
        }
        return (["time,source,label,confidence,fetch_ms,infer_ms"] + rows).joined(separator: "\n")
    }
}
