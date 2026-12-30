# LITE Browser 0.1.0

LITE Browser is an Android browser project built with Kotlin, Jetpack Compose Material 3, a custom native C HTML/CSS rendering engine exposed to Kotlin through JNI.

## Release version

- Version name: `0.1.0`
- Version code: `1010000`

## Build requirements

- Android Studio with Android Gradle Plugin 8.7.3 support
- JDK 17
- Gradle 8.9
- Android SDK Platform 35 and Build Tools 35.0.0
- Android NDK 27.2.12479018
- CMake 3.22.1

Open the project in Android Studio, install the components listed above through SDK Manager, and run the `app` configuration. To build from a terminal with Gradle 8.9 installed:

```bash
gradle --no-daemon :app:assembleDebug
```

The APK is written to `app/build/outputs/apk/debug/`.

## Continuous integration

GitHub Actions runs the native C smoke test and builds the debug APK on pushes, pull requests, and manual workflow dispatches. The APK is uploaded as the `lite-browser-debug-apk` workflow artifact.

## Engine features

- C-based HTML DOM parsing with basic element attributes.
- CSS parsing for simple and compound selectors, descendant selectors, comma-separated selectors, inline declarations, and basic cascade ordering.
- Inherited text properties, colors, backgrounds, font size and weight, text alignment metadata, margin and padding, width constraints, borders, float and position metadata.
- Block-flow layout with content boxes, padding, margins, minimum and maximum widths, and basic inline flow.
- UTF-8 decoding in the rasterizer, ASCII glyph rendering, fallback glyphs, alpha blending, and basic border drawing.
- Android `BitmapFactory` image decoding for device-supported formats, typically PNG, JPEG, and WebP. The current image limit is 12 images, with an 8 MiB download cap per image.
- HTTP response cache (20 MiB) and HTML response read limit (4 MiB).
- JNI hooks for bitmap pixel copying and optional JavaScript execution.
- Native page rasterization to Android Bitmap through the C renderer.
- CSS support is implemented by the project engine; it does not embed or delegate rendering to Chromium, Android System WebView, or another browser engine.

## Current limitations

The native C renderer is experimental and is not standards-compliant. CSS support is partial: flexbox, grid, media queries, transforms, transitions, pseudo-classes, attribute selectors, generated content, tables, float and clear layout, absolute and fixed positioning, complete inline formatting, line boxes, and robust percentage and unit resolution are not fully implemented. Pages are rendered only by the native C pipeline; unsupported CSS features will not be rendered as they would be in a standards-compliant browser.

Text rendering uses a built-in bitmap font. UTF-8 is decoded, but full Unicode shaping, font fallback, kerning, TTF/OTF support, and FreeType rendering are not available in the default build.

Images are decoded by Android but are displayed separately from their positions in the DOM layout.

QuickJS and FreeType are optional native-engine build integrations. Their source trees are not included in this repository, and both options are disabled by default. Website JavaScript execution is not currently integrated into the page renderer.

The project does not yet implement complete browser security, cookie management, service workers, accessibility semantics, downloads, tabs, robust MIME and charset handling, or broad compatibility with modern websites. Do not use it as a secure replacement for a fully featured browser.

## Native test

Run the following command on a host with GCC:

```bash
gcc -std=gnu11 -Wall -Wextra -Iapp/src/main/cpp \
  tests/engine_smoke.c \
  app/src/main/cpp/dom.c \
  app/src/main/cpp/css.c \
  app/src/main/cpp/layout.c \
  -pthread -o /tmp/lite-smoke
/tmp/lite-smoke
```

## Architecture

HTML fetch → native C DOM/CSS/layout/rasterizer pipeline (JNI) → Android Bitmap → Jetpack Compose UI. No Chromium or Android System WebView component is used.

## Browser features (v0.1.0)

- Bookmarks and browsing history are stored locally using app preferences.
- Multiple in-memory tabs can be opened, selected, and closed.
- Downloads are handed to Android DownloadManager and saved in the system Downloads folder.
- Settings include dark theme, homepage accent color, and clearing history/app cache.
- Private browsing does not add newly visited pages to local history.
- Homepage content and default colors are configured in `app/src/main/res/xml/homepage.xml`.

### Customize the homepage

Edit `app/src/main/res/xml/homepage.xml` and change the `title`, `subtitle`, `backgroundColor`, or `accentColor` attributes. Colors use Android hex color syntax, for example `#FF3867D6`. The accent color can also be changed from the in-app Settings screen; that choice is saved locally and takes precedence over the XML default.

The project version remains `0.1.0`.


## Native CSS layout support (no Chromium / WebView)

The native C engine now includes a practical CSS layout subset:

- `display: flex` and `display: grid`
- Flex row/column direction, main-axis justification, gaps and basic item sizing (single-line layout)
- Grid fixed tracks, `fr` tracks and `repeat(N, ...)` columns
- `@media` rules with `min-width` and `max-width` in px
- Percentage widths and percentage min/max-width
- `box-sizing: border-box`
- Existing margin, padding, borders, colors and typography declarations

Example:

```css
.page { display: grid; grid-template-columns: repeat(2, 1fr); gap: 12px; }
.toolbar { display: flex; flex-direction: row; justify-content: space-between; }
.card { width: 48%; box-sizing: border-box; }
@media (max-width: 480px) {
  .page { display: flex; flex-direction: column; }
  .card { width: 100%; }
}
```

This is a native layout implementation, not a standards-complete CSS3 engine. Advanced CSS features
such as flex line wrapping, cross-axis alignment, grid auto-placement/spans, intrinsic sizing, cascade layers,
pseudo-elements, animations, transforms, gradients, custom properties, calc(), container queries,
and complete selector/media-query semantics are not implemented yet. No Android WebView or Chromium
dependency is used for page rendering.


## Native CSS engine: extended subset

This release keeps the renderer fully native (C/JNI + Bitmap); it does not use
Android WebView or Chromium as its page renderer.

Implemented in this iteration:

- Flex line wrapping (`flex-wrap: wrap` / `wrap-reverse` treated as wrap),
  row/column gaps, and basic `justify-content` distribution.
- Grid row/column placement, fractional (`fr`) tracks, `repeat(N, ...)`,
  row/column gaps, and basic `grid-auto-flow: row|column` plus fixed
  `grid-auto-columns` sizing.
- `linear-gradient()` backgrounds with two color stops and basic 0/90/180-degree
  direction handling.
- Basic `transform: translate()`, `translateX()`, `translateY()`, and `scale()`.
- Literal string `::before` and `::after` content.
- CSS custom properties (`--name`) with inherited lookup and `var()` plus
  fallback values.
- Existing width breakpoints via `@media (min-width)` and `@media (max-width)`.

Important limitations (not full CSS3 / CSS Syntax conformance):

- CSS animations and transitions are **not implemented**. They require a frame
  clock, keyframe model, and repeated invalidation/rendering from the Android UI.
- Grid does not yet implement the full track sizing algorithm, `minmax()`,
  `auto-fit`, `auto-fill`, named lines, placement spans, or subgrid.
- Flexbox does not yet implement the complete flex-basis/grow/shrink and
  cross-axis alignment algorithms.
- Gradients currently support only two-stop linear gradients; radial/conic,
  multiple stops, color spaces, and repeating gradients are unsupported.
- Transforms do not yet support rotate/skew/matrix/3D or transform-origin.
- Pseudo-elements support literal quoted `content` only; `attr()`, counters,
  generated image content, and pseudo-element cascade details are unsupported.
- Custom-property parsing is intentionally small and supports a single `var()`
  substitution per declaration; complex nested var() expressions are not
  guaranteed.
- CSS selector, cascade, inheritance, units, and parsing coverage remain a
  limited subset; this is not a standards-complete browser engine.

Run the host-native smoke test from the `tests` directory with a C compiler,
linking `dom.c`, `css.c`, `layout.c`, and `renderer.c` with pthread support.


## Native DOM foundation (v0.1.0 DOM foundation)

This iteration adds reusable native DOM primitives to the C engine:

- Generic HTML attribute storage and `get/set/removeAttribute`-style C APIs.
- Element and text-node creation.
- Append/remove child operations with parent/child bookkeeping and cycle prevention.
- ID lookup, selector lookup and bounded selector-all lookup.
- Text-content extraction and replacement.
- A deliberately small selector matcher for tag, `*`, `.class`, `#id`,
  `[attribute]`, `[attribute=value]`, simple tag/class/id compounds, and a
  basic descendant relationship.

This is a foundation, not a complete WHATWG DOM implementation. It does not
yet provide a standards-complete HTML5 tree builder, live NodeLists,
MutationObserver, Shadow DOM, event dispatch/capture/bubble, full CSS selector
grammar, JavaScript `Document`/`Element` bindings, or complete CSS3 parsing,
cascade and layout. Existing native renderer limitations remain. No Chromium
or Android WebView is introduced.

See [docs/NATIVE_DOM_API.md](docs/NATIVE_DOM_API.md) for API ownership and selector limitations.

## Native event-system milestone

The native DOM now includes capture/target/bubble event dispatch, once listeners,
listener removal, and propagation/default-prevention controls. See
[docs/DOM_EVENTS.md](docs/DOM_EVENTS.md). This does not yet expose browser
JavaScript `EventTarget` methods; JavaScript remains unavailable unless QuickJS
is separately supplied and enabled.


## CSS selector/cascade and JavaScript DOM bridge

The native selector matcher now supports compound selectors, descendant/child/adjacent-sibling combinators, selected structural pseudo-classes, basic attribute selectors, specificity ordering, and `!important`. See `docs/CSS_SELECTORS_CASCADE.md` for the exact supported subset.

An optional QuickJS bridge exposes an initial `document` and wrapped Node/Element API when QuickJS source is supplied and `LITE_WITH_QUICKJS=ON` is enabled. The default build does not bundle QuickJS, and the current evaluation bridge does not persist DOM mutations into the rendered page. See `docs/JAVASCRIPT_DOM_API.md`.


## Rendering and browser UI iteration

This iteration improves the native rendering pipeline without adding Chromium or Android WebView:

- The HTML tokenizer now skips doctype/processing declarations, recognizes the full common void-element set, tolerates whitespace before self-closing slashes, and decodes common named/numeric character references in text nodes.
- The Android loader resolves and fetches up to 12 ordinary external `rel=stylesheet` links (each capped at 512 KiB) and injects the CSS into the document before native parsing. Relative stylesheet URLs are resolved against the final page URL.
- Native layout is measured before bitmap allocation, so pages no longer always allocate an 8192-pixel-tall bitmap. Height remains capped at 8192 pixels.
- Page images are fetched and decoded with bounded count/size and displayed after the native page bitmap. **Their exact DOM positions are not yet preserved**; inline image painting in the native layout tree remains future work.
- Browser chrome is simplified: compact LITE header, one address field, fewer visible controls, and an icon-only bottom toolbar.

Remaining important gaps: this is still not an HTML5 tree-builder (no full foster parenting/adoption-agency algorithm, implied element insertion, robust malformed-markup recovery, or complete entity table). The text rasterizer remains a tiny bitmap font, not a Unicode shaping engine. QuickJS is still optional and not bundled; page scripts are not executed as part of navigation, and JavaScript DOM changes are not synchronized to rendering. The CSS engine remains a deliberately limited subset. Android APK build and on-device rendering have not been verified in this environment.

## Box model, layout and compact toolbar milestone

The native layout pass now distinguishes the CSS content box from the outer border box for supported pixel widths and heights. It applies per-side margin and padding, border width, `box-sizing: content-box | border-box`, min/max width and min/max height, block-flow placement, basic inline wrapping, flex row/column wrapping and gaps, and grid row sizing. `overflow: hidden` / `clip` clips descendant painting to the element's padding box. `overflow: auto` and `scroll` are parsed but do not yet provide an independently scrollable native element.

The Android address field has moved into the top browser toolbar. It stays in a single compact row beside the LITE label and navigation actions; focusing it expands the address input across the toolbar and hides secondary toolbar actions until the user exits editing.

These changes are a constrained native layout implementation, not full CSS 2.1 / CSS Flexbox conformance. Percentage heights, auto margins, margin collapsing, floats, absolute/fixed containing blocks, full inline formatting contexts, flex basis/grow/shrink, align-content, and nested scrolling remain incomplete. Android Gradle compilation must be run in an environment with Gradle and the Android SDK installed.


### Layout follow-up

The native flex row now supports grow/shrink/basis, common flex shorthand, wrapping, gaps, justify-content distribution, and cross-axis alignment. Text measurement uses proportional UTF-8 code-point advances. The built-in bitmap rasterizer is still a fallback font (no FreeType/shaping); nested CSS overflow containers clip but do not yet have independent touch scrolling. See `docs/BOX_MODEL_LAYOUT.md`.
