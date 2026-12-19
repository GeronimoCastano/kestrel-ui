# Tempo

Tempo is the reference screen and the benchmark subject. Its source is
[apps/tempo/tempo.kes](https://github.com/GeronimoCastano/kestrel-ui/blob/main/apps/tempo/tempo.kes).

With Kestrel UI installed, run the app from the repository root.

```sh
kestrel run apps/tempo/tempo.kes
```

The screen keeps three habits in a state class: a week strip, a ring that fills
as habits finish, and a selected day. `view` builds a column with a brand bar,
the segments, the progress ring and the habit list. `ui.on` handlers flip a
habit and start a ring or tick animation. `ui.animate` eases values that the
engine cannot transition, such as the percentage text.

What to read: `run` at the bottom; `view` for the scene; `Ui.on` for the three
actions; the `transitionMs` and `ease` arguments for motion. The app is about
2,000 lines of Kestrel and has no network or account state.
