# DensityGraph

Beat Saber 1.40.8_7379 (Quest) mod that shows a note-density graph for the
whole song while you play. 曲全体のノーツ密度をグラフ表示する mod です。

- A wide graph panel below the play area: blue bars are notes per second,
  the yellow line is the average, and a pink cursor shows where you are
  in the song.
- Works alongside Qounters++: the panel lives outside the game HUD, so it
  is not swept away by Qounters++'s HUD cleanup (this is why the existing
  SongChartVisualizer graph does not show with Qounters++ installed).
- No diagnostic text files are written. The only file the mod writes is
  its settings config.

## Settings

In game: **Settings → Mod Settings → DensityGraph**

- **Show graph** — turn the panel on/off
- **Position X / Y / Z** — panel position (left/right, down/up, distance)
- **Tilt** — upward tilt in degrees
- **Scale** — panel size

Changes apply immediately and are saved, so they survive restarts.

## Install

Install `DensityGraph.qmod` with MBF (or your usual mod manager).
Dependencies (beatsaber-hook, paper2_scotland2, custom-types, lapiz, bsml)
are fetched automatically if missing.

## Build

GitHub Actions (`.github/workflows/build.yml`) runs qpm restore and
`qpm s qmod` to produce `DensityGraph.qmod`.
