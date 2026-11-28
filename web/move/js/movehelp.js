// SPDX-License-Identifier: GPL-3.0-only
// The Help panel on RemoteFM1's page (RemoteFM14Move; only when js/host.js ON_MOVE): the header's "?" cap turns it on
// (off by default; remembered in this browser's localStorage). While it is on, a small floating card (a bottom sheet
// on the phone) shows the help page for what the user is doing on the Move right now, and follows them live:
//   - the Move says what that is: rfm1cs's help key (rfm_move_help_ctx: "kit/warp", "looper/grid", "steplooper",
//     "shift" ..), over /ws {"type":"help"} when it changes (movehost.js p.listen({ help }));
//   - the text is the module's own help.json (GET /api/help: the pages the Move's help viewer shows; one copy), read
//     once when the panel first opens; HELP_MAP below says which page (and which part of it, lit) a key means; an
//     unknown key falls back to its parent ("kit/warp" -> "kit"), then the Overview;
//   - the page's siblings as tabs (Kit: Pads, Pages, Steps, Files, Copy); a tab picked, or the pin, holds the page
//     (the Move no longer moves it) until the pin is let go; the chevron folds it to its title bar.
//   mountMoveHelp({ player }) -> { el, btn (the cap: the caller puts it in the header), set(on), on, ctx, page, show(key) }
//   (window.FM1MoveHelp, for the e2e test)
import { h, svg, IC } from "./moveui.js";

const STORE = "rfm14move.help";   // "1": on
// rfm1cs's keys -> [the help.json page (its titles under the root), the part lit (a line's start), ...]
export const HELP_MAP = {
  "": ["Overview"],
  power: ["Power"],
  back: ["Back Shortcuts"],
  shift: ["Shift Shortcuts"],
  track4: ["Track Buttons"],
  layout: ["Layout Menu"],
  steplooper: ["Step Looper/Keys"],
  states: ["Firmwares/States"],
  projects: ["Projects"],
  firmwares: ["Firmwares/The Firmware View"],
  "firmwares/catalog": ["Firmwares/Download & Update"],
  fx: ["FX & Mix"],
  sampler: ["Sampler"],
  kit: ["Kit/Pads"],
  "kit/record": ["Kit/Pads", "Record:"],
  "kit/step": ["Kit/Steps"],
  "kit/files": ["Kit/Files"],
  "kit/copy": ["Kit/Copy"],
  "kit/samplekit": ["Kit/Pages", "Sample Kit:"],
  "kit/sample": ["Kit/Pages", "Pad Sample:"],
  "kit/trig": ["Kit/Pages", "Trig:"],
  "kit/sample2": ["Kit/Pages", "Pad Sample 2:"],
  "kit/warp": ["Kit/Pages", "Warp:"],
  "kit/filter": ["Kit/Pages", "Filter:"],
  "kit/padmix": ["Kit/Pages", "Pad Mix:"],
  "kit/kitmix": ["Kit/Pages", "Kit Mix:"],
  looper: ["Looper/Grid"],
  "looper/record": ["Looper/Record"],
  "looper/loop": ["Looper/Pages", "Loop:"],
  "looper/warp": ["Looper/Pages", "Warp ("],
  "looper/loopmix": ["Looper/Pages", "Loop Mix:"],
  "looper/loopermix": ["Looper/Pages", "Looper Mix:"],
  "looper/files": ["Looper/Edit"],
  "looper/edit": ["Looper/Edit"],
  menu: ["Sequencer", "Shift menus:"],
  "menu/arp": ["Arp"],
  "menu/global": ["Accessibility", "Global Settings"],
  session: ["Session View"],
  seq: ["Note Layouts"],
  "seq/step": ["Sequencer", "Hold a step"],
  "seq/loop": ["Sequencer", "Loop page:"],
  fm1: ["FM-1 Mode/Playing"],
};
// a key's entry: itself, else its parents', else the Overview's
export function helpFor(key) {
  for (let k = String(key || ""); ; k = k.includes("/") ? k.slice(0, k.lastIndexOf("/")) : "") {
    if (HELP_MAP[k]) return HELP_MAP[k];
    if (!k) return HELP_MAP[""];
  }
}

const IC_HELP = '<circle cx="8" cy="8" r="6.3"/><path d="M6.1 6.2a2 2 0 1 1 2.7 1.9c-.5.2-.8.6-.8 1.1v.4"/><circle cx="8" cy="11.6" r=".5" fill="currentColor"/>';
const IC_PIN = '<path d="M6 2.5h4M7 2.5v4L4.5 9h7L9 6.5v-4M8 9v4.5"/>';
const store = { get() { try { return localStorage.getItem(STORE) === "1"; } catch (_) { return false; } },
  set(on) { try { if (on) localStorage.setItem(STORE, "1"); else localStorage.removeItem(STORE); } catch (_) {} } };

class HelpPanel {
  constructor({ player }) {
    this.player = player;
    this.ctx = player.help != null ? player.help : "";
    this.doc = null; this.loading = null;
    this.pinned = false; this.folded = false; this.on = false;
    this.cur = null;    // the page shown: its path ("Kit/Pages")
    this.btn = h("button", { class: "cap mv-helpbtn", id: "mv-helpbtn", "aria-pressed": "false", title: "Help for what you do on the Move",
      "aria-label": "Help", onclick: () => this.set(!this.on) }, svg(IC_HELP, 16));
    this.crumb = h("span", { class: "mv-help-crumb" });
    this.title = h("b", { class: "mv-help-title", id: "mv-help-title" });
    this.pinBtn = h("button", { class: "mv-help-ib mv-help-pin", "aria-pressed": "false", title: "Hold this page", "aria-label": "Hold this page",
      onclick: () => this.pin(!this.pinned) }, svg(IC_PIN, 14));
    this.foldBtn = h("button", { class: "mv-help-ib mv-help-fold", "aria-expanded": "true", "aria-label": "Fold the help", onclick: () => this.fold(!this.folded) }, svg(IC.chev, 14));
    this.closeBtn = h("button", { class: "mv-help-ib", "aria-label": "Help off", onclick: () => this.set(false) }, svg(IC.close, 13));
    this.tabs = h("nav", { class: "mv-help-tabs", "aria-label": "Help pages" });
    this.body = h("div", { class: "mv-help-body", id: "mv-help-body", "aria-live": "polite" });
    this.el = h("aside", { class: "mv-help", id: "mv-help", "aria-label": "Help", hidden: true },
      h("header", { class: "mv-help-head" }, h("span", { class: "mv-help-ic", "aria-hidden": "true" }, svg(IC_HELP, 14)),
        h("span", { class: "mv-help-t" }, this.crumb, this.title), this.pinBtn, this.foldBtn, this.closeBtn),
      this.tabs, this.body);
    document.body.append(this.el);
    player.listen({ help: (k) => { this.ctx = k || ""; if (this.on && !this.pinned) this.render(); } });
    if (store.get()) this.set(true);
  }

  set(on) {
    this.on = !!on;
    store.set(this.on);
    this.btn.setAttribute("aria-pressed", String(this.on));
    this.btn.classList.toggle("lit", this.on);
    this.el.hidden = !this.on;
    if (this.on) { this.pin(false); this.load().then(() => this.render()); }
  }
  pin(on) {
    this.pinned = !!on;
    this.pinBtn.setAttribute("aria-pressed", String(this.pinned));
    this.el.classList.toggle("pinned", this.pinned);
    if (!this.pinned && this.on) this.render();
  }
  fold(on) {
    this.folded = !!on;
    this.el.classList.toggle("folded", this.folded);
    this.foldBtn.setAttribute("aria-expanded", String(!this.folded));
    this.foldBtn.setAttribute("aria-label", this.folded ? "Open the help" : "Fold the help");
  }
  load() {
    if (this.doc) return Promise.resolve(this.doc);
    if (!this.loading) this.loading = fetch("api/help", { cache: "no-cache" }).then((r) => (r.ok ? r.json() : null))
      .then((j) => { this.doc = j && Array.isArray(j.children) ? j : { children: [] }; return this.doc; })
      .catch(() => { this.loading = null; return null; });
    return this.loading;
  }
  // a page by its path of titles under the root ("Kit/Pages"): { page, parent }
  find(path) {
    let list = this.doc ? this.doc.children : [], parent = null, page = null;
    for (const t of path.split("/")) {
      page = list.find((c) => c.title === t);
      if (!page) return null;
      if (page.children) { parent = page; list = page.children; }
    }
    return { page, parent: parent !== page ? parent : null };
  }

  // the Move's key now (or a page asked for), drawn
  render(path = null) {
    if (!this.doc) return;
    let e = path ? [path] : helpFor(this.ctx), f = this.find(e[0]);
    if (!f) { e = HELP_MAP[""]; f = this.find(e[0]); }
    if (!f) { this.title.textContent = "Help"; this.body.replaceChildren(h("p", { class: "mv-help-none" }, "No help text on this Move.")); return; }
    let { page, parent } = f;
    if (page.children && page.children.length) { parent = page; page = page.children[0]; }   // (a section: its first page)
    const key = `${parent ? parent.title + "/" : ""}${page.title}|${e[1] || ""}`;
    this.el.dataset.ctx = this.ctx;
    if (key === this.cur) return;
    this.cur = key;
    this.crumb.textContent = parent ? parent.title : "";
    this.crumb.hidden = !parent;
    this.title.textContent = page.title;
    // the siblings as tabs
    this.tabs.replaceChildren(...(parent ? parent.children : []).map((c) => h("button", {
      class: "mv-help-tab" + (c === page ? " on" : ""), "aria-current": c === page ? "page" : null,
      onclick: () => { this.pin(true); this.render(`${parent.title}/${c.title}`); } }, c.title)));
    this.tabs.hidden = !parent;
    this.body.replaceChildren(...this.blocks(page, e[1] || "", parent ? `${parent.title}/${page.title}` : page.title));
    const lit = this.body.querySelector(".lit");
    this.body.scrollTop = lit ? Math.max(0, lit.offsetTop - this.body.offsetTop - 6) : 0;
  }
  // the Move's 20-column lines as the page reads them: a paragraph a blank line, a line of its own where a sentence
  // or a list item starts ("Warp: 1 Off, .."); the focus (a line's start) and what follows it to the next blank line or
  // the next part HELP_MAP names on this page, lit
  blocks(page, focus, path) {
    const lines = page.lines || [], parts = new Set();
    for (const v of Object.values(HELP_MAP)) if (v[1] && v[0] === path) parts.add(v[1]);
    let a = -1, b = -1;
    if (focus) {
      a = lines.findIndex((l) => l.startsWith(focus));
      if (a >= 0) for (b = a + 1; b < lines.length && lines[b] !== "" && ![...parts].some((p) => p !== focus && lines[b].startsWith(p)); b++);
    }
    const out = [];
    let p = null, row = null, prev = "";
    lines.forEach((l, i) => {
      if (l === "") { p = null; prev = ""; return; }
      if (!p) { p = h("p", {}); out.push(p); row = null; }
      const lit = i >= a && i < b;
      if (!row || /[.:!?)]$/.test(prev) && /^[A-Z0-9(]/.test(l) || (lit && !row.classList.contains("lit")) || (!lit && row.classList.contains("lit"))) {
        row = h("span", { class: "mv-help-l" + (lit ? " lit" : "") }); p.append(row);
      } else row.append(" ");
      row.append(l.trim());
      prev = l;
    });
    return out;
  }
}

export function mountMoveHelp({ player }) {
  const panel = new HelpPanel({ player });
  const api = { el: panel.el, btn: panel.btn, set: (on) => panel.set(on), show: (k) => { panel.ctx = k; panel.render(); },
    get on() { return panel.on; }, get ctx() { return panel.ctx; }, get page() { return panel.cur; }, panel };
  window.FM1MoveHelp = api;
  return api;
}
