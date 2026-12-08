# The web app

Our own web app for the grinder, in place of the stock's pages. Two parts:

| Part | Where | What |
|---|---|---|
| `coffee-app` | `main.cpp`, `server.cpp`, `auth.cpp`, `system.cpp` | The server, C++ on Mongoose 7.24: one event loop in one thread. It holds no logic of the grinder's: every answer is the control program's, asked over its socket. `server.hpp` lists what it serves: the API under `/api`, the WebSocket `/api/events` that pushes the state at each change, the firmware's update under `/api/update`, each `coffee-update`'s own, run by `coffee-app-root`, the admin's sign-in and password under `/api/auth`, the control program's readings and the panel menus' changes under `/api/control` (an allowed list: never a grind, a purge, a button or the screen's own), the reboot and the database's download under `/api/system`, and the built app's files, an app's route given `index.html`. What changes the grinder, or reads more than its surface (`/api/update`'s writes, the serial numbers in `/api/info`), needs the admin signed in, `/api/control` and `/api/system` too: a session in an HttpOnly, SameSite=Strict cookie, Secure over HTTPS, ended after 12 h unused; five wrong passwords from one address hold it back 30 s, doubling to 15 min, and ten in a row from any addresses hold every address back the same way, so that guesses spread over many addresses go no faster `[bench]`. The password (`auth.hpp`) is the grinder's serial number while `/data/coffee-app/password` (`--password-file`) is absent, the admin's own as PBKDF2-SHA256 in it, or none. The panel never asks for one. A POST under `/api` must be JSON. HTTPS on 443 with the grinder's own key, made at its first start and kept in the web app's own folder (`/data/coffee-app/web.pem`; rcS copies it once from the boot partition, where earlier builds kept it), and a certificate it signs naming the grinder's host name, its `.local` name and each of its addresses, made again with the same key once the clock is set, when an address changes and 30 days before its end (`system.hpp`); HTTP on port 80 answers only with a redirect to the same over HTTPS, 308, so no password or session travels in clear (`--plain-http` serves it as it is, the virtual grinder's) `[bench]`. A request whose Host is not one of the grinder's own names is refused, 421, against DNS rebinding; a change or a WebSocket from a page whose Origin is not the grinder's, 403 `[bench]`. `/api/state` and the WebSocket give the Data S's and the Bookoo scale's parts to the admin alone; the database's download has every password in it emptied, the Wi-Fi's and the access point's `[bench]`. Every 5 s it reads the grinder's name, and has the mDNS service written when it changed (`system.hpp`). rcS starts it once the control program's socket is there, as the user `coffee-app`, holding the binding of ports below 1024 and nothing more `[bench]`; the image holds the built app in `/usr/share/coffee-app/ui`, built by `../../os/build.sh` under Node 26.14.0 `[bench]` |
| `coffee-app-root` | `root.cpp`, `system.cpp` | The little the web app needs of root, done for it as root so that `coffee-app` runs as a user of its own: the update's steps (`coffee-update`), the reboot a second after its answer, the database's copy with every password emptied, the mDNS service written and avahi told. It answers on `/run/coffee-app-root.sock`, the user `coffee-app`'s alone (0600), and refuses a peer of any other uid by the kernel's word for it; one JSON line a request, each served by a process of its own, four at most at once, bounded in time. Nothing a request says names a file or a command: an update's chunk comes in the request itself, not as a path `[bench]` |
| The app | `ui/` | TypeScript, Preact with its signals, built by Vite. `src/api.ts` is its one line to the grinder; every page reads its signals. `src/app.tsx` is the frame, its pages by path (`src/route.ts`). The home page (`src/home.tsx`) shows the scale with its last minute, the discs' distance on the panel's bar, the last grind, the alerts and the grinder's information, live, dimmed while the link is down. The Firmware page (`src/update.tsx`), the stock's firmware update: the two slots, and a package read for its version, sent in chunks of 1 MiB, checked and installed into the slot not running, then the restart, followed step by step; refused while the grinder grinds. The Password page (`src/password.tsx`) says which password is in force, where the serial number is written on the grinder when it is that, and sets another, the serial number again, or none; the header's right has the account (`src/ui/account.tsx`): "Sign in", to a sign-in page that returns to where it was pressed, or, signed in, "admin", a menu with the Password page and "Sign out"; the Password page shows the sign-in (`src/ui/sign-in.tsx`) in its place to one not signed in, and the Firmware page in place of its install. The panel's menus, each a page of its own read through `/api/control` (`src/api.ts`'s `read` and `change`), all of them the admin's: Recipes (`src/recipes.tsx`: recipes, each with a name of its own and its icon picked from the panel's own pictures (`src/ui/recipe-icon.tsx`, the screen's `art/icons/Recipes` brought in as `@art` by `ui/vite.config.ts`), their portafilters and the portafilter scan, and with the Bookoo scale's Grind by Sync on each recipe's own, enabled as the panel's GbsEnableScreen asks it; a recipe is said by its name, else "Recipe N", on every page, `src/recipe.ts`), Log (`src/log.tsx`: statistics, grinds, the alert history, the service log), Settings (`src/settings.tsx`: every row the panel's Settings menu shows the Owner but Grind by Sync), Grind by Sync (`src/grind-by-sync.tsx`, a menu of its own as on the panel, the same sections, rows and order: the Wendougee Data S's status, the question it asks, its last request, its request history as a bar a shot, fast to the left and slow to the right, and its settings; then the Bookoo scale's: its status and readings, a search and its pairing, Grind by Sync with it, its largest change, how near its recipe's brew time a shot makes no change, and its last shot), Service (`src/service.tsx`: the calibrations, counters, resets and the factory reset, each destructive change asked twice, `src/service/confirm.tsx`), Network (`src/network.tsx`: the Wi-Fi, its scan, a connection, the diagnosis) and System (`src/system.tsx`: the information, burr health, the clock, the database's download and the restart). Below 1024 px the pages' names are a row of their own that scrolls sideways `[bench]` |

How it looks: `design.md`, the rules every page is made to, with the grinder's own colours and lettering.

What the API may do: the web app may drive the discs and never starts a grind. No request of it
starts one.

## Developing it

Every command is run from `firmware/`, the folder this app is part of.

1. The virtual grinder: our control program and `coffee-app` on a made-up board in a container, with the simulators
   of the disc motor, the grind motor and the radio module, and a load cell at 20 kHz (`../../virtual-grinder/`). Its
   API is at `http://127.0.0.1:8088`. The first start fetches and builds everything, a few minutes; a restart builds
   only what changed.

   ```
   sh virtual-grinder/run.sh start
   ```

   Its made-up serial number, and so the admin's password until it is changed, is 4400123456.

2. The app with hot reload, on Node 26 on this Mac: `http://127.0.0.1:5173`. Vite sends `/api` and the WebSocket on
   to the virtual grinder; `COFFEE_API=http://HOST:PORT` sends them to another.

   ```
   cd programs/app/ui && npm ci && npm run dev
   ```

3. A change to the app shows at once. A change to `coffee-app` or `coffee-control` shows after
   `sh virtual-grinder/run.sh restart`; the page connects again by itself.

   - `run.sh weight 18` puts 18 g on the virtual scale.
   - `run.sh logs` shows what the programs said.
   - `run.sh stop` ends it.
   - It ends by itself after 12 hours, or `start HOURS`.
   - Its update is `coffee-update` itself, with stand-ins for SWUpdate, U-Boot's environment and the reboot
     (`virtual-grinder/tools/`). A made-up package for the Firmware page:
     `python3 -I virtual-grinder/package.py V00.01-20991231 FILE`. The stand-in takes any package not older than
     the version running, signed or not; it cannot restart, so 5 seconds after its reboot it says the update confirmed.

The built app (`npm run build`, into `ui/dist`) is served by `coffee-app` itself, as on the grinder, with
`COFFEE_UI=programs/app/ui/dist sh virtual-grinder/run.sh restart`, at `http://127.0.0.1:8088`.

## Checks

`test.sh`, run by `../test.sh` with the other programs: `coffee-app` beside a made-up control program. Its API, the
app's files, the WebSocket and what it pushes, and the cases that must fail: an unknown request, a wrong method, paths
out of the app's folder, the control program gone and back `[bench]`. `npm run check` type-checks the app.

## Versions [2026-12-05]

Each its registry's newest, pinned in `ui/package-lock.json`: Vite 8.4.1, TypeScript 7.0.2, Preact 11.3.0,
@preact/signals 2.11.4, @preact/preset-vite 2.10.6, Tailwind CSS 4.3.5 with @tailwindcss/vite 4.3.5. @babel/core is 7.29.17, not 8.1.5: the Preact preset asks for
Babel 7, and its limit is kept. Mongoose 7.24 is pinned by `../../os/package/coffee-mongoose/`.

The typeface, D-DIN and D-DIN Condensed, regular and bold, is Datto's release as it is (SIL OFL 1.1), from
`github.com/amcchord/datto-d-din` at commit e199c84, in `ui/src/fonts/` with its licence and font log.
