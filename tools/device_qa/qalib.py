# SPDX-License-Identifier: MPL-2.0
"""Runs ON the Move, beside suites.py: presses through the test hook's FIFO, the host's status and screen, and checks
that wait for what they check (as the simulator's end-to-end tests do). Every suite's lines go to out/<suite>.txt and
its screens to out/<suite>-<name>.pbm. guard() first: nothing is pressed unless the host runs on the copies, silent."""
import json, os, shutil, sys, time, urllib.request

QA = "/data/UserData/remotefm1-qa2"
OUT, SHM, URL = QA + "/out", "/dev/shm", "http://127.0.0.1:7730"
LIB = QA + "/Samples/RemoteFM1"
CC = dict(jog_click=3, jog=14, track4=40, track3=41, track2=42, track1=43, shift=49, menu=50, back=51, capture=52,
          down=54, up=55, undo=56, loop=58, copy=60, left=62, right=63, volume=79, play=85, rec=86, mute=88,
          sample=118, delete=119)
T = {"suite": "?", "n": 0, "bad": 0, "log": None, "fifo": -1}
os.nice(10)


def say(s):
    print(s, flush=True)
    if T["log"]:
        T["log"].write(s + "\n")
        T["log"].flush()


def check(cond, msg, got=""):
    T["n"] += 1
    if cond:
        say("  ok    " + msg)
    else:
        T["bad"] += 1
        say("  FAIL  %s%s" % (msg, "  [%s]" % (got,) if got != "" else ""))
    return bool(cond)


def note(msg):
    say("  note  " + msg)


def get(path, raw=False):
    for k in range(3):
        try:
            with urllib.request.urlopen(URL + path, timeout=5) as r:
                b = r.read()
            return b if raw else json.loads(b.decode("utf-8", "replace"))
        except Exception as e:  # noqa: BLE001
            err = e
            time.sleep(0.3)
    return b"" if raw else {"_error": str(err)}


def post(path, body):
    rq = urllib.request.Request(URL + path, data=json.dumps(body).encode(), headers={"Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(rq, timeout=8) as r:
            return r.status
    except urllib.error.HTTPError as e:
        return e.code
    except Exception as e:  # noqa: BLE001
        return str(e)


def _find(o, key):
    if isinstance(o, dict):
        if key in o:
            return o[key]
        o = list(o.values())
    if isinstance(o, list):
        for v in o:
            r = _find(v, key)
            if r is not None:
                return r
    return None


def st():
    return get("/api/status")


def f(key, s=None):
    """a status field, wherever it is in the JSON (None: not there)"""
    return _find(s if s is not None else st(), key)


def wait(secs, fn, every=0.1):
    end = time.time() + secs
    while True:
        try:
            if fn():
                return True
        except (TypeError, ValueError, KeyError, IndexError):
            pass
        if time.time() > end:
            return False
        time.sleep(every)


def mr():
    """the hook's own state line (vol, peak, rt, late, under)"""
    try:
        return dict(x.split("=", 1) for x in open(SHM + "/mr-state").read().split() if "=" in x)
    except OSError:
        return {}


def cmd(*ls):
    for l in ls:
        os.write(T["fifo"], (l + "\n").encode())
    time.sleep(0.04)


def sleep(s): time.sleep(s)
def down(b): cmd("cc %d 127" % CC[b])
def up(b): cmd("cc %d 0" % CC[b])


def press(b, ms=60):
    down(b)
    time.sleep(ms / 1000.0)
    up(b)
    time.sleep(0.05)


def hit(n, ms=80, vel=100):
    cmd("note %d %d" % (n, vel))
    time.sleep(ms / 1000.0)
    cmd("note %d 0" % n)


def hold(n, s): hit(n, s * 1000)
def step(n, ms=80): hit(15 + n, ms, 127)


def pad(n, ms=80, vel=100):
    """the owner's numbers: 1 top left .. 32 bottom right"""
    hit(padn(n), ms, vel)


def padn(n): return 92 - 8 * ((n - 1) // 8) + (n - 1) % 8


def jog(n=1, d=1):
    for _ in range(n):
        cmd("cc 14 %d" % (d & 127))
        time.sleep(0.05)


def click(): press("jog_click")


def knob(k, d, touch=True):
    """knob k (1..8) by d ticks in one message"""
    if touch:
        cmd("note %d 127" % (k - 1))
    cmd("cc %d %d" % (70 + k, d & 127))
    time.sleep(0.05)
    if touch:
        cmd("note %d 0" % (k - 1))


def track_menu(t, p=None, st_=None):
    """Track t held + the owner's pad p / step st_"""
    down("track%d" % t)
    time.sleep(0.42)
    if p:
        pad(p)
    if st_:
        step(st_)
    time.sleep(0.1)
    up("track%d" % t)
    time.sleep(0.4)


def shift_step(n):
    down("shift")
    time.sleep(0.1)
    step(n)
    up("shift")
    time.sleep(0.35)


def shot(name):
    """the screen as 64 rows of '0' / '1', kept as out/<suite>-<name>.pbm"""
    p = SHM + "/mr-screen.pbm"
    try:
        t0 = os.stat(p).st_mtime_ns
    except OSError:
        t0 = 0
    cmd("shot")
    for _ in range(100):
        time.sleep(0.01)
        try:
            if os.stat(p).st_mtime_ns != t0:
                break
        except OSError:
            pass
    shutil.copyfile(p, "%s/%s-%s.pbm" % (OUT, T["suite"], name))
    return open(p).read().split("\n")[2:66]


def lit(rows, y0=0, y1=64):
    return sum(r.count("1") for r in rows[y0:y1])


def pads():
    h = f("move_pads") or ""
    return [h[i * 6:i * 6 + 6] for i in range(32)]          # (0 = note 68, the bottom left)


def midi(track, b0, b1, b2):
    return post("/api/test/midi", {"track": track, "b0": b0, "b1": b1, "b2": b2})


def load(slot, fid): return post("/api/load", {"slot": slot, "id": fid})


def stopped():
    """the transport stopped (pressing Play only when it runs)"""
    if f("seq_playing"):
        press("play")
    return wait(3, lambda: f("seq_playing") == 0)


def playing():
    if not f("seq_playing"):
        press("play")
    return wait(3, lambda: f("seq_playing") == 1)


def home():
    """out of whatever view or menu is up: Back a few times, then Track 1's layout (Scale)"""
    for _ in range(3):
        press("back")
        time.sleep(0.15)
    track_menu(1, 3)
    time.sleep(0.9)


def guard():
    """the host on the copies, silent, or nothing is pressed at all"""
    s = st()
    why = []
    if not str(f("takes_dir", s)).startswith(QA + "/Samples/"):
        why.append("takes_dir %s" % f("takes_dir", s))
    if mr().get("vol") != "0":
        why.append("the output is not silent: vol %s" % mr().get("vol"))
    root = None
    for p in os.listdir("/proc"):
        if p.isdigit():
            try:
                a = open("/proc/%s/cmdline" % p).read().split("\0")
            except OSError:
                continue
            if a[0].endswith("/remotefm1-host") and "--root" in a:
                root = a[a.index("--root") + 1]
    if root != QA + "/RemoteFM1":
        why.append("root %s" % root)
    if why:
        print("GUARD: nothing pressed: " + "; ".join(why))
        sys.exit(9)


def run(suites, names):
    import traceback
    guard()
    T["fifo"] = os.open(SHM + "/mr-cmd", os.O_WRONLY | os.O_NONBLOCK)
    total = bad = 0
    for nm in names:
        guard()
        T.update(suite=nm, n=0, bad=0, log=open("%s/%s.txt" % (OUT, nm), "w"))
        l0, u0 = f("late"), mr()
        say("== " + nm)
        try:
            suites[nm]()
        except Exception:  # noqa: BLE001
            check(False, "the suite ended early", traceback.format_exc()[-700:])
        finally:                                            # (nothing left held, whatever happened)
            for b in ("shift", "copy", "delete", "track1", "track2", "track3", "track4", "back", "sample", "mute",
                      "loop"):
                cmd("cc %d 0" % CC[b])
        l1, u1 = f("late"), mr()
        say("  health: late engine blocks %s -> %s; late transfers %s -> %s; underruns %s -> %s; %s ms over %s" % (
            l0, l1, u0.get("late"), u1.get("late"), u0.get("under"), u1.get("under"), f("block_avg_us"), f("block_max_us")))
        say("== %s: %d checks, %d failed" % (nm, T["n"], T["bad"]))
        total, bad = total + T["n"], bad + T["bad"]
        T["log"].close()
        T["log"] = None
    print("TOTAL %d checks, %d failed" % (total, bad))
