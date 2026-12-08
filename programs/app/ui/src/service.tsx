// The service page: the panel's Service menu (../../../screen/service.cpp, the stock's ServiceMenuHsgService.qml) with the
// grinder's counters and the discs' usage of the stock's Statistics screen: the load cell, its calibration and what it
// weighs with; the disc distance's calibration and lower limit; the resets. Each change is the control program's, as
// the panel's rows make it (../../../control/control.hpp), a refusal in its own words.
//
// PICTURE  the discs' usage: their hours of grinding drawn large, on a bar of the 250 h the stock gives them
// FIGURES  disc usage h, its share %; motor runtime, uptime (h, min); on/off and motor cycles; distance µm; DD lower
//          limit µm; reference weight g; during the load cell's calibration its seconds and its steady share %
// LAYOUT   one column of 960 px at most: the discs' figure and the counters beside it from 720 px, under it at 390;
//          then the sections as on the Settings page, each name above its rows, in a 14 rem column of its own from
//          1024 px, the rows' controls at the right
// STATES   loading: the sections standing, values empty; link down: one line under the header (app.tsx), all dimmed
//          and nothing to press; grinding: the calibrations and resets wait; the load cell's calibration under way:
//          its four steps as one track, the step's instruction large; failed: the stock's reason, Retry; the load cell
//          disabled: what it does instead
// WORDS    the panel's: "Calibrate", "Use custom weight", "GbW resolution", "Disable load cell", "DD lower limit",
//          "Reset disc usage" then "Reset it", "Factory reset" then "Reset everything"
import { signal, useSignal, useSignalEffect } from "@preact/signals";
import type { ComponentChildren } from "preact";
import { useEffect } from "preact/hooks";
import { change, link, read, setSetting, state } from "./api";
import { hours, words } from "./log/format";
import { Confirm, button, sentence } from "./service/confirm";
import { Figure, one } from "./ui/figure";

// ---- what the grinder answers, as this page reads it ----

// {"get":"counters"} (../../../control/records.cpp): the stock's machineCounters.json, and the discs' share of their life.
interface Counters {
  counters: { discUsageTime100ms?: number; motorRunsCount?: number; motorTime100ms?: number; powerOnCycles?: number };
  on_time_s: number;
  disc_health: number;
  disc_life_100ms: number;
}

// The state's loadcell_calibration (../../../control/calibration.hpp).
interface LoadcellCalibration {
  state: "Idle" | "WaitTara" | "WaitInsertWeight" | "WaitStableReference" | "Done" | "Failed";
  failed: string;
  reference_mg: number;
  stable_percent: number;
  phase_s: number;
}

// The state's disc_calibration (../../../control/control.cpp, state()).
interface DiscCalibration {
  open: boolean;
  motor: boolean;
  rotate_counter: number;
}

// ---- read at the opening, and again after each change ----

const settings = signal<Record<string, string> | null>(null);
const counters = signal<Counters | null>(null);
const said = signal<Record<string, { ok: boolean; text: string }>>({});

async function loadSettings() {
  const a = await read<{ settings: Record<string, string> }>("settings");
  if (a) settings.value = a.settings;
}
async function loadCounters() {
  const a = await read<Counters>("counters");
  if (a) counters.value = a;
}

function tell(key: string, ok: boolean, text: string) {
  said.value = { ...said.value, [key]: { ok, text } };
  if (ok)
    setTimeout(() => {
      if (said.value[key]?.text === text) {
        const { [key]: _gone, ...rest } = said.value;
        said.value = rest;
      }
    }, 2500);
}

async function save(key: string, value: string | number | boolean) {
  const answer = await setSetting(key, value).catch(() => ({ ok: false, message: "The grinder did not answer" }));
  tell(key, answer.ok, answer.ok ? "Saved" : sentence(answer.message));
  await loadSettings();
}

const v = (key: string) => settings.value?.[key] ?? "";
const on = (key: string) => v(key) === "true";
const locked = () => link.value !== "open" || !settings.value;
const grinding = () => state.value?.grinding ?? false;

// ---- the page ----

export function Service() {
  useEffect(() => {
    if (link.value === "open") {
      void loadSettings();
      void loadCounters();
    }
  }, [link.value]);
  // The counters move with every grind: read again as one ends, and each half minute for the uptime.
  const busy = grinding();
  useEffect(() => {
    if (!busy && link.value === "open") void loadCounters();
  }, [busy]);
  useSignalEffect(() => {
    const timer = setInterval(() => link.value === "open" && void loadCounters(), 30000);
    return () => clearInterval(timer);
  });

  const dim = link.value !== "open" && settings.value ? "opacity-50" : "";
  return (
    <div class={`max-w-240 ${dim}`}>
      <h1 class="sr-only">Service</h1>
      <Discs c={counters.value} />
      <LoadCell />
      <DiscDistance />
      <Resets />
    </div>
  );
}

// ---- the parts, as the Settings page draws them ----

const field = "h-11 border border-ink-2 bg-ground px-3 text-body text-ink focus-visible:border-ink disabled:opacity-50";

function Section({ title, children }: { title: string; children: ComponentChildren }) {
  return (
    <section class="grid gap-x-8 border-t border-rule pt-3 pb-5 lg:grid-cols-[14rem_minmax(0,1fr)]">
      <h2 class="py-1 text-ink-2 lg:py-3">{title}</h2>
      <div>{children}</div>
    </section>
  );
}

function Row({ label, hint, status, children }: { label: string; hint?: string; status?: string; children?: ComponentChildren }) {
  const s = status ? said.value[status] : undefined;
  return (
    <div class="py-1.5">
      <div class="flex min-h-11 flex-wrap items-center justify-between gap-x-6 gap-y-2">
        <div class="min-w-0">
          <p>{label}</p>
          {hint && <p class="text-small text-ink-2">{hint}</p>}
        </div>
        {children && <div class={`flex flex-wrap items-center gap-3 ${settings.value ? "" : "invisible"}`}>{children}</div>}
      </div>
      {s && (
        <p class={`text-small ${s.ok ? "text-ink-2" : "text-red"}`} role={s.ok ? "status" : "alert"}>
          {s.text}
        </p>
      )}
    </div>
  );
}

function Switch({ label, checked, disabled = false, onChange }: { label: string; checked: boolean; disabled?: boolean; onChange: (on: boolean) => void }) {
  return (
    <button
      type="button"
      role="switch"
      aria-checked={checked}
      aria-label={label}
      disabled={locked() || disabled}
      class="-my-1 grid h-11 place-items-center disabled:opacity-50"
      onClick={() => onChange(!checked)}
    >
      <span class={`flex h-6 w-11 items-center border p-0.5 ${checked ? "justify-end border-mint bg-mint" : "justify-start border-ink-2"}`}>
        <span class={`size-4 ${checked ? "bg-ground" : "bg-ink-2"}`} />
      </span>
    </button>
  );
}

function Choice({ label, options, value, onChange }: { label: string; options: string[]; value: string; onChange: (v: string) => void }) {
  return (
    <div role="radiogroup" aria-label={label} class="flex flex-wrap">
      {options.map((o, i) => {
        const chosen = o === value;
        return (
          <button
            key={o}
            type="button"
            role="radio"
            aria-checked={chosen}
            disabled={locked()}
            class={`relative h-11 min-w-11 border px-3 disabled:opacity-50 ${i > 0 ? "-ml-px" : ""} ${chosen ? "z-10 border-mint text-mint" : "border-rule text-ink-2 hover:text-ink"}`}
            onClick={() => !chosen && onChange(o)}
          >
            {o}
          </button>
        );
      })}
    </div>
  );
}

// A number saved when it is left or Enter is pressed, within its range; Escape puts the stored one back.
function Quantity({ label, value, least, most, decimals, unit, commit, status }: { label: string; value: number | null; least: number; most: number; decimals: number; unit: string; commit: (n: number) => void; status: string }) {
  const draft = useSignal<string | null>(null);
  const shown = value === null ? "" : value.toFixed(decimals);
  const done = () => {
    const d = draft.value;
    draft.value = null;
    if (d === null || d === shown) return;
    const n = Number(d.replace(",", "."));
    if (d.trim() === "" || !Number.isFinite(n) || n < least || n > most) tell(status, false, `From ${least.toFixed(decimals)} to ${most.toFixed(decimals)} ${unit}.`);
    else commit(Number(n.toFixed(decimals)));
  };
  return (
    <label class="flex items-center gap-2">
      <input
        type="text"
        aria-label={label}
        inputMode={decimals ? "decimal" : "numeric"}
        disabled={locked()}
        class={`${field} w-24 text-right tabular-nums`}
        value={draft.value ?? shown}
        onInput={(e) => (draft.value = (e.target as HTMLInputElement).value)}
        onBlur={done}
        onKeyDown={(e) => {
          if (e.key === "Enter") (e.target as HTMLInputElement).blur();
          if (e.key === "Escape") {
            draft.value = null;
            (e.target as HTMLInputElement).blur();
          }
        }}
      />
      <span class="text-ink-2">{unit}</span>
    </label>
  );
}

// ---- the discs' usage and the counters ----

function Discs({ c }: { c: Counters | null }) {
  const usage_s = (c?.counters.discUsageTime100ms ?? 0) / 10;
  const life_h = (c?.disc_life_100ms ?? 9000000) / 36000;
  const share = c ? Math.min(1, usage_s / 3600 / life_h) : 0;
  const n = c?.counters;
  const items: [string, string][] = [
    ["Motor runtime", n ? hours((n.motorTime100ms ?? 0) / 10) : ""],
    ["Uptime", c ? hours(c.on_time_s) : ""],
    ["On/off cycles", n ? String(n.powerOnCycles ?? 0) : ""],
    ["Motor cycles", n ? String(n.motorRunsCount ?? 0) : ""],
  ];
  return (
    <section class="grid gap-x-12 gap-y-6 border-t border-rule pt-4 pb-6 sm:grid-cols-[minmax(0,3fr)_minmax(0,2fr)]">
      <div>
        <h2 class="text-ink-2">Disc usage</h2>
        <p class="mt-2 flex items-baseline gap-3 font-figure tabular-nums">
          <Figure class={`text-figure ${c ? "" : "invisible"}`} value={one(usage_s / 3600)} />
          <span class="text-title text-ink-2">h</span>
        </p>
        <div class="mt-4 h-2 bg-bar-ground" role="meter" aria-label="Disc usage" aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(share * 100)}>
          <div class="h-full bg-bar" style={{ width: `${Math.max(share, c ? 0.01 : 0) * 100}%` }} />
        </div>
        <p class="mt-1 flex justify-between text-small text-ink-2 tabular-nums">
          <span>{c ? `${Math.round(Math.max(c.disc_health, 0.01) * 100)} % of the discs' life` : ""}</span>
          <span>{Math.round(life_h)} h</span>
        </p>
      </div>
      <dl class="grid content-end gap-y-3 sm:pb-5">
        <h2 class="text-ink-2">Counters</h2>
        {items.map(([name, value]) => (
          <div key={name} class="flex items-baseline justify-between gap-4 border-b border-rule pb-1">
            <dt class="text-ink-2">{name}</dt>
            <dd class="min-h-[1.4em] tabular-nums">{value}</dd>
          </div>
        ))}
      </dl>
    </section>
  );
}

// ---- the load cell ----

// Gbw.CalibrationCustomWeight in mg: 1000 g unset, else within the control program's 400000 to 1099999.
const customLeast_mg = 400000, customMost_mg = 1099999;

function LoadCell() {
  const disabled = on("Grinding.LoadCell.Disabled");
  const custom = on("Gbw.CalibrationCustomWeightEnable");
  const custom_mg = settings.value ? Math.min(customMost_mg, Math.max(customLeast_mg, Number(v("Gbw.CalibrationCustomWeight") || 1000000))) : null;
  const sensitivity = ["Low", "Medium", "High"].includes(v("Gbw.Sensitivity")) ? v("Gbw.Sensitivity") : "Low";
  return (
    <Section title="Load cell">
      <Calibration disabled={disabled} reference_mg={custom ? (custom_mg ?? 1000000) : 1000000} />
      <Row label="Use custom weight" hint="Calibrate with a weight of your own instead of the 1000 g reference" status="Gbw.CalibrationCustomWeightEnable">
        <Switch label="Use custom weight" checked={custom} onChange={(x) => void save("Gbw.CalibrationCustomWeightEnable", x)} />
      </Row>
      {custom && !disabled && (
        <Row label="Custom weight" hint="400 to 1100 g, weighed on a calibrated scale: enter what that scale reads" status="Gbw.CalibrationCustomWeight">
          <Quantity
            label="Custom weight"
            value={custom_mg === null ? null : custom_mg / 1000}
            least={customLeast_mg / 1000}
            most={1099.9}
            decimals={1}
            unit="g"
            status="Gbw.CalibrationCustomWeight"
            commit={(g) => void save("Gbw.CalibrationCustomWeight", Math.round(g * 1000))}
          />
        </Row>
      )}
      <Row label="GbW resolution" hint="How still the scale must be before a weight counts" status="Gbw.Sensitivity">
        <Choice label="GbW resolution" options={["Low", "Medium", "High"]} value={sensitivity} onChange={(x) => void save("Gbw.Sensitivity", x)} />
      </Row>
      <DisableLoadCell disabled={disabled} />
    </Section>
  );
}

// The load cell disabled: every recipe by weight made one by time, the portafilters' recipes cleared. Enabling it
// again asks nothing, as the panel's row.
function DisableLoadCell({ disabled }: { disabled: boolean }) {
  const busy = useSignal(false);
  if (disabled)
    return (
      <Row label="Disable load cell" hint="The load cell is disabled: the grinder grinds by time only" status="load_cell">
        <Switch
          label="Disable load cell"
          checked
          disabled={busy.value}
          onChange={async () => {
            busy.value = true;
            const a = await change("load_cell", { disabled: false });
            busy.value = false;
            tell("load_cell", a.ok, a.ok ? "Load cell enabled" : sentence(a.message));
            await loadSettings();
          }}
        />
      </Row>
    );
  return (
    <Confirm
      title="Disable load cell"
      what="Without it the grinder grinds by time only"
      warning="Disabling the load cell removes the recipes' GbW data: every recipe by weight becomes one by time, and no portafilter keeps its recipe."
      label="Disable"
      last="Disable it"
      done={(a) => {
        const n = Number(a.converted ?? 0);
        return `Load cell disabled${n ? `, ${n} recipe${n === 1 ? "" : "s"} now by time` : ""}`;
      }}
      disabled={locked() || grinding()}
      act={async () => {
        const a = await change("load_cell", { disabled: true });
        await loadSettings();
        return a;
      }}
    />
  );
}

const steps = ["Empty", "Tare", "Weight on", "Weigh"];

// LoadCellCalibrationScreen, as the panel runs it: the holder emptied (and the adapter mounted, on a grinder with the
// three-point calibration), the start; then the control program's states, each the panel's instruction.
function Calibration({ disabled, reference_mg }: { disabled: boolean; reference_mg: number }) {
  // Where this page is: at rest, asking to empty the holder, or following the control program's calibration.
  const at = useSignal<"rest" | "ready" | "running">("rest");
  const refused = useSignal("");
  const c = (state.value?.loadcell_calibration ?? null) as LoadcellCalibration | null;
  const running = c && ["WaitTara", "WaitInsertWeight", "WaitStableReference"].includes(c.state);
  // One started at the grinder's own screen is followed here too; one stopped here is not, until the grinder says so.
  const held = useSignal(false);
  // After a start, an end shown only once the grinder has said it runs: until then its state is the last run's.
  const seen = useSignal(false);
  useEffect(() => {
    if (running) seen.value = true;
    if (!running) held.value = false;
    else if (at.peek() === "rest" && !held.peek()) at.value = "running";
  }, [c?.state]);
  // Left while it runs: stopped, as the panel's screen stops it however it is left.
  useEffect(
    () => () => {
      if (at.peek() === "running") void change("loadcell_calibration", { action: "stop" });
    },
    [],
  );

  const start = async () => {
    refused.value = "";
    const a = await change("loadcell_calibration", { action: "start" });
    if (a.ok) {
      seen.value = Boolean(running);
      at.value = "running";
    }
    else refused.value = sentence(a.message === "busy" ? "the grinder is busy: grinding, or its discs move" : a.message);
  };
  const stop = async () => {
    held.value = Boolean(running);
    at.value = "rest";
    refused.value = "";
    await change("loadcell_calibration", { action: "stop" });
  };

  if (at.value === "rest")
    return (
      <Row label="Calibrate" hint={disabled ? "The load cell is disabled. Enable it to calibrate." : `With the ${+(reference_mg / 1000).toFixed(1)} g reference weight`}>
        <button type="button" class={`${button} border border-ink`} disabled={locked() || disabled || grinding()} onClick={() => (at.value = "ready")}>
          Calibrate
        </button>
      </Row>
    );

  const adapter = on("System.Gbw3PointCalibrationEnabled");
  const shown = at.value === "ready" ? null : c;
  const end = !seen.value ? null : shown?.state === "Done" ? "done" : shown?.state === "Failed" ? "failed" : null;
  const step = !shown ? 0 : shown.state === "WaitInsertWeight" ? 2 : shown.state === "WaitStableReference" ? 3 : end ? 4 : 1;
  const g = +((shown?.reference_mg || reference_mg) / 1000).toFixed(1);
  const line = !shown
    ? adapter
      ? "Take the portafilter off the holder and mount the calibration adapter."
      : "Take the portafilter off the holder."
    : end === "done"
      ? "Calibration complete"
      : end === "failed"
        ? `Calibration failed: ${words(shown.failed || "Unknown").toLowerCase()}`
        : step === 1
          ? "Taring. Keep the holder empty and still."
          : step === 2
            ? `Place the reference weight: ${g} g`
            : "Weighing. Keep it still.";
  const timeout_s = step === 1 ? 200 : 20;

  return (
    <div class="py-1.5" aria-live="polite">
      <div class="flex min-h-11 items-center justify-between gap-4">
        <p>Calibrate</p>
        {shown && !end && <p class="text-small text-ink-2 tabular-nums">{`${shown.phase_s} of ${timeout_s} s, ${shown.stable_percent} % steady`}</p>}
      </div>
      <p class={`mt-2 font-figure text-title ${end === "done" ? "text-green" : end === "failed" ? "text-red" : ""}`}>{line}</p>
      <ol class="mt-4 grid grid-cols-4 gap-2">
        {steps.map((name, i) => (
          <li key={name}>
            <span class={`text-small ${i === step ? "text-ink" : "text-ink-2"}`}>{name}</span>
            <div class="mt-1 h-1 bg-bar-ground">
              <div class={`h-full ${i < step || end === "done" ? "bg-ink" : i === step && !end ? "bg-mint" : ""}`} style={{ width: i < step || end === "done" || (i === step && !end) ? "100%" : "0%" }} />
            </div>
          </li>
        ))}
      </ol>
      {refused.value && <p class="mt-3 text-red">{refused.value}</p>}
      <div class="mt-4 flex flex-wrap gap-3">
        {!shown && (
          <button type="button" class={`${button} bg-ink text-ground`} disabled={locked() || grinding()} onClick={() => void start()}>
            Start calibration
          </button>
        )}
        {end === "failed" && (
          <button type="button" class={`${button} bg-ink text-ground`} disabled={locked() || grinding()} onClick={() => void start()}>
            Retry
          </button>
        )}
        <button type="button" class={`${button} border border-ink`} onClick={() => void stop()}>
          {end === "done" ? "Close" : "Cancel"}
        </button>
      </div>
    </div>
  );
}

// ---- the disc distance ----

function DiscDistance() {
  const s = state.value;
  const dc = (s?.disc_calibration ?? null) as DiscCalibration | null;
  const lower = typeof s?.lower_limit_um === "number" ? s.lower_limit_um : null;

  return (
    <Section title="Disc distance">
      <Row label="Distance now">
        <p class="font-figure text-title tabular-nums">{!s ? "" : s.distance_known ? `${one(s.distance_um)} µm` : <span class="text-red">Not known</span>}</p>
      </Row>
      <div class="py-1.5">
        <div class="flex min-h-11 flex-wrap items-center justify-between gap-x-6 gap-y-2">
          <div class="min-w-0">
            <p>Calibrate disc distance</p>
            <p class="text-small text-ink-2">
              Made at the grinder: Menu, Service, Calibrate Disc Distance. It runs the motor while the top button is held and the knob closes the discs until they touch.
            </p>
          </div>
        </div>
        {dc?.open && <p class="mt-2 text-orange">A disc calibration is open on the grinder's screen{dc.rotate_counter ? `, ${dc.rotate_counter} steps taken` : ""}.</p>}
      </div>
      <Row label="DD lower limit" hint="The closest a recipe or a move may take the discs, 5 to 99 µm" status="Grinding.Agsa.LimitLower1um">
        <Quantity
          label="DD lower limit"
          value={lower}
          least={5}
          most={99}
          decimals={0}
          unit="µm"
          status="Grinding.Agsa.LimitLower1um"
          commit={(n) => void save("Grinding.Agsa.LimitLower1um", n)}
        />
      </Row>
    </Section>
  );
}

// ---- the resets ----

function Resets() {
  const usage = counters.value?.counters.discUsageTime100ms ?? null;
  return (
    <Section title="Reset">
      <Confirm
        title="Reset disc usage"
        what={`Back to 0 h, for new discs${usage ? `. Now ${one(usage / 36000)} h` : ""}`}
        warning="Reset the discs' usage to 0 h? Do it only when new discs are fitted."
        label="Reset"
        last="Reset it"
        done="Reset of disc usage counter was done!"
        disabled={locked()}
        act={async () => {
          const a = await change("disc_usage_reset");
          await loadCounters();
          return a;
        }}
      />
      <Confirm
        title="Factory reset"
        what="The grinder's settings, recipes and portafilters as it came, its logs emptied"
        warning="Every setting, recipe and portafilter goes, and every log. The six recipes the grinder came with return. The calibrations, the counters, the Wi-Fi and the password stay."
        label="Reset"
        last="Reset everything"
        done="Factory reset done!"
        disabled={locked() || grinding() || (state.value?.moving ?? false)}
        act={async () => {
          const a = await change("factory_reset");
          await loadSettings();
          await loadCounters();
          return a;
        }}
      />
    </Section>
  );
}
