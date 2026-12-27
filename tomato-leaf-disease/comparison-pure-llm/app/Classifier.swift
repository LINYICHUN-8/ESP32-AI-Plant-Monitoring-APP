import CoreML
import UIKit

struct Prediction {
    let label: String
    let confidence: Double
    let top3: [(label: String, probability: Double)]
}

/// 使用 Xcode 由 TomatoDiseaseClassifier.mlpackage 自動產生的類別
final class Classifier {
    enum ClassifierError: LocalizedError {
        case imageConversion
        var errorDescription: String? { "照片轉換失敗" }
    }

    private let model: TomatoDiseaseClassifier

    init() throws {
        let config = MLModelConfiguration()
        config.computeUnits = .all
        model = try TomatoDiseaseClassifier(configuration: config)
    }

    /// image 必須是已裁好的正方形
    func predict(_ image: UIImage) throws -> Prediction {
        guard let buffer = image.pixelBuffer(side: 224) else {
            throw ClassifierError.imageConversion
        }
        // 正規化已包在模型內，這裡直接給原始像素
        let output = try model.prediction(leaf_image: buffer)
        let top3 = output.classProbability
            .sorted { $0.value > $1.value }
            .prefix(3)
            .map { (label: $0.key, probability: $0.value) }
        let label = output.classLabel
        return Prediction(label: label,
                          confidence: output.classProbability[label] ?? 0,
                          top3: top3)
    }
}
