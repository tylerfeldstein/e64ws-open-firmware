# 4 · Grind by Sync

[← The radio module](03-radio-module.md) · [Index](README.md) · [Next: using it, and recovery →](05-operate-and-recover.md)

After each shot, the next one's grind moves by itself, with no server anywhere. Two things can drive it, one at a
time: turning one on turns the other off.

- **A Wendougee Data S** espresso machine times the shot and asks for finer or coarser. The grinder passes for
  Wendougee's own ARES grinder over Bluetooth LE, so the machine runs its own firmware, unchanged.
- **A Bookoo scale** times the shot, and the grinder runs the stock's own correction on that time
  ([below](#the-bookoo-scale)).

<img src="images/web-grind-by-sync.png" alt="The web app's Grind by Sync page: the Data S, paired, and its request history" width="480">

How each link works, its registers, frames and quirks, is in
[`../research/wendougee-link.md`](../research/wendougee-link.md) and
[`../research/bookoo-link.md`](../research/bookoo-link.md).

## Before you start

- The radio module runs our firmware, with Bluetooth ([chapter 3](03-radio-module.md)). With the stock module
  firmware, Grind by Sync's Status reads "Not running".
- For the Data S: the machine on, and the Wendougee app to set it up.
- For the scale: a Bookoo scale, charged, and **not** linked to the Data S at the same time. A scale holds one
  connection, and stops advertising while it has one.

## Setting up the Data S

![One shot, one adjustment: the message sequence](diagrams/grind-by-sync-sequence.svg)

1. **On the grinder**, main menu → **Grind by Sync**: turn **Bluetooth Link** on. The grinder advertises as
   `WDGm_E64WS0001`.
2. **On the Data S**, link its grinder to `WDGm_E64WS0001`. From then on the machine connects again by itself
   whenever the grinder is on.
3. **In the Wendougee app**, on the grinder page (Connections, Commercial), set **Target time**, **Error time** and
   **Error count**, and **change each one away and back once**, even if it already shows what you want. The app
   writes a field to the machine only when you change it, and its page shows what it last saved, not what the
   machine holds. On my machine, 300 and 10 mean a 30 s target within 1 s.
4. **On the Data S**, turn on the **Comm. grinder** switch of each preset that should adjust the grind. Only those
   presets' shots, of 9 s or more, adjust anything.
5. **On the grinder**, with the Data S connected, open **Grind by Sync → Data S** and answer **Yes** to pair it,
   or press **Pair this Data S** on the web app's Grind by Sync page (next section).
6. Keep **Apply to Recipe** off and **Ask Above** low until you have found your **µm per Step**
   ([below](#finding-µm-per-step)).

The machine adjusts at most once for each dose you grind: grind, brew, and the next dose's grind moves. Two shots on
one puck, or a shot with no new grind, adjust nothing.

## What our grinder does with a request, on the panel

**First, pair the Data S.** The link itself has no pairing, so the grinder keeps the Data S's
Bluetooth address instead: with the Data S on and connected, open **Grind by Sync → Data S** on the
panel and answer **Yes**, or press **Pair this Data S** on the web app's Grind by Sync page, signed in
as its admin. **Forget Data S**, in either place, lets another machine be paired. Until one is paired,
nothing it asks is taken; once paired, no other device can connect as the Data S, and the grinder
takes at most one adjustment for each dose it grinds.

When linked, the main screen shows the link and, when the machine asks for a change, what it is —
always **in µm, never in the machine's "steps"** (so you see what will actually happen to the
burrs). The grinder turns the machine's step count into µm with the **µm per Step** setting below.

| Linked, idle | Finer by 5 µm (5 steps × 1.0 µm) | Coarser, 16 steps cut to 10 µm |
|---|---|---|
| ![linked](images/main-wendougee-linked.png) | ![finer](images/main-wendougee-finer.png) | ![coarser](images/main-wendougee-coarser.png) |

A change **asks first** — right on the main screen, no grind starting while it asks — when it is
bigger than **Ask Above**, or when
the machine sent its **maximum size (16)**, which means only "the shot was far off," not how far:

| Asking to confirm | Asking, the shot far off |
|---|---|
| ![ask](images/main-wendougee-question.png) | ![ask, far off](images/main-wendougee-question-outside.png) |

The prompt is four short lines: **Data S Request:** / **Modify** the recipe (by its name, else
"Recipe 2") / the distance from and to, with the finer or coarser icon between them (`69 ⟩⟩ 61 µm`)
/ **Accept?** When the shot was far off, the same prompt
turns orange with the warning icon. "Yes" applies it; "No" or walking away skips it. Applied,
the adjustment moves the **burr distance of the recipe the last dose was ground on**, in whole µm
within the stock's range, exactly as a recipe edit does (its grind time scaled with it when "Adjust
grind time if DD is adjusted" is on); the discs move there at that recipe's next grind.

Every request is recorded — with the recipe, the dose count, the disc distance, and what became of
it — one JSON line per request in `wendougee-requests.jsonl` beside the database (`{"get":
"ares_requests","n":N}` reads the last N). That record is how you work out what µm-per-step should
be on your grinder.

## The settings (main menu → Grind by Sync)

Each setting says plainly what it is:

![Grind by Sync in the main menu](images/menu-main-grind-by-sync.png)
![Grind by Sync](images/settings-wendougee.png)
![Request History](images/grind-by-sync-history.png)
![One request](images/grind-by-sync-request.png)

| Setting | Meaning | Default |
|---|---|---|
| **Bluetooth Link** | talk to the Data S at all | on |
| **Status** | Linked / Connected / Searching / Off / Not running (when `coffee-ares` isn't heard from) | — |
| **Data S** | the machine paired, by its Bluetooth address. Until one is, nothing the Data S asks is taken: with it connected, click and answer Yes to pair it. Paired, no other device can connect as the Data S; click to forget it | Not paired |
| **Last Request** | the machine's last ask and what became of it: applied / asking / skipped / failed | — |
| **Request History** | the last 20 requests, newest first: recipe, finer/coarser, what became of it; click one for when, the shot's error (a second a step, "far off" at 16), the distance from → to, and why | — |
| *— under Data S Settings —* | | |
| **Apply to Recipe** | apply changes automatically (vs ask every time) | **off** |
| **µm per Step** | how many µm one of the machine's steps is worth (0.1–10.0 µm) | 1.0 µm |
| **Ask Above** | ask first for a change bigger than this (0–50 µm; 0 = always ask) | 5 µm |
| **Largest Change** | cap any single change at this; a bigger one is cut down to it (1–50 µm) | 10 µm |

![Ask Above](images/settings-wendougee-ask-above.png)

## The Bookoo scale

After the Data S's settings, the same screen has a **Bookoo Scale** section
([`../research/bookoo-link.md`](../research/bookoo-link.md)). The scale needs no app and no
account: the grinder finds it by its Bluetooth name, connects, and reads its weight and timer. No
pairing ritual, nothing exchanged. "Pairing" here only means the grinder remembers which scale is
yours.

Each shot's brew time on the scale goes into the stock's own correction, the one the stock ran
on brew times from its maker's machines. A shot close enough to the recipe's brew time changes
nothing; otherwise the recipe's next distance moves, never further than **Largest Change**.
Shots of 10 s or less are ignored. One dose takes one shot: a second shot on the same dose changes
nothing, and only the paired scale's shots are taken.

![Bookoo Scale](images/grind-by-sync-bookoo.png)
![Scale](images/grind-by-sync-bookoo-scale.png)
![Last Shot](images/grind-by-sync-bookoo-shot.png)
![No Change Within](images/grind-by-sync-bookoo-tolerance.png)

| Setting | Meaning | Default |
|---|---|---|
| **Grind by Sync** | Grind by Sync with the scale; off, it is the section's only row | off |
| **Status** | how the scale's link stands, with the weight and battery while connected | — |
| **Scale** | the paired scale; click to search, pair one found, or forget it | — |
| **Largest Change** | cap any single change the scale's shots make (1–50 µm) | 10 µm |
| **No Change Within** | a shot this close to the recipe's brew time leaves the burrs where they are: Off, 2 s, 4 s, 6 s (the stock's "GbS Brew Time Tolerance") | Off |
| **Last Shot** | Applied / Kept / Ignored, with the shot's time; click for when, the recipe, time and weight, the distance from → to, and why | — |

Each recipe then has the stock's own Grind by Sync rows, shown only while the scale's Grind by
Sync is on: **Enable GbS**, which asks whether to start from the recipe's distance or the current
one, **Brew Time**, the time the correction aims at (15 to 50 s), and **GbS start DD**. The web
app's Recipes page has the same.

| A recipe with Grind by Sync on | Turning it on |
|---|---|
| ![A recipe's Grind by Sync rows](images/menu-recipe-gbs.png) | ![Enable GbS: start from the recipe's distance or the current one](images/gbs-enable.png) |

## Finding µm per Step

The Data S sends a size in its own steps, about one a second of error, capped at 16, which says only "far off". How
many µm a step should be depends on your grinder and beans; on mine it looks like about 0.5 µm, from two
shots. To find yours:

1. Keep **Apply to Recipe** off and **Ask Above** low, so every request asks you first.
2. Pull shots as usual, answering each request by taste.
3. Read the record, `{"get":"ares_requests","n":20}` on the API, or **Request History** on the panel, and compare each
   shot's error with the µm that moved it to where you wanted.
4. Set **µm per Step** to that, then raise **Ask Above** and, once you trust it, turn **Apply to Recipe** on.

On the Data S link the grinder does not learn: the machine decides, and the grinder only turns steps into µm, caps
the change at **Largest Change**, and asks when told to. The stock's learning runs for the Bookoo scale, which gives
the grinder the brew time itself. How far each piece is proven is in [`../research/parts.md`](../research/parts.md).

Next: [using it, and recovery →](05-operate-and-recover.md)
