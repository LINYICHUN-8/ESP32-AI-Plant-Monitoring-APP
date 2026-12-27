// A3 datapath (Action functions): A31 fetch, A32 preprocess, A33 inference.
// Each function has a fixed I/O and can be tested on its own; the controller does not care how it is implemented.
import UIKit
import CoreML
import Vision

// @unchecked Sendable: the controller's async Tasks call into the datapath (Swift 6 isolation).
// Safe because vnModel is written only once, at X30 (loadModel), before any A33 call reads it;
// every other function is stateless.
final class Actions: @unchecked Sendable {
    // Fake model switch: false = use TomatoDiseaseClassifier.mlpackage (member 1's MobileNetV2, 10 labels)
    let useFakeModel = false
    private var vnModel: VNCoreMLModel?

    // X30: load the model; returns whether it succeeded
    func loadModel() -> Bool {
        if useFakeModel { return true }
        guard let url = Bundle.main.url(forResource: "TomatoDiseaseClassifier", withExtension: "mlmodelc"),
              let ml = try? MLModel(contentsOf: url),
              let vn = try? VNCoreMLModel(for: ml) else { return false }
        vnModel = vn
        return true
    }

    // A31: GET /latest. Input: URL, timeout. Output: JPEG plus X-Frame-Id; nil on failure
    func fetchLatest(url: URL, timeout: TimeInterval) async -> (data: Data, frameId: String)? {
        var req = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: timeout)
        req.httpMethod = "GET"
        guard let (data, resp) = try? await URLSession.shared.data(for: req),
              let http = resp as? HTTPURLResponse, http.statusCode == 200,
              http.value(forHTTPHeaderField: "Content-Type")?.hasPrefix("image/jpeg") == true
        else { return nil }
        return (data, http.value(forHTTPHeaderField: "X-Frame-Id") ?? "")
    }

    // A32: center-crop to a square (must match model member 1's crop exactly)
    func centerSquare(_ jpeg: Data) -> CGImage? {
        guard let img = UIImage(data: jpeg)?.cgImage else { return nil }
        let s = min(img.width, img.height)
        let rect = CGRect(x: (img.width - s) / 2, y: (img.height - s) / 2, width: s, height: s)
        return img.cropping(to: rect)
    }

    // A33: classify. Output: label string (exactly matching the contract) plus confidence
    func classify(_ image: CGImage) async -> (label: String, conf: Float)? {
        if useFakeModel { return ("healthy", 0.9) }
        guard let vnModel else { return nil }
        return await withCheckedContinuation { cont in
            let req = VNCoreMLRequest(model: vnModel) { r, _ in
                let top = (r.results as? [VNClassificationObservation])?.first
                cont.resume(returning: top.map { ($0.identifier, $0.confidence) })
            }
            req.imageCropAndScaleOption = .scaleFill
            do { try VNImageRequestHandler(cgImage: image).perform([req]) }
            catch { cont.resume(returning: nil) }
        }
    }
}
