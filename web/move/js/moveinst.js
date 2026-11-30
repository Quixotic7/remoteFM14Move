// SPDX-License-Identifier: GPL-3.0-only
// A Schwung instrument in the slot that plays (RemoteFM14Move; only when js/host.js ON_MOVE): it has no FM-1 panel,
// buttons, keymap or screen, so the faceplate is hidden (<body class="mv-inst">, css/move.css) and this is in its place:
// a wave in the slot's colour, the slot's meter, its name and version, one line. It follows the player's "moved"
// (movehost.js; nothing is sent to an instrument from the panel: there), the colour and the meter the mix.
// The name and version are the module's own text: put in as text, never as markup.
//   mountMoveInst({ player, store }) -> { el, now }   (now: { slot, id, name, version } shown, or null)
import { h, svg, IC, pct } from "./moveui.js";

export function mountMoveInst({ player, store }) {
  const name = h("h2", { class: "mv-inst-n" }), kind = h("div", { class: "mv-inst-k" }), bar = h("i");
  const el = h("section", { id: "mv-inst", "aria-label": "Instrument", hidden: true },
    h("div", { class: "mv-inst-art", "aria-hidden": "true" }, svg(IC.wave, 16)), h("div", { class: "mv-inst-meter", "aria-hidden": "true" }, bar),
    name, kind, h("div", { class: "mv-inst-t" }, "Play it on the Move"));
  document.getElementById("stage").prepend(el);
  const ui = { el, now: null };
  const live = () => {
    if (!ui.now) return;
    el.style.setProperty("--c", store.colorOf(ui.now.slot));
    bar.style.width = pct(store.meters[ui.now.slot] | 0, 255);
  };
  store.on(live);
  player.listen({
    moved(id, inst) {
      ui.now = inst || null;
      document.body.classList.toggle("mv-inst", !!inst);
      el.hidden = !inst;
      name.textContent = inst ? inst.name : "";
      kind.textContent = inst ? `Schwung instrument ${inst.version}`.trim() : "";
      bar.style.width = "0%";
      live();
    },
  });
  return ui;
}
