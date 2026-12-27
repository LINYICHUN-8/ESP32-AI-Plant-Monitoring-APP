import UIKit

/// 向 ESP32-CAM 要照片
struct CameraClient {
    enum CameraError: LocalizedError {
        case badAddress
        case badResponse(Int)
        case notAnImage

        var errorDescription: String? {
            switch self {
            case .badAddress: return "相機位址格式錯誤"
            case .badResponse(let code): return "相機回應錯誤（\(code)）"
            case .notAnImage: return "收到的資料不是照片"
            }
        }
    }

    private let session: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.timeoutIntervalForRequest = 6
        config.timeoutIntervalForResource = 8
        config.requestCachePolicy = .reloadIgnoringLocalCacheData
        // 熱點沒有網路，避免 iPhone 改走行動網路
        config.allowsCellularAccess = false
        config.waitsForConnectivity = false
        return URLSession(configuration: config)
    }()

    func capture(host: String, flash: Bool) async throws -> UIImage {
        let trimmed = host.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty,
              let url = URL(string: "http://\(trimmed)/capture?flash=\(flash ? 1 : 0)") else {
            throw CameraError.badAddress
        }
        let (data, response) = try await session.data(from: url)
        let code = (response as? HTTPURLResponse)?.statusCode ?? -1
        guard code == 200 else { throw CameraError.badResponse(code) }
        guard let image = UIImage(data: data) else { throw CameraError.notAnImage }
        return image
    }
}
