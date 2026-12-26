"""A small client for the engine's line protocol, and what the tests share.

ENGINE (or the first argument) is the path of the `engine` program. Every project gets its own
temporary folder and its own VEIN_RUN, so nothing here touches a real project.
"""
import json, os, pathlib, shutil, signal, socket, subprocess, sys, tempfile, time, traceback

HERE = pathlib.Path(__file__).resolve().parent


def engine_path():
    path = sys.argv[1] if len(sys.argv) > 1 else os.environ.get("ENGINE", "")
    if not path or not os.access(path, os.X_OK):
        sys.exit("usage: ENGINE=/path/to/engine python3 %s" % sys.argv[0])
    return os.path.abspath(path)


class Gone(Exception):
    """The host closed the connection or did not answer in time."""


class Failed(Exception):
    """The engine broke a promise."""


def check(ok, message):
    if not ok:
        raise Failed(message)


class Project:
    """A temporary project and its host process."""

    every = []

    def __init__(self, name="test", idle_ms=60000, env=None, copy_of=None, files=None):
        self.home = pathlib.Path(os.path.realpath(tempfile.mkdtemp(prefix="eng-")))
        self.root = self.home / "project"
        self.run = self.home / "run"
        self.run.mkdir(mode=0o700)
        if copy_of:
            shutil.copytree(copy_of, self.root, symlinks=True)
        else:
            for d in ("scenes", "prefabs"):
                (self.root / d).mkdir(parents=True)
            (self.root / "project.json").write_text(json.dumps({"format": 1, "name": name}, indent=2) + "\n")
        for path, text in (files or {}).items():
            (self.root / path).write_text(text)
        self.env = dict(os.environ, VEIN_RUN=str(self.run), VEIN_IDLE_MS=str(idle_ms), **(env or {}))
        self.process = None
        Project.every.append(self)

    @property
    def journal_path(self):
        return self.root / ".engine" / "journal.jsonl"

    def spawn(self, max_files=None):
        def limit():
            import resource
            resource.setrlimit(resource.RLIMIT_NOFILE, (max_files, max_files))
        with open(self.home / "host.log", "ab") as log:
            return subprocess.Popen([engine_path(), "host", "--project", str(self.root)], env=self.env, cwd="/",
                                    stdin=subprocess.DEVNULL, stdout=log, stderr=log, start_new_session=True,
                                    preexec_fn=limit if max_files else None)

    def start(self, wait=10, max_files=None):
        self.process = self.spawn(max_files)
        if wait:
            self.connect("starter", wait=wait).close()
        return self

    def alive(self):
        return self.process is not None and self.process.poll() is None

    def kill(self):
        if self.alive():
            os.kill(self.process.pid, signal.SIGKILL)
        self.process.wait()

    def stop(self, wait=10):
        """Asks the host to finish its files and waits until it has."""
        c = self.connect("stopper", wait=wait)
        c.call("stop")
        c.close()
        try:
            self.process.wait(15)
        except subprocess.TimeoutExpired:
            raise Failed("the host did not exit within 15 s of `stop`")

    def connect(self, name, kind="script", base=None, wait=10, timeout=20):
        end = time.time() + wait
        while True:
            try:
                return Connection(self, name, kind, base, timeout)
            except (OSError, Gone) as e:
                if time.time() > end:
                    raise Failed("no host answers after %s s: %r\n%s" % (wait, e, self.log()))
                time.sleep(0.005)

    def log(self):
        path = self.home / "host.log"
        return path.read_text(errors="replace")[-2000:] if path.exists() else ""

    def journal(self):
        """The changes in the journal. A last line without its line end does not count."""
        data = self.journal_path.read_bytes() if self.journal_path.exists() else b""
        return [json.loads(line) for line in data.split(b"\n")[:-1]]

    def remove(self):
        if self.alive():
            self.kill()
        shutil.rmtree(self.home, ignore_errors=True)


class Connection:
    def __init__(self, project, name, kind="script", base=None, timeout=20, hello=True):
        self.socket = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.socket.settimeout(timeout)
        self.buffer, self.next, self.events = b"", 1, []
        found = list(project.run.glob("*.sock"))
        if len(found) != 1:
            self.socket.close()
            raise Gone("%d sockets in %s" % (len(found), project.run))
        try:
            self.socket.connect(str(found[0]))
            if hello:
                params = {"protocol": 1, "name": name, "kind": kind}
                if base is not None:
                    params["base"] = base
                self.hello = self.call("hello", params)
                self.revision = self.hello["revision"]
        except BaseException:
            self.socket.close()
            raise

    def send_raw(self, data):
        try:
            self.socket.sendall(data)
        except OSError as e:
            raise Gone(repr(e))

    def read_line(self):
        while b"\n" not in self.buffer:
            try:
                more = self.socket.recv(1 << 16)
            except OSError as e:
                raise Gone(repr(e))
            if not more:
                raise Gone("closed")
            self.buffer += more
        line, self.buffer = self.buffer.split(b"\n", 1)
        return json.loads(line)

    def read_reply(self):
        while True:
            message = self.read_line()
            if "event" not in message:
                return message
            self.events.append(message)

    def call(self, method, params=None, request=""):
        """One request, one reply. Raises Gone when the host went away in between."""
        n, self.next = self.next, self.next + 1
        message = {"id": n, "method": method, "params": params or {}, "request": request}
        self.send_raw(json.dumps(message).encode() + b"\n")
        reply = self.read_reply()
        check(reply["id"] == n, "reply %r answers request %d" % (reply["id"], n))
        self.revision = reply["revision"]
        return reply

    def apply(self, *commands, request="", **more):
        return self.call("apply", dict(commands=list(commands), **more), request)

    def close(self):
        self.socket.close()


# What the files and the journal mean, worked out here a second time so that the engine is not its own judge.

def doc_of(path):
    for folder, ending in (("scenes/", ".scene.json"), ("prefabs/", ".prefab.json")):
        if path.startswith(folder) and path.endswith(ending):
            return path[: -len(ending)]


def keys_of(doc, text):
    """Every key and value of one scene or prefab file. Values are Python values."""
    out = {doc: True}
    for id, e in json.loads(text)["entities"].items():
        out["%s#%s" % (doc, id)] = e is not None
        for name, v in (e or {}).items():
            if name != "components":
                out["%s#%s@%s" % (doc, id, name)] = v
                continue
            for kind, fields in v.items():
                out["%s#%s:%s" % (doc, id, kind)] = fields is not None
                for field, value in (fields or {}).items():
                    out["%s#%s:%s/%s" % (doc, id, kind, field)] = value
    return out


def files_state(root):
    out = {"project@" + k: v for k, v in json.loads((root / "project.json").read_text()).items() if k != "format"}
    for folder in ("scenes", "prefabs"):
        for path in (root / folder).rglob("*.json"):
            doc = doc_of(str(path.relative_to(root)))
            if doc:
                out.update(keys_of(doc, path.read_text()))
    return out


def replay(changes, upto=None):
    """The state the journal describes. Fails on a gap, and on an edit that does not start where the last one ended."""
    state = {}
    for i, c in enumerate(changes[:upto]):
        check(c["revision"] == i + 1, "line %d of the journal holds revision %s" % (i + 1, c["revision"]))
        for e in c["edits"]:
            before = None if e.get("before") is None else json.loads(e["before"])
            check(state.get(e["key"]) == before, "revision %d says %s was %r, but it was %r"
                  % (c["revision"], e["key"], before, state.get(e["key"])))
            if e.get("after") is None:
                state.pop(e["key"], None)
            else:
                state[e["key"]] = json.loads(e["after"])
    return state


def check_same(a, b, what):
    for key in sorted(set(a) | set(b)):
        check(a.get(key) == b.get(key), "%s: %s is %r in the first and %r in the second" % (what, key, a.get(key), b.get(key)))


def query_all(c, **more):
    """Every entity with every value, page after page."""
    out, after = [], ""
    while True:
        r = c.call("query", dict(detail="full", limit=200, after=after, **more))
        check(r["ok"], "query refused: %r" % r)
        out.append(r["result"])
        after = (r["result"] or {}).get("next") or ""
        if not after:
            return out


def faults(folder):
    """Builds faults.c, the library that makes a host fail at chosen moments."""
    out = folder / "faults.dylib"
    done = subprocess.run([os.environ.get("BLOOD_CC", "/usr/bin/clang"), "-dynamiclib", "-o", str(out), str(HERE / "faults.c")], capture_output=True, text=True)
    check(done.returncode == 0, "faults.c does not compile: " + done.stderr)
    return out


def run_test(test):
    """Runs one test and prints one line, or what went wrong."""
    began = time.time()
    name = pathlib.Path(sys.argv[0]).stem
    try:
        said = test()
    except Exception as e:
        if not isinstance(e, Failed):
            traceback.print_exc()
        for p in Project.every:
            if p.alive():
                p.kill()
        kept = " ".join(str(p.home) for p in Project.every if p.home.exists())
        print("FAIL  %-18s %3.0f s  %s\n      kept for a look: %s" % (name, time.time() - began, e, kept))
        sys.stdout.flush()
        os._exit(1)
    for p in Project.every:
        p.remove()
    print("ok    %-18s %3.0f s  %s" % (name, time.time() - began, said))
