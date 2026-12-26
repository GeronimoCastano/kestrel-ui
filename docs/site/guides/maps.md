# Maps

`MapView` in `kui.map` shows a map that a person can move and zoom, with pins and lines of your own. It draws
the picture tiles that OpenStreetMap and most map services give, so it works the same on every system and needs
no library of Google or Apple.

```kestrel
--8<-- "examples/ui/map/walk.kes"
```

Keep the map in the state, open it in `onStart` and pass each event to `handle`. After a click on the map,
`pressed` holds the place until the next event.

## Move it

A drag, a flick, a pinch, the wheel and a double click work without code of yours. On a trackpad two fingers
move the map and a pinch zooms it. With the keyboard, the arrow keys move it, and `+` and `-` zoom.

`go` moves the map to a place, `zoomBy` zooms it, and `fit` shows a list of places at once. The map glides there,
or jumps when the person asked the system for less motion. `center` and `zoom` say what it shows, so you can save
them and open the map there the next time.

## Pins and lines

`map.pin(key, place, node)` puts any node on a place. `marker` draws the usual mark, and a photo or a `button`
works too. A `Route` is a line along places. The example passes both to `view`.

A pin that people press needs a message, as `marker(name, ui.on(...))` has. The label is what a screen reader says.
Give people who cannot see the map a list of the places beside it.

## Where the person is

`ui.location` answers with a `Place`, which `go` and `pin` take:

```kestrel
button("Where am I?", ui.location((mut t, answer) => match answer {
    Error(e) => { t.note = e.message() },
    place => { t.here = Some(place); t.map.go(place, zoom = 16.0) },
})?)
```

The guide [Photos, location and sharing](system.md#location) tells what the app needs for it.

## Search for a place and show the way

`findPlaces` of `kui.places` looks for the text of a field once the person stops typing, and `findWay` finds the
way between two or more places. Call both while building the view:

```kestrel
--8<-- "examples/ui/map/search.kes"
```

`photon` and `osrm` ask free servers with the data of OpenStreetMap. They suit development and small apps. A
`PlaceSource` or a `RouteSource` with an address of your own asks another service or your own server.

The service sees what a person types and where they go, so name it in your privacy text.

For directions at each corner, with traffic and a voice, `openUrl(app, directions(place))` opens Apple Maps or
Google Maps.

## Choose who draws the map

`openStreetMap("Trips/1.0")` takes the tiles of openstreetmap.org. Volunteers pay for those servers. They suit
development and small apps, and their [policy](https://operations.osmfoundation.org/policies/tiles/) asks for the
name of your app and for the credit in the corner.

For an app with many people, choose a service such as MapTiler, Stadia Maps or Thunderforest, or run a server of
your own. Each gives you an address:

```kestrel
TileSource("https://tiles.example.com/streets/{z}/{x}/{y}{r}.png?key=YOUR_KEY", "Trips/1.0",
    "© Example © OpenStreetMap contributors", link = "https://example.com/copyright", maxZoom = 20)
```

`{r}` asks for sharper tiles on a sharp screen, where the service has them. Such a key is not a secret, since each
app carries it. Limit it to your app on the page of the service. Read the address from your own server if you want
to change the service without an update of the app.

The service sees which part of the world a person looks at. Say so in your privacy text.

## Without a network

The tiles stay on the device for one to two weeks. A place that somebody saw opens at once and works offline. When
nothing is there and nothing comes, the map says why, and `problem` holds the same text. The map tries again by
itself.

A search for a place and the way there need the network.

## Test it

`kestrel test` never loads tiles. `app.click("Zoom in")`, `app.drag("Map", right = -100.0)` and a click on a pin by
its label work as in the app.
