# SPDX-License-Identifier: MPL-2.0
"""More suites for suites.py (README.md): the kit, the sampler, the sequencer, States, projects, FX, menus, the web
page, every firmware, the loops' timing, a soak."""
import array, glob, json, os, random, time, wave
from qalib import *  # noqa: F403


def set_(row, d):
    """a sampler setting: the jog to its row (0 Source, 1 Mode, 2 Length ..), its click, d detents, a click"""
    jog(6, 127)
    jog(1 + row, 1)
    click()
    jog(abs(d), 1 if d >= 0 else 127)
    click()
    sleep(0.2)


def wav(p):
    """(rate, mono samples) of a 16-bit (or float / 24-bit: None) WAV"""
    try:
        w = wave.open(p)
        if w.getsampwidth() != 2:
            return w.getframerate(), None
        a = array.array("h", w.readframes(w.getnframes()))
        return w.getframerate(), (a[0::2] if w.getnchannels() == 2 else a)
    except (wave.Error, EOFError) as e:
        note("wav %s: %s" % (p, e))
        return 44100, None


def takes():
    return set(glob.glob(LIB + "/20*/*.wav"))


def to_sampler():
    if f("smp_shown") != 1:
        down("back")
        sleep(0.12)
        press("sample")
        up("back")
        wait(3, lambda: f("smp_shown") == 1)
    sleep(0.4)
    return f("smp_shown") == 1


def out_of_sampler():
    for _ in range(4):
        if f("smp_shown") != 1:
            return True
        press("back")
        sleep(1.1)
    return f("smp_shown") != 1


def mode_to(m):
    for _ in range(3):
        if f("rec_mode") == m:
            return True
        set_(1, m - int(f("rec_mode")))
        wait(1.5, lambda: f("rec_mode") == m)
    return f("rec_mode") == m


def take(fn, after=0.2):
    """a Manual take around fn(): its path"""
    t0, n0 = takes(), f("rec_takes")
    press("sample")
    if not wait(3, lambda: f("rec_state") == 2):
        return None
    fn()
    sleep(after)
    press("sample")
    wait(6, lambda: f("rec_takes") > n0)
    sleep(1.0)
    n = sorted(takes() - t0, key=os.path.getmtime)
    if f("smp_scr") != 0:
        press("back")
        wait(3, lambda: f("smp_scr") == 0)
    return n[-1] if n else None


def pitch(p):
    """the strongest period of a take's loudest half second, in Hz (a coarse autocorrelation)"""
    rate, a = wav(p)
    if not a:
        return 0
    k = max(range(0, max(1, len(a) - 22050), 4410), key=lambda i: sum(abs(x) for x in a[i:i + 4410:8]))
    x = [v / 32768.0 for v in a[k + 4410:k + 4410 + 4096]]
    e0 = sum(v * v for v in x[:2048]) or 1e-9
    best, lag = [], 0
    for lag in range(20, 1400):
        best.append((sum(x[i] * x[i + lag] for i in range(0, 2048, 2)), lag))
    top = max(best)[0]
    if top <= 0 or e0 < 1e-4:
        return 0
    for i in range(1, len(best) - 1):                       # (the first peak near the highest: no octave below)
        if best[i][0] > 0.9 * top and best[i][0] >= best[i - 1][0] and best[i][0] >= best[i + 1][0]:
            return rate / float(best[i][1])
    return rate / float(max(best)[1])


def s_pitch():
    """the octaves by ear: the same FM-1 key in the lower and the upper rows, recorded and measured, Bottom and Top"""
    stopped()
    post("/api/edit", {"op": 16, "a": 0, "b": 0})
    load(0, "felucca")
    wait(8, lambda: f("id0") == "felucca")
    sleep(2)
    track_menu(1, 1)
    press("track1")
    sleep(1.2)
    check(f("move_mode") == 0, "the FM-1 layout", f("move_mode"))
    shot("fm1")
    for setting in ("Bottom", "Top"):
        if setting == "Top":
            low_octave(1)
        got = {}
        for row, n in (("bottom", 68), ("top", 84)):        # (the first pads of rows 4 and 2: keys 0 and 14, 14 semitones)
            if not (to_sampler() and mode_to(3)):
                check(False, "the sampler, Manual", (f("smp_shown"), f("rec_mode")))
                return
            p = take(lambda: (hit(n, 1300), sleep(0.2)))
            got[row] = pitch(p) if p else 0
            out_of_sampler()
            sleep(0.4)
        note("%s: the lower pair's pad %.1f Hz, the upper pair's %.1f Hz" % (setting, got["bottom"], got["top"]))
        r = got["top"] / got["bottom"] if got["bottom"] else 0
        want = 2 ** (14 / 12.0) if setting == "Bottom" else 2 ** (-14 / 12.0)
        check(abs(r / want - 1) < 0.06, "%s: the upper pair is 14 semitones %s" % (setting, "up" if want > 1 else "down"), "%.3f" % r)
    low_octave(-1)


def low_octave(d):
    """Global settings (Track 4 held + step 2): the row before Exit, d (1 Top, -1 Bottom)"""
    track_menu(4, None, 2)
    sleep(0.3)
    jog(14, 1)
    jog(1, 127)
    click()
    sleep(0.1)
    jog(3, 1 if d > 0 else 127)
    sleep(0.2)
    shot("low-octave-%s" % ("top" if d > 0 else "bottom"))
    click()
    press("back")
    sleep(0.7)


# ---------------------------------------------------------------- the kit
def s_kit():
    stopped()
    track_menu(4, 3)
    check(wait(3, lambda: f("kit_shown") == 1), "Track 4 held + pad 3: the Kit view")
    check(f("kit_route") == 61440, "tracks 13-16 play the kit", f("kit_route"))
    sleep(1.2)
    shot("rest")
    hit(68)
    sleep(0.5)
    P0 = f("kit_pads")
    jog(6, 127)
    jog(1, 1)
    click()
    sleep(0.5)
    shot("browser")
    jog(4, 127)
    jog(1, 1)
    sleep(0.2)
    shot("browser-2")
    click()
    ok = check(wait(6, lambda: f("kit_place") == 4 and f("kit_total") > 2), "the browser: the Move Library (%s rows)" % f("kit_total"),
               (f("kit_place"), f("kit_total")))
    shot("library")
    if ok:
        for _ in range(4):                                  # (down to a folder with sounds)
            d = f("kit_depth")
            jog(1, 1)
            sleep(0.8)
            if f("kit_file"):
                break
            click()
            wait(3, lambda: f("kit_depth") != d)
            sleep(0.4)
        shot("sounds")
        n0 = f("kit_notes")
        check(wait(4, lambda: f("kit_file")) and f("kit_frames") > 0, "the jog at rest on a sound: on pad 1 (%s, %s frames)" % (
            f("kit_file"), f("kit_frames")))
        sleep(0.6)
        check(f("kit_notes") == n0 and (f("peak") or 0) < 60, "loading makes no sound (no previews)", (n0, f("kit_notes"), f("peak")))
        hit(68)
        check(wait(3, lambda: f("peak") > 300), "the pad plays it (mix peak %s)" % f("peak"))
        click()
        sleep(0.6)
    check(bin(f("kit_pads") or 0).count("1") >= bin(P0 or 0).count("1"), "its sound is kept", (P0, f("kit_pads")))
    for _ in range(3):
        press("back")
    sleep(0.4)
    note("the project's own kit folder: %s" % sorted(os.listdir("%s/Kits/Projects/%02d" % (LIB, f("proj_cur") + 1))
                                                      if os.path.isdir("%s/Kits/Projects/%02d" % (LIB, f("proj_cur") + 1)) else []))
    track_menu(4, 3)
    hit(68)
    sleep(0.3)
    step(1)
    step(9)
    sleep(1.0)
    n0 = f("kit_notes")
    playing()
    sleep(4.2)
    n1 = f("kit_notes")
    check(n1 - n0 >= 3, "two steps: the sequencer plays the pad (%s notes in about 2 bars)" % (n1 - n0))
    shot("playing")
    # the Kit's meter
    track_menu(4, 1)
    hi, end = -400, time.time() + 4
    while time.time() < end:
        hi = max(hi, f("mt3") or -400)
    shot("mixer")
    check(hi > -390, "the Mixer's Kit meter moves (%s)" % hi)
    stopped()
    track_menu(4, 3)
    sleep(0.5)
    for pg in range(6):                                     # (every page, each knob once and back)
        jog(1, 1)
        sleep(0.9)
        shot("page-%d" % pg)
        for k in range(1, 9):
            knob(k, 3)
            sleep(0.06)
            knob(k, 125)
    press("undo")
    # pad 2 held + Sample: a take into the pad
    t0, r0 = f("rec_takes"), f("kit_recs")
    cmd("note 69 110")
    sleep(0.2)
    press("sample")
    sleep(1.4)
    cmd("note 69 0")
    check(wait(6, lambda: f("kit_recs") == r0 + 1), "pad 2 held + Sample: a take recorded into it",
          (t0, f("rec_takes"), r0, f("kit_recs"), f("kit_rec")))
    shot("recorded")
    sleep(1)


# ---------------------------------------------------------------- the sampler
def s_sampler():
    stopped()
    press("track1")
    sleep(0.8)
    track_menu(1, 3)
    press("track1")
    sleep(1.4)
    check(to_sampler(), "Back held + Sample: the sampler")
    shot("open")
    check(mode_to(3), "Manual", f("rec_mode"))
    down("track4")
    sleep(0.4)
    press("sample")
    up("track4")
    sleep(0.4)
    check(wait(2, lambda: f("rec_src") == 0), "Track 4 held + Sample: the master", f("rec_src"))
    t = [0, 0]

    def play():
        t[0] = time.time()
        hit(76, 900)
        sleep(0.4)
    p = take(play)
    if check(bool(p), "a Manual take of a played note"):
        rate, a = wav(p)
        pk = max(abs(x) for x in a) if a else -1
        check(pk > 300, "it has the note (peak %d, %.2f s): %s" % (pk, len(a) / float(rate), os.path.basename(p)))
    n0 = f("rec_takes")
    check(mode_to(1), "Bars", f("rec_mode"))
    set_(2, 1)
    sleep(0.4)
    note("length index %s" % f("rec_len"))
    playing()
    sleep(0.4)
    T0 = takes()
    press("sample")
    ok = wait(10, lambda: f("rec_takes") > n0)
    sleep(1.2)
    shot("bars")
    new = sorted(takes() - T0, key=os.path.getmtime)
    if f("rec_state") != 0:
        press("sample")
        wait(6, lambda: f("rec_state") == 0)
    stopped()
    if check(ok and new, "a one-bar take ends by itself", (f("rec_takes"), n0, f("rec_len"))):
        rate, a = wav(new[-1])
        want = 240.0 / (f("seq_set10") / 10.0)
        check(abs(len(a) / float(rate) - want) < 0.02, "exactly a bar: %.4f s of %.4f" % (len(a) / float(rate), want))
    set_(2, -1)
    for t_ in range(4):                                     # (the app's tabs)
        jog(8, 127)
        knob(1, 0, False)
        shot("tab-%d" % t_)
        jog(1, 1)
    check(mode_to(0), "Capture", f("rec_mode"))
    n0, T0 = f("rec_takes"), takes()
    hit(79, 800)
    sleep(0.8)
    press("sample")
    check(wait(6, lambda: f("rec_takes") > n0), "Capture after playing: a take of what was just played")
    sleep(1.2)
    shot("capture")
    press("back")
    sleep(0.8)
    mode_to(3)
    check(out_of_sampler(), "Back leaves the sampler")


# ---------------------------------------------------------------- the sequencer and session view
def s_seq():
    stopped()
    track_menu(1, 3)
    press("track1")
    sleep(1.6)
    check(f("move_mode") == 3, "Track 1, Scale: the sequencer", f("move_mode"))
    hit(76)
    for s_ in (1, 5, 9, 13):
        step(s_)
        sleep(0.1)
    shot("steps")
    n0 = f("notes0")
    playing()
    sleep(4.3)
    sleep(1)
    n1 = f("notes0")
    check(6 <= n1 - n0 <= 14, "four steps at 120 BPM: about 2 notes a second (%s in 5.3 s)" % (n1 - n0))
    # a held step, a knob: a lock; then Undo
    cmd("note 16 127")
    sleep(0.4)
    shot("step-held")
    knob(1, 6)
    sleep(0.3)
    cmd("note 16 0")
    sleep(0.4)
    press("undo")
    sleep(0.4)
    for b in ("loop", "mute"):
        press(b)
        sleep(0.5)
        shot(b)
        press(b)
        sleep(0.3)
        press("back")
    down("shift")
    press("play")
    up("shift")
    check(f("seq_playing") == 1, "Shift + Play restarts, still playing")
    press("menu")
    sleep(1.4)
    shot("session")
    P = pads()
    check(any(x != "000000" for x in P), "session view: the clips' pads are lit")
    a = f("led_writes")
    sleep(3)
    b = f("led_writes")
    check((b - a) / 3.0 < 80, "playing in session view: %d LED writes a second" % ((b - a) / 3.0))
    hit(68 + 24)                                            # (track 1, row 1)
    sleep(2.2)
    shot("session-clip")
    press("menu")
    sleep(1.4)
    press("rec")
    sleep(0.4)
    c0 = f("notes0")
    for n in (76, 78, 80):
        hit(n, 200)
        sleep(0.25)
    press("rec")
    sleep(0.5)
    check(f("notes0") - c0 >= 3, "Record on: the pads play and record", f("notes0") - c0)
    shot("recorded")
    press("undo")
    stopped()
    for t in (1, 2, 3):
        press("track%d" % t)
        sleep(1.0)
        check(f("active") == t - 1, "Track %d tapped: firmware %d active" % (t, t), f("active"))
        shot("track%d" % t)
    press("track1")
    sleep(0.6)


def s_menus():
    """every Shift shortcut's menu: opened, the jog turned, closed, the transport and the layout as they were"""
    stopped()
    track_menu(1, 3)
    press("track1")
    sleep(1.5)
    for n in range(1, 17):
        if n == 4:
            continue                                        # (the step looper's own test)
        m0 = f("move_mode")
        shift_step(n)
        sleep(0.5)
        shot("step-%02d" % n)
        jog(1, 1)
        sleep(0.15)
        jog(1, 127)
        sleep(0.2)
        for _ in range(3):
            press("back")
            sleep(0.15)
        if f("seq_playing"):
            stopped()
        check(f("session") == 2 and not f("_error"), "Shift + step %d: opened and closed, the host is well" % n)
        if f("move_mode") != m0:
            note("Shift + step %d left the mode at %s (was %s)" % (n, f("move_mode"), m0))
            track_menu(1, 3)
            press("track1")
            sleep(1)
    shift_step(4)
    sleep(0.5)
    shot("step-looper-on")
    shift_step(4)
    sleep(0.5)
    shot("step-looper-off")


# ---------------------------------------------------------------- States and projects
def states(t):
    down("track%d" % t)
    sleep(0.42)
    hit(98)
    up("track%d" % t)
    return wait(3, lambda: f("states_open") == t - 1)


def out_states():
    for _ in range(4):
        if f("states_open") == -1:
            return True
        press("back")
        sleep(0.4)
    return False


def lcd(slot=0):
    """a firmware's own screen (a checksum), once it has settled"""
    import urllib.request
    last = None
    for _ in range(8):
        rq = urllib.request.Request(URL + "/api/test/peek", data=json.dumps({"slot": slot, "lcd": 1}).encode(),
                                    headers={"Content-Type": "application/json"})
        v = json.loads(urllib.request.urlopen(rq, timeout=5).read().decode()).get("sum")
        if v == last:
            return v
        last = v
        sleep(0.7)
    return last


def fpreset(d):
    """Felucca's PRESETS encoder (knob 2 in the FM-1 layout), d detents: another sound, its name on its screen"""
    track_menu(1, 1)
    press("track1")
    wait(3, lambda: f("move_mode") == 0)
    sleep(1)
    cmd("note 1 127")
    for _ in range(d):
        cmd("cc 72 1", "cc 72 1")
        sleep(0.1)
    cmd("note 1 0")
    sleep(3)
    return lcd()


def s_states():
    stopped()
    post("/api/edit", {"op": 16, "a": 0, "b": 0})
    if f("id0") != "felucca":
        load(0, "felucca")
        wait(8, lambda: f("id0") == "felucca")
        sleep(3)
    fw = "felucca"
    d = "%s/RemoteFM1/states/%s" % (QA, fw)
    have = {int(os.path.basename(p)[6:8]) for p in glob.glob(d + "/state-*.bin")}
    a, b = [n for n in range(1, 32) if n not in have][:2]
    note("library states stored already: %s; using %d, %d" % (sorted(have), a, b))
    la = fpreset(2)
    check(states(1), "Track 1 held + pad 7: the States")
    sleep(0.8)
    shot("open")
    pad(a + 1)
    pa = "%s/state-%02d.bin" % (d, a)
    check(wait(8, lambda: os.path.isfile(pa) and os.path.isfile(pa[:-4] + ".mem")), "an empty pad: stored (state %d)" % a)
    out_states()
    m = open(pa[:-4] + ".mem", "rb").read()
    lb = fpreset(3)
    if not check(la != lb, "(another preset: Felucca's screen changes, %s, %s)" % (la, lb)):
        return
    states(1)
    pad(b + 1)
    check(wait(8, lambda: os.path.isfile("%s/state-%02d.bin" % (d, b))), "another empty pad: stored (state %d)" % b)

    def act(fn, want, what):
        b0 = f("boot0")
        fn()
        ok = wait(8, lambda: f("boot0") > b0)
        sleep(2.5)
        v = lcd()
        check(ok and (v == want if want else v not in (la, lb)), what, (ok, v, want))
    act(lambda: pad(a + 1), la, "the first loaded: its preset is back (its screen)")
    act(lambda: press("undo"), lb, "Undo: the one before the load")
    act(lambda: step(14), None, "step 14, New: neither")
    act(lambda: press("undo"), lb, "Undo: back again")
    act(lambda: pad(a + 1), la, "the first once more")
    act(lambda: pad(b + 1), lb, "then the second")
    shot("end")
    check(out_states(), "Back closes the States")
    fpreset(1)
    check(open(pa[:-4] + ".mem", "rb").read() == m, "played on: the stored state's file is untouched")
    note("costliest snapshot %s us, restore %s us" % (f("snap_max_us"), f("restore_max_us")))


def projects():
    track_menu(4, 5)
    return wait(3, lambda: f("projects") == 1)


def to_project(n):
    """project n (1..) opened from the projects view: its firmwares loaded"""
    stopped()
    projects()
    pad(n)
    ok = wait(20, lambda: f("proj_cur") == n - 1 and f("pfw_loading") == 0)
    sleep(3)
    press("back")
    sleep(0.4)
    return ok


def s_projects():
    cur = f("proj_cur") + 1
    post("/api/edit", {"op": 16, "a": 0, "b": 0})
    want = fpreset(2)
    loops, kit = f("loop_slots"), f("kit_pads")
    ids_ = [f("id%d" % k) for k in range(3)]
    sleep(3)
    l0 = f("late")
    check(to_project(1), "to project 1")
    shot("project1")
    check([f("id%d" % k) for k in range(3)] == ["choralroot", "melodee", "h1"], "its three firmwares", [f("id%d" % k) for k in range(3)])
    check(bin(f("loop_slots")).count("1") == 4, "its four loops", f("loop_slots"))
    check(to_project(cur), "back to project %d" % cur)
    check([f("id%d" % k) for k in range(3)] == ids_, "its own firmwares", [f("id%d" % k) for k in range(3)])
    v = lcd()
    check(v == want, "its own sound (Felucca's screen as it was left)", (want, v))
    check(wait(4, lambda: f("loop_slots") == loops) and f("kit_pads") == kit, "its own loops and kit",
          (loops, f("loop_slots"), kit, f("kit_pads")))
    note("late blocks over the two project loads: %s" % (f("late") - l0))
    check(len(glob.glob("%s/Kits/Projects/01/Loops/*.wav" % LIB)) == 4, "project 1's four loop files are still there (the copy's)")
    # every stored project opens
    n = len(glob.glob(QA + "/RemoteFM1/move/projects/move-project-*.rfmmove"))
    note("%d stored projects" % n)
    for p in sorted(glob.glob(QA + "/RemoteFM1/move/projects/move-project-*.rfmmove")):
        k = int(os.path.basename(p)[13:15])
        l1 = f("late")
        ok = to_project(k)
        s = st()
        check(ok and not any(x and x.get("dead") for x in f("slots", s)), "project %d opens: %s (tempo %s, late +%s)" % (
            k, "/".join(str(f("id%d" % q, s)) for q in range(3)), f("seq_set10", s) / 10.0, f("late", s) - l1))
        playing()
        sleep(3)
        m = st()
        note("   playing 3 s: peak %s, block %s/%s us" % (f("peak", m), f("block_avg_us", m), f("block_max_us", m)))
        stopped()
    to_project(cur)


# ---------------------------------------------------------------- FX: every module, alone, with a sound through it
def s_fx():
    stopped()
    mods = get("/api/fx")
    lst = f("mods", mods) or f("modules", mods) or []
    note("modules: %s" % ", ".join("%s:%s" % (m.get("kind", "?"), m.get("id") or m.get("name")) for m in lst if isinstance(m, dict))[:900])
    track_menu(4, 2)                                        # (Routing, by its pads: as fx_e2e: hold an FX pad, the jog)
    sleep(1.3)
    shot("routing")
    for row, n in (("audio FX 3", 80),):
        seen = []
        for k in range(18):
            cmd("note %d 127" % n)
            sleep(0.35)
            jog(1, 1)
            sleep(0.35)
            cmd("note %d 0" % n)
            wait(4, lambda: f("afx2") not in seen[-1:] or False)
            sleep(0.9)
            v = f("afx2")
            if v in seen and v:
                break
            seen.append(v)
            for t in (60, 64, 67):
                midi(0, 0x90, t, 100)
            sleep(0.9)
            for t in (60, 64, 67):
                midi(0, 0x80, t, 0)
            s = st()
            check(f("session", s) == 2, "%s: %s loaded, cpu %s%%, late %s" % (row, v, f("afx2_cpu", s), f("late", s)))
        note("%s went through: %s" % (row, seen))
        click()
        sleep(0.8)
        shot("pages")
        press("back")
    sleep(0.3)
    cmd("note 80 127")
    sleep(0.3)
    jog(25, 127)
    sleep(0.2)
    shot("none")
    cmd("note 80 0")
    sleep(1)
    note("audio FX 3 at the end: '%s'" % f("afx2"))


# ---------------------------------------------------------------- every firmware
def s_firmwares():
    stopped()
    post("/api/edit", {"op": 16, "a": 0, "b": 0})
    L = get("/api/firmwares")
    fws = f("firmwares", L) if isinstance(L, dict) else L
    idl = sorted({x["id"] for x in fws if isinstance(x, dict) and x.get("id") and x.get("installed", 1)})
    idl = [i for i in idl if glob.glob("%s/RemoteFM1/firmwares/%s-*.rfm1m" % (QA, i))]
    note("%d installed firmwares" % len(idl))
    press("track1")
    sleep(0.6)
    rows = []
    for i in idl:
        l0, b0 = f("late"), f("boot0")
        r = load(0, i)
        ok = wait(14, lambda: f("id0") == i and f("boot0") != b0)
        sleep(2.5)
        l1 = f("late")
        for n in (60, 64, 67):
            midi(0, 0x90, n, 110)
        pk = mx = 0
        for _ in range(4):
            sleep(0.6)
            s = st()
            sl = f("slots", s)[0]
            pk, mx = max(pk, sl.get("peak", 0)), max(mx, sl.get("render_max_us", 0))
        for n in (60, 64, 67):
            midi(0, 0x80, n, 0)
        sl = f("slots", st())[0]
        l2 = f("late")
        rows.append((i, sl.get("render_avg_us"), mx, pk, l1 - l0, l2 - l1))
        check(ok and not sl.get("dead"), "%-15s load %s; render %s avg / %s max us; note peak %s; late: loading +%s, playing +%s" % (
            i, r, sl.get("render_avg_us"), mx, pk, l1 - l0, l2 - l1), "id0 %s dead %s" % (f("id0"), sl.get("dead")))
        if l2 > l1:
            check(False, "%s: late blocks while it plays (with two firmwares beside it)" % i, l2 - l1)
        shot(i)
    silent = [x[0] for x in rows if not x[3]]
    note("silent for a live chord (many need their own buttons): %s" % ", ".join(silent))
    note("heaviest: %s" % ", ".join("%s %s" % (x[0], x[1]) for x in sorted(rows, key=lambda x: -(x[1] or 0))[:8]))
    load(0, "felucca")
    wait(8, lambda: f("id0") == "felucca")
    sleep(2)


# ---------------------------------------------------------------- the loops' timing, measured from the sound
def onset_lag(a, b, rate, span=0.12):
    """how many ms b is after a (both from a bar line): the best match of their level curves, 1 ms steps"""
    h = int(rate / 1000)
    def env(x):
        e = [sum(abs(v) for v in x[i:i + h:4]) for i in range(0, len(x) - h, h)]
        d = [max(0, e[i] - e[i - 3]) for i in range(3, len(e))]
        return d
    ea, eb = env(a), env(b)
    n = min(len(ea), len(eb)) - int(span * 1000) - 1
    best = None
    for lag in range(-int(span * 1000), int(span * 1000) + 1):
        s0 = int(span * 1000)
        v = sum(ea[i] * eb[i + lag] for i in range(s0, n))
        if best is None or v > best[0]:
            best = (v, lag)
    return best[1]


def s_timing():
    """a sequenced part recorded three ways: a loop, a one-bar take of it live, a one-bar take of the loop alone; and
    a fourth, with neither (it must be silent: nothing else is in the comparison)"""
    import suites
    suites.new_project()
    load(0, "felucca")
    wait(10, lambda: f("id0") == "felucca")
    sleep(3)
    for k in (1, 2):                                        # (step 13's project: random firmwares, some play by themselves)
        post("/api/edit", {"op": 17, "a": k, "b": 0})
        wait(5, lambda: not f("id%d" % k))
    check(not f("id1") and not f("id2"), "(Felucca alone)", (f("id1"), f("id2")))
    sleep(1)
    post("/api/edit", {"op": 16, "a": 0, "b": 0})
    track_menu(1, 3)
    press("track1")
    sleep(1.4)
    check(f("kit_pads") == 0 and f("loop_slots") == 0, "(an empty project)", (f("kit_pads"), f("loop_slots")))
    out = {}
    hit(76)
    sleep(0.3)
    for s_ in (1, 4, 7, 11):                                # (uneven: a shifted match would show)
        step(s_)
        sleep(0.1)
    shot("steps")
    if not to_sampler():
        check(False, "the sampler")
        return
    mode_to(1)
    while f("rec_len") != 1:
        set_(2, 1 - int(f("rec_len")))
        sleep(0.3)
    out_of_sampler()
    track_menu(4, 4)
    sleep(0.6)
    for ln in range(4):                                     # (every lane empty)
        hold(17 + ln * 4, 2.4)
        sleep(0.3)
    playing()
    sleep(0.6)
    n0 = f("loop_done")
    step(1)
    wait(6, lambda: f("loop_rec_state") == 2)
    sleep(1.0)
    step(1)
    check(wait(10, lambda: f("loop_done") > n0), "a loop of the sequenced part recorded")
    out["loop"] = "%s/Kits/Projects/%02d/Loops/%s" % (LIB, f("proj_cur") + 1, f("loop_file"))

    def bar_take():
        to_sampler()
        T0, k = takes(), f("rec_takes")
        press("sample")
        wait(12, lambda: f("rec_takes") > k)
        sleep(1.4)
        out_of_sampler()
        n = sorted(takes() - T0, key=os.path.getmtime)
        return n[-1] if n else None
    step(2)                                                 # (the loop stopped: the live part alone)
    wait(6, lambda: lane0() == -1)
    sleep(0.5)
    out["live"] = bar_take()
    track_menu(4, 4)
    sleep(0.4)
    step(1)                                                 # (the loop again; the sequence's steps taken away)
    wait(6, lambda: lane0() == 0)
    press("track1")
    sleep(1.5)
    for s_ in (1, 4, 7, 11):
        step(s_)
        sleep(0.1)
    shot("steps-gone")
    sleep(3.5)
    out["looped"] = bar_take()
    track_menu(4, 4)
    step(2)                                                 # (the loop stopped too: the control)
    wait(6, lambda: lane0() == -1)
    sleep(3)
    ctl = bar_take()
    stopped()
    x = wav(ctl)[1] if ctl else None
    if not check(x is not None and max(abs(v) for v in x) < 40, "the control: with the steps and the loop gone, silence",
                 max(abs(v) for v in x) if x else ctl):
        note("so the two comparisons below prove nothing")
    A = {}
    for k, p in out.items():
        ok = p and os.path.isfile(p)
        check(ok, "%s: %s" % (k, p and os.path.basename(p)))
        if ok:
            A[k] = wav(p)
            x = A[k][1]
            note("%s: %d frames, peak %s" % (k, len(x) if x else -1, max(abs(v) for v in x) if x else None))
    if len(A) == 3 and all(v[1] for v in A.values()):
        rate = A["loop"][0]
        n = min(len(v[1]) for v in A.values())
        a = onset_lag(A["live"][1][:n], A["loop"][1][:n], rate)
        b = onset_lag(A["live"][1][:n], A["looped"][1][:n], rate)
        check(abs(a) <= 4, "recorded into the loop: %+d ms from the live part" % a)
        check(abs(b) <= 4, "the loop played back: %+d ms from the live part" % b)
        json.dump(out, open(OUT + "/timing.json", "w"))


def lane0():
    return f("loop_play")[0]


# ---------------------------------------------------------------- the web page's data
def s_web():
    for p in ("/", "/api/info", "/api/help", "/api/firmwares", "/api/catalog", "/api/mix", "/api/fx", "/api/kit",
              "/api/kit/kits", "/api/smp", "/api/takes", "/api/store", "/api/update", "/api/fs/list?path=/"):
        t0 = time.time()
        try:
            with urllib_open(p) as r:
                b = r.read()
                code = r.status
        except Exception as e:  # noqa: BLE001
            code, b = getattr(e, "code", str(e)), b""
        js = True
        if p.startswith("/api") and code == 200:
            try:
                json.loads(b.decode("utf-8", "strict"))
            except ValueError as e:
                js = str(e)
        check(code in (200, 400) and js is True, "GET %s: %s, %d bytes, %.0f ms" % (p, code, len(b), (time.time() - t0) * 1000), js)
    try:
        with urllib_open("/api/fs/get?path=/../../schwung/config/tts.json") as r:
            code = r.status
    except Exception as e:  # noqa: BLE001
        code = getattr(e, "code", str(e))
    check(code != 200, "a path out of the folder is refused", code)


def urllib_open(p):
    import urllib.request
    return urllib.request.urlopen(URL + p, timeout=15)


# ---------------------------------------------------------------- a soak: the whole project playing, everything used
def s_soak(minutes=12):
    check(to_project(1), "project 1 (the copy)")
    track_menu(4, 4)
    hit(99)
    check(wait(6, lambda: f("seq_playing") == 1), "playing with its loops")
    rnd, end, l0 = random.Random(7), time.time() + minutes * 60, f("late")
    u0, worst, mem0 = mr(), 0, rss()
    n, last = 0, time.time()
    while time.time() < end:
        a = rnd.randrange(12)
        if a < 4:
            track_menu(4, a + 1)
        elif a < 7:
            press("track%d" % (a - 3))
        elif a == 7:
            for k in range(1, 9):
                cmd("note %d 127" % (k - 1), "cc %d 2" % (70 + k))
                sleep(0.05)
                cmd("cc %d 126" % (70 + k), "note %d 0" % (k - 1))
        elif a == 8:
            press("menu")
            sleep(0.8)
            press("menu")
        elif a == 9:                                        # (an overdub on a lane, undone)
            track_menu(4, 4)
            ln = rnd.randrange(4)
            step(1 + ln * 4)
            sleep(2.0)
            step(1 + ln * 4)
            sleep(1.5)
            hold(16 + ln * 4, 1.2)
        elif a == 10:
            jog(rnd.randrange(1, 4), rnd.choice((1, 127)))
        else:
            press("track%d" % rnd.randrange(1, 4))
            sleep(0.6)
            for _ in range(6):
                hit(68 + rnd.randrange(32), 90)
        n += 1
        sleep(0.25)
        s = st()
        worst = max(worst, f("block_max_us", s) or 0)
        if f("seq_playing", s) != 1:
            note("the transport stopped after action %d (%d)" % (n, a))
            playing()
        if time.time() - last > 120:
            last = time.time()
            note("%d actions: late %s, worst block %d us, %d kB" % (n, f("late") - l0, worst, rss()))
    u1 = mr()
    check(f("late") == l0, "%d minutes, %d actions: no late block" % (minutes, n), f("late") - l0)
    check(u1.get("late") == u0.get("late"), "no late audio transfer", (u0.get("late"), u1.get("late")))
    check(u1.get("under") == u0.get("under"), "no underrun", (u0.get("under"), u1.get("under")))
    check(not any(x and x.get("dead") for x in f("slots")), "the three firmwares alive")
    mem1 = rss()
    note("worst block %d us of 2902; memory %d -> %d kB" % (worst, mem0, mem1))
    check(mem1 - mem0 < 60000, "the memory does not run away (%+d kB)" % (mem1 - mem0))
    shot("end")
    stopped()


def rss():
    for p in os.listdir("/proc"):
        if p.isdigit():
            try:
                if open("/proc/%s/comm" % p).read().strip() == "remotefm1-host":
                    for l in open("/proc/%s/status" % p):
                        if l.startswith("VmRSS"):
                            return int(l.split()[1])
            except OSError:
                pass
    return 0


# ---------------------------------------------------------------- late blocks: at the start, or while it plays?
def watch(secs, what):
    """late blocks second by second, the worst render of each slot"""
    l0, prev, hist, mx = f("late"), f("late"), [], [0, 0, 0]
    for _ in range(secs):
        sleep(1)
        s = st()
        l1 = f("late", s)
        hist.append(l1 - prev)
        prev = l1
        for k, x in enumerate(f("slots", s)):
            if x:
                mx[k] = max(mx[k], x.get("render_max_us") or 0)
    note("%s: late a second %s; worst render us %s" % (what, hist, mx))
    return prev - l0


def s_late():
    stopped()
    track_menu(4, 5)
    pad(17)
    wait(25, lambda: f("proj_cur") == 16 and f("pfw_loading") == 0)
    n = watch(20, "project 17, stopped, from its load (%s)" % "/".join(str(f("id%d" % k)) for k in range(3)))
    press("back")
    note("late while it settled: %d" % n)
    check(watch(15, "stopped, settled") == 0, "project 17, stopped and settled: no late block")
    playing()
    k = watch(30, "playing")
    check(k == 0, "project 17, playing 30 s: no late block", k)
    stopped()
    check(watch(5, "stopped again") == 0, "stopped again: none")
    for who in ("evilgenius", "elasticat", "choralroot"):   # (each alone, three loads)
        for q in (1, 2):
            post("/api/edit", {"op": 17, "a": q, "b": 0})
        sleep(1)
        load(0, "felucca")
        wait(8, lambda: f("id0") == "felucca")
        sleep(3)
        tot = []
        for _ in range(3):
            l0, b0 = f("late"), f("boot0")
            load(0, who)
            wait(15, lambda: f("id0") == who and f("boot0") != b0)
            sleep(5)
            tot.append(f("late") - l0)
            if _ < 2:
                load(0, "felucca")
                wait(8, lambda: f("id0") == "felucca")
                sleep(2.5)
        note("%s alone, loaded three times: late blocks %s" % (who, tot))
        playing()
        k = watch(10, "%s alone, playing" % who)
        stopped()
        check(k == 0, "%s alone, playing 10 s: no late block" % who, k)


# ---------------------------------------------------------------- every effect, by its number (a refused one empties the slot)
def s_fxall():
    stopped()
    L = get("/api/fx")
    for kind, key, a in ((1, "audio", 6), (0, "midi", 2)):
        mods = L.get(key) or (L.get("modules") or {}).get(key) or []
        note("%s: %d modules" % (key, len(mods)))
        fld = "%sfx2" % ("a" if kind else "m")
        for m in mods:
            l0 = f("late")
            post("/api/edit", {"op": 20, "a": a, "b": m["i"]})
            ok = wait(12, lambda: f(fld) == m["id"])
            if kind:                                        # (through it: slot 1's send 3 up)
                post("/api/edit", {"op": 18, "a": 4, "b": 100})
            sleep(1.5)
            l1 = f("late")
            for t in (60, 64, 67):
                midi(1 if not kind else 0, 0x90, t, 100)
            rp = 0
            for _ in range(3):
                sleep(0.7)
                rp = max(rp, f("rpeak2") or 0)
            for t in (60, 64, 67):
                midi(1 if not kind else 0, 0x80, t, 0)
            s = st()
            busy = f(fld, s) != m["id"]
            check(f("session", s) == 2 and ok, "%s %-18s %s; cpu %s %%%s; late: loading +%s, playing +%s" % (
                key, m["id"], "refused after it loaded" if busy else "runs", f(fld + "_cpu", s),
                ", its return's peak %s" % rp if kind else "", l1 - l0, f("late", s) - l1), f(fld, s))
        post("/api/edit", {"op": 20, "a": a, "b": -1})
        wait(5, lambda: not f(fld))
    post("/api/edit", {"op": 18, "a": 4, "b": 0})


def s_crsync():
    """project 9's ChoralRoot (its own sequencer plays there) on the Move's clock: three takes of that slot alone, from a
    bar line, each after a fresh Play (measured on the Mac)"""
    check(to_project(9), "project 9 (the copy)")
    stopped()
    press("track1")
    sleep(1)
    down("track1")
    sleep(0.4)
    press("sample")
    up("track1")
    sleep(0.5)
    check(wait(3, lambda: f("smp_shown") == 1 and f("rec_src") == 1), "Track 1 held + Sample: slot 1 the source",
          (f("smp_shown"), f("rec_src")))
    mode_to(1)
    for _ in range(4):
        if f("rec_len") == 2:
            break
        set_(2, 2 - int(f("rec_len") or 0))
        sleep(0.4)
    note("length index %s, %s BPM" % (f("rec_len"), f("seq_set10") / 10.0))
    n0, out = f("notes0"), []
    for k in range(3):
        stopped()
        sleep(1.5)
        playing()
        sleep(1.0 + k * 1.3)                                # (a press somewhere else in the bar each time)
        T0, c = takes(), f("rec_takes")
        press("sample")
        check(wait(16, lambda: f("rec_takes") > c), "take %d" % (k + 1))
        sleep(1.5)
        new = sorted(takes() - T0, key=os.path.getmtime)
        if new:
            rate, a = wav(new[-1])
            note("%s: %d frames, peak %s" % (os.path.basename(new[-1]), len(a), max(abs(v) for v in a)))
            out.append(new[-1])
    note("note-ons the Move sent it meanwhile: %s" % (f("notes0") - n0))
    stopped()
    json.dump(out, open(OUT + "/crsync.json", "w"))
    out_of_sampler()


def s_before():
    json.dump({k: f(k) for k in ("proj_cur", "id0", "id1", "id2", "loop_slots", "kit_pads", "kit_name", "seq_set10",
                                 "level0", "level1", "level2", "afx0")}, open(OUT + "/before.json", "w"))
    check(True, "noted what is open")


def s_after():
    """after a restart of the host: as it was left"""
    a = json.load(open(OUT + "/before.json"))
    wait(15, lambda: f("id2") == a["id2"] and f("loop_slots") == a["loop_slots"])
    for k, v in sorted(a.items()):
        check(f(k) == v, "%s: %s" % (k, v), f(k))
    check((f("loop_bytes") or 0) > 0, "its loops are in memory again")
    shot("boot")
    track_menu(4, None, 2)
    sleep(0.5)
    shot("global")


def s_exit():
    """Global settings' Exit: a click asks, a turn takes it back, two clicks leave (the host closes, Move comes back)"""
    for _ in range(3):
        press("back")
    track_menu(4, None, 2)
    sleep(0.4)
    jog(14, 1)
    click()
    sleep(0.3)
    shot("asked")
    jog(1, 127)
    sleep(0.3)
    shot("taken-back")
    check(f("session") == 2, "a turn takes it back: still running")
    jog(14, 1)
    click()
    sleep(0.5)
    press("jog_click")
    print("  (Exit, clicked twice: the host goes now)", flush=True)
    os._exit(0)
