// The home page: what the grinder is doing now, and whether anything is wrong, from the live state (api.ts).
//
// PICTURE  the scale's weight, drawn as large as the panel draws its main value, its last minute traced beneath
// FIGURES  weight g; disc distance µm, on the panel's bar; the grind now and the last one, g and s; the alerts
// LAYOUT   390: weight, trace, then discs, grind, alerts as ruled rows, the grinder's information last
//          720: the same, each row's name in a column of its own beside its content
//          1280: weight and trace on the left, the rows in a column on the right ending level with them
// STATES   loading: the layout standing, its figures empty; link down: one line under the header, the values dimmed;
//          grinding: the weight and the word in the panel's tan; an alert: its row first, in orange or red
// WORDS    "No alerts"; "Steady", "Settling"; "Not known" for a distance the grinder has lost
import type { ComponentChildren } from "preact";
import { info, state, weightHistory } from "./api";
import type { GrinderInfo, GrinderState } from "./types";
import { Figure, one } from "./ui/figure";

// "DiscCalibrationMissing" as "Disc calibration missing".
const words = (name: string) =>
  name.replace(/([a-z0-9])([A-Z])/g, "$1 $2").replace(/ [A-Z](?=[a-z])/g, (w) => w.toLowerCase());

// An alert's time as this browser's clock shows it.
const clock = (iso?: string) => (iso ? new Date(iso).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" }) : "");

export function Home() {
  const s = state.value;
  return (
    <>
      <div class="grid gap-x-12 lg:grid-cols-[minmax(0,7fr)_minmax(0,5fr)]">
        <Scale s={s} />
        <div class="mt-6 lg:mt-0 max-lg:[&>section:first-child]:border-t-0 max-lg:[&>section:first-child]:pt-0">
          <Alerts s={s} />
          <Discs s={s} />
          <Grind s={s} />
        </div>
      </div>
      <About s={s} i={info.value} />
    </>
  );
}

// A row of the right-hand column: its name, and beside or above it what it holds.
function Row({ name, aside, children }: { name: string; aside?: ComponentChildren; children: ComponentChildren }) {
  return (
    <section class="grid gap-x-6 gap-y-2 border-t border-rule py-4 lg:last:pb-0 sm:grid-cols-[8rem_minmax(0,1fr)] lg:grid-cols-1">
      <h2 class="flex items-baseline justify-between gap-4 text-ink-2">
        {name}
        {aside}
      </h2>
      <div>{children}</div>
    </section>
  );
}

function Scale({ s }: { s: GrinderState | null }) {
  const grinding = s?.grinding ?? false;
  return (
    <section class="flex flex-col border-t border-rule pt-4">
      <h2 class="flex items-baseline justify-between gap-4 text-ink-2">
        Scale
        {s && (grinding ? <span class="text-tan">Grinding{s.grind.what ? `: ${s.grind.what}` : ""}</span> : <span>{s.stable ? "Steady" : "Settling"}</span>)}
      </h2>
      <p class={`mt-2 flex items-baseline gap-3 font-figure tabular-nums ${grinding ? "text-tan" : ""}`}>
        <Figure class={`text-figure ${s ? "" : "invisible"}`} value={s ? one(s.weight_g) : "0.0"} />
        <span class="text-title text-ink-2">g</span>
      </p>
      <Trace values={weightHistory.value} />
    </section>
  );
}

// The scale's last minute, from this page's opening: its line on the range it held, at least 1 g tall, the range named.
function Trace({ values }: { values: number[] }) {
  const least = values.length ? Math.min(...values) : 0;
  const most = values.length ? Math.max(...values) : 0;
  const middle = (least + most) / 2;
  const half = Math.max(0.5, (most - least) / 2);
  const n = 240;
  const points = values.map((v, i) => `${((n - values.length + i) / (n - 1)) * 100},${50 - ((v - middle) / half) * 45}`).join(" ");
  return (
    <figure class="mt-4 flex flex-1 flex-col">
      <figcaption class="flex justify-between text-small text-ink-2">
        <span>Last minute</span>
        <span>{values.length ? (one(least) === one(most) ? `${one(most)} g` : `${one(least)} to ${one(most)} g`) : ""}</span>
      </figcaption>
      <div class="relative mt-1 h-14 lg:h-auto lg:min-h-14 lg:flex-1">
        <svg viewBox="0 0 100 100" preserveAspectRatio="none" class="absolute inset-0 size-full overflow-visible" aria-hidden="true">
        {values.length > 1 && (
          <polyline points={points} fill="none" stroke="currentColor" stroke-width="1.5" vector-effect="non-scaling-stroke" />
        )}
        </svg>
      </div>
    </figure>
  );
}

// The panel's disc bar (stock 084-displays-the-top-level-disc-distance-bar.qml [firmware]): 0 to 300 µm, filled in
// the bar's grey up to the distance, a mark in the ink at the distance and one in grey at the target.
const barMost_um = 300;
const at = (um: number) => `${Math.min(100, Math.max(0, (um / barMost_um) * 100))}%`;

function Discs({ s }: { s: GrinderState | null }) {
  const known = s?.distance_known ?? false;
  const target = s?.moving ? s.target_um : null;
  return (
    <Row name="Disc distance" aside={s?.moving && <span>Moving</span>}>
      {s && !known ? (
        <p class="text-title font-figure text-red">Not known</p>
      ) : (
        <p class="flex items-baseline gap-2 font-figure tabular-nums">
          <Figure class={`text-title ${s ? "" : "invisible"}`} value={s ? one(s.distance_um) : "0.0"} />
          <span class="text-ink-2">µm</span>
        </p>
      )}
      <div class="relative mt-3 h-2 bg-bar-ground">
        {known && s && <div class="absolute inset-y-0 left-0 bg-bar" style={{ width: at(s.distance_um) }} />}
        {known && s && <div class="absolute inset-y-0 w-0.5 bg-ink" style={{ left: at(s.distance_um) }} />}
        {target != null && <div class="absolute -inset-y-1 w-0.5 bg-ink-2" style={{ left: at(target) }} />}
      </div>
      <p class="mt-1 flex justify-between text-small text-ink-2 tabular-nums">
        <span>0 µm</span>
        <span>{target != null ? `Moving to ${one(target)} µm` : ""}</span>
        <span>{barMost_um} µm</span>
      </p>
    </Row>
  );
}

function Grind({ s }: { s: GrinderState | null }) {
  const last = s?.last_grind;
  return (
    <Row name="Last grind">
      {!s ? (
        <p class="invisible text-title">0</p>
      ) : !last ? (
        <p class="text-ink-2">None since the grinder started. Each grind shows here as it ends.</p>
      ) : (
        <div>
          <p class="flex flex-wrap items-baseline gap-x-4 font-figure tabular-nums">
            <Figure class="text-title" value={one(last.grinded_g)} />
            <span class="-ml-3 text-ink-2">g</span>
            <Figure class="text-title" value={one(last.motor_s)} />
            <span class="-ml-3 text-ink-2">s</span>
          </p>
          <p class={last.ok ? "text-green" : "text-red"}>
            {last.ok ? "Done" : `Failed${last.failed ? `: ${words(last.failed)}` : ""}`}
            {last.what && <span class="text-ink-2">, {last.what}</span>}
          </p>
        </div>
      )}
    </Row>
  );
}

function Alerts({ s }: { s: GrinderState | null }) {
  const alerts = s?.alerts ?? [];
  const colour = (s?.alert_urgency ?? 0) >= 2 ? "text-red" : "text-orange";
  return (
    <Row name="Alerts">
      {!s ? (
        <p class="invisible">0</p>
      ) : alerts.length === 0 ? (
        <p>No alerts</p>
      ) : (
        <ul>
          {alerts.map((a) => (
            <li key={a.uuid ?? a.type} class="flex items-baseline justify-between gap-4">
              <span class={a.acknowledged ? "text-ink-2" : colour}>{words(a.type)}</span>
              <span class="text-small text-ink-2 tabular-nums">{clock(a.time)}</span>
            </li>
          ))}
        </ul>
      )}
    </Row>
  );
}

function About({ s, i }: { s: GrinderState | null; i: GrinderInfo | null }) {
  // The serial number comes only with a sign-in: it is the password the grinder came with.
  const serial = !i ? "" : i.grinder_sn === undefined ? "Shown once signed in" : i.grinder_sn && i.grinder_sn !== "Invalid" ? i.grinder_sn : "Not set";
  const radio = !s ? "" : s.radio.alive ? `Working${s.radio.version_no ? `, firmware ${s.radio.version_no}` : ""}` : "Not answering";
  const items: [string, string, string?][] = [
    ["Firmware", i?.software_version ?? ""],
    ["Serial number", serial, i && i.grinder_sn === undefined ? "text-ink-2" : ""],
    ["Radio module", radio],
  ];
  return (
    <section class="mt-6 border-t border-rule pt-4">
      <h2 class="text-ink-2">The grinder</h2>
      <dl class="mt-3 grid grid-cols-1 gap-x-6 gap-y-3 sm:grid-cols-2 lg:grid-cols-4">
        {items.map(([name, value, tone]) => (
          <div key={name}>
            <dt class="text-small text-ink-2">{name}</dt>
            <dd class={`min-h-[1.4em] wrap-anywhere ${tone ?? ""}`}>{value}</dd>
          </div>
        ))}
      </dl>
    </section>
  );
}
