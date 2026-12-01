# Controls

A one-page showcase of the controls the [states](../states) page does not
cover: a window header's buttons and tab bar, the sidebar, a settings row's
choice, a list, a text area, dialog buttons and a menu. States stays the page
where the animated controls are judged state by state; this one exists so that
a change to a token or a material can be looked at on every surface that uses
it, not only on the ten controls the states page happens to show.

## Capturing

```sh
cmake --build build --target lingmo-sdk-controls
mkdir -p preview
build/examples/lingmo-sdk-controls --capture=preview
```

At 2× scale, on the headless platform:

| File | What it shows |
| --- | --- |
| `controls-classic.png` | The page in the Classic style |
| `controls-glass.png` | The page in the Glass style |
| `controls-menu.png` | The page with the menu open |
| `controls-menu-menu.png` | The menu itself, a window of its own, grabbed beside it |

`--glass` and `--dark` apply to a capture as well.

## Looking at it live

```sh
build/examples/lingmo-sdk-controls            # Classic
build/examples/lingmo-sdk-controls --glass    # Glass
build/examples/lingmo-sdk-controls --dark     # Dark
```

<kbd>Ctrl</kbd>+<kbd>Q</kbd> quits.

The page opens with a card standing in for a window's surface, holding the real
`WindowHeader`: the close, minimize and maximize buttons sit in it the way they
sit in a window, on one plate with hairline dividers (`HeaderButtonGroup`), and
the row of header controls below repeats them on their own so the group's hover
and held states can be looked at without a window: the three window controls, a
`NavigationButtons` pair as a header's back and forward, a standalone button, a
group of glyphs and a round image button. `--capture` writes a hovering pointer
over one segment of each kind of group, since a segment is what a group draws
and a bead is what it must not.

## What is not here

- `ImageView`, `IconImage`, `FileDropArea`: they show content rather than take
  input, and need a picture or a drag to mean anything.
- `Toast`, `AboutDialog` and `DialogWindow`: they are windows, so they cannot
  sit in a page. Grabbing them the way the menu is grabbed would work; nobody
  has needed it yet.
- `BlurredCopy` and `FastBlurredCopy`: effects, not controls.

## Found by this page

- `DialogButton::setDestructive(true)` on a secondary button changed nothing
  visible. The flag only reached the fill of a *primary* button, and a
  secondary one keeps the plain background, so a destructive button drew
  exactly the button a cancel does. It now colours the label with
  `DestructiveAction`, as macOS does; a primary destructive button still takes
  the red fill.
- The sidebar's icons come from the theme by name, so a name the theme does
  not have draws an empty tile — `grid` did. The page uses names the theme
  carries (`folder`, `image`, `network-wireless-connected-100`, `lock`).
