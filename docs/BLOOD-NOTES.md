# Writing Blood 0.0.23: what cost us time

Setup for every shell: `export PATH="$HOME/.blood/bin:$PATH" BLOOD_CC=/usr/bin/clang`. The source of exactly this release is
[the tag v0.0.23 of Blood](https://github.com/anomalyco/blood/tree/v0.0.23): `std/`, `pkg/`, `docs/`, `examples/` and `skills/blood/`. Newer versions differ.
Working examples of our own: `core/`, `doc/`, `command/`.

- `blood check` for everything, `blood test PACKAGE`, `blood test 'package.test name'`, `blood build engine -o PATH`. A new dependency needs
  `blood pkg lock`. Output of `dbg(x)` shows only when the test fails, and `dbg` takes its value: clone what you still need.
- No `/* */`. Reserved: `where`, and package names `cli`, `std`, `bind`, `abi`, `ws`. `$$` is a dollar sign in a string.
- `catch` arms look like `core.Refused { problems } => ...`. `try call()` gives a `Result`. `try { ... } catch { ... }` handles. `match try f() { .Ok(_) => .. .Err(e) => .. }`, never `if try f() is ..`.
- `?` in tests is only for failures. For an Option: `let .Some(x) = e else { assert false; return }`.
- `.None` and `.Some` need a known type: `let x: Option<str> = ...`, or `Option.Some("x")` in a comparison.
- A closure in the head of `if` or `match` needs parentheses: `if (xs.find_index { x => .. }) is .None`. Closures that capture cannot be stored in a variable.
- `T.f()` with several trait bounds is written `Trait.f<T>()`. `view T` into an owned field needs `.clone()` or `.to_owned()`.
- `Vec` has no `join`: `std.text.join(v, ", ")`. `Map.get` fails with NotFound, use `??` or `get_view`.
- `std.bytes.of_str(s)`, `std.text.from_utf8(bytes)`. For a byte buffer use `Vec<u8>`.
- `std.json`: `Value.parse`, `Value.encode(v)`, `std.json.encode(x)`, `std.json.decode<T>(text)`, `v.get_view("k")`, `v.at_view(i)`, `as_str`, `as_f64`. `raw` fields hold JSON text.
- A struct holding a `std.os.Fd` is linear: `Vec.new_linear`, `push_linear`, `drain_with`, `defer`, `errdefer`.
- System calls, all under `std.sys`: `Unix.listen_with_mode/connect/accept`, `Net.send/recv_upto/set_nonblocking/close`,
  `Poll.open/register/modify/deregister/wait` with `Token { raw }`, `Interest.of(.Readable).with(.Writable)`,
  `Fs.read_text/write_atomic/open/write_all/sync/truncate/size/lock(fd, FlockMode)/exchange/rename/list/stat/make_dir_all/create_dir_mode/resolve`,
  `spawn_io(Command, SpawnOptions { detached })` with `IoChild.detach()`, `Process.self_path/pid/ignore_sigpipe`, `Random.bytes(n)`. `Fs.exists` can fail.
- A package whose namespace holds `main` may hold nothing else public to build from: `blood build engine` fails with "expected exactly one build entry". Keep `main` alone.
- Two `blood test` runs in the same folder at once break each other's cache. Copy the folder, or run them one after the other.

Windows and `ui`:

- An open menu or cover that fills the window keeps the window's own `v.key` away. Declare Escape again inside the cover.
- While the window's edge is dragged, `draw` does not run: the last boxes are only placed again. Use `.Fill`, not sizes counted from the window.
- File windows need an open `ui.Window` (it may be hidden), or they fail with "no app". The one for folders cannot make a new folder; the one for saving can.
- `ui.SurfaceMode.Headless {}` draws and takes screenshots without a window. A changed size must also be sent as `EV_RESIZE`.
- `ui.Window.screenshot` leaves out the Mac's window buttons. `screencapture -o -x -l<window id>` shows them.
- `ui.desktop.Host.Live` is the layer for `provide`, not `ui.desktop.Host`. A test gets services with `provide { std.sys.Host } { ... }` inside.
- Every folder that is built in gets its own compile cache of 100 to 700 MB in `~/.cache/blood/v1/ws`; nothing clears it. The file `origin` in each names the folder. Reuse one working copy, and remove its cache when the copy is done.
