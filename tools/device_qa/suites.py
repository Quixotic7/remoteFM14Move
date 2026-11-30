# SPDX-License-Identifier: MPL-2.0
"""Runs ON the Move: python3 suites.py NAME.. (or "all"). See README.md; the gestures are the simulator tests'."""
import glob, os, sys, time
from qalib import *  # noqa: F403

LOOPS = [1, 2, 3, 4]


def lane(key, n):
    v = f(key)
    return v[n] if isinstance(v, list) and len(v) > n else None


def ids():
    s = st()
    return [x.get("id") for x in (f("slots", s) if isinstance(f("slots", s), list) else []) if isinstance(x, dict)] or \
        [f("id%d" % k, s) for k in range(3)]


def proj_dir():
    return "%s/Kits/Projects/%02d" % (LIB, int(f("proj_cur")) + 1)


def new_project():
    """a new project on the first empty pad (step 13 of the projects), then out of the view"""
    stopped()
    a = f("proj_cur")
    track_menu(4, 5)
    check(wait(3, lambda: f("projects") == 1), "Track 4 held + pad 5: the projects")
    shot("projects")
    step(13)
    ok = check(wait(10, lambda: f("proj_cur") != a), "step 13: a new project", "%s -> %s" % (a, f("proj_cur")))
    sleep(2)
    press("back")
    press("back")
    sleep(0.6)
    return ok


def fill():
    """the three slots as the tests want them, in the project that is open"""
    for k, i in enumerate(("felucca", "choralroot", "melodee")):
        load(k, i)
        sleep(0.5)
    ok = wait(25, lambda: not f("loading") and all(x in str(st()) for x in ("felucca", "choralroot", "melodee")))
    sleep(2.5)
    return ok


# ---------------------------------------------------------------- 1: what is up, and the owner's own project (a copy)
def s_start():
    s = st()
    check(f("session", s) == 2, "the core and the host are connected (session 2)", f("session", s))
    check(mr().get("rt") == "1", "the audio thread is real-time", mr())
    check(f("rec_link", s) in (1, None), "audio/rec links to the copies' takes", f("rec_link", s))
    note("slots: %s; proj %s; memory %s MB; firmwares %s" % (ids(), f("proj_cur", s), f("mem_mb", s), f("installed", s)))
    shot("boot")
    L = sorted(os.path.basename(x) for x in glob.glob(proj_dir() + "/Loops/*.wav"))
    n = bin(int(f("loop_slots") or 0)).count("1")
    check(n == len(L) and n > 0, "the project's loops all loaded (%d slots, %d files)" % (n, len(L)), L)
    check((f("loop_bytes") or 0) > 0, "they are in memory (%s bytes)" % f("loop_bytes"))


def s_owner_play():
    """the project as it was left: its firmwares, kit and loops together for 40 s"""
    stopped()
    track_menu(4, 4)
    check(wait(3, lambda: f("loop_shown") == 1), "the Looper view")
    shot("looper")
    l0 = f("late")
    hit(99)                                                 # (row 1's scene pad: the transport starts with it)
    check(wait(6, lambda: f("seq_playing") == 1), "row 1's scene pad starts the transport")
    check(wait(8, lambda: any(x is not None and x >= 0 for x in f("loop_play"))), "its loops play", f("loop_play"))
    pk = lp = 0
    mx = 0
    for _ in range(40):
        sleep(1)
        s = st()
        pk, lp = max(pk, f("peak", s) or 0), max(lp, f("loop_peak", s) or 0)
        mx = max(mx, f("block_max_us", s) or 0)
    shot("looper-playing")
    check(lp > 300, "the loops sound (lane peak %d, mix %d)" % (lp, pk))
    check(f("late") == l0, "no late block in 40 s of the whole project", "%s -> %s" % (l0, f("late")))
    note("worst engine block %s us of 2902" % mx)
    stopped()
    sleep(1)
    check((f("seq_playing")) == 0, "stopped")


# ---------------------------------------------------------------- 2: the octaves, the Mixer, Routing
def take_of(fn, secs=1.2):
    """what fn plays, through the sampler (Master, Manual): the new take's path"""
    before = set(glob.glob(LIB + "/20*/*.wav"))
    n0 = f("rec_takes")
    press("sample")
    if not wait(3, lambda: f("rec_state") == 2):
        return None
    fn()
    sleep(secs)
    press("sample")
    wait(6, lambda: f("rec_takes") != n0)
    sleep(1.2)
    new = sorted(set(glob.glob(LIB + "/20*/*.wav")) - before)
    return new[-1] if new else None


def smp_manual():
    """the sampler app open, Manual (its Mode row)"""
    down("back")
    sleep(0.1)
    press("sample")
    up("back")
    ok = wait(3, lambda: f("smp_shown") == 1)
    for _ in range(6):
        if f("rec_mode") == 1:
            break
        knob(2, 1)
        sleep(0.35)
    shot("sampler")
    return ok


def s_octaves():
    check(new_project(), "(a project of the test's own)")
    check(fill(), "Felucca, ChoralRoot, Melodee loaded", ids())
    track_menu(1, 1)                                        # the FM-1 layout
    sleep(0.8)
    shot("fm1-layout")
    pads()
    note("FM-1 layout, the pads (bottom row first): %s" % " ".join(pads()[:16]))
    # Global settings: Track 4 held + step 2; Low Octave is the row before Exit
    track_menu(4, None, 2)
    sleep(0.5)
    shot("global")
    jog(14, 1)
    sleep(0.3)
    shot("global-exit")
    jog(1, 127)
    sleep(0.3)
    r = shot("global-octave")
    click()
    sleep(0.3)
    jog(6, 1)
    sleep(0.3)
    r2 = shot("global-octave-top")
    check(r != r2, "Global settings' Low Octave: the jog changes its value (see the two screens)")
    click()
    jog(1, 127)
    sleep(0.2)
    press("back")
    sleep(0.6)
    note("after Top, the pads: %s" % " ".join(pads()[:16]))
    shot("fm1-layout-top")
    track_menu(4, None, 2)
    sleep(0.3)
    jog(14, 1)
    jog(1, 127)
    click()
    sleep(0.2)
    jog(6, 127)
    sleep(0.3)
    r3 = shot("global-octave-bottom")
    click()
    press("back")
    sleep(0.5)
    check(lit(r3) > 100, "and back to Bottom (see the screen)")


def s_mixer():
    stopped()
    home()
    track_menu(4, 1)
    check(wait(3, lambda: f("mt_on") == 1), "Track 4 held + pad 1: the Mixer, its meters on")
    shot("level")
    lv = [f("mixpar", get("/api/mix"))]
    for _ in range(6):
        jog(1, 1)
        sleep(0.25)
        lv.append(f("mixpar", get("/api/mix")))
    shot("jog-end")
    check(lv == [0, 1, 2, 3, 4, 4, 4], "the jog steps Level, Pan, Send 1-3 and stops at the end", lv)
    back = []
    for _ in range(6):
        jog(1, 127)
        sleep(0.25)
        back.append(f("mixpar", get("/api/mix")))
    check(back == [3, 2, 1, 0, 0, 0], "and back to Level, stopping there", back)
    for k, (p, want) in enumerate(((98, 1), (89, 2), (90, 3), (91, 4), (97, 0))):
        hit(p)
        sleep(0.3)
        got = f("mixpar", get("/api/mix"))
        check(got == want, "the choice pad %d picks %d" % (p, want), got)
    # each track's meter on its own sound
    def top(n, secs=2.5):
        hi, end = [-400] * 5, time.time() + secs
        while time.time() < end:
            s = st()
            hi = [max(a, f("mt%d" % k, s) if f("mt%d" % k, s) is not None else -400) for k, a in enumerate(hi)]
            sleep(0.08)
        return hi
    q = top(0, 1.5)
    note("the meters at rest: %s" % q)
    for k in range(3):                                      # (each firmware made active by the page, played live)
        post("/api/edit", {"op": 16, "a": k, "b": 0})
        wait(3, lambda: f("active") == k)
        for n_ in (60, 64, 67):
            midi(0, 0x90, n_, 110)
        hi = top(k)
        shot("meter-%d" % (k + 1))
        for n_ in (60, 64, 67):
            midi(0, 0x80, n_, 0)
        sleep(2.5)
        check(hi[k] > -300 and max(hi[:k] + hi[k + 1:]) <= -300, "firmware %d played: meter %d moves, the others rest" % (k + 1, k + 1), hi)
    post("/api/edit", {"op": 16, "a": 0, "b": 0})
    d0 = f("mt_draws")
    press("play")
    check(wait(3, lambda: f("seq_playing") == 1) and f("mt_on") == 1, "Play in the Mixer: the transport runs, the Mixer stays")
    down("shift")
    press("play")
    up("shift")
    check(f("seq_playing") == 1, "Shift + Play: still running (the clips restart)")
    down("delete")
    press("play")
    up("delete")
    sleep(0.3)
    check(f("seq_playing") == 1, "Delete held + Play: nothing")
    press("play")
    check(wait(3, lambda: f("seq_playing") == 0), "Play again: stopped")
    v0 = f("master")
    for _ in range(4):
        cmd("cc 79 127")
        sleep(0.03)
    sleep(1.3)
    check(f("master") is not None, "the volume knob (master %s -> %s)" % (v0, f("master")))
    for _ in range(4):
        cmd("cc 79 1")
    sleep(0.4)
    shot("after")
    note("meter draws %s -> %s" % (d0, f("mt_draws")))


def s_routing():
    stopped()
    track_menu(4, 2)
    sleep(1.4)
    r = shot("routing")
    check(lit(r, 48, 64) > 30, "the screen has the fourth row (Kit, Out)", lit(r, 48, 64))
    P = pads()
    check(P[2] != "000000", "the Kit's pad (column 3, bottom) is lit", P[:8])
    m0 = f("mroute")
    cmd("note 94 100")
    sleep(1.2)
    check(pads()[7] != "000000", "firmware 1 held: Out (bottom right) lit", pads()[:8])
    hit(70)
    sleep(0.5)
    m1 = f("mroute")
    shot("held")
    hit(75)
    sleep(1.2)
    m2 = f("mroute")
    shot("out-on")
    hit(75)
    sleep(1.2)
    m3 = f("mroute")
    cmd("note 94 0")
    check(m1 == m0, "firmware 1 held + Kit: nothing", "%s -> %s" % (m0, m1))
    check(m2 != m1, "firmware 1 held + Out: routed to Out", "%s -> %s" % (m1, m2))
    check(m3 == m0, "Out again: not routed", "%s" % (m3,))
    press("play")
    check(wait(3, lambda: f("seq_playing") == 1), "Play in Routing")
    press("play")
    check(wait(3, lambda: f("seq_playing") == 0), "and stopped")
    sleep(0.3)
    press("track4")
    sleep(0.8)
    check(wait(2, lambda: f("kit_shown") == 1), "Track 4's tap: Routing -> the Kit")
    press("track4")
    sleep(0.8)
    check(wait(2, lambda: f("loop_shown") == 1), "-> the Looper")
    press("track4")
    sleep(0.8)
    check(wait(2, lambda: f("mt_on") == 1), "-> the Mixer")


# ---------------------------------------------------------------- 3: the looper
def s_looper():
    stopped()
    home()
    check(f("loop_slots") == 0, "an empty looper in the new project", f("loop_slots"))
    track_menu(4, 4)
    check(wait(3, lambda: f("loop_shown") == 1), "the Looper view")
    for n_ in (60, 64, 67):
        midi(0, 0x90, n_, 110)
    sleep(0.5)
    playing()
    sleep(1.0)
    step(1)                                                 # (lane 1's key 1: record at the bar)
    sleep(0.1)
    shot("panel-wait")
    check(wait(6, lambda: f("loop_rec_state") == 2 and f("loop_rec") == 0), "key 1, empty: records from the bar",
          (f("loop_rec"), f("loop_rec_state")))
    shot("recording")
    check(wait(9, lambda: (f("loop_rec_bar") or 0) >= 2), "the second bar", f("loop_rec_bar"))
    d0 = f("loop_done")
    step(1)
    check(wait(8, lambda: f("loop_done") > d0 and lane("loop_play", 0) == 0), "key 1: ends at the bar, plays at once",
          (f("loop_done"), f("loop_play")))
    shot("panel-playing")
    f1 = f("loop_file")
    p = "%s/Loops/%s" % (proj_dir(), f1)
    check(wait(5, lambda: os.path.isfile(p)), "its WAV in the project's own folder (%s)" % f1, p)
    if os.path.isfile(p):
        bars, bpm = int(f1.split("b.wav")[0].split()[-1]), float(f1.split("bpm")[0].split()[-1])
        want = 44 + 4 * int(bars * 240.0 / bpm * 44100 + 0.5)
        check(abs(os.path.getsize(p) - want) <= 8, "exactly %d bars at %g BPM" % (bars, bpm), (os.path.getsize(p), want))
    for n_ in (60, 64, 67):
        midi(0, 0x80, n_, 0)
    sleep(2.5)
    check(wait(5, lambda: f("loop_peak") > 500 and f("peak") > 500), "the notes let go: the loop alone sounds",
          (f("loop_peak"), f("peak")))
    # overdub
    midi(0, 0x90, 72, 110)
    step(1)
    sleep(0.7)
    shot("dub-panel")
    sleep(2.6)
    shot("dub-strip")
    track_menu(1, 3)
    sleep(2.6)
    r = shot("dub-strip-other-view")
    check(lit(r, 0, 10) > 100, "overdubbing, in Track 1's view: the strip is on top", lit(r, 0, 10))
    track_menu(4, 4)
    sleep(0.4)
    step(1)
    midi(0, 0x80, 72, 0)
    check(wait(10, lambda: f("loop_file") not in (None, "", f1)), "key 1 twice: an overdub, its own file", f("loop_file"))
    f2 = f("loop_file")
    check(lane("loop_play", 0) == 0, "the loop plays on", f("loop_play"))
    for want, what in ((f1, "undo"), (f2, "redo"), (f1, "undo again")):
        hold(16, 1.3)
        check(wait(3, lambda: f("loop_file") == want) and lane("loop_play", 0) == 0, "key 1 held: %s, still playing" % what,
              (f("loop_file"), f("loop_play")))
    step(2)
    check(wait(8, lambda: lane("loop_play", 0) == -1), "key 2: stops at the bar", f("loop_play"))
    step(1)
    check(wait(8, lambda: lane("loop_play", 0) == 0), "key 1, stopped: plays", f("loop_play"))
    step(2)
    step(2)
    check(wait(1.5, lambda: lane("loop_play", 0) == -1), "key 2 twice: stops now", f("loop_play"))
    hold(17, 2.4)
    check(wait(3, lambda: f("loop_slots") == 0), "key 2 held 2 s: cleared", f("loop_slots"))
    hold(16, 1.3)
    check(wait(4, lambda: f("loop_slots") == 1 and f("loop_file") == f1), "key 1 held: it is back", (f("loop_slots"), f("loop_file")))
    step(1)
    wait(8, lambda: lane("loop_play", 0) == 0)
    # the other lanes, from the step looper in another view, one after another
    for ln in (1, 2, 3):
        midi(0, 0x90, 60 + ln * 5, 110)
        d0 = f("loop_done")
        step(1 + ln * 4)
        ok = wait(8, lambda: f("loop_rec_state") == 2)
        sleep(1.5)
        step(1 + ln * 4)
        ok2 = wait(10, lambda: f("loop_done") > d0 and lane("loop_play", ln) is not None and lane("loop_play", ln) >= 0)
        midi(0, 0x80, 60 + ln * 5, 0)
        check(ok and ok2, "lane %d: key 1 records, key 1 plays it" % (ln + 1), (f("loop_rec_state"), f("loop_play")))
        sleep(0.4)
    check([x >= 0 for x in f("loop_play")[:4]] == [True] * 4, "all four lanes play together", f("loop_play"))
    shot("four")
    # Next, then Replace
    hold(19, 0.6)
    sleep(0.5)
    shot("next")
    note("key 4 held (Next): play %s next %s" % (f("loop_play"), f("loop_next")))
    d0 = f("loop_done")
    step(5 + 2)
    ok = wait(8, lambda: f("loop_rec_state") == 2)
    shot("replace")
    ok2 = wait(14, lambda: f("loop_done") > d0)
    check(ok and ok2, "lane 2's key 3: Replace records over its own bars and ends by itself", (ok, ok2))
    sleep(0.5)
    check((lane("loop_play", 1) or 0) >= 0, "lane 2 plays on after Replace", f("loop_play"))
    # values: one size
    jog(1, 1)
    for k in (1, 2, 3):
        for d in (3, 12):
            cmd("note %d 127" % (k - 1), "cc %d %d" % (70 + k, d))
            sleep(0.25)
            shot("val-k%d-%d" % (k, d))
            cmd("cc %d %d" % (70 + k, 128 - d), "note %d 0" % (k - 1))
            sleep(0.3)
    jog(1, 127)
    # everything stops, a new start
    stopped()
    sleep(1)
    check(f("loop_sounding") in (0, None) or (f("loop_peak") or 0) < 50, "Play stops: the loops are silent",
          (f("loop_sounding"), f("loop_peak")))
    press("play")
    check(wait(5, lambda: f("seq_playing") == 1), "Play again")
    sleep(1)
    note("after Play again: play %s" % (f("loop_play"),))
    stopped()


def s_looper_countin():
    """a loop armed while stopped: Play counts in; a cancelled one; the 32-slot grid's far end"""
    stopped()
    track_menu(4, 4)
    sleep(0.5)
    s0 = f("loop_slots")
    down("sample")
    up("sample")
    sleep(0.6)
    shot("sample-armed")
    press("sample")
    sleep(0.4)
    check(f("loop_rec_state") in (0, None), "Sample, then Sample: armed, then not", f("loop_rec_state"))
    press("down")
    sleep(0.5)
    shot("scenes5-8")
    press("up")
    sleep(0.4)
    hold(17, 2.4)                                           # lane 1 cleared, so its key 1 arms
    wait(3, lambda: f("loop_slots") != s0)
    s1 = f("loop_slots")
    step(1)                                                 # (as an RC-505's: the transport starts and it records)
    check(wait(4, lambda: f("seq_playing") == 1 and f("loop_rec_state") == 2), "stopped, key 1 on an empty lane: plays and records",
          (f("seq_playing"), f("loop_rec_state")))
    shot("from-stop")
    sleep(1.0)
    step(1)
    check(wait(8, lambda: lane("loop_play", 0) == 0), "key 1: its loop plays", f("loop_play"))
    stopped()
    hold(16, 1.3)
    check(wait(4, lambda: f("loop_slots") == s1), "key 1 held: that take undone", (s1, f("loop_slots")))
    hold(16, 1.3)
    check(wait(4, lambda: f("loop_slots") == s0), "key 1 held again: the cleared loop is back (or stays gone: one Undo)", (s0, f("loop_slots")))


SUITES = {k[2:]: v for k, v in list(globals().items()) if k.startswith("s_")}
try:
    import suites2  # noqa: F401
    SUITES.update({k[2:]: v for k, v in vars(suites2).items() if k.startswith("s_")})
except ImportError:
    pass
if __name__ == "__main__":
    run(SUITES, sys.argv[1:] if sys.argv[1:] != ["all"] else list(SUITES))
