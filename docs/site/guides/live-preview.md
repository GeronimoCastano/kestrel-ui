# Live preview in VS Code

Open a saved `.kes` app and run **Kestrel UI: Open Preview** from the Command Palette. The app runs in a panel beside the code. It animates, scrolls, takes the mouse and the keyboard, and sets the cursor.

![Kestrel UI preview panel showing the button example inside a dark device frame](../assets/shots/live-preview.png)

Saving rebuilds the app and plays back your clicks and typing, so the new version opens in the state you left. While the code has an error, the last working version keeps running, and the panel shows the error.

Choose a size to see the app as a phone, a tablet or a desktop window. Turn on **Inspect** and click a control to go to its key or label in the source. **Restart** opens the app again from its first state.

The preview needs a Kestrel UI version with live frames, newer than 1.0.0.

## Native window

**Kestrel UI: Open in Native Window** saves, builds and launches the native window instead. It starts a new process, so the app starts from its initial state unless the app saves its own state.

The command uses the same compiler and Kestrel UI discovery as checking, including the `kestrel.uiPath` setting.

To keep state across saves in a real window, run `make dev` as described in [Hot reload in development](hot-reload.md).
