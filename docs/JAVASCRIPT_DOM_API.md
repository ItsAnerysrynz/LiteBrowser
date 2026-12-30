# JavaScript DOM bridge

The optional QuickJS build now installs a small native DOM surface into the JavaScript global scope.

## Build requirement

QuickJS is still optional. To enable the JavaScript bridge, provide the upstream QuickJS source under `app/src/main/cpp/external/quickjs` and configure the CMake option `LITE_WITH_QUICKJS=ON`. Builds without that source keep `nativeHasJavaScript()` false and return the existing runtime-unavailable message.

## Available API in QuickJS builds

`document`:

- `getElementById(id)`
- `querySelector(selector)`
- `querySelectorAll(selector)` — returns a static JavaScript array (up to 512 results)
- `createElement(tagName)`
- `createTextNode(text)`

Wrapped `Node` / `Element` objects:

- `tagName`, `id`, `className`, `textContent`
- `parentNode`, `firstChild`, `nextSibling`
- `appendChild(node)`, `removeChild(node)`
- `getAttribute(name)`, `setAttribute(name, value)`
- `querySelector(selector)`, `querySelectorAll(selector)`

DOM queries use the native selector matcher documented in `CSS_SELECTORS_CASCADE.md`.

## Important limitations

This is an initial DOM bridge, not a complete browser JavaScript environment. It does not yet expose `window`, `Element`/`Node` constructors, `innerHTML`, `outerHTML`, live `NodeList`/`HTMLCollection`, `classList`, `style`/CSSOM, form controls, mutation observers, or JavaScript `addEventListener`/`dispatchEvent`. It also does not implement browser networking, timers, modules, or the full Web API surface.

`nativeEvaluateJavaScriptForHtml(html, source)` evaluates against a parsed HTML tree for that call and returns the JavaScript result string. Mutations are currently confined to that evaluation tree; they are not automatically serialized back into the Kotlin page state or rerendered. The original `nativeEvaluateJavaScript(source)` remains a standalone evaluation entry point with an initially empty document.
