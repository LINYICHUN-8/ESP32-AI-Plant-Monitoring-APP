// Grafcet3 controller (MIAT synthesis): state changes only; async completions only set flags.
// Step numbers match Grafcet3 in the architecture diagrams (figure 10): X30–X39, X3E.
import SwiftUI

@MainActor
final class Controller: ObservableObject {
    // ---- Settings (Control arrows; part of the interface contract) ----
    var url = URL(string: "http://192.168.4.1/latest")!   // while testing: http://<computer IP>:8080/latest
    let period: TimeInterval = 5          // R6: fetch every 5 s
    let timeout: TimeInterval = 5         // R3: no answer within 5 s counts as a failure
    let threshold: Float = 0.6            // R5
    // Model labels (case-sensitive, from member 1's labels.json) -> screen text
    let names = ["healthy": "健康", "Bacterial_spot": "細菌性斑點病", "Early_blight": "早疫病",
                 "Late_blight": "晚疫病", "Leaf_Mold": "葉黴病", "Septoria_leaf_spot": "斑枯病",
                 "Spider_mites": "葉蟎", "Target_Spot": "靶斑病", "Tomato_mosaic_virus": "嵌紋病毒病",
                 "Tomato_Yellow_Leaf_Curl_Virus": "黃化捲葉病毒病"]

    // ---- Steps (Xi = true means active) ----
    private(set) var X30 = true, X31 = false, X32 = false, X33 = false, X34 = false,
                     X35 = false, X36 = false, X37 = false, X38 = false, X39 = false, X3E = false

    // ---- Event flags (set by the datapath, cleared by the controller) ----
    private var modelOK = false, modelFail = false, tick = false
    private var httpOK = false, httpFail = false, cropDone = false, cropFail = false, inferDone = false, shown = false

    // ---- Data ----
    @Published var screenText = "啟動中…"
    @Published var photo: UIImage?
    @Published var stepLog: [String] = []
    private var jpeg: Data?, frameId = "", lastFrameId = "", sameCount = 0
    private var square: CGImage?, label = "", conf: Float = 0
    private let actions = Actions()
    private var timer: Timer?
    private var started = false

    func start() {
        guard !started else { return }   // onAppear can fire more than once: keep a single clock
        started = true
        // Controller "clock": check transitions every 0.1 s
        Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { _ in
            Task { @MainActor in self.grafcet() }
        }
        enter("X30")
    }

    // ===== Controller: transitions only =====
    private func grafcet() {
        if X30 && modelOK               { X30 = false; X31 = true;  enter("X31") }
        else if X30 && modelFail        { X30 = false; X3E = true;  enter("X3E") }
        else if X31 && tick             { X31 = false; X32 = true;  enter("X32") }
        else if X32 && httpOK           { X32 = false; X33 = true;  enter("X33") }
        else if X32 && httpFail         { X32 = false; X38 = true;  enter("X38") }
        else if X33 && cropDone         { X33 = false; X34 = true;  enter("X34") }
        else if X33 && cropFail         { X33 = false; X38 = true;  enter("X38") }   // bad JPEG counts as a failed fetch
        else if X34 && inferDone        { X34 = false; X35 = true;  enter("X35") }
        else if X35 && sameCount >= 3   { X35 = false; X39 = true;  enter("X39") }   // checked first
        else if X35 && conf >= threshold { X35 = false; X36 = true; enter("X36") }
        else if X35 && conf < threshold  { X35 = false; X37 = true; enter("X37") }
        else if (X36 || X37 || X38 || X39) && shown {
            X36 = false; X37 = false; X38 = false; X39 = false; X31 = true; enter("X31")
        }
    }

    // ===== Datapath: the action run once on entering a step; completions only set flags =====
    private func enter(_ step: String) {
        stepLog.insert("\(Date().formatted(date: .omitted, time: .standard)) \(step)", at: 0)
        if stepLog.count > 30 { stepLog.removeLast() }
        modelOK = false; modelFail = false; tick = false; httpOK = false; httpFail = false
        cropDone = false; cropFail = false; inferDone = false; shown = false

        switch step {
        case "X30":
            if actions.loadModel() { modelOK = true } else { modelFail = true }
        case "X31":
            timer?.invalidate()
            timer = Timer.scheduledTimer(withTimeInterval: period, repeats: false) { _ in
                Task { @MainActor in self.tick = true }
            }
        case "X32":
            Task {
                let r = await actions.fetchLatest(url: url, timeout: timeout)
                if let r { jpeg = r.data; frameId = r.frameId; httpOK = true } else { httpFail = true }
            }
        case "X33":
            square = jpeg.flatMap(actions.centerSquare)
            if let jpeg { photo = UIImage(data: jpeg) }
            if square != nil { cropDone = true } else { cropFail = true }
        case "X34":
            Task {
                if let square, let r = await actions.classify(square) { label = r.label; conf = r.conf }
                else { label = ""; conf = 0 }
                inferDone = true
            }
        case "X35":
            print("LEAFRESULT frame=\(frameId) label=\(label) conf=\(conf)")   // test log only
            sameCount = (frameId == lastFrameId && !frameId.isEmpty) ? sameCount + 1 : 0
            lastFrameId = frameId
        case "X36":
            screenText = "\(names[label] ?? label)　信心 \(Int(conf * 100))%"; shown = true
        case "X37":
            screenText = "無法判斷（信心 \(Int(conf * 100))%）"; shown = true
        case "X38":
            screenText = "未連線"; shown = true
        case "X39":
            screenText = "相機沒有更新"; shown = true
        case "X3E":
            screenText = "模型載入失敗"
        default: break
        }
    }
}
