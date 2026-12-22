// 無線の送信出力と国コード。
//
// ESP32-C3 の送信出力の既定の上限は 20 dBm で、日本の工事設計認証 (技適) の条件に合わせた値では
// ありません。国コードを設定しても、送信出力は自動では下がりません。そのため、Wi-Fi を使う
// 全ての経路 (設定モード、送信、ハブ) で、起動の直後に radioBegin() を呼びます。
#pragma once

#include <WiFi.h>

// 国コード (config.h の WIFI_COUNTRY) と送信出力の上限を設定する。
// WiFi.mode() の直後、WiFi.softAP() や WiFi.begin() の前に呼ぶ。失敗したら false
bool radioBegin(wifi_power_t maxPower);

// Wi-Fi のドライバから読み戻した、今の設定
struct RadioInfo {
    char  country[3];                   // 国コード (2 文字)。読めないときは "?"
    float maxTxDbm;                     // 送信出力の上限 [dBm]
};
RadioInfo radioGetInfo();
