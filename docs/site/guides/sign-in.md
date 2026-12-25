# Sign-in

`kui.signin` signs people in with a passkey, a password, Apple, Google, GitHub or another
company. It needs a server of yours, which knows the accounts, holds the companies' secrets
and gives the app a session. The Kestrel
guide [Sign-in](https://geronimocastano.github.io/kestrel/signin/) has a finished server
and says which companies suit which app.

```kestrel title="account.kes"
--8<-- "examples/ui/signin/account.kes"
```

`SignIn` goes in the app's state and needs three calls:

- `open` in `onStart` reads the session of the last launch from the system's secure store.
- `handle` in `onEvent` follows the buttons and the answers.
- `opened` in `onOpen` takes the link that brings a phone back to the app.

`choices()` gives a label and a message for each button. Apple comes first on macOS and iOS
and last elsewhere. The other buttons take their messages from `cancel()`, `signOut()` and
`remove()`. Show `cancel()` while `status` is `Waiting`: the app cannot see that someone
closed the browser. `problem` holds a sentence to show when a step fails.

## Passkeys and saved passwords

`passkey` opens the sign-in page of your own server in the person's browser. There the
system offers what the person saved: a passkey or a password from Apple Passwords, Google
Password Manager, Windows Hello or another manager, after Touch ID, a face or a code. It
suggests a strong password for a new account and saves it. A passkey on a phone works too:
the browser shows a code to scan.

The app sees no password at any time. `http://localhost:8080` works while you develop.
Released apps need a server with your own domain and HTTPS, because a passkey belongs to
one domain.

## Which buttons to show

| App | A good start |
|---|---|
| Any app with accounts | `passkey` |
| On Apple's store | add `apple` when you offer another company |
| For everyone | add `google` |
| For programmers | add `github` |

Google and GitHub need a free registration. Apple needs a paid developer account. The server
answers for the companies that you gave an id and a secret.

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
has rules for the look of its button and offers its logo:
[Apple](https://developer.apple.com/design/human-interface-guidelines/sign-in-with-apple),
[Google](https://developers.google.com/identity/branding-guidelines),
[GitHub](https://github.com/logos).

## Test it

`KUI_SIGNIN_FILE=page.txt` writes the address to a file instead of opening the browser, so a
test can visit it. `make test.signin` does this with a pretend server.
