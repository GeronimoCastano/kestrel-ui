# AI agents

Your app can offer its functions to AI agents such as Claude and Codex. The
person asks the agent for something, and the agent does it in your app, in the
window that is already open.

Say which functions an agent may call:

```kestrel
record NewNote(
    /// The words of the note.
    text : String,
)

run("Notes", 420, 480, Notes(), view, agents = offer([
    tool("add_note", "Adds a note to the list.", (s, note : NewNote) => s.add(note.text)),
    tool("list_notes", "All notes, oldest first.", s => s.all, readOnly = true),
], about = "The person's notes."))?
```

`offer` and `tool` come from `kui.agents`. [The whole app](../examples/ui/agents/notes.kes)
has 30 lines.

## Write a tool

A tool has a name, a sentence that says what it does, and a function. The
function gets the app's state, as a handler of `ui.on` does, and the window
shows the change at once.

- **What it takes** is a record, or nothing. The agent sees the fields, their
  types, their defaults and their `///` text, so describe each field there.
- **What it returns** goes to the agent. A String goes as it is, a record or a
  list as JSON, and `Done.` when there is nothing to return.
- **When it cannot do it**, return an `Error` that says why. The agent reads the
  message and can try again. The app goes on.

Write `readOnly = true` for a tool that changes nothing. Agents ask their user
less often before they call one.

A slow tool keeps the window waiting. Start long work as you do from a button,
with `ui.jobs`, and return at once.

## Connect an agent

The program itself is the connection. An agent starts it with `--mcp`, the
[Model Context Protocol](https://modelcontextprotocol.io) that agents share. For
Claude Code:

```sh
claude mcp add notes -- /Applications/Notes.app/Contents/MacOS/Notes --mcp
```

Other agents take the same program and argument in their settings:

```json
{ "mcpServers": { "notes": {
    "command": "/Applications/Notes.app/Contents/MacOS/Notes", "args": ["--mcp"] } } }
```

On Windows and Linux, give the path of the installed program. The agent sees the
tools without opening the app. Its first call opens the app if it is closed.

## Call a tool from a terminal

The same tools work in a script:

```sh
notes --tools
notes --call add_note '{"text": "Buy milk"}'
```

A tool that fails ends the command with an error. A tool that returns a picture
prints the path of a file. On Windows, a packaged app writes to a pipe or a file
but not to the console: use `Notes.exe --tools | more`.

## Let an agent use the window

`screen = true` also lets an agent work as a person does:

```kestrel
agents = offer([], screen = true)
```

| Tool | What it does |
|---|---|
| `screen_read` | Reads the window as text |
| `screen_click`, `screen_type`, `screen_press`, `screen_scroll` | Do what a person does, and read the window again |
| `screen_command` | Runs something that `ui.command` named |
| `screen_picture` | Takes a picture of the window |

This is what an agent reads:

```text
textbox "New note" = "Call Ana" [draft] (focused)
button "Add"
scroll
  text "Buy milk"
```

The names are the ones that a screen reader says, so an app that people can use
without seeing it also works for agents. See [Accessibility](accessibility.md).

Tools of your own are faster and make fewer mistakes. Use the window for the
rest.

While you develop, start any app with `KUI_AGENTS=screen` to get these tools
without a change to the code. Your coding agent can then try the app that it
writes.

## What an agent cannot do

- Reach an app that does not pass `agents`.
- Connect from another account or another computer. The app listens on a socket
  that only the person's own programs can open, and opens no network port.
- Read a password field. `screen_read` leaves its text out.

An agent asks its user before it calls a tool, unless the user turned that off.
For work that cannot be undone, such as a payment, show a dialog in the app and
let the person decide.

Phones run no agents, so an app offers nothing there.

## Test the tools

Keep what you offer in a value, and call it with a state of your own:

```kestrel
@test
function anAgentAddsANote() : void or Error with Effects {
    let notes := Notes()
    let _ := offered.call(notes, "add_note", "{\"text\": \"Buy milk\"}")?
    assertEq(notes.all, ["Buy milk"])
}
```

`make test.agents` runs an app that agents call from outside.
