# Navigation and routing

`kui.router.Router` keeps an ordered stack of integer routes and a
current route. `navigate`, `back`, `switchTab`, `openModal` and `closeModal`
change it; `current` returns the active route. Use constants for route ids and
map them to view functions in one place.

For a split view or a tab bar, keep the selected tab in state and render the
same `Node` in the content area each frame. Avoid keeping node handles as
application state; they change when the tree is rebuilt.

Platform differences live in `kui.look`: tab-bar navigation on iOS and
Android, sidebar navigation on desktop, and platform titles. `nativeTabs`,
`nativeTabbarShow` and `nativeTabbarHide` expose the real system tab bars.

A modal should trap focus while it is open. Use `trapFocus` and
`restoreFocus` from `kui.session`, then close on Escape unless the modal
has unsaved state. Read the returned focus state rather than assuming the
browser's `document.activeElement` mental model.
