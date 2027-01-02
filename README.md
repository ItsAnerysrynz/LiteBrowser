# LITE Browser 0.1.0

LITE Browser is an Android browser prototype built with Kotlin, Jetpack Compose, JNI, and a custom native C HTML/CSS/layout/rasterization pipeline.

## Version

- `versionName`: `0.1.0`
- `versionCode`: `10000`

## Build requirements

- Android Studio / Android Gradle Plugin 8.9.1
- JDK 17 or newer
- Gradle 8.11.1
- Android SDK Platform 36+
- Android NDK 27.2.12479018
- CMake 3.22.1

Open the project in Android Studio and build the `app` configuration, or run `gradle --no-daemon :app:assembleDebug` where the Android SDK/NDK are installed. The APK output is `app/build/outputs/apk/debug/`.

## Rendering architecture

1. Kotlin fetches the page HTML and inlines a bounded number of external `rel=stylesheet` files.
2. QuickJS is the JavaScript engine and is compiled into the native library when its Git submodule is present. No Android WebView is created or used.
3. The native C engine parses the HTML and CSS, performs its supported layout subset, and rasterizes the visible page into an Android `Bitmap`.
4. Jetpack Compose displays that bitmap. Anchor taps are resolved against the native layout tree and navigated by the Kotlin browser controller.

Inline scripts execute in QuickJS against the native DOM tree. The bridge now supports element/text creation, selector lookup, attributes, textContent/innerHTML, appendChild/removeChild/insertBefore, and event listener registration/removal/dispatch with capture, bubbling, and once options. The current browser-global surface includes window, document.body/documentElement/readyState, navigator, console, location, Event, and per-document in-memory localStorage/sessionStorage objects. After script execution, the mutated native DOM is serialized back to HTML and passed to the native renderer.

This remains a deliberately small browser API subset, not a standards-complete browser engine. CSSOM/style declaration objects, network fetch/XHR, real asynchronous timers, persistent storage across page loads, full URL/History APIs, and native user-input dispatch to retained JS listeners are not implemented yet. Listener callbacks run during the same QuickJS document execution/dispatch lifetime; the JS context is not retained between separate native calls.

## Native CSS/layout support in this source

This is a practical subset, not a standards-complete browser engine. Implemented behavior includes:

- Basic HTML parsing, raw-text handling for `style` and `script`, common entities, attributes, selector matching, specificity, and `!important`.
- Inherited text color/size/weight/alignment, line-height, letter-spacing, white-space handling, and visibility. Android Canvas/Paint now rasterizes text with device-installed font families and platform Unicode fallback; supported variable-font axis settings are passed to Android on API 26+ (with weighted family selection on API 28+).
- CSS custom properties with inherited lookup, nested `var()` substitution, and fallback values.
- Length expressions for common `px`, `rem`, `em`, `vw`, `vh`, `%`, `calc()`, `min()`, `max()`, and `clamp()` cases.
- `@media` width breakpoints/range syntax and system `prefers-color-scheme` light/dark selection.
- Basic block/inline flow, Flexbox wrapping/grow/shrink/basis, row/column reverse directions, common alignment and justification, and simple CSS Grid fixed/`fr`/`repeat()` column tracks. Grid row/column placement declarations are parsed but advanced placement/track sizing is not yet complete.
- Basic relative, absolute, and fixed positioning with top/right/bottom/left/inset offsets. Out-of-flow children do not contribute to normal-flow height.
- Box sizing, margins, padding (including logical padding/margin shorthands), borders, overflow clipping, rounded corners, cumulative element opacity, and approximate box shadows.
- Two-stop linear gradients, common named/hex/rgb/rgba colors, and basic translate/scale/matrix transform parsing.
- Simple literal textual `::before` and `::after` content.

The engine has host-native smoke coverage for CSS variables/math, responsive media queries, color alpha, out-of-flow layout, rounded corners, opacity, shadows, Flexbox, Grid, DOM operations, and event primitives.

## Known limitations (important)

The stylesheet from [akhirpekan.studio](https://akhirpekan.studio/) is **not fully supported yet**. In particular:

- Device-installed font families can now be selected by `font-family` and are drawn with Android's native text stack. Android also supplies per-character fallback fonts for Unicode scripts; this is not the same as CSS `unicode-range` font-face selection. Variable-font settings are forwarded to Android where the selected installed font exposes those axes. Web `@font-face` is still skipped: remote Google Fonts downloading, WOFF2 decoding, font-file caching, and `unicode-range`-based face selection are not implemented, so Google Fonts used only through a website stylesheet will still fall back to an installed family. Text measurement/layout still uses approximate native metrics, so wrapping and baseline alignment may differ from the actual device font.
- CSS background images (`url(...)`), `body:before` texture painting, inline `<img>` positioning, and image backgrounds are not yet composited into the native page bitmap. Page images are still shown separately from their exact DOM positions.
- `backdrop-filter` / `-webkit-backdrop-filter`, blur filters, CSS transitions, keyframe animations, view transitions, and reduced-motion animation behavior are not implemented by the native rasterizer.
- Full CSS Grid track sizing, auto-fit/auto-fill, minmax, automatic placement, spans, subgrid, complete Flexbox sizing (including full cross-axis multi-line distribution and baseline behavior), margin collapsing, floats, sticky positioning, stacking contexts, and fixed-position viewport scrolling are incomplete.
- Border radius is uniform; shadows are a software approximation and only the first shadow layer is interpreted. Gradient support is limited to simple two-stop linear gradients.
- Transform support is limited; rotate, skew, 3D, transform-origin, and full transform-list composition are not implemented.
- Pseudo-element support is limited to simple textual content. `attr()`, counters, generated images, and full pseudo-element cascade behavior are not supported.
- CSS parsing/cascade/selectors remain a subset: selector matching covers common type/class/id/attribute selectors, descendant/child/adjacent-sibling combinators, structural pseudo-classes, `:not()`, and selected interaction-state pseudo-classes. Full `:is()` / `:where()` / `:has()`, complex attribute flags/operators, namespaces, and the complete Selectors Level 4 grammar are not implemented.
- Stylesheet parsing now handles nested blocks, comments, quoted delimiters, selector lists with functional arguments, `@media`, and a conservative subset of `@supports`. Unknown at-rules and unsupported declarations are ignored; this is not a full CSS Syntax or CSSOM implementation.
- CSS custom properties and nested `var()` fallbacks are supported with bounded resolution. Full token-stream semantics, registered properties, `@property`, and cycle diagnostics are not implemented.

Therefore, LITE can now consume more of the computed styling used by this site, but it should not be expected to reproduce the site pixel-for-pixel. Remote web fonts, background texture, backdrop blur, transitions/animations, and some responsive/layout behavior remain visible gaps.

## Native smoke test

On a host with GCC:

```bash
gcc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter \
  tests/engine_smoke.c \
  app/src/main/cpp/dom.c \
  app/src/main/cpp/css.c \
  app/src/main/cpp/layout.c \
  app/src/main/cpp/renderer.c \
  -lpthread -lm -o /tmp/lite-engine-smoke
/tmp/lite-engine-smoke
```

Expected output: `LITE engine smoke test: PASS`.

## Browser features

- Bookmarks and browsing history stored locally.
- Multiple in-memory tabs.
- Downloads handed to Android DownloadManager.
- Dark theme and homepage accent settings.
- Private browsing does not add new visits to local history.

The project is experimental and is not a secure replacement for a fully featured browser.


### Clone with native dependencies

Lite Browser uses QuickJS for its JavaScript engine and FreeType for font support. Clone the repository with its submodules so these native dependencies are present:

```bash
git clone --recurse-submodules <repository-url>
```

If the repository was already cloned, initialize the dependencies with:

```bash
git submodule update --init --recursive
```

The Android build intentionally fails with a clear CMake error when QuickJS is missing instead of silently producing an APK that reports JavaScript as unavailable.


## CSS layout engine: Flexbox and Grid

The native layout engine includes incremental Flexbox and CSS Grid support. Recent additions include stable `order` sorting for flex items, `flex-flow`, cross-axis alignment for column flex containers, explicit grid row/column placement, row and column spans, explicit row sizing, automatic row sizing, and `repeat()` / `minmax()` / `fr` track parsing for common grid templates. `repeat(auto-fit|auto-fill, minmax(...))` uses the minimum track size to calculate responsive equal-width columns.

This remains a lightweight browser layout implementation, not a complete CSS Formatting Context. Complex intrinsic sizing, full min/max-content algorithms, subgrid, named grid lines/areas, dense auto-placement, baseline alignment, writing modes, percentage block-axis sizing, and full Flexbox multi-line `align-content` behavior are not yet implemented.


## Resource and script safety

- Page, stylesheet, and image requests are restricted to HTTP(S); URL credentials and unsupported schemes are rejected.
- Redirects are handled manually, limited to five hops, and HTTPS-to-HTTP downgrades are rejected.
- Network reads enforce byte limits and connection/read timeouts. Stylesheets have a combined one-megabyte budget, and image decoding has per-image dimension and aggregate pixel budgets.
- The native DOM parser rejects input larger than 8 MiB and stops after 100,000 nodes.
- When QuickJS is bundled, each page-script runtime is limited to 32 MiB, a 512 KiB stack, a 2 MiB source payload, and a 1.5-second execution budget.
- Application backup is disabled. The browser continues to use its own native rendering engine; it does not use Android WebView.

These limits reduce resource-exhaustion and unsafe-scheme risks; they are not a complete browser security sandbox. The current engine does not yet implement a standards-complete origin model, cookie isolation, CSP, or full browser process isolation. Avoid using it for sensitive authentication until those protections are implemented and audited.


## CSS engine improvements

The CSS parser now tokenizes declarations without splitting semicolons or colons inside quoted strings and functions, ignores comments safely, and scans nested stylesheet blocks while respecting quoted braces. It supports conditional `@media` and a conservative `@supports` subset, CSS custom properties with `var()` fallbacks, `!important` passes, and additional structural selector matching including `an+b` forms of `:nth-child()`. Reapplying styles at a different viewport resets computed styles first, preventing stale media-query values from remaining active.

The CSS engine is still a purpose-built subset. It does not claim full CSS standards compliance, and unsupported declarations are ignored rather than emulated inaccurately.
