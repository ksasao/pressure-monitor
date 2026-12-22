/*
 * PressureMonitor - bring-up sketch (FastLED 版 / 30Hz インタラクティブ)
 *
 *   MCU    : ESP32-C3 (native USB CDC)
 *   Sensor : BMP581  (I2C, SDO=GND -> 0x46)
 *   LED    : WS2812B-V6 x5 (GPIO10 -> R8 330R -> LED1.DIN)
 *
 * 必要ライブラリ (Arduino IDE: ライブラリマネージャ)
 *   - "SparkFun BMP581 Arduino Library"
 *   - "FastLED"   3.7.0 以降を推奨
 *   - "ESP Async WebServer"  (ESP32Async 製。設定モードの Web サーバ)
 *   - "Async TCP"            (ESP32Async 製)
 *
 * ボード設定 (Arduino IDE)
 *   Board            : ESP32C3 Dev Module
 *   USB CDC On Boot  : Enabled      <-- Disabled だと Serial が出ません
 *   Partition Scheme : No OTA (2MB APP/2MB SPIFFS)
 *                                   <-- 既定 (1.2MB APP) だと、プログラムが入りません。
 *                                       SPIFFS の領域 (約 1.9MB) を、基板の中への記録に使います (devlog.h)
 *   Flash Size       : 4MB (32Mb)   <-- 既定のまま
 *
 * --- 動作 ---
 * 約 30Hz (33ms 周期) で、センサの読み取り -> HPF -> 色 -> LED 表示 -> ログ を
 * 1 本のティックで通します。間にバッファを挟まないので、センサの変化は
 * 最大 33ms で LED に出ます。平滑化フィルタは HPF だけです。
 * 気圧の値 (1 LSB = 1/64 Pa) を、整数のまま 1 次ハイパスフィルタに通し、
 * 変化の向きと大きさを、LED の色と明るさにします
 * (high_pass_filter.h、palette.h)。
 *
 * --- 設定モード (Wi-Fi) ---
 * BOOT ボタンを 1.5 秒以上長押しして離すと、再起動して設定モードになります。
 * Wi-Fi のアクセスポイントを立ち上げ、スマホから感度などを変更できます (portal.h)。
 *   SSID / パスワード : config.h の AP_SSID / AP_PASSWORD (既定はパスワードなし)
 *   アドレス           : http://192.168.4.1/
 * 設定ページの「保存して終了」、もう一度の長押し、または一定時間の無操作で、
 * 再起動して通常モードに戻ります。通常モードでは、役割が「単体」なら Wi-Fi を初期化しないので、
 * 無線は完全にオフです。
 *
 * --- 複数台の表示 (ESP-NOW) ---
 * 設定ページで、役割を「送信」「ハブ」にすると、送信の装置の気圧のデータを、ハブが集めて、
 * スマホのブラウザに表示します (link.h、hub.h)。
 *
 * --- ファイル構成 ---
 *   esp32c3-bmp581.ino  setup() と loop()。各モジュールをつなぐ
 *   config.h            調整できる定数、ピン割り当て
 *   version.h           ファームウェアのバージョン (リリース日。リリースのスクリプトが書き換える)
 *   settings.*          設定値 (設定モードで変更・保存できる値)
 *   boot.*              リセットの理由、通常モード / 設定モードの切り替え
 *   sensor.*            気圧センサ BMP581
 *   high_pass_filter.*  ハイパスフィルタ (class HighPassFilter)
 *   modes.*             表示モード (標準 / ドライブ / カスタム / 固定色) と、感度
 *   palette.*           変化量から色への変換、HSV から色への変換
 *   display.*           LED の表示
 *   button.*            ボタン (class Button。短押し / 長押し)
 *   battery.*           電池電圧
 *   sound.*             音 (Qwiic の Modulino Buzzer。LED の色の変化に合わせて鳴らす)
 *   logging.*           シリアルへの出力 (class SerialLog) と性能計測 (class PerfStats)
 *   power.*             省電力 (USB が接続されていないときの、ライトスリープ)
 *   settings_page.*     設定ページの HTML と、状況の JSON
 *   portal.*            設定モードの Wi-Fi / DNS / Web サーバ
 *   monitor_page.*      設定モードで最初に開くページ (気圧の絶対値、変化量、グラフ)
 *   devlog.*            基板の中への記録 (フラッシュ。表示ページから操作し、CSV でダウンロード)
 *   link.*              複数台の表示。ESP-NOW の送信と、パケットの形式
 *   hub.*               ハブ (受信したデータを、スマホのブラウザへ送る)
 *   hub_page.*          ハブの表示ページ (HTML とスクリプト)
 *   led_types.h         FastLED の型を使うためのヘッダ
 */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <stdarg.h>
#include <time.h>

#include "config.h"
#include "version.h"
#include "settings.h"
#include "boot.h"
#include "sensor.h"
#include "high_pass_filter.h"
#include "palette.h"
#include "modes.h"
#include "display.h"
#include "button.h"
#include "battery.h"
#include "sound.h"
#include "logging.h"
#include "portal.h"
#include "power.h"
#include "radio.h"
#include "link.h"
#include "hub.h"
#include "devlog.h"

// 表示モード (modes.h): 0 = 標準, 1 = ドライブ, 2 = カスタム, 3 = 固定色。電源を切っても残る
// 今のモードは g_set.mode が持つ (設定ページからも変えられるため、ここでは複製しない)
static inline uint8_t currentMode() { return (uint8_t)g_set.mode; }
static bool     g_modeDirty = false;       // モードを切り替えたが、まだ保存していない

// BOOT ボタンを押したときの、モード番号の表示時間 [ms]
static const uint32_t MODE_NUMBER_MS = 2000;

// 固定色モードの、フィルタの出力 (-1000〜1000。標準モードの感度)。明度に反映する
static int32_t  g_solidLevel   = 0;
static float    g_lastHpa      = NAN;     // 最後に読んだ気圧と温度 (シリアルの status コマンド)
static float    g_lastTempC    = NAN;

static bool     g_sensorReady  = false;
static uint8_t  g_shiftCount   = 0;
static bool     g_holdFeedback = false;    // BOOT 長押し中 (描画を止めて合図を出す)

static uint32_t g_lastTick  = 0;
static uint32_t g_lastBatMs = 0;           // 最後に電池電圧を出力した時刻

// 機能ごとのインスタンス。
// Qwiic に別のセンサを足すときは、センサごとに HighPassFilter を作り、
// 同じ SerialLog に、そのセンサの CSV の行を書きます
static HighPassFilter g_pressureHpf;                    // 気圧のハイパスフィルタ
static int32_t  g_smoothAcc    = 0;                     // 表示に使う変化量 x 256 (ドライブで保持する)
static Button         g_bootButton(PIN_BOOT, LONG_PRESS_MS, FACTORY_RESET_PRESS_MS);
static SerialLog      g_log;
static PerfStats      g_perf;

// BOOT ボタン (どちらも、ボタンを離したときに動作する)
//   短押し : 今のモードの番号を、番号の数だけ LED を青で点灯して知らせる (2 秒間)。
//            その 2 秒の間に、続けて押すと、次のモードに切り替わる (4 の次は 1)
//   長押し : 設定モード (Wi-Fi) と通常モードを切り替え
//   20 秒押し続ける : 全ての LED を赤で 1 秒間点滅したあと、設定を全て初期値に戻して、再起動
//
// 切り替えは再起動で行う。ボタンを押したまま再起動すると、IO9 が Low のまま
// リセットされて、書き込みモード (ダウンロードモード) に入ってしまうため、
// 必ず離してから再起動する。
// 長押しが成立した (1.5 秒たった) ときは、LED を水色にして合図する
// 設定を全て初期値に戻して、再起動する (BOOT ボタンを 20 秒押し続けたとき)
static void factoryReset()
{
    Serial.println(F("# BOOT held 20 s: factory reset"));

    // 全ての LED を赤で点滅 (250ms ごとに点灯と消灯)
    const uint32_t startMs = millis();
    bool on = false;
    while (millis() - startMs < FACTORY_RESET_BLINK_MS) {
        on = !on;
        displayFill(on ? CRGB(ERROR_VALUE, 0, 0) : CRGB::Black);
        delay(250);
    }
    displayFill(CRGB::Black);

    settingsFactoryReset();
    Serial.println(F("# all settings reset to default"));

    // ボタンを押したまま再起動すると、書き込みモードに入ってしまうので、離されるまで待つ
    while (g_bootButton.isDown()) delay(10);
    delay(50);                          // チャタリングが収まるまで
    bootRebootInto(false);
}

// 短押し: モードの番号を見せる。番号の表示中なら次のモードへ (表示していなければ、今の番号を見せるだけ)
static void shortPress()
{
    if (displayModeNumberActive()) {
        g_set.mode = (g_set.mode + 1) % MODE_COUNT;
        g_modeDirty = true;
        Serial.printf("# mode -> %u (%s)\n", currentMode() + 1, modeName(currentMode()));
    }
    displayShowModeNumber(currentMode() + 1, MODE_NUMBER_MS);
}

static void handleButton()
{
    switch (g_bootButton.poll()) {
        case BTN_LONG_REACHED:
            g_holdFeedback = true;              // 描画を止めて、水色のままにする
            Serial.println(F("# BOOT long press detected"));
            displayFill(CRGB(0, 50, 50));
            break;

        case BTN_VERY_LONG_REACHED:
            factoryReset();             // 戻らない (再起動する)
            break;

        case BTN_LONG_RELEASED:
            g_holdFeedback = false;
            bootRebootInto(!bootIsSettingsMode());
            break;

        case BTN_SHORT:
            g_holdFeedback = false;
            shortPress();
            break;

        default:
            break;
    }
}

// status コマンドの 1 行 ("# status <名前>=<値>")。ふだんのログは、送信のバッファに入りきらない行を
// 捨てるが、この出力はまとめて読みたいので、空くまで少し待つ (1 行あたり最大 200ms)
static void statusLine(const char *key, const char *fmt, ...)
{
    char buf[160];
    int n = snprintf(buf, sizeof(buf), "# status %s=", key);
    va_list ap;
    va_start(ap, fmt);
    if (n > 0 && n < (int)sizeof(buf)) n += vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(buf) - 2) n = sizeof(buf) - 2;
    buf[n++] = '\n';
    buf[n]   = '\0';
    const uint32_t t0 = millis();
    while (Serial.availableForWrite() < n && millis() - t0 < 200) delay(1);
    Serial.write((const uint8_t *)buf, n);
}

// 今の設定、Wi-Fi・無線の状態、基板の中の記録などを、まとめて出す (シリアルの status コマンド)。
// Wi-Fi のパスワードは出さない (設定されているかだけ)
static void printStatus()
{
    const uint32_t now = millis();
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);

    // 装置
    statusLine("firmware", "%s", FIRMWARE_VERSION);
    statusLine("name", "%s", settingsNodeName().c_str());
    statusLine("mac", "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    statusLine("boot_mode", "%s", bootIsSettingsMode() ? "settings" : "normal");
    statusLine("reset_reason", "%s", bootResetReasonName());
    statusLine("uptime_s", "%lu", (unsigned long)(now / 1000));
    statusLine("brownouts", "%lu", (unsigned long)settingsBrownoutCount());
    statusLine("free_heap", "%lu", (unsigned long)ESP.getFreeHeap());
    statusLine("cpu_mhz", "%lu", (unsigned long)getCpuFrequencyMhz());
    statusLine("battery_mv", "%lu", (unsigned long)batteryLastMilliVolts());
    {
        char b[128];
        batteryDescribe(b, sizeof(b));
        statusLine("battery", "%s", b);
    }
    statusLine("usb_host", "%s", powerHostPresent(now) ? "yes" : "no");
    statusLine("usb_power", "%s", powerUsbPowered() ? "yes" : "no");     // IO3 (V1.0 の基板は常に no)

    // センサ
    statusLine("sensor", "%s", g_sensorReady ? "ok" : "not_found");
    if (g_sensorReady) {
        statusLine("pressure_hpa", "%.4f", g_lastHpa);
        statusLine("temperature_c", "%.2f", g_lastTempC);
    }

    // 表示モードと、その感度 (標準・ドライブは modes.cpp の値、カスタムは設定の値)
    const SenseParams p = modeSense(currentMode());
    statusLine("display_mode", "%u %s", currentMode() + 1, modeName(currentMode()));
    statusLine("sense", "limit=%ld range=%ld hpf_shift=%ld trail_step=%ld hold_shift=%ld scale=%s",
               (long)p.deltaLimit, (long)p.deltaRange, (long)p.hpfShift, (long)p.trailStepTicks,
               (long)p.holdShift, p.logScale ? "log" : "linear");

    // 保存されている設定
    statusLine("settings.custom", "limit=%ld range=%ld hpf_shift=%ld trail_step=%ld",
               (long)g_set.deltaLimit, (long)g_set.deltaRange, (long)g_set.hpfShift,
               (long)g_set.trailStepTicks);
    statusLine("settings.brightness", "%ld", (long)g_set.brightness);
    statusLine("settings.solid", "hue=%ld sat=%ld val=%ld val_mod=%ld",
               (long)g_set.hue, (long)g_set.sat, (long)g_set.val, (long)g_set.valMod);
    statusLine("settings.sound", "%ld pitch=%ld (buzzer %s)", (long)g_set.sound, (long)g_set.soundPitch,
               soundAvailable() ? "found" : "not_found");
    statusLine("settings.role", "%s group=%ld hub_channel=%ld", linkRoleName((uint8_t)g_set.role),
               (long)g_set.group, (long)g_set.hubChannel);
    statusLine("settings.hub_wifi", "ssid=%s password=%s", g_set.wifiSsid,
               g_set.wifiPass[0] ? "(set)" : "(empty)");

    // Wi-Fi と、複数台の表示の無線 (ESP-NOW)
    const wifi_mode_t wm = WiFi.getMode();
    if (wm == WIFI_MODE_NULL) {
        statusLine("wifi", "off");
    } else {
        const RadioInfo ri = radioGetInfo();
        statusLine("wifi.radio", "country=%s max_tx_dbm=%.2f bandwidth_mhz=%d", ri.country, ri.maxTxDbm,
                   ri.bandwidthMhz);
        if (wm == WIFI_AP || wm == WIFI_AP_STA) {
            statusLine("wifi.ap", "ssid=%s ip=%s channel=%d stations=%d", WiFi.softAPSSID().c_str(),
                       WiFi.softAPIP().toString().c_str(), WiFi.channel(), WiFi.softAPgetStationNum());
        }
        if (wm == WIFI_STA || wm == WIFI_AP_STA) {
            if (WiFi.status() == WL_CONNECTED) {
                statusLine("wifi.sta", "connected ssid=%s ip=%s channel=%d rssi=%d", WiFi.SSID().c_str(),
                           WiFi.localIP().toString().c_str(), WiFi.channel(), WiFi.RSSI());
            } else {
                statusLine("wifi.sta", "not_connected channel=%d", WiFi.channel());
            }
        }
    }
    statusLine("espnow", "%s", linkRadioOn() ? "on" : "off");

    // 基板の中の記録
    DevlogInfo li;
    devlogGetInfo(li);
    statusLine("log.area", "%s used=%lu total=%lu (%lu%%)", li.available ? "ok" : "none",
               (unsigned long)li.usedBytes, (unsigned long)li.partitionBytes,
               li.partitionBytes ? (unsigned long)((uint64_t)li.usedBytes * 100 / li.partitionBytes) : 0UL);
    statusLine("log.state", "%s", li.endReason);
    if (li.hasLog) {
        // 記録を始めた日時 (スマホのタイムゾーン)
        const time_t t = (time_t)((li.startEpochMs - (int64_t)li.tzMin * 60000) / 1000);
        struct tm tm;
        gmtime_r(&t, &tm);
        const int32_t off = -li.tzMin;
        statusLine("log.start", "%04d-%02d-%02d %02d:%02d:%02d UTC%c%02ld:%02ld", tm.tm_year + 1900,
                   tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, off < 0 ? '-' : '+',
                   (long)(abs(off) / 60), (long)(abs(off) % 60));
        if (li.intervalMs == 0) statusLine("log.interval", "1/30s");
        else                    statusLine("log.interval", "%lus (average)", (unsigned long)(li.intervalMs / 1000));
        // 記録できる残りの時間 (サンプル数と間隔から)
        const uint32_t rest = li.capacity > li.samples ? li.capacity - li.samples : 0;
        const float restS = rest * (li.intervalMs ? li.intervalMs / 1000.0f : li.sensorPeriodUs / 1e6f);
        statusLine("log.samples", "%lu capacity=%lu remaining=%.1fh", (unsigned long)li.samples,
                   (unsigned long)li.capacity, restS / 3600.0f);
        statusLine("log.format", "v%u", li.version);
        if (li.version >= 3) {
            statusLine("log.recorded_as", "name=%s role=%s mode=%u wifi=%s", li.name, linkRoleName(li.role),
                       li.mode + 1, li.wifiOff ? "off" : "on");
        }
    }
    statusLine("sensor_period_us", "%.1f (%s)", li.sensorPeriodUs, li.sensorPeriodSource);
    statusLine("end", "ok");
}

// シリアルに、全て書き終えるまで待って書く (ふだんのログと違い、捨てない)。
// 2 秒進まなければ (PC が読んでいない)、あきらめて false
static bool serialWriteAll(const uint8_t *p, size_t n)
{
    uint32_t last = millis();
    while (n > 0) {
        const int room = Serial.availableForWrite();
        if (room > 0) {
            const size_t w = Serial.write(p, min((size_t)room, n));
            p += w;
            n -= w;
            if (w > 0) last = millis();
        } else {
            if (millis() - last > 2000) return false;
            delay(1);
        }
    }
    return true;
}

static void serialPrintAll(const char *s)
{
    serialWriteAll((const uint8_t *)s, strlen(s));
}

static void serialDumpBegin(uint32_t total)
{
    char buf[40];
    snprintf(buf, sizeof(buf), "# dump: begin %lu\n", (unsigned long)total);
    serialPrintAll(buf);
}

// 記録を、/log.bin と同じ形のまま、シリアルで送る (dump コマンド)。
//   # dump: begin <バイト数>\n、<バイト数> バイトのデータ、\n# dump: end <バイト数> crc32=<8 桁>\n
// 送っている間は、ループが止まる (2MB で数秒〜十数秒)。センサの FIFO (約 1 秒分) があふれるので、
// 記録中は送らない (先に stop する)
static void serialDump()
{
    if (devlogRecording()) {
        serialPrintAll("# dump: error recording (stop first)\n");
        return;
    }
    uint32_t bytes = 0, crc = 0;
    if (!devlogDump(serialDumpBegin, serialWriteAll, bytes, crc)) {
        serialPrintAll(bytes == 0 && !devlogAvailable() ? "# dump: error no_log_area\n" : "# dump: error no_log_or_write\n");
        return;
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "\n# dump: end %lu crc32=%08lx\n", (unsigned long)bytes, (unsigned long)crc);
    serialPrintAll(buf);
}

// 記録を始める (start コマンド)。start <間隔 [ms]> <PC の時計 (UNIX 時刻 [ms])> <タイムゾーン [分]>
//   間隔: 0 = 1/30 秒、1000 = 1 秒、30000 = 30 秒 (その間の平均)
//   タイムゾーン: JavaScript の Date.getTimezoneOffset() と同じ (JST は -540)
// 今のモードのまま記録する (通常モードなら Wi-Fi オフ、設定モードなら Wi-Fi のまま)。再起動はしない
static void serialRecStart(char *args[3])
{
    const long    iv = args[0] ? strtol(args[0], nullptr, 10) : -1;
    const int64_t t  = args[1] ? strtoll(args[1], nullptr, 10) : 0;
    const long    tz = args[2] ? strtol(args[2], nullptr, 10) : 0;
    if (!(iv == 0 || iv == 1000 || iv == 30000) || t < 1600000000000LL || tz < -900 || tz > 900) {
        serialPrintAll("# rec: error usage: start <interval_ms 0|1000|30000> <epoch_ms> <tz_min>\n");
        return;
    }
    if (!devlogAvailable()) {
        serialPrintAll("# rec: error no_log_area\n");
        return;
    }
    if (g_set.role != LINK_ROLE_STANDALONE) {
        // 送信・ハブのときは、ESP-NOW の無線が動き続け、ライトスリープに入らない (電池の消費が大きい)
        char buf[96];
        snprintf(buf, sizeof(buf), "# rec: warning role=%s (radio stays on; battery drains faster)\n",
                 linkRoleName((uint8_t)g_set.role));
        serialPrintAll(buf);
    }
    serialPrintAll("# rec: start requested\n");
    // 通常モードなら、Wi-Fi をオフにして記録したことになる (記録の wifi=off)。再起動はしない
    devlogRequestStart(t, (int32_t)tz, !bootIsSettingsMode(), (uint32_t)iv);
}

// シリアルからの操作 (BOOT ボタンの操作の代わり。試験や、ボタンを押しにくいときに使う)。
// 1 行に 1 つのコマンド (大文字・小文字は区別しない)。工場出荷時に戻す操作 (超長押し) はない
//   settings : 設定モード (Wi-Fi) で再起動する
//   normal   : 通常モードで再起動する
//   long     : 長押しと同じ (設定モードと通常モードを切り替える)
//   short    : 短押しと同じ (モードの番号を見せる。見せている間なら、次のモードへ)
//   status   : 今の設定、Wi-Fi・無線の状態、記録の量などを、まとめて出す ("# status 名前=値" の行)
//   start <間隔 ms> <時刻 ms> <タイムゾーン 分> : 記録を始める (serialRecStart)
//   stop <時刻 ms> : 記録を止める (PC の時計で、基板の時計のずれを補正する)
//   clear    : 記録を消去する
//   dump     : 記録を /log.bin と同じ形で送る (serialDump。PC で CSV に戻す: tools/serial-command.py)
//   batsim <mV> : 試験用。電池電圧の代わりに、この値を使う (0 でやめる)。電池切れの動作を確かめる
//   set <名前> <値> : 設定を 1 つ変えて保存する (設定ページの代わり。serialSet)。set だけなら一覧
//   defaults : 設定を既定値に戻して保存する (設定ページの「初期値に戻す」と同じ)
//   help     : コマンドの一覧
//
// 設定の名前 (set)。値はすぐに表示に反映し、保存する (記録中でも変えられる。記録は止まらない)
//   bright  明るさの最大値 0〜255          mode   表示モード 1〜4
//   hue     固定色の色相 0〜359             sat    固定色の彩度 0〜100 (0 = 白)
//   val     固定色の明度 0〜100             vmod   固定色の明度への気圧の反映 0〜100
//   limit, range, hpf, trail  カスタムの感度 (settings.h)
//   sound   音色 0〜2                       spitch 音の高さ 0〜3
//   name    装置の名前 (空なら初期値)
//   role    役割 0〜2 (単体・送信・ハブ)     group  グループ番号 1〜255
//   hubch   ハブのチャンネル 1〜13          ssid, pass  ハブの接続先の Wi-Fi
//   (role、hubch、ssid、pass は、再起動すると有効になる)
struct SerialSetKey {
    const char *name;
    int32_t    *value;      // 数値の設定。文字列の設定は nullptr
    bool        reboot;     // 再起動すると有効になる
};

static const SerialSetKey SERIAL_SET_KEYS[] = {
    { "bright", &g_set.brightness,     false },
    { "mode",   &g_set.mode,           false },     // 1〜4 で受け取る (内部は 0〜3)
    { "hue",    &g_set.hue,            false },
    { "sat",    &g_set.sat,            false },
    { "val",    &g_set.val,            false },
    { "vmod",   &g_set.valMod,         false },
    { "limit",  &g_set.deltaLimit,     false },
    { "range",  &g_set.deltaRange,     false },
    { "hpf",    &g_set.hpfShift,       false },
    { "trail",  &g_set.trailStepTicks, false },
    { "sound",  &g_set.sound,          false },
    { "spitch", &g_set.soundPitch,     false },
    { "role",   &g_set.role,           true  },
    { "group",  &g_set.group,          false },
    { "hubch",  &g_set.hubChannel,     true  },
    { "name",   nullptr,               false },
    { "ssid",   nullptr,               true  },
    { "pass",   nullptr,               true  },
};

static void printSettingsLine()
{
    Serial.printf("# settings: bright=%ld mode=%ld hue=%ld sat=%ld val=%ld vmod=%ld"
                  " limit=%ld range=%ld hpf=%ld trail=%ld sound=%ld spitch=%ld"
                  " role=%ld group=%ld hubch=%ld name=%s ssid=\"%s\" pass=%s\n",
                  (long)g_set.brightness, (long)g_set.mode + 1, (long)g_set.hue, (long)g_set.sat,
                  (long)g_set.val, (long)g_set.valMod, (long)g_set.deltaLimit, (long)g_set.deltaRange,
                  (long)g_set.hpfShift, (long)g_set.trailStepTicks, (long)g_set.sound,
                  (long)g_set.soundPitch, (long)g_set.role, (long)g_set.group, (long)g_set.hubChannel,
                  settingsNodeName().c_str(), g_set.wifiSsid, g_set.wifiPass[0] ? "(set)" : "(empty)");
}

// set <名前> <値>。値は、範囲に収めてから保存する (設定ページの「保存」と同じ)。
// 文字列 (name、ssid、pass) は、行の残り全部を値にする (空白を含められる。大文字・小文字もそのまま)
static void serialSet(char *key, char *value)
{
    if (!key) {
        printSettingsLine();
        return;
    }
    for (char *k = key; *k; k++) *k = (char)tolower(*k);
    const SerialSetKey *e = nullptr;
    for (const SerialSetKey &k : SERIAL_SET_KEYS) {
        if (strcmp(k.name, key) == 0) { e = &k; break; }
    }
    if (!e) {
        Serial.printf("# set: error unknown key %s\n", key);
        return;
    }
    // 前後の空白を除く
    if (!value) value = (char *)"";
    while (*value == ' ' || *value == '\t') value++;
    for (size_t n = strlen(value); n > 0 && (value[n - 1] == ' ' || value[n - 1] == '\t'); n--) value[n - 1] = '\0';

    const int32_t oldMode = g_set.mode;
    if (e->value) {
        char *end = nullptr;
        const long v = strtol(value, &end, 10);
        if (*value == '\0' || (end && *end != '\0')) {
            Serial.printf("# set: error %s needs a number\n", key);
            return;
        }
        *e->value = (e->value == &g_set.mode) ? (int32_t)(v - 1) : (int32_t)v;
    } else if (strcmp(key, "name") == 0) {
        settingsCopyName(g_set.nodeName, strcmp(value, settingsDefaultNodeName().c_str()) == 0 ? "" : value,
                         NODE_NAME_MAX);
    } else if (strcmp(key, "ssid") == 0) {
        strlcpy(g_set.wifiSsid, value, sizeof(g_set.wifiSsid));
    } else {
        strlcpy(g_set.wifiPass, value, sizeof(g_set.wifiPass));
    }
    settingsClamp();
    settingsSave();
    if (g_set.mode != oldMode) {
        settingsSaveMode();
        Serial.printf("# mode -> %ld (%s) [serial]\n", (long)g_set.mode + 1, modeName((uint8_t)g_set.mode));
    }
    if ((e->value == &g_set.sound || e->value == &g_set.soundPitch) && g_set.sound != SOUND_OFF) {
        soundRequestPreview();      // 設定ページと同じく、試しに鳴らす
    }
    Serial.printf("# set: ok %s%s\n", key, e->reboot ? " (takes effect after restart)" : "");
    printSettingsLine();
}

static void handleSerialCommand()
{
    // 大文字・小文字は、コマンドと set の名前だけ区別しない (装置の名前や Wi-Fi のパスワードは、そのまま)
    static char    line[160];
    static uint8_t len = 0;
    while (Serial.available() > 0) {
        const int c = Serial.read();
        if (c < 0) break;
        if (c != '\r' && c != '\n') {
            if (len < sizeof(line) - 1) line[len++] = (char)c;
            continue;
        }
        if (len == 0) continue;
        line[len] = '\0';
        len = 0;
        char *cmd = strtok(line, " \t");
        if (!cmd) continue;
        for (char *k = cmd; *k; k++) *k = (char)tolower(*k);
        if (strcmp(cmd, "set") == 0) {
            char *key = strtok(nullptr, " \t");
            serialSet(key, key ? strtok(nullptr, "") : nullptr);
            continue;
        }
        // コマンドと引数に分ける (引数は 3 個まで)
        char *args[3] = { nullptr, nullptr, nullptr };
        for (uint8_t i = 0; i < 3; i++) args[i] = strtok(nullptr, " \t");
        if (strcmp(cmd, "defaults") == 0) {
            settingsReset();
            settingsClamp();
            Serial.println(F("# set: ok defaults"));
            printSettingsLine();
        } else if (strcmp(cmd, "start") == 0) {
            serialRecStart(args);
        } else if (strcmp(cmd, "stop") == 0) {
            // スマホの代わりに、PC の時計を受け取る (基板の時計のずれを補正する)。なければ補正しない
            const int64_t t = args[0] ? strtoll(args[0], nullptr, 10) : 0;
            Serial.println(F("# rec: stop requested"));
            devlogRequestStop(t > 0 ? t : 0);
        } else if (strcmp(cmd, "clear") == 0) {
            Serial.println(F("# rec: clear requested"));
            devlogRequestClear();
        } else if (strcmp(cmd, "dump") == 0) {
            serialDump();
        } else if (strcmp(cmd, "settings") == 0) {
            Serial.println(F("# serial: settings"));
            bootRebootInto(true);
        } else if (strcmp(cmd, "normal") == 0) {
            Serial.println(F("# serial: normal"));
            bootRebootInto(false);
        } else if (strcmp(cmd, "long") == 0) {
            Serial.println(F("# serial: long press"));
            bootRebootInto(!bootIsSettingsMode());
        } else if (strcmp(cmd, "short") == 0) {
            Serial.println(F("# serial: short press"));
            shortPress();
        } else if (strcmp(cmd, "status") == 0) {
            printStatus();
        } else if (strcmp(cmd, "batsim") == 0) {
            // 試験用: 電池電圧の代わりに、この値 [mV] を使う (0 でやめる)。すぐに判定する
            const long mv = args[0] ? strtol(args[0], nullptr, 10) : 0;
            batterySimulate(mv > 0 ? (uint32_t)mv : 0);
            Serial.printf("# battery: simulate %ld mV\n", mv > 0 ? mv : 0L);
            g_lastBatMs = millis() - BATTERY_INTERVAL_MS;   // 次のティックで測って判定する
        } else {
            Serial.println(F("# serial commands: settings, normal, long, short, status, "
                             "start <interval_ms> <epoch_ms> <tz_min>, stop <epoch_ms>, clear, dump, "
                             "batsim <mV> (0 = off), set <key> <value>, defaults, help"));
        }
    }
}

// 固定色モードの色。設定した明度に、フィルタの出力 x 反映量 (valMod) を足す。
// 気圧が上がると (+) 明るく、下がると (-) 暗くなる。結果は 0〜100 % に収める
// (明るさの最大値 brightness は掛けない)
//   明度 [0.1 %] = val x 10 + valMod x (フィルタの出力 -1000〜1000) / 100
static CRGB solidColor()
{
    const int32_t v = g_set.val * 10 + (g_set.valMod * g_solidLevel) / 100;
    return hsvToColorFine(g_set.hue, g_set.sat, v);     // 0〜1000 に収める
}

// 気圧の CSV を 1 行出す (LOG_EVERY_N ティックに 1 回)
//   millis,pressure_hPa,raw,hpf,temperature_C,altitude_m,led_value,battery_mV
// battery_mV は最後に測った電池電圧 (BATTERY_INTERVAL_MS ごとに測る)。毎行、その値を出す。
// hpf は、表示に使う変化量 (ドライブモードでは、小さくなるときにゆっくり戻した値)
static void logPressure(uint32_t nowMs, const SensorSample &s, int32_t hpf, uint8_t ledValue)
{
    static uint8_t count = 0;
    if (++count < LOG_EVERY_N) return;
    count = 0;

    char buf[96];
    int len = snprintf(buf, sizeof(buf), "%lu,%.3f,%ld,%ld,%.2f,%.2f,%u,%lu\n",
                       (unsigned long)nowMs, s.hPa, (long)s.raw, (long)hpf,
                       s.tempC, s.altM, ledValue, (unsigned long)batteryLastMilliVolts());
    if (len > (int)sizeof(buf) - 1) len = sizeof(buf) - 1;   // 切り詰められた場合の保険

    g_log.writeLine(buf, (size_t)len, nowMs);
}

// 色や音に使う変化量。色の目盛りが対数のモード (ドライブ) では、deltaLogScale で直す
static int32_t scaledDelta(int32_t shown, const SenseParams &p)
{
    return p.logScale ? deltaLogScale(shown, p.deltaLimit, p.deltaRange) : shown;
}

// 変化量を、ちらつかないように保持する (ドライブモード)。絶対値が今の値以上になったら、すぐに
// その値にし (速い変化を遅らせない)、小さくなるときは、約 2^shift サンプルで、ゆっくり戻す。
// shift = 0 ならそのまま返す。保持しないモードの間も、値を追いかけておく
// (切り替えた直後に、古い値が出ないように)
static int32_t holdDelta(int32_t hpf, int32_t shift)
{
    const int32_t x = hpf * 256;            // 小数部を 8 ビット持つ
    if (shift <= 0 || abs(x) >= abs(g_smoothAcc)) {
        g_smoothAcc = x;
    } else {
        g_smoothAcc += (x - g_smoothAcc) >> shift;
    }
    return g_smoothAcc / 256;
}

// センサの FIFO にたまった値 (センサが 30Hz で測った値。たいてい 1 個、ときどき 0 個か 2 個) を、
// 古い順に 1 個ずつ HPF に通して記録する。LED1 の色などの表示は、いちばん新しい値で更新する。
// logEnabled が false (USB ホストが見えない) ときは、誰も読まないので、ログを出さない
static void sampleOnce(uint32_t nowMs, bool logEnabled)
{
    SensorSample ss[SENSOR_FIFO_DEPTH];
    uint32_t i2cUs = 0;
    SensorFifoStatus fst;
    const uint8_t count = sensorReadFifo(ss, SENSOR_FIFO_DEPTH, i2cUs, fst);

    g_perf.i2c(i2cUs);
    if (fst.status == SENSOR_I2C_ERROR) g_perf.i2cError();
    // サンプルが抜けたかもしれない: 記録の時刻を、次のサンプルで合わせ直す
    if (fst.overflow || fst.dropped) devlogMarkGap();
    if (count == 0) return;                     // まだ測っていない (LED はそのまま)

    const SenseParams p = modeSense(currentMode());
    int32_t shown = 0;
    for (uint8_t i = 0; i < count; i++) {
        const int32_t hpf = g_pressureHpf.update(ss[i].raw, p.hpfShift);
        // 表示に使う変化量。ドライブモードでは、乗り物の中の速いゆれでちらつかないように、
        // 小さくなるときだけ、ゆっくり戻す
        shown = holdDelta(hpf, p.holdShift);
        // 設定モードの表示ページのグラフへ (設定モードでなければ何もしない)
        // (いちばん新しい値は、下で表示の色と一緒に送る)
        if (i + 1 < count) {
            const CRGB c = deltaToColor(scaledDelta(shown, p), p.deltaLimit, p.deltaRange);
            portalPushSample(nowMs, ss[i].raw, shown, c.r, c.g, c.b);
        }
        // 基板の中への記録 (記録中だけ)。変化量は、保持する処理の前の値 (毎サンプルの記録の CSV で、
        // 気圧から求め直す値と同じにするため)。age は、この値のあとに測った値の数 (測った時刻を求める)
        devlogPush(ss[i].raw, p.hpfShift, ss[i].tempC, batteryLastMilliVolts(), hpf, count - 1 - i);
    }
    const SensorSample &s = ss[count - 1];      // いちばん新しい値

    portalSetSensor(s.hPa, s.tempC);            // 設定ページの表示用
    g_lastHpa   = s.hPa;
    g_lastTempC = s.tempC;
    CRGB color = deltaToColor(scaledDelta(shown, p), p.deltaLimit, p.deltaRange);

    // 固定色モードでは、フィルタの出力を明度に反映した色にする (標準モードの感度。
    // modeSense の既定)。履歴は、標準モードと同じく、5 個の LED に流れる
    if (modeIsSolid(currentMode())) {
        g_solidLevel = deltaLevel(scaledDelta(shown, p), p.deltaLimit, p.deltaRange);
        color = solidColor();
    }

    // 平滑化せずそのまま反映する (ドライブモードを除く)。ここが応答性の要です。
    displaySetHead(color);

    // 複数台の表示 (送信・ハブのとき)。固定色モードでは、表示している色を送る
    linkPush(nowMs, s, shown, color);

    // 設定モードの表示ページへ (設定モードでなければ何もしない)
    portalPushSample(nowMs, s.raw, shown, color.r, color.g, color.b);
    // 音 (Modulino Buzzer をつないでいるときだけ)。LED の色の段階が上がったときに鳴らす。
    // 固定色で、気圧の変化を明度に反映しない (valMod = 0) ときは、色が変わらないので鳴らさない
    int32_t level = deltaLevel(scaledDelta(shown, p), p.deltaLimit, p.deltaRange);
    if (modeIsSolid(currentMode())) level = (g_set.valMod > 0) ? g_solidLevel : 0;
    soundTick(nowMs, level);

    if (logEnabled) logPressure(nowMs, s, shown, colorPeak(color));
}

// ---------------------------------------------------------------- battery

// 電流の大きい使い方か (電池切れの判定の電圧を上げる)。設定モード (Wi-Fi)、無線 (送信・ハブ)、明るい固定色
static bool heavyLoad()
{
    return bootIsSettingsMode() || linkRadioOn() ||
           (modeIsSolid(currentMode()) && g_set.val >= BATTERY_HEAVY_SOLID_VAL);
}

// 電池切れ: 記録を閉じ、LED5 を紫で長く 3 回点滅して、ディープスリープに入る (戻らない)
static void lowBatteryShutdown(uint32_t mv)
{
    Serial.printf("# battery: empty (%lu mV) -> stop and deep sleep\n", (unsigned long)mv);
    if (devlogRecording()) devlogStopLowBattery();
    for (uint8_t i = 0; i < 3; i++) {
        displayShowLastOnly(REC_COLOR_LOWBAT);
        delay(LOWBAT_BLINK_MS);
        displayShowLastOnly(CRGB::Black);
        delay(LOWBAT_GAP_MS);
    }
    displayFill(CRGB::Black);
    sensorSleep();
    powerDeepSleep();
}

// 起動したときの電池の確認。足りなければ、起動せずにディープスリープに戻る (電池切れの合図を出して)。
// 電圧が下がった電池で、起動と停止を繰り返さないように。USB から給電されているときは確かめない
static void bootBatteryCheck()
{
    batteryMeasure();
    const uint32_t mv = batteryLastMilliVolts();
    if (!batteryPresent(mv) || powerUsbPowered() || mv >= batteryEmptyMv(false)) return;
    // V1.0 の基板は、USB の給電が分からないので、PC が見えるかを少し待つ
    const uint32_t t0 = millis();
    while (millis() - t0 < BATTERY_BOOT_WAIT_USB_MS) {
        if (Serial.isPlugged()) return;
        delay(10);
    }
    Serial.printf("# battery: too low to start (%lu mV < %lu mV)\n", (unsigned long)mv,
                  (unsigned long)batteryEmptyMv(false));
    lowBatteryShutdown(mv);
}

// 1 分ごと (電池電圧を測ったあと)。電池切れなら止める
static void handleBattery(uint32_t nowMs)
{
    // USB から給電されている間は判定しない (試験の値を使うときは、USB につないだままでも判定する)
    const bool skip = (powerUsbPowered() || powerHostPresent(nowMs)) && !batterySimulating();
    if (batteryUpdate(heavyLoad(), skip) == BATTERY_LEVEL_EMPTY) {
        lowBatteryShutdown(batteryLastMilliVolts());
    }
}

// ---------------------------------------------------------------- setup

void setup()
{
    // 再起動の理由と、設定モードへ入る指示かどうかを、最初に確認する
    bootDetect();
    powerReleaseHolds();            // 電池切れのディープスリープで、Low に保った LED のデータ線を離す
    batteryBegin(bootWasPowerOn()); // 電源を入れたときだけ、電池の種類を見分け直す

    // CPU クロックは、Serial / I2C / FastLED の初期化より前に決める。
    // Wi-Fi は 80MHz 以上が必要なので、設定モードのときだけ上げる
    setCpuFrequencyMhz(bootIsSettingsMode() ? SETTINGS_CPU_MHZ : CPU_MHZ);

    // 電源が入ったら、できるだけ速やかに、LED を白で全点灯する。
    // 明るさの設定だけは必要なので、先に読む (数 ms)。シリアルの接続待ち (最大 2 秒) などの
    // 前に点灯することで、電源が入ったことをすぐに知らせる
    settingsLoad();                 // 保存された設定 (なければ既定値)
    displayBegin((uint8_t)g_set.brightness);
    const uint32_t whiteStartMs = millis();

    g_log.begin();

    Serial.println();
    Serial.println(F("=== PressureMonitor " FIRMWARE_VERSION " ==="));
    Serial.printf("# reset reason: %s%s\n", bootResetReasonName(),
                  bootIsSettingsMode() ? " -> settings mode" : "");

    // 電源の落ち込みによるリセットは、累計を残しておく (設定ページで確認できる)
    if (bootWasBrownout()) {
        settingsAddBrownout();
        Serial.printf("# brownout reset detected (total %lu)\n",
                      (unsigned long)settingsBrownoutCount());
    }

    g_bootButton.begin();
    powerBegin();                   // IO3 (TPS2116 の ST) で、USB の給電を見る

    // 白の点灯を、最低でも BOOT_WHITE_MS は見せてから、自己診断に進む
    while ((millis() - whiteStartMs) < BOOT_WHITE_MS) delay(10);
    displaySelfTest();

    // 設定モードは、センサの有無にかかわらず Wi-Fi を起動する
    // (Wi-Fi が回路で動くかの確認が目的のため)
    // 通常モードでは、役割が送信・ハブのときだけ、無線を起動する (link.h)
    // 基板の中への記録 (devlog.h)。記録の途中で再起動したときは、続きから記録する
    devlogBegin(&g_pressureHpf);
    bootBatteryCheck();             // 電池が足りなければ、ここでディープスリープに戻る

    if (bootIsSettingsMode()) {
        portalBegin();
    } else {
        Serial.printf("# role: %s (name %s, group %ld)\n", linkRoleName((uint8_t)g_set.role),
                      settingsNodeName().c_str(), (long)g_set.group);
        linkBegin();
    }

    g_sensorReady = sensorBegin();
    soundBegin();                   // Qwiic の Modulino Buzzer を探す (I2C は sensorBegin で初期化済み)
    if (g_sensorReady) {
        const SenseParams p = modeSense(currentMode());
        Serial.printf("# mode %u (%s)\n", currentMode() + 1, modeName(currentMode()));
        Serial.printf("# tick %lu ms (%lu Hz) / HPF shift %ld / hold shift %ld"
                      " / limit %ld range %ld (1/64 Pa, %s)\n",
                      (unsigned long)TICK_INTERVAL_MS,
                      1000UL / TICK_INTERVAL_MS,
                      (long)p.hpfShift, (long)p.holdShift,
                      (long)p.deltaLimit, (long)p.deltaRange, p.logScale ? "log" : "linear");
        Serial.printf("# cpu %lu MHz\n", (unsigned long)getCpuFrequencyMhz());
        batteryMeasure();           // 起動時に 1 回。以降は 1 分ごと
        Serial.println(F("ready."));
        Serial.println(F("millis,pressure_hPa,raw,hpf,"
                         "temperature_C,altitude_m,led_value,battery_mV"));
    }

    uint32_t now = millis();
    g_lastTick  = now;
    g_lastBatMs = now;
    g_perf.begin(now);
}

// ---------------------------------------------------------------- loop

void loop()
{
    handleButton();
    handleSerialCommand();          // シリアルからの、BOOT ボタンの操作の代わり

    // モード番号の表示が終わったら、選んだモードを保存する
    // (押すたびに書かず、フラッシュの書き込みを減らす)
    if (g_modeDirty && !displayModeNumberActive()) {
        g_modeDirty = false;
        settingsSaveMode();
    }

    powerService(millis());         // USB ホストが見えているかを調べる

    // 設定モード: DNS・電池電圧の監視・タイムアウト。
    // センサが見つからない場合でも動かす
    if (bootIsSettingsMode()) portalService(millis());
    hubService(millis());           // ハブのときだけ動く (受信したデータをスマホへ)
    devlogService(millis());        // 基板の中への記録の操作 (表示ページから)
    linkService(millis());          // 送信の装置のときだけ動く (ハブのチャンネルの探索)

    if (!g_sensorReady) {
        static uint32_t last = 0;
        if (millis() - last >= 500) { last = millis(); displayError(); }
        delay(1);
        return;
    }

    uint32_t now = millis();
    if (now - g_lastTick < TICK_INTERVAL_MS) {
        // 次のティックまで待つ。これが無いと待ち時間のあいだ millis() を回し続けて、
        // CPU がずっとフル稼働になります。
        // USB が接続されていないときは、ライトスリープで過ごします (power.h)。
        // そうでないときは delay(1) で CPU を止めるので、ボタンも 1ms ごとに見られます
        powerIdle(now, TICK_INTERVAL_MS - (now - g_lastTick));
        return;
    }

    uint32_t period = now - g_lastTick;
    g_perf.tick(period);
    g_lastTick = now;

    // 読み取り -> ログ -> 描画 を 1 ティックで通す。
    // 間にバッファを挟まないので、センサの変化は最大 33ms で LED に出ます
    const bool hostPresent = powerHostPresent(now);     // USB ホストが見えるか
    sampleOnce(now, hostPresent);

    if ((int32_t)(++g_shiftCount) >= modeSense(currentMode()).trailStepTicks) {
        g_shiftCount = 0;
        displayTrailShift();
    }

    uint32_t tC = micros();
    if (!g_holdFeedback) {              // 長押しの合図 (水色) を消さない
        // 設定モード中は、最後の LED を状態表示にする
        //   暗い水色 : Wi-Fi は起動していて、スマホの接続を待っている
        //   緑       : スマホが接続している
        // 記録の状態は、LED5 の点滅で知らせる。USB の検出窓 (USB_PROBE_INTERVAL_MS ごとに、
        // 眠らずに起きている USB_PROBE_WINDOW_MS) の中で点滅するので、ライトスリープの時間を減らさない
        //   記録中             : 赤で 1 回 (0〜REC_BLINK_MS)
        //   記録中 (無線あり)  : 前半を赤、後半を水色 (0〜REC_BLINK_RADIO_MS)
        //   いっぱいで止まった : 暗い黄緑で 2 回 (0〜REC_BLINK_MS と、2〜3 x REC_BLINK_MS)。
        //                        REC_FULL_EVERY 回に 1 回 (10 秒ごと)。
        //                        記録を消去するか、新しく記録を始めるまで続ける
        //   電池が少ない       : 紫で、長く 1 回 (LOWBAT_BLINK_AT_MS から LOWBAT_BLINK_MS)。
        //                        記録の点滅と重ならないので、両方を見分けられる
        const uint32_t phase = now % USB_PROBE_INTERVAL_MS;
        bool blink = false;
        CRGB blinkColor;
        if (devlogRecording() && (bootIsSettingsMode() || linkRadioOn())) {
            // 無線あり (Wi-Fi・ESP-NOW): 前半を赤、後半を水色
            blink      = phase < REC_BLINK_RADIO_MS;
            blinkColor = phase < REC_BLINK_RADIO_MS / 2 ? REC_COLOR_RECORDING : REC_COLOR_RADIO;
        } else if (devlogRecording()) {
            blink      = phase < REC_BLINK_MS;
            blinkColor = REC_COLOR_RECORDING;
        } else if (devlogFull() && (now / USB_PROBE_INTERVAL_MS) % REC_FULL_EVERY == 0) {
            blink      = phase < REC_BLINK_MS || (phase >= 2 * REC_BLINK_MS && phase < 3 * REC_BLINK_MS);
            blinkColor = REC_COLOR_FULL;
        }
        // 電池が少ない: 紫で、長く 1 回 (記録の点滅から LOWBAT_BLINK_AT_MS ずらす)
        if (batteryLevel() == BATTERY_LEVEL_LOW &&
            phase >= LOWBAT_BLINK_AT_MS && phase < LOWBAT_BLINK_AT_MS + LOWBAT_BLINK_MS) {
            blink      = true;
            blinkColor = REC_COLOR_LOWBAT;
        }
        if (bootIsSettingsMode()) {
            displaySetStatus(true, blink ? blinkColor
                                         : (portalHasClient() ? CRGB(0, 60, 0) : CRGB(0, 40, 40)));
        } else {
            displaySetStatus(blink, blinkColor);
        }
        // 固定色モードには、明るさの最大値を掛けない (色の明度で決める)
        displayRenderTrail(modeIsSolid(currentMode()) ? 255 : (uint8_t)g_set.brightness);
    }
    g_perf.render(micros() - tC);

    // 電池電圧は 1 分に 1 回。描画のあとに行うので、LED の更新には影響しない
    if (now - g_lastBatMs >= BATTERY_INTERVAL_MS) {
        g_lastBatMs = now;
        batteryMeasure();
        handleBattery(now);         // 電池切れなら、ここで止まる
    }

    if (hostPresent) g_perf.report(now, g_log);
}
