# Native DOM event system

The C layer now provides an allocation-light event target mechanism:

- `dom_add_event_listener(node, type, callback, userdata, capture, once)`
- `dom_remove_event_listener(node, type, callback, userdata, capture)`
- `dom_dispatch_event(target, &event)`
- `lite_event_prevent_default`, `lite_event_stop_propagation`,
  `lite_event_stop_immediate_propagation`

Dispatch order follows the common DOM model: ancestor capture, target capture,
target non-capture, then ancestor bubbling when `bubbles` is enabled. Listener
identity includes callback, userdata, event type, and capture flag. `once`
listeners are removed after invocation. Listener removal during dispatch is
deferred until the current listener pass finishes to avoid invalidating the
iteration pointer.

The event path is held in a fixed 256-entry stack array, so dispatch does not
allocate a path buffer. Ancestors beyond that bound are not included.

## Current boundary

This is the native event substrate, not the full browser EventTarget standard.
It does not yet implement JavaScript `addEventListener`/`dispatchEvent`
bindings, `AbortSignal`, passive listeners, composed events, Shadow DOM,
trusted/user-agent events, or the complete event interface hierarchy.
The optional QuickJS integration remains disabled unless its upstream source
is supplied in `external/quickjs`; the runtime is not bundled in this ZIP.
