#!/usr/bin/env python3
"""Writes stage/columns.blood: one column for every kind of component that stands in `Parts` in stage/scene.blood.
Run it after a component came or went:  python3 tools/columns.py"""
import re, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
text = (root / 'stage/scene.blood').read_text()
body = text[text.index('pub struct Parts {'):]
kinds = re.findall(r'pub ([a-z_]+): Option<(core\.\w+)>', body[:body.index('\n}')])
out = ['/// The components of a scene, one column for each kind. Written by tools/columns.py from `Parts`: change that, not this file.', 'namespace stage', '',
       '/// Every component of every entity. `all.mesh.rows` are all meshes, `all.mesh.who` whose they are, and `all.mesh.of(i)` is that of thing i.',
       'pub struct Columns {']
out += [f'    pub {k}: ecs.Column<{t}> = ecs.Column<{t}> {{}}' for k, t in kinds]
out += ['}', '', '/// Gives thing `i` exactly these components.', 'pub fn Columns.give(mut c: Columns, i: u64, move p: Parts) {']
out += [f'    if move p.{k} is .Some(v) {{ c.{k}.put(i, v) }} else {{ let _ = c.{k}.lose(i) }}' for k, t in kinds]
out += ['}', '', '/// All that thing `i` has, as one value.', 'pub fn Columns.parts(c: Columns, i: u64) -> Parts {', '    Parts {']
out += [f'        {k}: c.{k}.get(i)' for k, t in kinds]
out += ['    }', '}', '', '/// Gives the things from `first` on what the things of `from` have, in the same order.', 'fn Columns.copy_all(mut c: Columns, from: Columns, first: u64) {']
out += [f'    c.{k}.copy_all(from.{k}, first)' for k, t in kinds]
out += ['}', '', '/// Takes everything from the things from `first` to before `end`.', 'fn Columns.bare(mut c: Columns, first: u64, end: u64) {']
out += [f'    c.{k}.bare(first, end)' for k, t in kinds]
out += ['}', '', '/// The rows in the order of the things again, where some came and went.', 'pub fn Columns.tidy(mut c: Columns) {']
out += [f'    c.{k}.tidy()' for k, t in kinds]
out += ['}', '', '/// Whether thing `i` has the same as thing `j` of `other`.', 'pub fn Columns.same(c: Columns, i: u64, other: Columns, j: u64) -> bool {']
out += [f'    if !c.{k}.same(i, other.{k}, j) {{ return false }}' for k, t in kinds]
out += ['    true', '}', '', '/// Gives thing `i` what thing `j` of `from` has, and nothing else.', 'pub fn Columns.copy_one(mut c: Columns, i: u64, from: Columns, j: u64) {']
out += [f'    c.{k}.copy_one(i, from.{k}, j)' for k, t in kinds]
out += ['}', '', '/// How many components there are in all, and how many bytes they take.', 'pub fn Columns.size(c: Columns) -> (u64, u64) {', '    let n: u64 = 0', '    let bytes: u64 = 0']
out += [f'    n += c.{k}.len(); bytes += c.{k}.bytes()' for k, t in kinds]
out += ['    (n, bytes)', '}', '', '/// How many of each kind there are, by the names people know.', 'pub fn Columns.count(c: Columns) -> Vec<(str, u64)> {', '    let out: Vec<(str, u64)> = []']
out += [f'    if c.{k}.len() > 0 {{ out.push(("{t[5:]}", c.{k}.len())) }}' for k, t in kinds]
out += ['    out', '}', '']
(root / 'stage/columns.blood').write_text('\n'.join(out))
print(len(kinds), 'kinds')
