# Languages

`ui.languages` holds the person's languages with the favourite first, as the system's settings give them.
`chooseLocale` picks the best one that your app has, and its `Locale` writes numbers, amounts and dates.

```kestrel title="trips.kes"
--8<-- "examples/ui/languages/trips.kes"
```

![The same window in English and in German](../assets/shots/languages.png){ width="840" }

## Your texts

Each language is one value of a record. The compiler names the text that a new language still needs, so a
half-translated window cannot ship. A text with a name or a count in it is a function.

`l.plural` picks the form that goes with a count. English has two forms, Hebrew has three and Arabic has
six; a form that you leave out gives `other`.

To add a language, write one more value, add its tag to `among` and give it a line in the `match`.

## The region, the week and the clock

Someone in Germany may read English and still start the week on Monday. Their system knows that apart from the
language, and so does the view:

- `ui.region` is two letters, such as `DE`.
- `ui.firstWeekday` counts from `0` for Monday, as `weekday()` of `std.datetime` does.
- `ui.clockHours` is `24` for 18:30 and `12` for 6:30 pm.

A test gives its own with `testApp(..., region = "DE", firstWeekday = 0, clockHours = 24)`.

## The words that Kestrel UI writes

Some words come from Kestrel UI: Copy and Paste in the menu of a field, the question about unsaved work, the
buttons of a system dialog, the menus of a Mac app, and the labels that a screen reader says. One line gives
them the language of your texts:

```kestrel
ui.language(l)
```

They come in German, Spanish, French, Italian, Portuguese, Dutch, Polish, Russian, Japanese, Korean, Chinese
in simplified characters, Hebrew and Arabic. For another language, or for a word that you would choose
differently, pass your own by the English text:

```kestrel
ui.language(l, words = [("Paste", "Klistra in"), ("Copy", "Kopiera")].toMap())
```

What you leave out stays in English. `frameworkWords()` of `kui.words` lists every text, so a test can tell you
which ones are missing, and `frameworkWords("de").get("Cancel")` gives your own dialog the same word.

!!! note
    No native speaker has reviewed these translations yet. If one reads wrong to you, please open an issue.

## Arabic and Hebrew

Arabic, Hebrew, Persian and Urdu run from right to left, and `ui.language(l)` turns the window around for them.

![The window in Hebrew, with its calendar open](../assets/shots/right-to-left.png){ width="840" }

Rows start at the right, `paddingLeft` and `left` mean the right side, and lists, menus, sliders and the
arrow keys follow. You write one layout, and the positions that your code reads stay as you wrote them.

A map, a chart and a block of code look the same in every language, and Kestrel UI keeps them as they are.
Two values of `mirror` do that for your own boxes:

```kestrel
row(mirror = MIRROR.never, children = keys)     // stays: a keyboard, a clock, the squares of a game
box(mirror = MIRROR.flip, children = [arrow])   // turns like a picture in a mirror: an arrow to the next page
```

## The country counts too

`chooseLocale` keeps the country of the person. Someone in Switzerland gets your German texts, with
`12'500.50` for a number. Someone whose languages you do not have gets the first of `among`.

The calendar of `datePicker` follows `ui.language(l)`: its months, its digits and the day that a week starts
with. A chart writes its numbers as you tell it, with `valueFormat = move v => l.number(v)` in its style.
[The page of `std.locale`](https://geronimocastano.github.io/kestrel/std/locale/) lists everything that a `Locale` writes.

## Numbers that people type

The number pad of a German or French phone has a comma and no point, so `parseDouble` refuses what people type
there. `parseNumber` reads a number the way the person's language writes it:

```kestrel
let l := chooseLocale(ui.languages)
textInput(ui, "price", s.price, move (a, typed) => { a.price = typed }, label = "Price", kind = InputKind.Number,
          problem = match l.parseNumber(s.price) { Error(_) => "Write a number", _ => "" }),
```

Keep the text in your state while someone types, and read the number where you use it.

## A choice inside the app

Keep the choice in your state and put it before the system's languages:

```kestrel
let l := chooseLocale([s.language] + ui.languages, among = ["en", "de", "he"])
```

An empty text in `s.language` matches nothing, so the system decides until the person chooses.

## Testing

A test runs in `en-US`. `testApp(.., languages = ["de-CH"])` opens the app for someone else. To look at a
window in another language, start the app with `KUI_LANGUAGES`:

```sh
KUI_LANGUAGES=de kestrel run --root . trips.kes
```

Call `ui.mirror(true)` to turn a window without giving it a language.

To see how your own app looks from right to left before you have a translation, start it with `KUI_MIRROR=1`.
