# Framework API conventions

The documentation site, editor hover text and `kestrel doc` use the same source comments.

## Vocabulary and units

- A length, position, radius, font size, shadow or border width is a `double`
  in logical points. State that unit in the parameter row.
- Time is a `double` in milliseconds. Prefer a `Ms` suffix in names.
- Opacity, scale and progress values use 0 to 1. A parameter named with
  `Percent` accepts 0 to 100.
- Angles are degrees. Rotation is clockwise on screen unless the function says
  otherwise.
- A colour is an `Int` in `0xRRGGBBAA` order. `0` means "unset, keep the state
  colour" for an optional colour argument. Use `TRANSPARENT` for an alpha-zero
  colour that must overwrite a state value. `stylevalues.color("#RRGGBBAA")`
  parses the same order.
- `key` is a stable, nonempty string used for tests, preview lookup and the
  source map. Empty means the node has no public identity.
- `message` is the integer a node posts when activated. A register returns
  message IDs; zero means "no message".

## The doc block

Every public function, method, class, trait, record field, enum case, constant
and type alias has a `///` block immediately above it. The block uses these
Markdown sections, in this order. A declaration gets the sections that apply.

````
/// One sentence that says what this is.
///
/// ## Discussion
/// When to use it; layout, animation, accessibility and platform differences.
/// Say what happens on macOS, Windows, Linux, iOS and Android. Mention Liquid
/// Glass, Material and Mica where the result differs.
///
/// ## Parameters
/// | Name | Type | Default | Unit and edge cases |
/// | --- | --- | --- | --- |
/// | `width` | `double` | `0.0` | Points. `0` uses the intrinsic width; negative values are rejected. |
///
/// ## Return value
/// What comes back, including an `Error` case.
///
/// ## Errors
/// Each reachable error and when it happens. Omit the section when none can occur.
///
/// ## Availability
/// macOS, Windows, Linux, iOS, Android. Note any platform-only behaviour.
///
/// ## Example
/// [Press a button](../../site/examples/ui/button/press.kes)
///
/// ## See also
/// - `kui.ui.column`
///
/// ## Topics
/// Layout, Text, Controls, Images, Lists, Animation, Gestures, Accessibility
````

The identifier is the first word of the abstract. Put an empty `///` line
between sections. The parameter table is mandatory for every named argument,
including the receiver. A row states the type, default, unit, range and what
zero, a negative value and omission do. The return-value section distinguishes
`void`, a value, an `Error` union and an optional. The example is a link to a
compiled `.kes` file under `docs/site/examples/`; do not paste code in a doc
comment. The See-also list is for related symbols, not external links.

A field gets a short abstract plus, when useful, `## Discussion` and
`## Availability`. An enum case gets its abstract in the same block as the
enum entry. A container module lists its `## Topics` in the module's opening
paragraph.

## Validation

`tools/doc_coverage.py` checks for missing abstracts, parameters, fields
and enum cases. The compiler reads the Markdown sections from each
declaration and generates the module reference.

## Behaviour notes

`0.0` often means auto for a size and `-1.0` often means unset for a limit.
Those sentinel values are different. State which one an argument uses. Do not
assume a validation exists: some builders clamp, some return `Error`, and some
ignore an invalid value. Say which. A state colour that is not supplied keeps
the base colour; say when an explicit transparent value is required.
