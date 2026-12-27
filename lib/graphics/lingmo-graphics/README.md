# lingmo-graphics

![build](https://github.com/LingmoOS/lingmo-graphics/actions/workflows/build.yml/badge.svg)

An independent style engine for LingmoOS. It parses a defined subset of CSS,
resolves it against a widget tree, and exposes typed computed styles and theme
variables. A separate reference layer adds lightweight widgets and a software
renderer for demos and tests.

`lingmo-graphics` does not depend on `lingmo-sdk`, Skia or Qt. The public
namespace is `Lingmo::render`. Existing SDK controls are not modified; the SDK
will consume this library as an optional dependency behind new, opt-in widgets.

Status: 0.2.0.

## Packages

| Target | Contents | Dependencies |
| --- | --- | --- |
| `Lingmo::Graphics` | Parser, selectors, cascade, custom properties, typed styles, theme | C++20 standard library |
| `Lingmo::GraphicsReference` | Reference widgets and software canvas | Graphics, FreeType, libpng |

Command line tools:

- `lingmo-graphics-validate` — checks theme files and prints coded errors.
- `lingmo-graphics-demo` — renders the reference widgets with a light and a
  dark theme to `demo-light.png` and `demo-dark.png`.

## Build and test

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Installing puts the libraries, headers, CMake package and pkg-config files
under the chosen prefix:

```sh
cmake --install build --prefix /usr/local
```

Consume it from CMake:

```cmake
find_package(LingmoGraphics REQUIRED)
target_link_libraries(my-app PRIVATE Lingmo::Graphics)
```

or with pkg-config:

```sh
pkg-config --cflags --libs lingmo-graphics
pkg-config --cflags --libs lingmo-graphics-reference
```

## Use the engine

```cpp
#include <lingmo/graphics/resolver.h>
#include <lingmo/graphics/style_sheet.h>
#include <lingmo/graphics/theme.h>

using namespace Lingmo::render;

const ParseResult parsed = StyleSheet::parse(cssText);
if (!parsed.ok()) {
    for (const ParseError &error : parsed.errors)
        report(error.line, error.column, error.code, error.message);
}

const StyleNode root = StyleNode::root(/* dark = */ true);
const StyleResolver resolver(parsed.sheet, root);

StyleNode button;
button.type = "Button";
button.classes = {"primary"};
button.states = {"hover"};

const ComputedStyle style = resolver.compute(button);
const Theme theme = Theme::fromStyleSheet(parsed.sheet, /* dark = */ true);
```

`StyleNode` is plain data. A toolkit adapter fills `type`, `id`, `classes`,
`states` and `parent` from its own widget; the engine never includes toolkit
headers.

Theme files are validated before use:

```sh
lingmo-graphics-validate /usr/share/lingmo-graphics/theme.css
```

## CSS subset

Supported: comments, rule sets, multiple selectors, compound selectors
(`Button.primary#save:hover`), descendant, child and sibling combinators, states
(`:hover`, `:focus`, `:disabled`, `:checked`, `:active`), specificity and
source order, custom properties with
inheritance and `var()` (host overrides win over `:root`, so a desktop accent
can drive the palette), `:root`/`:root.dark`, selector functions
(`:is()`, `:where()`, `:not()`), attribute selectors, typed properties for colours,
borders, radii, fonts, font weight, opacity and transforms, `transition` with
durations, delays and CSS timing functions (including `steps()`), and
`@keyframes` with the `animation` shorthand and longhands. Widgets interpolate
those properties (including `transform` lists) when their states change;
`Widget::advance()` drives the frames.

Reference controls ship a built-in vector icon set (`icon.h`) and
`Switch::setIcon()`, so knob glyphs such as check, Wi-Fi, Bluetooth, moon and
close do not depend on an icon font. `Canvas::strokeArc()` is available for
custom icon drawing.

`@media` blocks are evaluated for `prefers-color-scheme` (light/dark) and
`prefers-reduced-motion` (reduce/no-preference); other queries never match.
`@supports` is evaluated against the declarations the resolver understands, and
`@import` chains are resolved by `StyleSheet::parseFile()` relative to the
importing file, with cycles and depth reported as errors. Box-model declarations
(`padding`, `margin`, `width`, `height`, `min-*`, `max-*`, `gap`), `display`
(including `display: none`), the flex container properties and `box-shadow` are
parsed into `ComputedStyle`; reference widgets apply padding to their content
box and paint outer shadows. `box-shadow` inset layers are rendered inside the
element, and `transform` (`translate`, `scale`, `rotate`, `matrix` around
`transform-origin`) paints the subtree offscreen and blits it back transformed.

Not supported: pseudo-elements and a full flex layout engine (the reference
tree keeps explicit bounds). See
[Writing a theme](docs/theme-authoring.md) and
[Architecture](docs/architecture.md).

### Limits

Theme files are untrusted input. The parser defaults to 4 MiB per file, 20,000
rules, 65,536 declarations and 16 nested imports, and reports
`InputTooLarge`, `TooManyRules`, `TooManyDeclarations` or `ImportFailed`
instead of exhausting memory. Errors are recoverable: valid rules still load.

## Fluent and Material You themes

[themes/fluent.css](themes/fluent.css) ports the Microsoft Fluent UI v9 web
design tokens (MIT) onto this engine: camel-cased token names, light and dark
values, Fluent corner radii, typography and brand colours. It styles the
reference widgets as Fluent Button (default, primary, secondary, outline,
subtle, hover, pressed, disabled), CheckBox, Switch and TextField, including a
two-colour focus ring.

[themes/material-you.css](themes/material-you.css) ports the Material Design 3
(Material You) baseline palette and shape system, following the token names
used by BeerCSS (MIT). It produces filled primary and outlined buttons, pill
radii, filled text fields, 18 px check boxes and the 52×32 Material switch,
with Material state-layer colours for hover, pressed and disabled. The
components the reference widgets can paint are ported from BeerCSS too:
button sizes/shapes, tonal and text buttons, chips, badges, cards, dividers,
menus, snackbars, tooltips, list rows and filled/outlined/round text fields.
Components that need inline or flex layout, or controls the reference layer
does not provide, stay out of the theme.

```sh
./build/examples/demo/lingmo-graphics-demo themes/fluent.css /tmp/fluent-demo
./build/examples/demo/lingmo-graphics-demo themes/material-you.css /tmp/m3-demo
```

The token extraction notes are in [themes/README.md](themes/README.md).

## Reference widgets

`Button`, `Label`, `CheckBox`, `Switch` and `TextField` paint their computed
style onto a supersampled software canvas. Text is rasterised with FreeType,
including a CJK fallback. The demo renders the same tree in both themes:

```sh
./build/examples/demo/lingmo-graphics-demo
```

## SDK integration (planned)

The SDK will add an optional `LINGMO_SDK_CSS` build option and new opt-in
widgets that wrap `StyleContext`, `Widget` and the engine. Applications keep
using the existing controls by default, or choose the CSS-styled widgets; both
can coexist. No existing control is modified.

## License

GPL-3.0-or-later. See `LICENSE`.
