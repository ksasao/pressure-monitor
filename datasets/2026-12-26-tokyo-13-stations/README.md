# 東京の 13 駅で同時に記録した気圧と温度（2026-12-26〜27）

[esp32c3-bmp581](../../firmware/esp32c3-bmp581/) の基板 13 台を、東京都内の 13 駅のコインロッカーに 1 台ずつ静置し、気圧と温度を約 1 秒間隔で記録したデータセットです。各駅の記録時間は約 36 時間で、13 台の記録がそろう期間は約 32 時間です。

誰でも自由に利用できます（[CC0 1.0](LICENSE)）。出典の表記や連絡は不要です。

## 記録の全体

![13 か所の気圧の変化（全期間）](figures/pressure.png)

全期間の気圧の変化です（1 分平均）。見やすくするため、駅ごとに 13 台がそろう期間の平均を引き、上から測定開始順に 1 hPa ずつ下にずらしています。縦軸の値は実際の気圧ではなく、線どうしの上下は気圧の高低を示しません。`data/` の値には、この調整をしていません。

![13 か所のロッカー内の温度（全期間）](figures/temperature.png)

全期間の温度です（1 分平均）。値の調整はしていません。

## ファイルの構成

| ファイル | 内容 |
|---|---|
| `data/NN_<駅名>.csv.gz` | 駅ごとの記録（gzip で圧縮した CSV）。`NN` は駅の番号 |
| `stations.csv` | 駅の一覧（位置、設置環境、ロッカーの場所と番号、記録の期間、行数） |
| `figures/` | 上の 2 つの図 |
| `checksums.sha256` | 記録、駅の一覧、ライセンスの SHA-256 |
| `LICENSE` | CC0 1.0 の全文 |

文字コードは UTF-8、改行は LF です。CSV の 1 行目は列の名前です。

### 記録（`data/`）の列

| 列 | 単位 | 内容 |
|---|---|---|
| `time_jst` | − | 時刻（日本標準時、ISO 8601、ミリ秒まで） |
| `unix_ms` | ms | 同じ時刻の UNIX 時刻 |
| `pressure_pa` | Pa | 気圧。約 1 秒間のサンプル（約 30 個）の平均 |
| `temperature_c` | °C | センサの温度。同じ区間の平均 |

時刻は、平均した区間のほぼ中央を示します。間隔は正確に 1 秒ではなく、約 1 秒を中心にわずかに変動します。複数の駅を比較する場合は、共通の時刻に補間してください。

### 駅の一覧（`stations.csv`）の列

| 列 | 内容 |
|---|---|
| `no`、`station_ja`、`station` | 番号、駅名（日本語、ローマ字） |
| `latitude`、`longitude` | 駅の代表点の緯度と経度。ロッカーの位置ではありません |
| `gate` | 改札内または改札外 |
| `location` | 地下、屋外などの区分。空欄は未確認 |
| `locker_place` | ロッカーの場所（最寄りの改札や出口、目印） |
| `locker_id` | ロッカーの機体の番号（扉の番号ではありません）。番号は駅ごとに付けられているため、異なる駅に同じ番号があります |
| `board_version` | 基板の版 |
| `start_jst`、`end_jst`、`rows` | 記録の最初と最後の時刻、行数 |
| `max_interval_ms` | 隣り合う行の時刻の間隔の最大値 |
| `file` | 対応するファイル |

位置の出典は [HeartRails Express](https://express.heartrails.com/) の API です。

## 計測の条件

| 項目 | 内容 |
|---|---|
| 期間 | 2026-12-26 04:47〜12-27 21:19（駅により異なる） |
| 13 台がそろう期間 | 2026-12-26 08:58:45〜12-27 17:08:21 |
| 場所 | 恵比寿、新宿、池袋、赤羽、田端、北千住、亀有、小岩、平井、両国、飯田橋、大井町、浜松町の各駅のコインロッカーの中 |
| センサ | BMP581（内蔵の温度補正を適用した値） |
| ファームウェア | 2026-12-22 |
| 記録 | 基板の中への記録。1 秒間隔（平均） |
| 電源 | 単三電池 2 本 |

## 値の加工

- 気圧は、元の記録の hPa を Pa に換算しています。桁の丸めはありません。平滑化、欠測の補間、駅ごとの差の補正は行っていません
- 各駅の記録の末尾にある約 9〜23 秒の欠落と、その後の 10〜21 行（記録を停止する操作の前後）は除いています。残りの区間に欠測はなく、行の間隔は最大 1.04 秒です
- 時刻は、記録の開始時と停止時に受け取ったスマートフォンの時計を基準に、その間の基板の時計のずれを直線で補正した値です

## 利用時の注意

- **設置の直後:** ロッカーに入れてから約 1.5 時間は、基板の温度が周囲になじむ途中です。冒頭には、設置の作業に伴う変化も含まれます。恵比寿の 05:20 ごろまでと、北千住の 06:54 ごろまでの急な気圧の変化は、ロッカーに入れる前の移動によるものと考えられます（温度が下がり始める前に生じています）
- **気圧の絶対値:** 駅ごとの一定の差には、設置場所の標高の差と基板の個体差の両方が含まれます。絶対値は校正していないため、時間変化の比較に適しています
- **温度:** ロッカーの中にある基板の温度で、外気温ではありません
- **時刻の誤差:** 直線で補正した後に残る誤差は評価していません。1 秒程度以下の時間差を扱う場合は注意が必要です

## 読み込みの例（Python）

pandas と matplotlib を使い、13 駅の気圧を 1 分平均にして重ねて描く例です。このフォルダで実行します。

```python
import pandas as pd
import matplotlib.pyplot as plt

stations = pd.read_csv("stations.csv")
series = {}
for s in stations.itertuples():
    df = pd.read_csv(s.file)
    time = pd.to_datetime(df["unix_ms"], unit="ms", utc=True).dt.tz_convert("Asia/Tokyo")
    series[s.station] = pd.Series(df["pressure_pa"].values, index=time).resample("1min").mean()

p = pd.DataFrame(series).loc["2026-12-26 10:30":"2026-12-27 17:07"]
(p - p.mean()).div(100).plot(figsize=(12, 6), linewidth=0.8)  # 駅ごとの平均を除く
plt.ylabel("Pressure anomaly [hPa]")
plt.savefig("pressure.png", dpi=150)
```

## ライセンス

[CC0 1.0 Universal](LICENSE)（著作権などの権利を、法令で認められる範囲で放棄）です。このフォルダの外のファイルには、リポジトリの [Apache License 2.0](../../LICENSE) が適用されます。

## English summary

Barometric pressure and temperature recorded simultaneously at about 1-second intervals (1-second averages) by 13 battery-powered BMP581 boards. One board was placed in a coin locker at each of 13 railway stations in Tokyo on 26–27 December 2026. All 13 records overlap from 2026-12-26 08:58:45 to 2026-12-27 17:08:21 JST (UTC+9).

Pressure is in pascals and is not smoothed or offset-corrected. Constant differences between stations include both elevation and sensor bias. Temperature is that of the board inside the locker, not outdoor air. Coordinates are representative points of the stations, not locker positions; the place and number of each locker are given in `stations.csv` (in Japanese). Released under CC0 1.0: no attribution is required.
