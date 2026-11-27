// Dashboard page served by the ESP32 at "/". Polls /data ~5x per second.
// Fully self-contained (no CDN / web fonts): in AP mode the viewer has no internet.
#pragma once

const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="color-scheme" content="light dark">
<title>Bed Monitor</title>
<style>
:root {
  --bg: #f4f4f2; --surface: #ffffff; --surface-2: #f8f8f6; --sunken: #efeeeb;
  --border: #e3e2de; --border-strong: #cbc9c3;
  --text: #171716; --text-2: #55534e; --text-3: #8b8981;
  --accent: #2a78d6;
  --good: #0ca30c;    --good-ink: #0a7a0a;
  --warning: #fab219; --warning-ink: #8a5a00;
  --serious: #ec835a; --serious-ink: #b14d1f;
  --critical: #d03b3b; --critical-ink: #b42f2f;
  --neutral: #a3a199; --fault: #5f5c55;
  --shadow: 0 1px 2px rgba(20,20,18,.04), 0 1px 1px rgba(20,20,18,.03);
  --radius: 10px;
  color-scheme: light;
}
@media (prefers-color-scheme: dark) {
  :root:not([data-theme="light"]) {
    --bg: #111110; --surface: #1a1a19; --surface-2: #1f1f1e; --sunken: #242423;
    --border: #2d2d2b; --border-strong: #3d3d3a;
    --text: #f0efec; --text-2: #c3c2b7; --text-3: #8e8c84;
    --accent: #3987e5;
    --good-ink: #46c046; --warning-ink: #fab219; --serious-ink: #ef9370; --critical-ink: #ef6262;
    --neutral: #6f6d66; --fault: #a7a49b;
    --shadow: none;
    color-scheme: dark;
  }
}
:root[data-theme="dark"] {
  --bg: #111110; --surface: #1a1a19; --surface-2: #1f1f1e; --sunken: #242423;
  --border: #2d2d2b; --border-strong: #3d3d3a;
  --text: #f0efec; --text-2: #c3c2b7; --text-3: #8e8c84;
  --accent: #3987e5;
  --good-ink: #46c046; --warning-ink: #fab219; --serious-ink: #ef9370; --critical-ink: #ef6262;
  --neutral: #6f6d66; --fault: #a7a49b;
  --shadow: none;
  color-scheme: dark;
}

* { box-sizing: border-box; }
html { -webkit-text-size-adjust: 100%; }
body {
  margin: 0; background: var(--bg); color: var(--text);
  font: 14px/1.45 -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, "Helvetica Neue", Arial, sans-serif;
  font-variant-numeric: tabular-nums;
  -webkit-font-smoothing: antialiased;
}
button { font: inherit; color: inherit; }
svg.i { width: 18px; height: 18px; fill: none; stroke: currentColor; stroke-width: 1.75;
        stroke-linecap: round; stroke-linejoin: round; flex: none; }

/* ---------- top bar ---------- */
.bar {
  position: sticky; top: 0; z-index: 5;
  background: color-mix(in srgb, var(--bg) 88%, transparent);
  -webkit-backdrop-filter: saturate(1.4) blur(10px); backdrop-filter: saturate(1.4) blur(10px);
  border-bottom: 1px solid var(--border);
}
.bar-in { max-width: 1200px; margin: 0 auto; padding: 10px 16px; display: flex; align-items: center; gap: 12px; }
.brand { display: flex; align-items: center; gap: 10px; min-width: 0; }
.mark { width: 30px; height: 30px; border-radius: 8px; background: var(--text); color: var(--bg);
        display: grid; place-items: center; }
.mark svg { width: 18px; height: 18px; }
.brand b { font-size: 15px; font-weight: 600; letter-spacing: -.01em; display: block; }
.brand small { color: var(--text-3); font-size: 12px; display: block; white-space: nowrap; }
.spacer { flex: 1; }
.conn { display: inline-flex; align-items: center; gap: 7px; font-size: 12.5px; color: var(--text-2);
        padding: 5px 10px; border: 1px solid var(--border); border-radius: 999px; background: var(--surface); }
.conn i { width: 7px; height: 7px; border-radius: 50%; background: var(--good); }
.conn.stale i { background: var(--warning); }
.conn.off i { background: var(--critical); }
.conn.live i { box-shadow: 0 0 0 0 color-mix(in srgb, var(--good) 50%, transparent); animation: ping 2s infinite; }
@keyframes ping { 70% { box-shadow: 0 0 0 6px transparent; } 100% { box-shadow: 0 0 0 0 transparent; } }
.icon-btn { width: 34px; height: 34px; display: grid; place-items: center; border-radius: 8px;
            border: 1px solid var(--border); background: var(--surface); color: var(--text-2); cursor: pointer; }
.icon-btn:hover { color: var(--text); border-color: var(--border-strong); }
.icon-btn[aria-pressed="true"] { color: var(--text); background: var(--sunken); }

.notice { max-width: 1200px; margin: 12px auto 0; padding: 0 16px; }
.notice div { display: flex; gap: 10px; align-items: flex-start; padding: 10px 12px; border-radius: 8px;
              background: color-mix(in srgb, var(--warning) 12%, var(--surface));
              border: 1px solid color-mix(in srgb, var(--warning) 40%, var(--border)); color: var(--text); font-size: 13px; }
.notice svg { color: var(--warning-ink); margin-top: 1px; }
.notice code { font: 12px ui-monospace, SFMono-Regular, Menlo, monospace; background: var(--sunken); padding: 1px 5px; border-radius: 4px; }

main { max-width: 1200px; margin: 0 auto; padding: 16px 16px 40px; display: grid; gap: 16px; }

/* ---------- status hero ---------- */
.hero {
  --c: var(--neutral); --ink: var(--text-2);
  background: color-mix(in srgb, var(--c) 9%, var(--surface));
  border: 1px solid color-mix(in srgb, var(--c) 35%, var(--border));
  border-radius: 14px; padding: 18px 20px; display: grid; gap: 16px;
  transition: background-color .3s, border-color .3s;
}
.hero-top { display: flex; gap: 16px; align-items: flex-start; }
.badge { width: 48px; height: 48px; border-radius: 12px; background: var(--c); color: #fff;
         display: grid; place-items: center; flex: none; }
.badge svg { width: 26px; height: 26px; stroke-width: 2; }
.hero-txt { flex: 1; min-width: 0; }
.eyebrow .t-inline { display: none; }
.eyebrow { font-size: 11.5px; font-weight: 600; letter-spacing: .06em; text-transform: uppercase; color: var(--text-3); }
.state { font-size: 28px; font-weight: 650; letter-spacing: -.02em; line-height: 1.15; color: var(--ink); margin: 2px 0 4px; }
.desc { color: var(--text-2); margin: 0; max-width: 60ch; }
.chips { display: flex; flex-wrap: wrap; gap: 6px; margin-top: 10px; }
.chip { font-size: 12.5px; padding: 3px 9px; border-radius: 999px; background: var(--surface);
        border: 1px solid var(--border); color: var(--text-2); }
.chip b { font-weight: 600; color: var(--text); }
.timer { text-align: right; flex: none; }
.timer b { display: block; font-size: 22px; font-weight: 600; letter-spacing: -.01em; }
.timer span { font-size: 12px; color: var(--text-3); }
.hero .ack { display: none; }

.track { display: grid; grid-template-columns: repeat(6, 1fr); gap: 4px; }
.track div { font-size: 11.5px; color: var(--text-3); }
.track div::before { content: ""; display: block; height: 4px; border-radius: 2px; background: var(--border); margin-bottom: 6px; }
.track div.on { color: var(--text); font-weight: 600; }
.track div.on::before { background: var(--c); }

.hero[data-state="ALARM"] { background: var(--critical); border-color: var(--critical); color: #fff; }
.hero[data-state="ALARM"] .badge { background: #fff; color: var(--critical); animation: pulse 1.2s ease-in-out infinite; }
.hero[data-state="ALARM"] .state, .hero[data-state="ALARM"] .desc,
.hero[data-state="ALARM"] .eyebrow, .hero[data-state="ALARM"] .timer span { color: #fff; }
.hero[data-state="ALARM"] .eyebrow, .hero[data-state="ALARM"] .timer span { opacity: .8; }
.hero[data-state="ALARM"] .chip { background: rgba(255,255,255,.14); border-color: rgba(255,255,255,.28); color: #fff; }
.hero[data-state="ALARM"] .chip b { color: #fff; }
.hero[data-state="ALARM"] .track div { color: rgba(255,255,255,.75); }
.hero[data-state="ALARM"] .track div::before { background: rgba(255,255,255,.25); }
.hero[data-state="ALARM"] .track div.on { color: #fff; }
.hero[data-state="ALARM"] .track div.on::before { background: #fff; }
.hero[data-state="ALARM"] .ack { display: inline-flex; }
@keyframes pulse { 50% { transform: scale(.92); opacity: .85; } }

/* ---------- layout + cards ---------- */
.layout { display: grid; grid-template-columns: minmax(0, 1.55fr) minmax(300px, 1fr); gap: 16px; align-items: start; }
.col { display: grid; gap: 16px; min-width: 0; }
.card { background: var(--surface); border: 1px solid var(--border); border-radius: var(--radius); box-shadow: var(--shadow); min-width: 0; }
.card-h { display: flex; align-items: baseline; justify-content: space-between; gap: 12px; padding: 14px 16px 0; }
.card-h h2 { margin: 0; font-size: 13px; font-weight: 600; letter-spacing: -.005em; }
.card-h span { font-size: 12px; color: var(--text-3); }
.card-b { padding: 12px 16px 16px; }

canvas { display: block; width: 100%; }
.legend { display: flex; flex-wrap: wrap; gap: 6px 16px; font-size: 12px; color: var(--text-2); padding: 0 16px 14px; }
.legend span { display: inline-flex; align-items: center; gap: 6px; }
.legend svg { width: 22px; height: 10px; }

.kv { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); border-top: 1px solid var(--border); }
.kv div { padding: 10px 16px; border-right: 1px solid var(--border); }
.kv div:last-child { border-right: 0; }
.kv dt { font-size: 11.5px; color: var(--text-3); margin-bottom: 2px; }
.kv dd { margin: 0; font-weight: 600; font-size: 14px; }

/* load */
.total { display: flex; align-items: baseline; gap: 6px; }
.total b { font-size: 34px; font-weight: 650; letter-spacing: -.03em; line-height: 1; }
.total span { color: var(--text-3); font-size: 14px; }
.corners { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; margin-top: 14px; }
.corner { background: var(--surface-2); border: 1px solid var(--border); border-radius: 8px; padding: 8px 10px; }
.corner header { display: flex; justify-content: space-between; font-size: 11.5px; color: var(--text-3); }
.corner b { display: block; font-size: 15px; font-weight: 600; margin: 2px 0 6px; }
.share { height: 4px; border-radius: 2px; background: var(--sunken); overflow: hidden; }
.share i { display: block; height: 100%; width: 0; background: var(--accent); border-radius: 2px; transition: width .25s; }

/* indicators */
.ind { padding: 11px 0; border-top: 1px solid var(--border); }
.ind:first-child { border-top: 0; padding-top: 2px; }
.ind-h { display: flex; justify-content: space-between; align-items: baseline; gap: 8px; }
.ind-h span { color: var(--text-2); font-size: 13px; }
.ind-h b { font-weight: 600; font-size: 14px; }
.ind-h b small { font-weight: 400; color: var(--text-3); font-size: 12px; margin-left: 2px; }
.ind.hot .ind-h b { color: var(--lvl); }
.meter { position: relative; height: 6px; margin: 8px 0 4px; border-radius: 3px; background: var(--sunken); }
.meter .fill { position: absolute; top: 0; bottom: 0; border-radius: 3px; background: var(--text-3); transition: left .2s, width .2s, background-color .2s; }
.ind.hot .meter .fill { background: var(--lvl-fill); }
.meter .tick { position: absolute; top: -3px; bottom: -3px; width: 2px; margin-left: -1px; border-radius: 1px; background: var(--tc); box-shadow: 0 0 0 1.5px var(--surface); }
.meter .zero { position: absolute; top: -2px; bottom: -2px; width: 1px; background: var(--border-strong); }
.ind-f { display: flex; justify-content: space-between; font-size: 11.5px; color: var(--text-3); }
.ind.idle .meter .fill { opacity: 0; }
.ind.idle .ind-h b { color: var(--text-3); }

/* actions */
.actions { display: grid; gap: 8px; }
.btn { display: inline-flex; align-items: center; justify-content: center; gap: 8px; height: 40px; padding: 0 16px;
       border-radius: 8px; border: 1px solid var(--border-strong); background: var(--surface); cursor: pointer; font-weight: 550; }
.btn:hover { background: var(--surface-2); }
.btn:active { transform: translateY(1px); }
.btn.primary { background: var(--text); color: var(--bg); border-color: var(--text); }
.btn.primary:hover { opacity: .9; }
.btn.light { background: #fff; color: var(--critical); border-color: #fff; }
.btn:focus-visible, .icon-btn:focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
.hint { font-size: 12px; color: var(--text-3); margin: 2px 0 0; }

footer { max-width: 1200px; margin: 0 auto; padding: 0 16px 28px; font-size: 12px; color: var(--text-3);
         display: flex; justify-content: space-between; gap: 12px; flex-wrap: wrap; }

/* dialog + toast */
dialog { border: 1px solid var(--border); border-radius: 14px; padding: 0; width: min(400px, calc(100vw - 32px));
         background: var(--surface); color: var(--text); box-shadow: 0 20px 50px rgba(0,0,0,.25); }
dialog::backdrop { background: rgba(10,10,10,.45); }
dialog .d-b { padding: 20px 20px 4px; }
dialog h3 { margin: 0 0 6px; font-size: 16px; }
dialog p { margin: 0; color: var(--text-2); }
dialog .d-f { display: flex; justify-content: flex-end; gap: 8px; padding: 16px 20px 20px; }
.toast { position: fixed; left: 50%; bottom: 24px; transform: translate(-50%, 20px); opacity: 0;
         background: var(--text); color: var(--bg); padding: 9px 14px; border-radius: 8px; font-size: 13px;
         transition: opacity .2s, transform .2s; pointer-events: none; z-index: 20; }
.toast.show { opacity: 1; transform: translate(-50%, 0); }

@media (max-width: 880px) {
  .layout { grid-template-columns: minmax(0, 1fr); }
}
@media (max-width: 560px) {
  .brand small { display: none; }
  .hero { padding: 16px; }
  .hero-top { gap: 12px; }
  .state { font-size: 24px; }
  .badge { width: 40px; height: 40px; border-radius: 10px; }
  .badge svg { width: 22px; height: 22px; }
  .timer { display: none; }
  .eyebrow .t-inline { display: inline; }
  .track div { font-size: 0; }
  .track div.on { font-size: 11px; }
  .kv { grid-template-columns: 1fr 1fr; }
  .kv div:nth-child(2) { border-right: 0; }
  .kv div:nth-child(-n+2) { border-bottom: 1px solid var(--border); }
  .conn span { display: none; }
}
/* landscape tablets / laptops: fit the whole dashboard in one screen, no page scroll.
   Bed plot on the left at full height; status and the other cards on the right. */
@media (min-width: 900px) and (min-height: 560px) and (orientation: landscape) {
  body { display: flex; flex-direction: column; height: 100vh; height: 100dvh; overflow: hidden; }
  .notice, footer { width: 100%; }
  main { flex: 1; min-height: 0; width: 100%; overflow: auto; padding-bottom: 12px;
         --posw: clamp(300px, calc((100dvh - 290px) * .667 + 102px), 46vw);
         grid-template-columns: var(--posw) minmax(0, 1fr) minmax(0, 1fr);
         grid-template-rows: auto auto auto 1fr auto; align-items: start;
         grid-template-areas: "pos hero hero" "pos load risk" "pos load ctrl" "pos . ." "pos base base"; }
  .layout, .col { display: contents; }
  main { gap: 10px; padding-top: 10px; }
  .hero { grid-area: hero; padding: 10px 16px; gap: 8px 0; grid-template-columns: minmax(0, 1fr) auto; align-items: center; }
  .hero-top { grid-column: 1 / -1; }
  .hero .ack { margin-left: 14px; height: 32px; }  /* alarm button sits beside the track, not below it */
  .chips { display: none; }         /* same number is in the risk indicators card */
  .desc { max-width: none; }
  .total b { font-size: 28px; }
  .corners { margin-top: 10px; }
  .card-b { padding-top: 10px; padding-bottom: 12px; }
  .btn { padding: 0 10px; white-space: nowrap; }
  .hint { display: none; }
  .a-pos { grid-area: pos; align-self: stretch; display: flex; flex-direction: column; min-height: 0;
           contain: size; }  /* take the height the right column gives; the canvas is fitted to it */
  .a-pos .card-b { flex: 1 1 0; min-height: 0; overflow: hidden; display: flex; justify-content: center; align-items: center; }
  .a-base { grid-area: base; }
  .a-load { grid-area: load; align-self: stretch; display: flex; flex-direction: column; }  /* as tall as risk + controls */
  .a-load .card-b { flex: 1; display: flex; flex-direction: column; }
  .a-load .corners { flex: 1; grid-template-rows: 1fr 1fr; }  /* tiles share the spare height */
  .a-load .corner { display: flex; flex-direction: column; justify-content: center; }
  .a-risk { grid-area: risk; }
  .a-ctrl { grid-area: ctrl; }
  footer { padding-bottom: 10px; }
}
@media (prefers-reduced-motion: reduce) { * { animation: none !important; transition: none !important; } }
</style>
</head><body>

<svg width="0" height="0" style="position:absolute" aria-hidden="true">
  <symbol id="i-bed" viewBox="0 0 24 24"><path d="M3 19V6M3 15h18v4M21 15v-3a3 3 0 0 0-3-3h-7v6"/><circle cx="7" cy="11.5" r="1.8"/></symbol>
  <symbol id="i-safe" viewBox="0 0 24 24"><circle cx="12" cy="12" r="9"/><path d="M8 12.5l2.7 2.7L16.2 9.5"/></symbol>
  <symbol id="i-watch" viewBox="0 0 24 24"><path d="M2.5 12S6 5.5 12 5.5 21.5 12 21.5 12 18 18.5 12 18.5 2.5 12 2.5 12z"/><circle cx="12" cy="12" r="3"/></symbol>
  <symbol id="i-warning" viewBox="0 0 24 24"><path d="M10.3 4.2L2.6 17.6A2 2 0 0 0 4.3 20.6h15.4a2 2 0 0 0 1.7-3L13.7 4.2a2 2 0 0 0-3.4 0z"/><path d="M12 9.5v4.5M12 17.2v.1"/></symbol>
  <symbol id="i-alarm" viewBox="0 0 24 24"><path d="M6 16.5V11a6 6 0 0 1 12 0v5.5l1.6 2H4.4z"/><path d="M10 21a2.2 2.2 0 0 0 4 0M3 6.5 5.5 4M21 6.5 18.5 4"/></symbol>
  <symbol id="i-settling" viewBox="0 0 24 24"><circle cx="12" cy="12" r="9"/><path d="M12 7v5l3.2 2"/></symbol>
  <symbol id="i-fault" viewBox="0 0 24 24"><path d="M8.2 3h7.6L21 8.2v7.6L15.8 21H8.2L3 15.8V8.2z"/><path d="M12 8v5M12 16.2v.1"/></symbol>
  <symbol id="i-offline" viewBox="0 0 24 24"><path d="M2.5 8.8a14 14 0 0 1 6-3.3M13.5 5.2a14 14 0 0 1 8 3.6M5.6 12.3a9 9 0 0 1 4.2-2.2M17.5 11.5a9 9 0 0 1 1 .8M9 15.6a4.5 4.5 0 0 1 6 0M12 19.2v.1M3 3l18 18"/></symbol>
  <symbol id="i-sound" viewBox="0 0 24 24"><path d="M4 9.5h3.5L12 5.5v13l-4.5-4H4z"/><path d="M15.5 9a4 4 0 0 1 0 6M18 6.5a7.5 7.5 0 0 1 0 11"/></symbol>
  <symbol id="i-mute" viewBox="0 0 24 24"><path d="M4 9.5h3.5L12 5.5v13l-4.5-4H4z"/><path d="M16 9.5l5 5M21 9.5l-5 5"/></symbol>
  <symbol id="i-check" viewBox="0 0 24 24"><path d="M5 12.5l4.5 4.5L19 7.5"/></symbol>
  <symbol id="i-zero" viewBox="0 0 24 24"><path d="M4 19h16M7 19V9h10v10M9.5 9V6h5v3"/></symbol>
  <symbol id="i-reset" viewBox="0 0 24 24"><path d="M4 12a8 8 0 1 0 2.4-5.7M4 4v4.5h4.5"/></symbol>
</svg>

<header class="bar">
  <div class="bar-in">
    <div class="brand">
      <div class="mark"><svg class="i"><use href="#i-bed"/></svg></div>
      <div><b>Bed Monitor</b><small>Bed-exit detection &middot; prototype</small></div>
    </div>
    <div class="spacer"></div>
    <div class="conn" id="conn"><i></i><span id="connTxt">Connecting</span></div>
    <button class="icon-btn" id="snd" aria-pressed="false" title="Alarm sound off" aria-label="Toggle alarm sound">
      <svg class="i"><use href="#i-mute"/></svg>
    </button>
  </div>
</header>

<div class="notice" id="calNotice" hidden><div>
  <svg class="i"><use href="#i-warning"/></svg>
  <span><b>Scale not calibrated.</b> Weights are estimates until you calibrate over USB with <code>c 500</code>.</span>
</div></div>

<main>
  <section class="hero" id="hero" data-state="" aria-live="polite">
    <div class="hero-top">
      <div class="badge"><svg class="i"><use id="heroIcon" href="#i-settling"/></svg></div>
      <div class="hero-txt">
        <div class="eyebrow">Current status<span class="t-inline"> &middot; <span id="timer2">--:--</span></span></div>
        <div class="state" id="stateName">Connecting&hellip;</div>
        <p class="desc" id="stateDesc">Waiting for the first reading from the monitor.</p>
        <div class="chips" id="chips"></div>
      </div>
      <div class="timer"><b id="timer">--:--</b><span>in this state</span></div>
    </div>
    <div class="track" id="track"></div>
    <div><button class="btn light ack" id="heroAck"><svg class="i"><use href="#i-check"/></svg>Acknowledge alarm</button></div>
  </section>

  <div class="layout">
    <div class="col">
      <section class="card a-pos">
        <div class="card-h"><h2>Position on bed</h2><span id="xy">&mdash;</span></div>
        <div class="card-b" style="padding-bottom:8px"><canvas id="bed" role="img" aria-label="Bed outline with live centre of pressure"></canvas></div>
        <div class="legend">
          <span><svg viewBox="0 0 22 10"><circle cx="11" cy="5" r="4" fill="var(--text)"/></svg>Centre of pressure</span>
          <span><svg viewBox="0 0 22 10"><path d="M6 5h10M11 0v10" stroke="var(--text)" stroke-width="1.5"/></svg>Baseline</span>
          <span><svg viewBox="0 0 22 10"><path d="M1 5h20" stroke="var(--warning)" stroke-width="2" stroke-dasharray="4 3"/></svg>Watch zone</span>
          <span><svg viewBox="0 0 22 10"><path d="M1 5h20" stroke="var(--serious)" stroke-width="2"/></svg>Warning zone</span>
        </div>
      </section>

      <section class="card a-base">
        <div class="card-h"><h2>Baseline</h2></div>
        <dl class="kv" style="margin:12px 0 0">
          <div><dt>Position</dt><dd id="blPos">Not set</dd></div>
          <div><dt>Load</dt><dd id="blW">&mdash;</dd></div>
          <div><dt>Room to edge</dt><dd id="blEdge">&mdash;</dd></div>
          <div><dt>Stability</dt><dd id="stab">&mdash;</dd></div>
        </dl>
      </section>
    </div>

    <div class="col">
      <section class="card a-load">
        <div class="card-h"><h2>Load</h2><span>4 load cells</span></div>
        <div class="card-b">
          <div class="total"><b id="total">&mdash;</b><span id="totalUnit">g</span></div>
          <div class="corners" id="corners"></div>
        </div>
      </section>

      <section class="card a-risk">
        <div class="card-h"><h2>Risk indicators</h2><span id="indNote">Relative to baseline</span></div>
        <div class="card-b" id="inds"></div>
      </section>

      <section class="card a-ctrl">
        <div class="card-h"><h2>Controls</h2></div>
        <div class="card-b actions">
          <button class="btn primary" id="ack"><svg class="i"><use href="#i-reset"/></svg>Acknowledge &amp; reset baseline</button>
          <button class="btn" id="tare"><svg class="i"><use href="#i-zero"/></svg>Zero scale (tare)</button>
          <p class="hint">Zero the scale only when the bed is empty.</p>
        </div>
      </section>
    </div>
  </div>
</main>

<footer><span id="host"></span><span id="updated">No data yet</span></footer>

<dialog id="tareDlg">
  <div class="d-b"><h3>Zero the scale?</h3><p>Make sure nothing is on the bed. Any weight on it now will be treated as zero.</p></div>
  <div class="d-f"><button class="btn" value="cancel" id="tareNo">Cancel</button><button class="btn primary" id="tareYes">Zero scale</button></div>
</dialog>
<div class="toast" id="toast" role="status"></div>

<script>
const $ = id => document.getElementById(id);

const STATES = {
  EMPTY:    { label: 'Bed empty',       icon: 'bed',      c: '--neutral', ink: '--text-2',
              desc: 'No one is on the bed.' },
  SETTLING: { label: 'Settling',        icon: 'settling', c: '--accent',  ink: '--text',
              desc: 'Occupant detected. Waiting for them to lie still so a baseline position can be set.' },
  SAFE:     { label: 'Resting',         icon: 'safe',     c: '--good',    ink: '--good-ink',
              desc: 'Occupant is resting close to their baseline position.' },
  WATCH:    { label: 'Watch',           icon: 'watch',    c: '--warning', ink: '--warning-ink',
              desc: 'Occupant has shifted toward the edge.' },
  WARNING:  { label: 'Exit risk',       icon: 'warning',  c: '--serious', ink: '--serious-ink',
              desc: 'Occupant is close to the edge of the bed.' },
  ALARM:    { label: 'Bed exit',        icon: 'alarm',    c: '--critical', ink: '--critical-ink',
              desc: 'The occupant is leaving or has left the bed. Check on them, then acknowledge.' },
  FAULT:    { label: 'Sensor fault',    icon: 'fault',    c: '--fault',   ink: '--text',
              desc: 'Load-cell readings are unavailable.' },
  OFFLINE:  { label: 'Connection lost', icon: 'offline',  c: '--fault',   ink: '--text',
              desc: 'Can’t reach the monitor. Check this device is still connected to the BedMonitor WiFi network.' },
};
const TRACK = ['EMPTY', 'SETTLING', 'SAFE', 'WATCH', 'WARNING', 'ALARM'];
const TRACK_LABELS = ['Empty', 'Settling', 'Resting', 'Watch', 'Exit risk', 'Bed exit'];

let cfg = null, last = null, lastOk = 0, everOk = false, curState = '';
let soundOn = false, audio = null, lastBeep = 0, lastBeepState = null;

/* ---------- helpers ---------- */
const css = n => getComputedStyle(document.documentElement).getPropertyValue(n).trim();
const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
const sign = (v, d) => (v > 0 ? '+' : v < 0 ? '−' : '') + Math.abs(v).toFixed(d);
function fmtLoad(g) { return Math.abs(g) >= 1000 ? [(g / 1000).toFixed(2), 'kg'] : [g.toFixed(0), 'g']; }
function fmtTime(ms) {
  const s = Math.floor(ms / 1000), h = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, r = s % 60;
  const p = n => String(n).padStart(2, '0');
  return h ? h + ':' + p(m) + ':' + p(r) : p(m) + ':' + p(r);
}
function toast(msg) {
  const t = $('toast'); t.textContent = msg; t.classList.add('show');
  clearTimeout(toast.t); toast.t = setTimeout(() => t.classList.remove('show'), 2200);
}

/* ---------- static structure ---------- */
$('track').innerHTML = TRACK.map((s, i) => '<div data-s="' + s + '">' + TRACK_LABELS[i] + '</div>').join('');
$('host').textContent = location.host ? 'Monitor at ' + location.host : '';

const CORNERS = [['FL', 'Front left'], ['FR', 'Front right'], ['BL', 'Back left'], ['BR', 'Back right']];
$('corners').innerHTML = CORNERS.map((c, i) =>
  '<div class="corner"><header><span>' + c[1] + '</span><span id="sh' + i + '">&mdash;</span></header>' +
  '<b id="cg' + i + '">&mdash;</b><div class="share"><i id="cb' + i + '"></i></div></div>').join('');

let INDS = [];
function buildIndicators() {
  const c = cfg;
  INDS = [
    { k: 'd_pct', label: 'Distance toward edge', unit: '%', min: 0, max: 100, fmt: v => v.toFixed(0),
      ticks: [[c.watchEntryPct, '--warning'], [c.warnPct, '--serious']],
      lvl: v => v > c.warnPct ? 'serious' : v > c.watchEntryPct ? 'warning' : null,
      note: f => f.d.toFixed(0) + ' mm from baseline', ends: ['', 'edge'] },
  ];
  const pos = (d, v) => ((clamp(v, d.min, d.max) - d.min) / (d.max - d.min) * 100).toFixed(2) + '%';
  $('inds').innerHTML = INDS.map((d, i) =>
    '<div class="ind idle" id="ind' + i + '">' +
      '<div class="ind-h"><span>' + d.label + '</span><b id="iv' + i + '">&mdash;</b></div>' +
      '<div class="meter">' +
        (d.zero !== undefined ? '<div class="zero" style="left:' + pos(d, d.zero) + '"></div>' : '') +
        '<div class="fill" id="if' + i + '"></div>' +
        d.ticks.map(t => '<div class="tick" style="left:' + pos(d, t[0]) + ';--tc:var(' + t[1] + ')"></div>').join('') +
      '</div>' +
      '<div class="ind-f"><span id="in' + i + '">' + (d.ends ? d.ends[0] : '') + '</span><span>' + (d.ends ? d.ends[1] : '') + '</span></div>' +
    '</div>').join('');
}

function updateIndicators(d) {
  const ok = d.bl.valid && (d.state !== 'EMPTY');
  $('indNote').textContent = ok ? 'Relative to baseline' : 'Available once a baseline is set';
  INDS.forEach((m, i) => {
    const row = $('ind' + i), v = d.f[m.k];
    row.classList.toggle('idle', !ok);
    if (!ok) { $('iv' + i).innerHTML = '&mdash;'; row.classList.remove('hot'); return; }
    $('iv' + i).innerHTML = m.fmt(v) + (m.unit ? '<small>' + m.unit + '</small>' : '');
    const p = x => (clamp(x, m.min, m.max) - m.min) / (m.max - m.min) * 100;
    const a = m.zero !== undefined ? p(m.zero) : 0, b = p(v);
    const f = $('if' + i); f.style.left = Math.min(a, b) + '%'; f.style.width = Math.max(Math.abs(b - a), .8) + '%';
    const lvl = m.lvl(v);
    row.classList.toggle('hot', !!lvl);
    if (lvl) { row.style.setProperty('--lvl', 'var(--' + lvl + '-ink)'); row.style.setProperty('--lvl-fill', 'var(--' + lvl + ')'); }
    if (m.note) $('in' + i).textContent = m.note(d.f);
  });
}

/* ---------- status ---------- */
function reasons(d) {
  const f = d.f, c = cfg, r = [];
  if (d.state === 'FAULT') return d.fault ? [d.fault] : [];
  if (!d.bl.valid || d.state === 'EMPTY' || d.state === 'SETTLING') return [];
  if (f.d_pct > c.watchEntryPct) r.push('<b>' + f.d_pct.toFixed(0) + '%</b> of the way to the edge');
  return r;
}

function setStatus(state, d) {
  const s = STATES[state] || STATES.FAULT, hero = $('hero');
  if (state !== curState) {
    curState = state;
    hero.dataset.state = state;
    hero.style.setProperty('--c', 'var(' + s.c + ')');
    hero.style.setProperty('--ink', 'var(' + s.ink + ')');
    $('heroIcon').setAttribute('href', '#i-' + s.icon);
    $('stateName').textContent = s.label;
    document.title = (state === 'ALARM' ? 'BED EXIT — ' : state === 'WARNING' ? 'Exit risk — ' : '') + 'Bed Monitor';
    document.querySelectorAll('#track div').forEach(el => el.classList.toggle('on', el.dataset.s === state));
  }
  $('stateDesc').textContent = state === 'FAULT' && d && d.fault ? s.desc + ' ' + d.fault.charAt(0).toUpperCase() + d.fault.slice(1) + '.' : s.desc;
  $('chips').innerHTML = d ? reasons(d).filter(() => state !== 'FAULT').map(x => '<span class="chip">' + x + '</span>').join('') : '';
  $('timer').textContent = $('timer2').textContent = d ? fmtTime(d.inState) : '--:--';
}

/* ---------- panels ---------- */
function updatePanels(d) {
  const [tv, tu] = fmtLoad(d.W);
  $('total').textContent = tv; $('totalUnit').textContent = tu;
  const sum = d.F.reduce((a, b) => a + Math.max(0, b), 0);
  d.F.forEach((g, i) => {
    $('cg' + i).textContent = fmtLoad(g).join(' ');
    const share = sum > 0 ? Math.max(0, g) / sum * 100 : 0;
    $('sh' + i).textContent = sum > 0 ? share.toFixed(0) + '%' : '—';
    $('cb' + i).style.width = share + '%';
  });
  $('xy').textContent = d.cop ? 'X ' + sign(d.x, 0) + ' mm · Y ' + sign(d.y, 0) + ' mm' : 'No load';
  $('blPos').textContent = d.bl.valid ? sign(d.bl.x0, 0) + ', ' + sign(d.bl.y0, 0) + ' mm' : 'Not set';
  $('blW').textContent = d.bl.valid ? fmtLoad(d.bl.W0).join(' ') : '—';
  $('blEdge').textContent = d.bl.valid ? d.bl.edge.toFixed(0) + ' mm' : '—';
  $('stab').textContent = d.f.SCoP > 9999 || !d.W ? '—' : '±' + d.f.SCoP.toFixed(1) + ' mm';
  $('calNotice').hidden = d.cal;
  updateIndicators(d);
}

/* ---------- bed canvas ---------- */
const cv = $('bed'), ctx = cv.getContext('2d');
let W = 0, H = 0, colors = {}, view = null, trail = [];
const PAD_L = 46, PAD_R = 22, PAD_T = 46, PAD_B = 30;
let hover = null;  // mouse position in mm, or null

function readColors() {
  ['--text', '--text-2', '--text-3', '--surface', '--surface-2', '--sunken', '--border', '--border-strong',
   '--accent', '--good', '--warning', '--serious', '--critical', '--neutral', '--fault']
    .forEach(n => colors[n] = css(n));
}
// Same query as the one-screen landscape CSS: there the plot also has to fit the available height.
const fitScreen = matchMedia('(min-width: 900px) and (min-height: 560px) and (orientation: landscape)');
function resize() {
  if (!cfg) return;
  const dpr = window.devicePixelRatio || 1, wrap = cv.parentElement, cs = getComputedStyle(wrap);
  let s = (wrap.clientWidth - parseFloat(cs.paddingLeft) - parseFloat(cs.paddingRight) - PAD_L - PAD_R) / cfg.plateX;
  if (fitScreen.matches)
    s = Math.min(s, (wrap.clientHeight - parseFloat(cs.paddingTop) - parseFloat(cs.paddingBottom) - PAD_T - PAD_B) / cfg.plateY);
  s = Math.max(s, .3);
  W = Math.round(cfg.plateX * s + PAD_L + PAD_R);
  H = Math.round(cfg.plateY * s + PAD_T + PAD_B);
  cv.style.width = W + 'px'; cv.style.height = H + 'px';
  cv.width = Math.round(W * dpr); cv.height = Math.round(H * dpr);
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
}
function rrect(x, y, w, h, r) {
  ctx.beginPath(); ctx.moveTo(x + r, y); ctx.arcTo(x + w, y, x + w, y + h, r); ctx.arcTo(x + w, y + h, x, y + h, r);
  ctx.arcTo(x, y + h, x, y, r); ctx.arcTo(x, y, x + w, y, r); ctx.closePath();
}
function withAlpha(hex, a) {
  const h = hex.replace('#', ''), n = parseInt(h.length === 3 ? h.replace(/./g, '$&$&') : h, 16);
  return 'rgba(' + (n >> 16 & 255) + ',' + (n >> 8 & 255) + ',' + (n & 255) + ',' + a + ')';
}

function render(t) {
  requestAnimationFrame(render);
  if (!cfg || !W) return;
  const d = last, s = (W - PAD_L - PAD_R) / cfg.plateX;
  const X = x => PAD_L + (x + cfg.plateX / 2) * s, Y = y => PAD_T + (cfg.plateY / 2 - y) * s;
  ctx.clearRect(0, 0, W, H);

  // plate
  const pw = cfg.plateX * s, ph = cfg.plateY * s;
  rrect(X(-cfg.plateX / 2), Y(cfg.plateY / 2), pw, ph, 12);
  ctx.fillStyle = colors['--surface-2']; ctx.fill();
  ctx.lineWidth = 1.5; ctx.strokeStyle = colors['--border-strong']; ctx.stroke();
  
  // grid: 10 mm minor, 50 mm major, x = 0 / y = 0 axes
  const hx = cfg.plateX / 2, hy = cfg.plateY / 2;
  const gridLines = (step, style, width) => {
    ctx.strokeStyle = style; ctx.lineWidth = width; ctx.beginPath();
    for (let gx = Math.ceil(-hx / step) * step; gx <= hx; gx += step) { ctx.moveTo(Math.round(X(gx)) + .5, Y(hy)); ctx.lineTo(Math.round(X(gx)) + .5, Y(-hy)); }
    for (let gy = Math.ceil(-hy / step) * step; gy <= hy; gy += step) { ctx.moveTo(X(-hx), Math.round(Y(gy)) + .5); ctx.lineTo(X(hx), Math.round(Y(gy)) + .5); }
    ctx.stroke();
  };
  ctx.save(); rrect(X(-hx), Y(hy), pw, ph, 12); ctx.clip();
  gridLines(10, withAlpha(colors['--border'], .55), 1);
  gridLines(50, colors['--border-strong'], 1);
  ctx.strokeStyle = withAlpha(colors['--text-3'], .7); ctx.lineWidth = 1.25; ctx.beginPath();
  ctx.moveTo(Math.round(X(0)) + .5, Y(hy)); ctx.lineTo(Math.round(X(0)) + .5, Y(-hy));
  ctx.moveTo(X(-hx), Math.round(Y(0)) + .5); ctx.lineTo(X(hx), Math.round(Y(0)) + .5);
  ctx.stroke(); ctx.restore();

  // axis tick labels (mm)
  ctx.font = '10.5px -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif';
  ctx.fillStyle = colors['--text-3']; ctx.textBaseline = 'middle';
  ctx.textAlign = 'center';
  for (let gx = Math.ceil(-hx / 50) * 50; gx <= hx; gx += 50) ctx.fillText(sign(gx, 0), X(gx), Y(hy) - 10);
  ctx.textAlign = 'right';
  for (let gy = Math.ceil(-hy / 50) * 50; gy <= hy; gy += 50) ctx.fillText(sign(gy, 0), X(-hx) - 7, Y(gy));
  ctx.textAlign = 'left'; ctx.fillText('mm', 4, 13);

  // edge labels
  ctx.font = '600 10.5px -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif';
  ctx.fillStyle = colors['--text-3']; ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
  ctx.fillText('HEAD', X(0), 13); ctx.fillText('FOOT', X(0), H - PAD_B / 2);

  // measured area: the rectangle spanned by the load cells, fixed to the plate
  ctx.beginPath();
  ctx.rect(X(-cfg.spanX / 2), Y(cfg.spanY / 2), cfg.spanX * s, cfg.spanY * s);
  ctx.strokeStyle = "#C6DBEF"; ctx.lineWidth = 2; ctx.stroke();

  // load cells
  const sx = [-1, 1, -1, 1], sy = [1, 1, -1, -1];
  const sum = d ? d.F.reduce((a, b) => a + Math.max(0, b), 0) : 0;
  for (let i = 0; i < 4; i++) {
    const cx = X(sx[i] * cfg.spanX / 2), cy = Y(sy[i] * cfg.spanY / 2);
    const share = sum > 0 ? Math.max(0, d.F[i]) / sum : 0;
    ctx.beginPath(); ctx.arc(cx, cy, 5 + 16 * share, 0, Math.PI * 2);
    ctx.fillStyle = withAlpha(colors['--accent'], .14); ctx.fill();
    rrect(cx - 5, cy - 5, 10, 10, 2.5);
    ctx.fillStyle = colors['--surface']; ctx.fill();
    ctx.lineWidth = 1.5; ctx.strokeStyle = colors['--accent']; ctx.stroke();
    ctx.font = '600 10.5px -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif';
    ctx.fillStyle = colors['--text-3']; ctx.textAlign = sx[i] < 0 ? 'left' : 'right';
    ctx.fillText(cfg.names[i], cx - sx[i] * 12, cy);
  }

  if (!d) return;
  const live = d.cop && d.state !== 'EMPTY' && d.state !== 'FAULT';

  // baseline zones
  if (d.bl.valid) {
    const bx = X(d.bl.x0), by = Y(d.bl.y0), e = d.bl.edge * s;
    ctx.save(); rrect(X(-cfg.plateX / 2), Y(cfg.plateY / 2), pw, ph, 12); ctx.clip();
    ctx.beginPath(); ctx.arc(bx, by, cfg.warnPct / 100 * e, 0, Math.PI * 2);
    ctx.fillStyle = withAlpha(colors['--serious'], .07); ctx.fill();
    ctx.lineWidth = 1.5; ctx.strokeStyle = withAlpha(colors['--serious'], .9); ctx.stroke();
    ctx.beginPath(); ctx.arc(bx, by, cfg.watchEntryPct / 100 * e, 0, Math.PI * 2);
    ctx.setLineDash([5, 4]); ctx.strokeStyle = colors['--warning']; ctx.stroke(); ctx.setLineDash([]);
    ctx.restore();
    ctx.strokeStyle = colors['--text']; ctx.lineWidth = 1.5; ctx.beginPath();
    ctx.moveTo(bx - 7, by); ctx.lineTo(bx + 7, by); ctx.moveTo(bx, by - 7); ctx.lineTo(bx, by + 7); ctx.stroke();
  }

  // smoothed position
  if (live) {
    if (!view) view = { x: d.x, y: d.y };
    view.x += (d.x - view.x) * .22; view.y += (d.y - view.y) * .22;
  } else { view = null; }

  // trail
  if (trail.length > 1) {
    ctx.lineCap = 'round'; ctx.lineWidth = 2;
    for (let i = 1; i < trail.length; i++) {
      ctx.strokeStyle = withAlpha(colors['--text-2'], .35 * i / trail.length);
      ctx.beginPath(); ctx.moveTo(X(trail[i - 1][0]), Y(trail[i - 1][1])); ctx.lineTo(X(trail[i][0]), Y(trail[i][1])); ctx.stroke();
    }
  }

  const st = STATES[d.state] || STATES.FAULT, col = colors[st.c] || colors['--text'];
  if (view) {
    const px = X(view.x), py = Y(view.y), r = 9 * s;  // 21 mm radius, scaled to the plate
    if (d.state === 'ALARM' || d.state === 'WARNING') {
      const k = (t % 1400) / 1400;
      ctx.beginPath(); ctx.arc(px, py, r + 20 * k, 0, Math.PI * 2);
      ctx.fillStyle = withAlpha(col, .35 * (1 - k)); ctx.fill();
    }
    ctx.beginPath(); ctx.arc(px, py, r, 0, Math.PI * 2);
    ctx.fillStyle = col; ctx.fill();
    ctx.lineWidth = 2.5; ctx.strokeStyle = colors['--surface']; ctx.stroke();
    const flip = px > W - PAD_R - 70;  // near the right edge: put the label on the left of the dot
    tag('(' + sign(Math.round(d.x), 0) + ', ' + sign(Math.round(d.y), 0) + ')', flip ? px - r + 14 : px + r + 6, py,
        colors['--text'], colors['--surface'], flip);
  } else {
    ctx.font = '13px -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif';
    ctx.fillStyle = colors['--text-3']; ctx.textAlign = 'center';
    ctx.fillText(d.state === 'FAULT' ? 'No sensor data' : 'No load on bed', X(0), Y(0) - 16);
  }

  if (hover) {
    const hx2 = X(hover.x), hy2 = Y(hover.y);
    ctx.save(); rrect(X(-hx), Y(hy), pw, ph, 12); ctx.clip();
    ctx.setLineDash([3, 3]); ctx.lineWidth = 1; ctx.strokeStyle = colors['--accent']; ctx.beginPath();
    ctx.moveTo(Math.round(hx2) + .5, Y(hy)); ctx.lineTo(Math.round(hx2) + .5, Y(-hy));
    ctx.moveTo(X(-hx), Math.round(hy2) + .5); ctx.lineTo(X(hx), Math.round(hy2) + .5);
    ctx.stroke(); ctx.setLineDash([]); ctx.restore();
    const label = '(' + sign(Math.round(hover.x), 0) + ', ' + sign(Math.round(hover.y), 0) + ') mm';
    tag(label, hx2 + 10, hy2 - 14, colors['--surface'], colors['--accent'], hx2 > W - 130);
  }

  // small rounded label; flip puts it on the left of the anchor
  function tag(text, x, y, fg, bg, flip) {
    ctx.font = '600 11px -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif';
    const w = ctx.measureText(text).width + 12, x0 = flip ? x - w - 20 : x;
    rrect(x0, y - 10, w, 20, 6); ctx.fillStyle = withAlpha(bg, .92); ctx.fill();
    ctx.fillStyle = fg; ctx.textAlign = 'left'; ctx.textBaseline = 'middle'; ctx.fillText(text, x0 + 6, y + .5);
  }
}

function toMM(e) {
  const r = cv.getBoundingClientRect(), s = (W - PAD_L - PAD_R) / cfg.plateX;
  const x = (e.clientX - r.left - PAD_L) / s - cfg.plateX / 2, y = cfg.plateY / 2 - (e.clientY - r.top - PAD_T) / s;
  return Math.abs(x) <= cfg.plateX / 2 && Math.abs(y) <= cfg.plateY / 2 ? { x, y } : null;
}
cv.addEventListener('pointermove', e => { if (cfg) hover = toMM(e); });
cv.addEventListener('pointerleave', () => hover = null);

/* ---------- sound ---------- */
// ALARM: loud two-tone 880/660 Hz every ~1.1 s (latched on the ESP32 until acknowledged)
// WARNING: one soft, low 440 Hz chime every ~2.5 s; stops as soon as the state leaves WARNING
const TONES = {
  ALARM:   { every: 1100, vol: .18, notes: [[0, 880, .15], [.18, 660, .15]] },
  WARNING: { every: 2500, vol: .06, notes: [[0, 440, .25]] },
};
function beep(t) {
  if (!soundOn || !audio) return;
  const now = audio.currentTime;
  t.notes.forEach(([dt, f, len]) => {
    const o = audio.createOscillator(), g = audio.createGain();
    o.type = 'sine'; o.frequency.value = f;
    g.gain.setValueAtTime(0, now + dt); g.gain.linearRampToValueAtTime(t.vol, now + dt + .02);
    g.gain.linearRampToValueAtTime(0, now + dt + len);
    o.connect(g); g.connect(audio.destination); o.start(now + dt); o.stop(now + dt + len + .01);
  });
}

/* ---------- polling ---------- */
function setConn(kind, txt) { const c = $('conn'); c.className = 'conn ' + kind; $('connTxt').textContent = txt; }

// fetch with a timeout: when the ESP32 drops off WiFi, requests can hang instead of failing
async function getJSON(path) {
  const ac = new AbortController(), t = setTimeout(() => ac.abort(), 1500);
  try { return await (await fetch(path, { cache: 'no-store', signal: ac.signal })).json(); }
  finally { clearTimeout(t); }
}

function checkConn() {
  const age = Date.now() - lastOk;
  if (!everOk) setConn('stale', 'Connecting');
  else if (age > 3000) { setConn('off', 'Offline'); if (curState !== 'OFFLINE') { setStatus('OFFLINE', null); last = null; trail = []; } }
  else if (age > 1000) setConn('stale', 'Reconnecting');
  else setConn('live', 'Live');
  $('updated').textContent = everOk ? 'Updated ' + new Date(lastOk).toLocaleTimeString() : 'No data yet';
}

async function poll() {
  try {
    if (!cfg) { cfg = await getJSON('/config'); buildIndicators(); resize(); }
    const d = await getJSON('/data');
    last = d; lastOk = Date.now(); everOk = true;
    if (d.cop && d.state !== 'EMPTY') { trail.push([d.x, d.y]); if (trail.length > 40) trail.shift(); } else trail = [];
    setStatus(d.state, d); updatePanels(d);
    const tone = TONES[d.state];
    if (d.state !== lastBeepState) { lastBeepState = d.state; lastBeep = 0; }  // new state sounds immediately
    if (tone && Date.now() - lastBeep > tone.every) { lastBeep = Date.now(); beep(tone); }
  } catch (e) { /* connection state is handled by checkConn() */ }
  checkConn();
  setTimeout(poll, 200);
}

/* ---------- actions ---------- */
async function post(path, ok, fail) {
  try { const r = await fetch(path, { method: 'POST' }); toast(r.ok ? ok : fail); }
  catch (e) { toast('Monitor not reachable'); }
}
$('ack').onclick = $('heroAck').onclick = () => post('/ack', 'Acknowledged — setting a new baseline', 'Could not reset');
$('tare').onclick = () => $('tareDlg').showModal ? $('tareDlg').showModal() : (confirm('Zero the scale? The bed must be empty.') && doTare());
$('tareNo').onclick = () => $('tareDlg').close();
$('tareYes').onclick = () => { $('tareDlg').close(); doTare(); };
function doTare() { toast('Zeroing…'); post('/tare', 'Scale zeroed', 'Zeroing failed — check the sensors'); }
$('snd').onclick = () => {
  soundOn = !soundOn;
  const b = $('snd'); b.setAttribute('aria-pressed', soundOn); b.title = soundOn ? 'Alarm sound on' : 'Alarm sound off';
  b.querySelector('use').setAttribute('href', soundOn ? '#i-sound' : '#i-mute');
  if (soundOn) { audio = audio || new (window.AudioContext || window.webkitAudioContext)(); audio.resume(); }
  toast(soundOn ? 'Alarm sound on' : 'Alarm sound off');
};

readColors();
matchMedia('(prefers-color-scheme: dark)').addEventListener('change', readColors);
addEventListener('resize', resize);
new ResizeObserver(resize).observe(cv.parentElement);  // e.g. the calibration notice appearing
requestAnimationFrame(render);
setInterval(checkConn, 500);
poll();
</script>
</body></html>
)rawliteral";
