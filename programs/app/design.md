# How the web app looks

The rules every page of the web app (`ui/`) is made to. My own words come first. These rules fill the gaps, and
they change only when I say so.

## What it is

- **Not a website.** It is the grinder's instrument panel, seen from somewhere other than the grinder.
- **Who uses it.** Me, on a phone beside the grinder, or on a laptop at a desk.
- **Its job.** Read and change everything the grinder holds: the scale, the discs, recipes, settings, Wi-Fi, updates
  and logs. It never starts a grind.
- **The question each screen answers first.** What is the grinder doing, and is anything wrong? The answer is there
  in the first second, readable from arm's length on a phone.
- **Voice: work.** Dense and ordered, like a good measuring instrument or a car's dashboard. It is not a SaaS
  template and not a landing page.

I like [PostHog](https://posthog.com) and [Vercel](https://vercel.com). Take from them:

- dense data that stays legible;
- type and space doing the grouping;
- one accent, used sparingly;
- dark mode as a theme of its own, not an inversion.

The shadcn look is rejected: "this makes it look too vibe coded".

## The direction: the grinder's own design

The subject brings its own look, so the app uses it instead of inventing one. That look is the stock panel's style
sheet, its `069-common-shared-style-attributes.qml` `[firmware]`. The web app keeps the
grinder's feel; it is not a copy of any one screen of the panel.

**Colour.** One definition per colour, as custom properties in `ui/src/style.css`.

| Role | Panel `[firmware]` | Dark | Light |
|---|---|---|---|
| Ground | `backgroundColor` #000000 | the panel's black | white |
| Ink: figures and text | `activeColor` #FFFFFF | white | near-black |
| Units, secondary text | the ink at `mainValueUnitOpacity` 0.6 | the ink at 60% | the ink at 60% |
| Inactive | the ink at `inactiveOpacity` 0.5; `inactivePlainColor` #7F7F7F | as the panel | as the panel |
| Success, selection, active element | `successColor` #00FFB3 | the panel's mint | the mint, darkened to pass contrast on white |
| Warning | `warningColor` #FF8B00 | the panel's orange | darkened likewise |
| Error, unavailable | `errorColor` #FF465F | the panel's red | darkened likewise |
| A grind in progress | `grindingProcessColor` #A48E75 | the panel's ground-coffee tan | darkened likewise |
| A grind done | `grindingSucceededColor` #5DAE71 | the panel's green | darkened likewise |
| The discs' bar | `discBarForeground` #808080 on `discBarBackground` #4d4d4d | as the panel | lightened to suit |

- **The coffee is in the content.** It is in the ground-coffee tan of a grind in progress, and in grams, microns and
  seconds. There is no brown ground and no bean ornament.
- **Colour carries a state.** The mint, orange, red and tan each mean one thing everywhere. None is used to decorate.
- **Light theme.** The light theme is the same instrument by day. Dark is the panel's own. The theme follows the
  system until the person picks one with the switch in the header: light, dark or the system's.

**Type**: D-DIN.

- **The face.** The panel's lettering is D-DIN Condensed (a cut of it, named in 21 places `[firmware]`). D-DIN
  is open: Datto, SIL Open Font License 1.1.
- **Its use.** D-DIN Condensed for figures and titles, D-DIN for running text.
- **How it is shipped.** Its released files are served from the app itself, unmodified, with `OFL.txt` beside them.
  The licence reserves the name, so a subset or other change would need a new name. Nothing is taken from the stock's
  font files.
- **The scale.** Four sizes:
  - the one figure that matters most on a screen, large, as the panel draws it, with its unit beside it at 60%;
  - titles, 28 to 40 px;
  - body text, 16 px;
  - small text, 13 px at the least.
- **Figures.** Tabular figures wherever figures sit in a column or change while they are watched.
- **Labels** are in sentence case.

## Layout

- **The phone first.** On a 390 px screen the state of the grinder fits the first screen. Nothing ever scrolls
  sideways, down to 360 px.
- **The figure is the picture.** Weight, distance, time and dose are drawn large, each with its unit. One screen has
  one figure larger than the others.
- **Group by space and alignment before borders.** Panels are used for controls and forms, in one style: a fine edge
  or a faint tint, never both, and no shadow.
- **Shape follows content.** Different things get different shapes: a list is a list, a figure is a figure, a bar is a
  bar. A row of identical rounded tiles is not a layout.
- **Shared edges.** Columns end together. There is no empty half of a screen.
- **Live values update in place.** Nothing jumps or reflows when a value changes width.
- **Motion** answers an action or shows a change of state: a bar filling while a grind runs, a value that has just
  changed. Nothing animates on load. All motion stops under `prefers-reduced-motion`.

## Every state, on every page

- **The link down.** The control program or the grinder is unreachable. Values dim to the inactive opacity, and one
  line says what is wrong.
- **Loading.** The layout stands at its final size with no values in it. There are no spinners in the middle of the
  page.
- **Empty.** Say what goes there and how to add it.
- **An error.** Say what happened and what to do, in the interface's voice. Errors do not apologise.
- **Grinding, an alert, an update running.** Each page shows each of these where it bears on that page.

## Words

- **Use the grinder's own words** where the panel has them: recipe, portafilter, disc distance, Grind by Sync.
  Name things by what a user does, never by how the system is built.
- **A figure always has its unit:** g, µm, s, °C. A figure is never padded with zeros, and there is no "-0.0".
- **Buttons say what happens.** "Save recipe", not "Submit". An action keeps its name: Save makes a "Saved".
- **No filler.** No taglines, no welcome text, no explanations of the obvious.

## Never

These are the marks of a machine-made page. Each is a default, not a choice.

- The SaaS card kit:
  - content cut into identical rounded cards;
  - one corner radius on everything;
  - the same soft grey shadow under each card;
  - gradient washes.
- Small grey labels in tracked capitals above every value or heading, and eyebrows over titles.
- A monospace face for small data labels.
- Meta lines joined with middle dots (`A · B · C`). Labels written as `WORD — fragment`.
- One word of a heading picked out in colour, italic or bold.
- "01 / 02 / 03" numbering on things that are not a sequence.
- A `→` after link or button text. Em-dash asides in copy.
- Badges and pills for anything that is not a state.
- Icons in coloured circles. Emoji as icons.
- Purple or blue-to-purple gradients.
- Cream grounds with a serif and a terracotta accent.
- Near-black grounds with one neon accent of no meaning.
- Fade-and-slide entrances on each section. A hover lift on every card.
- Inter, Geist and other defaults chosen because they are defaults.
- A "Live" badge: of course it is live.

## How it is built

- **Tailwind, on our tokens only.** I like Tailwind for one way of
  styling, called the same on every page. `ui/src/style.css` empties Tailwind's own palette, sizes, radii and
  shadows, and defines the tokens of this file in their place, so a class can only name one of ours. Each colour
  is one custom property with `light-dark()`. There is no component kit.
- **Small.** The app is served by the grinder's own board. The whole built app, fonts included, stays under 200 KB
  compressed. There is no CDN: every file comes from the grinder.
- **Icons are few.** They are drawn as our own SVG at one stroke weight, and used only where a word will not do.
- **The quality floor.**
  - Contrast passes WCAG AA in both themes.
  - Focus is visible.
  - Targets are at least 44 px.
  - Every control works from the keyboard.

## How a page is checked

A page is looked at in the browser pane, against the virtual grinder, before it is shown to me:

- in both themes;
- at 390, 720 and 1280 px wide;
- in its states: the link down, grinding, an alert.

Then the design-reviewer agent reviews it without seeing the code, and what it finds is fixed. A page that passes the
bench has proved its logic. Only the grinder and I prove the page.
