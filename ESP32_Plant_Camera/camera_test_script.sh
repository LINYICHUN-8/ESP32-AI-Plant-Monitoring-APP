#!/bin/bash
# ============================================================
#  ESP32-CAM /latest 連續抓取測試（組員 2 第 3、5 天驗收用）
# ============================================================
#  電腦先連上 PlantCam 熱點，再到這個檔案所在的資料夾執行：
#    第 3 天：bash camera_test.sh 3      連抓 3 次，看 X-Frame-Id 有沒有變
#    第 5 天：bash camera_test.sh 360    每 5 秒抓一次 × 360 次 = 30 分鐘
#  完整用法：bash camera_test.sh <次數> [間隔秒數，預設 5] [網址，預設 http://192.168.4.1]
#
#  每次抓 /latest（逾時 5 秒，和 App 一樣）和 /status，
#  紀錄存成 camera_test_日期_時間.csv（可以用 Excel 開），最後印出總結。
#
#  注意：中文字緊接在變數後面時要寫 ${變數}，
#  否則在中文語系的終端機，bash 會把中文字當成變數名稱的一部分。
# ============================================================

COUNT=${1:-3}
INTERVAL=${2:-5}
HOST=${3:-http://192.168.4.1}
EXPECT_RES="640x480"  # 介面契約的解析度
LOG="camera_test_$(date +%Y%m%d_%H%M%S).csv"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# 開頭加 UTF-8 BOM，Excel 開啟時中文才不會變亂碼
printf '\357\273\277' > "$LOG"
echo "時間,第幾次,HTTP狀態,X-Frame-Id,解析度,大小bytes,回應秒數,開機秒數,拍照失敗累計,備註" >> "$LOG"
echo "開始測試：${HOST}/latest，共 ${COUNT} 次，每 ${INTERVAL} 秒一次，紀錄存到 ${LOG}"

ok=0; bad=0; changed=0; same3=0; reboot=0; wrong_res=0; max_t=0
last_id=""; last_up=""; same_run=0; fails=""

for ((i = 1; i <= COUNT; i++)); do
    start=$(date +%s)
    now=$(date '+%Y-%m-%d %H:%M:%S')
    rm -f "$TMP/headers"

    # 抓 /latest：HTTP 狀態、大小、花幾秒
    read -r code size t <<< "$(curl -s -m 5 -o "$TMP/photo.jpg" -D "$TMP/headers" \
        -w '%{http_code} %{size_download} %{time_total}' "$HOST/latest?t=$start")"
    id=$(tr -d '\r' < "$TMP/headers" 2>/dev/null | awk -F': ' 'tolower($1) == "x-frame-id" { print $2 }')

    # 抓 /status：開機秒數、拍照失敗累計（用來判斷有沒有重開機）
    status=$(curl -s -m 5 "$HOST/status")
    up=$(echo "$status" | sed -n 's/.*"uptime_s": *\([0-9]*\).*/\1/p')
    f=$(echo "$status" | sed -n 's/.*"fail_count": *\([0-9]*\).*/\1/p')
    [ -n "$f" ] && fails=$f

    note=""; res=""
    if [ "$code" = "200" ]; then
        ok=$((ok + 1))

        # 解析度（用 macOS 內建的 sips 讀照片寬高）
        res=$(sips -g pixelWidth -g pixelHeight "$TMP/photo.jpg" 2>/dev/null |
            awk '/pixelWidth/ { w = $2 } /pixelHeight/ { h = $2 } END { if (w) print w "x" h }')
        echo "${res:-讀不出來}" >> "$TMP/res.txt"
        if [ "$res" != "$EXPECT_RES" ]; then
            wrong_res=$((wrong_res + 1))
            note="解析度不是 ${EXPECT_RES}"
        fi

        if [ -n "$last_id" ] && [ "$id" = "$last_id" ]; then
            same_run=$((same_run + 1))
        else
            [ -n "$last_id" ] && changed=$((changed + 1))
            same_run=1
        fi
        if [ "$same_run" -eq 3 ]; then
            same3=$((same3 + 1))
            note="$note 同一個 id 連續 3 次（App 會顯示相機沒有更新）"
        fi
        if [ -n "$last_id" ] && [ -n "$id" ] && [ "$id" -lt "$last_id" ]; then
            note="$note id 變小"
        fi
        [ -n "$id" ] && last_id=$id
        max_t=$(awk -v a="$max_t" -v b="$t" 'BEGIN { print (b > a) ? b : a }')
    elif [ "$code" = "000" ]; then
        bad=$((bad + 1)); note="連不到（逾時或沒連上熱點）"
    else
        bad=$((bad + 1)); note="HTTP $code"
    fi

    # 開機秒數變小 = ESP32 重開過
    if [ -n "$up" ] && [ -n "$last_up" ] && [ "$up" -lt "$last_up" ]; then
        reboot=$((reboot + 1)); note="$note ESP32 重開過"
    fi
    [ -n "$up" ] && last_up=$up

    echo "$now,$i,$code,$id,$res,$size,$t,$up,$f,$note" >> "$LOG"
    printf '%s  第 %d/%d 次  HTTP %s  X-Frame-Id=%s  %s  %s bytes  %s 秒  %s\n' \
        "$now" "$i" "$COUNT" "$code" "${id:--}" "${res:--}" "$size" "$t" "$note"

    if [ "$i" -lt "$COUNT" ]; then
        wait_s=$((INTERVAL - ($(date +%s) - start)))
        [ "$wait_s" -gt 0 ] && sleep "$wait_s"
    fi
done

echo
echo "================ 測試結果 ================"
echo "抓取 ${COUNT} 次：成功 ${ok}、失敗 ${bad}"
echo "X-Frame-Id 有變：${changed} 次（共比較 $((ok > 0 ? ok - 1 : 0)) 次）"
echo "同一個 id 連續 3 次：${same3} 次"
echo "ESP32 重開：${reboot} 次"
echo "最長回應：${max_t} 秒（逾時是 5 秒）"
echo "相機拍照失敗累計：${fails:-不知道}"
echo "解析度（契約是 ${EXPECT_RES}）："
[ -f "$TMP/res.txt" ] && sort "$TMP/res.txt" | uniq -c | awk '{ print "  " $2 "：" $1 " 張" }'
echo "紀錄檔：${LOG}"
if [ "$bad" -eq 0 ] && [ "$reboot" -eq 0 ] && [ "$same3" -eq 0 ] && [ "$wrong_res" -eq 0 ] &&
    [ "$ok" -ge 2 ] && [ "$changed" -ge 1 ]; then
    echo "結論：通過"
else
    echo "結論：沒通過，請看上面和紀錄檔的備註"
fi
echo "=========================================="
