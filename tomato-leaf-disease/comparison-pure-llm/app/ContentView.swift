import SwiftUI
import PhotosUI

struct ContentView: View {
    @StateObject private var vm = RecognizerViewModel()
    @State private var pickedItem: PhotosPickerItem?

    var body: some View {
        NavigationStack {
            ScrollView {
                VStack(spacing: 16) {
                    photoView
                    ResultView(prediction: vm.prediction, threshold: vm.threshold)
                    Text(vm.message)
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                        .multilineTextAlignment(.center)
                    controls
                }
                .padding()
            }
            .navigationTitle("番茄葉病害辨識")
            .toolbar {
                ShareLink(item: vm.csv) {
                    Label("匯出紀錄", systemImage: "square.and.arrow.up")
                }
                .disabled(vm.records.isEmpty)
            }
        }
        .onChange(of: pickedItem) { item in
            guard let item else { return }
            Task {
                if let data = try? await item.loadTransferable(type: Data.self) {
                    vm.classifyFromLibrary(data)
                }
                pickedItem = nil
            }
        }
    }

    private var photoView: some View {
        ZStack {
            RoundedRectangle(cornerRadius: 12).fill(Color.gray.opacity(0.15))
            if let photo = vm.photo {
                Image(uiImage: photo).resizable().scaledToFit()
                    .clipShape(RoundedRectangle(cornerRadius: 12))
            } else {
                Image(systemName: "leaf").font(.system(size: 60)).foregroundStyle(.green)
            }
            if vm.busy { ProgressView() }
        }
        .aspectRatio(1, contentMode: .fit)
    }

    private var controls: some View {
        VStack(spacing: 12) {
            Button {
                Task { await vm.captureAndClassify() }
            } label: {
                Label("拍照辨識", systemImage: "camera").frame(maxWidth: .infinity)
            }
            .buttonStyle(.borderedProminent)
            .disabled(vm.busy)

            Toggle("自動模式（每次辨識後等 3 秒再拍）", isOn: $vm.autoMode)
            Toggle("閃光燈", isOn: $vm.useFlash)

            PhotosPicker("從相簿選照片（備援）", selection: $pickedItem, matching: .images)

            HStack {
                Text("相機位址")
                TextField("192.168.4.1", text: $vm.host)
                    .textFieldStyle(.roundedBorder)
                    .keyboardType(.numbersAndPunctuation)
                    .autocorrectionDisabled()
            }
            Text("已紀錄 \(vm.records.count) 次").font(.caption)
        }
    }
}

struct ResultView: View {
    let prediction: Prediction?
    let threshold: Double

    var body: some View {
        if let p = prediction {
            VStack(spacing: 8) {
                if p.confidence >= threshold {
                    let info = DiseaseInfo.lookup(p.label)
                    Text(info.name).font(.largeTitle.bold())
                        .foregroundStyle(p.label == "healthy" ? .green : .orange)
                    Text("信心度 \(percent(p.confidence))").font(.title3)
                    Text(info.advice).font(.callout)
                } else {
                    Text("不確定，請重拍").font(.title.bold())
                    Text("讓單片葉子填滿畫面中央、光線均勻").font(.callout)
                }
                Divider()
                ForEach(p.top3, id: \.label) { item in
                    HStack {
                        Text(DiseaseInfo.lookup(item.label).name)
                        Spacer()
                        Text(percent(item.probability)).monospacedDigit()
                    }
                    .font(.footnote)
                }
            }
        }
    }

    private func percent(_ value: Double) -> String {
        String(format: "%.1f%%", value * 100)
    }
}
