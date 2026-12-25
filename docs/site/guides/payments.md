# Payments

An app asks its server for a payment page, opens it in the browser and then asks the server
whether the money arrived. The app never sees a card number or a secret key. The Kestrel
guide [Payments](https://geronimocastano.github.io/kestrel/payments/) has a finished server
for Stripe and PayPal. Stripe's page also offers Apple Pay and Google Pay.

```kestrel
function buy(app : AppRef) : void or Error with Effects {
    let _ := httpRequest(app, "POST", "https://shop.example/orders", headers = "Content-Type: application/json",
        body = "{\"item\": \"mug\", \"count\": 1}", msg = ORDERED)?
}
```

The server answers with the order and its page: `{"order": "9f2c…", "pay": "https://…"}`.

1. Keep `order`, and open `pay` with `openUrl(app, pay)`.
2. Show "Waiting for your payment" with a button that opens the page again.
3. Ask `GET /orders/9f2c…` when the window comes back to the front, and every few seconds
   while it waits.
4. Show the result when `state` is `paid`.

Send the item and the count, and let the server set the price. A changed app can send any
number.

## What you may sell this way

Physical goods, and services outside the app, can use a payment page. Digital goods that
people use inside an iPhone or Android app usually have to go through the store of the
phone. Read the current rules of
[Apple](https://developer.apple.com/app-store/review/guidelines/) and
[Google](https://support.google.com/googleplay/android-developer/answer/9858738) before
you build a shop.

## Sell through the App Store and Google Play

`Store` in `kui.store` sells a full version, coins or a subscription. The phone shows its own
sheet, takes the money and remembers what a person owns.

```kestrel
--8<-- "examples/ui/store/shop.kes"
```

- Things in `once` and `subscriptions` belong to the person. Ask `owns(id)` each time you draw.
  A refund or the end of a subscription changes the answer by itself.
- Things in `consumed` are used up. Each purchase waits in `waiting` until you call `finish`.
  Save what you add first, then call it.
- Apple wants a button that calls `restore`, and `manage` opens the page where a person ends a
  subscription.
- On macOS, Windows and Linux `status` is `Missing`. Use a payment page there.

### Set it up

1. Make the products in App Store Connect and in the Play Console, with the same ids.
   Both ask for your bank and tax details before they sell anything.
2. Build the app with `tools/package/ios_ipa.sh` or `tools/package/android_apps.sh`. They add
   the store to an app that opens a `Store`, and to no other.
3. Test with a sandbox account of Apple. For Google, put the app on an internal test track and
   add your account as a license tester. Neither account pays.

`KUI_STORE_PRETEND=1` gives the app a pretend store on any computer, and `kestrel test` always
uses it. Real products appear only in an app that a store knows.

### Let your server check a purchase

People can change an app on their own phone. When a purchase opens something on your server, send
`purchase.proof` there and let the server ask the store:

| Store | `proof` | The server |
| --- | --- | --- |
| App Store | A signed transaction | Checks the signature with [Apple's server library](https://developer.apple.com/documentation/appstoreserverapi/simplifying-your-implementation-by-using-the-app-store-server-library), then the app's bundle id and the product |
| Google Play | A purchase token | Asks [`purchases.productsv2`](https://developers.google.com/android-publisher/api-ref/rest/v3/purchases.productsv2) or [`purchases.subscriptionsv2`](https://developers.google.com/android-publisher/api-ref/rest/v3/purchases.subscriptionsv2) |

Save `purchase.id` with what you hand out, and refuse an id that you have already. Call `finish`
after the server says yes.
