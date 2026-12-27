// A35 display. The screen only reads data from the Controller; it does not decide any flow.
import SwiftUI

struct ContentView: View {
    @StateObject private var c = Controller()
    @State private var urlText = "http://192.168.4.1/latest"

    var body: some View {
        VStack(spacing: 16) {
            Text("番茄葉病害辨識").font(.title.bold())
            Group {
                if let p = c.photo { Image(uiImage: p).resizable().scaledToFit() }
                else { Rectangle().fill(.gray.opacity(0.2)).overlay(Text("還沒有照片")) }
            }
            .frame(maxHeight: 300)
            Text(c.screenText).font(.title2.bold())
            HStack {
                TextField("網址", text: $urlText).textFieldStyle(.roundedBorder)
                    .autocorrectionDisabled().textInputAutocapitalization(.never)
                Button("套用") { if let u = URL(string: urlText) { c.url = u } }
            }
            // Step log: the evidence for the report's "controller verification" (the step sequence matches Grafcet3)
            List(c.stepLog, id: \.self) { Text($0).font(.caption.monospaced()) }
        }
        .padding()
        .onAppear {
            // Optional test override: launch with `-cameraURL http://localhost:8080/latest`
            if let s = UserDefaults.standard.string(forKey: "cameraURL"), let u = URL(string: s) {
                urlText = s; c.url = u
            }
            c.start()
        }
    }
}
