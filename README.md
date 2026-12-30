# LITE Browser 0.1.0

LITE Browser is an Android browser project built with Kotlin, Jetpack Compose Material 3, and a native C rendering engine.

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

## Current limitations

This release is not a standards-compliant browser. CSS support is partial: full specificity and `!important` handling, pseudo-classes, attribute selectors, generated content, tables, float and clear layout, absolute and fixed positioning, complete inline formatting, line boxes, and robust percentage and unit resolution are not implemented. CSS `float` and `position` are parsed as metadata only.

Text rendering uses a built-in bitmap font. UTF-8 is decoded, but full Unicode shaping, font fallback, kerning, TTF/OTF support, and FreeType rendering are not available in the default build.

Images are decoded by Android but are displayed separately from their positions in the DOM layout.

QuickJS and FreeType are optional build integrations. Their source trees are not included in this repository, and both options are disabled by default. JavaScript execution is therefore unavailable in the default build.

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

HTML input → C DOM → CSS subset → C layout → C ARGB rasterizer → Android Bitmap → Compose UI.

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
