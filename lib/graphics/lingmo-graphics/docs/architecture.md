# Architecture

`lingmo-graphics` is split into a dependency-free engine and an optional
reference layer. The engine knows nothing about toolkits, drawing or fonts.

```
theme.css ──► StyleSheet::parse ──► StyleSheet (rules, selectors, order)
                                        │
StyleNode tree ─────────────────────► StyleResolver ──► ComputedStyle
                                        │
                                        └─────────────► Theme (typed variables)
```

## Core library

- `StyleSheet::parse` turns text into rules. It never throws on malformed
  input: it returns the rules it understood plus a list of `ParseError`s with
  line, column and a machine-readable code. `StyleSheet::parseFile` does the
  same and resolves `@import` relative to the file, tracking canonical paths to
  stop cycles.
- `Selector` is a compound selector (`Type.class#id:state`) with CSS
  specificity. Descendant combinators, attribute selectors and pseudo-elements
  are rejected with `UnsupportedSelector`.
- `StyleResolver` is constructed for one root node. It computes root variables
  from `:root`/`:root.dark`, applies the cascade for a node, and inherits
  custom properties through the `StyleNode::parent` chain.
- `Theme` gives typed access to the root variables.

The core target links only the C++ standard library.

## Resource limits

Theme files are untrusted input. `ParseOptions` bounds the work:

| Option | Default | Error on excess |
| --- | --- | --- |
| `maxInputSize` | 4 MiB | `InputTooLarge` |
| `maxRules` | 20,000 | `TooManyRules` |
| `maxDeclarations` | 65,536 | `TooManyDeclarations` |
| `maxImportDepth` | 16 | `ImportFailed` |

Brace nesting deeper than 256 is rejected as an unterminated rule. Numbers
must be finite; invalid values are ignored per declaration while the rest of
the sheet still applies.

## Inheritance and caching

Custom properties inherit, ordinary properties do not. A node's computed
custom properties are the merge of its ancestors' declarations (root theme
variables first) resolved with `var()` and cycle protection. This is why
`StyleNode` carries a parent pointer.

Widgets cache their `ComputedStyle`, keyed by `StyleContext::generation()`.
`StyleContext::setSheet` rebuilds the resolver and bumps the generation, so
bound widgets pick up a changed theme on their next paint. Changing a widget's
type, id, classes or state invalidates its whole subtree, because descendants
may inherit custom properties from it.

## Reference layer

The reference layer is a separate target and links FreeType and libpng:

- `Canvas` rasterises at 3x supersampling and downsamples in `image()`,
  providing anti-aliased rounded rectangles, strokes, lines, outer and inset
  shadows, affine image blits and text.
- `TextEngine` rasterises UTF-8 with FreeType and falls back to a CJK face when
  the primary font lacks a glyph.
- `Widget` and the controls map their state to `StyleNode` and paint their
  computed style. `ComputedStyle` carries the parsed box model, but layout is
  explicit bounds: the controls apply padding to their content box and honour
  `display: none`, while margins, sizes and flex properties stay declarative
  for hosts. A `transform` renders the widget subtree to an offscreen `Canvas`
  shifted by `setOrigin()`, then composites it with `drawImageTransformed()`.

## Thread safety

After construction, `StyleSheet`, `StyleResolver` and `Theme` are read-only.
Concurrent `compute()` calls on the same resolver are safe as long as the
underlying sheet is not mutated. `StyleContext::setSheet` and all widget
mutation are not thread-safe and belong to the UI thread.

## SDK integration

The planned integration keeps existing controls untouched:

1. The SDK adds an optional build option (`LINGMO_SDK_CSS`).
2. An adapter fills a `StyleNode` from each `ui::View`.
3. New opt-in widgets use `StyleContext` and the reference painting model.
4. Applications choose between the existing controls and the CSS-styled ones.
