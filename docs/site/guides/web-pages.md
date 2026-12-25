# Web pages in the app

Kestrel UI draws its own controls and needs no browser. Some things only exist as a web page, though: a form
of your bank, a help page, the HTML of a mail. `WebPage` in `kui.web` shows such a page in a box of your app. For
a map there is [`MapView`](maps.md).

```kestrel
--8<-- "examples/ui/web/reader.kes"
```

Keep the page in the state, open it in `onStart` and pass each event to `handle`. `view` draws the box. It
scrolls with the rest, takes round corners and lies under your dialogs and menus.

`status` says what the page does, and `title` and `address` follow it. `back`, `forward` and `reload` work as in
a browser, and `canGoBack` tells whether a back button has somewhere to go. When a page cannot load, the box says
why and offers the person's browser.

## Show HTML

`show` takes HTML that you have as text. Turn scripts off when somebody else wrote it:

```kestrel
class Mail {
    public var letter : WebPage = WebPage(key = "letter", scripts = false)
}

// In onEvent or in a handler that has the app:
mail.letter.show(app, body)
```

Links in it open in the person's browser.

## What a page may do

- It needs `https`. `http://localhost` works while you develop.
- The box opens the sites in `sites`, with their subdomains. Without a list it stays on the site of the first
  address. A link to any other site opens the person's browser. `"*"` allows every site.
- It cannot reach your app, its files, the camera or the microphone.
- It forgets its cookies when it closes. Pass `remembers = true` to keep them.

Do not sign people in this way. Google refuses it, and a person cannot check the address of a page in your box.
[Sign-in](sign-in.md) uses the browser that already knows their passwords.

## What it needs

| | Web view |
| --- | --- |
| macOS and iOS | WebKit, part of the system |
| Android | Android System WebView, part of the system |
| Windows | WebView2, part of Windows 11 and of an updated Windows 10. The packager adds its loader |
| Linux | WebKitGTK 4.1. The `.deb` package of an app with a page recommends it |

A page takes the memory of a browser tab, and an app without a `WebPage` never loads the web view. Eight pages
can be open at a time. Call `close` for one that nobody sees.

On Linux the menus, choice lists and message boxes of a page do not open. On Android all pages of an app share
their cookies.

Under `kestrel test` no page loads. `open` gives a page that is ready at once, so a test can go on.
