# Changelog

## Unreleased

- `ui.near(key, build)` builds a part of a long page only when it is near the screen, and leaves room for it otherwise. `near = true` of
  `MarkdownLook` does that for each paragraph. A chat of 60 long answers scrolls about 15 times faster.
- A word beside a formula is one element instead of two.
- A list with `settleMs` comes to rest. While it scrolled, and far down a long page also after that, its rows settled again in each frame,
  which used the processor without end.
- `SMOOTH`, `SNAPPY`, `BOUNCY` and `spring(bounce)` are an `ease` that moves as SwiftUI's springs do. One that is sent elsewhere on its way
  keeps its speed, and so does one that takes over from a finger.
- `look()` has the pace of a sheet and of a scroll on each platform, and sheets use it. `scrollEase` sets the curve of `scrollMs`.
- `MenuItem` has `apart` for a new section, `inside` for an entry in a submenu, and `msg` for a message of its own.
- `glassButton(..., strong = true)` is the button that confirms a sheet. The word on the others is lighter, as on iOS.
- `systemSwitch` has `tint`.
- A list that scrolls to its end arrives in time. Each point by which the page changed on the way started the movement again.
- A row that a finger held and then scrolled showed twice on iOS.
- `pullToRefresh` of `kui.controls` loads a list again when somebody pulls it down, as on iOS. `wheel` and `timePicker` turn under the
  finger. `searchBar` of `kui.glass` is the search field at the foot of a page.
- `ui.network()` says whether the device is offline or on mobile data, and the app draws again when that changes. `ui.textScale` is the text
  size in the settings of iOS. `TestApp` has `useNetwork`, `useTextScale` and `useBounce`.
- `ui.folder` picks a folder. `preview` of `kui.system` shows a file over the app on iOS, where a picture can be zoomed. `pdfText` and
  `drawPdfPage` read a PDF on macOS and iOS.
- A phone app with `APP_ORIENTATION=any` turns without
  `mode = WINDOW_RESIZABLE`.
- Font family `9` is the serif face of the system, New York on Apple devices.
- `Live.failure` and `httpFailure(app, request)` say why nothing answered: no network, no such name, refused, too late, or a wrong
  certificate. All of them were a 0. Windows and Android do not tell them apart yet.
- `titlePage` of `kui.glass` has the large title of iOS, which moves into a blurred bar when somebody scrolls. `ui.scrolled(key)` says how
  far a list has gone.
- `shrinkPhoto(path, to)` of `kui.system` writes a smaller, upright copy of a photo to send.
- `KUI_ANIM_TRACE` also prints the events that come from a clock, such as a long press.
- `setImageServer(app, "https://example.com", headers = "Authorization: Bearer abc")` sends a token with the pictures of a server,
  and can pin its certificate. An `image` with such an address needed a download by hand.
- `app.sh ios-simulator` builds without the optimiser, which took most of the time. `APP_OPTIMIZE=2` turns it on.
- `swipeActions` of `kui.controls` lets a finger slide a row to the left, with buttons such as Rename and Remove behind it.
- `readEarlier` of `kui.secrets` and `kui.preferences` reads what an older version of an iOS or Mac app, written in Swift, kept in
  the Keychain and in `UserDefaults`.
- The lists in a `ui.sheet` start at their top when it opens again. They stood where somebody had scrolled them before.
- A text with `shrink` keeps the height of its lines in a full `scroll`. It was squashed to nothing.
- `text(..., lineLimit = 2)` shows two lines at most and ends the second in an ellipsis when more follow.
- `ui.animate(key, target, from = Some(0.0))` moves a value that is new, such as a bar that grows as it appears.
- `ui.allowNotifications(...)` asks whether the app may show notifications, or only looks with `asks = false`.
- `ui.hideStatusBar()` hides the clock and the battery of a phone while the view calls it.
- `setDefaultFont(app, 4)` sets each text that names no font in the system's. It took a `fontFamily` on every one.
- `skipBackup(path)` of `kui.system` leaves a file or a folder out of the backups of an iPhone or a Mac.
- `onEvent` that returns `true` ends the event there, so the control under it does not answer. The result was ignored.
- `nowPlaying` with `skips` and `leap` has both on iOS and macOS: the buttons go the seconds, and a headset asks for the next sound.
- `column` and `row` take `grayscale`, as `box` does.
- On iOS `contextMenu` lifts the element over the dimmed page, with the system's menu beside it, and `symbols` gives its
  actions icons. The menu covered the element before.
- A phone app behind another one rests. On iOS it ran on for the seconds before the system stops it, and on Android each live
  connection sent a ping every 30 seconds for as long as the app was open, which keeps the radio awake. The connection
  now ends there, and `Live` opens it again when the app is back. An app that plays sound goes on as before.
- `EventKind.Focus` comes when a window or a phone app is in front again. Nothing sent it.
- `haptic(app, Haptic.Selection)` names what to feel, and `Soft`, `Rigid` and `Selection` are new. Haptics on iOS come without
  the delay of a motor that has to wake up, and Android uses the effects that the phone's maker tuned.
- An iOS app opens without a black moment. Its launch colour stays until the first frame is drawn and fades into it.
  `APP_LAUNCH_COLOR=1644F9`, or `FFFFFF,101010` for light and dark, sets that colour when you package.
- On iOS a page comes and goes with the spring of the system's own. After a swipe back it goes on at the speed of the finger.
  It stood still for a frame and then started over, and took longer than in other apps.
- Names of two words are in camelCase everywhere: `nativeTabBarShow`, `nativeTabBarHide`, `tabBarHeight`, `tabBarContentHeight`, and
  the parameters `titleBarStyle` and `titleBarVisible`. It needs a Kestrel with the same change, which has `rStrip` and `io.ePrint`.
- On iOS a field is the system's own while somebody writes in it: the menu with Paste, AutoFill and Select, the handles of a
  selection, the magnifier, autocorrection, suggestions and dictation. The engine drew these itself, or had none. Nothing
  changes in the app's code. Passwords, codes and the code editor keep the engine's field.
- On iOS, Return ends the writing in a field of one line and puts the keyboard away, search fields offer suggestions, and a
  touched field has no focus ring. A layer over a field covers its text.
- `ui.focusedKey` says which element has the focus.
- `ui.float(key, node, atTop = true)` shows a node of your own over everything, sheets included.
- `glassButton` takes `size`.
- The scene behind `ui.sheet` is as dark as in iOS: a fifth in the light and half in the dark. It was two fifths in both.
- A `STICKY` box with a `top` other than 0 stays in its place until the list has scrolled that far. It stood lower from the start.
- On iOS the keyboard goes down with the finger that pulls a list into it, and comes back up with it. It closed at once.
- On iOS the page follows the keyboard from its first frame. It stood still for half a second while the keyboard slid.
- A list stops with a finger slower than 250 points a second, as on iOS, and bounces at the edge as softly. It glided on
  after the slowest drag.
- `ui.input(..., multiline = true, maxHeight = 200.0)` grows with its text up to that height. `lineHeight` spaces its lines.
- `wordBreak = FIT` sets a text as iOS does: no wider than its widest line, and no word alone in the last one.
  `MarkdownLook` takes it too, and `copySymbol` puts a symbol before the word Copy.
- Apps in the iOS Simulator draw with Metal. They drew in software, at a few frames a second.
- `kui.glass` has the system's own controls for a view, with liquid glass where iOS has it: `glassButton`, `glassGroup`,
  `systemSwitch` and `systemAlert`, an alert that can ask for a text. Each leaves the drawing to you where there is none.
- `actionMenu` opens the system's menu out of its button on iOS, and draws a menu elsewhere.
- On iOS the keyboard no longer covers the page or pushes it up. The safe area ends above it and follows its slide, and
  `ui.keyboard` says how tall it is. Pulling a list down puts it away, and a button leaves it open.
- `ui.sheet` takes `page` and `onBack`, for pages that slide in and out inside the sheet. A swipe from the edge pulls the
  page with the finger.
- `scroll(..., settleMs = 320.0)` lets its rows slide to new places when some come or go. `scrollMs` makes `scrollToY` glide.
- The camera on an iPhone or iPad focuses on near things and reads codes with Apple's Vision. It took a lens that could
  not focus on a code held close.
- An iOS app no longer ends when the screen gives it no frame for a tenth of a second, as while another app opens over it.
- A call of an agent or of `--call` no longer runs the handler of `ui.onBack`. Both events had the same number, so a call
  could close the page or stop the work that the page showed.
- The screen turns off after the time that the person set. An open app kept it on. `ui.keepAwake()` asks for that.
- `ui.sheet` slides a page up over the scene. A finger pulls it down, also from a list that is at its top.
- `kui.speech` reads a text aloud: `speech.say(app, "Здравствуйте", language = "ru")`. `rate` slows it down.
- `ui.region`, `ui.firstWeekday` and `ui.clockHours` give the person's region, the first day of their week and whether they
  read 18:30 or 6:30 pm. `testApp` takes them too.
- `notify` takes `days`: `7` brings a message back every week and `1` every day.
- `nowPlaying` takes `leap`, the seconds that the buttons for forward and back go on the lock screen. It was always 15.
- On iOS a sound that was paused before a call stays paused after it. It started to play.
- A tap that a slow frame kept waiting is a tap. It became a long press.
- Apple's rounded letters, `fontFamily = 6`, stand as close as in SwiftUI. They took a tenth more room. On an iPhone they
  show at all, where the plain system font stood in for them.
- A mark that Apple's fonts have no place for, such as the stress mark of `о́`, stands over the middle of its letter. It stood
  beside it, and went through capitals.
- A package carries the pictures and sounds that an app in a project of its own names under `assets/`. It left them out
  without a word.
- Text on an iPhone or iPad is as heavy as in other apps. It was drawn with the thicker strokes of a Mac.
- `systemIcon` keeps its size in a row that stretches its children. It grew with the row.
- `markdown(..., form = MarkdownLook(...))` sets the font, sizes and distances of the parts, puts a bar over code blocks and makes
  tables as wide as their cells. Without it nothing changes.
- `ui.load`, `httpRequest` and `Live` take `certificate`, the SHA-256 of the one certificate that the server may show. An app can now
  talk to a computer at home that has a certificate of its own.
- On macOS and iOS an app lives on after a live connection ends. It crashed up to 30 seconds later.
- `systemIcon` of `kui.icons` draws Apple's SF Symbols on macOS and iOS, and an SVG that you name elsewhere.
- `ui.input` takes `focusRing` and `fontFamily`, as `input` of `kui.ui` does. `TextBinding.input` takes `fontFamily` too.
- An iOS app starts when it is installed over a version made with another framework, such as SwiftUI. Its screen stayed black.
- The guide to native code says how your own code wakes the app: `kk_wake`.
- An iOS app with an icon packages in a folder that the helper of Xcode's icon tool may not read, such as Documents.
- `math` of the new module `kui.math` draws a formula written in TeX, and `markdown(..., formulas = true)` draws those between
  dollar signs. `markFormulas` does it for blocks that you keep. Formulas look as LaTeX sets them: New Computer Modern Math
  comes with the framework, and any other OpenType font for mathematics works through `fontLoad`.
- `markdown(..., highlight = ...)` colours code blocks with the spans that your function gives.
- `ALIGN.baseline` lines texts up on the line that their letters stand on. It lined up the bottoms of their boxes. Fields,
  buttons and boxes with texts inside follow.
- `measureText` gives the ascent, descent and x-height of a font, and where the ink of a text starts and ends.
- A text may have a size between whole points, such as `14.5`. It was rounded.
- `fontFeatures` of `text`, `input` and boxes turns OpenType features on and off, as CSS writes them: `"calt" 0` draws code
  without ligatures.
- `textOverflow = 1` draws its ellipsis for texts with spans and for `whiteSpace = 3`, as CSS does. It cut them off.
- An emoji with a skin tone shows as one picture. Some showed a box for the tone.
- A line thinner than a pixel, such as a rule 0.6 points high, always shows. It vanished on some rows.
- `frameIn` asks for one frame after some time, for a clock or a caret that changes less often than the screen.
- An animation that the engine runs by itself no longer calls your view for each frame.
- `run(..., titleBarStyle = ...)` chooses how the title bar looks, and `dragsWindow` makes a box move the window as a title
  bar does.
- `eventMods` says which modifiers are held as `MOD_SHIFT`, `MOD_CTRL`, `MOD_ALT` and `MOD_GUI`, as its page said. It gave the
  numbers of the windowing library. `eventRightMods` tells the keys on the right.
- `nodeKey` gives a long key back whole.
- On macOS a press lands where it happened when no move of the pointer came before it. It landed where the pointer was last seen.
- On macOS a key press that another app sends, such as Command-V from a dictation app, keeps its modifiers.
- On macOS a label no longer offers assistive technology a press that does nothing.
- An app that calls `guardClose` itself gets the `Close` event and stays open until it stops. `run` took the guard away.
- A task of `std.wake` wakes an app that sleeps.
- A headless run with `KUI_WEB_LIVE` waits for its web pages, and its snapshots show them.
- `tools/package/macos_app.kes` takes `--link`, `--scheme`, `--file-type` and `--opens-folders`.

## 1.6.0 - 2026-12-28

This release targets Kestrel 0.12.0.

- `sidebar(..., title = "Notes")` of `kui.widgets` shows the name of your app above the items, and `title = ""` shows none.
  Without `title` it says `kestrel`, as before.
- A page that scrolls stays where it is when a menu, a list, a calendar or a dialog opens over it. It jumped to the top.
- A list, a menu, a calendar or a second dialog that opens in the content of a `ui.dialog` is on top. It opened behind the
  dialog, where nobody could use it.
- On a phone, the long title of a second window stays on one line and ends in `…`. It ran out of its bar.
- Enter starts a new line in `ui.input(..., multiline = true)` and in a `TextBinding` drawn with `multiline = true`. It did
  nothing.
- The arrow keys, Page Up, Page Down, Home, End and Enter work in a `table` and a `tree` in a second window. They did nothing.
- A `table` or a `tree` with a `height` keeps it on a page that scrolls. A long page squeezed it to a line.
- `ui.popover`, a list or a menu goes over an anchor that fills the window, and stays at the edge when its anchor scrolls away.
  It opened outside the window.
- In `kui.testing`, `click` refuses a row that scrolled out of its list, and `reachable` is false for it. The click went to
  the page behind the list and the test passed. `scroll` works in a window that `useWindow` chose.
- `ui.list`, `table` and `tree` keep the `width` you give them inside a row. They took a share of the free space beside them.
- A `checkbox`, `radio` or `toggle` without a label takes only its own width. It kept the gap for a label.
- `navigate` of `kui.router` opens a page however many are behind it. It ignored the seventeenth.
- The tick of a `checkbox` keeps its shape in a window that runs from right to left.
- A long option of a `select`, a `menuButton` or a `contextMenu` stays on one line and ends in `…`. It ran over the next one.
- A chart in a box without room draws nothing and reports nothing. It printed a message about a missing picture.
- A screen that changed looks the same as that screen built new. Text that moved by part of a pixel stayed blurred, and a
  text whose padding changed stayed where it was. `rowGap` and `columnGap` held on after a screen took them away.
- A button is as wide as its own label. Next to a text in another font it took that font's width.
- A box with `backdropBlur` that is scaled down shows no stray pixels.
- An emoji in a text with `textStrokeWidth` shows as the font draws it. Its outline took colours from other letters.
- `app.close()` of `kui.testing` gives back what the app held, so one test can open more than 16 apps.
- In a `sortable`, a row that you put back in its place stays there when other rows arrived meanwhile.
- The lines of a chart whose numbers lie close together have different labels: 1.081, 1.082, 1.083 for an exchange rate.
  Each said 1.08. The tooltip and the screen reader give the same decimals, and `chartNumber(0.002)` is `0.002`, not `0`.
- A `tree` opens a folder that holds itself, as a link can make one. It closed the app.
- `markdown` shows a text of any length. A message with 2,730 list items closed the app. After some 6000 elements the rest
  of a text shows without its looks.
- `virtualRows` shows the end of a list that got shorter than its offset. It showed nothing.
- `tools/package/app.sh` makes the files that stores take: `ios-store`, `macos-store`, `android-store` and
  `windows-store`. The guide App stores shows what each store wants from you.
- An iPhone app carries a privacy manifest, an icon of 1024 pixels and what Xcode built it with. It no longer names the
  functions that start other programs, which App Store review refuses.
- The triplets `kui-arm64-ios` and `kui-arm64-ios-simulator` build the libraries for iOS 16. vcpkg's own triplets built
  them for the iOS of your Xcode.
- Android apps target Android 16 (API 36), which Google Play requires. Building one needs Android SDK Platform 36.
- On an iPhone the keyboard no longer covers the bottom of the field that you type in.
- A Linux package describes the app for GNOME Software and Discover.
- A text with a NUL character shows as `�`, and an `image` whose path starts with `<` shows nothing. Each of them closed the
  app, so a server or a message could do it.
- `gitRun` gets a folder whole, whatever its name. A quote in the name ran the rest of it as a command.
- An SVG picture made to be slow or huge draws in a moment. It could stop the app or ask for gigabytes of memory.
- An `svg` whose colour changes in each frame uses a fixed amount of memory. It kept each version until the app closed.
- `ui.onBack(handler, page = f"mail {s.open}")` names a page. In a swipe back on iOS the page follows the finger, over
  the page that it covered. A handler that stays on the page, such as to ask about unsaved work, lets it slide back in.
- `findPlaces` and `findWay` of the new `kui.places` search for a place by its name or address and find the way there
  on foot, by bicycle or by car. They ask free servers of OpenStreetMap or a service that you choose.
  `directions(place)` opens Apple Maps or Google Maps with the way.
- `ui.load(..., wait = 300.0)` asks once the address stays the same for that long, as a search needs that follows what
  someone types.
- `ui.undoable("plan", p => p.stops, move (mut p, stops) => { p.stops = stops })` gives an app undo and redo, with
  Command and Z or Control and Z and as messages for buttons. A click, a drag and the typing in one field are one step
  each. A change from a server empties the history.
- A text field with the focus undoes its own typing first, also in an app with a command on Command and Z.
- `sortable(ui, "tasks", s.ids, row, onMove)` is a list whose rows people drag into another order, with the mouse, a
  finger or the keyboard. Lists with the same `group` exchange rows, as on a board. `across` and `wrap` make a grid.
- `app.swipe(name, hold = true)` rests the finger before it moves, and `app.drag(name, rest = 500.0)` stays at the end
  before it lets go.
- `ui.load(key, url, move (s, reply) => s.show(reply))` asks a server while the view needs the answer. It runs once for
  each key and address, drops the answer when the person has gone elsewhere, and gives the handler a `Response` or an
  Error with a message to show. `method`, `body` and `headers` send something along.
- `testApp(state, view, server = q => Response(200, "[]"))` answers what the app asks the network, and `app.requests`
  lists it. Requests of `ui.load`, `Outbox`, sign-in and `httpRequest` go there. In a test nothing reaches the network.
- `image("photo", "https://…")` shows a picture from the web. It loads in the background once it is near the visible
  part, stays on disk for as long as the server allows, and loads again when the network is back.
  `placeholder(address, node)` stands in for it until then, and `avatar("AL", picture = address, name = "Ada
  Lovelace")` shows initials. The reference said that an address works, but the image stayed empty.
- `markdown(ui, "article", fromHtml(html), picture = move url => Some(url))` shows the article of a feed or an e-mail
  with its pictures. A picture inside a link opens the link, and one among words gets a line of its own. `fromHtml` is
  new in `std.markdown`.
- A picture with a greatest width or height keeps its proportions when it shrinks. A photo 4000 points wide in a
  narrower page kept its full height, with empty space above and below.
- A screen reader gets the whole `label` of a control or a picture. Labels stopped after 159 bytes.
- VoiceOver and TalkBack say the message of a `toast`, the `problem` of a form control and any other node with the role
  `status` or `alert`, as readers on Windows and Linux did. In a `sortable`, they say the new place of a row that the
  keyboard moved, such as "2 of 5". A `badge` is plain text now and no longer interrupts.
- `spinner(ui)` turns while something loads, and `progress(ui, "upload", 0.4)` fills a bar.
- Timers of `ui.after` follow the frames in a run with `KUI_HEADLESS=1` and `KUI_FRAME_MS`, so its pictures are the same
  on every computer. They followed the real clock.
- A slider and a `progress` bar of `kui.widgets` tell a screen reader "40%" in place of "40.0%".
- Tests no longer touch the data of the app on your computer. A test that opened the database, a preference or a
  secret before `testApp` reached the real ones, and tests shared one file. Each test now starts with nothing
  stored. This needs the `kestrel test` of the same release.
- A test on a Mac reads back the preferences that it saves.
- A chart of counts has whole numbers on its axis. Before, bars of 0 and 1 had ticks at 0.2 and 0.4, and bars that
  were all zero had an axis from -1 to 1.
- `ui.theme = W_LIGHT` at the top of a view gives the whole app one theme: controls, fields, icons, text without a color
  of its own, the window behind them, other windows and popovers. `ui.theme = if ui.dark then W_DARK else W_LIGHT`
  follows the system. The `theme` argument of a control still wins, and an app that sets no theme looks as before.
- On paper, text and controls without colors of their own are dark. They were drawn for a dark window.
- `textInput`, `select`, `datePicker` and `text` take `grow`, for a share of the space that is left in a row. A long
  text with `grow` wraps there.
- The handler of `ui.saveFile` can also take the app, as `savePdf` needs:
  `ui.saveFile("Invoice.pdf", move (bill, app, path) => { let _ := savePdf(app, bill, invoice, path)? })`. One button then
  saves a PDF on computers and phones.
- `scroll` with `grow` takes the space that is left and scrolls. Before, it became as tall as its content and pushed
  what stood below it out of the window.
- A field keeps the focus, and a list its place, when a line or a banner appears above it. Before, someone who was
  typing lost the field as soon as a message such as "Not connected" came or went above its row.
- A photo from a phone stands upright. On macOS and iOS a portrait photo was stretched, and on Windows, Linux and
  Android it lay on its side. A WebP or HEIC picture now has a natural size, so `width` alone is enough.
- Pictures are safer to open: Wuffs reads PNG, JPEG, GIF and BMP in place of stb_image, so a damaged file cannot
  reach memory outside its buffers. The formats PSD, TGA, HDR and PIC no longer open on Windows, Linux and
  Android.
- Windows and Android read WebP, and Android reads HEIC and AVIF, through the decoder of the system. Android loads
  a thumbnail of a large JPEG without the whole photo in memory.
- Large photos load in the background, so a page of them scrolls without a pause: opening 24 phone photos held the
  window for 160 ms and now takes 2 ms. The page shows through until a photo is ready. When its size changes, the
  photo stays in place until the sharp one arrives.
- Lists scroll with a finger on phones and touch screens: they follow it, glide on after a flick, stop at the next
  touch, and on iOS stretch at the edge. Before, only the wheel, a trackpad and apps with a scroll view of their
  own moved them. A drag over a button no longer presses it.
- Sliders, the edge of `split` and the columns of `table` follow a finger. A control of your own keeps its drags
  inside a list with `capturePointer`, or with `holdTouch` of `kui.session`. A finger that drags is now a
  `PointerMove` as well as a `Pan`, and its release a `PointerUp` as well as a `Swipe`.
- `app.swipe("list", down = -200.0)` of `kui.testing` slides a finger over a control, and `app.longPress("card")`
  rests one on it.
- Fields and selectable text have a menu with Cut, Copy, Paste and Select all. A right-click opens it, and on a
  phone a long press or a double tap shows it as a bar above the selection, whose ends have handles to drag.
  Before, a phone could not paste into a field or copy from a text.
- `contextMenu` opens after a long press on phones and touch screens, as its page said. In `kui.events` a long
  press is now a `ContextMenu`.
- `ui.onBack(handler)` goes back to the page before: with the Back key or gesture of Android, a swipe from the
  edge on iOS, the side button of a mouse, Command and `[` on a Mac, and Alt and the left arrow elsewhere. Back
  closes an open menu, dialog or page first, and on the first page it puts an Android app in the background.
  Before, the Back key did nothing in an app.
- An Android app that someone left and opened again shows its page at once. The window stayed black until the
  first touch.
- A web page on Android has its right size. A page that loaded before the app had placed it was drawn several
  times too large.
- `app.back()` of `kui.testing` goes back. An app with an event loop of its own reads `EventKind.Back` and calls
  `leaveApp`.
- A slow drag no longer counts as a long press once the finger has moved eight points.
- `ui.language(l)` gives Kestrel UI's own words the language of your app: the menu of a field, the question about
  unsaved work, updates, crash reports, sign-in, system dialogs, screen reader labels and the menus of a Mac app.
  Thirteen languages come with it, `words = ..` adds your own, and `frameworkWords()` of `kui.words` lists the
  texts. The call also turns the window for Arabic and Hebrew, and `datePicker` takes its months, its digits and the
  first day of the week from it. Before, these words stayed in English.
- An alert with three buttons works on phones. iOS refused it, and Android left out the third button.
- An app under test has a clipboard of its own for text, as it had for pictures. Tests of Copy no longer replace
  what you copied.
- `ui.mirror(l.rightToLeft())` turns a window around for Arabic, Hebrew, Persian and Urdu: rows, sides, menus,
  sliders, sideways scrolling and the arrow keys. You write one layout, and handlers read the positions that you
  wrote. `mirror = MIRROR.never` keeps a box as it is and `MIRROR.flip` reflects an arrow. `KUI_MIRROR=1` shows
  any app that way. The guide Languages shows a calendar in Hebrew.
- On a phone, pop-overs, menus, tooltips and messages open right beside their control: the height of the bar with
  the clock counted twice. The page of a second window and the shade behind a dialog reach the edges of the glass.
  A page without a colour is dark, as the window is on a computer: in light mode its text was white on white. The
  clock takes the colour that reads on the page.
  `app.safeArea(top = 59.0, bottom = 34.0)` of `kui.testing` gives a test the edges of a phone.
- Bold text is bold in every script. On Android, Linux and Windows, Hebrew, Arabic, Thai, Chinese, Japanese and
  Korean headings drew the regular font a little thicker; they now use the bold font of the same family, where
  the system has one.
- A native pop-up menu on Windows shows one line for each item, opens at the pointer on a scaled screen and
  answers with the same number as on macOS. On phones its separators no longer show as items.
- An app brings its own C, Objective-C, Swift and Java files, for Bluetooth, NFC or a company's SDK. They sit beside
  a C header, and every packaging script builds them. The guide Your own native code shows one for the battery.
- `split` in `kui.controls` puts two panes beside each other with an edge that people drag, or move with the
  arrow keys.
- `ui.files(run, types = ["csv"])` lets someone pick files. iOS and Android show their file picker, where an app
  could open no document before, and desktops a file dialog.
- `ui.saveFile("spent.csv", move (s, path) => { .. })` writes a file and lets the person choose where it goes, on
  phones and desktops.
- `select` and `datePicker` show their `label` above the control and take a `problem`, as `textInput` does, so the
  controls of a form line up.
- In `kui.testing`, `app.click("Email")` finds the field below the label "Email". When a name fits several things, the
  error lists their keys.
- `search` on `select` in `kui.controls` opens the list with a field that searches it, for lists of countries,
  time zones or contacts. The command palette starts at the best match again after each letter.
- `kind` on `ui.input` and `textInput` says what a field takes, so a phone shows the right keyboard and offers
  saved addresses, codes and passwords. Phones no longer correct the spelling of addresses, names and codes.
- `Player` in `kui.player` plays video and sound from a file or the web on macOS, Windows, Linux, iOS and
  Android, with controls or as a plain picture in your own layout. The guide Audio and media shows it.
- `Player.nowPlaying` shows a sound with its title and cover on the lock screen and in the media controls of
  every system, and the media keys and headset buttons work. On a phone the sound plays on behind other apps.
  The guide Audio and media shows it with a list of songs.
- `Camera` in `kui.camera` shows a live picture of the camera, saves photos and reads QR codes on every system,
  phones included. `qrCode` in `kui.widgets` draws a code. The guide Audio and media shows both.
- `Push` in `kui.push` gets the address for messages that your server sends while the app is closed, through
  Apple on iOS and macOS and through Google on Android. A tap opens the app with the link of the message. The
  guide Notifications shows it.
- `ui.unlock` keeps a page closed until the person shows a finger, a face or the PIN of the device, on macOS,
  Windows, iOS and Android. The guide about photos, location, unlocking and sharing shows it. `biometryRequest`
  works on Windows and Android too.
- `WebPage` in `kui.web` shows a page that somebody else made, in a box of your app: a form, a help page
  or HTML that you have as text. It uses the web view of the system, opens the sites you name and sends
  every other link to the browser. The guide Web pages in the app shows it.
- `MapView` in `kui.map` shows a map with pins and lines on every system, from OpenStreetMap or the service that
  you choose. It moves with a finger, a mouse, a trackpad or the keyboard, and keeps what it saw for use
  without a network. The guide Maps shows it.
- Fixed on Android: an app that waited for input kept one core of the phone busy. It sleeps now.
- Emoji show in color on Windows, Linux and Android, and scripts such as Thai, Georgian and Tamil show there
  too. They used to be empty boxes. The guide Text and fonts tells where the letters come from.
- Fixed on macOS and iOS: Georgian, Armenian, Amharic, Tamil and Bengali showed as boxes, and a small emoji
  stood too high and too close to the next one.
- One app can use 16 fonts of the system at a time, up from 4.
- `eventScale` tells how far a pinch went, and a trackpad pinches now too. A pinch ends when either finger
  leaves, and `eventClicks` counts the taps of a finger.
- `pixelScale` gives the pixels of a point.
- Fixed: `frameTimeMs` stood still in the live preview unless something moved.
- The cache folder of an app stays out of the backups of macOS and iOS.
- `Store` in `kui.store` sells things inside an app through the App Store and Google Play: a full version,
  coins or a subscription. `kestrel test` plays the store itself. The guide Payments shows it.
- Fixed on Android: the keyboard covered a field near the bottom of the screen, stayed closed after a change
  from a text field to a password, and kept the keys of the field before. The Back button closes it now.
- Fixed on Windows: sharing or copying several files could leave some of them out.
- The arrow keys, Page Up, Page Down, Home and End move a `Slider` that has the focus.
- Screen readers read and press apps on Windows (Narrator, NVDA, JAWS) and Linux (Orca). AccessKit joins
  them, and the packagers put its library beside the app. The guide Accessibility tells more.
- TalkBack on Android says whether a box is checked, a control is off or a text is a heading, and its
  volume keys and swipes move a slider. VoiceOver on iOS moves a slider too.
- Fixed: a screen reader's press did nothing on `select`, `menuButton` and other controls that open a list,
  and could reach nothing at all when the page had been drawn again since the reader read it.
- `SignIn` of `kui.signin` takes `passkey` for accounts of the app's own server. The browser offers saved
  passkeys and passwords, suggests a strong password and can use a phone. `choices()` gives the sign-in
  buttons with their labels, in the order that suits the system.
- Fixed: closing a dialog on a phone opened the keyboard when nothing had the focus before.
- Fixed on Linux: `make` could not link an app where the computer has the WebP library.
- Fixed: an app in the iOS simulator had no name for the system's media services.
- Emoji reach TalkBack, tabs and menus on Android. The text went to Java in an encoding that has none.
- Android and iOS tell a screen reader what a field holds.
- A dialog of `ui.dialog` tells a screen reader that it is one.
- An update is checked with Monocypher in place of our own Ed25519 code, and `release.py` signs with it.
  Keys and signatures stay the same. Signing now needs Clang.
- An `https` request no longer follows a redirect to `http`, on any platform.
- Kestrel Music keeps its Spotify login in the system's credential store. It moves an old login there.
- Kestrel UI needs Kestrel 0.12.0, where `??` takes an `Error`.
- `markdown` in `kui.markdown` shows Markdown: headings, lists, tasks, tables, quotes, links and code
  with a button that copies it. The guide Text and fonts shows it.
- `ui.languages` gives the person's languages, and the app draws again when they change. With
  `chooseLocale` of `std.locale` an app speaks each of them, with its own dates, numbers and plurals.
  `testApp(.., languages = ["de"])` tests one, and the guide Languages shows how.
- `ui.dark` says whether the person's system shows dark windows, and the app draws again when that
  changes. `testApp(.., dark = false)` tests the light side. The guide Styling and colors shows it.
- An app that gives no `barColor` gets a title bar in the color of its page, with text that reads on it. The
  bar used to be near black with white text, so a light page had white status icons on Android.
- A `button`, a `menuButton` and a tab grow when their label needs more room, such as a German one. The
  text used to run out of them. A label that fits looks as before.
- `Outbox` in `kui.outbox` keeps an app working without a network. It stores each change in the app's
  database and sends it when the server can take it, in order and across restarts. The guide Working
  offline shows how.
- `ui.window` opens another window of the app, such as an inspector, the settings or a second document. It
  shares the state and keeps focus, fields, menus and shortcuts of its own. A phone shows it as a page.
  `raiseWindow(app, key)` brings it to the front, and `useWindow` in `kui.testing` tests it.
- `savePdf` in `kui.print` writes a view to a PDF file, and `printView` opens the system's print dialog.
  Text stays text, a page ends between rows and lines, and each page can have a header and a footer. The
  guide Printing and PDF files shows how.
- Fixed: on Windows, an app with a light title bar got light buttons on it.
- Fixed: on macOS and iOS, `httpRequest` sent only the last of several header lines.
- The Tab key and screen readers reach each link inside a text.
- The Tab key scrolls to what it reaches. The focus could move to a button out of sight.
- Long pages open faster. A text out of sight is no longer drawn, which took the first frame of a
  page with 115 kB of text from 2.7 to 1.2 seconds.
- Fixed: a click or a tap on a link inside a text did nothing.
- `notify` works on macOS, Windows, Linux, iOS and Android, now or at a time that you give. A tap
  opens the app with your link in `onOpen`, also when the app was closed. A `key` replaces an earlier
  message, and `cancelNotification` takes it back. The guide Notifications shows how.
- `ui.photos` picks photos, `ui.location` asks where the device is, and `ui.share` opens the share
  sheet. The guide Photos, location and sharing shows them.
- `ui.keepRunning()` keeps an app going after its window closes, `ui.command(.., tray = true)` puts a
  command into the menu of an icon in the menu bar or beside the clock, and `everywhere = true` gives it
  a shortcut that works in every app. `openAtLogin` opens the app when the person logs in. The guide
  Tray icon, shortcuts and login shows them.
- `clipboard.writeImage` copies a picture for other apps, and `clipboard.readImage` saves a copied one.
- Fixed: a shortcut follows the letter that the keyboard types. On a German keyboard, Command and Z ran
  the command of Y.
- Fixed: a Linux package no longer carries GLib, which could stop notifications on a newer system.
- A handler of `ui.on` can take the app too: `ui.on(move (s, app) => { ... })`. Functions such as
  `notify`, `openUrl` and `clipboardSetText` need it.
- Windows shows notifications as toasts in the notification centre, in place of the old balloon.
- Fixed: on iOS and Android, a screen reader could keep reading the text from before the last change.
  On Android, touching the screen now finds the button under the finger.
- Fixed: Android lost a link that arrived while the app was starting again.
- AI agents such as Claude can use an app. `run(.., agents = offer([tool("add_note", ..)]))` says
  which functions they may call, `--mcp` connects an agent, and `--call` does the same for a script.
  With `screen = true` an agent can also read the window, click and type. The guide AI agents shows
  how.
- `app.outline()` in `kui.testing` gives what is on screen as text.
- Fixed: Ctrl+C and `kill` had no effect on an app that waited for its next event.
- Fixed: `snapshot` of a real window failed. It worked only in hidden runs.
- Fixed: on Linux, a program that ended without closing its window could crash on the way out while
  the software graphics driver still drew.
- `kui.controls` has controls that open, close and move by themselves, with the pointer, a finger or
  the keyboard: `textInput`, `select`, `menuButton`, `contextMenu`, `datePicker`, `table`, `tree`,
  `commandPalette` and `toast`. A table or a tree builds only the rows on screen. The guide Controls
  and forms shows them.
- `ui.popover` and `ui.dialog` show a node above the scene. They keep the focus inside, close with
  Escape and give the focus back.
- `ui.input` is a text field whose text stays in the app's state, `ui.command` names something the app
  can do and gives it a shortcut, and `ui.after` runs a handler after some time.
- The `tooltip` of a node shows on Windows and Linux too. Nothing drew it there.
- `kui.testing` can `hover`, `rightClick` and `drag`, and an item says whether it is `uncovered`.
- Fixed: a test script's Command or Control key never reached a shortcut.
- `kui.testing` tests an app from `kestrel test`, without a window. `testApp` and
  `testMessages` take what `run` and `runMessages` take, and the test can `click`,
  `type`, `press`, `scroll`, `wait`, `find` and read `app.state`. Time moves only as
  the test asks, so timers and debounced jobs give the same result on every machine.
- `startChild(app, ["program", "argument"])` starts a helper from a list of words. It
  needs no quoting, and it works on Windows, where the old form did not.
- `Recorder` in `kui.audio` records the microphone into a WAV file on macOS, Windows,
  Linux, iOS and Android. Packaging takes the reason that the system shows from
  `APP_MICROPHONE`, or from `--microphone` with `macos_app.kes`.
- Kestrel Chat records and sends voice messages. WhatsApp takes them in a format that
  `ffmpeg` writes; on a Mac without it the recording goes as an ordinary audio message.
- Kestrel Chat shows each message at the time of its own date, so a message from before
  a clock change keeps the hour it was sent.
- `kui.signin` signs people in with Apple, Google, GitHub or any company that your server
  accepts. The guide Sign-in shows an app and a server. iOS shows Apple's sign-in sheet,
  which nobody has tried on a device yet.
- `kui.live` keeps a connection to a server open, for chat, games and shared documents. It
  comes back by itself after a loss. The guide Live connections shows an app and a server.
- Android apps reach the network. The template lacked the permission, and the engine had no way
  to send a request there, so each one ended with status 0. Requests and live connections now
  go through the system's own classes, with its certificates and proxy.
- `loopbackStart` returns `false` when another program has the port. Before, it returned
  `true` and the app waited forever. Port `0` takes a free port, and `loopbackPort` names it.
- The guide Payments shows how an app takes payments through its server.
- `databaseAddress(name)` in `kui.db` gives the address of the app's database for
  `sql.connect` of the standard library. New code can use `std.sql` with its named columns,
  errors and transactions, on the same file as `kui.db`.
- `run` and `runMessages` take `windowsMenu = false`, which keeps Kestrel UI's own items
  (Settings, Check for Updates and About) out of the Windows menu bar. An app with no
  menus of its own then has no bar there, and Ctrl+Comma still opens its settings.
- `shape(d, fill, stroke, strokeWidth)` draws SVG path data that can change on every frame, and
  `smoothPath(points)` makes path data for a curve through points. A wave as wide as a window took
  tens of milliseconds a frame as an `svg` with new markup; as a shape the GPU draws it.
- `run` and `runMessages` take `onFrame`, which runs before each `view` with the milliseconds since
  the last frame. An app that moves all the time no longer needs a loop of its own. `testApp` and
  `testMessages` take it too.
- SVG documents draw `<text>` in the app's fonts, with `text-anchor`, `textLength`, `letter-spacing`,
  `dominant-baseline` and `<tspan>`, and they draw `<mask>`.
- `svg` takes `visualScale`.
- `valueText` on `box`, `row`, `column`, `text` and `button` gives a control the value that a screen
  reader says. `slider` sets it.
- `ZERO_SIZE` is a width or height for an empty box. `0.0` still leaves the size to the layout.
- `tick` names its second parameter `deltaMs`. It was `seconds`, and it always took milliseconds. Code
  that passes it by name has to change the name.
- Faster SVG drawing: the rasteriser skips the rows and pixels that a shape does not reach, pictures
  shown in the last second stay in memory past the 8 MB budget, and a page with more than 16 SVG
  documents no longer draws all of them again when one changes.
- An SVG inside a scaled box is drawn at the size it shows at, so it stays sharp.
- Fixed: an app whose first frame filled the glyph atlas with large text never showed that frame.
- Fixed: more than six dash offsets of one SVG in a frame crashed the app.
- Fixed: a tilted box far from the left edge disappeared, rounded clips inside tilted boxes cut in the
  wrong place, a `rotateY` alone was lost on some frames, and a tilted box inside another was placed
  wrongly.
- Fixed: an inset shadow with a negative `spread` drew nothing.
- Fixed: an SVG arc just short of a full circle drew a sliver, a `clip-path` on a group moved with the
  group's children, `clip-path` did nothing in an SVG file, and a gradient with plain numbers such as
  `x2="1"` was one unit wide.
- Fixed: on Linux, a line that started with `error: ` from a graphics library made an app that ended
  normally ask to send a crash report.
- Fixed: `textWidth` left out spaces at the end of the text, and a text of only spaces was 0 wide.
- The docs of `pointerEvents` now say what it does: `false` also blocks the children, except those with
  `pointerEventsAuto`. `fontLoad` documents that it opens WOFF and WOFF2 files.

## 1.5.0 - 2026-12-23

This release targets Kestrel 0.11.0.

- Each job has one module, so these duplicates are gone. This breaks code that uses them:

  | Removed | Write |
  |---|---|
  | `kui.callbacks` | `ui.on(handler)` |
  | `kui.widgetslight` | `kui.widgets` with `theme = widgets.W_LIGHT` |
  | `kui.render.emit` | `kui.session.emitRaw` |
  | `kui.ui.replaceAll` | `text.replace(old, new)` |
  | the database functions of `kui.session` | the functions of `kui.db` |

- `kui.db` holds the whole SQLite interface. `Database` is its own handle type now;
  code that imports it from `kui.db` needs no change.

## 1.4.0 - 2026-12-23

This release targets Kestrel 0.10.0.

- `make dev APP=path/to/app.kes` rebuilds an app on each save and reopens its
  window in the same place with its state. Fields that have no JSON form, such as
  functions and handles, start fresh, and the terminal names them. Tested on macOS.
- `runMessages` starts an app whose controls send values of an enum you write, as in
  `button(name, send(Open(name)))`, and passes them to your `update` function. An
  app with its own event loop can use `Actions.id` for the same purpose, and
  `Actions.keep` for menu commands. Kestrel Chat and Kestrel Music now use them.
- `kui.chart` draws bar, line and area charts with a legend, hover tooltips and
  keyboard access. `barChart`, `lineChart` and `areaChart` take a list of
  categories and a list of `chartSeries`; `chartStyle` sets the colours, the
  value axis and the labels.
- The light theme (`KUI_LIGHT`) no longer turns SVGs, photos and painted
  backgrounds nearly black. SVG art and painted backgrounds change colour by the
  same rule as boxes, so a chart line matches its legend. Photos keep their colours.
- Apps can update themselves on macOS, Windows and Linux. Pass
  `updates = fromGitHub("me/app", key = "…")` or `fromUrl(…)` to `run`, and sign
  each release with `tools/package/release.py`. The app adds **Check for Updates…**
  to its menu, looks once a day and asks before it installs. See
  [Updating your app](https://geronimocastano.github.io/kestrel-ui/guides/updates/).
- Apps can send crash reports. Pass `crashes = toGitHub("me/app")`, `toEmail(…)` or
  `toUrl(…)` to `run`, and the launch after a crash offers to send one. See
  [Crash reports](https://geronimocastano.github.io/kestrel-ui/guides/crash-reports/).
- Apps open their own links and files. Name them in `APP_SCHEMES` and
  `APP_FILE_TYPES` when you package, and take them in `run`'s `onOpen`. A second
  launch hands over to the running copy. See
  [Files, links and unsaved work](https://geronimocastano.github.io/kestrel-ui/guides/documents/).
- `ui.unsaved` asks "Save changes?" before an app closes. `openFile` and `saveFile`
  in `kui.dialogs` show the system's file dialogs.
- Resizable windows open where people left them.
- `kui.secrets` keeps tokens and passwords in the Keychain, Windows DPAPI, the
  Linux Secret Service or the Android Keystore.
- `execDatabase` and `queryDatabase` take values for `?` parameters, `databaseError`
  returns SQLite's message, and `migrateDatabase` runs numbered schema steps.
- `tools/package/app.sh macos` notarizes the app when `MACOS_NOTARY_PROFILE` or
  `MACOS_NOTARY_KEY` is set.
- Windows apps carry a manifest, so the alerts and pickers use the system's task
  dialogs. Those dialogs show the app's title. The installer is sharp on
  high-resolution displays.
- Files that the system asks an app to open arrive in `onOpen` or as
  `EventKind.Open`. Before, they arrived as dropped files.
- Packaged apps know their own version. `ui.updates.version` and `ui.updates.title`
  read the `app.json` that the packaging scripts write.
- Windows packages can use the network. `httpRequest` goes through WinHTTP there;
  before, a packaged Windows app had no HTTP backend and each request failed.
- `httpReceived` reports a download's progress. Downloads on macOS and iOS go
  straight to disk, and libcurl stops a request after 60 seconds without data
  instead of 60 seconds in total.
- `nativeAlert` shows your button labels on Windows, Linux and Android, and headless
  tests can answer it with `{"type":"menu","choose":"Label"}`.
- Saved preferences work on Windows and Linux. `kui.preferences` keeps them in a
  small SQLite file in the user's data folder; macOS still uses its defaults
  system. Set `KUI_PREFERENCES_DB` to use another file.
- `kui.audio` instrument notes play on every platform. Windows uses the system
  synthesizer. Linux, iOS and Android use a built-in synthesizer with 16 voices,
  which is also the fallback on Windows.
- `kui.keyboard` labels and characters follow the active system layout on Windows
  and Linux, and `keyboard.changed` reports a layout switch there. Choosing a
  layout that is not active stays a macOS feature.
- `keyboard.shortcutLabel("V")` writes a shortcut the way the platform shows it:
  `⌘V` on Apple systems and `Ctrl+V` elsewhere.
- `tools/package/app.sh macos` builds a universal app for macOS 13 and later with
  a disk image. The Linux target adds a `.deb` and an optional AppImage, and the
  Windows target adds an installer when `makensis` is available. All three take a
  title, version, icon and license folder.
- A frame that matches the one on screen is no longer drawn or presented. A still
  macOS window then keeps one frame buffer: on an M2 Max the Chat demo settles at
  51 MB instead of 79 MB, and Music at 42 MB instead of 61 MB. iOS still draws
  every frame. `KUI_REDRAW=1` turns this off to compare.
- The macOS accessibility tree updates the elements that changed and leaves the
  others alone.
- The platform builds share one source list in `engine/sources.cmake`.
  `tests/tools/test_portability.py` checks that each function Kestrel code can
  call links on each platform.
- Text that wraps is shaped once per paragraph instead of once per line and
  width. A window with 40 changing paragraphs builds and draws in 4.4 ms of CPU
  time on an M2 Max, down from 24 ms, with the same pixels.
- An app that keeps showing new text no longer slows down. The cache of shaped
  text filled up after 1,024 strings and every later string searched all of it.
- `hoverScope`, `focusScope` and `activeScope` find their element through an
  index. A view with 900 scoped elements draws in half the time.
- A frame holds 8,192 elements, up from 2,048. A view with more returns an error
  that says so and names the element it stopped at.
- The controls in `kui.widgets` take a `theme`: `W_DARK`, `W_LIGHT` or your own
  colours, as in `W_LIGHT.update(accent = 0x0A7D4FFF)`. `kui.widgetslight` keeps its
  names and draws the same controls with `W_LIGHT`.
- `ui.list` shows a long list whose rows have one height. It keeps its scroll
  position, builds only the rows on screen and draws a scrollbar. `reveal` brings
  a row into view.
- `scrollToY` moves a scroll container once and leaves it to the user, and
  `kui.session.nodeScrollY` reads the offset the next frame draws.
- `kui.list.visibleRows` tells a view which rows of a long list are on screen, so
  a row can hold anything. `virtualRows` and `virtualList` draw rows as tall as
  `rowHeight`; they were always 40 points tall.
- Builders use every parameter they accept. `text` ignored 50, among them
  `hoverOpacity`, `hoverWidth` and `hoverShadowColor`. `column`, `button` and
  `svg` ignored `focusScope` and the focus transforms, `input` ignored
  `maxWidth`, and `row` ignored `boxSizing`.
- Two keys that share their first 63 bytes stay two keys.
- A screen reader reads a text of more than 159 bytes to its end. The engine
  reports labels, tooltips and image paths that it has to cut.
- A text, a text field and the clipboard hold a text of any length. They used to
  stop at 1,023 bytes, and at 4 KB for the clipboard. A key press in a field with
  1 MB of text takes about 9 ms of CPU time on an M2 Max.
- Wrapped text is measured with about half the work, with the same pixels.
- A text field scrolls to its caret and with the wheel. A one-line field did not
  show the end of a value wider than itself, and a click in a multiline field
  could move the text under the pointer.
- `TextBuffer.maxBytes` has no limit by default. Undo steps hold the characters
  that changed, so `undoText` and `redoText` no longer hold whole texts.
- Headless runs work on a machine without a display. An unknown event in a
  `KUI_SCRIPT` file and a `KUI_FRAMES` value that is not a number are reported.
- Elements take less work to build. An element stores its rare settings only when
  it uses one. A view of 1,500 elements runs 12% fewer instructions per frame,
  and Chat and Music run 7% fewer, with the same pixels.
- **Breaking:** rare `Node` settings are read from the part that holds them, such
  as `node.painting` or `node.states`. The `Node` reference lists all six. Views
  that only build elements need no change.
- `text` applies `textEndReserve`. It accepted the setting and ignored it.

## 1.3.0 - 2026-12-21

This release targets Kestrel 0.9.0.

- Package one Kestrel project with `tools/package/app.sh` for Windows x64,
  Linux, iPhone, iPad or Android arm64. The scripts include declared resources.
  Android builds are debug APKs. Device IPAs require signing and provisioning.
- The renderer allocates blur textures only at the resolutions used by each
  frame. It retires unused filter surfaces and shrinks oversized geometry
  buffers after a burst. Large views can give back node storage when closed.
- The image cache respects its byte budget even for a single large texture,
  keeps visible images and retries eviction after the view changes. The
  software renderer now supports image lookup tables.
- Optional display and monospace fonts load on first use. Kestrel tests and
  executable documentation examples run as part of `make verify`.

## 1.2.0 - 2026-12-21

It targets Kestrel 0.8.0.

- `httpHeader(app, id, name)` reads one response header from a completed
  request, with case-insensitive names. Kestrel Music uses `Retry-After` to
  wait out a Spotify quota or rate limit instead of retrying every few seconds.
- Kestrel Music no longer polls a paused player or reloads its queue every four
  seconds. It reads the player again when a playing track should end, after a
  command, or after an interaction, so an idle window spends no request quota.
- `kui.keyboard.character(key, shift, option, capsLock)` returns the text a
  physical key types in the layout selected for display, including shifted and
  Option layers. `kui.session.macKeyCharacter` exposes the same macOS lookup.
- `run` takes an optional `onStart(state, app)` that runs once with the open
  window before the first `view`. Load a font with `fontLoad`, open a database or
  read preferences there. An error from `onStart` closes the window without
  drawing and is returned.
- `cmake --install` installs the fonts, icons and licenses the engine reads to
  `share/kestrel-ui/assets`, and the engine looks there after the app's own
  folder and the source folder. Apps built with a package manager's install now
  get JetBrains Mono, Inter and the `svgIcon` icons. A bundled face that is not
  found is reported once on standard error.
- Font family 7 draws the bundled display face, Lexend Deca.
- `kui.session.customTextInput` lets a custom drawing surface opt into native
  SDL text composition, IME preedit and committed text around its own caret.
- `tools/package/macos_app.kes` is a Kestrel-native packager for any Kestrel
  source. It compiles the app, copies the resource manifest, writes
  `Info.plist`, adds the shared fonts and licences, bundles non-system
  libraries and signs the `.app` ad hoc. `tools/package/macos_apps.sh` still
  packages the bundled demo apps.

## 1.1.0 - 2026-12-20

It targets Kestrel 0.8.0.

### Events and input

- `ui.events.on(key, kind, handler)` delivers pointer, key, focus and wheel
  events to any keyed node through capture, target and bubble phases, as a
  browser does. Handlers call `preventDefault`, `stopPropagation`,
  `stopImmediatePropagation` and `capturePointer`. `ui.events.action` binds a
  button's pointer and keyboard activation to one handler. Apps without listeners
  keep their message dispatch.
- Pointer enter and leave reach only the elements the pointer crossed. A focused
  element that a scene removes still receives its blur.
- `kui.keyboard` names physical keys by position, tracks held keys, and reads key
  labels and input sources on macOS. Test scripts take `scancode` and `repeat`.
- `nodeUnder` returns the topmost painted node at a point.

### Services

- `kui.audio.Sampler` plays overlapping MIDI notes on macOS.
- `kui.preferences`, `kui.dialogs` and `kui.clipboard` read and write app
  preferences, show pickers and alerts, and use the clipboard.

### Background work and components

- `ui.jobs.request` runs a worker off the window thread. Jobs run one at a time,
  report progress, honour a debounce delay, and drop results from a revision that
  changed or a request that went away.
- `ui.components.memo` reuses a pure subtree until an input it read changes.
  `ui.components.state` and `retain` keep local values and cleanup callbacks
  while a key stays mounted. Handlers read and replace those values with
  `event.state` and `event.setState`.
- `tools/inspect_app.py` prints element bounds and an event trace, and compares
  frame times with and without memoization.


### Controls

- The controls in `kui.widgets` and `kui.widgetslight` have a new look: a switch with an inset
  knob that slides, a checkbox with a drawn tick, a radio with a dot, icons with
  drawn strokes, and hover, press and keyboard focus states that fade.
- `toggle`, `checkbox` and `radio` take a `fontSize`. `TextBinding.input`,
  `Ui.textField` and `textEditor` take a `paddingX`. A bound field with a border
  shows focus with an accent border and a glow; `focusColor` sets the colour.
- `transitionFillEase` gives a fill a curve of its own. `run` takes
  `fontSmoothing = false` for the thin strokes of web text on macOS.

### Engine

- A wheel notch eases to its new offset. A trackpad moves content by its exact
  pixels, where ten pixels used to count as a wheel notch.
- Border colours fade with the fill. A node that takes the place of another no
  longer fades from the old node's text colour.
- The engine follows the system's reduced motion setting. Transitions that move or
  resize a node jump to the end; colours and opacity still fade.
- Text in a field starts inside the border and the padding. A placeholder is
  fainter than the text by default and dims with a disabled field.
- A window can hold more than 64 scroll containers without losing an offset.
- Transitions in a headless run start at their first frame after an idle stretch.
- Dragging a scroll bar on macOS moves the content as you drag. It used to jump
  there when you let go.

### Settings

- `Ui.settings` and `settingsCommand` open an app's settings with Cmd+, on a Mac
  and Ctrl+, elsewhere, and add **Settings…** to the menu. A dead menu item used to
  take the key on macOS.
- Kestrel Music has a settings page for its appearance, player layout, playback
  and account. It remembers where you put the player.

### Build from source

- `make` and the scripts in `tools` link the engine in the checkout when Kestrel UI is
  installed through Homebrew too.

### Documentation

- The live components match their web versions in size, colour and timing, and
  their clips run at 60 frames a second.

## 1.0.0 - 2026-12-19

First public release. It targets Kestrel 0.7.0.

### Write apps

- `kui.app` runs a Kestrel app from a state value, a view function and
  inline handlers. `Ui.on` returns a message; `Ui.animate` eases a number.
  `run` owns the window, redraws after a handler and releases the window at exit.
- The UI layer has constructs for columns, rows, boxes, text, buttons, inputs,
  scrolling, images, SVG, gradients, shadows, transitions, gestures and
  accessibility labels. Typed style values cover lengths, colours, alignment,
  cursor, borders and animation curves.
- `kui.look` exposes the accent colour, radii, control height, navigation
  and window material for the build platform.
- Lists virtualise their rows. Routing, text editing, sliders, range sliders,
  widgets, icons and SQLite helpers ship as framework modules.
- The sample interfaces use Kestrel. Chat uses a separate Rust helper for
  WhatsApp. Music connects to Spotify and looks up lyrics on LRCLIB.
  Both apps include offline demos and remember your choice of system,
  light or dark appearance.

### Render and interact

- A C11 engine owns the window, layout, text shaping, input, focus, animation
  and accessibility tree. The public C ABI is the same on every target.
- Render through Metal or D3D12 where available, SDL_GPU on other targets, or
  the software rasteriser. Headless mode is deterministic for snapshots and
  scripted input.
- Text covers shaping, bidi, line breaking and fallback fonts. Native controls
  use Liquid Glass on iOS and macOS, Material on Android and Mica on Windows.

### Ship

- Build and package for macOS, Windows, Linux, iOS and Android from one source.
  A package carries only the assets its app loads.
- The documentation site includes a getting-started tutorial, language and
  platform guides and a generated reference for every public symbol.
- The VS Code extension adds documentation completion, hover, signature help
  and the Kestrel UI: Open Preview command.

### Limits

- macOS is the reference platform for v1. The other targets have their own
  verification tables in the documentation.
- The benchmark measures one 390 x 844 screen. It does not measure idle CPU,
  input latency or scroll jank.
- The first release documents these limits in the FAQ. They will shrink in
  later releases.
