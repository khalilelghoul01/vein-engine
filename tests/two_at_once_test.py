"""Two clients and a text editor change the same scene file for half a minute.

What is guaranteed:
- A client's write is refused when somebody else changed the same field after the last revision that client was told
  about. The refusal says what the field is now. So a client never overwrites something it could not have known.
- A text editor cannot be refused. It loads the whole file and later writes the whole file, so an editor that held an
  old copy also puts back the old values of everything that changed since. The engine cannot know that this was not
  meant. It takes the file as it is and records every field that differs from the last text it wrote or read as
  one change by `disk`, with the value before and after. So a client's change can be replaced by an editor's old
  copy, but never silently: the history shows it, and undoing that change brings the client's value back.
- What a client changed after the host last wrote the file is not in the text the host compares with, so an
  editor's save does not touch it.
- While the file is broken (half written, or a mistake in it), the host does not write to it, and refuses changes to that
  scene with the reason. Everybody goes on reading the last good version, and the person's next good save counts.
- Not guaranteed: two saves of the same field faster than the host looks (twice a second). It sees only the second. The
  editor here waits until its save is in the history before it touches the same field again.

- Not guaranteed: an editor that opened the file without emptying it, and writes into it only after the host has swapped it
  and looked at what came out. It writes into a file that is no longer there, and nobody can notice.

Before the half minute, an editor saves at the very moment the host swaps the file, with faults.c inside the host: before
the swap, after it, both, half before and half after, with a broken text, and with the host dying 1, 2, 3... steps later.

The test keeps its own record of every answer and every save, and compares it with the journal.
"""
import concurrent.futures, json, os, random, re, threading, time
from engine_client import Failed, Gone, Project, check, check_same, faults, files_state, keys_of, replay, run_test

SECONDS, ENTITIES = 30, 4
FIELDS = ("intensity", "range", "angle")
SCENE, FILE = "scenes/shared", "scenes/shared.scene.json"
numbers = iter(range(1000, 10**9))
lock = threading.Lock()


def fresh():
    """A value nobody used before, so that it can be found again."""
    with lock:
        return next(numbers)


class Loop(threading.Thread):
    def __init__(self, project, halt):
        super().__init__(daemon=True)
        self.p, self.halt, self.error = project, halt, None

    def run(self):
        try:
            self.work()
        except Exception as e:
            self.error = e


class Client(Loop):
    def __init__(self, project, halt, name, kind, ids):
        super().__init__(project, halt)
        self.name_, self.kind, self.ids = name, kind, ids
        self.accepted, self.refused, self.undos, self.replies, self.shut_out = [], [], 0, [], []

    def work(self):
        c = self.p.connect(self.name_, self.kind)
        known = c.revision
        while not self.halt.is_set():
            entity = random.choice(self.ids)
            values = {f: fresh() for f in random.sample(FIELDS, random.choice([1, 1, 2]))}
            more, base, began = {}, known, time.time()
            if random.random() < 0.15:
                base = more["base_revision"] = max(1, known - random.randrange(12))
            if random.random() < 0.05:
                r, keys = c.call("history", {"action": "undo"}), None
                self.undos += r["ok"]
            else:
                keys = {"%s#%s:Light/%s" % (SCENE, entity, f): v for f, v in values.items()}
                r = c.apply({"do": "component.set", "entity": entity, "type": "Light", "set": values}, **more)
                if r["ok"]:
                    self.accepted.append((r["result"]["revision"], base, keys))
                elif any("cannot be used" in q["reason"] for q in r["problems"]):
                    self.shut_out.append((began, time.time(), r["problems"]))
                else:
                    self.refused.append((r["revision"], base, keys, r["problems"]))
            own = r["result"]["revision"] if r["ok"] else None
            self.replies.append((known, r["revision"], own, [n["revision"] for n in r["news"]]))
            known = r["revision"]
            # Sometimes a client is quick, sometimes it thinks, so that the others get in between.
            time.sleep(random.choice([0, 0.005, 0.05, 0.2]))
        c.close()


class Editor(Loop):
    """Loads the file, changes one number, holds on to it for a while, and saves the way editors do."""

    def __init__(self, project, halt):
        super().__init__(project, halt)
        self.saves, self.broken, self.ways, self.unsettled = [], 0, {}, []
        self.path = project.root / FILE

    def load(self):
        while True:
            text = self.path.read_text()
            if text:
                return json.loads(text)
            time.sleep(0.001)

    def write(self, way, text):
        if way == "rename":
            other = self.path.with_name(".shared.swp")
            other.write_text(text)
            os.rename(other, self.path)
        elif way == "in place":
            self.path.write_text(text)
        else:
            with open(self.path, "w") as f:
                half = random.randrange(len(text))
                f.write(text[:half])
                f.flush()
                time.sleep(random.choice([0, 0.002, 0.02, 0.1]))
                f.write(text[half:])

    def work(self):
        while not self.halt.is_set():
            scene = self.load()
            key, value = self.change(scene)
            time.sleep(random.choice([0, 0, 0.05, 0.5, 1.2]))
            way = random.choice(["rename", "rename", "in place", "in two halves"])
            began = time.time()
            if random.random() < 0.2:
                self.leave_broken(way, scene)
            text = json.dumps(scene, indent=2) + "\n"
            self.saves.append((key, value, way, time.time(), keys_of(SCENE, text)))
            self.ways[way] = self.ways.get(way, 0) + 1
            self.write(way, text)
            self.wait_for(key, value, way)
            self.unsettled.append((began, time.time()))

    def change(self, scene):
        id = random.choice(list(scene["entities"]))
        field, value = random.choice(FIELDS), fresh()
        scene["entities"][id]["components"]["Light"][field] = value
        return "%s#%s:Light/%s" % (SCENE, id, field), value

    def leave_broken(self, way, scene):
        good = json.dumps(scene, indent=2)
        text = random.choice([good[: random.randrange(1, len(good) - 2)], good.replace('"intensity"', '"intensty"', 1), good.replace(": ", ": oops ", 1)])
        self.write("in place" if way != "rename" else way, text)
        self.broken += 1
        time.sleep(random.uniform(0.1, 1.2))
        end, now = time.time() + 1, self.path.read_text()
        # The host may have swapped its text in and is about to notice and swap back. That takes an instant.
        while now != text and time.time() < end:
            time.sleep(0.01)
            now = self.path.read_text()
        check(now == text, "the host wrote over a broken file. The person's text:\n%s\nis now:\n%s" % (text[:300], now[:300]))

    def wait_for(self, key, value, way):
        end, seen = time.time() + 6, 0
        while time.time() < end:
            for c in self.p.journal()[seen:]:
                seen += 1
                if c["kind"] == "disk" and any(e["key"] == key and e["after"] == str(value) for e in c["edits"]):
                    return
            time.sleep(0.02)
        raise Failed("an editor's save (%s) of %s = %d is not in the history after 6 s. The file now says %r"
                     % (way, key, value, keys_of(SCENE, self.path.read_text()).get(key)))


class Watcher(Loop):
    """Hears of every change, once and in order."""

    def work(self):
        c = self.p.connect("watcher", "human", timeout=0.3)
        self.first, self.heard = c.revision + 1, []
        check(c.call("subscribe")["ok"], "subscribe refused")
        self.ready = True
        while not self.halt.is_set():
            try:
                c.events.append(c.read_line())
            except Exception as e:
                if "timed out" not in str(e):
                    raise
        self.heard = [e["change"]["revision"] for e in c.events if e["event"] == "change"]
        c.close()


def save_in_the_instant(library, how, broken, steps):
    """A client changes `one`, and a person saves `two` while the host swaps the file."""
    where = "saves %s%s in the instant of the swap%s" % (how, ", broken" if broken else "", ", the host killed %d steps later" % steps if steps else "")
    p = Project("Instant")
    plan = p.home / "plan"
    p.env.update(DYLD_INSERT_LIBRARIES=str(library), INSTANT_FILE=str(plan), KILL_AT="0")
    p.start()
    c = p.connect("one")
    lamps = [{"do": "entity.create", "name": n, "scene": SCENE, "components": {"Light": {"intensity": 1}}} for n in ("one", "two")]
    check(c.apply({"do": "scene.create", "scene": SCENE}, *lamps)["ok"], "refused")
    path = p.root / FILE
    while not path.exists():
        time.sleep(0.01)
    time.sleep(0.05)
    scene = json.loads(path.read_text())
    ids = {e["name"]: id for id, e in scene["entities"].items()}
    texts = []
    for n in range(len(how)):
        scene["entities"][ids["two"]]["components"]["Light"]["intensity"] = 7 + n
        texts.append(json.dumps(scene, indent=2) + ("oops" if broken else ""))
    ready = p.home / "ready"
    ready.write_text("%s %d\n" % (how, steps) + "\0".join(texts))
    os.rename(ready, plan)
    check(c.apply({"do": "component.set", "entity": "one", "type": "Light", "set": {"intensity": 2}}, request="mine")["ok"], "refused")
    end = time.time() + 10
    while plan.exists() and time.time() < end:
        time.sleep(0.005)
    check(not plan.exists(), where + ": the host never swapped the file")
    time.sleep(0.15)
    c.close()
    lived = p.alive()
    if not lived:
        p.start(wait=0)
    if broken:
        time.sleep(0.7)
        now = path.read_text()
        check(now == texts[-1], "%s: the person's text is gone, the file says:\n%s" % (where, now[:300]))
        path.write_text(now.replace("oops", ""))
    try:
        c = p.connect("one", wait=2)
        c.call("overview")
        c.close()
        p.stop(wait=2)
    except (Failed, Gone):
        time.sleep(0.1)
        check(lived and p.process.poll() == -9, where + ": the host does not answer\n" + p.log())
    if p.process.returncode == -9:
        lived = False
        p.start()
        p.stop()
    changes = p.journal()
    state = replay(changes)
    check_same(state, files_state(p.root), where + ": journal against files")
    key = "%s#%s:Light/intensity"
    saved = [e["after"] for x in changes if x["kind"] == "disk" for e in x["edits"] if e["key"] == key % (SCENE, ids["two"])]
    check(saved == [str(7 + n) for n in range(len(how))], "%s: the history has the values %s of the person" % (where, saved))
    check([x["request"] for x in changes].count("mine") == 1, where + ": the client's change is not there once")
    one, two = state[key % (SCENE, ids["one"])], state[key % (SCENE, ids["two"])]
    # A save after the swap was made from the old text, so it puts the old value of `one` back, on record.
    check(two == 6 + len(how) and one == (1 if how[-1] in "aA" else 2), "%s: `one` is %s and `two` is %s" % (where, one, two))
    p.remove()


def saves_in_the_instant():
    library, failures = faults(Project("Library").home), []

    def one(what):
        try:
            save_in_the_instant(library, *what)
        except Failed as e:
            failures.append(str(e))

    ways = [("b", False), ("B", False), ("a", False), ("A", False), ("BA", False), ("ba", False), ("B", True), ("b", True)]
    # The half of a save cannot be finished by a dead process, so there nobody is killed.
    runs = [("h", False, 0)] + [way + (steps,) for way in ways for steps in range(16)]
    with concurrent.futures.ThreadPoolExecutor(16) as pool:
        list(pool.map(one, runs))
    check(not failures, "%d saves in the instant of a swap failed:\n      - %s" % (len(failures), "\n      - ".join(failures[:8])))
    return len(runs)


def test():
    instants = saves_in_the_instant()
    p = Project("Two")
    p.start()
    c = p.connect("setup")
    r = c.apply({"do": "scene.create", "scene": SCENE}, *[
        {"do": "entity.create", "name": "lamp %d" % n, "scene": SCENE, "components": {"Light": {f: fresh() for f in FIELDS}}} for n in range(ENTITIES)])
    check(r["ok"], "setup refused: %r" % r)
    ids = [m["entity"] for m in r["result"]["made"]]
    end = time.time() + 5
    while not (p.root / FILE).exists() and time.time() < end:
        time.sleep(0.01)
    check((p.root / FILE).exists(), "the scene file is not there 5 s after the change")

    halt, late = threading.Event(), threading.Event()
    clients = [Client(p, halt, "Ann", "human", ids), Client(p, halt, "bot", "agent", ids)]
    editor, watcher = Editor(p, halt), Watcher(p, late)
    everybody = clients + [editor, watcher]
    watcher.start()
    time.sleep(0.2)
    for t in clients + [editor]:
        t.start()
    end = time.time() + SECONDS
    while time.time() < end and not any(t.error for t in everybody):
        time.sleep(0.1)
    halt.set()
    for t in clients + [editor]:
        t.join(20)
    time.sleep(1.2)
    late.set()
    watcher.join(5)
    for t in everybody:
        if t.error:
            raise t.error
    check(p.alive(), "the host died\n" + p.log())
    p.stop()

    changes = p.journal()
    state = replay(changes)
    check_same(state, files_state(p.root), "journal against files")
    touched = {}
    for x in changes:
        for e in x["edits"]:
            touched.setdefault(e["key"], []).append((x["revision"], x["by"], json.loads(e["after"]) if e["after"] is not None else None))

    def last(key, upto):
        """Who changed a field last, up to and including a revision."""
        return [t for t in touched[key] if t[0] <= upto][-1]

    replaced = 0
    for t in clients:
        for revision, base, keys in t.accepted:
            x = changes[revision - 1]
            wrote = {e["key"]: json.loads(e["after"]) for e in x["edits"]}
            check(x["by"] == t.name_ and wrote == keys, "%s was told that revision %d wrote %r, the journal says %r" % (t.name_, revision, keys, wrote))
            for key in keys:
                rev, by, value = last(key, revision - 1)
                check(by == t.name_ or rev <= base, "revision %d by %s silently replaced %s = %r by %s (revision %d): %s knew only revision %d"
                      % (revision, t.name_, key, value, by, rev, t.name_, base))
                replaced += last(key, len(changes))[0] != revision
        for revision, base, keys, problems in t.refused:
            check(len(problems) > 0, "refused without a reason")
            right = False
            for key in keys:
                rev, by, value = last(key, revision)
                right = right or (by != t.name_ and rev > base and any(json.dumps(value) in re.findall(r"It is now (\S+)", q["reason"]) for q in problems))
            check(right, "%s (knew revision %d) was refused at revision %d for %r, but the answer has not the value in effect: %r. The history: %r"
                  % (t.name_, base, revision, keys, problems, {k: last(k, revision) for k in keys}))
        for began, ended, problems in t.shut_out:
            check(any(a < ended and began < b for a, b in editor.unsettled), "%s was refused because of a broken file, but nobody was saving: %r" % (t.name_, problems))
        for before, after, own, news in t.replies:
            others = [n for n in range(before + 1, after + 1) if changes[n - 1]["by"] != t.name_]
            check([n for n in others if n not in news] == [], "%s went from revision %d to %d and was told about %s, not about %s" % (t.name_, before, after, news, others))

    saved = {(k, v) for save in editor.saves for k, v in save[4].items()}
    disk = [x for x in changes[1:] if x["kind"] == "disk" and x["revision"] > r["revision"]]
    put_back = 0
    for x in disk:
        for e in x["edits"]:
            check((e["key"], json.loads(e["after"] or "null")) in saved, "revision %d by `disk` made %s %s, but no save said that" % (x["revision"], e["key"], e["after"]))
        put_back += len(x["edits"]) - 1
    check(watcher.heard == list(range(watcher.first, len(changes) + 1)), "a subscriber heard of revisions %s... (%d), but %d to %d happened"
          % (watcher.heard[:20], len(watcher.heard), watcher.first, len(changes)))
    accepted, refused = sum(len(t.accepted) for t in clients), sum(len(t.refused) for t in clients)
    check(accepted > 50 and refused > 5 and len(editor.saves) > 10 and editor.broken > 0, "too little happened to prove anything: %d %d %d %d" % (accepted, refused, len(editor.saves), editor.broken))
    return "%d saves in the instant of a swap. %d writes accepted (%d replaced later), %d conflicts refused, %d editor saves %s in %d changes by disk, %d old values put back by them, %d times broken (%d writes refused meanwhile), %d undos" % (
        instants, accepted, replaced, refused, len(editor.saves), json.dumps(editor.ways), len(disk), put_back, editor.broken, sum(len(t.shut_out) for t in clients), sum(t.undos for t in clients))


if __name__ == "__main__":
    run_test(test)
