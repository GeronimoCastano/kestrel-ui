# Accessibility

People who use a screen reader can use your app on every platform. The engine publishes
a tree with each node's key, role, label, hint, value, selected, expanded, disabled and
frame, and the reader of the system reads it and presses what is in it:

| Platform | Reader | How your app reaches it |
|---|---|---|
| macOS, iOS | VoiceOver | the system's accessibility elements |
| Android | TalkBack | a virtual view for each node |
| Windows | Narrator, NVDA, JAWS | UI Automation, through [AccessKit](https://accesskit.dev) |
| Linux | Orca | AT-SPI, through AccessKit |

You add nothing for this. On Windows and Linux the packagers put the AccessKit library
(0.5 to 1.6 MB) beside your app. An app that moves without it still runs, writes a line
to the log and stays silent for readers.

Tests can dump the same tree with `KUI_TREE`.

- Give every interactive node a `role` (`button`, `switch`, `textbox`, ...) and
  a meaningful `label`. A visible `text` child becomes the fallback label.
- Put `selected`, `disabled` and `expanded` on the node whose state they
  describe. `aria`-style hidden naming is not needed.
- Give a control with a value a `valueText`, such as `40%`; a screen reader says it
  after the label. `slider` from `kui.widgets` does so by itself.
- The Tab key reaches every button, field and link in a text, and scrolls to what it
  reaches.
- A node with the role `status` speaks when it appears and when its text changes, and the focus
  stays where it is: "Saved", or "3 results". `alert` does the same at once, for a problem.
  `toast` and the `problem` of a form control have these roles. What the first frame shows stays quiet.
- `ui.dialog` tells the reader that a dialog opened and hides what is behind it.
- The value of a `secure` field never reaches a screen reader or a test tree.
- Use `labelFor` and `focusScope` to associate labels and keep Tab inside a
  dialog. `trapFocus` remembers the previous focus; call `restoreFocus`.
- Images need alt text through `label`; decorative images use an empty role.
- Respect `reducedMotion(app)` for animation and `look().hover` for
  hover-only affordances.

The project's own tests read and press an app through UI Automation on Windows and
through AT-SPI on Linux. Before you ship, use your app once with VoiceOver, TalkBack,
Narrator or Orca. The engine's accessibility tests and the docs site check the semantic tree but do
not replace a real screen-reader pass.
