# CSS selector and cascade milestone

This milestone expands the native selector matcher used by stylesheet matching and the native DOM query functions.

## Supported selector syntax

- Type, universal, class, ID, and compound selectors (for example `article.card#main`).
- Attribute existence and exact-value selectors (`[hidden]`, `[role="tab"]`).
- Descendant, child (`>`), and adjacent-sibling (`+`) combinators.
- Structural pseudo-classes `:first-child`, `:last-child`, `:only-child`, `:nth-child(integer|odd|even)`, and `:root`.
- A simple-selector argument for `:not(...)`.

Specificity is calculated from the matched selector components and matching rules are applied in ascending specificity and source order. `!important` declarations are applied in a separate higher-priority pass; inline declarations are applied after stylesheet declarations in each priority pass.

## Current limitations

This is not the complete Selectors Level 4 or CSS Cascade specification. Attribute operators other than existence and exact equality are not implemented. `:nth-child()` does not yet support `an+b`, `:nth-of-type`, `:is`, `:where`, `:has`, general sibling (`~`), namespaces, case flags, or pseudo-elements as actual layout boxes. The cascade does not yet implement origins, layers, revert keywords, shorthand expansion, or the full inherited-property model. Complex CSS values and parsing remain intentionally limited.
