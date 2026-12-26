"""Sends the host everything a broken or hostile client might send.

After every case the same host process must still answer quickly, must have refused with a reason, and must not have
touched anything outside the project. All cases run even when one fails, and each failure is one line.
"""
import json, os, socket, subprocess, threading, time
from engine_client import Connection, Failed, Gone, Project, check, check_same, files_state, query_all, replay, run_test

CASES = []


def case(f):
    CASES.append(f)
    return f


def refused(r, what):
    check(r["ok"] is False and r["problems"] and r["problems"][0]["reason"], "%s was not refused with a reason: %s" % (what, json.dumps(r)[:400]))
    return r["problems"][0]


def shorten(x):
    s = x if isinstance(x, str) else repr(x)
    return s if len(s) < 90 else s[:60] + "... (%d)" % len(s)


def raw(p, line, may_close=False):
    """Sends bytes as one line. Answers the reply, or None when the host closed the connection."""
    c = p.connect("raw")
    try:
        c.send_raw(line + b"\n")
        r = c.read_reply()
        check(c.call("overview")["ok"], "the connection is of no use after %s" % shorten(line))
        return r
    except Gone as e:
        check(may_close and "timed out" not in str(e), "no answer to %s: %s" % (shorten(line), e))
    finally:
        c.close()


def do(p, *commands, **more):
    c = p.connect("somebody")
    r = c.apply(*commands, **more)
    c.close()
    return r


def memory_mb(p):
    return int(subprocess.run(["ps", "-o", "rss=", "-p", str(p.process.pid)], capture_output=True, text=True).stdout or 0) // 1024


@case
def broken_json(p):
    for line in [b"", b"{", b"}", b"null", b"[]", b"42", b'"hello"', b"{}", b"\0\0\0", b"\xff\xfe\xfa", b'{"id":1,"method":"overview"', b'{"id":1,"method":"overview"}}',
                 b'{"id":1}', b'{"method":"overview"}', b'{"id":1,"method":"overview","params":}', b"GET / HTTP/1.1", b'{"id":1,"id":2,"method":7}']:
        if line == b"":
            c = p.connect("raw")
            c.send_raw(b"\n\n\n")
            time.sleep(0.05)
            check(p.alive(), "empty lines end the host")
            c.close()
            continue
        r = raw(p, line)
        refused(r, shorten(line))


@case
def wrong_envelope(p):
    for message in [{"id": -1, "method": "overview"}, {"id": 1.5, "method": "overview"}, {"id": "1", "method": "overview"}, {"id": 2**64, "method": "overview"},
                    {"id": 1, "method": None}, {"id": 1, "method": "apply", "params": {}, "request": 5}]:
        refused(raw(p, json.dumps(message).encode()), json.dumps(message))


@case
def unknown_methods(p):
    c = p.connect("somebody")
    for m in ["", "Overview", "apply ", "../apply", "x" * 5000, "\0", "shutdown", "stop;"]:
        refused(c.call(m), "method " + shorten(m))
    c.close()


@case
def no_hello_first(p):
    c = Connection(p, "", hello=False)
    c.send_raw(b'{"id":1,"method":"apply","params":{"commands":[{"do":"scene.create","scene":"scenes/rude"}]}}\n')
    refused(c.read_reply(), "a change before hello")
    c.close()
    for params in [{}, {"protocol": 1}, {"protocol": 99, "name": "x", "kind": "human"}, {"protocol": -1, "name": "x", "kind": "human"},
                   {"protocol": 1, "name": 5, "kind": "human"}, {"protocol": 1, "name": "x", "kind": "human", "base": 10**9}]:
        c = Connection(p, "", hello=False)
        r = c.call("hello", params)
        if params.get("base") is None:
            refused(r, "hello with %s" % params)
        c.close()
    # Nobody but the host itself may be `disk`: the history would lie about where a change came from.
    c = Connection(p, "", hello=False)
    r = c.call("hello", {"protocol": 1, "name": "disk", "kind": "disk"})
    if r["ok"]:
        r = c.apply({"do": "scene.create", "scene": "scenes/as-disk"})
        check(not r["ok"], "a client may call itself `disk`")
    c.close()


@case
def wrong_types(p):
    c = p.connect("somebody")
    for method, params in [("apply", {}), ("apply", {"commands": "x"}), ("apply", {"commands": {"do": "scene.create"}}), ("apply", {"commands": [1]}), ("apply", {"commands": [[]]}),
                           ("apply", {"commands": [None]}), ("apply", {"commands": [{}]}), ("apply", {"commands": [{"do": 5}]}), ("apply", {"commands": [{"do": "scene.create", "scene": 5}]}),
                           ("apply", {"commands": [{"do": "scene.create", "scene": "scenes/t", "extra": 1}]}), ("apply", {"commands": [], "label": 5}),
                           ("apply", {"commands": [], "dry_run": "yes"}), ("apply", {"commands": [], "base_revision": -1}), ("apply", {"commands": [], "what": 1}),
                           ("apply", {"commands": [{"do": "entity.create", "name": "x", "scene": "scenes/main", "components": [1]}]}),
                           ("apply", {"commands": [{"do": "entity.create", "name": "x", "scene": "scenes/main", "components": {"Light": 5}}]}),
                           ("apply", {"commands": [{"do": "entity.create", "name": "x", "scene": "scenes/main", "components": {"Light": {"intensity": "bright"}}}]}),
                           ("apply", {"commands": [{"do": "entity.create", "name": "x", "scene": "scenes/main", "components": {"Transform": {"position": [1, 2]}}}]}),
                           ("apply", {"commands": [{"do": "project.set", "set": {"name": 5}}]}), ("apply", {"commands": [{"do": "project.set", "set": {"format": 9}}]}),
                           ("query", {"limit": "x"}), ("query", {"near": 5}), ("query", {"where": [{"field": "Light.intensity", "op": "~", "value": 1}]}), ("query", {"detail": "everything"}),
                           ("query", {"near": {"position": [1], "radius": 1}}), ("query", {"where": [{"field": "nonsense", "value": 1}]}),
                           ("history", {"action": "explode"}), ("history", {"revision": "last"}), ("history", {"revision": -1}), ("history", {"action": "show"}), ("describe", {"names": "Light"})]:
        refused(c.call(method, params), "%s %s" % (method, params))
    c.send_raw(b'{"id":77,"method":"apply","params":[1,2]}\n')
    refused(c.read_reply(), "params as a list")
    c.close()


@case
def strange_numbers(p):
    c = p.connect("somebody")
    big = 2**64 - 1
    for method, params in [("history", {"action": "show", "revision": big}), ("history", {"action": "undo", "revision": big}), ("history", {"action": "undo", "revision": 0}),
                           ("history", {"action": "redo", "revision": 0}), ("history", {"action": "restore", "revision": big}), ("history", {"action": "restore"}),
                           ("history", {"action": "compare", "from": big, "revision": 0}), ("history", {"action": "undo", "revision": 2**64}), ("history", {"action": "undo", "revision": 10**400})]:
        refused(c.call(method, params), "%s %s" % (method, shorten(params)))
    # These may be refused or answered, but must do neither harm nor nothing.
    for method, params in [("history", {"limit": big}), ("history", {"limit": 0}), ("history", {"before": 0}), ("history", {"before": big}), ("history", {"action": "compare", "from": 3, "revision": 1}),
                           ("query", {"limit": 0}), ("query", {"limit": big}), ("query", {"near": {"position": [0, 0, 0], "radius": -1}}), ("query", {"near": {"position": [1e308, 1e308, -1e308], "radius": 1e308}}),
                           ("query", {"after": "nobody"}), ("apply", {"commands": [], "base_revision": big})]:
        c.call(method, params)
    for text in ["1e999", "-1e999", "NaN", "Infinity", "0x10", "01", "1.", "-", "1e", "9" * 5000]:
        line = '{"id":5,"method":"apply","params":{"commands":[{"do":"component.set","entity":"lamp","type":"Light","set":{"intensity":%s}}]}}' % text
        r = raw(p, line.encode())
        if text not in ("9" * 5000,):
            refused(r, "intensity %s" % text)
    r = c.apply({"do": "component.set", "entity": "lamp", "type": "Light", "set": {"intensity": -0.0, "range": 1e-300, "angle": 1e38}})
    c.close()


@case
def deep_nesting(p):
    for depth in (100, 5000, 200000):
        for opening, closing in ((b"[", b"]"), (b'{"a":', b"}")):
            deep = opening * depth + (b"" if opening == b"[" else b"1") + closing * depth
            raw(p, deep, may_close=True)
            raw(p, opening * depth, may_close=True)
            for text in (b'{"id":1,"method":"apply","params":' + deep + b"}", b'{"id":1,"method":"apply","params":{"commands":' + deep + b"}}",
                         b'{"id":1,"method":"apply","params":{"commands":[{"do":"component.set","entity":"lamp","type":"Mesh","set":{"model":' + deep + b"}}]}}",
                         b'{"id":1,"method":"query","params":{"where":[{"field":"Mesh.model","value":' + deep + b"}]}}"):
                r = raw(p, text, may_close=True)
                if r is not None and b"apply" in text:
                    refused(r, "%d levels of nesting" % depth)


@case
def huge_lines(p):
    name = "n" * 3_000_000
    raw(p, json.dumps({"id": 1, "method": "apply", "params": {"commands": [{"do": "entity.create", "scene": "scenes/main", "name": name}], "dry_run": True}}).encode(), may_close=True)
    many = [{"do": "entity.create", "scene": "scenes/main", "name": "many %d" % n} for n in range(20000)]
    c = p.connect("somebody", timeout=60)
    try:
        c.apply(*many, dry_run=True)
    except Gone as e:
        check("timed out" not in str(e), "20000 commands in one request: no answer in 60 s")
    c.close()
    c = p.connect("endless")
    sent = 0
    try:
        while sent < 300 << 20:
            c.send_raw(b"x" * (1 << 20))
            sent += 1 << 20
        c.socket.settimeout(3)
        refused(c.read_reply(), "a line that never ends")
    except Gone as e:
        check("timed out" not in str(e), "a line that never ends: no refusal after %d MB, and the host holds %d MB" % (sent >> 20, memory_mb(p)))
    check(memory_mb(p) < 500, "a line that never ends: the host holds %d MB after %d MB" % (memory_mb(p), sent >> 20))
    c.close()


@case
def half_a_line_then_silence(p):
    silent = [p.connect("silent %d" % n) for n in range(5)]
    for c in silent:
        c.send_raw(b'{"id":9,"method":"over')
    began = time.time()
    check(do(p, {"do": "component.set", "entity": "lamp", "type": "Light", "set": {"range": 7}}, label="meanwhile")["ok"], "refused")
    check(time.time() - began < 5, "silent clients hold up the others for %.1f s" % (time.time() - began))
    for c in silent:
        c.send_raw(b'view"}\n')
        check(c.read_reply()["ok"], "the second half of a line was not understood")
        c.close()
    c = p.connect("slow typist")
    for b in b'{"id":10,"method":"overview"}\n':
        c.send_raw(bytes([b]))
        time.sleep(0.002)
    check(c.read_reply()["id"] == 10, "a request byte by byte was not understood")
    c.send_raw(b"".join(b'{"id":%d,"method":"overview"}\n' % n for n in range(200, 400)))
    check([c.read_reply()["id"] for _ in range(200)] == list(range(200, 400)), "200 requests at once: replies missing or out of order")
    c.close()


@case
def leaving_in_the_middle(p):
    before = len(p.journal())
    for n in range(100):
        c = p.connect("leaver")
        line = json.dumps({"id": 2, "method": "apply", "request": "leave-%d" % n, "params": {"commands": [{"do": "component.set", "entity": "lamp", "type": "Light", "set": {"range": 1000 + n}}]}}).encode() + b"\n"
        c.send_raw(line if n % 2 else line[: len(line) // 2])
        c.close()
    check(do(p, {"do": "component.set", "entity": "lamp", "type": "Light", "set": {"range": 5}})["ok"], "refused")
    made = [x["request"] for x in p.journal()[before:] if x["request"].startswith("leave")]
    check(all(int(m[6:]) % 2 for m in made) and len(set(made)) == len(made), "half a request was carried out: %s" % made)


@case
def hundreds_of_connections(p):
    """The host may have 256 files open, as macOS allows by default."""
    crowd = []
    try:
        for n in range(400):
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            s.settimeout(0.5)
            crowd.append(s)
            try:
                s.connect(str(next(p.run.glob("*.sock"))))
            except (OSError, StopIteration):
                break
        reached = len(crowd)
        time.sleep(0.5)
        before = cpu_seconds(p)
        time.sleep(1)
        check(cpu_seconds(p) - before < 0.5, "with %d connections the host is busy all the time" % reached)
    finally:
        for s in crowd:
            s.close()
    time.sleep(0.2)
    check(do(p, {"do": "component.set", "entity": "lamp", "type": "Light", "set": {"range": 6}}, label="after the crowd")["ok"], "refused after the crowd left")
    served = []

    def one(n):
        c = p.connect("crowd %d" % n, wait=20)
        if c.apply({"do": "entity.create", "name": "crowd %d" % n, "scene": "scenes/main"})["ok"]:
            served.append(n)
        c.close()
    threads = [threading.Thread(target=one, args=(n,)) for n in range(150)]
    for t in threads:
        t.start()
    for t in threads:
        t.join(30)
    check(len(served) == 150, "150 clients at once: only %d were served" % len(served))


def cpu_seconds(p):
    text = subprocess.run(["ps", "-o", "time=", "-p", str(p.process.pid)], capture_output=True, text=True).stdout.strip()
    minutes, seconds = text.split(":")[-2:]
    return int(minutes) * 60 + float(seconds)


@case
def a_subscriber_that_never_reads(p):
    deaf = p.connect("deaf")
    check(deaf.call("subscribe")["ok"], "subscribe refused")
    c, slowest = p.connect("busy"), 0
    for n in range(500):
        began = time.time()
        r = c.apply({"do": "component.set", "entity": "lamp", "type": "Mesh", "set": {"model": "assets/%d-%s.glb" % (n, "m" * 80000)}})
        slowest = max(slowest, time.time() - began)
        check(r["ok"], "refused: %r" % r["problems"])
    check(slowest < 10, "a subscriber that does not read holds up others for %.1f s" % slowest)
    kept = 0
    try:
        while kept < 100 << 20:
            kept += len(deaf.socket.recv(1 << 20)) or 1 << 40
    except OSError:
        pass
    check(kept > 1 << 40, "the host kept %d MB for a subscriber that does not read" % (kept >> 20))
    c.close()
    deaf.close()


@case
def paths_that_lead_out(p):
    c = p.connect("somebody")
    for path in ["scenes/../../x", "../x", "/tmp/x", "scenes//x", "scenes/", "", ".", "..", "scenes/.", "scenes/..", "scenes/a/../../../x", "scenes/x\0y", "scenes/x\ny",
                 "scenes/a\\b", "~/x", "scenes/x#y", "scenes/x@y", "scenes/x:y", "scenes/.engine", "scenes/é", "scenes/a b", "scenes/-/", "file:///x", "C:\\x", "prefabs/../scenes/x"]:
        refused(c.apply({"do": "scene.create", "scene": path}), "scene.create " + shorten(path))
        refused(c.apply({"do": "prefab.create", "entity": "lamp", "prefab": path}), "prefab.create " + shorten(path))
        refused(c.apply({"do": "scene.delete", "scene": path}), "scene.delete " + shorten(path))
    c.close()


@case
def links_that_lead_out(p):
    """A link in the project, made by hand or by Git, must not become a way to write outside."""
    out = p.home / "outside"
    os.symlink(out, p.root / "scenes" / "linked")
    os.symlink(out / "file.scene.json", p.root / "scenes" / "one-file.scene.json")
    time.sleep(1.2)
    do(p, {"do": "scene.create", "scene": "scenes/linked/new"})
    do(p, {"do": "entity.create", "name": "through a link", "scene": "scenes/linked/theirs"})
    do(p, {"do": "entity.create", "name": "through a link", "scene": "scenes/one-file"})
    do(p, {"do": "scene.delete", "scene": "scenes/linked/theirs"})
    time.sleep(1.2)
    (p.root / "scenes" / "linked").unlink()
    if (p.root / "scenes" / "one-file.scene.json").is_symlink():
        (p.root / "scenes" / "one-file.scene.json").unlink()
    time.sleep(1.2)


@case
def names_that_meet_on_disk(p):
    """macOS and Windows take `Hall` and `hall` for the same file. Two scenes must not end up in one."""
    a = do(p, {"do": "scene.create", "scene": "scenes/Hall"}, {"do": "entity.create", "name": "in the first", "scene": "scenes/Hall"})
    b = do(p, {"do": "scene.create", "scene": "scenes/hall"}, {"do": "entity.create", "name": "in the second", "scene": "scenes/hall"})
    time.sleep(1.5)
    if a["ok"] and b["ok"]:
        names = " ".join(f.read_text() for f in (p.root / "scenes").glob("[Hh]all.scene.json"))
        check("in the first" in names and "in the second" in names, "scenes/Hall and scenes/hall were both accepted, but share one file. One of them is lost")


@case
def very_long_names(p):
    c = p.connect("somebody")
    refused(c.apply({"do": "scene.create", "scene": "scenes/" + "x" * 65}), "a scene name of 65 letters")
    refused(c.apply({"do": "scene.create", "scene": "scenes/" + "x" * 100000}), "a scene name of 100000 letters")
    # Every part is short, but no file system takes the whole.
    path = "scenes/" + "/".join(["y" * 60] * 40)
    r = c.apply({"do": "scene.create", "scene": path})
    time.sleep(1)
    check(not r["ok"] or (p.root / (path[:200])).exists() and in_files(p, path), "a scene path of %d letters was accepted, but there is no file" % len(path))
    if r["ok"]:
        c.apply({"do": "scene.delete", "scene": path})
    r = c.apply({"do": "entity.create", "name": "long " + "z" * 200000, "scene": "scenes/main"}, label="l" * 200000, request="q" * 200000)
    if r["ok"]:
        check(c.apply({"do": "entity.create", "name": "again", "scene": "scenes/main"}, request="q" * 200000)["result"]["revision"] == r["result"]["revision"], "a long request id was not recognized")
    c.close()


def in_files(p, scene):
    try:
        return (p.root / (scene + ".scene.json")).exists()
    except OSError:
        return False


@case
def odd_unicode(p):
    c = p.connect("n\u0000a\nm\u2028e \U0001f600")
    names = ["tab\there", "line\nbreak", "return\r\nboth", "nul\0inside", "\u2028\u2029", "\u202eback", "e\u0301", "\U0001f468\u200d\U0001f469\u200d\U0001f467", "\ufeffbom", "\ufffe\uffff",
             '"quotes" and \\ back\\', "</script>", "$HOME ${x} $$", "a#b", "a@b:c/d", " ", "\x7f\x1b[31m", "\ud7ff\ue000\U0010ffff"]
    for n in names:
        r = c.apply({"do": "entity.create", "name": n, "scene": "scenes/main"}, label=n, request="uni-" + n)
        if r["ok"]:
            again = c.apply({"do": "entity.create", "name": n, "scene": "scenes/main"}, label=n, request="uni-" + n)
            check(again["ok"] and again["result"]["revision"] == r["result"]["revision"], "the request id %r was not recognized" % n)
            [e] = [e for e in p.journal()[-1]["edits"] if e["key"].endswith("@name")]
            check(json.loads(e["after"]) == n, "the name %r became %r" % (n, json.loads(e["after"])))
        else:
            refused(r, "the name %r" % n)
    c.close()
    for bad in [rb'"\ud800"', rb'"\udc00\ud800"', rb'"\uZZZZ"', rb'"\x41"', b'"\xc3\x28"', b'"\xed\xa0\x80"', b'"\xf5\x80\x80\x80"', b'"a\nb"', b'"a\0b"']:
        c = p.connect("raw")
        c.send_raw(b'{"id":3,"method":"apply","params":{"commands":[{"do":"entity.rename","entity":"lamp","name":' + bad + b"}]}}\n")
        r = c.read_reply()
        if r["ok"]:
            p.journal_path.read_bytes().decode("utf-8")
            check(c.call("history", {"action": "undo"})["ok"], "undo refused")
        c.close()


@case
def dry_runs_leave_nothing(p):
    before = p.journal_path.read_bytes()
    c = p.connect("somebody")
    for _ in range(3):
        r = c.apply({"do": "scene.create", "scene": "scenes/dry"}, {"do": "entity.create", "name": "dry", "scene": "scenes/dry"}, dry_run=True, request="dry")
        check(r["ok"] and r["result"].get("dry_run") is True, "a dry run was refused: %r" % r)
    c.call("history", {"action": "restore", "revision": 1, "dry_run": True})
    r = c.apply({"do": "scene.create", "scene": "scenes/half"}, {"do": "entity.create", "name": "x", "scene": "scenes/nowhere"})
    refused(r, "a request whose second command is wrong")
    check(r["problems"][0].get("command") == 1, "the refusal does not say which command: %r" % r)
    check(p.journal_path.read_bytes() == before, "a dry run or a refusal is in the journal")
    r = c.apply({"do": "scene.create", "scene": "scenes/dry"}, request="dry")
    check(r["ok"] and not r["result"].get("dry_run"), "after a dry run, the real request with the same id does nothing: %r" % r)
    c.close()


@case
def many_hosts_at_once(p):
    q = Project("Race")
    hosts = [q.spawn() for _ in range(12)]
    time.sleep(1.5)
    left = [h for h in hosts if h.poll() is None]
    for h in hosts:
        if h.poll() is None:
            q.process = h
    try:
        check(len(left) == 1, "12 hosts started at once: %d stayed" % len(left))
        check(all(h.returncode == 0 for h in hosts if h.poll() is not None), "a host that was not needed did not end with 0")
        check(do(q, {"do": "scene.create", "scene": "scenes/a"})["ok"], "refused")
    finally:
        for h in left:
            h.kill()
            h.wait()
    r = Project("Idle", idle_ms=700).start()
    c = r.connect("stays")
    time.sleep(1.6)
    check(r.alive(), "the host left while somebody was connected")
    c.close()
    time.sleep(2.5)
    check(not r.alive(), "the host is still there 2.5 s after the last connection, with an idle time of 0.7 s")


def test():
    p = Project("Abuse")
    outside = p.home / "outside"
    outside.mkdir()
    empty = json.dumps({"format": 1, "entities": {}}, indent=2) + "\n"
    for f in ("theirs.scene.json", "file.scene.json"):
        (outside / f).write_text(empty)
    p.start(max_files=256)
    check(do(p, {"do": "scene.create", "scene": "scenes/main"}, {"do": "project.set", "set": {"main_scene": "scenes/main"}},
             {"do": "entity.create", "name": "lamp", "scene": "scenes/main", "components": {"Light": {}, "Mesh": {}}})["ok"], "setup refused")

    def surroundings():
        return {str(f.relative_to(p.home)): f.read_bytes() for f in outside.rglob("*") if f.is_file()} | {"files": sorted(f.name for f in p.home.iterdir())}

    failures, around = [], surroundings()
    for f in CASES:
        try:
            pid = p.process.pid
            try:
                f(p)
            finally:
                time.sleep(0.05)
                check(p.alive(), "the host died (exit %s): %s" % (p.process.poll(), p.log()[-300:]))
            c = p.connect("health", wait=3, timeout=3)
            check(c.call("overview")["ok"] and c.hello["result"]["pid"] == pid, "the host is not well afterwards")
            c.close()
            now = surroundings()
            check(now == around, "something outside the project changed: %s" % [k for k in set(now) | set(around) if now.get(k) != around.get(k)])
        except Exception as e:
            failures.append("%s: %s" % (f.__name__, e if isinstance(e, (Failed, Gone)) else repr(e)))
            around = surroundings()
            if not p.alive():
                p.start(max_files=256)

    # After all that: the journal, the files and a fresh host still tell the same story.
    try:
        c = p.connect("reader")
        first = query_all(c)
        c.close()
        p.stop()
        changes = p.journal()
        check_same(replay(changes), files_state(p.root), "journal against files")
        p.start(max_files=256)
        c = p.connect("reader")
        check(query_all(c) == first, "a fresh host answers differently")
        c.close()
        p.stop()
    except Exception as e:
        failures.append("at the end: %s" % (e if isinstance(e, (Failed, Gone)) else repr(e)))
    check(not failures, "%d of %d cases:\n      - %s" % (len(failures), len(CASES), "\n      - ".join(failures)))
    return "%d cases, %d changes in the journal" % (len(CASES), len(changes))


if __name__ == "__main__":
    run_test(test)
