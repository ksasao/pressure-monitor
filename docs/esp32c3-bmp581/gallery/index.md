---
layout: default
title: ギャラリー
---

# ギャラリー

[esp32c3-bmp581 のページへ戻る](../)

この基板で、気圧の変化をとらえた例です。

<blockquote class="twitter-tweet" data-lang="ja" data-dnt="true"><p lang="ja" dir="ltr">気圧ゆらぎセンサで新幹線の通過速度を測ってみました。車両のつなぎ目やパンタグラフも気圧変化から見えている感じです。 <a href="https://t.co/lpvsGECZ19">pic.twitter.com/lpvsGECZ19</a></p>&mdash; ミクミンP/Kazuhiro Sasao (@ksasao) <a href="https://x.com/ksasao/status/2116536953080545467?ref_src=twsrc%5Etfw">2026年10月31日</a></blockquote>
<script async src="https://platform.twitter.com/widgets.js" charset="utf-8"></script>

## 小田原駅での新幹線の通過（2026-10-31）

<style>
.pm-video { position: relative; }
.pm-video video { display: block; width: 100%; height: auto; }
.pm-video button {
  position: absolute; left: 50%; top: 50%; transform: translate(-50%, -50%);
  width: 76px; height: 76px; border: 0; border-radius: 50%; cursor: pointer;
  background: rgba(0, 0, 0, 0.55); padding: 0;
}
.pm-video button::after {
  content: ""; position: absolute; left: 31px; top: 22px;
  border-style: solid; border-width: 16px 0 16px 26px;
  border-color: transparent transparent transparent #fff;
}
.pm-video button:hover, .pm-video button:focus-visible { background: rgba(0, 0, 0, 0.75); }
.pm-video.playing button { display: none; }
</style>

<div class="pm-video">
<video src="../../assets/images/esp32c3-bmp581/gallery/odawara-shinkansen.mp4" poster="../../assets/images/esp32c3-bmp581/gallery/odawara-shinkansen-poster.webp" muted loop playsinline preload="metadata"></video>
<button type="button" aria-label="動画を再生"></button>
</div>

<script>
document.querySelectorAll('.pm-video').forEach(function (box) {
  var video = box.querySelector('video');
  box.querySelector('button').addEventListener('click', function () {
    video.controls = true;
    video.play();
  });
  video.addEventListener('play', function () { box.classList.add('playing'); });
});
</script>

小田原駅のホームで、3 台の基板を並べて置き、通過する新幹線を撮ったものです（20:52 の下り列車、約 277 km/h。音は消しています）。列車の先頭が近づくと気圧が上がって青から白に、先頭が通り過ぎると気圧が下がってオレンジに光ります。最後尾が通り過ぎるときは、気圧が下がってから上がるので、オレンジから白、青の順に光ります。

### 計測の条件

| 項目 | 内容 |
|---|---|
| 日時 | 2026-10-31 20:36〜20:56 |
| 場所 | 小田原駅のホーム。センサから手前の線路まで約 13 m、奥の線路まで約 17 m（推定） |
| 基板 | 3 台を並べて置き、それぞれの基板の中に、1/30 秒間隔で記録 |
| 通過した列車 | 6 本（手前の線路 3 本、奥の線路 3 本）、約 225〜277 km/h |

### LED の色と気圧の比較

[![動画の LED の色と、記録した気圧の変化の比較](../../assets/images/esp32c3-bmp581/gallery/odawara-video-led.webp)](../../assets/images/esp32c3-bmp581/gallery/odawara-video-led.webp)

動画の列車が通過したときの、気圧の変化（上）と、LED1 の色です。動画から読み取った色（中）と、記録から計算した色（下）が、よく合っています。

- 先頭が通過する直前に、約 +63 Pa（高さで約 5 m 下りたのと同じ変化）まで上がり、通過した直後に、約 −52 Pa まで下がります
- 最後尾では、逆に約 −57 Pa まで下がってから、約 +46 Pa まで上がります
- 先頭と最後尾の間の約 5 秒間は、元の気圧に近い値に戻っています

### 列車ごとの気圧の変化と速さ

[![通過した列車の気圧の変化と、6 本の列車の速さ](../../assets/images/esp32c3-bmp581/gallery/odawara-shinkansen.webp)](../../assets/images/esp32c3-bmp581/gallery/odawara-shinkansen.webp)

上は、手前の線路を通過した列車の、3 台の基板の気圧の変化です。横軸は、時間に速さをかけて、先頭からの距離にしています。3 台の線は、ほとんど重なっています。

下は、通過した 6 本の列車の速さです。16 両編成の長さ（404.7 m）を、先頭の波と最後尾の波の時間の間隔で割って求めました。

### 気圧の模様のシミュレーション

<video src="../../assets/images/esp32c3-bmp581/gallery/odawara-topview.mp4" controls muted loop playsinline width="100%"></video>

列車のまわりの気圧の模様を、真上から見た計算です（0.5 倍速。空気の粘り気を考えない、単純な計算）。黄色の丸がセンサの位置で、下のグラフの黒い線が計測した値、青い線が計算した値です。色は LED に合わせて、気圧が高いところを青、低いところを赤（LED ではオレンジ）で表しています。列車の先頭の前は気圧が高く（青）、先頭のすぐ後ろは低く（赤）なります。この模様が列車と一緒に動いて、センサの前を通り過ぎます。

計算では、列車を、先頭で空気を押しのける「湧き出し」と、最後尾で空気を吸い込む「吸い込み」を持つ、細長い物体とみなしています（断面積 11.2 m²、先頭と最後尾の流線形の部分は 10.7 m）。地面で空気がはね返る効果も入れて、それぞれの場所の空気の速さを求め、そこからベルヌーイの定理で気圧を計算しました。模様の強さは、先頭の波がセンサの記録に合うように、約 2 倍にしています。

### パンタグラフと車両のつなぎ目による小さな変化

[![パンタグラフの位置でそろえた、気圧の変化の平均](../../assets/images/esp32c3-bmp581/gallery/odawara-pantograph.webp)](../../assets/images/esp32c3-bmp581/gallery/odawara-pantograph.webp)

先頭から約 118 m と約 285 m の位置で、数 Pa の小さな気圧の低下があります。2 か所のパンタグラフの位置と合っています（手前の線路で約 −4.7 Pa）。

[![車両のつなぎ目による 3.1 Hz の気圧の揺れ](../../assets/images/esp32c3-bmp581/gallery/odawara-car-joints.webp)](../../assets/images/esp32c3-bmp581/gallery/odawara-car-joints.webp)

先頭と最後尾の間には、約 ±1 Pa の揺れが、0.33 秒ごと（約 3.1 Hz）に続いています。車両 1 両の長さ（25 m）ごとの揺れで、車両のつなぎ目によるものと考えられます。1 Pa は、高さ約 8.5 cm の差にあたる、ごく小さな変化です。

---

この記録は、基板の中への記録（[使い方](../#基板の中への記録)）で取ったものです。

---

## 駅のコインロッカーを使った広域の同時計測（2026-11-23）

<blockquote class="twitter-tweet" data-lang="ja" data-dnt="true"><p lang="ja" dir="ltr">駅のコインロッカーに気圧ゆらぎセンサを置いて東西方向に約8km, 南北方向に約25kmの範囲での大気全体の流れを同時計測してみました。ほぼ東方向(ジェット気流とほぼ同じ向き)に40m/sくらいで上空の大気のかたまりが移動しているのが観測できた感じです。なお東西方向が短いので誤差が大きいです。</p>&mdash; ミクミンP/Kazuhiro Sasao (@ksasao) <a href="https://x.com/ksasao/status/2124890226443292897?ref_src=twsrc%5Etfw">2026年11月24日</a></blockquote>

東京都内の 3 つの駅のコインロッカーに基板を 1 台ずつ置き、同じ時間帯の気圧を記録した例です。範囲は東西方向に約 8 km、南北方向に約 25 km です。各地点の気圧の揺れが現れる時刻の差から、気圧の揺れ（上空の大気のかたまり）が移動する向きと速さを推定しました。

<a href="../../assets/images/esp32c3-bmp581/gallery/locker-board.webp"><img src="../../assets/images/esp32c3-bmp581/gallery/locker-board.webp" alt="駅のコインロッカーの中に置いた基板" width="360"></a>

基板は単三電池 2 本で動作するため、電源のない場所にも単独で設置できます。コインロッカーの扉を閉めた状態でも、扉の隙間を通じて内部の気圧は外気と等しくなるため、気圧の変化を計測できます。

### 計測の条件

| 項目 | 内容 |
|---|---|
| 日時 | 2026-11-23 17:50〜21:55 ごろ（駅に設置していた時間） |
| 場所 | 赤羽駅、上野駅（入谷改札）、大崎駅（南改札）のコインロッカー。比較用に、代々木で持ち歩いた基板と、室内に置いた基板 |
| 基板 | 5 台 |
| 電源 | 単三電池 2 本 |

### 5 台の気圧と温度

[![5 台の気圧と温度（2 分平均）](../../assets/images/esp32c3-bmp581/gallery/locker-5boards.webp)](../../assets/images/esp32c3-bmp581/gallery/locker-5boards.webp)

5 台の気圧（上）と温度（下）を、2 分間の平均で示したものです。薄い帯は、基板を駅に設置していた時間です。

- 駅に設置した 3 台の気圧は、設置場所の標高の違いによる差を除くと、おおむね同じ形で変化しています
- 持ち歩いた基板（代々木）の大きな変化は、移動に伴う高さの変化によるものです
- コインロッカーの中の温度は約 16〜17 °C で、室内（約 24 °C）より低い値で安定しています

### 気圧の揺れの遅れと進む向き

[![各地点の気圧の揺れの遅れと、推定した進む向き](../../assets/images/esp32c3-bmp581/gallery/locker-wave-map.webp)](../../assets/images/esp32c3-bmp581/gallery/locker-wave-map.webp)

赤羽駅を基準として、各地点で同じ気圧の揺れが現れるまでの遅れを、1 秒間隔の記録から求めたものです。18:42〜20:54 の 2 時間（4 台）と、19:00〜19:54 の 54 分間（代々木を含む 5 台）の 2 つの区間で計算しています。

| 地点 | 2 時間の区間 | 54 分間の区間 |
|---|---|---|
| 赤羽駅 | 0 秒（基準） | 0 秒（基準） |
| 上野駅 入谷改札 | +112 秒 | +27 秒 |
| 大崎駅 南改札 | +128 秒 | +58 秒 |
| 室内 | +90 秒 | +0 秒 |
| 代々木（飲食店） | 使用せず（移動中） | +0 秒 |

遅れの分布から、気圧の揺れは東からやや南に振れた方向（方位約 100〜110°）へ進んでいると推定されます。この向きは、ジェット気流の向きとほぼ一致します。進む速さは、2 時間の区間で約 36 m/s となりました。一方、54 分間の区間では 120 m/s 以上となり、速さは一意に定まりません。東西方向の範囲が約 8 km と短いため、速さの推定誤差が大きくなっています。
