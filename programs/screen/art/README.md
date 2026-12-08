# The screens' art

The stock grinder's own icons, so that our screens look as the stock's do [firmware], and an open typeface in place of
the stock's font:

| Folder | What | From |
|---|---|---|
| `fonts/` | D-DIN Condensed, Regular and Bold: Datto's open release of the design the stock's own cut of D-DIN Condensed is made from, with the same letters and the same figure widths. The screen program draws the stock's Light_Numbers in Regular, as the open face has no light weight, and its Regular_Mono_Numbers as Regular with every figure the zero's width (`../style.cpp`) | Datto's release, SIL OFL 1.1, `github.com/amcchord/datto-d-din` at commit e199c84, as the web app has it (`../../app/ui/src/fonts/`), unpacked from WOFF2 to TrueType for LVGL's renderer. Its licence and font log are beside it |
| `icons/` | The stock's icons that our screens and the web app draw, white PNGs, by the names its `Icons.qml` gives them; the rest of the stock's, such as its cloud's, are left out | The stock library's Qt resources, `:/Icons/` |

The icons were taken out of the Qt resources of the stock's `libNgxUi.so`, its `:/Icons/` as they are, from the stock
firmware V01.16 build 24 [firmware]. They are the grinder's maker's; `NOTICE` leaves them out of my public-domain
grant. The screens are in English alone, the stock's QML's own texts: none of its translations is kept. The screen
program reads all of this from `/usr/share/coffee-screen/` on the grinder.
