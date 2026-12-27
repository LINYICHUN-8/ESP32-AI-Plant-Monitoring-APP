# 把 LeafApp 裝到 iPhone（免費 Apple ID）

1. 打開 `~/LeafApp-work/LeafApp.xcodeproj`（在 Finder 中按兩下）。
2. Xcode 選單 → Settings… → Accounts → 左下角「+」→ Apple Account → 登入你的 Apple ID。
3. 左邊點最上面藍色的「LeafApp」→ TARGETS 選「LeafApp」→「Signing & Capabilities」分頁：
   - 勾選「Automatically manage signing」
   - Team 選「你的名字 (Personal Team)」
   - 如果出現 Bundle Identifier 已被使用的紅字，就把 `tw.edu.leafapp.LeafApp` 改成 `tw.edu.leafapp.dan.LeafApp`
4. 用傳輸線把 iPhone 接到 Mac，iPhone 上按「信任這部電腦」。
5. iPhone：設定 → 隱私權與安全性 → 最下面「開發者模式」打開 → 重新開機 → 確認開啟。
6. Xcode 最上方中間的裝置選單選你的 iPhone → 按 ▶︎（或 ⌘R）。
7. 第一次執行如果出現「未受信任的開發者」：iPhone 設定 → 一般 → VPN 與裝置管理 → 點你的 Apple ID → 信任。再按一次 ▶︎。
8. App 問「要尋找並連接區域網路上的裝置」時按「允許」。

注意：免費帳號簽的 App 7 天後會失效，重新接上 Mac 按一次 ▶︎ 即可。
連 ESP32-CAM 時：iPhone 先連上相機的 Wi-Fi，網址欄填 `http://192.168.4.1/latest` 再按「套用」。
