"""Kills the host at random moments under load, and checks that no confirmed change is lost or made twice.

Every change carries its own mark as label and as request id. A client that gets no answer asks again with the same
id. Half of the kills are also power cuts: what the host had not flushed of its journal is thrown away.
Then a short scenario is repeated, with the host killed before its first, second, third... step that
changes a file or sends an answer, until it gets through. That covers every gap between two steps. Where a kill left
a half finished file behind, the start after it is killed in the same way, at each of its own steps.
Afterwards: files edited while the host is dead, the journal's last line cut at every kind of place, and a damaged line in the middle.
"""
import collections, concurrent.futures, json, os, random, threading, time
from engine_client import Failed, Gone, Project, check, check_same, faults, files_state, query_all, replay, run_test

SECONDS, KILLS, CLIENTS = 28, 40, 5


class Client(threading.Thread):
    def __init__(self, project, n, stop):
        super().__init__(daemon=True)
        self.p, self.n, self.me, self.halt = project, n, "client-%d" % n, stop
        self.random = random.Random(n)
        self.confirmed, self.refused, self.sent, self.repeats, self.error = {}, {}, {}, 0, None
        self.mine, self.count, self.connection, self.base = [], 0, None, None

    def ask(self, method, params, mark):
        """Sends a change until there is an answer, always with the same id."""
        self.sent[mark] = method
        first, end = True, time.time() + 40
        while True:
            try:
                if self.connection is None:
                    self.connection = self.p.connect(self.me, base=self.base, wait=30)
                if not first:
                    self.repeats += 1
                reply = self.connection.call(method, params, request=mark)
                self.base = reply["revision"]
                break
            except Gone:
                first = False
                if self.connection:
                    self.connection.close()
                self.connection = None
                check(time.time() < end, "%s got no answer in 40 s" % mark)
        if reply["ok"]:
            self.confirmed[mark] = reply["result"]["revision"]
        else:
            self.refused[mark] = reply["problems"]
        return reply["ok"]

    def step(self):
        self.count += 1
        mark, r = "%s-%d" % (self.me, self.count), self.random.random()
        number = self.n * 100000 + self.count
        scene = self.random.choice(["scenes/shared", "scenes/of-%d" % self.n])
        create = {"do": "entity.create", "name": mark, "scene": scene, "components": {"Light": {"intensity": number}}}
        if r < 0.4 or not self.mine:
            if self.ask("apply", {"commands": [create], "label": mark}, mark):
                self.mine.append(mark)
        elif r < 0.7:
            self.ask("apply", {"label": mark, "commands": [{"do": "component.set", "entity": self.random.choice(self.mine),
                                                            "type": "Light", "set": {"range": number}}]}, mark)
        elif r < 0.8:
            name = self.mine.pop(self.random.randrange(len(self.mine)))
            self.ask("apply", {"label": mark, "commands": [{"do": "entity.delete", "entity": name}]}, mark)
        elif r < 0.9:
            self.ask("history", {"action": "undo"}, mark)
        elif r < 0.95:
            scene = "scenes/extra-%s" % mark
            if self.ask("apply", {"label": mark, "commands": [{"do": "scene.create", "scene": scene}, dict(create, scene=scene)]}, mark):
                self.count += 1
                mark = "%s-%d" % (self.me, self.count)
                self.ask("apply", {"label": mark, "commands": [{"do": "scene.delete", "scene": scene}]}, mark)
        else:
            self.ask("apply", {"label": mark, "commands": [{"do": "prefab.create", "entity": self.mine[-1], "prefab": "prefabs/" + mark}]}, mark)

    def run(self):
        try:
            while not self.halt.is_set():
                self.step()
        except Exception as e:
            self.error = e


def kill_under_load():
    p = Project("Crash")
    flushed = p.home / "flushed"
    p.env.update(DYLD_INSERT_LIBRARIES=str(faults(p.home)), POWER_LOSS_FILE=str(flushed))
    p.start()
    c = p.connect("setup")
    r = c.apply(*[{"do": "scene.create", "scene": s} for s in ["scenes/shared"] + ["scenes/of-%d" % n for n in range(CLIENTS)]])
    check(r["ok"], "setup refused: %r" % r)
    check(flushed.exists(), "a change was confirmed before the journal was ever flushed")
    c.close()
    before_load = len(p.journal())

    halt, kills, cuts, thrown = threading.Event(), 0, 0, 0
    clients = [Client(p, n, halt) for n in range(CLIENTS)]
    for t in clients:
        t.start()
    end, pick = time.time() + SECONDS, random.Random()
    while (time.time() < end or kills < KILLS) and not any(t.error for t in clients):
        time.sleep(pick.uniform(0, 0.08) if pick.random() < 0.25 else pick.uniform(0.1, 1.1))
        if pick.random() < 0.1:
            p.stop()
        else:
            check(p.alive(), "the host died by itself (%s)\n%s" % (p.process.poll(), p.log()))
            p.kill()
            kills += 1
            if pick.random() < 0.5 and p.journal_path.exists():
                cuts += 1
                keep, size = int(flushed.read_text()), p.journal_path.stat().st_size
                if keep < size:
                    thrown += 1
                    os.truncate(p.journal_path, keep)
        p.start(wait=0)
    halt.set()
    for t in clients:
        t.join(60)
        if t.error:
            raise t.error
        check(not t.is_alive(), "%s never got its last answer" % t.me)

    c = p.connect("reader")
    first = [c.call("overview")["result"], query_all(c), c.call("history", {"limit": 50})["result"]]
    c.close()
    p.stop()
    changes = p.journal()
    state = replay(changes)
    check_same(state, files_state(p.root), "journal against files")
    disk = [x["revision"] for x in changes[before_load:] if x["kind"] == "disk"]
    check(not disk, "changes by `disk` that nobody made, at revisions %s" % disk[:10])

    requests = collections.Counter(x["request"] for x in changes if x.get("request"))
    labels = collections.Counter(x["label"] for x in changes if x.get("label", "").startswith("client-"))
    twice = [m for counter in (requests, labels) for m, n in counter.items() if n > 1]
    check(not twice, "made twice: %s" % twice[:10])
    confirmed = {m: r for t in clients for m, r in t.confirmed.items()}
    for mark, revision in confirmed.items():
        check(revision <= len(changes) and changes[revision - 1].get("request") == mark,
              "%s was confirmed as revision %d, but the journal has %s there" % (mark, revision, changes[revision - 1] if revision <= len(changes) else "nothing"))
    for t in clients:
        for mark, why in t.refused.items():
            check(mark not in requests, "%s was refused (%r), but it is in the journal" % (mark, why))
        undos = sum(1 for x in changes if x["by"] == t.me and x["what"] == "undo")
        check(undos == sum(1 for m in t.confirmed if t.sent[m] == "history"), "%s: %d undos in the journal, not what was confirmed" % (t.me, undos))
    refused = sum(len(t.refused) for t in clients)
    check(len(confirmed) > 5 * refused, "%d refusals for %d changes, the test does not test much: %r"
          % (refused, len(confirmed), [w for t in clients for w in t.refused.values()][:3]))

    p.start()
    c = p.connect("reader")
    again = [c.call("overview")["result"], query_all(c), c.call("history", {"limit": 50})["result"]]
    c.close()
    for a, b, what in zip(first, again, ("overview", "query", "history")):
        check(a == b, "%s answers differently after a restart:\n%s\n%s" % (what, json.dumps(a)[:1500], json.dumps(b)[:1500]))
    p.stop()
    check(p.journal() == changes, "opening the project again changed the journal")
    p.kept = "%d kills, %d of them power cuts (%d threw something away), %d changes confirmed, %d refused, %d requests sent again" % (
        kills, cuts, thrown, len(confirmed), refused, sum(t.repeats for t in clients))
    return p


def kill_at_step(library, n, unfinished):
    """The scenario with a kill before step n. Answers whether the host got through without reaching it."""
    p = Project("Step")
    p.env.update(DYLD_INSERT_LIBRARIES=str(library), KILL_AT=str(n))
    p.start(wait=0)
    survived, edited, c, base = True, False, None, None
    file, other = p.root / "scenes/a.scene.json", p.root / "scenes/b.scene.json"

    def ask(method, params, mark):
        nonlocal survived, c, base
        end = time.time() + 15
        while True:
            try:
                if c is None:
                    c = p.connect("one", base=base, wait=0.02 if survived else 10)
                r = c.call(method, params, request=mark)
                base = r["revision"]
                check(r["ok"], "killed before step %d: %s refused: %r" % (n, mark, r["problems"]))
                return
            except (Gone, Failed) as e:
                if isinstance(e, Failed) and p.alive() and "no host answers" not in str(e):
                    raise
                check(time.time() < end, "killed before step %d: no answer to %s" % (n, mark))
                if c:
                    c.close()
                c = None
                revive()

    def revive():
        nonlocal survived
        if not p.alive():
            check(survived, "killed before step %d: the host died again\n%s" % (n, p.log()))
            check(p.process.returncode == -9, "killed before step %d: the host ended with %s" % (n, p.process.returncode))
            survived = False
            p.env.pop("KILL_AT")
            if list(p.root.rglob("*.next")):
                q = Project(copy_of=p.root)
                unfinished.append((n, q, edited and sum(x["by"] == "disk" for x in q.journal()) < 2))
            p.start()

    def settle(ready):
        """Waits until the files show the change, whoever has to write them."""
        end = time.time() + 10
        while not ready():
            revive()
            check(time.time() < end, "killed before step %d: the files were not brought up to date" % n)
            time.sleep(0.01)
        time.sleep(0.05)
        revive()

    def says(text):
        return lambda: file.exists() and text in file.read_text()

    def light(name, **fields):
        return {"commands": [{"do": "component.set", "entity": name, "type": "Light", "set": fields}]}

    def lamp(name):
        return {"do": "entity.create", "name": name, "scene": "scenes/a", "components": {"Light": {"intensity": 1}}}

    ask("apply", {"commands": [{"do": "scene.create", "scene": "scenes/a"}, lamp("one"), lamp("two")]}, "create")
    settle(says("two"))
    ask("apply", light("one", intensity=2), "set")
    settle(says('"intensity": 2'))
    edited = True
    file.write_text(file.read_text().replace('"intensity": 1', '"intensity": 7'))
    ask("apply", light("one", range=3), "after the edit")
    settle(says('"range": 3'))
    ask("apply", {"commands": [{"do": "scene.create", "scene": "scenes/b"}]}, "second")
    settle(other.exists)
    ask("apply", {"commands": [{"do": "scene.delete", "scene": "scenes/b"}]}, "delete")
    settle(lambda: not other.exists())
    ask("history", {"action": "undo"}, "undo")
    settle(other.exists)
    if c:
        c.close()
    try:
        p.stop()
    except (Failed, Gone) as e:
        time.sleep(0.1)
        check(survived and not p.alive(), "killed before step %d: stopping failed: %s\n%s" % (n, e, p.log()))
    if p.process.returncode != 0:
        revive()
        p.stop()
    changes = p.journal()
    made = [x["request"] or x["by"] for x in changes]
    check(made == ["disk", "create", "set", "disk", "after the edit", "second", "delete", "undo"], "killed before step %d: the history is %s" % (n, made))
    state = replay(changes)
    check_same(state, files_state(p.root), "killed before step %d: journal against files" % n)
    check(sorted(v for k, v in state.items() if "Light/" in k) == [2, 3, 7], "killed before step %d: the values are %r" % (n, state))
    left = [str(f.relative_to(p.root)) for f in p.root.rglob("*") if f.name.endswith((".engine-tmp", ".tmp", ".next")) or "kept" in f.parts]
    check(not left, "killed before step %d: left behind for good: %s" % (n, left))
    p.remove()
    return survived


def kill_the_recovery(library, n, dead, edit_waits):
    """Starts a project that was left half finished, with a kill before the 1st, 2nd... step of the start."""
    before, m, survived = dead.journal(), 0, False
    while not survived:
        m += 1
        check(m < 200, "recovering after step %d takes 200 steps" % n)
        p = Project(copy_of=dead.root)
        p.env.update(DYLD_INSERT_LIBRARIES=str(library), KILL_AT=str(m))
        p.start(wait=0)
        try:
            p.stop(wait=1)
            survived = p.process.returncode == 0
        except (Failed, Gone):
            pass
        if not survived:
            check(p.process.wait(5) == -9, "the host ended by itself: " + p.log())
            p.env.pop("KILL_AT")
            p.start()
            p.stop()
        where = "killed before step %d, then before step %d of the next start" % (n, m)
        changes = p.journal()
        check(changes[: len(before)] == before, where + ": the history changed")
        new = [x for x in changes[len(before):]]
        check(len(new) == edit_waits, "%s: %s" % (where, "an outside edit that nobody made: %r" % [(e["key"], e["before"], e["after"]) for x in new for e in x["edits"]][:3] if new else "the outside edit is lost"))
        check_same(replay(changes), files_state(p.root), where + ": journal against files")
        p.remove()
    dead.remove()
    return m


def kill_at_every_step():
    p = Project("Library")
    library = faults(p.home)
    failures, unfinished = [], []

    def through(n):
        try:
            return kill_at_step(library, n, unfinished)
        except Failed as e:
            failures.append(str(e))

    def recovered(what):
        try:
            return kill_the_recovery(library, *what)
        except Failed as e:
            failures.append(str(e))

    n = 1
    with concurrent.futures.ThreadPoolExecutor(16) as pool:
        while not any(list(pool.map(through, range(n, n + 24)))):
            check(n < 1000, "the scenario never got through: " + "; ".join(failures[:5]))
            n += 24
        twice = sum(m or 0 for m in pool.map(recovered, unfinished))
    check(not failures, "%d steps: %s" % (len(failures), "\n        ".join(failures[:12])))
    check(twice > 20, "only %d kills during a recovery" % twice)
    return n + 23, twice


def edit_while_dead(rounds=15):
    """Kill right after an answer, change a file while nobody runs, start again: both the answer and the edit hold."""
    p = Project("Dead")
    p.start()
    c = p.connect("one")
    c.apply({"do": "scene.create", "scene": "scenes/a"}, *[
        {"do": "entity.create", "name": n, "scene": "scenes/a", "components": {"Light": {"intensity": 0}}} for n in ("theirs", "mine")])
    scene = p.root / "scenes/a.scene.json"
    while "mine" not in (scene.read_text() if scene.exists() else ""):
        time.sleep(0.01)
    for n in range(1, rounds + 1):
        for i in range(random.randrange(1, 6)):
            r = c.apply({"do": "component.set", "entity": "theirs", "type": "Light", "set": {"intensity": n * 10 + i}})
            check(r["ok"], "round %d refused: %r" % (n, r))
        time.sleep(random.choice([0, 0, random.uniform(0, 0.3)]))
        p.kill()
        c.close()
        text = json.loads(scene.read_text())
        [e] = [e for e in text["entities"].values() if e["name"] == "mine"]
        e["components"]["Light"]["intensity"] = n * 1000
        scene.write_text(json.dumps(text, indent=2))
        p.start()
        c = p.connect("one")
        c.call("overview")
        state = replay(p.journal())
        lights = {state[k.split(":")[0] + "@name"]: v for k, v in state.items() if k.endswith(":Light/intensity")}
        check(lights == {"theirs": n * 10 + i, "mine": n * 1000}, "round %d: %r, but `theirs` was confirmed as %d and the file said %d for `mine`" % (n, lights, n * 10 + i, n * 1000))
    c.close()
    p.stop()
    check_same(replay(p.journal()), files_state(p.root), "journal against files")
    p.remove()
    return rounds


def small_project():
    p = Project("Tail")
    p.start()
    c = p.connect("one")
    check(c.apply({"do": "scene.create", "scene": "scenes/a"})["ok"], "refused")
    for n in range(20):
        check(c.apply({"do": "entity.create", "name": "e%d" % n, "scene": "scenes/a"}, request="r%d" % n)["ok"], "refused")
    c.close()
    p.stop()
    return p


def cut_last_line(cuts=40):
    """A crash in the middle of writing a line leaves the start of it. Only that line may go."""
    p = small_project()
    whole = p.journal_path.read_bytes()
    n = whole.count(b"\n")
    q = Project(copy_of=p.root)
    q.start()
    c = q.connect("one")
    c.apply({"do": "entity.create", "name": "torn", "scene": "scenes/a"}, request="torn")
    c.close()
    q.stop()
    line = q.journal_path.read_bytes()[len(whole):]
    places = [1, 2, len(line) - 2, len(line) - 1] + [random.randrange(1, len(line)) for _ in range(cuts - 4)]
    for at in places:
        q = Project(copy_of=p.root)
        with open(q.journal_path, "ab") as f:
            f.write(line[:at])
        q.start()
        c = q.connect("one")
        # Without its line end the line is not finished, but everything it says may be there. Then both answers are right.
        check(c.revision == n or (at == len(line) - 1 and c.revision == n + 1), "cut at byte %d: revision %d, not %d" % (at, c.revision, n))
        r = c.apply({"do": "entity.create", "name": "after", "scene": "scenes/a"}, request="after")
        check(r["ok"], "cut at byte %d: the next change is refused: %r" % (at, r))
        c.close()
        q.stop()
        changes = q.journal()
        check(q.journal_path.read_bytes().startswith(whole), "cut at byte %d: earlier lines changed" % at)
        check(changes[-1]["request"] == "after" and len(changes) == r["revision"], "cut at byte %d: the next change is not in the journal" % at)
        check(not any(x["kind"] == "disk" for x in changes[n:]), "cut at byte %d: an outside edit that nobody made" % at)
        check_same(replay(changes), files_state(q.root), "cut at byte %d: journal against files" % at)
        q.remove()
    p.remove()
    return len(places)


def damage_the_middle():
    """A damaged line that is not the last one: the host answers with the reason, and writes nothing at all."""
    p = small_project()
    lines = p.journal_path.read_bytes().split(b"\n")[:-1]
    m = len(lines) // 2
    ways = {
        "bytes overwritten": lines[:m] + [lines[m][:20] + b"\0\0\0\0" + lines[m][24:]] + lines[m + 1:],
        "half a line": lines[:m] + [lines[m][: len(lines[m]) // 2]] + lines[m + 1:],
        "a line missing": lines[:m] + lines[m + 1:],
        "a line twice": lines[:m] + [lines[m]] + lines[m:],
        "an empty line": lines[:m] + [b""] + lines[m:],
        "two lines glued": lines[:m] + [lines[m] + lines[m + 1]] + lines[m + 2:],
    }

    def everything(q):
        return {str(f.relative_to(q.root)): f.read_bytes() for f in q.root.rglob("*") if f.is_file() and f.name != "host.lock"}

    for way, damaged in ways.items():
        q = Project(copy_of=p.root)
        q.journal_path.write_bytes(b"\n".join(damaged) + b"\n")
        # An outside edit too: the host must not take it in, and must not put the file back.
        scene = q.root / "scenes/a.scene.json"
        scene.write_text(scene.read_text().replace('"e3"', '"changed outside"'))
        before = everything(q)
        q.start(wait=0)
        c = q.connect("one")
        check(not c.hello["ok"], "%s in the middle of the journal: the host opened it" % way)
        for method, params in (("overview", {}), ("apply", {"commands": [{"do": "scene.create", "scene": "scenes/b"}]}), ("history", {"action": "undo"})):
            r = c.call(method, params)
            check(not r["ok"] and r["problems"] and r["problems"][0]["reason"], "%s: `%s` was not refused with a reason: %r" % (way, method, r))
        time.sleep(0.7)
        c.call("stop")
        c.close()
        check(q.process.wait(15) == 0, "%s: the host ended with %s" % (way, q.process.returncode))
        after = everything(q)
        check(before == after, "%s: the host wrote to %s" % (way, [f for f in set(before) | set(after) if before.get(f) != after.get(f)]))
        q.remove()
    p.remove()
    return len(ways)


def test():
    parts = (kill_under_load, kill_at_every_step, edit_while_dead, cut_last_line, damage_the_middle)
    with concurrent.futures.ThreadPoolExecutor(len(parts)) as pool:
        running = [pool.submit(parts[0])]
        concurrent.futures.wait(running)  # Alone, because the others would leave it too little of the disk.
        running += [pool.submit(f) for f in parts[1:]]
    failures = ["%s: %s" % (f.__name__, r.exception()) for f, r in zip(parts, running) if r.exception()]
    check(not failures, "%d of %d parts:\n      - %s" % (len(failures), len(parts), "\n      - ".join(failures)))
    load, steps, dead, cuts, damaged = [r.result() for r in running]
    return "%s. Killed before each of the first %d steps, and %d times while recovering. %d edits while dead, %d cut tails, %d damaged journals" % (load.kept, *steps, dead, cuts, damaged)


if __name__ == "__main__":
    run_test(test)
