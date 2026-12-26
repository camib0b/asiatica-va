# macOS DMG artwork

Finder background for the coach installer. The pitch uses FIH proportions
(`91.4 m × 55 m`) on the inverted editorial palette from
[camilaescudero.cl/ava](https://camilaescudero.cl/ava/): `#eceae4` field and
`#070708` lines. Finder always draws DMG icon labels in near-black, so the
light field is the one that stays readable in Light Mode and Dark Mode.

| File | Size | Role |
| --- | --- | --- |
| `dmg-background.svg` | `1320 × 800` viewBox | Vector source |
| `dmg-background.png` | `660 × 400` | `@1x` Finder background |
| `dmg-background@2x.png` | `1320 × 800` | `@2x` Finder background |

`package_macos.sh` and `sign_and_notarize.sh` combine the two PNGs with
`tiffutil -cathidpicheck` into a Retina TIFF, then store it as
`.background/background.tiff` inside the DMG.

Logical Finder coordinates on the `660 × 400` window:

- `AVA.app` sits on the center spot at `(317, 206)`
- `Applications` sits on the right goal at `(581, 206)`
- Icon size is `68` pt

To refresh the PNGs from the SVG on a Mac with `rsvg-convert`:

```bash
rsvg-convert -w 1320 -h 800 dmg-background.svg -o dmg-background@2x.png
rsvg-convert -w 660 -h 400 dmg-background.svg -o dmg-background.png
```
