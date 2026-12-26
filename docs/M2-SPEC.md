# Milestone 2: picture and editor

What gets built, precisely. The reasons are in [DESIGN.md](DESIGN.md), the base it stands on in
[M1-SPEC.md](M1-SPEC.md). Binding for everybody who works on it.

## 1. What a person gets

`engine open` (or `engine editor`) opens one window on a project:

- **Hierarchy** left: the scene's objects as a tree, search, show and hide, rename, drag to another parent.
- **Viewport** centre: the scene, lit. Click selects, the gizmo moves, turns and scales, with snapping.
- **Inspector** right: every component and field of the selection, made from the schemas, so a game's own components work too.
- **Bottom**: files (scenes, prefabs, models), activity (who changed what, one-click undo), console (problems).
- **Command palette** (Cmd K): every command of the registry with a form made from its schema.
- A change made by an agent or in the terminal shows at once, and the changed object is marked with the author's name.

Colour says what is active or selected and nothing else. Panels are told apart by tone and space, not by lines and boxes.
No typed arrows and no emoji; icons are SF Symbols through `v.system_symbol`. No em dash in texts.

## 2. How it fits together

```
host  --tree-->  mirror (a copy of the project, kept current)  -->  stage (what to draw)  -->  render (pixels)
                      |                                               |
                      +--> editor panels                              +--> observe (picture and labelled list)
editor / terminal / agent  --apply-->  host
```

| Package | Purpose | Needs |
|---|---|---|
| `mirror` | A client's own copy of the project tree, kept current with `tree` | client, doc |
| `asset` | Models and images on the CPU: built-in shapes, glTF, the cache | core |
| `render` | Draws a `render.Frame` offscreen. All SDL code is here | asset |
| `stage` | Project copy to `render.Frame`; cameras, picking, gizmo maths, framing, `observe` | mirror, render, asset |
| `editor` | The window | all of the above, `ui` |

The editor never writes files and never changes its copy itself: every change is a command to the host, as from anyone else.
While something is dragged, the editor shows it with an override in `stage`, and sends one command on release: one undo step.

## 3. New host method

`tree`, params `{"since": N}` (0 or left out: everything): `{"revision": R, "schema": text or null, "keys": [[key, value or null, rev], ..]}`, all keys touched after
revision N. `value` is the JSON text as JSON. `null` means deleted. `schema` is the text of the project's `schema.json`.

## 4. New component fields

- `Mesh`: `metallic` (0), `roughness` (1), `glow` (0). `color` and `roughness` multiply the model's own, `metallic` takes the larger, `glow` adds light of the colour.
- `Sky` (new, one per scene): `top`, `horizon`, `ground` colours, `strength`, `fog` (metres until half hidden, 0 is none).
  Without a Sky, the surroundings follow the colour and strength of the suns, so a scene lit by a weak moon is a night.

## 5. Models

- `Mesh.model` is a built-in shape or a file in `assets/`. A model file is one object, however many parts it has.
- **Import** (`engine import FILE [as=name]`, the tool `asset_import`, the editor's button or a dropped file) reads the file in its own
  process, copies it into `assets/` as a single `.glb` or as the file with its neighbours, writes the cache, and answers size, parts, materials and warnings.
  Nothing is copied when the file is damaged. An existing name is refused unless `replace=true`.
- Cache: `.engine/cache/<hash of content and version>.model`. Always safe to delete. A model edited outside is read again.
- A missing or damaged model draws as a plain grey-pink cube and is listed as a problem.

## 6. Observe

`engine look` and the tool `observe`: a picture and a labelled list of the same frame.

- From: the scene's active camera, or `from` and `at` (points or entities), or `view` = `top`, `front`, `side`, `all`.
- List: every visible entity with name, id, place on the picture, distance, size in the world, share of its pixels that
  show. It comes from the hidden id picture, so it matches exactly. Parts of a prefab copy are listed under the copy.
- The agent tool returns the picture as an image and the list as text. The terminal writes a PNG file.

## 7. Parity

Every command has an editor control (at least the palette form) and an agent route. A test walks the registry and fails when one
is missing. Every editor action that changes the project goes through `apply`, `history` or `import`.

## 8. Targets, to be measured

60 frames per second at 1080p with 2,000 visible objects, a shadowed sun and 16 lights. A change made elsewhere shows within 100 ms.
An idle editor uses almost no processor time: it draws only when something changed.
