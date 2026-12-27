# Writing a theme

A theme is a `.css` file using the subset below. Validate it with:

```sh
lingmo-graphics-validate my-theme.css
```

The validator prints every error as `file:line:column: [code] message` and
exits non-zero when a sheet has errors.

## Theme variables

Declare variables on `:root` and override them for the dark variant:

```css
:root {
    --background: #f4f5f7;
    --text: #1f2328;
    --highlight: #3b82f6;
    --radius-medium: 10px;
    --font-size: 14px;
}

:root.dark {
    --background: #16181c;
    --text: #eef1f5;
}
```

Variables may reference other variables: `--ink: var(--text, #000000);`.
Cycles are detected and do not hang.

### Host variables and the system accent

A host can inject variables that win over the sheet's `:root` declarations in
both light and dark mode. The desktop uses this to make `--primary` follow the
system accent colour:

```cpp
render::StyleContext context( sheet, dark, {
    { "--primary", "#3385ff" },
    { "--primary-hover", "#2f7ae8" },
} );
context.setVariables( { { "--primary", "#ff5c6d" } } );  // live update
```

`StyleResolver` and `Theme::fromStyleSheet()` accept the same override map, and
variables that reference an overridden name (`--highlight: var(--primary)`)
resolve to the new value. Widgets see the change on their next paint because
`StyleContext::generation()` increments.

## Selectors

- `Button` — by type
- `.primary` — by class
- `#save` — by id
- `Button.primary#save:hover` — compound
- `Panel Button` — descendant; `Panel > Button` — direct child
- `Button + Button` — adjacent sibling; `Button ~ Label` — any following sibling
- States: `:hover`, `:focus`, `:disabled`, `:checked`, `:active`
- `:is(.primary, .secondary)` and `:where(...)` — match any argument;
  `:where()` adds no specificity
- `:not(.muted)` — exclude nodes matching any argument
- `[disabled]`, `[type="checkbox"]`, `[role~=chip]`, `[href^="https"]`,
  `[href$=".css"]`, `[title*="Lingmo"]` — attribute selectors

Hosts set attributes through `Widget::setAttribute()`; a widget in the
`disabled` state reflects that state as a `disabled` attribute automatically,
so ported themes using `[disabled]` keep working.

Specificity is the sum of the compounds; each id counts 100, each
class/state/attribute 10 and each type 1.

Not supported: pseudo-elements. A rule that uses a pseudo-element is rejected
and reported; the rest of the sheet still loads.

## Animations

`@keyframes` holds `from`, `to` and percentage steps. The `animation` shorthand
takes name, duration, delay, iteration count (`infinite` included), timing
function, direction (`normal`, `reverse`, `alternate`, `alternate-reverse`) and
fill mode (`none`, `forwards`, `backwards`, `both`):

```css
@keyframes pulse {
    from { opacity: 1; }
    50%  { opacity: 0.4; }
    to   { opacity: 1; }
}

Spinner {
    animation: pulse 1s ease-in-out infinite alternate;
}
```

The separate `animation-name`, `animation-duration`, `animation-delay`,
`animation-iteration-count`, `animation-timing-function`,
`animation-direction` and `animation-fill-mode` properties work too. Keyframe
steps animate the same typed properties as transitions; variables resolve
inside them.

Specificity follows CSS: id > class/state > type; ties use source order.
`!important` is stripped but has no extra precedence.

## Properties

| Property | Values |
| --- | --- |
| `color`, `background-color`, `border-color` | `#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa`, `rgb()`, `rgba()`, named colours, `transparent` |
| `border-width` | number or length |
| `border-radius` | length |
| `font-size` | length |
| `font-family` | string |
| `font-weight` | `normal`, `bold`, `lighter`, `bolder`, 1–1000 |
| `opacity` | 0–1 |
| `padding`, `margin` | 1–4 lengths (`top`, `right`, `bottom`, `left` order) |
| `padding-*`, `margin-*` | `top`, `right`, `bottom`, `left` longhands |
| `width`, `height`, `min-width`, `min-height`, `max-width`, `max-height`, `gap` | length |
| `display` | `block`, `inline`, `flex`, `inline-flex`, `none` |
| `flex-direction` | `row`, `row-reverse`, `column`, `column-reverse` |
| `justify-content` | `flex-start`/`start`, `flex-end`/`end`, `center`, `space-between`, `space-around`, `space-evenly` |
| `align-items` | `stretch`, `flex-start`/`start`, `flex-end`/`end`, `center`, `baseline` |
| `flex-wrap` | `nowrap`, `wrap`, `wrap-reverse` |
| `box-shadow` | `[inset] x y [blur] [spread] [colour]`, comma separated |
| `transform` | `translate()`, `translateX()`, `translateY()`, `scale()`, `scaleX()`, `scaleY()`, `rotate()`, `matrix()` |
| `transform-origin` | 1–2 `left`/`right`/`center`/`top`/`bottom` keywords or lengths |
| `transition` | property, duration, delay and timing function, comma separated |
| `transition-property`, `transition-duration`, `transition-delay`, `transition-timing-function` | longhands |
| `animation` | name, duration, delay, iteration count, timing, direction, fill mode |
| `animation-*` | the matching longhands |

Lengths accept `px`, `%`, `em`, `rem` and unitless numbers. Percentages resolve
against the widget height for radii; `em` and `rem` against the font size
(reference widgets approximate the root size with the element size).

`calc()` supports `+`, `-`, `*`, `/`, parentheses, numbers and `px`, `%`, `em`
and `rem` terms:

```css
:root { --gutter: 8px; }

Panel {
    border-radius: calc(var(--gutter) * 2);
    font-size: calc(1em + 2px);
}
```

Mixing percentages and absolute units (`calc(50% - 8px)`) cannot be reduced to
one length and is rejected; multiplication and division require a unitless
operand.

Custom properties (`--name`) are allowed on any rule and inherit. `var()` is
substituted inside a value, so `transition: all var(--duration) ease` works.

## Box model and shadows

`padding` insets the reference widgets' content box, so labels, button captions
and text-field input move inside the declared edges. Percentage paddings resolve
against the widget width (left/right) or height (top/bottom); `em`/`rem` resolve
against the font size. Margins, explicit sizes and the flex container properties
are exposed through `ComputedStyle` for hosts, but the reference tree keeps
explicit widget bounds and does not reflow.

`display: none` hides a widget and its subtree from `Widget::paint()`.

`box-shadow` layers paint behind Button and TextField backgrounds. A layer is
`[inset] offset-x offset-y [blur] [spread] [colour]`; when the colour is omitted
a translucent black is used. Outer shadows paint before the background, while
`inset` layers paint above the background and below the border and text, fading
from the element's edge towards its centre.

```css
Button.elevated {
    box-shadow: 0 2px 6px rgba(0, 0, 0, 0.3), 0 1px 2px #00000033;
    padding: 8px 20px;
}

TextField {
    padding-left: var(--field-padding);
}
```

`transform` accepts `translate()`/`translateX()`/`translateY()`,
`scale()`/`scaleX()`/`scaleY()`, `rotate()` and `matrix()`, applied left to
right around `transform-origin`. Translate percentages resolve against the
widget's width/height, lengths follow the usual units and rotate takes `deg`
(default), `rad`, `grad` or `turn`. A transformed widget paints its subtree
offscreen and blits it back, so children and shadows move together; the capture
covers the widget bounds plus its shadow margin.

```css
Chip {
    transform: translateY(-2px) scale(1.1);
    transform-origin: center;
}
```

## Conditional at-rules

`@supports` evaluates `(property: value)` conditions against the declarations
the resolver understands. Conditions may be combined with `and`/`or` and negated
with `not`; unsupported properties and values (such as `display: grid`) are
reported as not supported.

```css
@supports (display: flex) and (gap: 4px) {
    Panel { display: flex; gap: 4px; }
}

@supports not (box-shadow: 0 0 0 #000) {
    Button { border-width: 1px; }
}
```

`@import` loads another sheet. It is resolved by
`StyleSheet::parseFile()` relative to the importing file; a plain
`StyleSheet::parse()` call reports `ImportFailed` because it has no base
directory. Imported rules take the position of the import, as in CSS. Cycles,
missing files and chains deeper than `ParseOptions::maxImportDepth` (16 by
default) are reported as `ImportFailed`.

```css
@import "tokens.css";
@import url("widgets.css");
```

The `lingmo-graphics-validate` tool uses `parseFile()`, so validated themes can
split their tokens and widgets across files.

## Transitions

`transition` animates colours, background, border colour/width/radius, font
size/weight, opacity and `transform` when a widget's states change, so a hover
or focus layer fades or moves instead of switching:

```css
Button {
    background-color: var(--primary);
    transition: background-color 200ms ease, transform 300ms ease;
}

Button:hover {
    background-color: var(--primary-hover);
    transform: translateY(-1px);
}
```

`transform` lists interpolate function by function when both sides use the same
kinds; a state without a transform interpolates towards the identity. Lists
with different kinds or lengths switch discretely. Layout properties such as
`padding`, `width` and `height` are not animated because the reference tree has
no layout pass.

Durations are `ms` or `s`; the timing function accepts `linear`, `ease`,
`ease-in`, `ease-out`, `ease-in-out`, `cubic-bezier(x1, y1, x2, y2)`,
`steps(count, start|end)`, `step-start` and `step-end`.

## Media queries

`@media` blocks are parsed and evaluated per state:

```css
@media (prefers-color-scheme: dark) {
    Button { background-color: #cfbcff; }
}

@media (prefers-reduced-motion: reduce) {
    Button, CheckBox, Switch { transition: none; }
}
```

Supported features are `prefers-color-scheme: light|dark` and
`prefers-reduced-motion: reduce|no-preference`; `screen`/`all` media types and
`and` combinations work. Other queries (including `print`) are parsed but never
match. The dark flag comes from the root node (`:root.dark`); reduced motion is
set on the context with `StyleContext::setReducedMotion()` or passed to the
`StyleResolver` constructor. Nested at-rules inside `@media` are rejected. Delays
and several comma-separated transitions are supported, as are the four longhand
properties. The shorthand resets the longhands, as in CSS.

Widgets advance their transitions with `Widget::advance(seconds)`; call
`isAnimating()` to know when to stop requesting frames. The reference demo
renders one static frame, while a windowed host (such as `lingmo-app-demo`)
ticks the tree once per rendered frame.

Controls also read `stateWeight("checked")`, an eased 0–1 weight driven by the
same duration, for movement that is not a CSS property: a switch thumb crossing
its track and a check mark fading in.

Repeating animations keep requesting frames until the host stops ticking, so
use `infinite` deliberately.

## Reference widget variables

| Variable | Used by |
| --- | --- |
| `--background` | Page background in the demo |
| `--panel` | Card background |
| `--text` | Primary text |
| `--muted` | Secondary text |
| `--disabled-text` | Disabled text |
| `--highlight`, `--highlighted-text` | Accent and text on it |
| `--button-background`, `--button-hover` | Buttons |
| `--field-background`, `--border` | Inputs and outlines |
| `--placeholder-text` | Empty input text |
| `--switch-track`, `--switch-handle` | Switches |
| `--switch-handle-on`, `--switch-thumb-size` | Checked knob and its size |
| `--switch-icon`, `--switch-icon-on` | Custom knob icon (off/on states) |
| `--active` | Hover halo behind a switch knob |
| `--primary` | Check mark inside a checked switch knob |
| `--radius-small`, `--radius-medium` | Corner radii |
| `--font-size` | Default text size |

## Example

```css
Button {
    background-color: var(--button-background);
    color: var(--text);
    border-radius: var(--radius-medium);
}

Button.primary {
    background-color: var(--highlight);
    color: var(--highlighted-text);
}

Button.primary:hover {
    background-color: #2563eb;
}

Button:disabled {
    color: var(--disabled-text);
    opacity: 0.6;
}

TextField {
    background-color: var(--field-background);
    border-color: var(--border);
    border-width: 1px;
    border-radius: var(--radius-medium);
}
```

## Fluent UI tokens

`themes/fluent.css` is a working example that keeps Microsoft Fluent UI v9's
token names (`--colorNeutralBackground1`, `--borderRadiusMedium`,
`--fontSizeBase300`, ...). Custom property names are case-sensitive, so the
camel-cased Fluent names resolve exactly as written. The reference aliases
(`--background`, `--highlight`, ...) derive from those tokens for both the
light and dark themes.

## Fonts in the demo

The reference text engine uses, in order:

- `LINGMO_GRAPHICS_FONT` (primary)
- Noto Sans, DejaVu Sans, Liberation Sans
- `LINGMO_GRAPHICS_FONT_FALLBACK` (CJK)
- Noto Sans CJK, WenQuanYi Zen Hei / Micro Hei, Droid Sans Fallback

Set the environment variables to override them.
