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

## Arabic and Hebrew

Arabic, Hebrew, Persian and Urdu run from right to left, and so does a window made for them. One line turns
it around:

```kestrel
ui.mirror(l.rightToLeft())
```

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

`datePicker` takes the same value as `locale`, for its months, its digits and the day that a week starts
with. [The page of `std.locale`](https://geronimocastano.github.io/kestrel/std/locale/) lists everything that a `Locale` writes.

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

To see how your own app looks from right to left before you have a translation, start it with `KUI_MIRROR=1`.
