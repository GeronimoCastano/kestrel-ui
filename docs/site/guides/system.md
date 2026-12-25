# Photos, location and sharing

Three messages for a button ask the system for something and bring the answer back to your state.

```kestrel title="trip.kes"
--8<-- "examples/ui/system/trip.kes"
```

## Photos

`ui.photos` opens the photo picker of the phone, or a file dialog on a computer. Your app sees only the
photos that the person picks, so no permission is needed. On a phone the files are copies in a temporary
folder. Move the ones you want to keep into `dataDirectory("com.example.trip")`.

An empty list means that the person closed the picker.

## Location

`ui.location` asks once where the device is. The system asks the person first and shows the reason that
you give when you package the app:

```sh
APP_LOCATION="Shows shops near you" tools/package/app.sh ios-simulator trip.kes trip com.example.trip .
```

Without a reason the answer is an `Error`. It also is one when the person refuses, when location is
turned off, or when nothing is found within a minute. Its message is a sentence that you can show.

`accuracy` says how far off the place may be, in metres.

## Sharing

`ui.share` opens the share sheet with a text, a link or files. Linux has none, so a dialog there offers
to copy the text or to send it by email.

## Copying a picture

`clipboard.writeImage(app, path)` in `kui.clipboard` copies a picture for other apps, and
`clipboard.readImage(app, path)` saves the copied one as a PNG. Both return `false` when there is none.

## Test it

A test gives the answer before the click that asks:

```kestrel
window.answer("52.52 13.405 20")
window.click("Where am I?")?
window.wait(50.0)?
window.click("Share")?
assertEq(window.shared()?, "52.520, 13.405")
```
