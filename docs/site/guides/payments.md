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
people use inside an iPhone or Android app usually have to go through the store's own
billing, which Kestrel UI does not support yet. Read the current rules of
[Apple](https://developer.apple.com/app-store/review/guidelines/) and
[Google](https://support.google.com/googleplay/android-developer/answer/9858738) before
you build a shop.
