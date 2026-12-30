# LITE native DOM API

The current C DOM layer exposes a small, allocation-conscious API:

- `dom_create_element(tag)` and `dom_create_text_node(text)`
- `dom_append_child(parent, child)` / `dom_remove_child(parent, child)`
- `dom_get_element_by_id(root, id)`
- `dom_query_selector(root, selector)` / `dom_query_selector_all(root, selector, out, capacity)`
- `dom_get_attribute(node, name)` / `dom_set_attribute(node, name, value)` / `dom_remove_attribute(node, name)`
- `dom_text_content(node)` / `dom_set_text_content(node, text)`

Ownership:
- Nodes returned by create/parse functions are owned by the caller/tree and released with `dom_free`.
- `dom_append_child` only accepts a detached child; it rejects cycles and already-parented nodes.
- `dom_remove_child` detaches but does not free the child.
- `dom_get_attribute` returns a borrowed pointer. Do not free it.
- `dom_text_content` returns a heap-allocated string; the caller must `free()` it.
- `dom_query_selector_all` returns the number of matches copied into the caller's array, capped by `capacity`.

Selector support is intentionally limited. This API is not a complete implementation of the WHATWG DOM or Selectors Level 4.
