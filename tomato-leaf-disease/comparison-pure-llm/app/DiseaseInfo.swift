import Foundation

/// 10 個英文標籤對應的中文名稱與簡短提示
struct DiseaseInfo {
    let name: String
    let advice: String

    static let table: [String: DiseaseInfo] = [
        "healthy": .init(name: "健康", advice: "未發現明顯病徵，持續觀察。"),
        "Bacterial_spot": .init(name: "細菌性斑點病", advice: "避免葉面淋水，移除病葉。"),
        "Early_blight": .init(name: "早疫病", advice: "移除下位病葉，注意通風。"),
        "Late_blight": .init(name: "晚疫病", advice: "擴散快，立即隔離並請專業人員確認。"),
        "Leaf_Mold": .init(name: "葉黴病", advice: "降低濕度、加強通風。"),
        "Septoria_leaf_spot": .init(name: "葉斑病（Septoria）", advice: "移除病葉，避免水花飛濺。"),
        "Spider_mites": .init(name: "葉螨（紅蜘蛛）危害", advice: "檢查葉背，隔離受害植株。"),
        "Target_Spot": .init(name: "靶斑病", advice: "移除病葉，保持通風。"),
        "Tomato_mosaic_virus": .init(name: "番茄嵌紋病毒病", advice: "移除病株，工具與手要消毒。"),
        "Tomato_Yellow_Leaf_Curl_Virus": .init(name: "番茄黃化捲葉病毒病", advice: "防治媒介昆蟲銀葉粉蝨。")
    ]

    static func lookup(_ label: String) -> DiseaseInfo {
        table[label] ?? DiseaseInfo(name: label, advice: "")
    }
}
