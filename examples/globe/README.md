# Living Earth

This is a globe with real day and night, and the earthquakes reported by the US
Geological Survey (USGS) in the last day, week or month. It asks USGS for new data once a minute, and only gets it again if
it has changed.

```
cmake -S examples/globe -B build-globe && cmake --build build-globe -j
./build-globe/globe                                  # live
./build-globe/globe --file examples/globe/data/quakes.csv # a saved feed, without the network
ctest --test-dir build-globe --output-on-failure     # never contacts USGS
```

| Keys | |
|---|---|
| Drag, ← → | turn it |
| Wheel, + − | zoom |
| Click a spike, ↑ ↓ | choose an earthquake, and fly to it |
| 1 2 3 | the last 24 hours (all), 7 days (2.5 and up), or 30 days (4.5 and up) |
| Space; r; q | spin or stop; check now; quit |

- **What it shows:** each earthquake is a spike, taller and redder the stronger it is. Rings pulse around the ones from
  the last hour. While it's spinning, a new one of 4.5 or more takes it there for 12 seconds.
- **The map** is Natural Earth's public domain land map, made into a compact one at half a degree by
  [`make_land.py`](examples/globe/make_land.py). The sun's position is calculated to within about a degree.
- **Data:** columns are found by name, because the feed's order isn't the documented one. Rows other than earthquakes,
  such as quarry blasts, are left out, and names can't hide characters.
- **When things go wrong:** if USGS can't be reached, or sends something it can't use, it keeps the data it has and says
  why. It tries again less often each time, up to every five minutes. It only uses HTTPS, doesn't follow redirects, and
  sends nothing about you.
- **Speed:** at 3400×2160, drawing a frame takes 11 ms with the whole globe in view, and 6 ms zoomed in. While it only
  spins, it draws 30 frames a second, and 60 while you drag it. It's 358 KB, and needs libcurl, which comes with macOS.
