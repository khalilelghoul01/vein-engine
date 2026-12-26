# Bugs found by the tests

One entry per bug: what goes wrong, the smallest way to see it, where it comes from. `open` until a test run on a newer version shows it gone.

## 1. A deleted scene comes back after a crash (host/files.blood) - fixed in the version of 20:09, retested

A confirmed `scene.delete` is taken back by a change of `disk` that nobody made. Found by `crash_test.py`, about one run in two.

`Host.write` deletes in this order: rename the file to the temporary name, `set_base(i, .None)`, remove the note, remove the
temporary file. Killed after `set_base` and before the note is gone, the disk holds: no file, no base, an empty note, the
temporary file with the old text. `Host.recover` then sees `out is .Some && out != base` (base is `.None`), takes the old text
for an outside edit, and links the file back. The next look records it as a change by `disk`.

Without killing: create `scenes/x`, wait for its file, delete the scene, `stop`. Then write an empty
`.engine/base/scenes/x.scene.json.next` and the old text to `scenes/.x.scene.json.engine-tmp`, and start the host. Revision 4 is
`disk` creating `scenes/x`.

Likely fix: once `text_at(swap) == base` is known, remove the temporary file first, then the base, then the note. `recover`
already handles every state in between.

## 2. A linked folder leads out of the project, and loses the scene (host/files.blood) - fixed in the version of 20:03, retested

With `scenes/linked` a link to a folder outside the project, `scene.create scenes/linked/new` is accepted and writes
`new.scene.json` into that outside folder. `walk` does not follow links, so the next look finds the file missing and records a
change by `disk` that deletes the scene just confirmed. Found by `abuse_test.py`, `links_that_lead_out`.

Smallest way: `ln -s /some/other/folder scenes/linked`, then the command above, then `history`.

Likely fix: in `in_the_way`, refuse a new document when a folder on its path exists and is a link.

## 3. `1e999` is accepted as a number (core/shape.blood) - fixed in the version of 20:03, retested

`component.set` with `{"intensity": 1e999}` is confirmed and stored as `1e999`, which no `f32` or `f64` can hold. Whoever reads it later
gets infinity or a refusal, and other JSON readers may refuse the whole scene file. Found by `abuse_test.py`, `strange_numbers`.

Likely fix: refuse numbers that are not finite once they are read as the field's type.

## 4. A deleted scene comes back, second cause: renaming a file over its own hard link does nothing (host/files.blood) - fixed in the version of 20:09, retested

`Host.write` makes a new file with `link(swap, path)`, so for a moment both names are the same file. Killed after the base is in
place and before the temporary name is removed, that second name stays for good (see 6). Later the scene is deleted:
`rename(path, swap)` on two names of one file succeeds without doing anything (POSIX), `text_at(swap) == base` holds, the
base and the temporary name are removed, and the scene file is still there. The next look records it as created by `disk`: the confirmed
deletion is undone. Found by `crash_test.py`.

Without killing: create `scenes/x`, wait for its file, `stop`, `ln scenes/x.scene.json scenes/.x.scene.json.engine-tmp`, start,
delete the scene, wait a second. The file and the scene are back.

Likely fix: `remove_quiet(swap)` before the deletion's rename, and 6.

## 5. An empty note is taken for a deletion (host/files.blood) - fixed in the version of 20:09, retested

`put_file(note, text, 0)` first empties the file and then fills it. Killed in between, the note is empty, which is the mark
for "this file was being deleted". `recover` then finds the new text in the temporary file, cannot link it over the existing file,
and puts it into `.engine/kept/` with the problem "was saved twice at the same moment", which never happened. Nothing is lost, but
people are told to look into it. Found by `crash_test.py`, killed before the write that fills the note.

Likely fix: write the note under another name and rename it, or mark a deletion with a text instead of an empty file.

## 6. Temporary files stay in the scenes folder for good (host/files.blood) - fixed in the version of 20:09, retested

Killed before the note is written, or after it was renamed over the base, `scenes/.NAME.scene.json.engine-tmp` stays until the same
scene is written again. It is next to the scenes, where Git sees it, and it leads to 4. `load_bases` only looks at files that have a note.
Found by `crash_test.py`, killed before the last `unlink` of a write.

Likely fix: at start, remove `.*.engine-tmp` in `scenes/` and `prefabs/` after the notes are dealt with.

## 7. A crash during the recovery from a crash takes back a confirmed change (host/files.blood) - fixed in the version of 20:20, retested

Found by `crash_test.py`: "killed before step 50, then before step 10 of the next start". A file write was cut off between the swap and
the rename of the note. The next start runs `recover`: `set_base(i, ours_text)`, then remove the note, then remove the temporary file.
Killed again after `set_base`, the disk holds: file = new text, base = new text, note = new text, temporary file = old text. The
start after that sees `out is .Some && out != ours_text && out != base` and takes the old text for somebody's save: `caught` swaps
it back into place. The next look finds the file different from its base and records a change by `disk` that undoes the
confirmed change.

Without killing, by making that state by hand (it still ends the same way, but no kill leads to it any more): create `scenes/x` with an entity whose `Light.intensity` is 1, wait for the file and keep its text as OLD; set 2,
wait, `stop`. Write the file's text to `.engine/base/scenes/x.scene.json.next` and OLD to `scenes/.x.scene.json.engine-tmp`. Start
the host: `disk` sets the intensity back to 1.

Likely fix: in `recover`, make the note the base with one `rename(note, base)`, as `write` does, instead of `set_base` and a
separate removal.

## 8. A save in the very instant of a swap is lost (host/files.blood) - fixed in the version of 00:50 on 26 December, retested twice

Found by `two_at_once_test.py`, once in several runs, on a very busy Mac. Another program opens the scene file (`open` with truncation), and
in the time until it writes, the engine swaps in its own new file. The other program then writes into the file that was swapped out, which the
engine had already read and thrown away.

Fix: a file that was swapped out stays in `.engine/late/` for 0.4 seconds and is looked at once more. What was written there counts as a save by
`disk`.

## Not a fault of the engine

26 December, 01:30: `crash_test.py` failed in `kill_at_every_step` and `edit_while_dead` while the disk was full, the computer stood still for up to 30
seconds and three tests ran together. The test waits 10 seconds for an answer. See PROGRESS for the repetition.
