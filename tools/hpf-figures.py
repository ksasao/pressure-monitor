#!/usr/bin/env python3
"""
hpf-figures.py - 解説ページ「気圧の変化の求め方」(docs/esp32c3-bmp581/hpf/) の図 (SVG) を作る

ファームウェア (firmware/esp32c3-bmp581/high_pass_filter.cpp) と同じ固定小数点の計算で
ハイパスフィルタを動かし、その結果を SVG に描きます。外部ライブラリは不要です。

    python tools/hpf-figures.py

出力: docs/assets/images/esp32c3-bmp581/hpf/*.svg
"""
import math
import os
import random

OUT = os.path.join(os.path.dirname(__file__), "..", "docs", "assets", "images", "esp32c3-bmp581", "hpf")
FS = 30.0           # サンプリング周波数 [Hz]
PA_PER_M = 1 / 0.085  # 1 m で約 11.8 Pa

FONT = "system-ui, -apple-system, 'Hiragino Sans', 'Yu Gothic UI', 'Meiryo', sans-serif"
C_X = "#555"        # 入力 (気圧)
C_B = "#d0006f"     # 基準値
C_RISE = "#1f6fd1"  # 上昇 (青)
C_FALL = "#e07000"  # 下降 (オレンジ)
C_GRID = "#e4e4e4"
C_AXIS = "#888"


# ---------------------------------------------------------------- ファームウェアと同じ計算

def round_shift_away(v, shift):
    a = -v if v < 0 else v
    r = (a + (1 << (shift - 1))) >> shift
    return -r if v < 0 else r


class HighPassFilter:
    """high_pass_filter.cpp をそのまま Python に移したもの"""
    PREC = 8

    def __init__(self):
        self.prev = 0
        self.y = 0
        self.init = False

    def update(self, x, shift):
        cx = x << self.PREC
        if not self.init:
            self.prev = cx
            self.y = 0
            self.init = True
        diff = cx - self.prev
        decay = round_shift_away(self.y, shift)
        self.y = self.y + diff - decay
        self.prev = cx
        return round_shift_away(self.y, self.PREC)


def run_hpf(pa_list, shift):
    """Pa の列 -> (raw の列, hpf 出力 [Pa] の列)。raw は 1/64 Pa 単位の整数"""
    f = HighPassFilter()
    raw = [int(round(p * 64)) for p in pa_list]
    return raw, [f.update(r, shift) / 64.0 for r in raw]


# ---------------------------------------------------------------- SVG の部品

class Svg:
    def __init__(self, w, h, title):
        self.w, self.h = w, h
        self.parts = []
        self.title = title

    def add(self, s):
        self.parts.append(s)

    def text(self, x, y, s, size=13, anchor="start", color="#333", weight="normal"):
        self.add(f'<text x="{x:.1f}" y="{y:.1f}" font-size="{size}" text-anchor="{anchor}" '
                 f'fill="{color}" font-weight="{weight}">{s}</text>')

    def line(self, x1, y1, x2, y2, color=C_AXIS, width=1, dash=None, marker=None):
        d = f' stroke-dasharray="{dash}"' if dash else ""
        m = f' marker-end="url(#{marker})"' if marker else ""
        self.add(f'<line x1="{x1:.1f}" y1="{y1:.1f}" x2="{x2:.1f}" y2="{y2:.1f}" '
                 f'stroke="{color}" stroke-width="{width}"{d}{m}/>')

    def rect(self, x, y, w, h, fill="none", stroke="none", rx=0, opacity=1):
        self.add(f'<rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{rx}" '
                 f'fill="{fill}" stroke="{stroke}" fill-opacity="{opacity}"/>')

    def polyline(self, pts, color, width=2, dash=None):
        d = f' stroke-dasharray="{dash}"' if dash else ""
        p = " ".join(f"{x:.1f},{y:.1f}" for x, y in pts)
        self.add(f'<polyline points="{p}" fill="none" stroke="{color}" stroke-width="{width}" '
                 f'stroke-linejoin="round"{d}/>')

    def save(self, name):
        os.makedirs(OUT, exist_ok=True)
        body = "\n".join(self.parts)
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {self.w} {self.h}" '
               f'width="{self.w}" height="{self.h}" font-family="{FONT}" role="img">\n'
               f'<title>{self.title}</title>\n'
               '<defs><marker id="arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" '
               'markerHeight="7" orient="auto-start-reverse"><path d="M0,0 L10,5 L0,10 z" fill="#555"/>'
               '</marker></defs>\n'
               f'<rect width="{self.w}" height="{self.h}" fill="#fff"/>\n{body}\n</svg>\n')
        with open(os.path.join(OUT, name), "w", encoding="utf-8") as fp:
            fp.write(svg)
        print("wrote", name)


class Plot:
    """1 つのグラフの枠。データ座標 -> SVG 座標"""

    def __init__(self, svg, x, y, w, h, xr, yr):
        self.s, self.x, self.y, self.w, self.h = svg, x, y, w, h
        self.x0, self.x1 = xr
        self.y0, self.y1 = yr

    def px(self, v):
        return self.x + (v - self.x0) / (self.x1 - self.x0) * self.w

    def py(self, v):
        return self.y + self.h - (v - self.y0) / (self.y1 - self.y0) * self.h

    def frame(self, xticks, yticks, xlabel=None, ylabel=None, yfmt="{:g}"):
        s = self.s
        for t in yticks:
            s.line(self.x, self.py(t), self.x + self.w, self.py(t), C_GRID)
            s.text(self.x - 6, self.py(t) + 4, yfmt.format(t), 11, "end", "#666")
        for t in xticks:
            s.line(self.px(t), self.y + self.h, self.px(t), self.y + self.h + 4, C_AXIS)
            s.text(self.px(t), self.y + self.h + 17, f"{t:g}", 11, "middle", "#666")
        s.rect(self.x, self.y, self.w, self.h, stroke=C_AXIS)
        if xlabel:
            s.text(self.x + self.w, self.y + self.h + 32, xlabel, 12, "end", "#555")
        if ylabel:
            s.text(self.x, self.y - 8, ylabel, 12, "start", "#555")

    def curve(self, ts, vs, color, width=2, dash=None):
        pts = [(self.px(t), self.py(min(max(v, self.y0), self.y1))) for t, v in zip(ts, vs)]
        self.s.polyline(pts, color, width, dash)

    def legend(self, items, x, y):
        for i, (label, color, dash) in enumerate(items):
            yy = y + i * 18
            self.s.line(x, yy - 4, x + 24, yy - 4, color, 2.5, dash)
            self.s.text(x + 30, yy, label, 12)


def sign_colored(plot, ts, vs, width=2.2):
    """出力を、正は青、負はオレンジで描く"""
    seg, cur = [], None
    for t, v in zip(ts, vs):
        c = C_RISE if v >= 0 else C_FALL
        if c != cur and seg:
            seg.append((t, v))
            plot.curve([p[0] for p in seg], [p[1] for p in seg], cur, width)
            seg = []
        cur = c
        seg.append((t, v))
    if seg:
        plot.curve([p[0] for p in seg], [p[1] for p in seg], cur, width)


# ---------------------------------------------------------------- シナリオ

def scenario_lift():
    """机の上 -> 1 m 持ち上げる (t=10〜12 s) -> そのまま -> 下ろす (t=40〜42 s)。
    天気や温度による、ゆっくりした変化 (60 秒で +3 Pa) と、小さなゆらぎを足す"""
    random.seed(3)
    n = int(60 * FS)
    ts, pa = [], []
    for i in range(n):
        t = i / FS
        h = 0.0
        if 10 <= t < 12:
            h = (t - 10) / 2
        elif 12 <= t < 40:
            h = 1.0
        elif 40 <= t < 42:
            h = 1 - (t - 40) / 2
        p = 101325.0 + 3.0 * t / 60 - h * PA_PER_M + random.gauss(0, 0.12)
        ts.append(t)
        pa.append(p)
    return ts, pa


def fig_overview():
    ts, pa = scenario_lift()
    raw, y = run_hpf(pa, 8)
    base = [p - v for p, v in zip(pa, y)]     # 基準値 = 気圧 - 出力

    s = Svg(720, 500, "気圧、基準値、ハイパスフィルタの出力")
    # 上: 気圧と基準値
    p1 = Plot(s, 70, 40, 610, 170, (0, 60), (101310, 101332))
    p1.frame(range(0, 61, 10), range(101310, 101333, 5), None, "気圧 [Pa]")
    p1.curve(ts, pa, C_X, 1.3)
    p1.curve(ts, base, C_B, 2.2, "6 4")
    p1.legend([("気圧（センサの値）", C_X, None), ("基準値（ゆっくり追いかける）", C_B, "6 4")], p1.px(17), p1.py(101330))
    s.text(p1.px(11), p1.py(101330), "1 m 持ち上げる", 12, "middle", C_FALL, "bold")
    s.text(p1.px(41), p1.py(101330), "下ろす", 12, "middle", C_RISE, "bold")

    # 下: 出力
    p2 = Plot(s, 70, 280, 610, 170, (0, 60), (-14, 14))
    p2.frame(range(0, 61, 10), range(-12, 13, 4), "時間 [秒]", "変化（気圧 − 基準値）[Pa]")
    # LED が消える範囲 (標準モード ±0.78 Pa)
    s.rect(p2.x, p2.py(0.78), p2.w, p2.py(-0.78) - p2.py(0.78), fill="#999", opacity=0.18)
    s.text(p2.x + 6, p2.py(0.78) - 4, "この幅の中は LED が消える（標準モード ±0.78 Pa）", 11, "start", "#666")
    sign_colored(p2, ts, y)
    s.text(p2.px(14), p2.py(-12), "オレンジに光る", 12, "start", C_FALL, "bold")
    s.text(p2.px(44), p2.py(10), "青に光る", 12, "start", C_RISE, "bold")
    s.save("overview.svg")


def fig_step():
    """1 m 持ち上げて止めたときの出力。時定数と、shift による違い"""
    n = int(45 * FS)
    ts = [i / FS for i in range(n)]
    pa = [101325.0 - (PA_PER_M if t >= 3 else 0) for t in ts]

    s = Svg(720, 330, "1 m 持ち上げて止めたときの出力")
    p = Plot(s, 70, 40, 610, 230, (0, 45), (-13, 1))
    p.frame(range(0, 46, 5), range(-12, 1, 2), "時間 [秒]", "変化 [Pa]")
    curves = [(6, "#f2b47a", "shift = 6（約 2.1 秒）", "4 3"),
              (8, C_FALL, "shift = 8（約 8.5 秒）標準", None),
              (10, "#9a5a1c", "shift = 10（約 34 秒）", "1 3")]
    for shift, color, _, dash in curves:
        _, y = run_hpf(pa, shift)
        p.curve(ts, y, color, 2.4 if shift == 8 else 1.8, dash)

    # 時定数の印 (shift = 8)
    tau = 256 / FS
    v0 = -PA_PER_M
    v1 = v0 * math.exp(-1)
    s.line(p.px(3), p.py(v1), p.px(3 + tau), p.py(v1), "#999", 1, "3 3")
    s.line(p.px(3 + tau), p.py(v1), p.px(3 + tau), p.py(0), "#999", 1, "3 3")
    s.add(f'<circle cx="{p.px(3 + tau):.1f}" cy="{p.py(v1):.1f}" r="4" fill="{C_FALL}"/>')
    s.text(p.px(3 + tau) + 8, p.py(v1) + 16, "8.5 秒後に、最初の約 37 %（−4.3 Pa）", 12, "start", "#333")
    s.text(p.px(4.5), p.py(v0) + 4, "持ち上げた瞬間 −11.8 Pa", 12, "start", "#333")
    p.legend([(c[2], c[1], c[3]) for c in curves], 440, 230)
    s.save("step.svg")


def fig_ramp():
    """一定の速さで上り続けると、出力は「速さ x 時定数」で止まる"""
    n = int(60 * FS)
    ts = [i / FS for i in range(n)]
    speed = 1.0     # m/s (エレベーター)
    pa = []
    for t in ts:
        h = 0.0 if t < 5 else min(t - 5, 30) * speed
        pa.append(101325.0 - h * PA_PER_M)
    _, y = run_hpf(pa, 8)

    s = Svg(720, 330, "一定の速さで上り続けたときの出力")
    p = Plot(s, 70, 40, 610, 230, (0, 60), (-110, 10))
    p.frame(range(0, 61, 10), range(-100, 1, 20), "時間 [秒]", "変化 [Pa]")
    p.curve(ts, y, C_FALL, 2.4)
    lim = -speed * PA_PER_M * 256 / FS
    s.line(p.px(0), p.py(lim), p.px(60), p.py(lim), "#999", 1, "4 3")
    s.text(p.px(8), p.py(lim) + 18, f"速さ × 時定数 ≒ 11.8 Pa/秒 × 8.5 秒 ≒ {-lim:.0f} Pa", 12, "start", "#333")
    s.text(p.px(5) + 4, p.py(0) - 8, "上り始める（毎秒 1 m）", 12, "start", "#333")
    s.text(p.px(35) - 4, p.py(-30), "止まる", 12, "end", "#333")
    s.line(p.px(35), p.py(-55), p.px(35), p.py(5), "#bbb", 1, "2 3")
    s.save("ramp.svg")


def fig_chase():
    """基準値が、毎回、差の 1/256 だけ気圧に近づく様子 (分かりやすく 1/4 で描く)"""
    s = Svg(720, 250, "基準値が、気圧に少しずつ近づく")
    x0, x1 = 110, 650
    yb = 60
    k = 0.25
    gap = 1.0
    s.text(30, 30, "わかりやすいように、ここでは 1/4 ずつ近づく様子を描いています（実際は 1/256 ずつ）", 12, "start", "#666")
    for i in range(5):
        y = yb + i * 38
        bx = x1 - gap * (x1 - x0)
        s.text(30, y + 5, f"{i} 回目", 12, "start", "#555")
        s.line(x0 - 10, y, x1 + 10, y, "#ddd", 1)
        # 差 (= 出力)
        s.rect(bx, y - 7, x1 - bx, 14, fill=C_RISE, opacity=0.25)
        s.add(f'<circle cx="{x1}" cy="{y}" r="6" fill="{C_X}"/>')
        s.add(f'<circle cx="{bx:.1f}" cy="{y}" r="6" fill="{C_B}"/>')
        if i == 0:
            s.text(x1, y - 12, "気圧", 12, "middle", C_X, "bold")
            s.text(bx, y - 12, "基準値", 12, "middle", C_B, "bold")
            s.text((bx + x1) / 2, y - 12, "差 = 出力（LED の色）", 12, "middle", C_RISE, "bold")
        if i < 4:
            nx = bx + (x1 - bx) * k
            s.line(bx, y + 9, nx, y + 29, "#999", 1, None, "arrow")
        gap *= 1 - k
    s.save("chase.svg")


def fig_flow():
    """1 回 (1/30 秒) ごとの計算の流れ"""
    s = Svg(720, 270, "1 回ごとの計算の流れ")

    def box(x, y, w, h, title, sub, fill="#f5f5f5", stroke="#999"):
        s.rect(x, y, w, h, fill=fill, stroke=stroke, rx=8)
        s.text(x + w / 2, y + 24, title, 14, "middle", "#222", "bold")
        if sub:
            s.text(x + w / 2, y + 44, sub, 12, "middle", "#555")

    box(20, 40, 150, 60, "今の気圧", "x[n]（1/64 Pa 単位）", "#eeeeee")
    box(220, 40, 170, 60, "① 前回との差", "x[n] − x[n−1]", "#e8f0fb", C_RISE)
    box(440, 40, 250, 60, "② 前回の出力に足す", "y[n−1] + （①の差）", "#e8f0fb", C_RISE)
    box(440, 160, 250, 60, "③ 出力の 1/256 を引く", "− y[n−1] ÷ 256", "#fdf0e4", C_FALL)
    box(220, 160, 170, 60, "今の出力", "y[n] → LED の色", "#eeeeee")
    s.line(170, 70, 218, 70, "#555", 1.5, None, "arrow")
    s.line(390, 70, 438, 70, "#555", 1.5, None, "arrow")
    s.line(565, 100, 565, 158, "#555", 1.5, None, "arrow")
    s.line(440, 190, 392, 190, "#555", 1.5, None, "arrow")
    s.text(553, 135, "急な変化は、そのまま出力に入る", 12, "end", C_RISE)
    s.text(305, 245, "次の回（1/30 秒後）は、この y[n] が「前回の出力」になる", 12, "middle", "#555")
    s.text(575, 245, "ゆっくり 0 に戻る", 12, "start", C_FALL)
    s.save("flow.svg")


def led_color(pa, limit_pa=50 / 64, range_pa=753 / 64):
    """palette.cpp の deltaToColor と同じ (標準モード)"""
    rise = [(0, 0, 1), (0, 48, 128), (64, 192, 255), (255, 255, 255)]
    fall = [(1, 0, 0), (128, 48, 0), (255, 192, 40), (255, 255, 255)]
    a = abs(pa)
    if a < limit_pa:
        return (0, 0, 0)
    a = min(a, range_pa)
    f = (a - limit_pa) / (range_pa - limit_pa) * 3
    i = min(int(f), 2)
    m = f - i
    pal = rise if pa > 0 else fall
    return tuple(int(pal[i][c] * (1 - m) + pal[i + 1][c] * m) for c in range(3))


def fig_colorbar():
    s = Svg(720, 150, "変化の大きさと LED の色（標準モード）")
    x0, w, y, h = 40, 640, 40, 34
    lo, hi = -14.0, 14.0
    n = 280
    for i in range(n):
        v = lo + (hi - lo) * (i + 0.5) / n
        r, g, b = led_color(v)
        s.rect(x0 + w * i / n, y, w / n + 0.6, h, fill=f"rgb({r},{g},{b})")
    s.rect(x0, y, w, h, stroke="#888")
    for v, lab in ((-11.8, "−11.8"), (0, "±0.78"), (11.8, "+11.8")):
        xx = x0 + (v - lo) / (hi - lo) * w
        s.line(xx, y + h, xx, y + h + 6, "#666")
        s.text(xx, y + h + 20, lab, 11, "middle", "#555")
    s.text(x0, y - 10, "← 気圧が下がる（持ち上げた）", 12, "start", C_FALL, "bold")
    s.text(x0 + w, y - 10, "気圧が上がる（下ろした） →", 12, "end", C_RISE, "bold")
    s.text(x0 + w / 2, y + h + 44, "変化 [Pa]　±0.78 Pa（約 7 cm）より小さいと消灯、±11.8 Pa（約 1 m）で白", 12, "middle", "#555")
    s.save("colorbar.svg")


if __name__ == "__main__":
    fig_overview()
    fig_chase()
    fig_flow()
    fig_step()
    fig_ramp()
    fig_colorbar()
