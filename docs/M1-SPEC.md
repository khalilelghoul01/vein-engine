# Milestone 1: project core and agent tools

What gets built, precisely. The reasons are in [DESIGN.md](DESIGN.md).

## 1. State: one tree of small values

The whole open project is a sorted list of keys, each holding one JSON value.

| Key | Value |
|---|---|
| `scenes/level-1` | `true`: the document exists |
| `scenes/level-1#k3f9x2ab7q` | `true`: the entity exists. `false`: removed from a prefab copy |
| `scenes/level-1#k3f9x2ab7q@name` | also `@parent`, `@prefab` |
| `scenes/level-1#k3f9x2ab7q:Light` | `true`: has the component. `false`: removed from a prefab copy |
| `scenes/level-1#k3f9x2ab7q:Light/intensity` | the field |
| `project@name` | a project setting |

Every command becomes a list of edits: key, value before, value after. Undo, conflicts, comparing, the
journal and crash recovery all work on edits, so none of them needs to know the commands.

Each key also remembers:
- **rev**: the last revision that touched it. Used for conflicts.
- **owner**: the change whose value is in effect. Undoing change 12 requires that 12 still owns every key it
  touched, and gives each key back to its previous owner. So an undo can itself be undone exactly.

Only values that were set are stored. A missing field takes its value from the prefab, then from the
component's default.

## 2. Files

```json
{
  "format": 1,
  "entities": {
    "k3f9x2ab7q": {
      "name": "Guard",
      "parent": "a81mm0c2xe",
      "prefab": "prefabs/enemy",
      "components": {
        "Transform": {
          "position": [4, 0, 2]
        }
      }
    }
  }
}
```

- Sorted by id. One field per line. Prefabs use the same format and have exactly one entity without a parent.
- An entity inside a placed prefab is written `copy.child`, and is stored only where it differs.
  `null` means removed from this copy.
- Unknown components are kept as they are and reported.
- The host writes files by itself shortly after each change. There is no separate save step.
- Component types come from Blood structs in `core/components.blood`, plus `schema.json` in the project for the
  game's own (written by the code build from milestone 3 on).

`.engine/` holds `journal.jsonl`, `base/` (the last file texts read or written) and `host.lock`. It is not in Git.

## 3. Commands

`project.set`, `scene.create`, `scene.delete`, `entity.create`, `entity.delete`, `entity.duplicate`, `entity.rename`,
`entity.reparent`, `component.add`, `component.set`, `component.remove`, `component.reset`, `prefab.create`,
`prefab.apply`, `prefab.detach`, `prefab.delete`. Placing a prefab is `entity.create` with `prefab`.

- Commands are one Blood type. The parser, the `describe` text and the schemas are all generated from it.
- An entity is named by id, by `$alias` from the same request, by a unique name, or fully as
  `scenes/level-1#Guard`.
- A request succeeds or fails as a whole. `dry_run` does everything except keep the result.
- A refusal lists problems: which command, where, why, and a fix.

## 4. History

- The journal line is written and flushed to disk before a change is confirmed.
- `undo` with no number takes the caller's own latest change. With a number it takes that change, whoever made it.
- Undo is refused, with both values, when someone later changed the same thing or built on it.
- `restore N` makes a new change that brings everything back to revision N.
- Every request carries an id. If the host dies after writing but before answering, the client asks again
  with the same id and gets the first result, not a second change.

## 5. Host

- One background program per project, started by the first tool or terminal command, gone after 30 idle seconds.
  A file lock guarantees there is only one. Clients talk to it over a private Unix socket in
  `~/.vein-engine/run/`.
- One thread, one request at a time, so changes have one order.
- A session's base revision is the last one it was told about, unless the request names one. A field changed by
  someone else after that refuses the write and returns the current value.
- Files are compared with `base/` before every request and twice a second. A difference is recorded as a change by `disk`.
  A broken file keeps the last good version in use and is never overwritten until it is fixed.
- Files are replaced by an atomic swap. If the swap brings out something unexpected, it was edited
  in that instant, and it is taken in as a change.

## 6. Entry points

- Terminal: `engine new`, `overview`, `describe`, `query`, `do`, `apply`, `history`, `undo`, `redo`, `compare`, `restore`,
  `watch`, `stop`, `mcp`.
- Agents: `project_overview`, `describe`, `query`, `apply`, `history`.

## 7. Tests

1. Random commands by several people, then undo everything: same project as at the start. The journal alone gives the same
   project too. Files written and read back give the same project.
2. Kill the host at random moments under load: every confirmed change is there, no change is there twice.
3. Two clients and a text editor at once: nothing is lost silently.

## Found while testing undo (binding)

- Taking a part out of a prefab also clears what copies had changed inside that part. Undo brings both back.
- Undo never restores something whose parent, scene or prefab is gone. It is refused, and the reason names the revision that removed it. In the order latest first, undo is never refused.
- After undos in another order a change can stay stuck for that reason. `restore` always works.

## Decided while building (binding)

- Ids are new when entities move into a prefab, so an id never names two things. The copy left behind keeps its id.
- Numbers that do not fit an `f32` are refused.
- A new host flushes the journal to disk before it answers anyone, so a line the previous host left unflushed is safe before it is confirmed.
- Nothing is written through a linked folder. Names that differ only in upper and lower case are refused.
- A project always keeps its name: restoring revision 0 through the host is refused.
- After a change, agents get one short line per difference. `history` with `show` has every value.
- `describe` works before a project exists.

## Known limits

- While a scene file is broken, commands that change that scene are refused, with the reason. Everything else goes on.
- Two saves of the same value between two looks of the host (twice a second) are one change: only the last is recorded.
- An editor that opens a scene file, waits, and writes into it only after the host has replaced it, loses that save without a trace.
  Editors that save by replacing the file, or in one go, are safe.
- The simulated power cut covers the journal, not scene files that were not flushed yet.
