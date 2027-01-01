# Controls and forms

`kui.controls` holds the controls that open, close and move by themselves: fields,
drop-downs, menus, a calendar, tables, trees and a command palette. Each one works with the
pointer, with a finger and with the keyboard, and tells a screen reader what it is.

Your state holds the values. The control tells you about a change, and you store it:

```kestrel title="country.kes"
--8<-- "examples/ui/select/country.kes"
```

Whether the list is open, which row the keyboard is on and how wide a column became are the
control's own business. You store none of it. That is why each control takes `ui` and a `key`.

A long list needs `search`. It opens with a field, and typing keeps the names that fit:

```kestrel
select(ui, "country", COUNTRIES, s.country, move (a, i) => { a.country = i }, label = "Country",
       search = "Find a country"),
```

`ui.theme = W_LIGHT` at the top of the view changes the colours of every control. [Styling](styling.md#one-theme-for-the-app)
says more.

## Forms

`textInput` takes the reason a text cannot be used in `problem`. The field turns red, shows the
reason below, and a screen reader says it. An empty reason means that all is well.

```kestrel title="account.kes"
--8<-- "examples/ui/form/account.kes"
```

A field is 280 points wide. In a row, `grow = 1.0` gives it a share of the space that is left. `width = 0.0`
takes the width of the parent, as a form on a phone does:

```kestrel
row(gap = 12.0, children = [
    textInput(ui, "street", s.street, move (a, words) => { a.street = words }, label = "Street", grow = 1.0),
    textInput(ui, "number", s.number, move (a, words) => { a.number = words }, label = "Number", width = 90.0),
]),
textInput(ui, "city", s.city, move (a, words) => { a.city = words }, label = "City", width = 0.0),
```

`select` and `datePicker` take the same `label`, `problem` and `grow`, so the controls of a form line up. Without
a `label` they show none, and a screen reader says `Select` or `Date`.

The form waits for the first try before it complains. Nobody wants to read that an address is
wrong while they still type it.

`kind` says what a field takes. A phone then shows the keyboard for it and offers what it knows:
the `@` key and your address for `InputKind.Email`, a number pad and the code of a new message for
`InputKind.OneTimeCode`, saved passwords for `InputKind.Password`. The password kinds and `Pin` hide
the text. Only plain text gets spelling correction, and a field of several lines starts its
sentences with a capital.

Read an amount with [`parseNumber`](languages.md#numbers-that-people-type), since half of the world writes
`12,50`.

`kind` checks nothing. People can still paste any text, so keep the `problem`.

`ui.input` is the same field without the theme, the label above and the problem below. Use it
when the design is your own.

## Dates

`datePicker` opens a calendar. The arrow keys move by a day or a week, Page Up and Page Down by
a month. `earliest` and `latest` close the days outside them. `locale` gives it the words, the
digits and the first weekday of a [language](languages.md).

```kestrel title="departure.kes"
--8<-- "examples/ui/date/departure.kes"
```

![A calendar open below its field](../assets/shots/control-date.png){ width="420" }

`wheel` and `timePicker` turn under the finger, as the wheels of iOS do, and `datePicker` stays the better choice for a date:

```kestrel
timePicker(ui, "reminder", s.minutes, move (t, minutes) => { t.minutes = minutes }, step = 5)
```

## Tables and trees

`table` asks for the text of a cell when the cell comes on screen, so ten thousand rows cost as
much as twenty. A press on a title asks for another order, and your state sorts. People drag the
edge of a title to resize a column, and a double click there undoes it.

```kestrel title="files.kes"
--8<-- "examples/ui/table/files.kes"
```

![A table of files sorted by size](../assets/shots/control-table.png){ width="560" }

`tree` takes the ids at the top and a function that says what is inside an id. It asks only for
the folders that are open.

```kestrel title="folder.kes"
--8<-- "examples/ui/tree/folder.kes"
```

## Two panes

`split` puts two panes beside each other, and people drag the edge between them. `sizesRight` gives
the size to the right pane, for an inspector. `onResize` tells you the new width, so that you can
save it for the next launch.

```kestrel title="letters.kes"
--8<-- "examples/ui/split/letters.kes"
```

A phone has no room for two panes. Show one page there and [navigate](navigation.md) to the other.

## Menus

`menuButton` opens its menu below the button. `contextMenu` opens one where someone right-clicks
an element, or holds a finger on it.

```kestrel title="actions.kes"
--8<-- "examples/ui/menu/actions.kes"
```

Text has a menu without your help. A right-click in a field offers Cut, Copy, Paste and Select all. On a phone
a long press or a double tap selects a word, shows them as a bar above it, and gives the selection two handles.
Text with `selectable = true` offers Copy. A field with `secure = true` never offers Cut or Copy.

A menu of your own on a field takes the place of this one. To have none, keep the event:

```kestrel
ui.events.on("field", Kind.ContextMenu, (_s, e) => { e.preventDefault() })
```

## Commands and shortcuts

`ui.command` names something the app can do. It gives you a message for a button, and it can have
a shortcut: Command and a key on a Mac, Control and the key elsewhere. `commandPalette` lists
every command and searches them.

```kestrel title="commands.kes"
--8<-- "examples/ui/palette/commands.kes"
```

![The command palette](../assets/shots/control-palette.png){ width="640" }

Name a command only while it makes sense. The example has nothing to delete at first, so the
palette does not offer it.

## Undo and redo

`ui.undoable` gives the app undo and redo for a part of its state:

```kestrel title="board.kes"
--8<-- "examples/ui/undo/board.kes"
```

`read` picks what people edit, and `restore` puts an earlier value back. The handlers stay as they are: a click, a
whole drag and the typing in one field are one step each. Command and Z undoes the last one, or Control and Z on
Windows and Linux, and with Shift it comes back. A text field that has the focus undoes its own typing first.

The call returns the messages for two buttons, which phones need. A message is `0` when there is nothing to undo.

Only what a person does in the app is a step. When a server or a timer changes the value the history empties, since an
older value would write over the new one. Give each document its own `key`, and save in `restore` too if your handlers
save every change.

## Panels and dialogs of your own

`ui.popover` shows any node beside an element, and `ui.dialog` shows one in the middle of the
window. Both keep the Tab key inside, close with Escape and give the focus back. You say when they
are open, and `onClose` tells you that someone closed them.

```kestrel title="confirm.kes"
--8<-- "examples/ui/dialog/confirm.kes"
```

### Sheets

`ui.sheet` slides a page up over the scene, as phone apps do for details and settings. People pull it down with a finger,
press above it or press Escape, and `onClose` runs:

```kestrel title="recipes.kes"
--8<-- "examples/ui/sheet/recipes.kes"
```

Stop calling it and it slides out by itself. A list in the sheet scrolls, and a pull that finds the list at its top moves the
sheet. `height` makes it lower, and `full = true` covers the whole window, for a player or a game that has its own button to
close.

A press beside a popover only closes it. It does not reach what is below.

## Messages that leave

`toast` shows a message at the bottom of the window and closes it after five seconds. Give it a
way back when something is gone.

```kestrel title="undo.kes"
--8<-- "examples/ui/toast/undo.kes"
```

`ui.after(key, milliseconds, run)` is the timer below it. The app sleeps until then.

## Show that something takes time

`spinner` turns while nobody knows how long the work takes. `progress` fills a bar from 0 to 1. A screen
reader says "Loading" for the first and the percentage for the second, and `label` says of what:

```kestrel title="report.kes"
--8<-- "examples/ui/progress/report.kes"
```

Both use the colors of the theme. Leave the spinner out of the view once the work is done: the app draws every frame
while it turns.

## Tooltips

Pass `tooltip` to a button or a box. It shows after the pointer rests there for a moment. macOS
draws its own; on Windows and Linux Kestrel UI draws one. Phones have no pointer, so never put
something there that people need.

## Testing

`kui.testing` drives these controls as a person does. See [Testing](testing.md).

```kestrel
app.click("country")?
app.press(Key.Down)?
app.press(Key.Enter)?
assertEq(app.state.country, 0)
```
