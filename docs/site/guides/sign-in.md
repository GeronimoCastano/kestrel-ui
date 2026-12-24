# Sign-in

`kui.signin` signs people in with Apple, Google, GitHub or another company. It needs a
server of yours, which holds the company's secret and gives the app a session. The Kestrel
guide [Sign-in](https://geronimocastano.github.io/kestrel/signin/) has a finished server
and says which companies suit which app.

```kestrel title="account.kes"
--8<-- "examples/ui/signin/account.kes"
```

`SignIn` goes in the app's state and needs three calls:

- `open` in `onStart` reads the session of the last launch from the system's secure store.
- `handle` in `onEvent` follows the buttons and the answers.
- `opened` in `onOpen` takes the link that brings a phone back to the app.

The buttons take their messages from `start("google")`, `cancel()`, `signOut()` and
`remove()`. Show `cancel()` while `status` is `Waiting`: the app cannot see that someone
closed the browser. `problem` holds a sentence to show when a step fails.

## Requests of a signed-in person

`headers()` gives the header that tells the server who is asking:

```kestrel
httpRequest(app, "GET", "https://shop.example/orders", headers = s.account.headers(), msg = ORDERS)?
```

When the server answers with status 401, call `forget()` and show the sign-in buttons.

## Phones

Choose a link scheme that nobody else uses, such as `com.example.shop`. Give the same one to
`SignIn` and to the server. Package an Android app with it:

```sh
APP_SCHEMES="com.example.shop"
```

iOS shows Apple's own sign-in sheet and needs no scheme in the package. Desktop systems open
the browser, which comes back to a port of the same computer.

## Store rules

An app on Apple's store that offers Google or GitHub must also offer a choice that shares
only a name and an email address and can hide the address, such as Sign in with Apple. It
must also let people delete their account in the app, which `remove()` does. Each company
has rules for the look of its button. Read them before you draw one.

## Test it

`KUI_SIGNIN_FILE=page.txt` writes the address to a file instead of opening the browser, so a
test can visit it. `make test.signin` does this with a pretend server.
