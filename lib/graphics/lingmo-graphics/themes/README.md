# Themes

- `fluent.css` derives from the Microsoft Fluent UI v9 design tokens (MIT).
- `material-you.css` derives from the Material Design 3 baseline palette and
  the token names used by BeerCSS (MIT). It also ports the BeerCSS components
  that the reference widgets can paint directly:
  - Buttons: base filled, `small`, `large`, `extra`, `square`, `circle`,
    `primary`, `fill`, `border`/`outline`/`secondary`, `subtle`/`text`.
  - Chips: `chip`, `chip.fill`, `chip.active`, `chip.medium`, `chip.large`.
  - Badges: `badge`, `badge.border`, `badge.square` (host-sized boxes).
  - Surfaces: `Label.card` (with `border`/`fill`), `Label.divider`,
    `Label.menu`, `Label.snackbar`, `Label.item` and `Button.tooltip`.

    Chips, badges and tooltips are styled on `Button` so their text is centred
    automatically; cards, menus, snackbars, list rows and dividers use `Label`,
    whose painting now includes borders and outer/inset shadows.
  - Text fields: default filled, `border`, `fill`, `round`, `small`, `large`.
  - Elevation tokens `--elevate1`–`--elevate3`, plus inverse-surface tokens for
    tooltips and snackbars.

  BeerCSS components that need inline/flex layout or controls the reference
  layer does not provide (dialogs, tables, tabs, expansion panels, menus as
  popovers, sliders, progress rings, radios, selects, textareas, icon glyph
  rendering and interactive tooltips) are not ported; their styles would be
  inert without the corresponding boxes.

Both are hand-adapted to the properties supported by the engine and the
reference widgets; they do not load the original library stylesheets.

## fluent.css

A native port of the Microsoft Fluent UI v9 web design tokens, mapped onto the
lingmo-graphics CSS subset and reference widgets.

- Token names match Fluent UI (`--colorNeutralBackground1`,
  `--borderRadiusMedium`, `--fontSizeBase300`, ...).
- `:root` holds the light theme and `:root.dark` the dark theme; the reference
  widget aliases (`--background`, `--highlight`, ...) derive from the Fluent
  tokens.
- Component rules cover Button (default, primary, secondary, outline, subtle,
  hover, pressed, disabled), CheckBox, Switch and TextField.

Render it with the demo:

```sh
./build/examples/demo/lingmo-graphics-demo themes/fluent.css /tmp/fluent-demo
```

The token values are adapted from
[Microsoft Fluent UI](https://github.com/microsoft/fluentui), which is
distributed under the MIT License. This file keeps the same token names so
future Fluent releases can be compared directly.
