# Benchmark results by graphics card

Every finished benchmark we have, newest first. Made by `tools/bench_table.py` from `docs/benchmarks.csv`;
edit the notes in the script, not here. The 0.87.2 New Atlantis run of 2026-12-26 21.01.50 hit a ray pass slowdown: its Low and Medium figures are wrong. Numbers are fps unless marked ms. **Compare like with like:** the version,
place, screen size, upscaler and Frame Generation all change them.

## Latest run of each card

| Card | Version | Screen | Upscaler | FG | Place | RT off | Low | Medium | High | Ultra |
|---|---|---|---|---|---|---|---|---|---|---|
| RTX 3080 | 0.81.2 | 2560x1080 | DLSS Quality | ? | Argos Extractors Mining Outpost | 59.30 | 36.50 | 33.40 | 32.70 | 30.65 |
| RTX 5080 | 0.87.2 | 2560x1409 | DLSS Quality | ? | Abbas Seaweed Farm | 97.10 | 54.51 | 46.13 | 42.73 | 40.93 |
| RTX 5090 | 0.53.4 | 2560x1440 | DLSS Quality | ? | at 49 698 10 | 54.52 | 49.00 | 47.00 | 45.20 | 46.20 |
| RX 6700 XT | 0.64.2 | 2560x1440 | no DLSS | ? | New Atlantis | 19.94 | 14.83 | 13.40 | 12.42 | 10.05 |

## Where the time goes (latest run of each card)

| Card | Version | Ultra reflections ms | Ultra sun ms | Ultra scene ms | Low reflections ms | Low scene ms | Ultra half-rate fps | Low half-rate fps |
|---|---|---|---|---|---|---|---|---|
| RTX 3080 | 0.81.2 | 2.50 | 1.64 | 3.11 | 2.36 | 1.40 | 32.80 | 38.00 |
| RTX 5080 | 0.87.2 | 3.06 | 1.23 | 1.43 | 2.86 | 0.93 | 44.93 | 60.00 |
| RTX 5090 | 0.53.4 | 1.11 | 1.04 | 1.30 | 1.03 | 0.86 | - | - |
| RX 6700 XT | 0.64.2 | 32.24 | 12.46 | 18.21 | 26.30 | 7.14 | - | - |

On cards other than NVIDIA the benchmark leaves Bounce Lighting and RT Lamps off, so their "Ultra" and "High"
are doing less work than the same level on NVIDIA.

## Reports without a finished benchmark

- RTX 5070 Ti 16 GB, 0.64.2, 3840x2160 **DLAA** (renders all 8.3 million pixels), The Lodge, 2026-12-24: RT off 40 fps
  (looks capped: card at 79% load), Low 13.5, Medium 9.7, High 8.8, Ultra 8.8; the GPU was reset in the Insane step. Ultra ray
  tracing 91.8 ms: bounce 25.1, reflections 20.6, lamps 32.2, glass 8.5, scene 1.5. That is 11.1 ms per million pixels; the
  RTX 5080 at the same place (0.87.2, rendering 1704x940) takes 10.6. The slowness is the pixel count, not the card.
- RX 7700 XT 12 GB, 0.64.2, no upscaler, Medium, up to 3840x1620, The Lodge (interior, logs of 2026-12-24, medians):
  Bounce Lighting and RT Lamps off: 21 fps, ray tracing 33 ms (reflections 25, glass 5, scene 1.6; no sun indoors).
  RT Lamps on: 2 fps, the lamp pass alone 402 ms (7 samples). With Bounce Lighting on as well it was switched off
  by the slow-frame guard before a time was recorded.
- RX 7700 XT 12 GB, 3840x1620, no upscaler, 0.53.4, Medium (logs only): GPU passes 340-900 ms a frame, mostly Bounce
  Lighting (~310 ms) and RT Lamps (~110 ms). Both off: 10-13 fps; 24-53 fps at 1920x808. RT off 108 fps.
- RX 7700 XT, 0.53.7: the benchmark hung the PC twice at Ultra with Bounce Lighting and RT Lamps on. They have been
  left out of the run on non-NVIDIA cards since 0.62.11.

## All runs

### RTX 3080

| Run | Version | Place | Screen | Upscaler | FG | RT off | Low | Medium | High | Ultra | Insane | Ultra refl ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2026-12-26 02.09.30 | 0.81.2 | Argos Extractors Mining Outpost | 2560x1080 | DLSS Quality | ? | 59.30 | 36.50 | 33.40 | 32.70 | 30.65 | 23.00 | 2.50 |
| 2026-12-26 01.54.20 | 0.81.2 | Vectera Mine / Argos Extractors Mining Outpost | 2560x1080 | DLSS Quality | ? | 60.00 | 43.73 | 38.80 | 37.00 | 34.15 | 19.00 | 3.49 |

### RTX 5080

| Run | Version | Place | Screen | Upscaler | FG | RT off | Low | Medium | High | Ultra | Insane | Ultra refl ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2026-12-26 21.17.33 | 0.87.2 | Abbas Seaweed Farm | 2560x1409 | DLSS Quality | ? | 97.10 | 54.51 | 46.13 | 42.73 | 40.93 | 23.00 | 3.06 |
| 2026-12-26 21.09.01 | 0.87.2 | The Lodge | 2560x1409 | DLSS Quality | ? | 134.40 | 51.40 | 43.10 | 40.90 | 39.30 | 13.76 | 4.93 |
| 2026-12-26 21.01.50 | 0.87.2 | New Atlantis | 2560x1409 | DLSS Quality | ? | 88.70 | 29.60 | 33.05 | 39.90 | 37.90 | 18.27 | 3.39 |
| 2026-12-26 20.52.29 | 0.87.2 | Neon / Neon Core | 2560x1409 | DLSS Quality | ? | 122.50 | 72.10 | 60.00 | 56.20 | 51.12 | 22.86 | 2.37 |
| 2026-12-26 20.43.29 | 0.87.2 | Neon / Neon Core | 2560x1409 | DLSS Quality | ? | 111.30 | 51.62 | 42.90 | 40.04 | 38.20 | 14.73 | 5.02 |
| 2026-12-26 20.35.45 | 0.87.2 | Trade Tower: Astral Lounge | 2560x1409 | DLSS Quality | ? | 99.90 | 54.70 | 46.30 | 43.50 | 39.30 | 17.74 | 3.26 |
| 2026-12-26 20.28.30 | 0.87.2 | Neon / Neon Core | 2560x1409 | DLSS Balanced | ? | 123.90 | 82.40 | 69.90 | 65.00 | 59.40 | 30.40 | 1.87 |
| 2026-12-26 20.21.50 | 0.87.2 | Neon / Neon Core | 2560x1409 | DLSS Balanced | ? | 121.20 | 60.30 | 50.12 | 47.10 | 45.80 | 17.32 | 3.83 |
| 2026-12-26 19.21.55 | 0.85.1 | New Atlantis | 3440x1440 | DLSS Balanced | on | 77.90 | 46.20 | 39.70 | 37.40 | 36.54 | 19.77 | 3.68 |
| 2026-12-25 23.35.09 | 0.78.0 | Trade Tower: Astral Lounge | 3440x1440 | DLSS Balanced | on | 66.90 | 44.10 | 37.30 | 34.15 | 30.51 | 14.65 | 3.30 |
| 2026-12-25 23.02.19 | 0.77.1 | Trade Tower: Astral Lounge | 3440x1440 | DLSS Balanced | on | 69.00 | 44.40 | 37.50 | 33.60 | 30.75 | 14.38 | 3.37 |
| 2026-12-25 22.45.40 | 0.76.2 | Trade Tower: Astral Lounge | 3440x1440 | DLSS Balanced | on | 65.90 | 44.73 | 36.65 | 33.55 | 29.70 | 14.68 | 3.40 |
| 2026-12-25 22.30.42 | 0.76.0 | Trade Tower: Astral Lounge | 3440x1440 | DLSS Balanced | on | 54.10 | 44.20 | 36.84 | 34.25 | 28.70 | 14.88 | 3.39 |
| 2026-12-25 22.13.28 | 0.75.0 | New Atlantis | 3440x1440 | DLSS Balanced | on | 74.50 | 50.50 | 43.73 | 40.74 | 37.14 | 23.72 | 2.70 |
| 2026-12-25 21.40.30 | 0.74.0 | New Atlantis | 3440x1440 | DLSS Balanced | on | 76.70 | 47.70 | 40.54 | 38.34 | 36.64 | - | 3.08 |
| 2026-12-25 21.32.05 | 0.74.0 | New Atlantis | 3440x1440 | DLSS Balanced | on | 78.20 | 48.80 | 40.94 | 39.70 | 38.30 | 20.24 | 3.09 |
| 2026-12-25 21.01.41 | 0.72.0 | New Atlantis | 3440x1440 | DLSS Balanced | on | 79.60 | 49.10 | 42.10 | 39.40 | 37.94 | 21.57 | 2.96 |
| 2026-12-25 20.51.41 | 0.71.0 | New Atlantis | 3440x1440 | DLSS Balanced | on | 74.80 | 48.20 | 41.20 | 38.00 | 37.04 | 20.40 | 3.05 |
| 2026-12-22 22.11.07 | 0.62.1 | Neon / Neon Core | 2560x1409 | DLSS Quality | ? | 102.30 | 53.60 | 42.60 | 39.84 | 33.90 | 16.32 | 4.28 |
| 2026-12-22 21.59.13 | 0.62.0 | Astral Lounge | 2560x1409 | DLSS Quality | off | 85.20 | 52.90 | 44.13 | 40.80 | 34.40 | 17.10 | 2.91 |
| 2026-12-19 23.31.05 | 0.50.1 | Neon Core | 2560x1440 | DLSS Quality | on | 74.40 | 29.80 | 23.76 | 20.77 | 20.57 | 4.56 | 8.21 |
| 2026-12-19 23.19.44 | 0.50.1 | Neon Core | 2560x1440 | DLSS Quality | on | 75.80 | 30.15 | 24.16 | 20.04 | 20.94 | 4.67 | 8.09 |
| 2026-12-19 23.07.40 | 0.50.0 | Neon Core | 2560x1440 | DLSS Quality | on | 77.60 | 29.40 | 23.60 | 20.43 | 19.54 | 4.79 | 9.55 |
| 2026-12-19 22.37.38 | 0.49.13 | Neon Core | 2560x1440 | DLSS Quality | on | 77.10 | 30.10 | 24.06 | 21.40 | 20.70 | 4.85 | 9.63 |
| 2026-12-19 22.22.53 | 0.49.11 | The Lodge | 2560x1440 | DLSS Quality | on | 90.80 | 29.40 | 23.46 | 20.50 | 20.64 | 4.95 | 9.39 |
| 2026-12-19 22.02.43 | 0.49.9 | The Lodge | 2560x1440 | DLSS Quality | on | 90.80 | 27.40 | 21.90 | 19.34 | 21.03 | 4.89 | 9.12 |
| 2026-12-19 21.54.17 | 0.49.9 | The Lodge | 2560x1440 | DLSS Quality | on | 92.40 | 27.30 | 21.83 | 19.20 | 21.43 | 4.87 | 7.84 |
| 2026-12-19 21.49.34 | 0.49.9 | The Lodge | 2560x1440 | DLSS Quality | on | 91.60 | 27.42 | 21.96 | 19.30 | 21.57 | 4.82 | 7.85 |
| 2026-12-19 21.42.01 | 0.49.9 | The Lodge | 2560x1440 | DLSS Quality | on | 91.40 | 27.40 | 21.93 | 19.20 | 18.90 | 4.85 | 9.40 |
| 2026-12-19 21.36.58 | 0.49.9 | The Lodge | 2560x1440 | DLSS Quality | on | 93.00 | 27.40 | 21.93 | 19.17 | 19.07 | 4.78 | 9.43 |
| 2026-12-19 21.27.40 | 0.49.9 | The Lodge | 3440x1440 | DLSS Quality | on | 76.40 | 21.13 | 16.80 | 14.88 | 16.67 | 3.49 | 10.52 |
| 2026-12-19 21.19.06 | 0.49.8 | The Lodge | 3440x1440 | DLSS Quality | on | 72.00 | 20.80 | 16.65 | 14.70 | 14.20 | 3.57 | 13.50 |
| 2026-12-17 22.42.15 | 0.48.2 | Seaweed Farm | 2560x1440 | DLSS Quality | ? | 98.70 | 60.70 | 51.12 | 46.50 | 45.00 | 20.40 | 2.49 |
| 2026-12-17 22.34.05 | 0.48.2 | The Lodge | 2560x1440 | DLSS Quality | ? | 138.20 | 53.10 | 43.20 | 37.30 | 36.80 | 10.50 | 4.24 |
| 2026-12-17 22.20.46 | 0.48.2 | Astral Lounge | 2560x1440 | DLSS Quality | ? | 86.90 | 53.60 | 45.40 | 38.64 | 35.04 | 14.65 | 2.90 |
| 2026-12-17 22.11.04 | 0.48.2 | Neon Core | 2560x1440 | DLSS Quality | ? | 98.50 | 55.12 | 45.63 | 39.50 | 35.90 | 10.30 | 4.28 |
| 2026-12-17 22.01.00 | 0.48.1 | Ryujin Lobby | 2560x1440 | DLSS Quality | ? | 109.30 | 76.70 | 63.90 | 56.40 | 47.40 | 19.30 | 2.19 |
| 2026-12-17 21.45.16 | 0.47.0 | Ryujin Lobby | 2560x1440 | DLSS Quality | ? | 110.40 | 77.00 | 63.70 | 56.30 | 47.32 | 19.70 | 2.21 |
| 2026-12-17 21.29.22 | 0.46.10 | Ryujin Lobby | 2560x1440 | DLSS Quality | ? | 109.70 | 77.40 | 64.20 | 56.00 | 47.60 | 18.87 | 2.18 |
| 2026-12-17 21.18.25 | 0.46.10 | Ryujin Lobby | 3440x1440 | DLSS Quality | off | 90.60 | 61.20 | 49.82 | 44.00 | 38.00 | 15.93 | 2.97 |
| 2026-12-16 21.54.06 | 0.46.2 | The Eye | 2560x1440 | DLSS Quality | ? | 122.70 | 73.70 | 59.30 | 53.70 | 52.20 | 29.25 | 2.88 |
| 2026-12-16 21.45.58 | 0.46.2 | Seaweed Farm | 2560x1440 | DLSS Quality | ? | 94.30 | 54.90 | 43.60 | 39.70 | 37.30 | 17.74 | 6.22 |
| 2026-12-16 21.36.59 | 0.46.2 | The Lodge | 2560x1440 | DLSS Quality | ? | 142.10 | 45.83 | 34.05 | 30.65 | 30.10 | 9.56 | 10.87 |
| 2026-12-16 21.28.23 | 0.46.2 | Jemison Mercantile | 2560x1440 | DLSS Quality | ? | 85.80 | 50.00 | 36.84 | 34.54 | 30.05 | 11.10 | 8.66 |
| 2026-12-16 21.21.34 | 0.46.2 | New Atlantis | 2560x1440 | DLSS Quality | ? | 83.40 | 45.20 | 33.80 | 29.40 | 25.96 | 10.82 | 11.52 |
| 2026-12-16 21.14.31 | 0.46.2 | Akila | 2560x1440 | DLSS Quality | ? | 88.20 | 45.50 | 36.24 | 31.80 | 28.50 | 10.47 | 10.52 |
| 2026-12-16 21.04.42 | 0.46.2 | Ebbside | 2560x1440 | DLSS Quality | ? | 86.80 | 42.60 | 33.60 | 30.00 | 27.86 | 9.13 | 10.49 |
| 2026-12-16 20.56.14 | 0.46.2 | Ebbside | 2560x1440 | DLSS Quality | ? | 84.00 | 41.40 | 33.05 | 29.45 | 27.00 | 8.85 | 10.78 |
| 2026-12-16 20.47.20 | 0.46.2 | Ryujin Lobby | 2560x1440 | DLSS Quality | ? | 108.40 | 69.30 | 53.30 | 47.93 | 40.30 | 18.77 | 5.34 |
| 2026-12-16 20.40.38 | 0.46.2 | Neon Core | 2560x1440 | DLSS Quality | ? | 95.40 | 46.40 | 34.70 | 30.80 | 28.26 | 9.03 | 11.35 |
| 2026-12-16 20.32.05 | 0.46.2 | Astral Lounge | 2560x1440 | DLSS Quality | ? | 87.00 | 47.72 | 37.50 | 34.00 | 30.10 | 13.28 | 7.18 |
| 2026-12-16 20.07.56 | 0.45.9 | Astral Lounge | 2560x1440 | DLSS Quality | on | 74.90 | 43.60 | 34.94 | 31.45 | 28.70 | 12.90 | 7.20 |
| 2026-12-16 19.57.33 | 0.45.9 | Astral Lounge | 3440x1440 | DLSS Quality | on | 68.10 | 36.40 | 28.60 | 25.96 | 23.46 | 9.80 | 9.71 |
| 2026-12-16 01.54.31 | 0.45.8 | Astral Lounge | 2560x1440 | DLSS Quality | on | 73.50 | 44.80 | 35.44 | 31.95 | 27.50 | 13.30 | 9.02 |
| 2026-12-16 00.11.33 | 0.44.8 | Astral Lounge | 2560x1440 | DLSS Quality | on | 82.50 | 48.40 | 41.23 | 36.70 | 34.70 | 13.74 | 2.94 |
| 2026-12-15 00.54.08 | 0.43.4 | Jemison Mercantile | 2560x1440 | DLSS Quality | ? | 93.00 | 60.30 | 47.90 | 42.73 | 34.64 | 10.75 | 3.75 |
| 2026-12-15 00.47.13 | 0.43.4 | The Lodge | 2560x1440 | DLSS Quality | ? | 123.00 | 60.80 | 47.83 | 40.54 | 34.90 | 10.10 | 3.88 |
| 2026-12-15 00.39.16 | 0.43.4 | New Atlantis UC | 2560x1440 | DLSS Quality | ? | 98.60 | 71.90 | 59.40 | 52.00 | 45.90 | 18.10 | 2.55 |
| 2026-12-15 00.32.00 | 0.43.4 | The Eye Tube | 2560x1440 | DLSS Quality | ? | 123.50 | 82.60 | 66.10 | 60.80 | 57.60 | 31.35 | 1.19 |
| 2026-12-15 00.19.55 | 0.43.4 | Seaweed Farm | 2560x1440 | DLSS Quality | ? | 96.10 | 65.40 | 54.70 | 49.53 | 43.50 | 18.24 | 2.48 |
| 2026-12-15 00.08.18 | 0.43.4 | Akila The Rock | 2560x1440 | DLSS Quality | ? | 106.60 | 51.60 | 41.90 | 36.00 | 31.00 | 9.82 | 4.38 |
| 2026-12-14 23.57.52 | 0.43.4 | Akila | 2560x1440 | DLSS Quality | ? | 83.40 | 51.82 | 45.10 | 38.94 | 34.05 | 10.48 | 4.20 |
| 2026-12-14 23.41.01 | 0.43.3 | Ryujin Lobby | 2560x1440 | DLSS Quality | ? | 134.10 | 86.10 | 69.30 | 58.10 | 48.70 | 19.10 | 2.15 |
| 2026-12-14 23.33.07 | 0.43.3 | Neon walkway | 2560x1440 | DLSS Quality | ? | 118.80 | 65.90 | 52.80 | 44.50 | 38.10 | 9.48 | 4.22 |
| 2026-12-14 23.23.48 | 0.43.3 | Astral Lounge | 2560x1440 | DLSS Quality | ? | 106.10 | 59.30 | 49.60 | 43.30 | 37.30 | 13.84 | 2.86 |
| 2026-12-14 23.10.53 | 0.43.2 | The Eye | 2560x1409 | DLSS Quality | ? | 115.20 | 68.60 | 54.40 | 46.90 | 40.63 | 10.68 | 3.47 |

### RTX 5090

| Run | Version | Place | Screen | Upscaler | FG | RT off | Low | Medium | High | Ultra | Insane | Ultra refl ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2026-12-22 16.13.05 | 0.53.4 | at 49 698 10 | 2560x1440 | DLSS Quality | ? | 54.52 | 49.00 | 47.00 | 45.20 | 46.20 | 30.30 | 1.11 |
| 2026-12-22 15.21.33 | 0.53.4 | at 13 697 7 | 3840x2160 | DLSS Quality | on | 42.20 | 37.94 | 34.60 | 31.75 | 30.70 | 13.48 | 2.82 |

### RX 6700 XT

| Run | Version | Place | Screen | Upscaler | FG | RT off | Low | Medium | High | Ultra | Insane | Ultra refl ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 2026-12-25 13.52.16 | 0.64.2 | New Atlantis | 2560x1440 | no DLSS | ? | 19.94 | 14.83 | 13.40 | 12.42 | 10.05 | 9.85 | 32.24 |
