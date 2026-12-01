// SPDX-License-Identifier: MPL-2.0
// The Move's page end to end, on the Mac: the host on Move Remote's simulator (the build image, its :7730 published on
// 127.0.0.1), RemoteFM1's site from it (scripts/build_site.sh), in headless Chromium (no window, a fresh profile; the
// browser and the container ended by their ids) at http://remotefm1.local:PORT/ (the name mapped to 127.0.0.1 inside
// Chromium only), so the page is NOT a secure context, as on a real Move:
//   - every file the page asks for loads (no 4xx), no exception, no console error, no AudioContext, Web MIDI, WebUSB
//     or microphone asked for; no https redirect;
//   - the panel draws, the Move's live screen shows on it, the header names the firmware the Move runs;
//   - a click on a key of the drawn keybed sounds in the simulator (its mix peak);
//   - Listen here: the headphones cap plays the Move's output (the ScriptProcessor here), the Move silent; off again;
//   - the header's slot chips (in place of remotefm1.com's firmware picker): a chip's menu lists the Move's firmwares
//     and loads ChoralRoot into the active slot (the host's status); its skin (its .rfm1's rfm1.skin sections) shows;
//     a load from outside the page (as the Move's own projects view) is followed;
//   - the chips play a slot (ACTIVE) and follow the Move's switch; a load into an empty slot and an unload from a
//     chip's menu; ⌥1 ⌥2 ⌥3, ⌥M and Esc (Esc lets a latch go first);
//   - the Mix & FX view (rfm1cs 0.5.0: FX setup as one layer, the chain, and the Mixer): a module's own parameter pages
//     (Page Test: its tabs, the gap, an edit on page 2 into the core, the Move's page followed), and the page's edits
//     (a level fader, a send dial, routing cells, Freeverb into audio FX 1, a
//     parameter) land in the core (GET /api/mix), edits from outside (POST /api/edit, as the Move's knobs) show on
//     the page; the tab follows the Move's FX page and sets it;
//   - the Editor (Felucca's, from fixtures for remotefm1.com and its author's site): a SysEx request from the editor in
//     its sandbox reaches the firmware on the Move, the reply reaches the editor (live page, then the hosted copy);
//   - the firmware browser (js/movebrowse.js over RemoteFM1's js/fw-browser.js): the load menus' thumbnails; Browse all
//     shows the Move's whole catalog (GET /api/catalog) as tiles: RemoteFM1FW's catalog image where it has one (served
//     by the test), else the Move's own 64 x 64 1-bit thumbnail (pixelated); the filters (Favourites or All, All by
//     itself with none; Installed with its updates / Not installed; one category); a tap on AMB-1 (not installed)
//     downloads it on the Move (POST /api/download, from build/testcat-page served in the container: build/testcat's
//     three and build/testcat-v's two Fantasy CFWs in one index, signed with the test key) and loads it into the
//     slot; dist/move-catalog's ~118 firmwares as tiles: drawn as they come into view (lazily), all once scrolled;
//     on the phone the whole screen, names never cut off (move-page-browser.png, move-page-browser-all.png,
//     move-page-phone-browser.png); the settings sheet's Firmware page is the same browser over the whole catalog: the
//     thumbnails of firmwares not installed, ChoralRoot's UPDATE, Fantasy CFW, a tap on Ripple downloads it and loads
//     it into the playing slot (move-page-sheet-browser.png, move-page-phone-sheet-browser.png);
//   - Files (js/movefiles.js, js/movefs.js): the sheet's Add samples puts a WAV into the Move's audio/; the header's
//     Files button's browser: the root read-only, audio/rec (the sampler's takes in a sample library outside the
//     folder, --takes-dir) a folder with its rename and delete off, a take in it listed and downloaded through the
//     link, a folder made, a file dropped into it, renamed, deleted, a folder
//     deleted with what is in it, firmwares/ read-only; Export states and Export all projects as real downloads;
//   - the Sampler window (js/movesmp.js): opened as Mix & FX; settings both ways (the page to the core and the
//     recorder, the Move's Track + Sample to the page); a take recorded from the page; browser playback and Range;
//     Trim, Normalize, Undo, Rename and its rules, Delete and Undo, Download, Play on the Move; on the phone, no
//     sideways scroll; (rfm1cs stage 3c) its Kit tab: a take put on pad 1 on the Move shows, the 16 pads as the Move's,
//     a press heard and chosen, a setting both ways, Save and Load from the page; screenshots build/test-out/sampler-*.png;
//   - the phone (390 x 844): the slot button, its menu, the Mix & FX sheet; FM-1 Wi-Fi (js/movewifi.js) from the
//     settings sheet: the USB-A line, a canned list, a password picked and shown (move-page-phone-wifi.png);
//   - the Help panel (js/movehelp.js): hidden by default; the header's ? turns it on (remembered); it follows the Move
//     (the Kit view, its Warp page lit, Shift's shortcuts, the Looper's grid), the pin and the tabs hold a page; the
//     phone's bottom sheet; screenshots build/test-out/help-panel.png, help-panel-phone.png (--only=help: this alone);
//   - a Schwung instrument (instChecks; our own test modules, loaded with --test-api's /api/load, as the page has no
//     picker of them): its name, version and note in the faceplate's place, no panel, no small screen, nothing sent to
//     it from the panel, the keys or an editor; the sheet, the Mixer, routing, States (saved, loaded, reset, downloaded,
//     uploaded, deleted) and projects; two slots with one, a reload, a firmware in its place and back, an unload:
//     nothing stale; a module whose name, version and description are markup (tests/instmods/testmark): plain text
//     everywhere; every theme, the phone; build/test-out/page-inst*.png (--only=inst: this alone);
//   - screenshots: docs/move-page.png (or --shot=FILE), move-page-slots.png, move-page-fxpages.png, move-page-mixfx.png,
//     move-page-phone.png (the slot menu open), move-page-phone-mixfx.png and move-page-phone-fxpages.png,
//     move-page-editor.png (the Editor), move-page-files.png (the file browser).
//   node tests/page_e2e.mjs [--shot=docs/move-page.png] [--port=N] [--live-images] [--shots-also=DIR]
//   (after make; needs Docker and Chromium. --live-images: RemoteFM1FW's real catalog images from GitHub, not the
//   test's; --shots-also: the browser's screenshots copied there too)
import { spawn, execFileSync } from "node:child_process";
import { mkdtempSync, mkdirSync, copyFileSync, writeFileSync, existsSync, readdirSync, readFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { fileURLToPath } from "node:url";

const ROOT = fileURLToPath(new URL("../", import.meta.url));
const arg = (k, d) => { const a = process.argv.find((x) => x.startsWith(`--${k}=`)); return a ? a.slice(k.length + 3) : d; };
const SHOT = arg("shot", join(ROOT, "docs/move-page.png"));
const DOCS = join(ROOT, "docs");
const LIVE_IMAGES = process.argv.includes("--live-images"), ALSO = arg("shots-also", null);
const ONLY = arg("only", "");   // --only=sampler: the page's load checks, then the Sampler window alone (desktop, phone);
                               // --only=help: the Help panel alone; --only=inst: an instrument alone
const BIG = join(ROOT, "dist/move-catalog/index.json");
const CHROMIUM = process.env.CHROMIUM || "/Applications/Chromium.app/Contents/MacOS/Chromium";
const IMAGE = process.env.IMAGE || "rfm14move-build";
const PORT = +arg("port", 17800 + Math.floor(Math.random() * 100)), DEBUG = 9300 + Math.floor(Math.random() * 600);
const HOSTNAME = "remotefm1.local", BASE = `http://${HOSTNAME}:${PORT}/`, API = `http://127.0.0.1:${PORT}/api/`;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let fails = 0, checks = 0;
const ok = (c, what) => { checks++; if (!c) fails++; console.log(`  ${c ? "ok  " : "FAIL"}  ${what}`); return c; };

if (!existsSync(CHROMIUM)) { console.log(`page_e2e: skipped (no Chromium at ${CHROMIUM})`); process.exit(0); }
for (const f of ["build/sim/remotefm1-host", "build/site/index.html"])
  if (!existsSync(join(ROOT, f))) { console.error(`page_e2e: ${f} is missing: run make`); process.exit(1); }

// ---- the page's test catalog: build/testcat (AMB-1, ChoralRoot 0.42, Felucca) and build/testcat-v (Elasticat, Ripple:
// Fantasy CFWs) in one index, signed with the test key (tools/sign_index.py), as build/testcat-page
function pageCatalog() {
  const a = join(ROOT, "build/testcat"), b = join(ROOT, "build/testcat-v"), out = join(ROOT, "build/testcat-page");
  if (!existsSync(join(a, "index.json")) || !existsSync(join(b, "index.json")) || !existsSync(join(ROOT, "build/testkey/test-key.pem"))) return null;
  mkdirSync(out, { recursive: true });
  const ia = JSON.parse(readFileSync(join(a, "index.json"), "utf8")), ib = JSON.parse(readFileSync(join(b, "index.json"), "utf8"));
  for (const [dir, ix] of [[a, ia], [b, ib]]) for (const f of ix.firmwares) for (const x of f.files) copyFileSync(join(dir, x.name), join(out, x.name));
  writeFileSync(join(out, "index.json"), JSON.stringify({ ...ia, firmwares: [...ia.firmwares, ...ib.firmwares] }, null, 1) + "\n");
  execFileSync("python3", [join(ROOT, "tools/sign_index.py"), "--key", join(ROOT, "build/testkey/test-key.pem"), join(out, "index.json")], { stdio: "ignore" });
  return "build/testcat-page";
}
const TC = pageCatalog();

// ---- the host on the simulator, in the image
const cid = execFileSync("docker", ["run", "-d", "--rm", "-p", `127.0.0.1:${PORT}:7730`, "-v", `${ROOT}:/w`, "-w", "/w", IMAGE, "sh", "-c",
  // (the test catalog, build/testcat-page, served in the container: the page's downloads come from it)
  (TC ? `busybox httpd -p 127.0.0.1:18090 -h ${TC} && ` : "") +
  // (the sampler's takes in a sample library outside the folder, one take in it: audio/rec their link)
  "mkdir -p /tmp/s /tmp/lib/RemoteFM1/2026-11-24 && build/tools/ainchk make '/tmp/lib/RemoteFM1/2026-11-24/1124-153000 Felucca 120bpm 1b.wav' >/dev/null && " +
  // (the modules, and one whose name is markup, tests/instmods/testmark: testnap's code)
  "cp -r build/fxmods /tmp/mods && mkdir -p /tmp/mods/sound_generators/testmark && cp tests/instmods/testmark/module.json /tmp/mods/sound_generators/testmark/ && " +
  "cc -O2 -shared -fPIC -w -Ithird_party/schwung-api -o /tmp/mods/sound_generators/testmark/dsp.so tests/instmods/testnap/testnap.c -lm && " +
  "exec build/sim/remotefm1-host --test-api --root /tmp/r --sim-dir /tmp/s --firmwares build/fw --site build/site --fw felucca --takes-dir /tmp/lib/RemoteFM1 --samples-dir /tmp/lib --catalog-url " +
  (TC ? "http://127.0.0.1:18090" : "http://127.0.0.1:1") + " --fx-dir /tmp/mods" +
  (TC ? ` --catalog-index ${TC}/index.json` : "")],
  { encoding: "utf8" }).trim();
const tmp = mkdtempSync(join(tmpdir(), "rfm14-page-")), profile = join(tmp, "profile");
let chrome = null;
const stop = () => {
  try { if (chrome) chrome.kill(); } catch {}
  try { execFileSync("docker", ["stop", "-t", "3", cid], { stdio: "ignore" }); } catch {}
};
process.on("exit", stop);
process.on("SIGINT", () => process.exit(130));

const api = async (p, o) => (await fetch(API + p, o)).json();
const status = () => api("status").catch(() => null);
const mixNow = () => api("mix").catch(() => null);
const edit = (op, a, b) => fetch(API + "edit", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ op, a, b }) });
const slotId = async (s) => { const st = await status(); return st && st.slots && st.slots[s] ? st.slots[s].id : null; };

let ws, id = 0;
const waiting = new Map();
const cdp = (method, params = {}) => new Promise((r) => { const i = ++id; waiting.set(i, r); ws.send(JSON.stringify({ id: i, method, params })); });
async function js(expression, timeout = 30000) {
  const r = await cdp("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true, timeout });
  if (r.result?.exceptionDetails) throw new Error(`page: ${JSON.stringify(r.result.exceptionDetails).slice(0, 400)}`);
  return r.result?.result?.value;
}
async function until(expr, ms, what) {
  const t0 = Date.now();
  while (Date.now() - t0 < ms) { if (await js(`!!(${expr})`).catch(() => false)) return true; await sleep(100); }
  console.log(`  (timed out: ${what})`);
  return false;
}
async function untilApi(f, ms) { const t0 = Date.now(); while (Date.now() - t0 < ms) { if (await f()) return true; await sleep(150); } return false; }
const mouse = (type, x, y) => cdp("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount: 1 });
// (scrolled into view first, then its place read once it stays put: a smooth scroll or a sliding panel moves it for a
// while, and a press taken mid-move misses it)
const click = async (sel) => {
  const r = await js(`(async () => { const e = document.querySelector(${JSON.stringify(sel)}); if (!e) return null; e.scrollIntoView({ block: "center" });
    let b = e.getBoundingClientRect(), n = 0;
    for (let i = 0; i < 40 && n < 2; i++) { await new Promise((r) => setTimeout(r, 30)); const c = e.getBoundingClientRect(); n = c.left === b.left && c.top === b.top ? n + 1 : 0; b = c; }
    return { x: b.left + b.width / 2, y: b.top + b.height / 2 }; })()`);
  if (!r) return false;
  await mouse("mouseMoved", r.x, r.y); await mouse("mousePressed", r.x, r.y); await sleep(60); await mouse("mouseReleased", r.x, r.y);
  return true;
};

const box = (sel) => js(`(() => { const e = document.querySelector(${JSON.stringify(sel)}); if (!e) return null; e.scrollIntoView({ block: "nearest" }); const b = e.getBoundingClientRect(); return { x: b.left, y: b.top, w: b.width, h: b.height }; })()`);
const drag = async (x0, y0, x1, y1) => {
  await mouse("mouseMoved", x0, y0); await mouse("mousePressed", x0, y0);
  for (let i = 1; i <= 8; i++) { await mouse("mouseMoved", x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8); await sleep(25); }
  await mouse("mouseReleased", x1, y1);
};
// a key, with ⌥ or not (macOS: ⌥ changes e.key; the page reads e.code)
const key = async (code, { alt = false, keyName, vk } = {}) => {
  const k = { type: "keyDown", code, key: keyName || code, windowsVirtualKeyCode: vk || 0, modifiers: alt ? 1 : 0 };
  await cdp("Input.dispatchKeyEvent", k); await cdp("Input.dispatchKeyEvent", { ...k, type: "keyUp" });
};
const altDigit = (n) => key(`Digit${n}`, { alt: true, keyName: ["¡", "™", "£"][n - 1], vk: 48 + n });
const esc = () => key("Escape", { keyName: "Escape", vk: 27 });
const shot = async (file) => {
  const r = await cdp("Page.captureScreenshot", { format: "png" }), b = Buffer.from(r.result.data, "base64");
  writeFileSync(file, b); console.log(`  shot  ${file}`);
  if (ALSO && /browser/.test(file)) writeFileSync(join(ALSO, file.split("/").pop().replace("move-page-", "firmware-browser-move-")), b);
};
const active = async () => { const st = await status(); return st ? st.active : -1; };
const dv = (sel) => js(`(() => { const e = document.querySelector(${JSON.stringify(sel)}); return e ? e.dataset.v : null; })()`);

// ---- the Sampler window (js/movesmp.js; src/web.c /api/smp, /api/takes; rfm1cs rfm_move_smp_set): the header's
// Sampler cap opens it as Mix & FX opens (the same panel); a setting changed on the page reaches the core (GET /api/smp)
// and the recorder (the status's rec_*), one changed on the Move (Track 1 held + Sample: the source) shows on the page;
// Record from the page makes a take that the Takes list shows; Play in the browser fetches its WAV (a Range answered:
// 206, 416 past the end); Trim (two markers dragged), Normalize (the peak -0.3 dBFS), Undo (byte for byte), Rename (its
// rules: "/", a leading ".", a name taken), Delete and Undo, Download, Play on the Move; screenshots in build/test-out/
const OUT = join(ROOT, "build/test-out");
const moveCmd = async (...lines) => {   // (the simulator's command pipe: the Move's own controls)
  for (const l of lines) { execFileSync("docker", ["exec", cid, "sh", "-c", `printf '%s\\n' '${l}' > /tmp/s/mr-cmd`]); await sleep(150); }
};
// ---- the Help panel (js/movehelp.js over the status's / the /ws "help" key: rfm1cs rfm_move_help_ctx, and GET
// /api/help: the module's help.json): hidden by default; the header's "?" turns it on (remembered in localStorage);
// it shows the page for what the Move does now and follows it (the Kit view's first page, its Warp page lit, Shift's
// shortcuts, the Looper's grid); the pin holds a page; a reload keeps it on; off again. Screenshots in build/test-out/
const helpTitle = () => js(`(() => { const p = document.getElementById("mv-help"); return p && !p.hidden ? [p.querySelector(".mv-help-crumb").hidden ? "" : p.querySelector(".mv-help-crumb").textContent, document.getElementById("mv-help-title").textContent, (p.querySelector(".mv-help-l.lit") || { textContent: "" }).textContent].join("|") : null; })()`);
const helpIs = async (crumb, title, lit, what) => {
  const want = `${crumb}|${title}|`, good = (g) => g && g.startsWith(want) && (!lit || g.slice(want.length).startsWith(lit));
  const t0 = Date.now();
  let got = null;
  while (Date.now() - t0 < 4000) { got = await helpTitle().catch(() => null); if (good(got)) break; await sleep(100); }
  return ok(good(got), `${what}: ${crumb ? crumb + " · " : ""}${title}${lit ? `, "${lit}" lit` : ""} (${got})`);
};
const moveHelp = async () => { const st = await status(); return st ? st.help : null; };
const helpHome = async () => {   // (the Move back at the FM-1 layout: Back, then the playing slot's Track tapped)
  for (let i = 0; i < 6 && (await moveHelp()) !== "fm1"; i++) {
    if (i < 2) await moveCmd("cc 51 127", "cc 51 0"); else { const a = Math.max(0, await active()); await moveCmd(`cc ${43 - a} 127`, `cc ${43 - a} 0`); }
    await sleep(1100);
  }
};
async function helpChecks() {
  await helpHome();   // (the Move at the FM-1 layout: Back until it is)
  const off = await js(`({ hidden: document.getElementById("mv-help").hidden, pressed: document.getElementById("mv-helpbtn").getAttribute("aria-pressed"),
    shown: !!document.getElementById("mv-helpbtn").offsetParent, stored: (() => { try { return localStorage.getItem("rfm14move.help"); } catch (_) { return "?"; } })() })`);
  ok(off.hidden && off.pressed === "false" && off.shown && off.stored === null, `Help: off by default (the panel hidden, the header's ? cap there, nothing stored: ${JSON.stringify(off)})`);
  await click("#mv-helpbtn");
  ok(await until(`!document.getElementById("mv-help").hidden && localStorage.getItem("rfm14move.help") === "1"`, 3000, "Help on"), "the ? cap: the Help panel on, remembered");
  await helpIs("FM-1 Mode", "Playing", "", "the FM-1 layout");
  await moveCmd("cc 40 127"); await sleep(400); await moveCmd("note 94 100", "note 94 0", "cc 40 0");
  await helpIs("Kit", "Pages", "", "on the Move, the Kit view (its page as it was left)");
  const kctx = await js(`FM1MoveHelp.ctx`);
  ok(/^kit\//.test(kctx) && await js(`!!document.querySelector("#mv-help .mv-help-l.lit")`), `the Kit view's page lit (${kctx})`);
  for (let i = 0; i < 8 && (await js(`FM1MoveHelp.ctx`)) !== "kit/warp"; i++) { await moveCmd("cc 14 1"); await sleep(700); }
  await helpIs("Kit", "Pages", "Warp:", "the jog to the kit's Warp page");
  const tabs = await js(`[...document.querySelectorAll("#mv-help .mv-help-tab")].map((b) => b.textContent + (b.classList.contains("on") ? "*" : "")).join(",")`);
  ok(tabs === "Pads,Pages*,Steps,Files,Copy", `the Kit's pages as tabs, Pages chosen (${tabs})`);
  const geo = await js(`(() => { const p = document.getElementById("mv-help").getBoundingClientRect(), l = document.querySelector("#mv-help .mv-help-l.lit").getBoundingClientRect(), b = document.getElementById("mv-help-body").getBoundingClientRect();
    return { w: p.width, right: innerWidth - p.right, bottom: innerHeight - p.bottom, h: p.height, vh: innerHeight, litIn: l.top >= b.top - 1 && l.top < b.bottom }; })()`);
  ok(geo.w <= 360 && geo.right >= 8 && geo.bottom >= 8 && geo.h <= geo.vh * 0.5 && geo.litIn, `a small card at the bottom right (${Math.round(geo.w)} x ${Math.round(geo.h)}), the lit part scrolled into view`);
  await shot(join(OUT, "help-panel.png"));
  await moveCmd("cc 49 127"); await sleep(300);
  await helpIs("", "Shift Shortcuts", "", "Shift held");
  await moveCmd("cc 49 0");
  await helpIs("Kit", "Pages", "Warp:", "Shift let go: the Warp page again");
  await click("#mv-help .mv-help-pin");
  await moveCmd("cc 40 127"); await sleep(400); await moveCmd("note 95 100", "note 95 0", "cc 40 0");
  await untilApi(async () => (await moveHelp()) === "looper/grid", 4000);
  await sleep(300);
  ok((await helpTitle() || "").startsWith("Kit|Pages|Warp:"), "pinned: the page stays while the Move goes to the Looper");
  await click("#mv-help .mv-help-pin");
  await helpIs("Looper", "Grid", "", "the pin let go: the Looper view's grid");
  await click("#mv-help .mv-help-tab:nth-child(2)");
  await helpIs("Looper", "Record", "", "a tab picked: that page");
  ok(await js(`document.getElementById("mv-help").classList.contains("pinned")`), "a tab picked pins the panel");
  await cdp("Page.reload", { ignoreCache: false });
  ok(await until(`window.FM1MoveHelp && !document.getElementById("mv-help").hidden`, 20000, "the page again"), "a reload: Help still on (localStorage)");
  await helpIs("Looper", "Grid", "", "after the reload: the Move's Looper view");
  await click("#mv-helpbtn");
  ok(await until(`document.getElementById("mv-help").hidden && localStorage.getItem("rfm14move.help") === null`, 3000, "Help off"), "the ? cap again: off, forgotten");
  await helpHome();
}
// on the phone: a bottom sheet across the screen, below the header, no sideways scroll
async function helpPhone() {
  await click("#mv-helpbtn");
  await moveCmd("cc 40 127"); await sleep(400); await moveCmd("note 94 100", "note 94 0", "cc 40 0");
  await helpIs("Kit", "Pages", "", "the phone: the Kit view");
  const g = await js(`(() => { const p = document.getElementById("mv-help").getBoundingClientRect(), hd = document.getElementById("top").getBoundingClientRect();
    return { l: p.left, r: innerWidth - p.right, b: innerHeight - p.bottom, top: p.top, head: hd.bottom, h: p.height, vh: innerHeight, sx: document.documentElement.scrollWidth <= innerWidth }; })()`);
  ok(g.l >= 4 && g.r >= 4 && g.b >= 4 && g.top > g.head && g.h <= g.vh * 0.45 && g.sx, `the phone: a bottom sheet (${Math.round(g.h)} of ${g.vh} px), no sideways scroll`);
  await shot(join(OUT, "help-panel-phone.png"));
  await click("#mv-helpbtn");
  ok(await until(`document.getElementById("mv-help").hidden`, 3000, "Help off"), "the phone: Help off again");
  await helpHome();
}

function smallWav(frames, amp) {
  const d = frames * 4, b = Buffer.alloc(44 + d);
  b.write("RIFF", 0); b.writeUInt32LE(36 + d, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20);
  b.writeUInt16LE(2, 22); b.writeUInt32LE(44100, 24); b.writeUInt32LE(176400, 28); b.writeUInt16LE(4, 32); b.writeUInt16LE(16, 34);
  b.write("data", 36); b.writeUInt32LE(d, 40);
  for (let i = 0; i < frames * 2; i++) b.writeInt16LE(Math.round(amp * Math.sin(i / 9)), 44 + 2 * i);
  return b;
}
async function sampler(responses) {
  mkdirSync(OUT, { recursive: true });
  const hdr = await js(`(() => { const t = document.getElementById("top"), r = [...t.querySelectorAll("button, a")].filter((e) => e.offsetParent).map((e) => e.getBoundingClientRect().right);
    return { w: innerWidth, right: Math.max(...r), sw: document.documentElement.scrollWidth, cap: !!document.getElementById("mv-smpbtn").offsetParent }; })()`);
  ok(hdr.cap && hdr.right <= hdr.w + 1 && hdr.sw <= hdr.w, `the header at ${hdr.w} px holds the Sampler cap too (its last control ends at ${Math.round(hdr.right)})`);
  const smpNow = () => api("smp").catch(() => null);
  const takes = (day) => api(`takes${day ? `?day=${day}` : ""}`).catch(() => null);
  const total = (l) => (l && l.days ? l.days.reduce((n, d) => n + d.takes, 0) : -1);
  const wavOf = async (id) => Buffer.from(await (await fetch(`${API}takes/wav?id=${id}`)).arrayBuffer());
  const peakOf = (b) => { let m = 0; for (let i = 44; i + 1 < b.length; i += 2) m = Math.max(m, Math.abs(b.readInt16LE(i))); return m; };
  const post = (p, body) => fetch(API + p, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body || {}) });
  await click("#mv-smpbtn");
  ok(await until(`document.querySelector("#mv-smp.open") && document.getElementById("mv-smpbtn").classList.contains("lit") && FM1MoveUi.smpView.on && document.querySelector('#mv-smp [data-ctl="mode"]') && document.getElementById("mv-smp-rec")`, 6000, "the Sampler"),
    "the header's Sampler cap opens the Sampler window: Record, the Move's settings, the record button");
  await sleep(500);   // (it slides in)
  const geo = await js(`(() => { const e = document.getElementById("mv-smp"), b = e.getBoundingClientRect(), hh = parseFloat(getComputedStyle(document.getElementById("mv-view")).top);
    return { panel: e.classList.contains("mv-view"), top: b.top, hh, w: b.width, mix: !!document.querySelector("#mv-view.open") }; })()`);
  ok(geo.panel && !geo.mix && Math.abs(geo.top - geo.hh) < 2 && geo.w >= 1270, `laid out as Mix & FX (its panel over the faceplate under the header, top ${Math.round(geo.top)}), Mix & FX closed`);
  // a setting on the page: the core has it (GET /api/smp's set: rfm_move_smp_value) and the recorder follows (the status)
  for (const [ctl, v, k, f, what] of [["mode", 3, 1, "rec_mode", "Mode Manual"], ["length", 4, 2, "rec_len", "Length 4 bars"], ["source", 2, 0, "rec_src", "Source Slot 2"]]) {
    await click(`#mv-smp [data-ctl="${ctl}"] [data-v="${v}"]`);
    ok(await untilApi(async () => { const s = await status(), j = await smpNow(); return s && j && s[f] === v && j.set[k] === v; }, 5000),
      `${what} on the page: the Move's core (set[${k}] ${v}) and the recorder (${f} ${v})`);
  }
  await js(`document.querySelector('#mv-smp [data-ctl="threshold"]').focus()`);
  await key("ArrowUp", { keyName: "ArrowUp", vk: 38 });
  const thrPeak = Math.round(32767 * Math.pow(10, -23 / 20));
  ok(await untilApi(async () => { const s = await status(), j = await smpNow(); return j.set[3] === -23 && Math.abs(s.rec_thr - thrPeak) <= 1; }, 5000),
    `Threshold up a dB on the page: -23 dB in the core, the recorder's ${thrPeak}`);
  // from the Move: Track 1 held + Sample (the app with slot 1 as its source): the page shows it
  await moveCmd("cc 43 127"); await sleep(300); await moveCmd("cc 118 127", "cc 118 0"); await sleep(200); await moveCmd("cc 43 0");
  ok(await until(`document.querySelector('#mv-smp [data-ctl="source"]').dataset.v === "1" && document.querySelector('#mv-smp [data-ctl="source"] .mv-seg.on[data-v="1"]') && !document.querySelector("#mv-smp .mv-smp-live").hidden`, 5000, "the Move's change"),
    "on the Move, Track 1 held + Sample: Source Slot 1 shows on the page at once (and \"On the Move's screen\")");
  await click(`#mv-smp [data-ctl="source"] [data-v="0"]`);
  ok(await untilApi(async () => (await status()).rec_src === 0, 5000), "Source Master again from the page");
  // record from the page (Manual): a note held on the Move meanwhile; the take in the list
  const before = total(await takes());
  await click("#mv-smp-rec");
  ok(await until(`document.getElementById("mv-smp-state").dataset.state === "recording" && /^0:0/.test(document.getElementById("mv-smp-count").textContent)`, 5000, "recording"),
    "the record button: recording (the state, the time running)");
  await moveCmd("note 68 120");
  await sleep(1400);
  await shot(join(OUT, "sampler-record.png"));
  await moveCmd("note 68 0");
  await sleep(300);
  await click("#mv-smp-rec");
  ok(await untilApi(async () => total(await takes()) === before + 1, 10000) && await until(`document.getElementById("mv-smp-state").dataset.state === "idle"`, 5000, "idle"),
    `the record button again: the take saved (${before} -> ${before + 1} takes), idle`);
  const l1 = await takes(), nt = l1.takes[0];
  ok(nt && / Master /.test(nt.name) && nt.frames > 44100 && nt.kind === "take", `the newest take: ${nt && nt.name} (${nt && nt.frames} frames)`);
  // Takes: the days, the take's row, its wave
  await click('#mv-smp .mv-tab[data-tab="1"]');
  ok(await until(`document.querySelector('#mv-smp .mv-smp-take[data-take="${nt.id}"] canvas[data-ok]') && document.querySelector('#mv-smp .mv-smp-days .mv-pg.on')`, 8000, "the row"),
    "Takes: the days, the new take's row on top with its wave (its peaks from the library)");
  ok(await js(`document.querySelector("#mv-smp .mv-smp-take").dataset.take === "${nt.id}"`), "newest first");
  // in the browser: the <audio> on its WAV; a Range answered
  await click(`#mv-smp .mv-smp-take[data-take="${nt.id}"] .mv-smp-play`);
  ok(await until(`FM1MoveUi.smpView.playing === ${nt.id} && FM1MoveUi.smpView.audio.currentTime > 0.05 && !document.querySelector('#mv-smp .mv-smp-ph[data-take="${nt.id}"]').hidden`, 8000, "playing"),
    "Play: the take plays in the browser (the <audio>'s time moves, the line over its wave)");
  ok([...responses].some(([u, s]) => u.includes(`api/takes/wav?id=${nt.id}`) && (s === 200 || s === 206)), "its WAV fetched through /api/takes/wav");
  const rg = await js(`fetch("api/takes/wav?id=${nt.id}", { headers: { Range: "bytes=0-99" } }).then(async (r) => ({ s: r.status, n: (await r.arrayBuffer()).byteLength, cr: r.headers.get("Content-Range"), t: r.headers.get("Content-Type") }))`);
  const full = await wavOf(nt.id);
  const r416 = await fetch(`${API}takes/wav?id=${nt.id}`, { headers: { Range: `bytes=${full.length + 10}-` } });
  const rsuf = await fetch(`${API}takes/wav?id=${nt.id}`, { headers: { Range: "bytes=-4" } });
  const sufb = Buffer.from(await rsuf.arrayBuffer());
  ok(rg.s === 206 && rg.n === 100 && rg.cr === `bytes 0-99/${full.length}` && rg.t === "audio/wav" && r416.status === 416 && rsuf.status === 206 &&
    sufb.equals(full.subarray(full.length - 4)), `a Range answered: 206 (${rg.cr}), the last 4 bytes, 416 past its end`);
  await click(`#mv-smp .mv-smp-take[data-take="${nt.id}"] .mv-smp-play`);
  ok(await until(`!FM1MoveUi.smpView.playing && FM1MoveUi.smpView.audio.paused`, 3000, "stopped"), "Play again: stopped");
  // Tools: Trim by two markers
  await click(`#mv-smp .mv-smp-take[data-take="${nt.id}"] .mv-smp-tools`);
  ok(await until(`document.querySelector('#mv-smp .mv-smp-tools-p[data-take="${nt.id}"] canvas[data-ok]')`, 5000, "the Tools"), "Tools: the take's wave with Trim's markers, the edits");
  { const b = await box("#mv-smp-trim"); await drag(b.x + 3, b.y + b.h / 2, b.x + b.w * 0.2, b.y + b.h / 2); await drag(b.x + b.w - 3, b.y + b.h / 2, b.x + b.w * 0.85, b.y + b.h / 2); }
  const sel = await js(`({ a: FM1MoveUi.smpView.trim.a, b: FM1MoveUi.smpView.trim.b })`);
  ok(sel.a > 0 && sel.b < nt.frames && sel.b > sel.a, `the markers dragged: keep frames ${sel.a}..${sel.b} of ${nt.frames}`);
  await sleep(300);
  await shot(join(OUT, "sampler-takes.png"));
  await click('#mv-smp .mv-smp-op[data-op="trim"]');
  ok(await untilApi(async () => { const t = (await takes()).takes.find((x) => x.id === nt.id); return t && t.frames === sel.b - sel.a; }, 8000),
    `Trim: the file holds exactly the part kept (${sel.b - sel.a} frames)`);
  // Normalize, then the one Undo (the Move's): byte for byte
  await until(`FM1MoveUi.smpView.take(${nt.id}) && FM1MoveUi.smpView.take(${nt.id}).frames === ${sel.b - sel.a} && document.querySelector('#mv-smp .mv-smp-tools-p[data-take="${nt.id}"] canvas[data-ok]')`, 5000, "the list again");
  await sleep(400);
  const pre = await wavOf(nt.id);
  ok(peakOf(pre) > 300, `the take has sound (its peak ${peakOf(pre)})`);
  await until(`!document.querySelector('#mv-smp .mv-smp-op[data-op="normalize"]').disabled`, 2000, "Normalize");
  await click('#mv-smp .mv-smp-op[data-op="normalize"]');
  ok(await untilApi(async () => peakOf(await wavOf(nt.id)) === 31656, 8000), "Normalize: its peak -0.3 dBFS (31656)");
  ok(await until(`!document.getElementById("mv-smp-undo").disabled`, 3000, "Undo on"), "Undo on (the take library's one undo)");
  await click("#mv-smp-undo");
  const undone = await untilApi(async () => (await wavOf(nt.id)).equals(pre), 8000);
  const undoOff = await untilApi(async () => (await smpNow()).undo === 0, 3000);   // (the state follows at its next status)
  ok(undone && undoOff, `Undo: the take as before Normalize, byte for byte (${undone}), the Move's undo used (${undoOff})`);
  // Rename: the rules (the API), then from the page
  const head = nt.name.slice(0, 12);
  const bad1 = await post("takes/rename", { id: nt.id, name: "a/b" }), bad2 = await post("takes/rename", { id: nt.id, name: ".hidden" });
  const put = await fetch(`${API}fs/put?path=${encodeURIComponent(`audio/rec/${nt.date}`)}&name=${encodeURIComponent(`${head}Taken.wav`)}`, { method: "POST", body: smallWav(100, 1000) });
  const bad3 = await post("takes/rename", { id: nt.id, name: "Taken" });
  ok(bad1.status === 400 && bad2.status === 400 && put.ok && bad3.status === 409 && (await takes()).takes.some((t) => t.id === nt.id),
    `Rename refused: "a/b" (${bad1.status}), ".hidden" (${bad2.status}), a name taken (${bad3.status}); the take as it was`);
  await js(`window.prompt = () => "Page take"`);
  await click(`#mv-smp .mv-smp-take[data-take="${nt.id}"] .mv-smp-ren`);
  let rn = null;
  ok(await untilApi(async () => { const l = await takes(); rn = l.takes.find((t) => t.name === `${head}Page take.wav`); return rn && !l.takes.some((t) => t.id === nt.id); }, 6000),
    `Rename from the page: "${head}Page take.wav" (the head and .wav kept)`);
  ok(rn && await until(`document.querySelector('#mv-smp .mv-smp-take[data-take="${rn.id}"]') && /Page take/.test(document.querySelector('#mv-smp .mv-smp-take[data-take="${rn.id}"] .mv-smp-tn b').textContent)`, 5000, "renamed row"),
    "the list shows it renamed");
  // Delete, then Undo
  await click(`#mv-smp .mv-smp-take[data-take="${rn.id}"] .mv-smp-del`);
  ok(await untilApi(async () => !(await takes()).takes.some((t) => t.id === rn.id), 6000) && await until(`!document.querySelector('#mv-smp .mv-smp-take[data-take="${rn.id}"]')`, 5000, "gone"),
    "Delete: the take gone (into the library's trash), its row too");
  await click("#mv-smp-undo");
  ok(await untilApi(async () => (await takes()).takes.some((t) => t.id === rn.id), 6000) && await until(`document.querySelector('#mv-smp .mv-smp-take[data-take="${rn.id}"]')`, 5000, "back"),
    "Undo: the take back");
  // Download
  const dl = join(tmp, "dl-smp");
  mkdirSync(dl, { recursive: true });
  await cdp("Browser.setDownloadBehavior", { behavior: "allow", downloadPath: dl, eventsEnabled: true });
  await click(`#mv-smp .mv-smp-take[data-take="${rn.id}"] .mv-smp-dl`);
  ok(await untilApi(async () => { try { return readdirSync(dl).includes(`${head}Page take.wav`); } catch { return false; } }, 8000) &&
    readFileSync(join(dl, `${head}Page take.wav`)).equals(await wavOf(rn.id)), "Download: the take's WAV, as it is on the Move");
  // on the Move: the toggle, Play (the take library's reader, tl_play), Play again stops it
  await click("#mv-smp-where");
  await click(`#mv-smp .mv-smp-take[data-take="${rn.id}"] .mv-smp-play`);
  ok(await untilApi(async () => (await status()).tl_play === rn.id, 4000), "on the Move: Play plays it through the Move (tl_play)");
  await click(`#mv-smp .mv-smp-take[data-take="${rn.id}"] .mv-smp-play`);
  ok(await untilApi(async () => !(await status()).tl_play, 4000), "Play again: stopped");
  await click("#mv-smp-where");
  ok(await js(`!FM1MoveUi.smpView.onMove`), "back to playing in the browser");  await esc();
  ok(await until(`!document.querySelector("#mv-smp.open")`, 3000, "Esc"), "Esc closes the Sampler window");
}

// ---- (rfm1cs stage 3c) the Sampler window's Kit tab (js/movesmp.js over GET /api/kit, /api/kit/kits, POST /api/kit):
// a take put on pad 1 on the Move shows on the page; the 16 pads as the Move's (pad 1 bottom left); a press plays the
// pad on the Move and chooses it; a setting from the page reaches the core (the status), one from the Move's knob shows
// on the page; Save (a new kit) and Load from the page; screenshot build/test-out/sampler-kit.png
async function kitChecks() {
  const kitNow = () => api("kit").catch(() => null);
  for (let i = 0; i < 3 && (await status()).smp_shown; i++) { await moveCmd("cc 51 127", "cc 51 0"); await sleep(300); }   // (the Move's sampler app closed)
  await moveCmd("cc 40 127"); await sleep(400); await moveCmd("note 94 100", "note 94 0", "cc 40 0"); await sleep(500);
  ok(await untilApi(async () => (await status()).kit_shown === 1, 5000), "on the Move, Track 4 held + pad 3: the Kit view");
  // (2026-11-26: the kit's pages and the browser's root, My Samples and the Move Library; the takes in My Samples'
  // RemoteFM1, as on the Move) the jog to Pad Sample, the click: the root (My Samples chosen); My Samples (RemoteFM1);
  // RemoteFM1 (its first folder, 2026-11-24); that folder: the jog lands on its take, which goes onto pad 1
  await moveCmd("cc 14 1"); await sleep(300);
  for (let i = 0; i < 4; i++) {
    await moveCmd("cc 3 127", "cc 3 0");
    await untilApi(async () => (await status()).kit_total > 0, 3000);
    await sleep(400);
  }
  await moveCmd("cc 3 127", "cc 3 0");   // (the click: kept, Files closed)
  ok(await untilApi(async () => { const k = await kitNow(); return k && k.on && k.pads && k.pads[0].has && k.pads[0].f > 0 && k.pads[0].pk.length === 128; }, 8000),
    "a take onto pad 1 on the Move: GET /api/kit has it (its name, frames, wave)");
  await click("#mv-smpbtn");
  await until(`document.querySelector("#mv-smp.open")`, 5000, "the Sampler");
  await sleep(500);
  ok(await until(`document.querySelector('#mv-smp .mv-tab[data-tab="2"]')`, 5000, "the Kit tab"), "the Sampler window has a Kit tab (the host has the kit)");
  await click('#mv-smp .mv-tab[data-tab="2"]');
  ok(await until(`document.querySelectorAll("#mv-smp .mv-kit-pad").length === 16 && document.querySelector('#mv-smp .mv-kit-pad[data-pad="0"].has')`, 6000, "the pads"),
    "Kit: the 16 pads, pad 1 with its sound");
  const order = await js(`[...document.querySelectorAll("#mv-smp .mv-kit-pad")].map((b) => +b.dataset.pad).join(",")`);
  const geo = await js(`(() => { const r = (i) => document.querySelector('#mv-smp .mv-kit-pad[data-pad="' + i + '"]').getBoundingClientRect(); return { b1: r(0).top > r(12).top && r(0).left < r(3).left, }; })()`);
  ok(order === "12,13,14,15,8,9,10,11,4,5,6,7,0,1,2,3" && geo.b1, `as the Move's left 4 x 4: pad 1 bottom left, rows upward (${order})`);
  const pn = await js(`document.querySelector('#mv-smp .mv-kit-pad[data-pad="0"] .mv-kit-pn').textContent`), kn = (await kitNow()).pads[0].n;
  ok(pn && pn === kn, `pad 1 shows its sound's name ("${pn}", the Move's "${kn}")`);
  // a press: heard on the Move (its note on, then off), chosen
  await until(`FM1MoveUi.smpView.kits`, 4000, "the kits listed");   // (the tab built again once they come: then pressed)
  await sleep(400);
  await click('#mv-smp .mv-kit-pad[data-pad="5"]');
  ok(await untilApi(async () => (await status()).kit_cur === 5, 4000) && await until(`document.querySelector('#mv-smp .mv-kit-pad[data-pad="5"].cur')`, 4000, "pad 6"),
    `a press on pad 6 (empty): chosen on the Move too (its chosen pad: ${(await status()).kit_cur})`);
  const n0 = (await status()).kit_notes;
  await click('#mv-smp .mv-kit-pad[data-pad="0"]');
  ok(await untilApi(async () => (await status()).kit_notes >= n0 + 2 && (await status()).kit_cur === 0, 4000), "a press on pad 1: heard on the Move (its note on and off) and chosen");
  await until(`document.querySelector('#mv-smp .mv-kit-pad[data-pad="0"].cur') && document.getElementById("mv-kit-wave").dataset.k`, 4000, "pad 1's panel");
  // a setting from the page: Pitch up two semitones (its keys), Play Loop; the core has them
  await js(`document.querySelector('#mv-smp [data-ctl="k0"]').focus()`);
  await key("ArrowUp", { keyName: "ArrowUp", vk: 38 }); await key("ArrowUp", { keyName: "ArrowUp", vk: 38 });
  ok(await untilApi(async () => (await status()).kit_pitch === 200, 4000), "Pitch +2 on the page: the Move's core has it (+200 cents)");
  await click('#mv-smp [data-ctl="k3"] .mv-seg:nth-child(3)');
  ok(await untilApi(async () => { const k = await kitNow(); return k.pads[0].v[3] === 2; }, 4000), "Play Loop on the page: pad 1's mode in the core");
  // from the Move: (pages v2) Pad Sample's knob 3, Transpose, a semitone more, the page follows
  await moveCmd("cc 73 2");
  ok(await until(`document.querySelector('#mv-smp [data-ctl="k0"]').dataset.v === "3"`, 4000, "the Move's knob"), "on the Move, Pad Sample's knob 3: the page's Pitch follows (+3)");
  await sleep(300);
  await shot(join(OUT, "sampler-kit.png"));
  // Save from the page; Pitch changed; Load the kit saved: its Pitch back
  const s0 = (await status()).kit_saved | 0;
  await click("#mv-kit-save");
  let kits = null;
  ok(await untilApi(async () => (await status()).kit_saved === s0 + 1 && (kits = (await api("kit/kits")).kits) && kits.length >= 1, 8000),
    `Save on the page: a new kit (${kits && kits.map((x) => x.name).join(", ")})`);
  const saved = kits[kits.length - 1];
  ok(await until(`document.getElementById("mv-kit-name").textContent === ${JSON.stringify(saved.name)}`, 5000, "the name"), `the kit's name on the page: ${saved.name}`);
  await js(`document.querySelector('#mv-smp [data-ctl="k0"]').focus()`);
  await key("ArrowDown", { keyName: "ArrowDown", vk: 40 });
  await untilApi(async () => (await status()).kit_pitch === 200, 4000);
  const k0 = (await status()).kit_kits | 0;
  await until(`!document.getElementById("mv-kit-load").disabled`, 5000, "Load");
  await click("#mv-kit-load");
  await until(`document.querySelector('[data-id="mv-kit-k-${saved.id}"]')`, 3000, "the kits' list");
  await click(`[data-id="mv-kit-k-${saved.id}"]`);
  ok(await untilApi(async () => (await status()).kit_kits === k0 + 1 && (await status()).kit_pitch === 300, 8000), `Load ${saved.name} on the page: the kit back as saved (Pitch +3)`);
  await esc();
  await until(`!document.querySelector("#mv-smp.open")`, 3000, "closed");
  await moveCmd("cc 51 127", "cc 51 0");   // (Back on the Move: the Files' list closed)
}

// ---- States and projects (js/movestore.js, src/web.c /api/store): every action from the panel, checked on the Move's
// side (/api/store, the status, the files through /api/fs, the host's log), the Move's own pads seen by the page,
// (rfm1cs 0.14.0) pad 1 the project's own sound (its row, Download, Upload onto it, Reset), the library's Load into the
// project and Reset to default (a stored state, an empty one), a new empty project in an empty slot, a
// state and a project downloaded, deleted, uploaded and loaded again (their working memory restored); screenshots in
// build/ (move-page-states.png, move-page-projects.png)
const expect4xx = [];   // (requests the test makes fail on purpose: a refusal the page shows)
function unzipStored(buf) {   // (the Move's .zip: store only) its files by name
  let e = buf.length - 22;
  while (e >= 0 && buf.readUInt32LE(e) !== 0x06054b50) e--;
  const out = new Map();
  if (e < 0) return out;
  let p = buf.readUInt32LE(e + 16);
  for (let i = buf.readUInt16LE(e + 10); i > 0; i--) {
    const sz = buf.readUInt32LE(p + 20), nl = buf.readUInt16LE(p + 28), lo = buf.readUInt32LE(p + 42), name = buf.toString("utf8", p + 46, p + 46 + nl);
    p += 46 + nl + buf.readUInt16LE(p + 30) + buf.readUInt16LE(p + 32);
    if (name.endsWith("/")) continue;
    const d = lo + 30 + buf.readUInt16LE(lo + 26) + buf.readUInt16LE(lo + 28);
    out.set(name.split("/").pop(), buf.subarray(d, d + sz));
  }
  return out;
}
async function storeChecks() {
  const store = () => api("store").catch(() => null);
  const ls = async (p) => { const j = await api(`fs/list?path=${encodeURIComponent(p)}`).catch(() => null); return new Map(((j && j.entries) || []).map((f) => [f.name, f])); };
  const bytes = async (p) => Buffer.from(await (await fetch(`${API}fs/get?path=${encodeURIComponent(p)}`)).arrayBuffer());
  const moveCmd = async (l) => { execFileSync("docker", ["exec", cid, "sh", "-c", `printf '%s\\n' '${l}' > /tmp/s/mr-cmd`]); await sleep(70); };
  const logNow = () => { try { return execFileSync("sh", ["-c", `docker logs ${cid} 2>&1`], { encoding: "utf8", maxBuffer: 64 << 20 }); } catch { return ""; } };
  const pad = (k) => `#mv-sv .mv-sv-pad[data-k="${k}"]`, act = (a) => `#mv-sv .mv-sv-sel [data-act="${a}"]`;
  // (a pad picked, its row drawn and its details read: then its buttons stay put for a click)
  // (a tap where the element is now: the panel draws itself again when the Move changes something, so the element is
  // found again by its selector until it stays put, then pressed)
  const tap = async (sel) => {
    let at = null;
    for (let i = 0; i < 60 && !at; i++) {
      const r = await js(`(() => { const e = document.querySelector(${JSON.stringify(sel)}); if (!e) return null; e.scrollIntoView({ block: "nearest" }); const b = e.getBoundingClientRect(); return b.width ? [b.left + b.width / 2, b.top + b.height / 2] : null; })()`);
      await sleep(40);
      const q = r && await js(`(() => { const e = document.querySelector(${JSON.stringify(sel)}); if (!e) return null; const b = e.getBoundingClientRect(), t = document.elementFromPoint(${r[0]}, ${r[1]}); return b.left + b.width / 2 === ${r[0]} && b.top + b.height / 2 === ${r[1]} && t && (t === e || e.contains(t)); })()`);
      if (q) at = r;
    }
    if (!at) return false;
    await mouse("mouseMoved", at[0], at[1]); await mouse("mousePressed", at[0], at[1]); await sleep(50); await mouse("mouseReleased", at[0], at[1]);
    return true;
  };
  // (a pad picked, its row drawn and its details read: then its buttons stay put for a tap)
  const choose = async (k) => { await tap(pad(k)); await until(`document.querySelector('#mv-sv .mv-sv-sel[data-k="${k}"]')`, 3000, `pad ${k + 1}'s row`); await sleep(400); };
  const pick = async (file) => {   // (the panel's file input: the test hands it the file, as a pick would)
    const o = await cdp("Runtime.evaluate", { expression: `document.querySelector("#mv-sv input[type=file]")` });
    await cdp("DOM.setFileInputFiles", { files: [file], objectId: o.result.result.objectId });
  };
  const dl = join(tmp, "dl-store");
  mkdirSync(dl, { recursive: true });
  await cdp("Browser.setDownloadBehavior", { behavior: "allow", downloadPath: dl, eventsEnabled: true });
  await cdp("Page.setInterceptFileChooserDialog", { enabled: true });
  const st0 = await status(), cr = [0, 1, 2].find((s) => st0[`id${s}`] === "choralroot"), fe = [0, 1, 2].find((s) => st0[`id${s}`] === "felucca");
  if (!ok(cr != null && fe != null, `ChoralRoot (slot ${cr + 1}) and Felucca (slot ${fe + 1}) on the Move for the States`)) return;
  await edit(16, cr, 0);   // (ChoralRoot plays: the States open on it)
  await untilApi(async () => (await active()) === cr, 5000);
  const CRS = "states/choralroot", sb = (s, k) => `state-${String(k).padStart(2, "0")}.${s}`;
  ok(await js(`!!(document.getElementById("mv-statesbtn").offsetParent && document.getElementById("mv-projectsbtn").offsetParent)`),
    "the header: States and Projects beside Files (one click from the faceplate)");
  await tap("#mv-statesbtn");
  ok(await until(`!document.getElementById("mv-sv").hidden && document.querySelectorAll("#mv-sv .mv-sv-pad").length === 32 && document.querySelector('#mv-sv .mv-sv-slot[data-slot="${cr}"][aria-pressed="true"]')`, 5000, "the States"),
    `States: the playing slot's firmware (ChoralRoot, slot ${cr + 1}), 32 pads as the Move's`);
  // (rfm1cs 0.14.0, the owner's 2026-11-24) pad 1 is the open project's own sound (white, PROJECT); pads 2..32 a library
  ok(await until(`document.querySelector('${pad(0)}').classList.contains("cur") && /project/i.test(document.querySelector('${pad(0)}').textContent)`, 3000, "pad 1"),
    "pad 1: the project's own sound, white, marked PROJECT");
  // save the sound into an empty state (pad 3), then pad 5: stored; nothing becomes active
  for (const k of [2, 4]) {
    // (the panel redraws as the Move answers the last save, so a tap can miss a row drawn again: the pad chosen and
    // its Save tapped again until it is stored, up to three times)
    const saved = async () => { const f = await ls(CRS), s = await store(), t = await status();
      return f.has(sb("bin", k)) && f.has(sb("mem", k)) && f.has(sb("json", k)) && s.slots[cr].used >>> k & 1 && t[`cstcur${cr}`] === -1 && t[`stcur${cr}`] === -1; };
    let done = false;
    for (let n = 0; n < 3 && !done; n++) {
      await choose(k);
      await until(`document.querySelector('#mv-sv .mv-sv-sel[data-k="${k}"]') && document.querySelector('${act("save")}')`, 3000, "the empty state's row");
      await tap(act("save"));
      done = await untilApi(saved, n < 2 ? 5000 : 10000);
    }
    ok(done, `Save the sound into empty state ${k + 1}: state-0${k}.bin, .mem, .json on the Move; the Move's core has it stored, nothing active`);
  }
  ok(await until(`document.querySelector('${pad(4)}').classList.contains("full") && !document.querySelector('${pad(4)}').classList.contains("cur") && document.querySelector('${pad(2)}').classList.contains("full") && document.querySelector('${pad(0)}').classList.contains("cur")`, 5000, "the pads"),
    "the page: states 3 and 5 stored (the slot's colour), pad 1 still the only white one");
  // load a stored one into the project
  const boot0 = (await status())[`boot${cr}`];
  await choose(2);
  await until(`document.querySelector('${act("load")}')`, 3000, "Load");
  const meta = await js(`(document.querySelector('#mv-sv .mv-sv-sel .meta') || {}).textContent || ""`);
  ok(/ChoralRoot 0\.43/.test(meta) && /working memory/.test(meta), `a stored state's row names its firmware and version, when saved, its working memory: "${meta}"`);
  await tap(act("load"));
  ok(await untilApi(async () => { const t = await status(); return t[`boot${cr}`] > boot0 && t[`restored${cr}`] === 1 && t[`undo${cr}`] === 1; }, 10000)
    && await until(`/into the project/.test(document.querySelector("#mv-sv .mv-fs-foot [role=status]").textContent)`, 5000, "the result line"),
    "Load into the project: state 3 loaded on the Move (a new instance, its working memory restored, the undo kept); the result line says so");
  // save over a stored one (asked first)
  const t5 = (await ls(CRS)).get(sb("json", 4)).mtime;
  await sleep(1100);
  await choose(4);
  await until(`document.querySelector('${act("save")}')`, 3000, "pad 5's row");
  await tap(act("save"));
  ok(await until(`/over state 5/.test((document.querySelector("#mv-sv .mv-sv-ask") || {}).textContent || "")`, 3000, "the question"), "Save over a stored state: asked first");
  await tap(act("yes"));
  ok(await untilApi(async () => (await ls(CRS)).get(sb("json", 4)).mtime > t5, 10000), "...yes: state 5 written again with the sound now");
  // download a library state
  await choose(4);
  await until(`document.querySelector('${act("download")}')`, 3000, "Download");
  await tap(act("download"));
  const zst = join(dl, "choralroot-0.43-state-05.zip");
  ok(await untilApi(async () => existsSync(zst), 10000), `Download: ${zst.split("/").pop()}`);
  const zs = unzipStored(readFileSync(zst));
  const zj = zs.has(sb("json", 4)) ? JSON.parse(zs.get(sb("json", 4)).toString()) : {};
  ok(zs.has(sb("bin", 4)) && zs.has(sb("mem", 4)) && zj.id === "choralroot" && zj.version === "0.43" && /^[0-9a-f]{64}$/.test(zj.sha256 || "") && zj.hash && zj.mem,
    `the state's file: its flash image (${zs.get(sb("bin", 4)) && zs.get(sb("bin", 4)).length} bytes), its working memory, its .json (id ${zj.id}, version ${zj.version}, the .rfm1's sha256, the image's and the memory's hashes)`);
  // upload it into an empty state (pad 8)
  await choose(7);
  await until(`document.querySelector('${act("upload")}')`, 3000, "pad 8's Upload");
  await tap(act("upload"));
  await pick(zst);
  ok(await untilApi(async () => { const f = await ls(CRS); return f.has(sb("bin", 7)) && f.has(sb("mem", 7)); }, 10000)
    && (await bytes(`${CRS}/${sb("bin", 7)}`)).equals(zs.get(sb("bin", 4))) && (await bytes(`${CRS}/${sb("mem", 7)}`)).equals(zs.get(sb("mem", 4))),
    "Upload into empty state 8: its image and working memory on the Move, the same bytes as the file");
  // another firmware's state: refused in plain words
  await fetch(API + "store", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ op: "state-save", slot: fe, k: 1, id: "felucca" }) });
  const zfe = join(tmp, "felucca-state-02.zip");
  writeFileSync(zfe, Buffer.from(await (await fetch(`${API}store/state?slot=${fe}&k=1`)).arrayBuffer()));
  await until(`FM1MoveStore.data && FM1MoveStore.data.slots[${fe}] && FM1MoveStore.data.slots[${fe}].used & 2`, 5000, "Felucca's state on the page");
  expect4xx.push(`/api/store/put?kind=state&slot=${cr}&k=9`);
  await choose(9);
  await until(`document.querySelector('${act("upload")}')`, 3000, "pad 10's Upload");
  await tap(act("upload"));
  await pick(zfe);
  ok(await until(`/state of Felucca 1\\.8\\.2.*runs ChoralRoot/.test(document.querySelector("#mv-sv .mv-fs-foot [role=status]").textContent)`, 8000, "the refusal"),
    `another firmware's state refused, in plain words: "${await js(`document.querySelector("#mv-sv .mv-fs-foot [role=status]").textContent`)}"`);
  ok(!((await store()).slots[cr].used >>> 9 & 1), "...and nothing written");
  // delete (asked first)
  await choose(7);
  await until(`document.querySelector('${act("delete")}')`, 3000, "Delete");
  await tap(act("delete"));
  await until(`document.querySelector('${act("yes")}')`, 3000, "the question");
  await tap(act("yes"));
  ok(await untilApi(async () => !(await ls(CRS)).has(sb("bin", 7)) && !((await store()).slots[cr].used >>> 7 & 1), 10000), "Delete (asked first): state 8 gone from the Move");
  // pad 1, the project's sound: its row, Download (the project's copy as a state file), Upload onto it (asked first:
  // replaced and loaded), Reset to default (asked first: the firmware restarts fresh, the undo kept)
  const pj = (await status())[`pcproj${cr}`];
  await choose(0);
  await until(`document.querySelector('${act("download")}')`, 3000, "pad 1's row");
  ok(await js(`/Project ${pj + 1}'s sound/.test(document.querySelector('#mv-sv .mv-sv-sel h4').textContent) && /Project/.test(document.querySelector('#mv-sv .mv-sv-sel .badge').textContent)`),
    `pad 1's row: "Project ${pj + 1}'s sound"`);
  await tap(act("download"));
  const zp0 = join(dl, `choralroot-0.43-project-${String(pj + 1).padStart(2, "0")}.zip`);
  ok(await untilApi(async () => existsSync(zp0), 10000), `pad 1's Download (the project saved first): ${zp0.split("/").pop()}`);
  const zpz = unzipStored(readFileSync(zp0)), pcp = `move/projects/move-project-${String(pj + 1).padStart(2, "0")}.fw${cr + 1}`;
  ok(zpz.has("state-00.bin") && zpz.has("state-00.mem") && (await bytes(`${pcp}.mem`)).equals(zpz.get("state-00.mem")),
    `...a state file of the project's copy of ChoralRoot (${[...zpz.keys()].join(", ")}), the same bytes as ${pcp}.mem`);
  const boot1 = (await status())[`boot${cr}`];
  await until(`!FM1MoveStore.busy`, 5000, "the panel idle"); await sleep(500);
  await choose(0); await until(`document.querySelector('${act("upload")}') && !document.querySelector('${act("upload")}').disabled`, 3000, "pad 1's Upload");
  await tap(act("upload")); await pick(zst);
  ok(await until(`/and load it\\?/.test((document.querySelector("#mv-sv .mv-sv-ask") || {}).textContent || "")`, 3000, "the question"), "Upload onto pad 1: asked first (replace and load)");
  await tap(act("yes"));
  ok(await untilApi(async () => { const t = await status(); return t[`boot${cr}`] > boot1 && t[`restored${cr}`] === 1 && t[`undo${cr}`] === 1; }, 10000)
    && !(await ls(CRS)).has(sb("bin", 0)),
    "...yes: the file loaded as the project's sound (its working memory restored, the undo kept); no state file 0");
  const boot2 = (await status())[`boot${cr}`];
  await until(`!FM1MoveStore.busy`, 5000, "the panel idle"); await sleep(500);
  await choose(0); await until(`document.querySelector('${act("reset")}') && !document.querySelector('${act("reset")}').disabled`, 3000, "pad 1's Reset");
  await tap(act("reset"));
  ok(await until(`/restarts as first installed/.test((document.querySelector("#mv-sv .mv-sv-ask") || {}).textContent || "")`, 3000, "the question"),
    "Reset to default on pad 1: asked first, saying the firmware restarts");
  await tap(act("yes"));
  ok(await untilApi(async () => { const t = await status(); return t[`boot${cr}`] > boot2 && t[`restored${cr}`] === 0 && t[`undo${cr}`] === 1; }, 10000),
    "...yes: the firmware restarted fresh (nothing restored), the undo kept for the Move's Undo");
  // the Move's own pads: Track held + pad 7 (its States), an empty state's pad stores the sound: the page shows it
  for (let i = 0; i < 3 && ((await status()).projects || (await status()).states_open !== -1); i++) { await moveCmd("cc 51 127"); await moveCmd("cc 51 0"); await sleep(400); }
  await moveCmd(`cc ${43 - cr} 127`); await sleep(300); await moveCmd("note 98 100"); await sleep(80); await moveCmd("note 98 0"); await moveCmd(`cc ${43 - cr} 0`);
  const opened = await untilApi(async () => (await status()).states_open === cr, 3000);
  await sleep(600);
  await moveCmd("note 99 100"); await sleep(80); await moveCmd("note 99 0");   // (state 8: empty again)
  ok(opened && await until(`document.querySelector('${pad(7)}').classList.contains("full")`, 8000, "state 8 from the Move"),
    "the Move's own pads: its States opened (Track held + pad 7), empty state 8 stored there; the page shows it stored at once");
  for (let i = 0; i < 3 && (await status()).states_open !== -1; i++) { await moveCmd("cc 51 127"); await moveCmd("cc 51 0"); await sleep(400); }
  // Reset to default of library states: a stored one asked first, an empty one at once; the firmware left alone
  const erased = (b) => b.length > 0 && b.every((x) => x === 0xFF);
  const boot3 = (await status())[`boot${cr}`];
  await choose(2); await until(`document.querySelector('${act("reset")}')`, 3000, "state 3's Reset");
  await tap(act("reset"));
  ok(await until(`/Reset state 3 to default\\?/.test((document.querySelector("#mv-sv .mv-sv-ask") || {}).textContent || "")`, 3000, "the question"),
    "Reset to default on a stored state: asked first");
  await tap(act("yes"));
  ok(await untilApi(async () => { const f = await ls(CRS); return f.has(sb("bin", 2)) && !f.has(sb("mem", 2)); }, 10000)
    && erased(await bytes(`${CRS}/${sb("bin", 2)}`)) && (await status())[`boot${cr}`] === boot3
    && await until(`/State 3 reset to default/.test(document.querySelector("#mv-sv .mv-fs-foot [role=status]").textContent)`, 5000, "its answer")
    && await until(`/as first installed/.test((document.querySelector('#mv-sv .mv-sv-sel[data-k="2"] .meta') || {}).textContent || "")`, 5000, "its row"),
    "...yes: state 3 holds the firmware as first installed (an erased flash, no .mem; its row says so); the firmware untouched");
  await choose(10); await until(`document.querySelector('${act("reset")}')`, 3000, "state 11's Reset");
  await tap(act("reset"));
  ok(await untilApi(async () => (await ls(CRS)).has(sb("bin", 10)) && (await store()).slots[cr].used >>> 10 & 1, 10000)
    && erased(await bytes(`${CRS}/${sb("bin", 10)}`)) && (await status())[`boot${cr}`] === boot3
    && await until(`document.querySelector('${pad(10)}').classList.contains("full")`, 5000, "pad 11 stored"),
    "Reset to default on an empty state: stored at once (state 11, the fresh flash), the firmware untouched");
  // another slot's States
  await tap(`#mv-sv .mv-sv-slot[data-slot="${fe}"]`);
  ok(await until(`document.querySelector('#mv-sv .mv-sv-slot[data-slot="${fe}"][aria-pressed="true"]') && document.querySelector('${pad(1)}').classList.contains("full")`, 3000, "Felucca's"),
    "the other slots one tap away: Felucca's States (its state 2)");
  await sleep(300);
  await tap(`#mv-sv .mv-sv-slot[data-slot="${cr}"]`); await choose(2);
  await sleep(500);
  await cdp("Page.captureScreenshot", { format: "png" }).then((r) => { writeFileSync(join(ROOT, "build/move-page-states.png"), Buffer.from(r.result.data, "base64")); console.log("  shot  build/move-page-states.png"); });

  // ---- Projects
  const P = "move/projects", pf = (k, s) => `move-project-${String(k + 1).padStart(2, "0")}.${s}`;
  await tap("#mv-sv-tab-projects");
  const open0 = (await status()).proj_cur;
  ok(await until(`document.querySelector('${pad(open0)}') && document.querySelector('${pad(open0)}').classList.contains("cur")`, 5000, "the projects"),
    `Projects: 32 pads, the open one (project ${open0 + 1}) white`);
  await tap(pad(open0));
  ok(await until(`document.querySelector('${pad(open0)}').classList.contains("saved")`, 8000, "Saved"), "a tap on the open project saves it: \"Saved\" on its pad");
  const fw = `fw${cr + 1}`;
  ok(await untilApi(async () => { const f = await ls(P); return f.has(pf(open0, "rfmmove")) && f.has(pf(open0, `${fw}.bin`)) && f.has(pf(open0, `${fw}.mem`)) && (await store()).used >>> open0 & 1; }, 8000),
    `...on the Move: ${pf(open0, "rfmmove")} with its firmware copies (${pf(open0, `${fw}.bin`)}, .mem: ChoralRoot's working memory)`);
  // duplicate into an empty slot (pad 6)
  await until(`document.querySelector('${act("dup")}')`, 3000, "Duplicate");
  await tap(act("dup"));
  ok(await until(`document.querySelectorAll("#mv-sv .mv-sv-pad.target").length >= 20`, 3000, "the targets"), "Duplicate: the empty slots offered");
  await tap(pad(5));
  ok(await untilApi(async () => { const f = await ls(P); return f.has(pf(5, "rfmmove")) && f.has(pf(5, `${fw}.mem`)) && f.get(pf(5, `${fw}.bin`)).size === f.get(pf(open0, `${fw}.bin`)).size && (await store()).used >>> 5 & 1; }, 8000),
    "...a tap on empty project 6: the copy there, with its firmware copies");
  // open it
  await choose(5);
  await until(`document.querySelector('${act("open")}')`, 3000, "Open");
  await tap(act("open"));
  ok(await untilApi(async () => { const t = await status(); return t.proj_cur === 5 && t.proj_open === 5 && !t.pfw_loading; }, 15000), "Open: project 6 open on the Move, its firmwares in");

  ok(await until(`document.querySelector('${pad(5)}').classList.contains("cur") && !document.querySelector('${pad(open0)}').classList.contains("cur")`, 5000, "pad 6 open"), "the page: project 6 open (white)");
  // download the open one (saved first), delete it from another slot's view, upload it, open it: the sound back
  await until(`document.querySelector('${act("download")}')`, 3000, "Download");
  await tap(act("download"));
  const zpj = join(dl, "move-project-06.zip");
  ok(await untilApi(async () => existsSync(zpj), 10000), `Download: ${zpj.split("/").pop()}`);
  const zp = unzipStored(readFileSync(zpj));
  ok([pf(5, "rfmmove"), pf(5, "fx.json"), pf(5, `${fw}.bin`), pf(5, `${fw}.json`), pf(5, `${fw}.mem`)].every((n) => zp.has(n)),
    `the project's file: ${[...zp.keys()].join(", ")}`);
  // (back to the first project, then project 6 deleted, uploaded into empty project 9, opened)
  await choose(open0);   // (the open one is project 6: this one's row)
  await until(`document.querySelector('${act("open")}')`, 3000, "Open");
  await tap(act("open"));
  await untilApi(async () => { const t = await status(); return t.proj_cur === open0 && !t.pfw_loading; }, 15000);
  await choose(5);
  await until(`document.querySelector('${act("delete")}')`, 3000, "Delete");
  await tap(act("delete")); await until(`document.querySelector('${act("yes")}')`, 3000, "the question"); await tap(act("yes"));
  ok(await untilApi(async () => { const f = await ls(P); return !f.has(pf(5, "rfmmove")) && !f.has(pf(5, `${fw}.bin`)) && !((await store()).used >>> 5 & 1); }, 8000),
    "Delete (asked first): project 6 and its firmware copies gone");
  await choose(8);
  await until(`document.querySelector('${act("upload")}')`, 3000, "Upload");
  await tap(act("upload")); await pick(zpj);
  ok(await untilApi(async () => { const f = await ls(P); return f.has(pf(8, "rfmmove")) && f.has(pf(8, `${fw}.mem`)) && (await store()).used >>> 8 & 1; }, 10000)
    && (await bytes(`${P}/${pf(8, `${fw}.mem`)}`)).equals(zp.get(pf(5, `${fw}.mem`))),
    "Upload into empty project 9: the project and its firmware copies, the same bytes as the file");
  const log1 = logNow().length;
  await choose(8); await until(`document.querySelector('${act("open")}')`, 3000, "Open"); await tap(act("open"));
  ok(await untilApi(async () => { const t = await status(); return t.proj_cur === 8 && !t.pfw_loading; }, 15000)
    && new RegExp(`project 9: slot ${cr + 1}: choralroot with the project's memory \\(its working memory restored\\)`).test(logNow().slice(log1)),
    "round trip: project 6 downloaded, deleted, uploaded as project 9 and opened: ChoralRoot's working memory restored from its copy (the host's log)");
  // never over the open project (the API, as the page offers no Upload there)
  const over = await fetch(`${API}store/put?kind=project&k=8&replace=1`, { method: "POST", body: readFileSync(zpj) });
  ok(over.status === 409 && /open on the Move/.test((await over.json()).error || ""), `an upload over the open project refused (${over.status})`);
  // a new empty project in an empty slot (the owner's "no way to start new project in empty slot")
  await choose(12);
  await until(`document.querySelector('${act("new")}')`, 3000, "New project");
  await tap(act("new"));
  ok(await untilApi(async () => { const t = await status(), f = await ls(P); return t.proj_cur === 12 && !t.pfw_loading && f.has(pf(12, "rfmmove")) && (await store()).used >>> 12 & 1; }, 15000)
    && await until(`document.querySelector('${pad(12)}').classList.contains("cur")`, 5000, "pad 13 open"),
    "New project on empty slot 13: made and opened on the Move (stored, its slots empty), white on the page");
  await sleep(400);
  await cdp("Page.captureScreenshot", { format: "png" }).then((r) => { writeFileSync(join(ROOT, "build/move-page-projects.png"), Buffer.from(r.result.data, "base64")); console.log("  shot  build/move-page-projects.png"); });
  // back as it was: project 1 open, the panel closed (Esc)
  await choose(open0); await until(`document.querySelector('${act("open")}')`, 3000, "Open"); await tap(act("open"));
  await untilApi(async () => { const t = await status(); return t.proj_cur === open0 && !t.pfw_loading; }, 15000);
  await esc();
  ok(await until(`document.getElementById("mv-sv").hidden`, 3000, "Esc"), "Esc closes States and projects");
  if ((await active()) !== st0.active) { await edit(16, st0.active, 0); await untilApi(async () => (await active()) === st0.active, 5000); }
}

// the Sampler on the phone (the page already at 390 x 844): from the slot menu, the full-screen sheet
async function samplerPhone() {
  await click("#mv-slotbtn");
  await until(`document.getElementById("mv-ip-smp")`, 3000, "the menu again");
  await click("#mv-ip-smp");
  ok(await until(`document.querySelector("#mv-smp.open.phone") && FM1MoveUi.smpView.on`, 5000, "the phone's Sampler"), "Sampler from the slot menu: the full-screen sheet");
  await sleep(600);   // (it slides in: a tap before it is there pans the viewport)
  const phWide = () => js(`(() => { const v = document.getElementById("mv-smp"), b = v.getBoundingClientRect();
    const out = [...v.querySelectorAll("button, canvas, .mv-segs, .mv-bar, .mv-smp-tn b")].filter((e) => e.offsetParent && e.getBoundingClientRect().right > innerWidth + 1).length;
    return { w: b.width, x: b.left, sw: document.documentElement.scrollWidth, bw: v.querySelector(".mv-body").scrollWidth, cw: v.querySelector(".mv-body").clientWidth, out }; })()`);
  await click('#mv-smp .mv-tab[data-tab="0"]');
  await until(`document.getElementById("mv-smp-rec")`, 3000, "Record");
  await sleep(500);
  let pw = await phWide();
  ok(pw.w >= 389 && pw.x <= 1 && pw.sw <= 390 && pw.bw <= pw.cw + 1 && !pw.out, `Record on the phone: the whole width (${Math.round(pw.w)} px), no sideways scroll, nothing past the edge (${pw.out})`);
  await shot(join(OUT, "sampler-phone-record.png"));
  await click('#mv-smp .mv-tab[data-tab="1"]');
  await until(`document.querySelector("#mv-smp .mv-smp-take canvas[data-ok]")`, 6000, "the phone's takes");
  await click("#mv-smp .mv-smp-take .mv-smp-tools");
  await until(`document.querySelector("#mv-smp .mv-smp-tools-p canvas[data-ok]")`, 5000, "the phone's Tools");
  await sleep(500);
  pw = await phWide();
  ok(pw.sw <= 390 && pw.bw <= pw.cw + 1 && !pw.out, `Takes and Tools on the phone: no sideways scroll, nothing past the edge (${pw.out})`);
  await shot(join(OUT, "sampler-phone-takes.png"));
  await click('#mv-smp .mv-tab[data-tab="2"]');
  await until(`document.querySelectorAll("#mv-smp .mv-kit-pad").length === 16 && document.getElementById("mv-kit-panel")`, 5000, "the phone's kit");
  await sleep(500);
  pw = await phWide();
  ok(pw.sw <= 390 && pw.bw <= pw.cw + 1 && !pw.out, `Kit on the phone: the pads and the chosen pad's settings, no sideways scroll, nothing past the edge (${pw.out})`);
  await shot(join(OUT, "sampler-phone-kit.png"));
  await click("#mv-smp .mv-close");
  ok(await until(`!document.querySelector("#mv-smp.open")`, 3000, "close"), "its close button goes back to the faceplate");
}

// ---- a Schwung instrument in a slot (js/moveinst.js and the rest of the page; docs/design/INSTRUMENTS-SPEC.md): our
// own test modules, loaded as the Move would (--test-api: /api/load takes their ids; the page has no picker of them)
const MARK = { id: "sw-testmark", name: "<b>Mark</b><img src=x onerror=__mark=1>", version: `<i>9</i>&amp;"` };
async function instChecks() {
  mkdirSync(OUT, { recursive: true });
  const slotId = async (s) => { const j = await api("info").catch(() => null), x = j && j.slots && j.slots[s]; return x ? x.id : null; };   // (now: the status is up to a second old)
  const active = async () => { const j = await api("info").catch(() => null); return j ? j.active : -1; };
  const post = (p, body) => fetch(API + p, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body || {}) });
  const load = async (slot, what) => { await post("load", { slot, id: what }); return untilApi(async () => (await slotId(slot)) === what, 25000); };
  const play = async (slot) => { await edit(16, slot, 0); return untilApi(async () => (await active()) === slot, 5000); };
  const midi = (b0, b1, b2) => post("test/midi", { track: 0, b0, b1, b2 });
  const poke = (off, val) => post("test/poke", { slot: 0, off, val });
  const val = async (k) => +String((await status()).ival0 || "").split(" ")[k];
  const storeNow = () => api("store").catch(() => null);
  const down = (code, k, vk) => cdp("Input.dispatchKeyEvent", { type: "keyDown", code, key: k, windowsVirtualKeyCode: vk });
  const up = (code, k, vk) => cdp("Input.dispatchKeyEvent", { type: "keyUp", code, key: k, windowsVirtualKeyCode: vk });
  const text = (sel) => js(`(document.querySelector(${JSON.stringify(sel)}) || {}).textContent`);
  // what the page sends for the panel (KEY LEAN BTN ENC MASTER: 1..5) and for an editor (32), from here on
  const wires = () => js(`(() => { if (window.__sent) return true; window.__sent = []; const f = WebSocket.prototype.send;
    WebSocket.prototype.send = function (d) { const b = d instanceof Uint8Array ? d : new Uint8Array(0); if (b.length && (b[0] <= 5 || b[0] === 32)) __sent.push([...b.subarray(0, 8)].join(" ")); return f.apply(this, arguments); };
    return true; })()`);
  const sent = () => js(`__sent.splice(0)`);
  // what the page shows: the note in the faceplate's place (null: none), what is drawn, the header, slot s's chip
  const look = (s = 0) => js(`(() => { const vis = (e) => !!e && e.getClientRects().length > 0, n = document.getElementById("mv-inst"), chip = document.querySelector('.mv-chip[data-slot="${s}"]'),
      mini = chip.querySelector(".mv-mini-w"), cv = mini.querySelector("canvas"), px = cv.getContext("2d").getImageData(0, 0, 48, 48).data;
    return { note: vis(n) ? n.innerText.split("\\n").map((t) => t.trim()).filter(Boolean).join("|") : null, left: n.querySelector(".mv-inst-n").textContent,
      panel: vis(document.getElementById("device")), scr: vis(document.getElementById("screen")), title: document.title,
      name: document.getElementById("fw-name").textContent, ver: document.getElementById("fw-ver").textContent,
      src: vis(document.getElementById("fw-src")), ed: vis(document.getElementById("ed-btn")),
      chip: chip.querySelector(".mv-nm").textContent + " " + chip.querySelector(".mv-vr").textContent, empty: chip.classList.contains("empty"),
      mini: vis(cv), wave: vis(mini.querySelector(".mv-wave")), px: px.some((v) => v), sw: document.documentElement.scrollWidth - innerWidth }; })()`);
  const shows = (name) => until(`FM1MoveUi.inst.now && FM1MoveUi.inst.now.name === ${JSON.stringify(name)} && [...document.querySelectorAll(".mv-chip.on .mv-nm, #mv-slotbtn .mv-sb-n")].some((e) => e.textContent === ${JSON.stringify(name)})`, 8000, name);
  const felucca = () => until(`FM1Site.current().info && FM1Site.current().info.id === "felucca" && document.getElementById("device").getClientRects().length`, 15000, "Felucca");
  // (the States panel draws itself again as the Move changes: a button drawn again under the press gets no click. Only
  // then is it pressed again, so nothing is done twice)
  const tap = async (sel) => {
    const q = JSON.stringify(sel);
    for (let n = 0; n < 4; n++) {
      if (!(await until(`document.querySelector(${q}) && !document.querySelector(${q}).disabled`, 5000, sel))) return false;
      await sleep(350);
      await js(`(() => { window.__hit = false; document.addEventListener("click", (e) => { if (e.target.closest(${q})) window.__hit = true; }, { capture: true, once: true }); return true; })()`);
      await click(sel);
      if (await until(`window.__hit`, 500, `a click on ${sel}`)) return true;
    }
    return false;
  };
  const pick = async (file) => {
    const o = await cdp("Runtime.evaluate", { expression: `document.querySelector("#mv-sv input[type=file]")` });
    await cdp("DOM.setFileInputFiles", { files: [file], objectId: o.result.result.objectId });
  };
  const said = () => text("#mv-sv .mv-fs-foot [role=status]");
  const noMarkup = () => js(`typeof window.__mark === "undefined" && !document.querySelector('img[src="x"]')`);

  // (the desktop, Felucca in slot 1 and playing, slots 2 and 3 empty, project 20 new and open)
  await cdp("Emulation.setTouchEmulationEnabled", { enabled: false });
  await cdp("Emulation.setDeviceMetricsOverride", { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
  await cdp("Page.setInterceptFileChooserDialog", { enabled: true });
  await cdp("Page.reload", { ignoreCache: false });
  await until(`window.FM1MoveUi && FM1MoveUi.store.mix && document.getElementById("mv-chips").offsetParent`, 20000, "the desktop page");
  await post("store", { op: "project-new", k: 19 });
  await untilApi(async () => { const j = await storeNow(); return j.open === 19 && !j.loading; }, 8000);
  await sleep(1000);   // (a new project: its slots empty)
  for (const s of [1, 2]) if (await slotId(s)) { await edit(17, s, 0); await untilApi(async () => !(await slotId(s)), 8000); }
  if ((await slotId(0)) !== "felucca") await load(0, "felucca");
  await play(0);
  ok(await felucca(), "an instrument: first Felucca plays in slot 1, its panel drawn");
  await until(`document.querySelector('.mv-chip[data-slot="0"] canvas').getContext("2d").getImageData(0, 0, 48, 48).data.some((v) => v)`, 5000, "its small screen");
  await wires();
  // (a key and a latch held as it goes: nothing of them stays)
  await js(`(document.activeElement && document.activeElement.blur(), true)`);
  await down("KeyS", "s", 83);
  await js(`(FM1MoveUi.o.controls.holdKey(20, 8, true), true)`);
  await sleep(200);
  const fs0 = await sent();
  ok(fs0.some((x) => x.startsWith("1 ")), `the control: with Felucca a key of the page is sent (${fs0.join(", ")})`);

  // ---- loaded over Felucca
  ok(await load(0, "sw-testsine"), "Sine Test (our test instrument) loaded into slot 1 in its place");
  await shows("Sine Test");
  await sleep(600);
  let v = await look();
  ok(/^Sine Test\|schwung instrument 1\.2\.3\|Play it on the Move$/i.test(v.note || ""), `in the faceplate's place: "${v.note}"`);
  ok(!v.panel && !v.scr, "no FM-1 panel, no screen");
  await js(`(document.getElementById("screen-wrap").hidden = false, true)`);
  v = await look();
  ok(!v.scr, "none in the screen view either");
  await js(`(document.getElementById("screen-wrap").hidden = true, true)`);
  ok(v.name === "Sine Test" && v.ver === "1.2.3" && v.title === "Sine Test · RemoteFM1 on Move" && v.chip === "Sine Test 1.2.3", `its name and version in the header and its chip ("${v.title}", "${v.chip}")`);
  ok(!v.mini && v.wave && !v.px, `its chip: a wave, no small screen, Felucca's picture forgotten (screen ${v.mini}, wave ${v.wave}, pixels ${v.px})`);
  ok(!v.src && !v.ed, "no Source, no Editor: those were Felucca's");
  ok(v.sw <= 0, "no sideways scroll");
  const held0 = await js(`FM1MoveUi.o.controls.keySrc.some((x) => x)`);
  await up("KeyS", "s", 83);
  ok(!held0, "the key and the latch held over the change are let go");
  await sent();

  // ---- nothing of an FM-1 goes to it
  const m0 = (await status()).master;
  for (const [c, k, vk] of [["KeyD", "d", 68], ["KeyV", "v", 86], ["PageDown", "PageDown", 34], ["ArrowUp", "ArrowUp", 38]]) {
    await down(c, k, vk);
    if (c === "KeyD" || c === "KeyV") ok(!(await js(`FM1MoveUi.o.controls.keySrc.some((x) => x) || FM1MoveUi.o.controls.btnSrc.some((x) => x)`)), `${c} down: the panel holds nothing`);
    await up(c, k, vk);
  }
  await js(`(() => { const c = FM1MoveUi.o.controls, p = FM1MoveUi.o.player; c.holdKey(3, 1, true); c.holdBtn(2, 1, true); c.turn(1, 2); c.setMaster(100); p.midi(Uint8Array.of(0xF0, 0x7D, 0xF7));
    c.holdKey(3, 1, false); c.holdBtn(2, 1, false); c.setMaster(768); return true; })()`);
  await sleep(300);
  const s1 = await sent();
  ok(!s1.length && (await status()).master === m0, `the keys, and the panel itself asked (a key, a button, a knob, MASTER, an editor's SysEx): nothing sent (${s1.join(", ") || "none"}), the Move's volume as it was`);

  // ---- heard, its meter; the settings; every theme
  await midi(144, 69, 100);
  const bar = await until(`parseFloat(document.querySelector(".mv-inst-meter i").style.width) > 5 && FM1MoveUi.store.meters[0] > 10`, 4000, "its meter");
  ok(bar, `a note played on it: its meter moves (${await js(`document.querySelector(".mv-inst-meter i").style.width`)})`);
  await shot(join(OUT, "page-inst.png"));
  await js(`(FM1MoveUi.o.sheet.open(), true)`);
  await until(`document.querySelector(".sheet.open .fw-card b")`, 3000, "the sheet");
  const sh = await js(`({ heads: [...document.querySelectorAll(".sheet h3.heading")].map((e) => e.firstChild.textContent).join(","), top: document.querySelector(".sheet .fw-top").textContent,
    meta: document.querySelector(".sheet .fw-meta").textContent, all: document.querySelector(".sheet").innerText })`);
  ok(sh.top === "Sine Test1.2.3" && sh.meta === "Schwung instrument · on the Move" && /^Instrument,/.test(sh.heads) && !/Playing|View/.test(sh.heads) && /Runs on/.test(sh.all) && !/No firmware/.test(sh.all),
    `the settings: its name, version and kind, nothing of the panel's (${sh.top}; ${sh.heads})`);
  await sleep(400);
  await shot(join(OUT, "page-inst-settings.png"));
  await js(`(FM1MoveUi.o.sheet.close(), true)`);
  await until(`!document.querySelector(".sheet.open")`, 3000, "closed");
  const th = await js(`(() => { const a = FM1MoveUi.o.sheet.app, was = a.state.theme.name, out = {};
    const rgb = (c) => c.match(/[\\d.]+/g).slice(0, 3).map(Number), lum = (c) => { const [r, g, b] = c.map((x) => { x /= 255; return x <= .03928 ? x / 12.92 : ((x + .055) / 1.055) ** 2.4; }); return .2126 * r + .7152 * g + .0722 * b; };
    for (const t of ["Tangerine", "Midnight", "Mint", "Lilac", "Cream"]) { a.set("theme", t); const bg = rgb(getComputedStyle(document.getElementById("stage")).backgroundColor);
      out[t] = +Math.min(...[".mv-inst-n", ".mv-inst-k", ".mv-inst-t"].map((q) => { const s = getComputedStyle(document.querySelector(q)), o = +s.opacity, f = rgb(s.color).map((x, i) => x * o + bg[i] * (1 - o)), x = lum(f), y = lum(bg); return (Math.max(x, y) + .05) / (Math.min(x, y) + .05); })).toFixed(1); }
    a.set("theme", "Midnight"); return { out, was }; })()`);
  ok(Object.keys(th.out).length === 5 && Object.values(th.out).every((x) => x >= 4.5), `its words in the light and dark themes: contrast ${JSON.stringify(th.out)}`);
  await sleep(500);
  await shot(join(OUT, "page-inst-midnight.png"));
  await js(`(FM1MoveUi.o.sheet.app.set("theme", ${JSON.stringify(th.was)}), true)`);

  // ---- Mix & FX: its strip and its routing
  await edit(22, 3, 0);
  await key("KeyM", { alt: true, keyName: "µ", vk: 77 });
  await until(`document.querySelector("#mv-view.open") && document.querySelector('.mv-strip[data-slot="0"] .mv-fader-t')`, 5000, "the Mixer");
  await sleep(600);
  const strip = await js(`(() => { const e = document.querySelector('.mv-strip[data-slot="0"]'); return { t: e.querySelector(".mv-name").textContent, h: e.querySelector(".mv-h").textContent, scr: !!e.querySelector("canvas").getClientRects().length, wave: !!e.querySelector(".mv-wave").getClientRects().length, m: +e.querySelector("[data-meter]").dataset.v }; })()`);
  ok(strip.t === "Sine Test" && strip.h === "Slot 1 · playing" && !strip.scr && strip.wave && strip.m > 10, `the Mixer: its strip, its wave, its meter (${JSON.stringify(strip)})`);
  { const b = await box('.mv-strip[data-slot="0"] .mv-fader-t'); await drag(b.x + b.w / 2, b.y + b.h * 0.2, b.x + b.w / 2, b.y + b.h * 0.8); }
  ok(await untilApi(async () => { const l = (await mixNow()).slots[0].level; return l > 5 && l < 50; }, 4000), `its fader down: its level in the core (${(await mixNow()).slots[0].level})`);
  await sleep(900);
  const p0 = await js(`FM1MoveUi.store.meters[0]`);
  await edit(18, 0, 100);
  ok(await until(`document.querySelector('[data-ctl="level-0"]').dataset.v === "100" && FM1MoveUi.store.meters[0] > ${p0}`, 4000, "level 100"), `its level up on the Move: the fader and the meter follow (meter ${p0} -> ${await js(`FM1MoveUi.store.meters[0]`)})`);
  await shot(join(OUT, "page-inst-mixer.png"));
  await midi(128, 69, 0);
  await edit(22, 1 | 1 << 2, 0);
  await until(`document.querySelector('.mv-fwedit[data-slot="0"] .mv-st[data-track="9"]')`, 5000, "its routing");
  const f0 = (await mixNow()).slots[0].filt;
  await sleep(300);
  await click('.mv-fwedit[data-slot="0"] .mv-st[data-track="9"]');
  ok(await untilApi(async () => (await mixNow()).slots[0].filt === (f0 ^ 0x100), 4000), `its routing: track 9 toggled in the core (${f0.toString(16)} -> ${(await mixNow()).slots[0].filt.toString(16)})`);
  const fxText = await text(".mv-fxsetup");
  ok(/^Slot 1/.test(await text('.mv-fwedit[data-slot="0"] .mv-c')) && !/irmware(?! )|Firmware/.test(fxText), "FX setup: \"Slot 1\", no word that it is a firmware");
  await shot(join(OUT, "page-inst-fxsetup.png"));
  await edit(19, 0, 0xffff);
  await esc();
  await until(`!document.querySelector("#mv-view.open")`, 3000, "closed");

  // ---- States: save, load, reset, download, upload, delete
  const dl = join(tmp, "dl-inst"), dl2 = join(tmp, "dl-inst2");
  mkdirSync(dl, { recursive: true }); mkdirSync(dl2, { recursive: true });
  const zipIn = async (dir) => { let f = null; await untilApi(async () => { f = readdirSync(dir).find((x) => /\.zip$/.test(x)); return !!f; }, 8000); return f ? join(dir, f) : null; };
  await cdp("Browser.setDownloadBehavior", { behavior: "allow", downloadPath: dl, eventsEnabled: true });
  const pad = (k) => `#mv-sv .mv-sv-pad[data-k="${k}"]`, act = (a) => `#mv-sv .mv-sv-sel [data-act="${a}"]`, META = "#mv-sv .mv-sv-sel .meta";
  const used = async (k) => !!((await storeNow()).slots[0].used >>> k & 1), proj = async (k) => !!((await storeNow()).used >>> k & 1);
  const row = async (k) => { await tap(pad(k)); await until(`document.querySelector('#mv-sv .mv-sv-sel[data-k="${k}"]')`, 3000, `pad ${k + 1}'s row`); await sleep(400); };
  await poke(0, 100);
  ok(await untilApi(async () => (await val(0)) === 100, 4000), "its Level set to 100");
  await js(`(() => { const b = document.getElementById("mv-sv-body"); window.__body = []; new MutationObserver(() => __body.push(b.textContent)).observe(b, { childList: true }); return true; })()`);
  await click("#mv-statesbtn");
  await until(`!document.getElementById("mv-sv").hidden && document.querySelectorAll("#mv-sv .mv-sv-pad").length === 32`, 5000, "the States");
  ok(!(await js(`__body.some((t) => /Felucca/.test(t))`)), "States opens with nothing of Felucca, not even at first");
  const sl =await js(`(() => { const b = document.querySelector('#mv-sv .mv-sv-slot[data-slot="0"]'); return b.querySelector("b").textContent + " " + b.querySelector(".v").textContent; })()`);
  ok(sl === "Sine Test 1.2.3 · playing", `States: its slot, "${sl}"`);
  await row(2); await tap(act("save"));
  ok(await untilApi(() => used(2), 8000) && await until(`document.querySelector('${pad(2)}').classList.contains("full")`, 4000, "full"), "Save the sound into state 3");
  ok(await until(`/^Sine Test 1\\.2\\.3 · saved /.test((document.querySelector(${JSON.stringify(META)}) || {}).textContent)`, 5000, "its details")
    && !(await js(`/flash|working memory|firmware/i.test(document.getElementById("mv-sv").innerText)`)), `its row: "${await text(META)}"; no word of a firmware, a flash or working memory`);
  await poke(0, 20);
  await untilApi(async () => (await val(0)) === 20, 4000);
  await tap(act("load"));
  ok(await untilApi(async () => (await val(0)) === 100, 8000), "Load state 3: its Level is 100 again");
  await until(`!FM1MoveStore.busy`, 8000, "done");
  await row(0); await tap(act("reset"));
  const q1 = await text("#mv-sv .mv-sv-ask");
  ok(/Reset project 20's sound to default\? Sine Test restarts as first installed/.test(q1), `Reset to default asks first ("${q1}")`);
  await tap(act("yes"));
  ok(await untilApi(async () => { const x = await val(0); return x > 50 && x < 80; }, 8000), `reset: its Level is the module's own (${await val(0)})`);
  await until(`!FM1MoveStore.busy`, 8000, "done");
  await row(2); await tap(act("download"));
  const file = await zipIn(dl), inZip = file ? unzipStored(readFileSync(file)) : new Map();
  ok([...inZip].some(([n, b]) => n === "state-02.bin" && b.subarray(0, 8).toString() === "RFM1INST") && [...inZip].some(([n, b]) => n === "state-02.json" && /sw-testsine/.test(b.toString())),
    `Download: a file with its sound and whose it is (${[...inZip.keys()].join(", ")})`);
  await row(6); await tap(act("upload")); await pick(file || "none");
  ok(await untilApi(() => used(6), 8000), "Upload it as state 7");
  await until(`!FM1MoveStore.busy`, 8000, "done");
  await poke(0, 20); await untilApi(async () => (await val(0)) === 20, 4000);
  await row(6); await tap(act("load"));
  ok(await untilApi(async () => (await val(0)) === 100, 8000), "state 7 loaded: its Level is 100");
  await until(`!FM1MoveStore.busy`, 8000, "done");
  await row(2); await tap(act("delete")); await tap(act("yes"));
  ok(await untilApi(async () => !(await used(2)), 8000), "Delete state 3 (asked first)");
  await shot(join(OUT, "page-inst-states.png"));

  // ---- projects: what a slot holds is named, also when no slot holds it now; a project's copy brings it back
  await tap("#mv-sv-tab-projects");
  await until(`document.querySelector('${pad(19)}.cur')`, 4000, "Projects");
  await tap(pad(19));   // (the open one: saved)
  ok(await until(`/slots: 1 Sine Test$/.test((document.querySelector(${JSON.stringify(META)}) || {}).textContent)`, 8000, "its row"), `project 20 saved: "${await text(META)}"`);
  await until(`!FM1MoveStore.busy`, 8000, "done");
  await row(20); await tap(act("new"));
  await untilApi(async () => { const j = await storeNow(); return j.open === 20 && !j.loading; }, 8000);
  await load(0, "felucca");   // (project 21: Felucca)
  ok(await felucca(), "project 21, new: Felucca in its slot 1");
  await until(`!FM1MoveStore.busy && FM1MoveStore.data.slots[0] && FM1MoveStore.data.slots[0].id === "felucca"`, 8000, "done");
  await row(19);
  ok(await until(`/slots: 1 Sine Test$/.test(document.querySelector(${JSON.stringify(META)}).textContent)`, 5000, "project 20's row"), `project 20's row with no Sine Test loaded: "${await text(META)}"`);
  await tap("#mv-sv-tab-states"); await row(9);
  expect4xx.push("/api/store/put?kind=state&slot=0&k=9");
  await tap(act("upload")); await pick(file || "none");
  ok(await until(`/state of Sine Test 1\\.2\\.3, and slot 1 runs Felucca: a state loads only into what it was saved from/.test(document.querySelector("#mv-sv .mv-fs-foot [role=status]").textContent)`, 8000, "the refusal"),
    `its state into Felucca's slot: refused, "${await said()}"`);
  await tap("#mv-sv-tab-projects"); await row(19);
  await tap(act("dup")); await tap(pad(21));
  ok(await untilApi(() => proj(21), 8000), "Duplicate project 20 into 22");
  await until(`!FM1MoveStore.busy`, 8000, "done");
  await cdp("Browser.setDownloadBehavior", { behavior: "allow", downloadPath: dl2, eventsEnabled: true });
  await row(19); await tap(act("download"));
  const pf = await zipIn(dl2);
  ok(pf && [...unzipStored(readFileSync(pf))].some(([n, b]) => /\.fw1\.bin$/.test(n) && b.subarray(0, 8).toString() === "RFM1INST"), "Download project 20: its sound is in the file");
  await row(22); await tap(act("upload")); await pick(pf || "none");
  ok(await untilApi(() => proj(22), 8000), "Upload it as project 23");
  await until(`!FM1MoveStore.busy`, 8000, "done");
  await row(22); await tap(act("open"));
  ok(await untilApi(async () => (await slotId(0)) === "sw-testsine" && (await val(0)) === 100, 20000), `Open project 23: Sine Test, its Level ${await val(0)}`);
  await until(`!FM1MoveStore.busy`, 8000, "done");
  await shot(join(OUT, "page-inst-projects.png"));
  await js(`(FM1MoveStore.close(), true)`);
  await shows("Sine Test");
  await sleep(600);
  v = await look();
  ok(/^Sine Test/.test(v.note || "") && !v.panel && !v.mini && !v.px, "the page after the project: the instrument, nothing of Felucca");

  // ---- two slots with the same one; a reload
  await load(1, "sw-testsine"); await play(0);
  await until(`FM1MoveUi.inst.now && FM1MoveUi.inst.now.slot === 0`, 5000, "slot 1");
  await play(1);
  ok(await until(`FM1MoveUi.inst.now && FM1MoveUi.inst.now.slot === 1 && document.querySelector('.mv-chip.on[data-slot="1"]')`, 5000, "slot 2"), "the same instrument in two slots: the note is slot 2's when that one plays (its colour, its meter)");
  await cdp("Page.reload", { ignoreCache: false });
  ok(await until(`window.FM1MoveUi && FM1MoveUi.inst && FM1MoveUi.inst.now && FM1MoveUi.inst.now.slot === 1 && document.querySelector('.mv-chip.on[data-slot="1"] .mv-nm')`, 20000, "the reload"), "a reload while it plays: the note again");
  await sleep(1500);
  v = await look(1);
  ok(/^Sine Test/.test(v.note || "") && !v.panel && v.chip === "Sine Test 1.2.3" && (await slotId(1)) === "sw-testsine", `.. no panel, nothing loaded over it ("${v.title}")`);

  // ---- the Move changes the slot as the page opens: what the page read first says Felucca, an instrument plays by the
  // time it connects. Opening the page loads nothing: it shows what the Move has
  const old = await cdp("Page.addScriptToEvaluateOnNewDocument", { source: `(() => { const f = window.fetch; window.__loads = 0; window.__old = 0;
    window.fetch = async (u, o) => { if (String(u).endsWith("api/load")) __loads++;
      const r = await f(u, o); if (!String(u).endsWith("api/info") || __old) return r;
      __old++; const j = await r.json(); Object.assign(j.slots[j.active], { id: "felucca", name: "Felucca", inst: 0 });
      return new Response(JSON.stringify(j), { headers: { "Content-Type": "application/json" } }); }; })()` });
  await cdp("Page.reload", { ignoreCache: false });
  await until(`window.FM1MoveUi && FM1MoveUi.inst && FM1MoveUi.inst.now && document.querySelector('.mv-chip.on[data-slot="1"] .mv-nm')`, 20000, "the page on old news");
  await sleep(3000);
  v = await look(1);
  const race = await js(`({ old: window.__old, loads: window.__loads, status: document.getElementById("status").textContent })`);
  ok(race.old === 1 && race.loads === 0 && (await slotId(1)) === "sw-testsine" && /^Sine Test/.test(v.note || "") && !race.status,
    `opened on old news (Felucca, ${race.old}): nothing loaded over the instrument (${race.loads} loads, slot 2 ${await slotId(1)}), the page shows it ("${v.note}", status "${race.status}")`);
  await cdp("Page.removeScriptToEvaluateOnNewDocument", { identifier: old.result.identifier });
  await cdp("Page.reload", { ignoreCache: false });
  await until(`window.FM1MoveUi && FM1MoveUi.inst && FM1MoveUi.inst.now && document.querySelector('.mv-chip.on[data-slot="1"] .mv-nm')`, 20000, "the page again");

  // ---- a firmware in its place, from the page's own menu
  await wires();
  await click('.mv-chip[data-slot="1"] .mv-chev');
  await until(`document.querySelector('.mv-pop .mv-pop-item[data-id="felucca"]')`, 5000, "slot 2's menu");
  ok(!(await js(`[...document.querySelectorAll(".mv-pop .mv-pop-item[data-id]")].some((e) => /^sw-/.test(e.dataset.id))`)), "the page's menu: firmwares only");
  await click('.mv-pop .mv-pop-item[data-id="felucca"]');
  ok(await untilApi(async () => (await slotId(1)) === "felucca", 20000) && await felucca(), "Felucca from the menu in its place: its panel");
  await until(`!FM1MoveUi.inst.now && document.querySelector('.mv-chip[data-slot="1"] .mv-nm').textContent === "Felucca" && document.querySelector('.mv-chip[data-slot="1"] canvas').getContext("2d").getImageData(0, 0, 48, 48).data.some((x) => x)`, 6000, "its small screen");
  await sleep(1200);
  v = await look(1);
  const lit = await js(`FM1Site.screen().pixels.reduce((n, x) => n + (x ? 1 : 0), 0)`);
  ok(v.note === null && v.left === "" && v.panel && v.mini && !v.wave && v.px && v.title === "Felucca · RemoteFM1 on Move" && v.src && lit > 2000,
    `nothing of the instrument is left: the note gone, the panel, ${lit} pixels of its screen, its small screen, Source ("${v.title}")`);
  ok(!(await sent()).some((x) => x.startsWith("1 ")) && !(await js(`FM1MoveUi.o.controls.keySrc.some((x) => x)`)), "no key came with the change");
  await js(`(document.activeElement && document.activeElement.blur(), true)`);
  await down("KeyS", "s", 83);
  const heard = await untilApi(async () => (await status()).peak > 1000, 4000);
  await up("KeyS", "s", 83);
  const s2 = await sent();
  ok(heard && s2.some((x) => /^1 \d+ [1-9]/.test(x)), `its keys play it again (${s2.slice(0, 2).join(", ")})`);

  // ---- a module whose name, version and description are markup
  ok(await load(1, MARK.id), `a module named ${MARK.name} over it`);
  await shows(MARK.name);
  // (its version has a quote: the status and a saved sound's .json must still be JSON, and say it as it is)
  ok(await untilApi(async () => ((await status()) || {}).ver1 === MARK.version, 4000), "the status is JSON with its version in it");
  await post("store", { op: "state-save", slot: 1, k: 4, id: MARK.id });
  const mj = await (await fetch(`${API}fs/get?path=${encodeURIComponent(`states/${MARK.id}/state-04.json`)}`)).text();
  let mv = null;
  try { const o = JSON.parse(mj); mv = o.id === MARK.id ? o.version : null; } catch (_) { /* (not JSON) */ }
  ok(mv === MARK.version, `its saved sound's .json too (${mj.trim().slice(0, 90)})`);
  await sleep(800);
  const where = { note: await text(".mv-inst-n"), chip: await text('.mv-chip[data-slot="1"] .mv-nm'), header: await text("#fw-name") };
  v = await look(1);
  const kind = await text(".mv-inst-k");
  await js(`(FM1MoveUi.o.sheet.open(), true)`);
  await until(`document.querySelector(".sheet.open .fw-top b")`, 3000, "the sheet");
  where.settings = await text(".sheet .fw-top b");
  await js(`(FM1MoveUi.o.sheet.close(), true)`);
  await until(`!document.querySelector(".sheet.open")`, 3000, "closed");
  await edit(22, 3, 0);
  await key("KeyM", { alt: true, keyName: "µ", vk: 77 });
  await until(`document.querySelector("#mv-view.open") && document.querySelector('.mv-strip[data-slot="1"] .mv-name')`, 5000, "the Mixer");
  where.mixer = await text('.mv-strip[data-slot="1"] .mv-name');
  await sleep(500);
  const over = await js(`document.documentElement.scrollWidth - innerWidth`);
  await esc();
  await until(`!document.querySelector("#mv-view.open")`, 3000, "closed");
  await click("#mv-smpbtn");
  await until(`document.querySelector('#mv-smp.open .mv-tab[data-tab="0"]')`, 5000, "the Sampler");
  await sleep(500);   // (it slides in)
  await click('#mv-smp .mv-tab[data-tab="0"]');   // (Record: it opens on the tab it was left on)
  await until(`document.querySelector('#mv-smp.open [data-ctl="source"] [data-v="2"]')`, 5000, "Record");
  where.sampler = await text('#mv-smp [data-ctl="source"] [data-v="2"]');
  await esc();
  await until(`!document.querySelector("#mv-smp.open")`, 3000, "closed");
  await js(`(FM1MoveStore.open("states", 1), true)`);
  await until(`(document.querySelector('#mv-sv .mv-sv-slot[data-slot="1"] b') || {}).textContent === ${JSON.stringify(MARK.name)}`, 5000, "its slot");
  where.states = await text('#mv-sv .mv-sv-slot[data-slot="1"] b');
  await js(`(FM1MoveStore.show("projects"), true)`);
  await tap(pad(22));
  await until(`/ 2 /.test((document.querySelector(${JSON.stringify(META)}) || {}).textContent)`, 6000, "the project's row");
  where.project = (/, 2 (.*)$/.exec((await text(META)) || "") || [])[1];
  await until(`!FM1MoveStore.busy`, 8000, "done");
  await js(`(FM1MoveStore.close(), true)`);
  const wrong = Object.entries(where).filter(([, x]) => x !== MARK.name).map(([k, x]) => `${k}: ${x}`);
  ok(!wrong.length && kind === `Schwung instrument ${MARK.version}` && v.title === `${MARK.name} · RemoteFM1 on Move` && v.chip === `${MARK.name} ${MARK.version}`,
    `its name shown as it is written (${Object.keys(where).join(", ")}, the title), its version too${wrong.length ? `; NOT in ${wrong.join("; ")}` : ""}`);
  ok(await noMarkup(), "none of it became markup, none of it ran");
  ok(v.sw <= 0 && over <= 0, `its long name: no sideways scroll (${v.sw}, ${over})`);
  await shot(join(OUT, "page-inst-markup.png"));

  // ---- unloaded, and a firmware there again
  await click('.mv-chip[data-slot="1"] .mv-chev');
  await tap('.mv-pop [data-unload="1"]');
  ok(await untilApi(async () => !(await slotId(1)), 10000) && await until(`document.querySelector('.mv-chip[data-slot="1"].empty')`, 5000, "chip 2 empty"), "Unload slot 2 from its menu");
  await sleep(800);
  v = await look(1);
  ok(v.chip.trim() === "Load into 2" && !v.wave && !v.px && !JSON.stringify(v).includes("Mark"), `its chip empty, no wave, its name nowhere (${v.chip.trim()}, "${v.title}")`);
  const a1 = await active(), i1 = await slotId(a1);
  ok(i1 ? /^Sine Test/.test(v.note || "") && !v.panel : v.note === null && v.panel && v.title === "RemoteFM1 on Move", `slot ${a1 + 1} plays (${i1 || "empty"}) and that is what shows`);
  await play(0); await shows("Sine Test");
  await edit(17, 0, 0);
  await untilApi(async () => !(await slotId(0)), 8000);
  await until(`!FM1MoveUi.inst.now`, 5000, "unloaded");
  await sleep(600);
  v = await look();
  ok(v.note === null && v.left === "" && v.panel && v.empty && v.title === "RemoteFM1 on Move" && v.name === "" && v.ver === "", `the last one unloaded: no note, the plain panel ("${v.title}")`);
  await load(0, "felucca"); await play(0);
  ok(await felucca(), "Felucca loaded there: its panel");

  // ---- the phone
  await load(0, MARK.id); await load(1, "sw-testsine"); await play(1);
  await cdp("Emulation.setDeviceMetricsOverride", { width: 390, height: 844, deviceScaleFactor: 2, mobile: true });
  await cdp("Emulation.setTouchEmulationEnabled", { enabled: true, maxTouchPoints: 5 });
  await cdp("Page.reload", { ignoreCache: false });
  ok(await until(`window.FM1MoveUi && FM1MoveUi.inst && FM1MoveUi.inst.now && (document.querySelector("#mv-slotbtn .mv-sb-n") || {}).textContent === "Sine Test"`, 20000, "the phone page"), "the phone: the slot button names it");
  await sleep(1200);
  const geo = () => js(`(() => { const r = (q) => document.querySelector(q).getBoundingClientRect(), b = r("#mv-slotbtn"), art = r(".mv-inst-art"), t = r(".mv-inst-t"), n = r(".mv-inst-n"), e = document.querySelector("#mv-slotbtn .mv-mini-w"), ne = document.querySelector(".mv-inst-n");
    return { sw: document.documentElement.scrollWidth, panel: !!document.getElementById("device").getClientRects().length, clear: art.top >= b.bottom, inside: t.bottom <= innerHeight && n.left >= 0 && n.right <= innerWidth,
      mini: !!e.querySelector("canvas").getClientRects().length, wave: !!e.querySelector(".mv-wave").getClientRects().length, cut: ne.scrollHeight > ne.clientHeight + 2 }; })()`);
  const fits = (g) => g.sw <= 390 && !g.panel && g.clear && g.inside && !g.mini && g.wave && !g.cut;
  let g = await geo();
  ok(fits(g), `the note fits, a wave on the button (${JSON.stringify(g)})`);
  await shot(join(OUT, "page-inst-phone.png"));
  await click("#mv-slotbtn");
  ok(await until(`document.querySelectorAll(".mv-ipmenu .mv-iprow").length === 3 && document.querySelector('.mv-ipmenu .mv-iprow[data-slot="0"] b').textContent === ${JSON.stringify(MARK.name)} && document.querySelector('.mv-ipmenu .mv-iprow[data-slot="1"] .mv-wave').getClientRects().length`, 4000, "the slot menu"),
    "the slot menu: both, each with its wave");
  await sleep(400);
  const mw = await js(`document.documentElement.scrollWidth`);
  await shot(join(OUT, "page-inst-phone-menu.png"));
  await click('.mv-ipmenu .mv-iprow[data-slot="0"]');
  await shows(MARK.name);
  await sleep(600);
  g = await geo();
  ok(mw <= 390 && fits(g), `the long name fits the phone too (${JSON.stringify(g)})`);
  await shot(join(OUT, "page-inst-phone-long.png"));
  for (const [b, sel, name] of [["mv-ip-mix", "#mv-view.open .mv-ph-strip", "Mixer"], ["mv-ip-states", "#mv-sv .mv-sv-pad", "States"]]) {
    await click("#mv-slotbtn");
    await until(`document.getElementById("${b}")`, 3000, "the menu");
    await sleep(300);
    await click(`#${b}`);
    const there = await until(`document.querySelector("${sel}") && document.querySelector("${sel}").getClientRects().length`, 5000, sel);
    await sleep(700);
    const w = await js(`document.documentElement.scrollWidth`);
    ok(there && w <= 390, `the phone's ${name} with it: no sideways scroll (${w})`);
    await shot(join(OUT, `page-inst-phone-${name.toLowerCase()}.png`));
    if (name === "Mixer") await click(".mv-close"); else await js(`(FM1MoveStore.close(), true)`);
    await sleep(500);
  }
  ok(await noMarkup(), "the phone: none of it became markup");
  await load(0, "felucca"); await play(0);
  ok(await felucca() && await until(`!FM1MoveUi.inst.now && !document.body.classList.contains("mv-inst") && document.querySelector("#mv-slotbtn .mv-sb-n").textContent === "Felucca"`, 8000, "Felucca on the phone"), "Felucca there again: the phone's panel");
}


console.log(`page_e2e (${BASE}, container ${cid.slice(0, 12)})${ONLY ? `, only: ${ONLY}` : ""}`);
try {
  ok(await untilApi(async () => !!(await slotId(0)), 20000), "the host runs on the simulator (its status answers)");
  // the files the page asks for, by URL: their HTTP status
  chrome = spawn(CHROMIUM, ["--headless=new", "--use-mock-keychain", "--password-store=basic", "--disable-gpu",
    "--no-sandbox", "--no-first-run", `--user-data-dir=${profile}`, "--hide-scrollbars", "--window-size=1280,800",
    "--mute-audio", `--host-resolver-rules=MAP ${HOSTNAME} 127.0.0.1`, `--remote-debugging-port=${DEBUG}`, "about:blank"], { stdio: "ignore" });
  let targets;
  for (let i = 0; i < 50 && !targets; i++) { await sleep(200); try { targets = await (await fetch(`http://127.0.0.1:${DEBUG}/json/list`)).json(); } catch {} }
  ws = new WebSocket(targets.find((t) => t.type === "page").webSocketDebuggerUrl);
  await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
  const exceptions = [], consoleErrors = [], responses = new Map(), failed = [];
  ws.onmessage = (m) => {
    const d = JSON.parse(m.data);
    if (d.id && waiting.has(d.id)) { waiting.get(d.id)(d); waiting.delete(d.id); }
    if (d.method === "Runtime.exceptionThrown") exceptions.push(JSON.stringify(d.params.exceptionDetails).slice(0, 300));
    if (d.method === "Runtime.consoleAPICalled" && d.params.type === "error") consoleErrors.push(d.params.args.map((a) => a.value ?? a.description).join(" ").slice(0, 300));
    if (d.method === "Log.entryAdded" && d.params.entry.level === "error") consoleErrors.push(`${d.params.entry.text} ${d.params.entry.url || ""}`.slice(0, 300));
    if (d.method === "Network.responseReceived") responses.set(d.params.response.url, d.params.response.status);
    if (d.method === "Network.loadingFailed" && !d.params.canceled) failed.push(d.params.errorText);
    if (d.method === "Fetch.requestPaused") {
      const u = d.params.request.url, f = FIX[u];
      fetched.push(u);
      const headers = [{ name: "Content-Type", value: f ? f[0] : "text/plain" }, { name: "Access-Control-Allow-Origin", value: "*" }];
      cdp("Fetch.fulfillRequest", { requestId: d.params.requestId, responseCode: f ? 200 : 404, responseHeaders: headers,
        body: Buffer.from(f ? f[1] : "not here").toString("base64") });
    }
  };
  // remotefm1.com (its catalog's editor fields, its managers index, a hosted copy) and an author's editor site, served
  // by the test (no network needed): Felucca's editor is a fixture that asks the firmware for INFO and, once the reply
  // comes, sends PING (so the reply reached the editor inside its sandbox)
  const EDITOR = `<!doctype html><html><head><meta charset="utf-8"><title>Felucca editor (test fixture)</title>%SHIM%</head><body>
<p id="s">waiting</p><script>
navigator.requestMIDIAccess({ sysex: true }).then((a) => {
  const out = [...a.outputs.values()][0], inp = [...a.inputs.values()][0];
  inp.onmidimessage = (e) => { const d = e.data; if (d[0] === 0xF0 && d[1] === 0x7D && d[4] === 1) { document.getElementById("s").textContent = "INFO " + d.length; out.send([0xF0, 0x7D, 0x46, 0x4C, 0x18, 0xF7]); } };
  out.send([0xF0, 0x7D, 0x46, 0x4C, 0x01, 0xF7]);
});
</script></body></html>`;
  const FIX = {
    "https://remotefm1.com/catalog.json": ["application/json", JSON.stringify({ firmwares: [
      { id: "felucca", editor: "https://editor.test/felucca/", port: "Felucca", repo: "hugelton/Felucca" },
      { id: "choralroot", editor: "https://quixotic7.example/manager.html" }] })],
    "https://remotefm1.com/managers/index.json": ["application/json", JSON.stringify({ ports: { felucca: "Felucca" }, managers: [
      { id: "felucca", title: "Felucca editor", firmwares: ["felucca"], path: "felucca/", author: "Leo Kuroshita", license: "GPL-3.0-only",
        source: "https://github.com/hugelton/Felucca", upstream: "https://editor.test/felucca/" }] })],
    "https://editor.test/felucca/": ["text/html; charset=utf-8", EDITOR.replace("%SHIM%", "")],
    // (a hosted copy carries its own shim's tag, which must not load in the sandbox: it is dropped)
    "https://remotefm1.com/managers/felucca/": ["text/html; charset=utf-8", EDITOR.replace("%SHIM%", `<script src="../fm1-shim.js" data-manager="felucca"></script>`)],
  };
  // RemoteFM1FW's catalog (the browser's thumbnails): an image for AMB-1 only (an SVG stands in for its PNG)
  const RFW = "https://raw.githubusercontent.com/Quixotic7/RemoteFM1FW/main/catalog/";
  FIX[RFW + "catalog.json"] = ["application/json", JSON.stringify({ schema: 1, firmwares: { amb: { image: "images/amb.svg", category: "Synth" } } })];
  FIX[RFW + "images/amb.svg"] = ["image/svg+xml", `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#2a6fdb"/><stop offset="1" stop-color="#f2b134"/></linearGradient></defs><rect width="64" height="64" fill="url(#g)"/><circle cx="22" cy="26" r="9" fill="#fff" opacity=".8"/><circle cx="42" cy="38" r="13" fill="#fff" opacity=".45"/></svg>`];
  const fetched = [];
  await cdp("Fetch.enable", { patterns: [{ urlPattern: "https://remotefm1.com/*" }, { urlPattern: "https://editor.test/*" },
    ...(LIVE_IMAGES ? [] : [{ urlPattern: "https://raw.githubusercontent.com/*" }])] });
  await cdp("Runtime.enable"); await cdp("Page.enable"); await cdp("Network.enable"); await cdp("Log.enable");
  await cdp("Emulation.setDeviceMetricsOverride", { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
  // what the page asks the browser for (none of it may be used on the Move: no secure context, no audio here)
  await cdp("Page.addScriptToEvaluateOnNewDocument", { source: `(() => {
    const asked = window.__asked = [];
    const wrap = (o, k, name) => { try { if (o && typeof o[k] === "function") { const f = o[k]; o[k] = function (...a) { asked.push(name); return f.apply(this, a); }; } } catch (_) {} };
    wrap(navigator, "requestMIDIAccess", "requestMIDIAccess");
    if (navigator.usb) { wrap(navigator.usb, "requestDevice", "usb.requestDevice"); wrap(navigator.usb, "getDevices", "usb.getDevices"); }
    if (navigator.mediaDevices) wrap(navigator.mediaDevices, "getUserMedia", "getUserMedia");
    for (const k of ["AudioContext", "webkitAudioContext"]) if (window[k]) { const C = window[k]; window[k] = function (...a) { asked.push(k); return new C(...a); }; window[k].prototype = C.prototype; }
    if (window.showDirectoryPicker) wrap(window, "showDirectoryPicker", "showDirectoryPicker");
  })();` });
  await cdp("Page.navigate", { url: BASE });
  ok(await until(`window.FM1Site && FM1Site.current().info && FM1Site.current().info.id === "felucca" && FM1Device.L`, 30000, "the page"),
    "the page loads, its engine is the Move: Felucca's info over /ws");
  await sleep(1500);
  const page = await js(`({ secure: isSecureContext, href: location.href, host: document.documentElement.dataset.host,
    meta: document.querySelector('meta[name="fm1-host"]').content, title: document.title,
    name: document.getElementById("fw-name").textContent, ver: document.getElementById("fw-ver").textContent,
    hidden: ["install-link", "vst-link", "ios-link", "android-link", "fm1-btn", "rec", "fw-btn"].filter((i) => { const e = document.getElementById(i); return e && e.offsetParent === null; }).length,
    shown: ["mv-chips", "fw-src", "site-src", "menu-btn", "mv-mixbtn"].filter((i) => { const e = document.getElementById(i); return e && e.offsetParent !== null; }).length,
    start: document.getElementById("start").hidden, asked: window.__asked.slice(),
    plate: (() => { const c = document.getElementById("device"); return [c.width, c.height]; })(),
    lit: (() => { const p = FM1Site.screen().pixels; let n = 0; for (const v of p) if (v) n++; return n; })(),
    seq: FM1Site.screen().seq, fonts: [...document.fonts].filter((f) => f.status === "loaded").map((f) => f.family) })`);
  ok(page.href === BASE && page.secure === false, `plain http on ${HOSTNAME}: not a secure context, no https redirect (${page.href})`);
  ok(page.host === "move" && page.meta === "move", "the host flag: move (index.html's meta, <html data-host>)");
  ok(page.name === "Felucca" && page.ver === "1.8.2" && /RemoteFM1 on Move/.test(page.title), `the header names what the Move runs: ${page.name} ${page.ver} (${page.title})`);
  ok(page.hidden === 7 && page.shown === 5, `the header: slot chips, Source, Site source, settings, Mix & FX shown; the firmware picker, Install, app links, FM-1, recorder hidden (${page.shown}/5, ${page.hidden}/7)`);
  ok(page.start === true, "no Play overlay (no audio to start in the browser)");
  ok(page.asked.length === 0, `nothing asked of the browser: no AudioContext, Web MIDI, WebUSB, microphone, folder (${page.asked.join(", ") || "none"})`);
  ok(page.plate[0] > 1000 && page.lit > 2000 && page.seq > 0, `the panel drawn (${page.plate.join(" x ")}), the Move's screen live on it (${page.lit} pixels lit, frame ${page.seq})`);
  ok(["Chakra Petch", "DM Sans"].every((f) => page.fonts.includes(f)), `the site's fonts loaded (${[...new Set(page.fonts)].join(", ")})`);

  // ---- Listen here (js/movelisten.js, src/listen.c): on this plain http page (no AudioWorklet: the ScriptProcessor, as
  // Safari on the Move's page), a click on the header's headphones: the stream plays (samples with sound reach the
  // player, no gap), the Move silent; a second click: off, the Move's sound back
  {
    await moveCmd("note 84 110", "note 88 110");
    await click("#mv-lisbtn");
    const on = await until(`window.FM1Listen && FM1Listen.state === "on" && FM1Listen.stats && FM1Listen.stats.playing && FM1Listen.stats.nonzero > 44100`, 10000, "Listen playing");
    const L = await js(`JSON.parse(JSON.stringify(FM1Listen))`), a = await api("listen");
    ok(on && L.path === "scriptprocessor" && L.gaps === 0 && L.stats.under === 0 && a.muted === 1 && a.out_peak === 0 && a.tap_peak > 1000,
      `Listen: on (${L.path}, ${L.rate} Hz), ${L.stats.nonzero} samples with sound played, ${L.stats.ms} ms buffered, no gap or run dry; the Move silent (out_peak ${a.out_peak}, tap ${a.tap_peak})`);
    await click("#mv-lisbtn");
    ok(await untilApi(async () => { const b = await api("listen"); return b.listeners === 0 && b.muted === 0; }, 3000)
      && (await js(`FM1Listen.state`)) === "off", "Listen: off, the Move's sound back");
    await moveCmd("note 84 0", "note 88 0");
  }

  if (ONLY === "help") {
    // ---- --only=help: the Help panel alone (desktop, then the phone)
    await helpChecks();
    await cdp("Emulation.setDeviceMetricsOverride", { width: 390, height: 844, deviceScaleFactor: 2, mobile: true });
    await cdp("Emulation.setTouchEmulationEnabled", { enabled: true, maxTouchPoints: 5 });
    await cdp("Page.reload", { ignoreCache: false });
    ok(await until(`window.FM1MoveUi && document.getElementById("mv-slotbtn").offsetParent && FM1Site.current().info`, 20000, "the phone page"), "the phone page");
    await helpPhone();
  } else if (ONLY === "inst") {
    await instChecks();
  } else if (ONLY === "sampler") {
    // ---- --only=sampler: the Sampler window alone (tests/sampler_suite.sh). ChoralRoot into slot 2 through the API
    // (as the slots section leaves it), slot 1 playing, then the window on the desktop and on the phone; no docs/ shots
    await fetch(API + "load", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ slot: 1, id: "choralroot" }) });
    ok(await untilApi(async () => (await slotId(1)) === "choralroot", 15000), "ChoralRoot loaded into slot 2 (the API)");
    if ((await active()) !== 0) { await edit(16, 0, 0); await untilApi(async () => (await active()) === 0, 5000); }
    await until(`document.getElementById("fw-name").textContent === "Felucca" && document.querySelector('.mv-chip[data-slot="1"]:not(.empty):not(.loading)')`, 10000, "Felucca playing, chip 2 loaded");
    await sampler(responses);
    await kitChecks();
    await cdp("Emulation.setDeviceMetricsOverride", { width: 390, height: 844, deviceScaleFactor: 2, mobile: true });
    await cdp("Emulation.setTouchEmulationEnabled", { enabled: true, maxTouchPoints: 5 });
    await cdp("Page.reload", { ignoreCache: false });
    ok(await until(`window.FM1MoveUi && document.getElementById("mv-slotbtn").offsetParent && FM1Site.current().info && document.querySelector("#mv-slotbtn canvas")`, 20000, "the phone page"),
      "the phone: the slot button in the header");
    await samplerPhone();
  } else {
  // ---- a click on a key of the drawn keybed: it sounds in the simulator
  await sleep(1200);
  const q = (await status()).peak;
  const at = await js(`(() => { const w = FM1Device.where(0, 12), r = document.getElementById("device").getBoundingClientRect(); return w && { x: r.left + w.x, y: r.top + w.y }; })()`);
  await mouse("mouseMoved", at.x, at.y); await mouse("mousePressed", at.x, at.y);
  const loud = await untilApi(async () => (await status()).peak > 1000, 3000);
  const p = (await status()).peak;
  await mouse("mouseReleased", at.x, at.y);
  ok(loud, `a click on key 12 of the page's keybed sounds on the Move (mix peak ${q} -> ${p})`);
  const ledsLit = await js(`(() => { let n = 0; for (const v of FM1Site.leds().levels) if (v) n++; return n; })()`);
  ok(ledsLit > 0, `the Move's FM-1 LEDs on the page (${ledsLit} lit)`);

  // ---- the slot chips: slot 1's menu lists the Move's firmwares; ChoralRoot into the active slot
  ok(await until(`document.querySelector('.mv-chip[data-slot="0"].on') && document.querySelectorAll('.mv-chip.empty').length === 2`, 5000, "the chips"),
    "the header's chips: slot 1 playing (Felucca), slots 2 and 3 empty");
  await click('.mv-chip[data-slot="0"] .mv-chev');
  await until(`document.querySelector(".mv-pop .mv-pop-item[data-id]")`, 5000, "slot 1's menu");
  const cards = await js(`[...document.querySelectorAll(".mv-pop .mv-pop-item[data-id]")].map((c) => c.dataset.id)`);
  ok(cards.join() === "choralroot,felucca", `a chip's menu lists the Move's firmwares: ${cards.join(", ")}`);
  const fileCard = await js(`!!document.querySelector(".sheet .card.file")`);
  ok(!fileCard, "no .rfm1 file opening in the browser");
  await click('.mv-pop .mv-pop-item[data-id="choralroot"]');
  ok(await untilApi(async () => (await slotId(0)) === "choralroot", 15000), `the pick loaded ChoralRoot into the Move's slot 1 (${await slotId(0)})`);
  ok(await until(`FM1Site.current().info && FM1Site.current().info.id === "choralroot" && document.body.classList.contains("skinned")`, 10000, "ChoralRoot's info and skin"),
    "the page shows ChoralRoot from the Move, with its skin (its .rfm1's rfm1.skin sections)");
  await sleep(1500);
  const cr = await js(`({ name: document.getElementById("fw-name").textContent, body: getComputedStyle(document.documentElement).getPropertyValue("--body").trim(),
    labels: FM1Site.current().info && FM1Site.current().info.buttonNames, seq: FM1Site.screen().seq,
    chip: document.querySelector('.mv-chip[data-slot="0"] .mv-nm').textContent })`);
  ok(cr.name === "ChoralRoot" && cr.chip === "ChoralRoot" && /201,\s*162,\s*107|#c9a26b/i.test(cr.body), `ChoralRoot in the header and its chip, the skin's colours on the page (--body ${cr.body})`);
  ok(Array.isArray(cr.labels) && cr.labels.length === 14, `its button names from the Move (${(cr.labels || []).join(" ")})`);
  await cdp("Page.captureScreenshot", { format: "png" }).then((r) => { writeFileSync(SHOT, Buffer.from(r.result.data, "base64")); console.log(`  shot  ${SHOT}`); });

  // ---- the Move switches by itself (as its projects view does; here the same load from outside the page): the page follows
  await fetch(API + "load", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ slot: 0, id: "felucca" }) });
  ok(await until(`document.getElementById("fw-name").textContent === "Felucca" && FM1Site.current().info && FM1Site.current().info.id === "felucca" && !document.body.classList.contains("skinned")`, 15000, "the follow"),
    "the Move loaded Felucca by itself: the page follows (its name, its info, ChoralRoot's skin gone)");
  // ---- the Editor (the firmware's own editor, as on remotefm1.com): the header's button (remotefm1.com's editor list,
  // read live); the author's page in the panel's sandbox, its SysEx to Felucca on the Move over /ws (op 32), Felucca's
  // reply back (op 5) into the editor, which answers it; then remotefm1.com's hosted copy ("Use hosted copy") the same
  ok(await until(`!document.getElementById("ed-btn").hidden && document.getElementById("ed-btn").offsetParent`, 10000, "the Editor button"),
    `the header's Editor button for Felucca (remotefm1.com's catalog and managers index: ${fetched.filter((u) => /catalog|index/.test(u)).length} fetched)`);
  const st0 = await status();
  await click("#ed-btn");
  const roundTrip = async (what) => {
    const got = await until(`(() => { const b = FM1Editor.bridge, i = b.stats.lastIn, o = b.stats.lastOut;
      return b.count >= 1 && o && o[0] === 0xF0 && o[1] === 0x7D && o[4] === 1 && o[o.length - 1] === 0xF7 && i && i[4] === 0x18; })()`, 15000, what);
    const r = await js(`(() => { const b = FM1Editor.bridge, o = b.stats.lastOut; return { n: o ? o.length : 0, v: o ? String.fromCharCode(...o.slice(5, 5 + Math.max(0, o.indexOf(0, 5) - 5))) : "",
      sub: document.getElementById("ed-sub").textContent, dot: document.getElementById("ed-dot").className }; })()`);
    return { got, ...r };
  };
  const live = await roundTrip("the live editor's round trip");
  await untilApi(async () => { const t = await status(); return t.pmidi_msgs >= st0.pmidi_msgs + 2 && t.midi_out_bytes > st0.midi_out_bytes; }, 3000);
  const st1 = await status();
  ok(live.got && st1.pmidi_msgs >= st0.pmidi_msgs + 2 && st1.midi_out_bytes > st0.midi_out_bytes,
    `the author's editor (editor.test, live in the sandbox): its INFO request reached Felucca on the Move, the reply (${live.n} bytes, "${live.v}") reached the editor, which answered (PING); ${st1.pmidi_msgs - st0.pmidi_msgs} messages in, ${st1.midi_out_bytes - st0.midi_out_bytes} bytes out (${live.sub})`);
  await shot(join(DOCS, "move-page-editor.png"));
  await js(`FM1Editor.bridge.stats.lastIn = FM1Editor.bridge.stats.lastOut = null`);
  ok(await until(`!document.getElementById("ed-mode").hidden && document.getElementById("ed-mode").textContent === "Use hosted copy"`, 5000, "Use hosted copy"), "the panel offers the hosted copy");
  await click("#ed-mode");
  const hosted = await roundTrip("the hosted copy's round trip");
  ok(hosted.got && fetched.includes("https://remotefm1.com/managers/felucca/") && !fetched.some((u) => /fm1-shim/.test(u) && /remotefm1\.com/.test(u)),
    `remotefm1.com's hosted copy in the same sandbox (its own shim's tag dropped): the same round trip (${hosted.n} bytes back; ${hosted.sub})`);
  await click("#ed-mode");   // (back to the live page, remembered per firmware otherwise)
  await click("#ed-close");
  ok(await until(`document.getElementById("ed-panel").hidden`, 3000, "the panel closed"), "the Editor panel closes");

  // ---- the slots: a load into an empty slot from its chip, the chips play a slot, they follow the Move's switch
  ok(await until(`document.querySelector('.mv-chip[data-slot="1"].empty')`, 3000, "slot 2 empty"), "slot 2's chip: empty, dashed (\"Load into 2\")");
  await click('.mv-chip[data-slot="1"] .mv-chip-main');
  await until(`document.querySelector('.mv-pop .mv-pop-item[data-id="choralroot"]')`, 5000, "slot 2's menu");
  const where = await js(`document.querySelector('.mv-pop .mv-pop-item[data-id="felucca"]').textContent`);
  ok(/on 1/.test(where), `the menu marks a firmware loaded on another slot (${where})`);
  await click('.mv-pop .mv-pop-item[data-id="choralroot"]');
  ok(await untilApi(async () => (await slotId(1)) === "choralroot" && (await active()) === 1, 15000), `ChoralRoot loaded into the empty slot 2 from its chip, and plays (active ${await active()})`);
  ok(await until(`document.querySelector('.mv-chip[data-slot="1"].on') && document.getElementById("fw-name").textContent === "ChoralRoot"`, 10000, "chip 2 on"),
    "chip 2 lit, the faceplate follows it (ChoralRoot)");
  await click('.mv-chip[data-slot="0"] .mv-chip-main');
  ok(await untilApi(async () => (await active()) === 0, 5000), `a tap on chip 1 plays slot 1 on the Move (active ${await active()})`);
  ok(await until(`document.querySelector('.mv-chip[data-slot="0"].on') && document.getElementById("fw-name").textContent === "Felucca"`, 10000, "chip 1 on"), "chip 1 lit, the faceplate shows Felucca");
  await edit(16, 1, 0);   // (the Move switches: its own track change, the same core path)
  ok(await until(`document.querySelector('.mv-chip[data-slot="1"].on') && !document.querySelector('.mv-chip[data-slot="0"].on') && document.getElementById("fw-name").textContent === "ChoralRoot"`, 10000, "the follow"),
    "the Move switched to slot 2 itself: the chips and the faceplate follow");
  await altDigit(1);
  ok(await untilApi(async () => (await active()) === 0, 5000), `⌥1 plays slot 1 (active ${await active()})`);
  await altDigit(2);
  ok(await untilApi(async () => (await active()) === 1, 5000), `⌥2 plays slot 2 (active ${await active()})`);
  await altDigit(1);
  await untilApi(async () => (await active()) === 0, 5000);
  await altDigit(3);
  ok(await until(`document.querySelector(".mv-pop .mv-pop-h") && /slot 3/.test(document.querySelector(".mv-pop .mv-pop-h").textContent)`, 3000, "slot 3's menu"), "⌥3 on the empty slot 3 opens its load menu");
  await sleep(300);
  await shot(join(DOCS, "move-page-slots.png"));
  await esc();
  ok(await until(`!document.querySelector(".mv-pop")`, 2000, "the menu closed"), "Esc closes the menu");
  // felucca into slot 3 too (it is "on 1"), then unloaded from slot 3's menu
  await click('.mv-chip[data-slot="2"] .mv-chip-main');
  await until(`document.querySelector('.mv-pop .mv-pop-item[data-id="felucca"]')`, 5000, "slot 3's menu");
  await click('.mv-pop .mv-pop-item[data-id="felucca"]');
  ok(await untilApi(async () => (await slotId(2)) === "felucca", 15000), `Felucca loaded into slot 3 as well (${await slotId(2)})`);
  await until(`document.querySelector('.mv-chip[data-slot="2"]:not(.empty):not(.loading)')`, 5000, "chip 3 loaded");
  await click('.mv-chip[data-slot="2"] .mv-chev');
  await until(`document.querySelector('.mv-pop [data-unload="2"]:not([disabled])')`, 5000, "Unload slot 3");
  await click('.mv-pop [data-unload="2"]');
  ok(await untilApi(async () => (await slotId(2)) === null, 10000), "Unload slot 3 from its menu: the Move's slot 3 is empty");
  ok(await until(`document.querySelector('.mv-chip[data-slot="2"].empty')`, 5000, "chip 3 empty"), "chip 3 dashed again");
  await altDigit(1);
  await untilApi(async () => (await active()) === 0, 5000);
  await until(`document.getElementById("fw-name").textContent === "Felucca"`, 5000, "Felucca");

  // ---- the firmware browser (js/movebrowse.js): the Move's catalog as tiles, the filters, a download that loads
  if (TC) {
    const cat = await api("catalog");
    const byId = Object.fromEntries((cat.firmwares || []).map((f) => [f.id, f]));
    // ChoralRoot: 0.43 is installed here (build/in, the bundle of 0.2.0); the test catalog is built from the site's
    // catalog of the day (0.42 once, 0.44 since 2026-11-22), so whether it offers an update follows the two versions:
    // the listed version is the newer of the two, and UPDATE shows only when the index's is the newer one
    const verNum = (v) => String(v || "").split(".").map((x) => parseInt(x, 10) || 0);
    const verCmp = (a, b) => { const x = verNum(a), y = verNum(b); for (let i = 0; i < Math.max(x.length, y.length); i++) { const d = (x[i] || 0) - (y[i] || 0); if (d) return d; } return 0; };
    const crHere = byId.choralroot && byId.choralroot.installed, crListed = byId.choralroot && byId.choralroot.version;
    const crUp = verCmp(crListed, crHere) > 0;
    ok(cat.firmwares.length === 5 && byId.ripple && byId.ripple.virtual && byId.amb && byId.amb.installed === "" && byId.amb.indexed && crHere === "0.43" && verCmp(crListed, crHere) >= 0
      && cat.firmwares.every((f) => f.thumb && f.thumb.length === 684) && Array.isArray(cat.favorites),
      `GET /api/catalog: the index's 5 (AMB-1 and the Fantasy CFWs not installed, ChoralRoot 0.43 here, listed as ${crListed}: ${crUp ? "an update" : "no update"}), each with its 64 x 64 thumbnail, the favourites (${cat.favorites.length}); ${cat.firmwares.length} firmwares`);
    await altDigit(3);
    ok(await until(`document.querySelector(".mv-pop .mv-pop-item[data-id='choralroot'] .mv-th img") && document.querySelector(".mv-pop [data-browse='2']")`, 5000, "the menu's thumbnails"),
      "slot 3's load menu: each row with its thumbnail, and Browse all");
    await click(".mv-pop [data-browse='2']");
    ok(await until(`!document.getElementById("mv-browse").hidden && document.querySelectorAll("#mv-browse .fb-tile").length === 5`, 5000, "the browser"),
      "Browse all: the firmware browser for slot 3, a tile per firmware of the Move's catalog (5)");
    ok(await until(`document.querySelectorAll("#mv-browse .fb-art img.in").length === 5`, 8000, "the thumbnails"), "every tile's thumbnail drawn");
    const th = await js(`(() => { const t = (id) => document.querySelector('#mv-browse .fb-tile[data-id="' + id + '"]'), im = (id) => t(id).querySelector(".fb-art img.in");
      return { amb: im("amb").src.slice(0, 90), ambRich: !im("amb").classList.contains("fb-bits"), bits: ["choralroot", "felucca"].every((id) => im(id).classList.contains("fb-bits") && im(id).naturalWidth === 64),
        px: getComputedStyle(im("felucca")).imageRendering, up: !!t("choralroot").querySelector(".fb-up"), get: !!t("amb").querySelector(".fb-get"),
        slot: document.querySelector("#mv-browse .mv-br-slot.on").dataset.slot, favOff: document.querySelector('#mv-browse .fb-chip[data-v="fav"]').disabled }; })()`);
    ok(th.ambRich && (LIVE_IMAGES || (/amb\.svg/.test(th.amb) && th.bits && /pixelated|crisp/.test(th.px))),
      `AMB-1: RemoteFM1FW's catalog image; ChoralRoot and Felucca: the Move's 1-bit thumbnails, 64 x 64, ${th.px}`);
    ok(th.up === crUp && th.get && th.slot === "2", `marks: ${crUp ? "UPDATE" : "no UPDATE"} on ChoralRoot (0.43 here, ${crListed} listed), a download arrow on AMB-1; the head says slot 3`);
    ok(th.favOff, "no favourites on the Move: the Favourites chip is off, All shows");
    const tiles = () => js(`[...document.querySelectorAll("#mv-browse .fb-tile")].map((t) => t.dataset.id).join(",")`);
    await click('#mv-browse .fb-chips[aria-label="Installed or not"] .fb-chip[data-v="out"]');
    ok((await tiles()).split(",").sort().join(",") === "amb,elasticat,ripple", "Not installed: AMB-1, Elasticat, Ripple");
    await click('#mv-browse .fb-chips[aria-label="Installed or not"] .fb-chip[data-v="in"]');
    const inst = await js(`({ ids: [...document.querySelectorAll("#mv-browse .fb-tile")].map((t) => t.dataset.id).sort().join(","), n: (document.querySelector('#mv-browse .fb-chip[data-v="in"] .fb-n') || {}).textContent || "" })`);
    ok(inst.ids === "choralroot,felucca" && /update/.test(inst.n) === crUp, `Installed: ChoralRoot and Felucca, ${crUp ? "one update" : "no update"}, "${inst.n}"`);
    await click('#mv-browse .fb-chips[aria-label="Installed or not"] .fb-chip[data-v="any"]');
    const catChip = await js(`[...document.querySelectorAll('#mv-browse .fb-chips[aria-label="Category"] .fb-chip')].map((c) => c.dataset.v).find((c) => c !== "All")`);
    await click(`#mv-browse .fb-chips[aria-label="Category"] .fb-chip[data-v="${catChip}"]`);
    const inCat = (await tiles()).split(",").filter(Boolean), wantCat = cat.firmwares.filter((f) => f.categories.includes(catChip)).map((f) => f.id);
    ok(inCat.length === wantCat.length && inCat.every((x) => wantCat.includes(x)) && await js(`document.querySelectorAll('#mv-browse .fb-chips[aria-label="Category"] .fb-chip.on').length === 1`),
      `one category at a time: ${catChip} (${inCat.join(", ")})`);
    await click('#mv-browse .fb-chips[aria-label="Category"] .fb-chip[data-v="All"]');
    await sleep(500);
    await shot(join(DOCS, "move-page-browser.png"));
    // a tap on AMB-1 (not installed): the Move downloads it, then it loads into slot 3
    await click('#mv-browse .fb-main[data-id="amb"]');
    const ring = await until(`document.querySelector('#mv-browse .fb-tile[data-id="amb"].busy .fb-ring') || document.getElementById("mv-browse").hidden`, 5000, "the download");
    ok(ring, "a tap on AMB-1: its tile shows the download's ring");
    ok(await untilApi(async () => { const st = await status(); return st && st.dl_ok > 0 && st.dl_id === "amb"; }, 60000), "the Move downloaded AMB-1 (its status: dl_ok)");
    ok(await untilApi(async () => (await slotId(2)) === "amb", 30000), `then it loads into slot 3 (${await slotId(2)})`);
    ok(await until(`document.getElementById("mv-browse").hidden && document.querySelector('.mv-chip[data-slot="2"]:not(.empty)') && /AMB/.test(document.querySelector('.mv-chip[data-slot="2"] .mv-nm').textContent)`, 10000, "chip 3"),
      "the browser closed; chip 3 names AMB-1");
    // (the version the test catalog lists, whatever the site has today: it is built from the site's own)
    const ambListed = cat.firmwares.find((f) => f.id === "amb").version, ambHere = (await api("catalog")).firmwares.find((f) => f.id === "amb").installed;
    ok(/^\d/.test(ambListed) && ambHere === ambListed, `the catalog says AMB-1 ${ambListed} is installed (${ambHere})`);
    // the settings sheet's Firmware page: the same browser, for the playing slot (here slot 3, AMB-1): a tap on Ripple
    // (not installed) downloads it and loads it there
    await altDigit(3);
    await untilApi(async () => (await active()) === 2, 5000);
    await js(`(FM1MoveUi.o.sheet.open("firmware"), true)`);
    ok(await until(`document.querySelector(".sheet.open") && document.querySelectorAll(".sheet .fb-tile").length === 5 && document.querySelectorAll(".sheet .fb-art img.in").length === 5`, 8000, "the sheet's browser"),
      "the settings sheet's Firmware page: the Move's whole catalog as tiles (5), every thumbnail drawn");
    const sh = await js(`(() => { const t = (id) => document.querySelector('.sheet .fb-tile[data-id="' + id + '"]');
      return { get: ["elasticat", "ripple"].every((id) => t(id).querySelector(".fb-get") && t(id).querySelector(".fb-art img.in")), up: !!t("choralroot").querySelector(".fb-up"),
        fan: ["elasticat", "ripple"].every((id) => t(id).querySelector(".fb-fan-tag")), cur: t("amb").classList.contains("current"),
        into: document.querySelector(".sheet .mv-sh-into").textContent, big: !!document.getElementById("mv-sh-big"),
        chips: [...document.querySelectorAll('.sheet .fb-chips[aria-label="Category"] .fb-chip')].map((c) => c.dataset.v) }; })()`);
    ok(sh.get && sh.fan, "the firmwares not installed (Elasticat, Ripple): their thumbnails, the download mark, FANTASY");
    ok(sh.up === crUp && sh.cur && /slot 3/.test(sh.into) && sh.big, `ChoralRoot: ${crUp ? "UPDATE" : "no UPDATE"} (0.43 here, ${crListed} listed); AMB-1 (playing in slot 3) outlined; "${sh.into}"; Bigger view`);
    ok(sh.chips.includes("Fantasy CFW"), "the Fantasy CFW filter");
    await sleep(500);   // (the sheet slides in)
    await click('.sheet .fb-chip[data-v="Fantasy CFW"]');
    ok((await js(`[...document.querySelectorAll(".sheet .fb-tile")].map((t) => t.dataset.id).sort().join(",")`)) === "elasticat,ripple", "Fantasy CFW: Elasticat and Ripple");
    await sleep(400);
    await shot(join(DOCS, "move-page-sheet-browser.png"));
    await click('.sheet .fb-main[data-id="ripple"]');
    ok(await until(`document.querySelector('.sheet .fb-tile[data-id="ripple"].busy .fb-ring') || !document.querySelector(".sheet.open")`, 5000, "the ring"),
      "a tap on Ripple: the download's ring on its tile");
    ok(await untilApi(async () => (await slotId(2)) === "ripple", 60000), `the Move downloads Ripple and loads it into slot 3, the playing one (${await slotId(2)})`);
    ok(await until(`!document.querySelector(".sheet.open")`, 5000, "the sheet closed"), "the sheet closes");
    await click('.sheet .fb-chip[data-v="All"]').catch(() => {});
    await js(`(() => { localStorage.removeItem("move.fwbrowser.sheet"); return true; })()`);

    // the whole Move catalog (dist/move-catalog, when built): the tiles drawn as they come into view, all once scrolled
    if (existsSync(BIG)) {
      const big = JSON.parse(readFileSync(BIG, "utf8")).firmwares;
      const here = new Set(["felucca", "choralroot", "amb"]);
      const rows = big.map((f) => ({ id: f.id, name: f.name, version: f.version, installed: here.has(f.id) ? (f.id === "choralroot" ? "0.40" : f.version) : "",
        description: f.description, categories: f.categories, virtual: !!f.virtual, indexed: true, thumb: f.thumb || "" }));
      await js(`(() => { const b = FM1MoveUi.browse; b.load = async () => b.cat; b.cat = { generated: "dist/move-catalog", from: 2, firmwares: ${JSON.stringify(rows)}, favorites: ${JSON.stringify(rows.slice(4, 9).map((r) => r.id))} };
        b.fb.filters.scope = "fav"; b.fb.filters.inst = "any"; b.fb.filters.cat = "All"; b.open(0); return true; })()`);
      ok(await until(`document.querySelectorAll("#mv-browse .fb-tile").length === 5`, 5000, "Favourites"), "with favourites (the Move's, five here): Favourites shows those five");
      await click('#mv-browse .fb-chip[data-v="all"]');
      const N = rows.length, withThumb = rows.filter((r) => r.thumb).length;
      ok(await until(`document.querySelectorAll("#mv-browse .fb-tile").length === ${N}`, 5000, "all"), `All: ${N} tiles (dist/move-catalog)`);
      await sleep(LIVE_IMAGES ? 3000 : 800);
      const first = await js(`document.querySelectorAll("#mv-browse .fb-art[data-painted]").length`);
      ok(first > 0 && first < N, `lazily: ${first} of ${N} thumbnails drawn before scrolling`);
      await shot(join(DOCS, "move-page-browser-all.png"));
      for (let y = 0; y < 30; y++) { await js(`(() => { const b = document.querySelector("#mv-browse .mv-br-body"); b.scrollTop += b.clientHeight * 0.8; return true; })()`); await sleep(120); }
      ok(await until(`document.querySelectorAll("#mv-browse .fb-art img.in").length >= ${withThumb}`, 15000, "every thumbnail"),
        `scrolled through: every one of the ${withThumb} thumbnails drawn (${await js(`document.querySelectorAll("#mv-browse .fb-art img.in").length`)})`);
      await js(`(() => { const b = FM1MoveUi.browse; delete b.load; b.fb.filters.scope = "all"; b.fb.keep(); b.close(); b.load(); return true; })()`);
    }
    if (await js(`!document.getElementById("mv-browse").hidden`)) {
      await esc();
      ok(await until(`document.getElementById("mv-browse").hidden`, 3000, "closed"), "Esc closes the browser");
    }
    // (back as it was: slot 3 empty, slot 1 playing)
    await edit(17, 2, 0);
    await untilApi(async () => (await slotId(2)) === null, 10000);
    await altDigit(1);
    await untilApi(async () => (await active()) === 0, 5000);
    await until(`document.getElementById("fw-name").textContent === "Felucca"`, 5000, "Felucca");
  }

  // ---- Mix & FX (rfm1cs 0.5.0): ⌥M; FX setup (one layer: the chain) and the Mixer follow the Move's and set it
  await edit(22, 3, 0);
  await key("KeyM", { alt: true, keyName: "µ", vk: 77 });
  ok(await until(`document.querySelector("#mv-view.open") && document.getElementById("mv-mixbtn").classList.contains("lit")`, 3000, "the view"), "⌥M opens the Mix & FX view");
  ok(await until(`document.querySelector('.mv-tab.on[data-tab="1"]') && document.querySelector('.mv-strip[data-slot="0"]')`, 5000, "Mixer"), "the tab follows the Move's FX setup: Mixer (T4)");
  await edit(22, 1 | 2 << 2, 0);   // (the Move: firmware 2 selected, column 3)
  ok(await until(`document.querySelector('.mv-tab.on[data-tab="0"]') && document.querySelector(".mv-chain") && document.querySelector('.mv-chfw.sel[data-slot="1"]') && document.querySelector('.mv-fwedit[data-slot="1"]')`, 5000, "FX setup"),
    "the Move selects firmware 2 in FX setup: the page shows the chain, firmware 2 selected (its filter and knobs)");
  ok(await js(`[...document.querySelectorAll(".mv-chaincol")].map((c) => c.querySelectorAll(".mv-card").length).join()`) === "3,3,3", "the chain: 3 MIDI FX, 3 firmwares, 3 audio FX (the Move's pad columns 1, 3, 5)");
  await click('.mv-fxslot[data-kind="1"][data-fxslot="0"]');
  ok(await untilApi(async () => { const m = await mixNow(); return m && m.page === 2 && m.focus === 0; }, 5000), `a tap on audio FX 1 selects it on the Move (page ${((await mixNow()) || {}).page}, slot ${((await mixNow()) || {}).focus})`);
  // Freeverb into audio FX 1 from the page's module list, a parameter dragged
  await until(`document.querySelector('.mv-modrow[data-mod="2"]')`, 5000, "the module list");
  await click('.mv-modrow[data-mod="2"]');
  ok(await untilApi(async () => { const m = await mixNow(); return m && m.afx[0].mod === 2 && m.afx[0].name === "Freeverb"; }, 8000), "Freeverb loaded into audio FX 1 from the page (the core's afx[0])");
  ok(await until(`document.querySelector('[data-ctl="p-1-0-0"]') && /Freeverb/.test(document.querySelector(".mv-modpick").textContent)`, 5000, "Freeverb's parameters"), "its page shows (Room Size, ...)");
  const room0 = (await mixNow()).afx[0].vals[0];
  { const b = await box('[data-ctl="p-1-0-0"] .mv-dk'); await drag(b.x + b.w / 2, b.y + b.h / 2, b.x + b.w / 2, b.y + b.h / 2 - 60); }
  ok(await untilApi(async () => (await mixNow()).afx[0].vals[0] > room0 + 20, 4000), `a dial drag sets Room Size in the core (${room0} -> ${(await mixNow()).afx[0].vals[0]})`);
  ok(await until(`/wet for a send/.test(document.querySelector(".mv-fxedit").textContent) && /%/.test(document.querySelector('[data-ctl="p-1-0-0"] .mv-val').textContent)`, 2000, "the hint"),
    `Wet has the amber hint (100 % wet for a send); values read as the Move shows them (${await js(`document.querySelector('[data-ctl="p-1-0-0"] .mv-val').textContent`)})`);
  await edit(21, 1 << 5 | 0 << 3 | 1, 99);   // (the Move's knob: Damping, the 0.4 op)
  ok(await until(`document.querySelector('[data-ctl="p-1-0-1"]').dataset.v === "99"`, 5000, "Damping 99"), `an edit on the Move (Damping 99) shows on the page (${await dv('[data-ctl="p-1-0-1"]')})`);
  // Page Test (a multi-level ui_hierarchy) into audio FX 2: its pages, an edit on page 2, the Move's page followed
  await click('.mv-fxslot[data-kind="1"][data-fxslot="1"]');
  await until(`document.querySelector('.mv-fxslot.sel[data-kind="1"][data-fxslot="1"]') && document.querySelector('.mv-modrow[data-mod="3"]')`, 5000, "audio FX 2");
  await click('.mv-modrow[data-mod="3"]');
  ok(await untilApi(async () => (await mixNow()).afx[1].mod === 3, 8000), "Page Test loaded into audio FX 2 from the page");
  ok(await until(`document.querySelectorAll(".mv-pager .mv-pg").length === 6 && document.querySelectorAll('.mv-knobs [data-knob]').length === 8 && document.querySelector('.mv-knobs [data-knob="2"].gap')`, 5000, "its pages"),
    `its 6 pages as tabs (${await js(`[...document.querySelectorAll(".mv-pager .mv-pg")].map((b) => b.textContent).join(", ")`)}), 8 knob cells, the gap at knob 3`);
  await click('.mv-pg[data-pg="1"]');
  ok(await until(`document.querySelector('.mv-pg.on[data-pg="1"]') && document.querySelector('[data-ctl="p-1-1-9"]')`, 3000, "page 2"), "a tap on \"Pages 2\": its knobs (Spare One, index 9)");
  ok(await untilApi(async () => (await mixNow()).afx[1].pg === 1, 3000), "the Move's knobs follow: audio FX 2 on page 2 in the core (FXPG)");
  const sp0 = (await mixNow()).afx[1].vals[9];
  { const b = await box('[data-ctl="p-1-1-9"] .mv-dk'); await drag(b.x + b.w / 2, b.y + b.h / 2, b.x + b.w / 2, b.y + b.h / 2 - 50); }
  ok(await untilApi(async () => (await mixNow()).afx[1].vals[9] > sp0 + 20, 4000), `an edit on page 2 reaches the core (FXPAR): Spare One ${sp0} -> ${(await mixNow()).afx[1].vals[9]}`);
  await edit(24, 4 + 1, 2);   // (the Move's jog: audio FX 2 on Advanced)
  ok(await until(`document.querySelector('.mv-pg.on[data-pg="2"]') && document.querySelector('[data-ctl="p-1-1-11"]')`, 5000, "Advanced"), "the Move turns to Advanced: the page follows (Delay Time, index 11)");
  await edit(23, 11, 1 << 9 | 1 << 7 | 100);
  ok(await until(`document.querySelector('[data-ctl="p-1-1-11"]').dataset.v === "100" && /1\\.57 s/.test(document.querySelector('[data-ctl="p-1-1-11"] .mv-val').textContent)`, 5000, "Delay Time 100"),
    `Delay Time 100 from outside shows on page 3 (${await js(`document.querySelector('[data-ctl="p-1-1-11"] .mv-val').textContent`)})`);
  await sleep(300);
  await js(`document.querySelector(".mv-body").scrollTop = 0`);
  await shot(join(DOCS, "move-page-fxpages.png"));
  // Mixer: a send dial, the level fader; the Move's edits show
  await click('.mv-tab[data-tab="1"]');
  ok(await untilApi(async () => ((await mixNow()) || {}).page === 3, 5000), "a tap on Mixer sets the Move's FX setup to its Mixer (page 3)");
  await until(`document.querySelector('[data-ctl="send-0-0"]:not(.off)')`, 5000, "the send to Freeverb");
  { const b = await box('[data-ctl="send-0-0"] .mv-dk'); await drag(b.x + b.w / 2, b.y + b.h / 2, b.x + b.w / 2, b.y + b.h / 2 - 50); }
  ok(await untilApi(async () => (await mixNow()).slots[0].sends[0] > 20, 4000), `a send dial drag: Felucca's send to Freeverb in the core (${(await mixNow()).slots[0].sends[0]})`);
  { const b = await box('.mv-strip[data-slot="0"] .mv-fader-t'); await drag(b.x + b.w / 2, b.y + b.h * 0.2, b.x + b.w / 2, b.y + b.h * 0.8); }
  const lv = (await mixNow()).slots[0].level;
  ok(lv > 5 && lv < 50, `the level fader dragged down: Felucca's level in the core ${lv}`);
  const knob = await js(`(() => { const t = document.querySelector('.mv-strip[data-slot="0"] .mv-fader-t'), f = t.querySelector("i").getBoundingClientRect(), r = t.getBoundingClientRect(); return !t.querySelector("b") && f.top >= r.top && f.bottom <= r.bottom && f.height > 0; })()`);
  ok(knob, "the level fader: no handle, its coloured fill inside the track");
  await edit(18, 0 * 8 + 0, 33); await edit(18, 1 * 8 + 2, 70); await edit(18, 1 * 8 + 1, 40);
  ok(await until(`document.querySelector('[data-ctl="level-0"]').dataset.v === "33" && document.querySelector('[data-ctl="send-1-0"]').dataset.v === "70" && document.querySelector('[data-ctl="pan-1"]').dataset.v === "40"`, 5000, "the Move's mix edits"),
    `edits on the Move show in the Mixer (level ${await dv('[data-ctl="level-0"]')}, send ${await dv('[data-ctl="send-1-0"]')}, pan ${await dv('[data-ctl="pan-1"]')})`);
  await edit(18, 0, 100); await edit(18, 2, 40);
  // (two of the faceplate's computer keys held: Felucca sounds, its send feeds Freeverb: the meters move)
  for (const [code, k, vk] of [["KeyS", "s", 83], ["KeyG", "g", 71]]) await cdp("Input.dispatchKeyEvent", { type: "keyDown", code, key: k, windowsVirtualKeyCode: vk });
  await sleep(900);
  const met = await js(`[...document.querySelectorAll(".mv-mixer [data-meter]")].map((m) => +m.dataset.v)`);
  ok(met[0] > 0 && met[met.length - 1] > 0, `the meters move: Felucca ${met[0]}, master ${met[met.length - 1]} (${met.join(" ")})`);
  await shot(join(DOCS, "move-page-mixfx.png"));
  for (const [code, k, vk] of [["KeyS", "s", 83], ["KeyG", "g", 71]]) await cdp("Input.dispatchKeyEvent", { type: "keyUp", code, key: k, windowsVirtualKeyCode: vk });
  // FX setup: a MIDI FX, a firmware's track filter, a MIDI FX's one track
  await click('.mv-tab[data-tab="0"]');
  await until(`document.querySelector('.mv-fxslot[data-kind="0"][data-fxslot="0"]')`, 5000, "the chain");
  await click('.mv-fxslot[data-kind="0"][data-fxslot="0"]');
  await until(`document.querySelector('.mv-fxslot.sel[data-kind="0"][data-fxslot="0"]') && document.querySelector('.mv-modrow[data-mod="0"]')`, 5000, "the MIDI FX modules");
  await click('.mv-modrow[data-mod="0"]');
  ok(await untilApi(async () => (await mixNow()).mfx[0].mod === 0, 5000), "the Arpeggiator into MIDI FX 1 from the page");
  // (the page's own copy of the mix catches up before the next click: its rebuild would swallow a click in flight)
  await until(`document.querySelector('.mv-modrow[data-mod="0"].on')`, 5000, "the page shows the Arpeggiator");
  await click('.mv-picker .mv-st[data-track="7"]');
  ok(await untilApi(async () => (await mixNow()).mfx[0].filt === 64, 4000), `the Arpeggiator acts on track 7 only (${(await mixNow()).mfx[0].filt})`);
  await click('.mv-chfw[data-slot="1"]');
  await until(`document.querySelector('.mv-fwedit[data-slot="1"] .mv-st[data-track="9"]')`, 5000, "firmware 2's filter");
  const filt0 = (await mixNow()).slots[1].filt;
  await click('.mv-fwedit[data-slot="1"] .mv-st[data-track="9"]');
  ok(await untilApi(async () => (await mixNow()).slots[1].filt === (filt0 ^ 0x100), 4000), `a routing cell: track 9 toggled in ChoralRoot's filter (${filt0.toString(16)} -> ${(await mixNow()).slots[1].filt.toString(16)})`);
  await edit(22, 1 | 1 << 2, 0);   // (the Move: firmware 1 selected)
  await edit(19, 0, 0x00ff);
  ok(await until(`document.querySelector('.mv-fwedit[data-slot="0"] .mv-st[data-track="8"].on') && !document.querySelector('.mv-fwedit[data-slot="0"] .mv-st[data-track="9"].on')`, 5000, "Felucca 1-8"),
    "the Move selects firmware 1 and sets its filter (tracks 1-8): the page shows it");
  // Esc: a latch first, then the view
  await esc();
  ok(await until(`!document.querySelector("#mv-view.open")`, 3000, "Esc"), "Esc goes back to the faceplate");
  {
    const w = await js(`(() => { const w = FM1Device.where(0, 3), r = document.getElementById("device").getBoundingClientRect(); return w && { x: r.left + w.x, y: r.top + w.y }; })()`);
    await cdp("Input.dispatchMouseEvent", { type: "mousePressed", x: w.x, y: w.y, button: "left", buttons: 1, clickCount: 1, modifiers: 8 });
    await cdp("Input.dispatchMouseEvent", { type: "mouseReleased", x: w.x, y: w.y, button: "left", buttons: 0, clickCount: 1, modifiers: 8 });
  }
  await key("KeyM", { alt: true, keyName: "µ", vk: 77 });
  const latched = await js(`FM1MoveUi.o.controls.anyLatched()`);
  await esc();
  const after = await js(`({ open: !!document.querySelector("#mv-view.open"), latched: FM1MoveUi.o.controls.anyLatched() })`);
  ok(latched && after.open && !after.latched, `with a key latched, Esc lets it go and the view stays (latched ${latched} -> ${after.latched}, open ${after.open})`);
  await esc();
  ok(await until(`!document.querySelector("#mv-view.open")`, 3000, "Esc again"), "...and the next Esc goes back to the faceplate");

  // ---- Files (js/movefiles.js, js/movefs.js: the RemoteFM1 folder on the Move): the settings sheet's Files section
  // (Add samples one click away, the exports), the file browser from the header (breadcrumbs, sizes and dates, a new
  // folder, files dropped on it, rename, delete, read-only folders), the exports as real downloads
  {
    const wav = join(tmp, "page kick.wav"), frames = 4410, d = frames * 4, b = Buffer.alloc(44 + d);
    b.write("RIFF", 0); b.writeUInt32LE(36 + d, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20);
    b.writeUInt16LE(2, 22); b.writeUInt32LE(44100, 24); b.writeUInt32LE(176400, 28); b.writeUInt16LE(4, 32); b.writeUInt16LE(16, 34);
    b.write("data", 36); b.writeUInt32LE(d, 40);
    for (let i = 0; i < frames * 2; i++) b.writeInt16LE(Math.round(8000 * Math.sin(i / 20)), 44 + 2 * i);
    writeFileSync(wav, b);
    const fsList = async (p) => api(`fs/list?path=${encodeURIComponent(p)}`).catch(() => null);
    const onMove = async (p, name) => { const j = await fsList(p); return j && j.entries && j.entries.find((f) => f.name === name); };
    await js(`FM1MoveUi.o.sheet.open()`);
    ok(await until(`[...document.querySelectorAll(".sheet h3.heading")].some((e) => e.textContent === "Files") && document.querySelector(".sheet .mv-add-samples") && document.querySelector(".sheet .mv-exp-proj") && document.querySelector(".sheet .mv-exp-states")`, 5000, "the sheet's Files"),
      "the settings sheet's Files section: Add samples, Browse files, Export all projects, Export states (in place of Audio files)");
    const inp = await cdp("Runtime.evaluate", { expression: `document.querySelector(".mv-files input[type=file]")` });
    await cdp("DOM.setFileInputFiles", { files: [wav], objectId: inp.result.result.objectId });
    ok(await untilApi(async () => { const f = await onMove("audio", "page kick.wav"); return f && f.size === b.length; }, 10000),
      `Add samples: page kick.wav (${b.length} bytes) uploaded into the Move's audio/ in one click`);
    await js(`FM1MoveUi.o.sheet.close()`);
    // the header's Files button: the browser at the folder's root
    await click("#mv-filesbtn");
    ok(await until(`!document.getElementById("mv-fs").hidden && document.querySelectorAll("#mv-fs .mv-fs-row").length >= 6`, 5000, "the Files view"),
      "the header's Files button opens the file browser: the RemoteFM1 folder's root");
    const root = await js(`({ names: [...document.querySelectorAll("#mv-fs .mv-fs-row")].map((r) => r.dataset.name), ro: !document.querySelector("#mv-fs .mv-fs-ro").hidden,
      up: document.querySelector("#mv-fs .mv-fs-up").disabled })`);
    ok(["audio", "code", "data", "firmwares", "move", "states"].every((n) => root.names.includes(n)) && root.ro && root.up,
      `its root: ${root.names.join(", ")}; read-only there (the note, no upload)`);
    await click('#mv-fs .mv-fs-row[data-name="audio"] .nm');
    ok(await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="page kick.wav"]') && document.querySelector("#mv-fs .mv-fs-crumbs").textContent.includes("audio")`, 5000, "audio/"),
      "a folder opens: audio/ in the breadcrumbs, the sample listed");
    const row = await js(`(() => { const r = document.querySelector('#mv-fs .mv-fs-row[data-name="page kick.wav"]'); return { sz: r.querySelector(".sz").textContent, dt: r.querySelector(".dt").textContent }; })()`);
    ok(/KB$/.test(row.sz) && /\d/.test(row.dt), `its size and date (${row.sz}, ${row.dt})`);
    // the sampler's takes: audio/rec, a link to the sample library, a folder here (its own rename and delete off)
    const rec = await js(`(() => { const r = document.querySelector('#mv-fs .mv-fs-row[data-name="rec"]'); if (!r) return null;
      const b = r.querySelectorAll(".acts button"); return { dir: r.querySelector(".sz").textContent, ren: b[1].disabled, del: b[2].disabled, why: b[2].title }; })()`);
    ok(rec && rec.dir === "folder" && rec.ren && rec.del && /takes/.test(rec.why), `audio/rec, the takes' link: a folder, its rename and delete off ("${rec && rec.why}")`);
    await click('#mv-fs .mv-fs-row[data-name="rec"] .nm');
    await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="2026-11-24"]')`, 5000, "audio/rec/2026-11-24");
    await click('#mv-fs .mv-fs-row[data-name="2026-11-24"] .nm');
    const TAKE = "1124-153000 Felucca 120bpm 1b.wav";
    ok(await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="${TAKE}"]')`, 5000, "the take"), `into audio/rec/2026-11-24/: the take listed (${TAKE})`);
    const tk = await js(`(async () => { const r = document.querySelector('#mv-fs .mv-fs-row[data-name="${TAKE}"]'), b = r.querySelectorAll(".acts button");
      const x = await fetch("api/fs/get?path=" + encodeURIComponent("audio/rec/2026-11-24/${TAKE}")); const a = new Uint8Array(await x.arrayBuffer());
      return { st: x.status, n: a.length, riff: String.fromCharCode(...a.subarray(0, 4)), ren: b[1].disabled, del: b[2].disabled }; })()`);
    const ent = await onMove("audio/rec/2026-11-24", TAKE);
    ok(tk.st === 200 && tk.riff === "RIFF" && ent && tk.n === ent.size && !tk.ren && !tk.del,
      `the take downloads through the link (${tk.n} bytes, RIFF), its rename and delete on`);
    await click('#mv-fs .mv-fs-crumbs button:nth-of-type(2)');
    await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="page kick.wav"]')`, 5000, "back to audio/");
    // a new folder (its name asked), a file dropped into it, renamed, deleted; the folder deleted with what is in it
    await js(`window.prompt = () => "Kits"; window.confirm = () => true`);
    await click("#mv-fs .mv-fs-new");
    ok(await untilApi(async () => { const f = await onMove("audio", "Kits"); return f && f.dir; }, 5000), "New folder: audio/Kits on the Move");
    await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="Kits"]')`, 5000, "Kits listed");
    await click('#mv-fs .mv-fs-row[data-name="Kits"] .nm');
    await until(`document.querySelector("#mv-fs .mv-fs-crumbs").textContent.includes("Kits")`, 5000, "into Kits");
    await js(`(() => { const dt = new DataTransfer(); dt.items.add(new File([new Uint8Array(${JSON.stringify([...b.subarray(0, 2000)])})], "snare one.wav", { type: "audio/wav" }));
      const el = document.getElementById("mv-fs"); el.dispatchEvent(new DragEvent("dragenter", { dataTransfer: dt, bubbles: true }));
      el.dispatchEvent(new DragEvent("drop", { dataTransfer: dt, bubbles: true, cancelable: true })); })()`);
    ok(await untilApi(async () => { const f = await onMove("audio/Kits", "snare one.wav"); return f && f.size === 2000; }, 8000) &&
      await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="snare one.wav"]')`, 5000, "the dropped file"),
      "a file dropped on the browser lands in the folder shown (audio/Kits/snare one.wav)");
    // a folder dropped (its entries, as the browser gives them: a folder in it, a hidden file left out) lands as folders
    await js(`(() => { const bytes = new Uint8Array(${JSON.stringify([...b.subarray(0, 1500)])});
      const file = (name) => ({ name, isFile: true, isDirectory: false, file: (ok) => ok(new File([bytes], name, { type: "audio/wav" })) });
      const dir = (name, kids) => ({ name, isFile: false, isDirectory: true, createReader: () => { let done = false; return { readEntries: (ok) => { ok(done ? [] : kids); done = true; } }; } });
      const tree = dir("Pack", [file("hat.wav"), file(".DS_Store"), dir("Toms", [file("tom 1.wav"), file("tom 2.wav")])]);
      const ev = new Event("drop", { bubbles: true, cancelable: true });
      Object.defineProperty(ev, "dataTransfer", { value: { types: ["Files"], files: [], items: [{ kind: "file", webkitGetAsEntry: () => tree }] } });
      document.getElementById("mv-fs").dispatchEvent(ev); })()`);
    ok(await untilApi(async () => { const t = await onMove("audio/Kits/Pack/Toms", "tom 2.wav"); return t && t.size === 1500; }, 10000) &&
      (await onMove("audio/Kits/Pack", "hat.wav"))?.size === 1500 && (await onMove("audio/Kits/Pack/Toms", "tom 1.wav"))?.size === 1500 &&
      !(await onMove("audio/Kits/Pack", ".DS_Store")) && await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="Pack"]')`, 5000, "Pack listed"),
      "a folder dropped on the browser: audio/Kits/Pack/hat.wav and Pack/Toms/tom 1.wav, tom 2.wav on the Move, .DS_Store left out");
    await shot(join(DOCS, "move-page-files.png"));
    await js(`window.prompt = () => "snare 2.wav"`);
    await js(`document.querySelector('#mv-fs .mv-fs-row[data-name="snare one.wav"] button[aria-label^="Rename"]').click()`);
    ok(await untilApi(async () => !!(await onMove("audio/Kits", "snare 2.wav")) && !(await onMove("audio/Kits", "snare one.wav")), 5000), "Rename: snare one.wav -> snare 2.wav on the Move");
    await js(`document.querySelectorAll('#mv-fs .mv-fs-crumbs button')[1].click()`);   // (audio/)
    await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="Kits"]')`, 5000, "back in audio/");
    await js(`document.querySelector('#mv-fs .mv-fs-row[data-name="Kits"] button[aria-label^="Delete"]').click()`);
    ok(await untilApi(async () => !(await onMove("audio", "Kits")), 5000) && await until(`!document.querySelector('#mv-fs .mv-fs-row[data-name="Kits"]')`, 5000, "Kits gone"),
      "Delete a folder with a file in it: asked twice, then deleted with what is in it");
    await js(`document.querySelector('#mv-fs .mv-fs-row[data-name="page kick.wav"] button[aria-label^="Delete"]').click()`);
    ok(await untilApi(async () => !(await onMove("audio", "page kick.wav")), 5000), "Delete a file: page kick.wav gone from the Move");
    // read-only: firmwares/ (its note, no upload, no rename or delete)
    await until(`!document.querySelector('#mv-fs .mv-fs-row[data-name="page kick.wav"]')`, 5000, "the list again");
    await js(`document.querySelector('#mv-fs .mv-fs-crumbs button').click()`);   // (the breadcrumbs' first: the root)
    await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="firmwares"]')`, 5000, "the root");
    await click('#mv-fs .mv-fs-row[data-name="firmwares"] .nm');
    await until(`document.querySelector('#mv-fs .mv-fs-row[data-name="felucca-1.8.2.rfm1m"]')`, 5000, "firmwares/");
    const fwv = await js(`({ note: document.querySelector("#mv-fs .mv-fs-ro").textContent, up: document.querySelector("#mv-fs .mv-fs-up").disabled,
      del: document.querySelector('#mv-fs .mv-fs-row[data-name="felucca-1.8.2.rfm1m"] button[aria-label^="Delete"]').disabled })`);
    ok(fwv.up && fwv.del && /signed catalog/.test(fwv.note), `firmwares/ read-only on the page: "${fwv.note.slice(0, 80)}..."`);
    // the exports: real downloads (Export states, Export all projects)
    const dl = join(tmp, "dl");
    await cdp("Browser.setDownloadBehavior", { behavior: "allow", downloadPath: dl, eventsEnabled: true });
    await click("#mv-fs .mv-fs-exp-states");
    await click("#mv-fs .mv-fs-exp-proj");
    const got = await untilApi(async () => { try { const f = readdirSync(dl); return f.includes("states.zip") && f.includes("projects.zip"); } catch { return false; } }, 10000);
    const zhead = got ? readFileSync(join(dl, "states.zip")).subarray(0, 4).toString("latin1") : "";
    ok(got && zhead === "PK\x03\x04", `Export states and Export all projects: states.zip and projects.zip downloaded (${got ? readdirSync(dl).join(", ") : "none"})`);
    await key("Escape", { keyName: "Escape", vk: 27 });
    ok(await until(`document.getElementById("mv-fs").hidden`, 3000, "Esc"), "Esc closes the file browser");
  }

  // ---- the Sampler window (js/movesmp.js over src/web.c /api/smp, /api/takes and the ops SMP_SET / SMP_PRESS)
  await sampler(responses);
  await kitChecks();   // (its Kit tab, rfm1cs stage 3c)

  // ---- States and projects (js/movestore.js over the host's /api/store: the Move's own, done as its pads do them)
  await storeChecks();

  // ---- the Help panel (js/movehelp.js)
  await helpChecks();

  // ---- the phone (390 x 844): the slot button, its menu, the Mix & FX sheet
  await edit(22, 3, 0);
  await cdp("Emulation.setDeviceMetricsOverride", { width: 390, height: 844, deviceScaleFactor: 2, mobile: true });
  await cdp("Emulation.setTouchEmulationEnabled", { enabled: true, maxTouchPoints: 5 });
  await cdp("Page.reload", { ignoreCache: false });
  ok(await until(`window.FM1MoveUi && document.getElementById("mv-slotbtn").offsetParent && FM1Site.current().info && FM1Site.current().info.id === "felucca" && document.querySelector("#mv-slotbtn canvas")`, 20000, "the phone page"),
    "the phone: the slot button in the header (the playing slot's screen and name)");
  const sb = await js(`(() => { const b = document.getElementById("mv-slotbtn").getBoundingClientRect(), g = document.querySelector("#corner .grab-bar, #corner"), n = document.querySelector("#mv-slotbtn .mv-sb-n");
    const gb = document.getElementById("corner").getBoundingClientRect();
    return { chips: !!document.getElementById("mv-chips").offsetParent, left: b.left, right: b.right, w: b.width, dots: !!document.querySelector("#mv-slotbtn .mv-dot"),
      handle: gb.left + gb.width / 2 - 20, ell: getComputedStyle(n).textOverflow }; })()`);
  ok(!sb.chips && sb.left < 30 && sb.w <= 150 && !sb.dots && sb.right < sb.handle && sb.ell === "ellipsis",
    `no chips on the phone; the slot button top left, ${Math.round(sb.w)} px (at most 150), no dots, ellipsis, clear of the centre handle (${Math.round(sb.right)} < ${Math.round(sb.handle)})`);
  const plate = await js(`(() => { const L = FM1Device.L, oct = L.btns.find((b) => b.b === 13 || b.b === 12), fx = L.btns.find((b) => b.b === 0);
    return { fx: fx.font, oct: oct.font, film: !!L.film, kind: FM1Device.kind }; })()`);
  ok(plate.kind === "phonePortrait" && Math.abs(plate.fx - 13) < 1.5 && Math.abs(plate.oct - 15) < 1.5 && !plate.film,
    `the phone faceplate as iOS draws it: legends ${plate.fx.toFixed(1)} px, OCT ${plate.oct.toFixed(1)} px, no red protector tab by KN1 (${plate.kind})`);
  await sleep(1500);
  await click("#mv-slotbtn");
  ok(await until(`document.querySelectorAll(".mv-ipmenu .mv-iprow").length === 3 && document.querySelector(".mv-ipmenu .mv-iprow.on") && document.querySelector(".mv-ipmenu .mv-iprow.empty")`, 3000, "the slot menu"),
    "a tap drops the slot menu: three rows (the playing one ringed, the empty one \"Load into slot 3\")");
  await sleep(400);
  const rowH = await js(`document.querySelector(".mv-ipmenu .mv-iprow").getBoundingClientRect().height`);
  ok(rowH >= 64, `the slot rows are 64 px tall (${rowH})`);
  await shot(join(DOCS, "move-page-phone.png"));
  await click('.mv-ipmenu .mv-iprow[data-slot="1"]');
  ok(await untilApi(async () => (await active()) === 1, 5000), `a row plays its slot (active ${await active()})`);
  await click("#mv-slotbtn");
  await until(`document.getElementById("mv-ip-mix")`, 3000, "the menu again");
  await click("#mv-ip-mix");
  ok(await until(`document.querySelector("#mv-view.open.phone") && document.querySelector(".mv-ph-strip") && document.querySelector('.mv-tab.on[data-tab="1"]')`, 5000, "the phone sheet"), "Mix & FX from the slot menu: the full-screen sheet, Mixer");
  await sleep(600);
  await shot(join(DOCS, "move-page-phone-mixfx.png"));
  await click('.mv-tab[data-tab="0"]');
  await until(`document.querySelector('.mv-fxslot[data-kind="1"][data-fxslot="1"]')`, 5000, "the phone's chain");
  await click('.mv-fxslot[data-kind="1"][data-fxslot="1"]');
  ok(await until(`document.querySelectorAll(".mv-pager .mv-pg").length === 6 && document.querySelector('.mv-knobs.ph [data-knob="0"] .mv-bar')`, 5000, "the phone's pages"),
    "the phone: FX setup's chain, Page Test's pages as tabs, its knobs as bar sliders");
  await sleep(500);
  await shot(join(DOCS, "move-page-phone-fxpages.png"));
  await click('.mv-tab[data-tab="1"]');
  await until(`document.querySelector('.mv-ph-strip[data-slot="1"] [data-ctl="level-1"]')`, 5000, "the phone's Mixer");
  { const b = await box('.mv-ph-strip[data-slot="1"] [data-ctl="level-1"]'); await drag(b.x + b.w * 0.5, b.y + b.h / 2, b.x + b.w * 0.25, b.y + b.h / 2); }
  await untilApi(async () => { const v = (await mixNow()).slots[1].level; return v > 20 && v < 45; }, 2000);   // (the drag's last edits land)
  const lv1 = (await mixNow()).slots[1].level;
  ok(lv1 > 20 && lv1 < 45, `the phone's Level bar dragged: ChoralRoot's level in the core ${lv1}`);
  await edit(18, 1 * 8, 100);
  await click(".mv-close");
  ok(await until(`!document.querySelector("#mv-view.open")`, 3000, "close"), "the sheet's close button goes back to the faceplate");

  // ---- the Sampler on the phone: from the slot menu, the full-screen sheet, no sideways scroll (Record, Takes, Tools)
  await samplerPhone();

  // ---- the Help panel on the phone: a bottom sheet
  await helpPhone();

  // ---- States and projects on the phone: from the slot menu, the whole screen
  await click("#mv-slotbtn");
  await until(`document.getElementById("mv-ip-states")`, 3000, "the slot menu");
  await click("#mv-ip-states");
  ok(await until(`!document.getElementById("mv-sv").hidden && document.querySelectorAll("#mv-sv .mv-sv-pad").length === 32`, 5000, "the phone's States"),
    "the phone: States from the slot menu (the playing slot's)");
  await sleep(300);
  const pv = await js(`(() => { const b = document.getElementById("mv-sv").getBoundingClientRect(), p = document.querySelector("#mv-sv .mv-sv-pad").getBoundingClientRect();
    return { w: b.width, x: b.left, sw: document.documentElement.scrollWidth, pad: p.width }; })()`);
  ok(pv.w >= 389 && pv.x <= 1 && pv.sw <= 390 && pv.pad >= 36, `the panel fills the phone (${Math.round(pv.w)} px), 8 pads a row (${Math.round(pv.pad)} px each), no sideways scroll`);
  await click('#mv-sv .mv-sv-pad[data-k="2"]');
  await sleep(500);
  await cdp("Page.captureScreenshot", { format: "png" }).then((r) => { writeFileSync(join(ROOT, "build/move-page-phone-states.png"), Buffer.from(r.result.data, "base64")); console.log("  shot  build/move-page-phone-states.png"); });
  await click("#mv-sv-tab-projects");
  ok(await until(`document.querySelector('#mv-sv .mv-sv-pad.cur')`, 3000, "the phone's Projects"), "the phone: Projects, the open one marked");
  await click('#mv-sv .mv-sv-pad[data-k="8"]');
  await sleep(400);
  await cdp("Page.captureScreenshot", { format: "png" }).then((r) => { writeFileSync(join(ROOT, "build/move-page-phone-projects.png"), Buffer.from(r.result.data, "base64")); console.log("  shot  build/move-page-phone-projects.png"); });
  await esc();
  ok(await until(`document.getElementById("mv-sv").hidden`, 3000, "Esc"), "Esc closes it");

  // ---- the firmware browser on the phone: from the slot menu's load page, the whole screen, nothing cut off
  if (TC) {
    await click("#mv-slotbtn");
    await until(`document.querySelector('.mv-ipmenu .mv-iprow.empty[data-slot="2"]')`, 3000, "the slot menu");
    await click('.mv-ipmenu .mv-iprow.empty[data-slot="2"]');
    ok(await until(`document.querySelector(".mv-ipmenu .mv-ip-list .mv-th") && document.querySelector('.mv-ipmenu [data-browse="2"]')`, 3000, "the load page"),
      "the phone's load page: thumbnails on its rows, and Browse all");
    await click('.mv-ipmenu [data-browse="2"]');
    ok(await until(`!document.getElementById("mv-browse").hidden && document.querySelectorAll("#mv-browse .fb-art img.in").length >= 3`, 8000, "the phone browser"), "Browse all: the browser, its thumbnails drawn");
    await sleep(LIVE_IMAGES ? 2500 : 500);
    const ph = await js(`(() => { const b = document.getElementById("mv-browse").getBoundingClientRect();
      return { w: b.width, x: b.left, h: b.height, sw: document.documentElement.scrollWidth, cols: getComputedStyle(document.querySelector("#mv-browse .fb-grid")).gridTemplateColumns.split(" ").length,
        cut: [...document.querySelectorAll("#mv-browse .fb-name, #mv-browse .fb-ver, #mv-browse .fb-chip, #mv-browse .mv-br-slot")].filter((e) => e.scrollWidth > e.clientWidth + 1 || e.getBoundingClientRect().right > innerWidth + 1).map((e) => e.textContent) }; })()`);
    ok(ph.w >= 389 && ph.x <= 1 && ph.h >= 800 && ph.sw <= 390, `the phone: the whole screen (${Math.round(ph.w)} x ${Math.round(ph.h)}), no sideways scroll`);
    ok(ph.cols >= 3 && !ph.cut.length, `${ph.cols} tiles a row; names, versions, chips whole, never cut off (${ph.cut.join(", ") || "none cut"})`);
    await shot(join(DOCS, "move-page-phone-browser.png"));
    await esc();
    ok(await until(`document.getElementById("mv-browse").hidden`, 3000, "closed"), "Esc closes it");
    // the settings sheet's Firmware page on the phone: the whole catalog, nothing cut off
    await js(`(FM1MoveUi.o.sheet.open("firmware"), true)`);
    ok(await until(`document.querySelector(".sheet.open") && document.querySelectorAll(".sheet .fb-art img.in").length >= 5`, 8000, "the phone's sheet"),
      "the phone's settings sheet: Firmware, the catalog's tiles drawn");
    await sleep(LIVE_IMAGES ? 2500 : 600);
    const psh = await js(`({ sw: document.documentElement.scrollWidth, cut: [...document.querySelectorAll(".sheet .fb-name, .sheet .fb-ver, .sheet .fb-chip, .sheet .mv-sh-into")].filter((e) => e.scrollWidth > e.clientWidth + 1 || e.getBoundingClientRect().right > innerWidth + 1).map((e) => e.textContent) })`);
    ok(psh.sw <= 390 && !psh.cut.length, `no sideways scroll; names, versions, chips whole (${psh.cut.join(", ") || "none cut"})`);
    await shot(join(DOCS, "move-page-phone-sheet-browser.png"));
    await js(`(FM1MoveUi.o.sheet.close(), true)`);
    await until(`!document.querySelector(".sheet.open")`, 3000, "the sheet closed");
  }

  // ---- FM-1 Wi-Fi (js/movewifi.js) on the phone: the settings sheet's button opens it; with no FM-1 on USB-A it says
  // setup needs it there; with an FM-1 (the host's answer stood in for: a canned /api/fm1/wifi) the networks with
  // their bars and locks, a pick opens the password (hidden, its show toggle), Join; Esc closes it
  await js(`FM1MoveUi.o.sheet.open()`);
  ok(await until(`[...document.querySelectorAll(".sheet h3.heading")].some((e) => e.textContent === "FM-1 Wi-Fi") && document.getElementById("mv-wf-open")`, 5000, "the sheet's FM-1 Wi-Fi"),
    "the settings sheet's FM-1 Wi-Fi section: Set up the FM-1's Wi-Fi");
  await sleep(500);   // (the sheet slides in: a tap before it is there lands on the scrim)
  await click("#mv-wf-open");
  ok(await until(`!document.getElementById("mv-wf").hidden && /USB-A/.test((document.getElementById("mv-wf-need") || {}).textContent || "")`, 6000, "the Wi-Fi panel"),
    "it opens; no FM-1 on USB-A: \"Setup needs the FM-1 plugged into the Move's USB-A\"");
  const wfBox = await js(`(() => { const b = document.getElementById("mv-wf").getBoundingClientRect(); return { w: b.width, x: b.left, sw: document.documentElement.scrollWidth }; })()`);
  ok(wfBox.w >= 389 && wfBox.x <= 1 && wfBox.sw <= 390, `the panel fills the phone's width (${Math.round(wfBox.w)} px), no sideways scroll`);
  await js(`(() => { const real = window.fetch, net = (ssid, rssi, ch, secured, kept, joined) => ({ ssid, rssi, ch, secured, kept, joined });
    window.__wfFetch = real;
    window.fetch = (u, o) => String(u).endsWith("api/fm1/wifi") ? Promise.resolve(new Response(JSON.stringify({ on: true, usb: true, usb_wifi: true, usb_known: true,
      usb_id: "FM-1_729", usb_fw: "DEV", link: "usb", addr: "", search: "searching", wifi_off: false,
      fm1: { known: true, state: "connected", ssid: "Dogsontheroof", ip: "10.0.0.165", rssi: -63, why: "", saved: 1, host: 0 },
      job: { phase: "", ssid: "", why: "", ip: "", ms: 0, same_lan: -1 }, err: "",
      scan: { scanning: false, seq: 1, err: 0, nets: [net("Dogsontheroof", -52, 6, true, true, true), net("Owner's iPhone", -58, 1, true, false, false),
        net("Cafe open", -71, 11, false, false, false), net("A neighbour's network with a long name", -84, 3, true, false, false)] },
      kept: [{ ssid: "Dogsontheroof", heard: true, rssi: -52, joined: true }], counts: {} }), { headers: { "Content-Type": "application/json" } })) : real(u, o); })()`);
  ok(await until(`document.querySelectorAll("#mv-wf .mv-wf-row").length === 4 && document.querySelectorAll("#mv-wf .mv-wf-row .lk .mv-ic").length === 3 && document.querySelectorAll("#mv-wf .mv-wf-kept").length === 1`, 5000, "the canned list"),
    "the networks the FM-1 hears: four rows, three locks, signal bars; the network it keeps with Forget");
  await click(`#mv-wf .mv-wf-row[data-ssid="Owner's iPhone"]`);
  ok(await until(`document.querySelector("#mv-wf .mv-wf-net.sel #mv-wf-pass") && document.getElementById("mv-wf-pass").type === "password" && document.getElementById("mv-wf-join").disabled`, 3000, "the password"),
    "a pick opens its password (hidden; Join waits for 8 characters)");
  await js(`(() => { const p = document.getElementById("mv-wf-pass"); p.value = "fake-pass-1"; p.dispatchEvent(new Event("input")); })()`);
  await click("#mv-wf .mv-wf-eye");
  ok(await until(`document.getElementById("mv-wf-pass").type === "text" && !document.getElementById("mv-wf-join").disabled`, 2000, "show"),
    "the eye shows the password; Join is ready");
  await sleep(1700);   // (a poll in between keeps the field, its text and the pick)
  ok(await js(`document.getElementById("mv-wf-pass").value === "fake-pass-1" && !!document.querySelector("#mv-wf .mv-wf-net.sel")`), "a poll of the state keeps what was typed");
  await shot(join(DOCS, "move-page-phone-wifi.png"));
  await js(`(() => { window.fetch = window.__wfFetch; FM1MoveUi.wifi.pass.value = ""; })()`);
  await esc();
  ok(await until(`document.getElementById("mv-wf").hidden`, 3000, "Esc"), "Esc closes FM-1 Wi-Fi");

  // ---- a Schwung instrument on the page
  await instChecks();
  }   // (the whole page; --only=sampler is the branch above)

  const bad = [...responses].filter(([u, s]) => s >= 400 && !expect4xx.some((x) => u.includes(x)));
  ok(responses.size > 30 && !bad.length && !failed.length, `every file the page asked for loaded (${responses.size} responses; failed: ${bad.map(([u, s]) => `${s} ${u}`).concat(failed).join(", ") || "none"})`);
  ok(!exceptions.length, `no exceptions${exceptions.length ? ": " + exceptions.join(" | ") : ""}`);
  const errs = consoleErrors.filter((e) => !expect4xx.some((x) => e.includes(x)));   // (the refusals asked for: the browser logs their status)
  ok(!errs.length, `no console errors${errs.length ? ": " + errs.join(" | ") : ""}`);
} catch (e) {
  ok(false, `the test: ${e.stack || e}`);
}
console.log(`page_e2e: ${checks} checks, ${fails} failed`);
stop();
process.exit(fails ? 1 : 0);
