# Control states

A one-page preview of every control the toolkit animates, shown in the states
a change is judged by: idle, hover, pressed, focused and disabled, in both
style levels (Classic and Glass). It exists so that a change to a widget's
drawing or motion can be looked at in one command instead of being hunted for
in a session.

## Capturing

```sh
cmake --build build --target lingmo-sdk-states
mkdir -p preview
build/examples/lingmo-sdk-states --capture=preview
```

The capture runs on the headless platform and writes, at 2× scale:

| File | What it shows |
| --- | --- |
| `states-classic-idle.png` | Everything at rest; the focused button carries its ring |
| `states-classic-hover.png` | The pointer on the wide button, past the 110ms hover |
| `states-classic-press.png` | The same button pressed, the ripple caught halfway out |
| `states-glass-idle.png` | The page in the Glass style |
| `states-glass-press.png` | Glass, pressed |

The pointer states go through `TestInput`, the same path a real pointer takes,
and the frames advance by fixed steps, so the ripple lands at the same phase
on every run and two captures can be compared pixel for pixel.

## Looking at it live

```sh
build/examples/lingmo-sdk-states            # Classic
build/examples/lingmo-sdk-states --glass    # Glass
build/examples/lingmo-sdk-states --dark     # Dark
```

<kbd>Ctrl</kbd>+<kbd>Q</kbd> quits.

## Found by this page

- `SegmentedControl` measured itself from the sum of its labels but then split
  the width equally, so uneven labels were truncated (`Day Week Mo…`). Its
  size hint now takes the widest label times the count; this page is what
  caught it, and the `Day | Week | Month` row is the case that shows it.
- Every Glass surface looked grey: `drawShadow` paints a blurred *filled*
  rounded rect, so the shadow ran under the surface as well, and a 3%-alpha
  fill cannot hide a 16%-alpha shadow. The button read 206 on a 245 page. The
  shadow is now kept outside the shape (`Painter::drawOuterShadow`) and the
  surfaces lift instead of tinting; every control that shaded its own
  translucent body was moved over. Measurements are in
  `docs/design-language.md` §3.
- The Glass button's edge was a uniform stroke while its comment promised a
  top-lit rim: a white line has nothing to be bright against on a 251 surface
  either, so the edge is now a dark contour with the lit rim inside it.
- `--dark` and `--glass` were ignored together with `--capture`; they now
  apply to captures too, which is how the dark screenshots get made.
- The switch, slider, checkbox and radio had no light model at all: a flat
  accent fill and a flat grey groove. The groove now shades top-down and the
  accent plates carry the same gradient; the switch's bead shadow is clipped to
  the track so it cannot spill past the pill's end.
- The progress bar carried the same malformed specular as the old slider: a
  white band across the top 40% of the track, and another across the top 45% of
  the fill. Their straight edges met the rounded ends and the fill's end,
  drawing a step at each. Both are gone, replaced by one top-down wash over the
  whole rail, which is also what makes the accent read as the same rail lit
  from above rather than a separate bar lying in it.
- The text field and the search pill disagreed on what they were: a white fill
  with a white rim (a plate that floats) for the field, and a drop shadow (a
  plate that floats) for the pill. Both are wells now — the recessed token, a
  top-down wash, a dark top edge and a lit bottom one — so the two controls
  next to each other say the same thing. The field's shadow only appears on
  focus, where the accent ring is.
- `SegmentedControl` still packed the labels against each other after the size
  hint was fixed: the hint took the widest label but each share was still only
  the label, with no room either side. The hint now adds the row's own spacing
  per item, and `Day | Week | Month` clears.
- The Glass ripple could not be a filled circle on a light plate. White has
  nothing brighter to become, so the wash could only darken, and a dark wash
  that spreads toward the ends has to stop somewhere: the capture at 300ms is
  what showed the straight-edged band it left. The press is now a flat state
  layer over the whole surface, and the ripple is a pulse at the touch — the
  height of the button, thinning as it grows — so there is no rim to read.
  Dark mode takes the same pulse in the other direction, as light.
