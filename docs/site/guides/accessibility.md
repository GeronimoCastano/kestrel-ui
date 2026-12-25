# Accessibility

The engine publishes a tree with each node's key, role, label, hint, value,
selected, expanded, disabled and frame. Screen readers on macOS and iOS use the
native accessibility bridge; Android uses its accessibility service. Tests can
dump the same tree with `KUI_TREE`.

- Give every interactive node a `role` (`button`, `switch`, `textbox`, ...) and
  a meaningful `label`. A visible `text` child becomes the fallback label.
- Put `selected`, `disabled` and `expanded` on the node whose state they
  describe. `aria`-style hidden naming is not needed.
- Give a control with a value a `valueText`, such as `40%`; a screen reader says it
  after the label. `slider` from `kui.widgets` does so by itself.
- The Tab key reaches every button, field and link in a text, and scrolls to what it
  reaches.
- Use `labelFor` and `focusScope` to associate labels and keep Tab inside a
  dialog. `trapFocus` remembers the previous focus; call `restoreFocus`.
- Images need alt text through `label`; decorative images use an empty role.
- Respect `reducedMotion(app)` for animation and `look().hover` for
  hover-only affordances.

Device passes require VoiceOver on macOS and iOS, and TalkBack on Android. The
engine's accessibility tests and the docs site check the semantic tree but do
not replace a real screen-reader pass.
