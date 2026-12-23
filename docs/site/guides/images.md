# Images

`image(key, path, width = 0.0, height = 0.0, fit = 0, ...)` draws a bitmap.
`fit` is `0` contain, `1` cover, `2` fill, `3` none and `4` scale down. Give a
width or height in points; the other side follows `aspectRatio`. The image path
is resolved against the app's asset directory at runtime.

`imageRepeat`, `imageTileWidth`, `imageTileHeight`, `imageOffsetX/Y` and
`imagePositionX/Y` control tiling and alignment. `tint` multiplies the image
colour. `radius`, clipping and `transitionMs` work like a box node.

For vector graphics use `svg(markup, key, width, height, ...)` with a string
holding the SVG. Documents can clip, mask and write `<text>` in the app's
fonts. `svgPart` can select one element. SVG filters and dashboard
effects are supported on the GPU path; the software renderer skips some filters.
`icon` and `svgIcon` in `kui.icons` wrap the common Lucide symbol set.

An outline that changes on every frame belongs in `shape(d, fill = ..., stroke =
...)`. It takes SVG path data and draws it from its points, where an `svg` with new
markup is drawn into a new picture first. `smoothPath(points)` makes path data
for a curve through a list of points. See the
[wave example](../examples/components.md#shape).

Assets must be listed by the app's imports so `tools/package/assets.py` ships
only what the app loads. The docs examples use original artwork and fixture
images; no real personal photos are included.
