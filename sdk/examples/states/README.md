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
| `states-classic-hover.png` | The pointer on the wide button, past the hover spring |
| `states-classic-press.png` | The same button pressed, the ripple caught halfway out |
| `states-glass-idle.png` | The page in the Glass style |
| `states-glass-press.png` | Glass, pressed |
| `states-glass-combo-hover.png` | The pointer on the dropdown trigger: the surface catches light |
| `states-glass-combo-open.png` | The trigger with its list open: held down, ringed outside |
| `states-glass-combo-open-list.png` | The list itself, a window of its own, grabbed beside it |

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
  either, so the edge became a dark contour with the lit rim inside it. That
  was wrong in the other direction, and the dropdown is where it showed: two
  parallel lines a couple of pixels apart are a border, so the trigger read as
  a text field with a white outline. The contour is gone again; the surface
  ends at the light, and the shadow outside separates it from the page. The
  dark theme scales that light to a third, where white over a near-black fill
  is contrast enough to draw the outline on its own. And the light does not
  close: the bottom of the edge is a shade, not a second white line, so the
  plate is lit from above rather than from both sides. Nor does it stop: the
  rim is one stroke round the shape on a vertical gradient, because two arcs
  with flat colours end in caps at mid-height — a bright dot, then a side with
  nothing on it, which is what "the light is cut off" looks like.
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
- The Glass button had no backdrop to be glass over. Its fill was a white
  veil, which is what a frosted *panel* looks like, not Liquid Glass: the frame
  measured 251 on a 245 page, while an iOS 26 glass capsule on white measures
  240–243, i.e. *darker* than the page. The button now paints the frame behind
  itself: the window renders one copy of the content without the glass
  (`Window::Backdrop`), and the button blurs its own part of it at 12 logical
  pixels and lays a 10/255 tint over that. The `玻璃压在内容上` band is on the
  page for this: on a flat background a blurred backdrop and a flat fill are
  the same colour, and only content behind the glass shows whether the blur is
  real.
- The material had one implementation, in the button. It is now
  `paintGlassSurface()` in `ui/glass_surface.h`, and the button and the combo
  box trigger both call it: the backdrop, the veil over it, the shadow outside
  the shape, the lit edge and the solid fallback live in one place, and a
  control differs from it only through `GlassSurfaceState`. A second control
  copying the first would have drifted on the first edit — this page is where
  that would have been noticed, and late.
- The backdrop copy is painted over the glass views' rects alone
  (`collectBackdropRegion()`), not the whole window, so the page above costs
  what the three buttons and the band occupy rather than a second full frame.
- The fields were drawn as if they were tracks: an 8-level ramp, a dark top
  edge and a lit bottom one. At 40px by a thousand that is a trench, not an
  input — the top edge sat 22 levels under the fill. A field is now one flat
  fill (16/255 of black in light mode, 18/255 of white in dark) with no edge
  at all, and focus is the ring outside it; `paintGlassWell()` holds both so
  the two fields cannot drift apart. The tracks keep their ramp, because a
  track is the one place the eye actually looks into the shape.
- The tab bar was a white veil with a white plate on it, and in light mode the
  veil was the page's own colour: the plate's shadow was transparent, so its
  1px dark contour was the only edge it had. A white sticker with a grey
  outline, more so the wider the bar. The tray is a well now, the plate has a
  real shadow and no contour, and neither draws a stroke — the fields took the
  same two steps for the same reason, which is why the page reads as one
  material rather than two.
- The dropdown answered nothing: `pointerEnter()` and `pointerLeave()` set a
  flag without asking for a repaint, so the trigger stayed exactly the same
  under the pointer — the `glass-combo-hover` capture is the pair that shows
  it. Its chevron was also the label's ink at 16px, heavier than the item it
  points at; it takes a secondary colour now. And focus drew a 1px accent
  border on the trigger where a button draws a 2px ring outside itself, which
  read as a blue outline rather than as focus; the trigger uses the ring.
