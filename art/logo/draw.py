"""The logo of Vein Engine, as shapes: the mark (a drop of blood, parted by a V) and the name in letters made of one ring and one stem.
Writes the files into the folder given."""
import pathlib, subprocess, sys

RED, INK, BONE = "#E5202B", "#0B0B0D", "#F4EFE8"

def drop(cx=256, top=24, r=176, base=488, pull=0.46, waist=0.32):
    cy = base - r
    h = cy - top
    ax, ay, bx, by = cx + r * pull, top + h * waist, cx + r, cy - r * 0.62
    return f"M{cx:g} {top:g}C{ax:.1f} {ay:.1f} {bx:.1f} {by:.1f} {cx + r:g} {cy:g}A{r:g} {r:g} 0 0 1 {cx - r:g} {cy:g}C{2 * cx - bx:.1f} {by:.1f} {2 * cx - ax:.1f} {ay:.1f} {cx:g} {top:g}Z"

def mark(color, ident):
    above = "M0 0H512V30Q373.8 231 256 378Q138.2 231 0 30Z"
    below = "M0 512V84Q138.2 287.4 256 446Q373.8 287.4 512 84V512Z"
    p = drop()
    return (f'<defs><clipPath id="{ident}a"><path d="{above}"/></clipPath><clipPath id="{ident}b"><path d="{below}"/></clipPath></defs>'
            f'<path fill="{color}" clip-path="url(#{ident}a)" d="{p}"/><path fill="{color}" clip-path="url(#{ident}b)" d="{p}"/>')

S = 46
def letter(c, x, ink):
    st = f'fill="none" stroke="{ink}" stroke-width="{S}"'
    if c == "v": return 200, f'<path fill="{ink}" d="M{x} 0H{x + 53}L{x + 100} 129L{x + 147} 0H{x + 200}L{x + 126} 200H{x + 74}Z"/>'
    # The mouth of the e is level above and cut towards the middle of the ring below.
    if c == "e": return 200, f'<path fill="{ink}" fill-rule="evenodd" d="M{x + 196.3:g} 127A100 100 0 1 0 {x + 176.6:g} 164.3L{x + 141.4:g} 134.7A54 54 0 0 1 {x + 53.2:g} 127ZM{x + 49.4:g} 81A54 54 0 0 1 {x + 150.6:g} 81Z"/>'
    if c == "n": return 180, f'<path {st} d="M{x + 23} 0V200M{x + 23} 90A67 67 0 0 1 {x + 157} 90V200"/>'
    if c == "g": return 200, f'<path {st} d="M{x + 177} 100A77 77 0 1 0 {x + 23} 100A77 77 0 1 0 {x + 177} 100M{x + 177} 0V196A77 72 0 0 1 {x + 38} 236"/>'
    if c == "i": return 46, f'<path {st} d="M{x + 23} 0V200"/><path fill="{RED}" d="{drop(x + 23, -112, 30, -28)}"/>'
    raise KeyError(c)

def word(text, ink):
    x, out = 0, ""
    for c in text:
        if c == " ": x += 62; continue
        w, s = letter(c, x, ink)
        out += s
        x += w + (18 if c == "v" else 26)
    return x - 26, out

def svg(w, h, body, extra=""): return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w:g} {h:g}" {extra}role="img" aria-label="Vein Engine"><title>Vein Engine</title>{body}</svg>\n'

def files(to):
    to.mkdir(parents=True, exist_ok=True)
    (to / "mark.svg").write_text(svg(512, 512, mark(RED, "m")))
    for name, ink in [("logo-dark", BONE), ("logo-light", INK)]:
        long, letters = word("vein engine", ink)
        body = f'<g transform="translate(-52 6) scale(.86)">{mark(RED, "m")}</g><g transform="translate(440 148)">{letters}</g>'
        (to / f"{name}.svg").write_text(svg(440 + long, 442, body))
    # The app: a square with round corners as macOS wants it, 824 of 1024.
    (to / "icon.svg").write_text(svg(1024, 1024, f'<rect x="100" y="100" width="824" height="824" rx="186" fill="{INK}"/><g transform="translate(185.6 174) scale(1.275)">{mark(RED, "m")}</g>'))

if __name__ == "__main__":
    to = pathlib.Path(sys.argv[1])
    files(to)
