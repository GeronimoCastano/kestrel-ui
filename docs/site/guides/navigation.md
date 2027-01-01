# Navigation and routing

`kui.router.Router` keeps an ordered stack of integer routes and a
current route. `navigate`, `back`, `switchTab`, `openModal` and `closeModal`
change it; `current` returns the active route. Use constants for route ids and
map them to view functions in one place.

Android has a Back key or gesture, iOS a swipe from the edge, and a mouse a button at its side. `ui.onBack` takes
all of them, and Command and `[` on a Mac or Alt and the left arrow elsewhere. Call it only when there is
somewhere to go back to:

```kestrel title="mails.kes"
--8<-- "examples/ui/navigation/mails.kes"
```

Give each page a name with `page`, as the example does, and it follows the finger on iOS, over the page that it
covered. `KUI_EDGE_BACK=1` tries this on a computer with a touch screen.

Back closes an open menu or dialog first. With nothing left to go back from, Android puts the app in the
background. A test goes back with `app.back()`.

For a split view or a tab bar, keep the selected tab in state and render the
same `Node` in the content area each frame. Avoid keeping node handles as
application state; they change when the tree is rebuilt.

Platform differences live in `kui.look`: tab-bar navigation on iOS and
Android, sidebar navigation on desktop, and platform titles. `nativeTabs`,
`nativeTabBarShow` and `nativeTabBarHide` expose the real system tab bars.

A modal should trap focus while it is open. Use `trapFocus` and
`restoreFocus` from `kui.session`, then close on Escape unless the modal
has unsaved state. Read the returned focus state rather than assuming the
browser's `document.activeElement` mental model.
