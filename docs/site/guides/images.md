# Images

`image(key, path, width = 0.0, height = 0.0, fit = 0, ...)` draws a picture from a file or from the web.
`fit` is `0` contain, `1` cover, `2` fill, `3` none and `4` scale down. Give a
width or height in points; the other side follows `aspectRatio`. A path without a folder in front
belongs to the app's assets, and an address starts with `https://`.

| Format | macOS, iOS, Android | Linux | Windows |
| --- | --- | --- | --- |
| PNG, JPEG, BMP, SVG, first frame of a GIF | yes | yes | yes |
| WebP | yes | yes | with the system's decoder |
| HEIC, AVIF | yes | no | with the system's decoder |

Windows 11 brings the decoder for WebP. Windows 10 gets it from the Microsoft Store.

A phone stores a photo the way its sensor lies and adds a note about how you held it. Kestrel UI
follows that note, so the photo stands upright and has the right proportions. A picture may come from
a stranger: Wuffs reads the formats of the first row, in a language that rules out reads and writes
outside a buffer.

A large photo loads in the background, so a page of photos scrolls without a pause. What lies behind
the image shows until the photo is ready: put it in a box with a `fillColor` to reserve the space with
a colour. Give the image a width and a height, so nothing around it moves.

## Pictures from the web

Give `image` an address. `placeholder` shows something else until the picture is there, and `avatar` shows the
initials:

```kestrel title="people.kes"
--8<-- "examples/ui/image/people.kes"
```

- A picture loads once it is near the visible part of the window. A long list loads what the person scrolls to,
  and an address that several images share loads once.
- An image without a size has none until its picture arrives, and then moves what stands around it. Give it a width and
  a height, or a box of its own.
- The app keeps the files in its cache folder, so the next start shows them at once and without a network. The
  `Cache-Control` of the server says how long; without one it is a day. An older picture still shows while the new
  one loads. `no-store` keeps the picture for this run only. Past 200 MB the oldest files go.
- When the network or the server has trouble, the app asks again after 5 seconds, then after 10, up to 5 minutes. A
  picture that is not there, such as a 404, is written to the terminal once.
- PNG, JPEG, GIF and WebP suit every system but Windows 10, which needs a decoder for WebP. Files over 32 MB are
  refused. So are drawings in SVG: load the text with `ui.load` and give it to `svg` if you trust the server.
- The request carries no key or cookie. For pictures behind a sign-in, let your server sign an address that ends after
  a while, or download the file with [`httpRequest`](networking.md#requests-by-hand).

Ask the server for the size that you draw. A window at double scale needs 80 pixels for a photo of 40 points.

In a [test](testing.md#a-server-of-your-own) the `server` answers. Text cannot hold a picture, so the body names a
file: `Response(200, "tests/face.png")`.

## Tiles, tints and drawings

`imageRepeat`, `imageTileWidth`, `imageTileHeight`, `imageOffsetX/Y` and
`imagePositionX/Y` control tiling and alignment. `tint` multiplies the image
colour. `radius`, clipping and `transitionMs` work like a box node.

For vector graphics use `svg(markup, key, width, height, ...)` with a string
holding the SVG. Documents can clip, mask and write `<text>` in the app's
fonts. `svgPart` can select one element. SVG filters and dashboard
effects are supported on the GPU path; the software renderer skips some filters.
`icon` and `svgIcon` in `kui.icons` wrap the common Lucide symbol set.

`systemIcon` in `kui.icons` draws Apple's SF Symbols on macOS and iOS. Other systems may not show
them, so they draw the SVG that `fallback` names:

```kestrel
systemIcon("speaker.wave.2.fill", "louder", size = 17.0, weight = 600, fallback = "volume-2")
```

An outline that changes on every frame belongs in `shape(d, fill = ..., stroke =
...)`. It takes SVG path data and draws it from its points, where an `svg` with new
markup is drawn into a new picture first. `smoothPath(points)` makes path data
for a curve through a list of points. See the
[wave example](../examples/components.md#shape).

Assets must be listed by the app's imports so `tools/package/assets.py` ships
only what the app loads. The docs examples use original artwork and fixture
images; no real personal photos are included.
