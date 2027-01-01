# Photos, files, location, unlocking and sharing

Six messages for a button ask the system for something and bring the answer back to your state.

```kestrel title="trip.kes"
--8<-- "examples/ui/system/trip.kes"
```

## Photos

`ui.photos` opens the photo picker of the phone, or a file dialog on a computer. Your app sees only the
photos that the person picks, so no permission is needed. On a phone the files are copies in a temporary
folder. Move the ones you want to keep into `dataDirectory("com.example.trip")`.

An empty list means that the person closed the picker.

## Files

`ui.files` opens the file picker of the phone, with the files of the device and of cloud apps, or a file
dialog on a computer. `types` names the extensions that you can read, and `limit` how many files may be picked:

```kestrel title="budget.kes"
--8<-- "examples/ui/system/budget.kes"
```

A phone gives copies in a temporary folder, as with photos.

`ui.saveFile` goes the other way. Your app writes the file to `path`, and the system then asks the person where
it goes. Pass `saved = move s => { .. }` when something has to happen once the file is in its place, such as
marking a document as saved. When the file cannot be saved, a dialog says why.

In a test, `app.answer("/tmp/bank.csv")` before the click stands for the person's choice in both cases.

`ui.folder` picks a folder, except on Android. On iOS the app gets a copy of it. `preview` of `kui.system` shows a file over the app on
iOS, where a picture can be zoomed with two fingers, and opens it in the person's own app on a computer. On macOS and iOS, `pdfText`
reads the words of a PDF and `drawPdfPage` draws one page.

## Location

`ui.location` asks once where the device is. The system asks the person first and shows the reason that
you give when you package the app:

```sh
APP_LOCATION="Shows shops near you" tools/package/app.sh ios-simulator trip.kes trip com.example.trip .
```

Without a reason the answer is an `Error`. It also is one when the person refuses, when location is
turned off, or when nothing is found within a minute. Its message is a sentence that you can show.

`accuracy` says how far off the place may be, in metres.

## Unlocking

`ui.unlock` asks the person to show that the device is theirs. The system asks for Face ID, Touch ID, a
fingerprint or Windows Hello, and for the passcode, PIN or password when that does not work:

```kestrel title="diary.kes"
--8<-- "examples/ui/system/diary.kes"
```

The answer is `true`, `false` when the person gave up, or an `Error` when the device cannot ask. One without a
screen lock cannot, and neither can a Linux desktop. Decide what your app does then: a diary could open and
suggest a screen lock, and an app for payments should stay closed.

It keeps other people with your open device away from a page. The data stays as it is, so tokens and keys
belong in `kui.secrets`. To sign in at a server, use a passkey, as the guide Sign in shows.

The packaging scripts see the call and ask for what the phones need. `APP_UNLOCK="Opens your diary"` replaces
the sentence that iOS shows the first time an app asks for a face.

## Sharing

`ui.share` opens the share sheet with a text, a link or files. Linux has none, so a dialog there offers
to copy the text or to send it by email.

## Copying a picture

`clipboard.writeImage(app, path)` in `kui.clipboard` copies a picture for other apps, and
`clipboard.readImage(app, path)` saves the copied one as a PNG. Both return `false` when there is none.

## Keeping the screen on

A phone turns its screen off after a while without a touch. A recipe or a map asks it to stay on:

```kestrel
if s.cooking { ui.keepAwake() }
```

Call it in each frame that needs it. The next frame without the call gives the screen back to the system. This works
on every system.

## Test it

A test gives the answer before the click that asks:

```kestrel
window.answer("52.52 13.405 20")
window.click("Where am I?")?
window.wait(50.0)?
window.click("Share")?
assertEq(window.shared()?, "52.520, 13.405")
```

For `ui.unlock` the answer is `"yes"`. Without an answer the person gave up.
