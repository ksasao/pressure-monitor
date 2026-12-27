# tools

開発と試験に使うスクリプトです。

| スクリプト | 内容 | 必要なもの |
|---|---|---|
| [`release.mjs`](release.mjs) | ファームウェアをビルドし、書き込みツール（`docs/<variant>/flasher/`）にリリースを置く | Node.js、Arduino IDE 2.x（arduino-cli） |
| [`serve-docs.mjs`](serve-docs.mjs) | `docs/` を `http://localhost:8000/` で公開する（書き込みツールを、GitHub Pages に上げる前に試す） | Node.js |
| [`serial-command.py`](serial-command.py) | 基板に、シリアルからコマンドを送る（BOOT ボタンの操作の代わり、状態の表示、記録の開始・停止・消去・保存） | Python 3、pyserial |
| [`logbin.py`](logbin.py) | 基板の記録（`/log.bin` の形）を、`/log.csv` と同じ内容の CSV に戻す | Python 3 |
| [`shipping-test.py`](shipping-test.py) | 出荷前検査。1 台ずつ検査して、結果を CSV に記録する（下の「shipping-test.py」） | Python 3、pyserial、Arduino IDE の esp32 ボード（esptool） |
| [`hpf-figures.py`](hpf-figures.py) | 解説ページ「気圧の変化の求め方」（`docs/esp32c3-bmp581/hpf/`）の図（SVG）を、ファームウェアと同じ計算で作る | Python 3 |

`release.mjs` と `serve-docs.mjs` の使い方は、[RELEASING.md](../RELEASING.md) を見てください。

## serial-command.py

基板（esp32c3-bmp581）に、シリアルからコマンドを送り、基板が出したメッセージ（`#` で始まる行）を表示します。BOOT ボタンを押さずに、設定モード（Wi-Fi）と通常モードを切り替えたり、Wi-Fi を使わずに、基板の中への記録を始めたり、CSV で保存したりできます。試験のときや、ケースに入れてボタンを押しにくいときに使います。

### 準備

```bash
pip install pyserial
```

基板を USB で PC につなぎます。ポートの名前は、次のコマンドで確かめられます（Windows は `COM6` など、Linux は `/dev/ttyACM0` など、macOS は `/dev/cu.usbmodem*`）。

```bash
python tools/serial-command.py --list
```

### 使い方

```bash
python tools/serial-command.py COM6 settings
```

```
>> settings
  # serial: settings
  # rebooting into settings (Wi-Fi) mode
  === PressureMonitor 2026-10-31 ===
  # reset reason: SW -> settings mode
  # settings mode: Wi-Fi AP started (open, no password)
  #   URL  : http://192.168.4.1/
  ...
```

| コマンド | 動作 |
|---|---|
| `settings` | 設定モード（Wi-Fi）で再起動する |
| `normal` | 通常モードで再起動する |
| `long` | 長押しと同じ（設定モードと通常モードを切り替える） |
| `short` | 短押しと同じ（モードの番号を見せる。見せている間に送ると、次のモードへ） |
| `status` | 今の設定、Wi-Fi・無線の状態、基板の中の記録の量などを、まとめて出す（[firmware/esp32c3-bmp581/README.md](../firmware/esp32c3-bmp581/README.md) の「シリアルからの操作」） |
| `start` | 基板の中への記録を始める（間隔は `--interval`）。PC の時計とタイムゾーンを、基板に送る |
| `stop` | 記録を止める。PC の時計を送り、その間の基板の時計のずれを補正する |
| `save` | 記録を受け取り、CSV に保存する（下の「記録の操作」） |
| `clear` | 記録を消去する（確認する。`--yes` で確認を省く） |
| `set <名前> <値>` | 設定を 1 つ変えて保存する（明るさ、表示モード、固定色の色など。名前の一覧は [firmware/esp32c3-bmp581/README.md](../firmware/esp32c3-bmp581/README.md) の「シリアルからの操作」）。`set` だけなら今の設定を表示する。値に空白を含めるときは `"..."` で囲む |
| `defaults` | 設定を既定値に戻す |
| `help` | コマンドの一覧を出す |

コマンドは、続けて書くと順に送ります。たとえば、`short short` は、モードの番号を見せてから、次のモードへ進めます（2 回目は、番号を見せている間に届くように、`--wait 1` などで待ち時間を短くします）。

```bash
python tools/serial-command.py COM6 short short --wait 1
```

設定は、`set` で変えられます。続けて書くと、順に送ります（例: 固定色モードにして、白・明度 100 %、明るさの最大値 255）。

```bash
python tools/serial-command.py COM6 set mode 4 set sat 0 set val 100 set bright 255 --wait 1
```

設定や記録の状態は、`status` でまとめて見られます。

```bash
python tools/serial-command.py COM6 status --wait 1
```

```
>> status
  # status firmware=2026-10-31
  # status name=ps-3aa614
  # status mac=68:c6:3a:3a:a6:14
  # status boot_mode=normal
  ...
  # status battery_mv=2516
  # status usb_host=yes
  # status sensor=ok
  # status pressure_hpa=1008.9617
  # status temperature_c=27.38
  # status display_mode=1 標準
  # status sense=limit=50 range=753 hpf_shift=8 trail_step=1 hold_shift=0 scale=linear
  ...
  # status wifi=off
  # status espnow=off
  # status log.area=ok used=20338 total=1966080 (1%)
  # status log.state=stopped
  # status log.start=2026-10-31 13:04:44 UTC+09:00
  # status log.interval=1/30s
  # status log.samples=14540 capacity=1756387 remaining=16.1h
  # status log.format=v6
  # status log.recorded_as=name=ps-3aa614 role=standalone mode=1 wifi=off
  # status sensor_period_us=33311.7 (measured)
  # status end=ok
```

### 記録の操作

Wi-Fi を使わずに、基板の中への記録を始め、止め、CSV で保存できます。

```bash
python tools/serial-command.py COM6 start --interval 1/30
python tools/serial-command.py COM6 stop status
python tools/serial-command.py COM6 save --out C:/data
```

```
>> save
  受信しました 0.01 MB (0.0 秒)
  CSV: C:/data\pressure-monitor_ps-3aa614_20261031-135648.csv (0.3 MB、3,274 行、作成 0.0 秒)
```

- `start` は、今のモードのまま記録します。通常モード（Wi-Fi オフ）なら、そのまま省電力で記録が続きます（「記録して Wi-Fi をオフにする」と同じ）。設定モードなら、Wi-Fi のまま記録します。記録を始めると、前の記録は消えます。
- 役割が送信・ハブのときは、無線が動き続け、電池の消費が大きい旨の警告が出ます（表示ページと違い、役割は切り替えません）。
- `stop` は、PC の時計を送ります。表示ページの「■ 停止」と同じく、記録の間の基板の時計のずれを、直線で補正します。
- `save` は、記録を `/log.bin` と同じ形で受け取り（`dump`）、[`logbin.py`](logbin.py) で CSV に戻します。表示ページの「CSV 保存」と同じ内容（1 バイトも違わない）の CSV になります。受け取ったデータは CRC-32 で確かめます。ファイル名も表示ページと同じ `pressure-monitor_<装置の名前>_<日時>.csv` です。
- 記録中は保存できません。先に `stop` を送ってください（送っている間は、基板の処理が止まり、記録に抜けができるため）。
- 受け取る量は、1/30 秒の 16 時間分でも約 2MB です。CSV の作成は、117 万行（約 11 時間分）で約 7 秒でした（PC による）。

| オプション | 内容 |
|---|---|
| `--wait 秒` | コマンドごとに、応答を待つ秒数（既定 6）。再起動するコマンドで、起動時のメッセージまで見るには、6 秒くらい必要です |
| `--all` | `#` の行だけでなく、気圧の CSV の行も表示する |
| `--list` | シリアルポートの一覧を表示する |
| `--interval 1/30\|1\|30` | `start` の記録の間隔 [秒]（既定 1/30。1 と 30 は、その間の平均） |
| `--out パス` | `save` の保存先（ファイル名、またはフォルダ）。既定は今のフォルダ。拡張子のない名前はフォルダとみなし、なければ作る |
| `--bin` | `save` で、記録（`/log.bin` の形）も `.bin` で残す |
| `--yes` | `clear` の確認を省く |

## logbin.py

基板の記録（`/log.bin` の形）から、基板の `/log.csv` と同じ内容の CSV を作ります。`serial-command.py save --bin` で残した `.bin` や、ブラウザで `http://192.168.4.1/log.bin` を開いて保存したファイルに使えます。計算は、表示ページの JavaScript（`monitor_page.cpp` の `binToCsv`）と同じで、記録の形式（版 2〜6）は [`devlog.h`](../firmware/esp32c3-bmp581/devlog.h) にあります。

2026-12-22 までの版の基板から受け取った記録でも、`elapsed_ms` は 10 桁で出力します（基板の `/log.csv` では、8 桁の 99999999 が上限になります）。

```bash
python tools/logbin.py log.bin
python tools/logbin.py log.bin out.csv
```

### 注意

- ポートを開くときに、DTR・RTS を False にします。そのため、ポートを開いただけでは、基板はリセットされません（Arduino IDE のシリアルモニタなどで開くと、リセットされることがあります）。
- 再起動するコマンド（`settings`、`normal`、`long`）のあとは、USB がいったん切れます。スクリプトは、つながり直すのを待って、起動時のメッセージも表示します。
- ほかのアプリ（シリアルモニタなど）がポートを開いていると、使えません。
- 工場出荷時に戻す操作（BOOT ボタンの超長押し）は、誤って送らないように、コマンドにしていません。
- `start`、`stop`、`clear`、`dump` は、2026-10-31 版のあとに加えたコマンドです。古いファームウェアでは、コマンドの一覧が出るだけで、何もしません。
- コマンドの処理は、ファームウェアの `handleSerialCommand`（[`esp32c3-bmp581.ino`](../firmware/esp32c3-bmp581/esp32c3-bmp581.ino)）です。説明は [firmware/esp32c3-bmp581/README.md](../firmware/esp32c3-bmp581/README.md) の「シリアルからの操作」にもあります。

## shipping-test.py

出荷前検査のスクリプトです。基板を 1 台ずつ USB でつなぎ、画面の指示に従って操作します。シリアルで判定できる項目は自動で判定し、目で見る項目は y / n で答えます。結果は `inspection/records.csv`（Excel で開けます）に 1 台 1 行で追記し、シリアルのやりとりは `inspection/logs/` に残します（`inspection/` は Git に入れません）。

```bash
python tools/shipping-test.py --operator 笹尾 --lot "2026-11 V1.1"
python tools/shipping-test.py --qwiic          # Qwiic も検査する（Modulino Buzzer をつないでおく）
python tools/shipping-test.py --summary        # 記録のまとめ（合否の一覧、気圧のばらつき）
```

### 用意するもの

- 試験用の単三電池 2 本（ニッケル水素電池でもアルカリ電池でもよい。出荷する基板には付けない）
- USB-C ケーブル（抜き差しの検査があるので、手元で抜き差しできる長さ）
- （`--qwiic` のとき）Modulino Buzzer と Qwiic ケーブル

### 検査の項目

| # | 項目 | 判定 | 基準 |
|---|---|---|---|
| 1 | ファームウェア | 自動 | 書き込みツールの最新版。違えば、自動で書き込む（esptool。照合あり） |
| 2 | 起動 | 自動 | 起動の表示に、BMP581 の検出があり、ブラウンアウトがない |
| 2 | 電源の状態 | 自動 | 起動の表示で、IO3（TPS2116 の ST）が USB からの給電を示す（ファームウェア 2026-11-12 以降） |
| 2 | LED（起動時） | 目視 | 5 個とも、白で全点灯したあと、赤・緑・青が順に流れる |
| 2 | Qwiic（`--qwiic`） | 自動 | Modulino Buzzer を検出する |
| 3 | 気圧・温度 | 自動 | 870〜1085 hPa、5〜45 ℃ |
| 3 | 電池電圧（SW1 ON） | 自動 | 2000〜3900 mV |
| 4 | 気圧のノイズ | 自動 | 1 サンプルあたり 0.30 Pa 以下（静置して 12 秒） |
| 4 | 処理の周期、I2C | 自動 | 1 秒あたり 28 回以上、I2C のエラー 0 回 |
| 5 | センサの反応 | 自動 | 50 cm ほど持ち上げて、気圧が 3 Pa 以上下がる |
| 5 | LED（変化の色） | 目視 | 持ち上げるとオレンジ、下ろすと青 |
| 6 | SW1 | 自動 | OFF で 1000 mV 未満、ON に戻すと 2000 mV 以上 |
| 7 | USB と電池の切り替え（TPS2116） | 自動 | USB を抜いて 5 秒以上たってから挿し直したとき、再起動せずに、基板の時計が抜いていた時間だけ進んでいる |
| 8 | Wi-Fi | 自動 | 設定モードで、PC から SSID `pressure-monitor` が見え、シグナル 40% 以上（1 m 以内） |
| 9 | RESET ボタン | 自動 | 押すと再起動する |
| 10 | BOOT ボタン | 自動 | 20 秒押し続けると、工場出荷時の設定に戻る（出荷する状態にもなる） |
| 11 | 出荷時の状態 | 自動 | 基板の中の記録が空、設定が既定値（標準モード、明るさ 192、単体、グループ 39、ブラウンアウト 0） |
| 12 | 外観 | 目視 | 部品の欠け・浮き・ブリッジ、基板の縁のバリ・ひび、電池ボックスの端子、スイッチの動き、傷・汚れ |

- 気圧の値は、基板ごとに大きくずれていないかを `--summary` で確かめます（同じ日に検査した基板の中央値から ±1 hPa を超えるものに印を付けます）。天気の変化も入るので、印が付いた基板は、基準の基板と並べて確かめてください。
- 不合格の項目があっても、最後まで進みます。直したあとに、もう一度検査すると、新しい行として追記します。
- SW1 を OFF にしたときの、電池からの漏れ電流は、このスクリプトでは測りません。測る場合は、電池と直列に電流計を入れます。
