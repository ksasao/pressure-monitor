// pressure-monitor (esp32c3-bmp581) の記録を、Web Serial で操作する (状態、記録の開始・停止、CSV の保存、消去)。
// 基板のシリアルのコマンド (firmware/esp32c3-bmp581/README.md の「シリアルからの操作」) を送る。
// tools/serial-command.py の status、start、stop、save、clear と同じこと。
//
// ポートを開いても、基板をリセットしないように、RTS と DTR を下ろす
// (ESP32-C3 の USB では、RTS でリセット、DTR で BOOT を操作する)。
import { binToCsv, binName } from "./logbin.js?v=20261227b";

const $ = (id) => document.getElementById(id);
const els = {
  connect: $("logConnectBtn"),
  disconnect: $("logDisconnectBtn"),
  status: $("logStatusBtn"),
  start: $("logStartBtn"),
  stop: $("logStopBtn"),
  save: $("logSaveBtn"),
  clear: $("logClearBtn"),
  interval: $("logInterval"),
  saveBin: $("logSaveBin"),
  bar: $("logBar"),
  msg: $("logMsg"),
  info: $("logInfo"),
  out: $("logOut"),
};

// 記録の間隔 [ms] (基板に送る値。0 = 1/30 秒)
const INTERVAL_LABEL = { "0": "1/30 秒", "1000": "1 秒", "30000": "30 秒" };

let port = null;
let reader = null;
let readLoopDone = null;
let busy = false;
let state = {};               // status の値 ("log.state" など)
let lineBuf = [];             // 受け取った行のうち、まだ渡していないもの
let lineWaiters = [];
let pending = new Uint8Array(0);
let binSink = null;           // dump の受信中: { need, chunks, got, resolve }

const enc = new TextEncoder();
const dec = new TextDecoder();
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function out(message) {
  const ts = new Date().toLocaleTimeString("ja-JP", { hour12: false });
  els.out.textContent += `\n[${ts}] ${message}`;
  els.out.scrollTop = els.out.scrollHeight;
}

function setMsg(type, message) {
  els.msg.className = "status" + (type ? " " + type : "");
  els.msg.textContent = message;
}

function updateButtons() {
  const on = !!port && !busy;
  els.connect.disabled = !!port || busy || !("serial" in navigator);
  els.disconnect.disabled = !port || busy;
  els.status.disabled = !on;
  const rec = state["log.state"] === "recording";
  els.start.disabled = !on || rec;
  els.interval.disabled = !on || rec;
  els.stop.disabled = !on || !rec;
  const has = state["log.state"] && state["log.state"] !== "none" && !rec;
  els.save.disabled = !on || !has;
  els.saveBin.disabled = !on || !has;
  els.clear.disabled = !on || rec || state["log.state"] === "none";
}

// ---------------------------------------------------------------- 受信
// 受け取ったバイトを、行に分ける。dump の受信中は、決まったバイト数を、そのまま渡す
function feed(bytes) {
  let buf = pending.length ? concat(pending, bytes) : bytes;
  pending = new Uint8Array(0);
  let i = 0;
  while (i < buf.length) {
    if (binSink) {
      const n = Math.min(binSink.need - binSink.got, buf.length - i);
      binSink.chunks.push(buf.slice(i, i + n));
      binSink.got += n;
      i += n;
      binSink.progress(binSink.got / binSink.need);
      if (binSink.got >= binSink.need) {
        const s = binSink;
        binSink = null;
        s.resolve(concat(...s.chunks));
      }
      continue;
    }
    const nl = buf.indexOf(0x0a, i);
    if (nl < 0) { pending = buf.slice(i); break; }
    const line = dec.decode(buf.subarray(i, nl)).replace(/\r$/, "");
    i = nl + 1;
    pushLine(line);
    // 「# dump: begin <バイト数>」のすぐあとから、記録のデータが来る
    const m = /^# dump: begin (\d+)/.exec(line);
    if (m && dumpExpect) {
      const need = Number(m[1]);
      const d = dumpExpect;
      dumpExpect = null;
      if (need === 0) { d.resolve(new Uint8Array(0)); continue; }
      binSink = { need, got: 0, chunks: [], resolve: d.resolve, progress: d.progress };
    }
  }
}

let dumpExpect = null;

function concat(...arrs) {
  const n = arrs.reduce((s, a) => s + a.length, 0);
  const r = new Uint8Array(n);
  let o = 0;
  for (const a of arrs) { r.set(a, o); o += a.length; }
  return r;
}

function pushLine(line) {
  // 気圧の CSV の行 (30Hz) と # perf は、読み飛ばす。# の行と === の行だけを使う
  if (!(line.startsWith("#") || line.startsWith("==="))) return;
  if (line.startsWith("# perf")) return;
  if (!line.startsWith("# status ") && !line.startsWith("# dump: begin")) out(line);
  if (lineWaiters.length) {
    for (const w of [...lineWaiters]) {
      if (w.test(line)) {
        lineWaiters.splice(lineWaiters.indexOf(w), 1);
        w.resolve(line);
      }
    }
  }
  lineBuf.push(line);
  if (lineBuf.length > 400) lineBuf.splice(0, lineBuf.length - 400);
}

// test(行) が true になる行を待つ。時間切れなら null
function waitLine(test, ms) {
  return new Promise((resolve) => {
    const w = { test, resolve };
    lineWaiters.push(w);
    setTimeout(() => {
      const i = lineWaiters.indexOf(w);
      if (i >= 0) { lineWaiters.splice(i, 1); resolve(null); }
    }, ms);
  });
}

async function readLoop() {
  while (port && port.readable) {
    reader = port.readable.getReader();
    try {
      for (;;) {
        const { value, done } = await reader.read();
        if (done) break;
        if (value && value.length) feed(value);
      }
    } catch (err) {
      if (port) out(`受信の警告: ${err?.message || err}`);
    } finally {
      try { reader.releaseLock(); } catch (_) {}
      reader = null;
    }
    if (!port) break;
    await sleep(100);
  }
}

async function send(cmd) {
  const w = port.writable.getWriter();
  try { await w.write(enc.encode(cmd + "\n")); } finally { w.releaseLock(); }
}

// ---------------------------------------------------------------- 操作
async function connect() {
  busy = true; updateButtons();
  try {
    if (window.pmFlasherConnected && window.pmFlasherConnected()) {
      throw new Error("書き込みの「接続」が使っています。先に、上の「切断」を押してください");
    }
    const p = await navigator.serial.requestPort();
    await p.open({ baudRate: 115200, bufferSize: 65536 });
    // リセットしないように、RTS、DTR の順に下ろす (Windows では、RTS は DTR を書いたときに送られる)
    try { await p.setSignals({ requestToSend: false }); } catch (_) {}
    try { await p.setSignals({ dataTerminalReady: false }); } catch (_) {}
    port = p;
    readLoopDone = readLoop();
    out("基板に接続しました。");
    busy = false;
    await refresh();
  } catch (err) {
    if (err?.name === "NotFoundError") {
      setMsg("warn", "ポートを選びませんでした。");
    } else {
      out(`接続エラー: ${err?.message || err}`);
      setMsg("error", `接続できませんでした: ${err?.message || err}`);
    }
    await closePort();
  } finally {
    busy = false; updateButtons();
  }
}

async function closePort() {
  const p = port;
  port = null;
  if (binSink) { binSink = null; }
  try { if (reader) await reader.cancel(); } catch (_) {}
  try { if (readLoopDone) await readLoopDone; } catch (_) {}
  readLoopDone = null;
  try { if (p) await p.close(); } catch (_) {}
}

async function disconnect() {
  busy = true; updateButtons();
  await closePort();
  state = {};
  showInfo();
  out("切断しました。");
  setMsg("", "切断しました。");
  busy = false; updateButtons();
}

// status を送り、「# status 名前=値」の行を集める
async function readStatus() {
  const got = {};
  const done = waitLine((l) => l.startsWith("# status end="), 4000);
  const collect = (l) => {
    const m = /^# status ([^=\s]+)=(.*)$/.exec(l);
    if (m) got[m[1]] = m[2];
    return false;
  };
  lineWaiters.push({ test: collect, resolve() {} });
  await send("status");
  const end = await done;
  lineWaiters = lineWaiters.filter((w) => w.test !== collect);
  if (!end) throw new Error("基板から応答がありません（記録中のファームウェアが古いか、別のアプリがポートを使っている可能性があります）");
  return got;
}

function showInfo() {
  const rows = [];
  const s = state;
  const add = (k, v) => { if (v != null && v !== "") rows.push([k, v]); };
  add("装置の名前", s.name);
  add("ファームウェア", s.firmware);
  add("電池", s.battery_mv ? `${(Number(s.battery_mv) / 1000).toFixed(2)} V` + (s.battery ? `（${s.battery.split(" ")[0]}）` : "") : null);
  const stName = { recording: "記録中", stopped: "停止した", full: "いっぱいで止まった",
                   power_loss: "電源が切れて終わった", low_battery: "電池切れの前に止めた", none: "記録なし" };
  add("記録の状態", s["log.state"] ? (stName[s["log.state"]] || s["log.state"]) : null);
  add("記録の開始", s["log.start"]);
  add("記録の間隔", s["log.interval"]);
  if (s["log.samples"]) {
    const m = /^(\d+).*remaining=([\d.]+)h/.exec(s["log.samples"]);
    add("サンプル数", m ? `${Number(m[1]).toLocaleString()}（残り 約 ${m[2]} 時間）` : s["log.samples"]);
  }
  add("表示モード", s.display_mode);
  add("Wi-Fi", s.wifi === "off" ? "オフ" : s["wifi.ap"] ? "オン（設定モード）" : s.wifi);
  els.info.innerHTML = "";
  for (const [k, v] of rows) {
    const tr = document.createElement("tr");
    const th = document.createElement("th"); th.textContent = k;
    const td = document.createElement("td"); td.textContent = v;
    tr.append(th, td);
    els.info.appendChild(tr);
  }
}

async function refresh(quiet = false) {
  state = await readStatus();
  showInfo();
  updateButtons();
  if (!quiet) {
    const st = state["log.state"];
    setMsg("ok", st === "recording" ? "記録中です。" :
                 st === "none" || !st ? "記録はありません。「記録開始」で始められます。" :
                 "記録が残っています。「CSV を保存」で保存できます。");
  }
}

async function run(fn) {
  if (busy || !port) return;
  busy = true; updateButtons();
  try { await fn(); } catch (err) {
    out(`エラー: ${err?.message || err}`);
    setMsg("error", err?.message || String(err));
  } finally {
    busy = false; updateButtons();
  }
}

async function startRec() {
  await refresh(true);
  const st = state["log.state"];
  if (st === "recording") { setMsg("warn", "すでに記録中です。"); return; }
  if (st && st !== "none") {
    if (!confirm("記録を始めると、基板に残っている記録は消えます。保存してありますか？\n（保存していなければ「キャンセル」を押して、先に「CSV を保存」してください）")) {
      setMsg("", "やめました。");
      return;
    }
  }
  const iv = els.interval.value;
  const tz = new Date().getTimezoneOffset();
  out(`記録を始めます（${INTERVAL_LABEL[iv]}間隔）。`);
  const res = waitLine((l) => l.startsWith("# log: recording started") || l.startsWith("# rec: error"), 8000);
  await send(`start ${iv} ${Date.now()} ${tz}`);
  const line = await res;
  if (!line) throw new Error("記録の開始を確かめられませんでした（「状態」で確かめてください）");
  if (line.startsWith("# rec: error")) throw new Error("記録を始められませんでした: " + line.slice(13));
  await refresh(true);
  setMsg("ok", `記録を始めました（${INTERVAL_LABEL[iv]}間隔）。USB を抜いても、記録は続きます。`);
}

async function stopRec() {
  const res = waitLine((l) => l.startsWith("# log: recording stopped"), 8000);
  // パソコンの時計を送り、記録の間の、基板の時計のずれを補正する
  await send(`stop ${Date.now()}`);
  const line = await res;
  await refresh(true);
  setMsg(line ? "ok" : "warn", line ? "記録を止めました。「CSV を保存」で保存できます。"
                                    : "停止を確かめられませんでした（「状態」で確かめてください）");
}

function crc32(u8) {
  let c, crc = 0xffffffff;
  const t = crc32.t || (crc32.t = (() => {
    const a = new Uint32Array(256);
    for (let n = 0; n < 256; n++) {
      c = n;
      for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
      a[n] = c >>> 0;
    }
    return a;
  })());
  for (let i = 0; i < u8.length; i++) crc = t[(crc ^ u8[i]) & 0xff] ^ (crc >>> 8);
  return (crc ^ 0xffffffff) >>> 0;
}

function pad(v, n) { return String(v).padStart(n, "0"); }
function fileName(name, ext) {
  const d = new Date();
  return "pressure-monitor_" + (name ? name.replace(/[\\/:*?"<>|\s]/g, "_") + "_" : "") +
    d.getFullYear() + pad(d.getMonth() + 1, 2) + pad(d.getDate(), 2) + "-" +
    pad(d.getHours(), 2) + pad(d.getMinutes(), 2) + pad(d.getSeconds(), 2) + ext;
}
function download(blob, name) {
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url; a.download = name;
  document.body.appendChild(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 60000);
}

async function saveCsv() {
  await refresh(true);
  if (state["log.state"] === "recording") throw new Error("記録中です。先に「停止」を押してください");
  if (!state["log.state"] || state["log.state"] === "none") throw new Error("記録がありません");
  els.bar.style.width = "0";
  setMsg("", "記録を受信しています...");
  const t0 = performance.now();
  const err = waitLine((l) => l.startsWith("# dump: error"), 30000);
  const data = new Promise((resolve) => {
    dumpExpect = {
      resolve,
      progress: (f) => {
        els.bar.style.width = Math.floor(f * 100) + "%";
        setMsg("", `記録を受信しています... ${Math.floor(f * 100)}%`);
      },
    };
  });
  const endLine = waitLine((l) => /^# dump: end \d+ crc32=/.test(l), 600000);
  await send("dump");
  // 受信が止まったら、知らせる
  let lastGot = -1, stall = 0;
  const watch = setInterval(() => {
    const g = binSink ? binSink.got : -1;
    if (binSink && g === lastGot) { if (++stall >= 10) setMsg("warn", "受信が止まっています（USB の接続を確かめてください）"); }
    else stall = 0;
    lastGot = g;
  }, 1000);
  try {
    const first = await Promise.race([data, err, sleep(30000).then(() => "timeout")]);
    if (!first || first === "timeout") throw new Error("基板から応答がありません");
    if (typeof first === "string") {
      dumpExpect = null;
      throw new Error(first.includes("recording") ? "記録中です。先に「停止」を押してください" :
                      first.includes("no_log") ? "記録がありません" : "保存できません: " + first);
    }
    const bin = first;
    const end = await endLine;
    if (!end) throw new Error("終わりの行がありません。もう一度「CSV を保存」を押してください");
    const m = /^# dump: end (\d+) crc32=([0-9a-f]{8})/.exec(end);
    const crc = crc32(bin);
    if (Number(m[1]) !== bin.length || parseInt(m[2], 16) !== crc) {
      throw new Error("受け取ったデータが壊れています。もう一度「CSV を保存」を押してください（基板の記録は消えていません）");
    }
    const sec = ((performance.now() - t0) / 1000).toFixed(1);
    out(`受信しました: ${(bin.length / 1048576).toFixed(2)} MB（${sec} 秒）`);
    const ab = bin.buffer.slice(bin.byteOffset, bin.byteOffset + bin.length);
    const name = binName(ab);
    const csvName = fileName(name, ".csv");
    if (els.saveBin.checked) download(new Blob([bin], { type: "application/octet-stream" }), csvName.replace(/\.csv$/, ".bin"));
    const blob = await binToCsv(ab, (f) => {
      els.bar.style.width = Math.floor(f * 100) + "%";
      setMsg("", `CSV を作成しています... ${Math.floor(f * 100)}%`);
    });
    download(blob, csvName);
    els.bar.style.width = "100%";
    out(`保存しました: ${csvName}（${(blob.size / 1048576).toFixed(1)} MB）`);
    setMsg("ok", `保存しました: ${csvName}。基板の記録は残っています（消すときは「消去」）。`);
  } finally {
    clearInterval(watch);
    dumpExpect = null;
    binSink = null;
  }
}

async function clearLog() {
  await refresh(true);
  if (state["log.state"] === "recording") throw new Error("記録中です。先に「停止」を押してください");
  if (!confirm("基板の中の記録を、全て消去します。保存してありますか？")) { setMsg("", "やめました。"); return; }
  const res = waitLine((l) => l.startsWith("# log: cleared"), 15000);
  await send("clear");
  const line = await res;
  await refresh(true);
  setMsg(line ? "ok" : "warn", line ? "記録を消去しました。" : "消去を確かめられませんでした（「状態」で確かめてください）");
}

// ---------------------------------------------------------------- 初期化
els.connect.addEventListener("click", connect);
els.disconnect.addEventListener("click", disconnect);
els.status.addEventListener("click", () => run(() => refresh()));
els.start.addEventListener("click", () => run(startRec));
els.stop.addEventListener("click", () => run(stopRec));
els.save.addEventListener("click", () => run(saveCsv));
els.clear.addEventListener("click", () => run(clearLog));
window.pmLogConnected = () => !!port;
if (navigator.serial) {
  navigator.serial.addEventListener("disconnect", (e) => {
    if (port && e.target === port) {
      out("USB が切れました。");
      port = null; state = {}; showInfo();
      setMsg("warn", "USB が切れました。もう一度「接続」を押してください。");
      updateButtons();
    }
  });
}
if (!("serial" in navigator)) {
  setMsg("error", "このブラウザは Web Serial に対応していません。パソコンの Chrome または Edge で開いてください。");
} else {
  setMsg("", "基板を USB でつなぎ、「接続」を押してください。");
}
updateButtons();
