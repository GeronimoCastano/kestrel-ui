# Charts

`kui.chart` draws bar, line and area charts in plain Kestrel. A chart is an
ordinary node in your view. One inline SVG draws the grid, bars and lines, and
text nodes draw the labels, the legend and the tooltip. Keyed boxes take the
pointer and the keyboard. The framework needs no change to draw a chart.

The [reference](../reference/kui/chart.md) lists every signature. The
[examples](../examples/ui/chart/bar.kes) show complete programs.

## Draw a chart

Call one of three functions from your view. Each takes the scene builder, a
key, the category labels, the series, and a width and height in points.

- `barChart` draws one bar per series in each category. Pass `stacked = true`
  to stack the series into one column per category.
- `lineChart` draws one line per series. Pass `smooth = true` for monotone
  curves, which never overshoot the data.
- `areaChart` fills each series down to zero. Pass `stacked = true` to stack
  the fills.

Each function returns a node, so the chart fits any container. Keep the key
stable from frame to frame. The key holds the hover state and the animation of
every point.

```kestrel
barChart(ui, "sales", ["Jan", "Feb", "Mar"],
    [chartSeries("Online", [12.0, 18.0, 15.0]), chartSeries("Store", [9.0, 14.0, 11.0])],
    width = 320.0, height = 220.0)?
```

## Series and missing values

`chartSeries(name, values, color)` names a series. The name appears in the
legend and the tooltip. A colour of `0` takes the palette colour for the
series' position.

A value that is NaN or infinite is missing. A line or an area leaves a gap at
that point, and a bar chart leaves an empty slot. Missing values never widen
the axis.

Series may differ in length. The chart draws as many categories as its longest
input.

## Axes

The value axis uses nice ticks: steps of 1, 2 or 5 times a power of ten. Bars
and areas always include zero. A line axis fits its data, so a line can sit far
above zero. When every value is a whole number, as in a count, every tick is one
too.

To fix the value axis, set `yLimits = [low, high]` in the style. Values beyond
the limits draw at the top or bottom edge of the chart.

Pass `xValues` to `lineChart` or `areaChart` to place each point by a number
rather than an even slot. Category labels thin out when they would overlap.

## Style

`chartStyle` returns a `ChartStyle` with a default for every field. Name only
the fields you change:

```kestrel
chartStyle(label = "Monthly sales", legend = false, yLimits = [0.0, 100.0])
```

- `fontSize` sets the point size of the labels, the legend and the tooltip.
- `textColor` sets the text colour. `0` keeps the theme's ink, so text follows
  light and dark mode.
- `gridColor` and `palette` set the grid and the series colours.
- `legend` hides the legend. A legend appears only with two or more series.
- `valueFormat` formats the ticks, the tooltip values and the summary.
- `label` names the chart in its text summary.

`CHART_PALETTE` holds six colours from the Okabe and Ito palette. It leaves out
yellow and black. The sixth colour, sky blue, has low contrast on white, so
give that series a darker colour on a light surface.

## Hover, tooltip and keyboard

Move the pointer over a bar or a point, and the chart highlights it. The tooltip
names the category. A grouped bar names one series. A line, an area or a
stacked bar lists every series at that category. The tooltip sits above the
point, or below it when there is no room, and it stays inside the chart.

A touch on a bar or a point sets the hover the same way.

The chart takes the keyboard when it has focus. The Left and Right arrows move
the hover between categories, and Escape clears it. Moving the pointer out of
the chart clears the hover too.

To read the hover in your own view, call `chartHover(ui, key)`. It returns a
`ChartHover`. Its `index` is the category, and its `series` is the series, or
`-1` when the hover covers every series at that category.

## Motion

A data change animates. Each point eases from its last value to its new one
over `motionMs` milliseconds, along the `ease` curve. The animation keeps the
frame loop running while it plays and stops when it settles, so an idle chart
draws no frames.

Reduced motion turns the animation off. The view receives the state and the
scene builder, not the app, so read the system setting in `onStart` and keep it
in your state. `reducedMotion` comes from `kui.session`:

```kestrel
run("Dashboard", 480, 720, Dashboard(), view,
    onStart = (mut s : Dashboard, a : AppRef) => { s.reduce = reducedMotion(a) })?
```

Then pass `chartStyle(reduceMotion = s.reduce)` to each chart.

## Accessibility

Each chart's root carries a text summary. The summary gives the label, the
number of points, and each series' range and last value. A screen reader
announces it when focus reaches the chart. Keyboard users reach the same
information as pointer users.

## Limits

The view cannot measure text, so the layout estimates each label's width at
0.6 em per character. The estimate keeps labels clear in common sans-serif
faces. A chart too small for a plot draws no bars, lines or labels. It keeps its
summary label. Its grid and legend are still drawn, and a very short box clips them.

Markers appear on charts of 60 points or fewer. Longer lines draw as plain
lines.

A hover change rebuilds the chart's geometry. A chart with many points or
series costs more per frame than a small chart.

## Examples

- [Bar chart](../examples/ui/chart/bar.kes): grouped bars with a negative value.
- [Line chart](../examples/ui/chart/line.kes): smooth lines with a missing value.
- [Area chart](../examples/ui/chart/area.kes): stacked areas.
- [Dashboard](../examples/ui/chart/dashboard.kes): three charts with one style
  and reduced motion.
