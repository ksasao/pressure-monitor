#include "radio.h"

#include <Arduino.h>
#include <esp_wifi.h>

#include "config.h"

// 動いているインターフェース (ステーション、アクセスポイント) に対して f を呼ぶ
template <typename F>
static void forEachActiveInterface(F f)
{
    const wifi_mode_t m = WiFi.getMode();
    if (m & WIFI_MODE_STA) f(WIFI_IF_STA);
    if (m & WIFI_MODE_AP)  f(WIFI_IF_AP);
}

RadioInfo radioGetInfo()
{
    RadioInfo ri = { "?", 0.0f, 0 };
    char   cc[4]   = "?";
    int8_t quarter = 0;                 // 単位は 0.25 dBm
    if (esp_wifi_get_country_code(cc) == ESP_OK) {
        ri.country[0] = cc[0];          // 3 文字目は、使用環境を表す文字なので省く
        ri.country[1] = cc[1];
        ri.country[2] = '\0';
    }
    if (esp_wifi_get_max_tx_power(&quarter) == ESP_OK) ri.maxTxDbm = quarter / 4.0f;
    forEachActiveInterface([&](wifi_interface_t ifx) {
        wifi_bandwidth_t bw;
        if (esp_wifi_get_bandwidth(ifx, &bw) != ESP_OK) return;
        ri.bandwidthMhz = max(ri.bandwidthMhz, (bw == WIFI_BW_HT40) ? 40 : 20);
    });
    return ri;
}

bool radioBegin(wifi_power_t maxPower)
{
    // 国コードを先に設定する (国の設定にも送信出力の項目があるため、出力は後から設定する)。
    // 第 2 引数の false は、接続先のルーターが通知する国の情報に従わず、常に WIFI_COUNTRY を使う指定
    const esp_err_t errCountry = esp_wifi_set_country_code(WIFI_COUNTRY, false);

    // WiFi.setTxPower() は、起動のイベントが処理されるまで、何も設定せずに false を返す。
    // WiFi.mode() の直後でも確実に設定できるように、ESP-IDF の関数を直接呼ぶ
    const esp_err_t errPower = esp_wifi_set_max_tx_power((int8_t)maxPower);

    // 40MHz 幅では、認証値も出力の上限も 20MHz 幅と異なるため、20MHz 幅に固定する (既定は 40MHz)
    esp_err_t errBandwidth = ESP_OK;
    forEachActiveInterface([&](wifi_interface_t ifx) {
        const esp_err_t e = esp_wifi_set_bandwidth(ifx, WIFI_BW_HT20);
        if (e != ESP_OK) errBandwidth = e;
    });

    // 設定された値を読み戻して、シリアルに出す
    const RadioInfo ri = radioGetInfo();
    Serial.printf("# radio: country %s, max tx power %.2f dBm, bandwidth %d MHz\n",
                  ri.country, ri.maxTxDbm, ri.bandwidthMhz);

    if (errCountry != ESP_OK) {
        Serial.printf("# radio: set country FAILED (%s)\n", esp_err_to_name(errCountry));
    }
    if (errPower != ESP_OK) {
        Serial.printf("# radio: set tx power FAILED (%s)\n", esp_err_to_name(errPower));
    }
    if (errBandwidth != ESP_OK) {
        Serial.printf("# radio: set bandwidth FAILED (%s)\n", esp_err_to_name(errBandwidth));
    }
    return errCountry == ESP_OK && errPower == ESP_OK && errBandwidth == ESP_OK;
}
