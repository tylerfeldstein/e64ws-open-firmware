// The settings page: the panel's Settings menu as the Owner sees it, every section and row in the panel's order
// (../../../screen/settings.cpp, its head), each row's range the control program's (../../../control/settings.cpp) and its
// change {"do":"setting","key":K,"value":V}, saved as it is made, a refusal in the grinder's words beside its row.
//
// PICTURE  the menu itself: each section's name in a column of its own, its rows beside it, the name at the left and
//          the value at the right where a hand reaches it. Grind by Sync is a page of its own (grind-by-sync.tsx),
//          and takes this page's rows from here
// FIGURES  min (standby after); the grinder's date and time, ticking
// LAYOUT   390: the section's name above its rows, a control that does not fit beside its name wrapping under it;
//          720: the same, wider; 1280: the names in a 14 rem column, the rows beside them, 960 px in all
// STATES   loading: the rows standing, their values empty; the link down: one line under the header (app.tsx), the
//          values dimmed and nothing to change; a change refused: the grinder's reason in red under its row; saved:
//          "Saved" under it for a moment; no time zones known: the zone typed by name
// WORDS    the panel's own names in sentence case; "Saved"; "Use this device's time"
import { signal, useSignal } from "@preact/signals";
import type { ComponentChildren } from "preact";
import { useEffect, useRef } from "preact/hooks";
import { change, link, read, setSetting } from "./api";
import { Figure } from "./ui/figure";

// ---- what the grinder answers, as this page reads it ----

interface Clock {
  local: string;  // YYYY-MM-DDTHH:MM:SS in the grinder's zone
  zone: string;
  synchronized: boolean;
}

// ---- the settings, read once at the page's opening and again after each change ----

export const values = signal<Record<string, string> | null>(null);
const said = signal<Record<string, { ok: boolean; text: string }>>({});
const clockNow = signal<Clock | null>(null);
const zones = signal<string[] | null>(null);

export async function loadSettings() {
  const a = await read<{ settings: Record<string, string> }>("settings");
  if (a) values.value = a.settings;
}
async function loadClock() {
  clockNow.value = await read<Clock>("clock");
}

function tell(key: string, ok: boolean, text: string) {
  said.value = { ...said.value, [key]: { ok, text } };
  if (ok)
    setTimeout(() => {
      if (said.value[key]?.text === text && said.value[key]?.ok) {
        const { [key]: _gone, ...rest } = said.value;
        said.value = rest;
      }
    }, 2500);
}

// A setting changed: shown at once, sent, and read back; a refusal puts the stored value back.
export async function save(key: string, value: string | number | boolean) {
  if (values.value) values.value = { ...values.value, [key]: String(value) };
  const answer = await setSetting(key, value).catch(() => ({ ok: false, message: "The grinder did not answer" }));
  tell(key, answer.ok, answer.ok ? "Saved" : answer.message);
  await loadSettings();
  if (key === "timezoneId" || key === "System.UseAmPm") await loadClock();
}

export const v = (key: string) => values.value?.[key] ?? "";
export const on = (key: string) => v(key) === "true";

// ---- the rows' parts ----

const field = "h-11 border border-ink-2 bg-ground px-3 text-body text-ink focus-visible:border-ink";

export function Section({ title, children }: { title: string; children: ComponentChildren }) {
  return (
    <section class="grid gap-x-8 border-t border-rule pt-3 pb-5 lg:grid-cols-[14rem_minmax(0,1fr)]">
      <h2 class="py-2 font-figure text-title lg:py-3">{title}</h2>
      <div>{children}</div>
    </section>
  );
}

// One row: its name (and a line under it when the name alone does not say it), its control at the right, wrapping
// under the name when both do not fit; what became of its last change under it.
// A wide row's control, once it wraps under its name on a phone, takes the full width from the name's edge.
export function Row({ label, hint, status, wide = false, children }: { label: string; hint?: ComponentChildren; status?: string; wide?: boolean; children: ComponentChildren }) {
  const s = status ? said.value[status] : undefined;
  return (
    <div class="py-1.5">
      <div class="flex min-h-11 flex-wrap items-center justify-between gap-x-6 gap-y-2">
        <div class="min-w-0 flex-1 basis-40">
          <p>{label}</p>
          {hint && <p class="text-small text-ink-2">{hint}</p>}
        </div>
        <div class={`ml-auto flex max-w-full flex-wrap items-center justify-end gap-3 ${wide ? "max-sm:w-full max-sm:[&>*]:flex-1 max-sm:[&_input]:w-full max-sm:[&_select]:w-full max-sm:[&_[role=radio]]:flex-1" : ""} ${values.value ? "" : "invisible"}`}>{children}</div>
      </div>
      {s && (
        <p class={`text-small ${s.ok ? "text-ink-2" : "text-red"}`} role={s.ok ? "status" : "alert"}>
          {s.text}
        </p>
      )}
    </div>
  );
}

const locked = () => link.value !== "open" || !values.value;

// On or off, as the panel's SettingToggle.
export function Switch({ label, checked, onChange }: { label: string; checked: boolean; onChange: (on: boolean) => void }) {
  return (
    <button
      type="button"
      role="switch"
      aria-checked={checked}
      aria-label={label}
      disabled={locked()}
      class="-my-1 grid h-11 place-items-center"
      onClick={() => onChange(!checked)}
    >
      <span class={`flex h-6 w-11 items-center border p-0.5 ${checked ? "justify-end border-mint bg-mint" : "justify-start border-ink-2"}`}>
        <span class={`size-4 ${checked ? "bg-ground" : "bg-ink-2"}`} />
      </span>
    </button>
  );
}

// One of a few, as the panel's choice pop-ups: each a button, the one in force in the selection's mint.
export function Choice<T extends string | number>({ label, options, value, onChange }: { label: string; options: { value: T; name: string }[]; value: T | null; onChange: (v: T) => void }) {
  return (
    <div role="radiogroup" aria-label={label} class="flex flex-wrap">
      {options.map((o, i) => {
        const chosen = o.value === value;
        return (
          <button
            key={String(o.value)}
            type="button"
            role="radio"
            aria-checked={chosen}
            disabled={locked()}
            class={`relative h-11 min-w-11 border px-3 tabular-nums ${i > 0 ? "-ml-px" : ""} ${chosen ? "z-10 border-mint text-mint" : "border-rule text-ink-2 hover:text-ink"}`}
            onClick={() => !chosen && onChange(o.value)}
          >
            {o.name}
          </button>
        );
      })}
    </div>
  );
}

// A field whose value is saved when it is left or Enter is pressed; Escape puts the stored one back.
function Field({
  label,
  value,
  commit,
  type = "text",
  unit,
  width = "w-24",
  inputMode,
  maxLength,
}: {
  label: string;
  value: string;
  commit: (text: string) => void;
  type?: "text" | "date" | "time";
  unit?: string;
  width?: string;
  inputMode?: "decimal" | "numeric" | "text";
  maxLength?: number;
}) {
  const draft = useSignal<string | null>(null);
  const done = () => {
    const d = draft.value;
    draft.value = null;
    if (d !== null && d !== value) commit(d);
  };
  return (
    <label class="flex items-center gap-2">
      <input
        type={type as "text"}
        aria-label={label}
        inputMode={inputMode}
        maxLength={maxLength}
        disabled={locked()}
        class={`${field} ${width} ${type === "text" && !unit ? "" : "text-right tabular-nums"}`}
        value={draft.value ?? value}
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
      {unit && <span class="text-ink-2">{unit}</span>}
    </label>
  );
}

// A whole or tenths number in its range, as the panel's quantity editors take it; outside it, said under its row.
export function Quantity({ label, keyName, least, most, tenths = false, unit }: { label: string; keyName: string; least: number; most: number; tenths?: boolean; unit: string }) {
  const stored = Number(v(keyName));
  // Tenths without a zero to pad them: "1", "1.5".
  const shown = values.value ? (tenths ? String(stored / 10) : String(stored)) : "";
  const text = (n: number) => (tenths ? (n / 10).toFixed(1) : String(n));
  return (
    <Field
      label={label}
      value={shown}
      unit={unit}
      inputMode={tenths ? "decimal" : "numeric"}
      commit={(t) => {
        const x = Number(t.replace(",", "."));
        const n = tenths ? Math.round(x * 10) : x;
        if (t.trim() === "" || !Number.isFinite(x) || !Number.isInteger(n) || n < least || n > most)
          tell(keyName, false, `${label} takes ${text(least)} to ${text(most)} ${unit}${tenths ? ", to a tenth" : ", whole"}.`);
        else void save(keyName, n);
      }}
    />
  );
}

// ---- the light's colour, previewed on the nozzle light while it is chosen, as the panel's colour dialog does ----

let previewing = false;
let pending: string | null = null;
let sending = false;
async function preview(colour: string) {
  if (!previewing) {
    previewing = true;
    await change("light", { action: "adjust_start" });
  }
  pending = colour;
  if (sending) return;
  sending = true;
  while (pending !== null && previewing) {
    const c = pending;
    pending = null;
    await change("light", { action: "adjust_color", color: c });
  }
  sending = false;
}
function stopPreview() {
  if (!previewing) return;
  previewing = false;
  pending = null;
  void change("light", { action: "adjust_stop" });
}

function Colour({ label, keyName }: { label: string; keyName: string }) {
  const draft = useSignal<string | null>(null);
  useEffect(() => stopPreview, []);
  const stored = /^#[0-9a-f]{6}$/i.test(v(keyName)) ? v(keyName).toLowerCase() : "#7f7f7f";
  const shown = draft.value ?? stored;
  return (
    <label class="flex items-center gap-3">
            <input
        type="color"
        aria-label={label}
        disabled={locked()}
        class="h-11 w-16 cursor-pointer border border-ink-2 bg-ground p-1"
        value={shown}
        onClick={() => void preview(shown)}
        onInput={(e) => {
          draft.value = (e.target as HTMLInputElement).value;
          void preview(draft.value);
        }}
        onChange={(e) => {
          const c = (e.target as HTMLInputElement).value.toLowerCase();
          draft.value = null;
          stopPreview();
          if (c !== stored) void save(keyName, c);
        }}
        onBlur={() => {
          draft.value = null;
          stopPreview();
        }}
      />
    </label>
  );
}

// ---- the page ----

export function Settings() {
  // Read at the opening, and again each time the grinder answers after it did not.
  useEffect(() => {
    if (link.value === "open") {
      void loadSettings();
      void loadClock();
      if (!zones.value) void read<{ ids: string[] }>("time_zones").then((a) => (zones.value = a?.ids ?? []));
    }
  }, [link.value]);

  const dim = link.value !== "open" && values.value ? "opacity-50" : "";
  return (
    <div class={`max-w-240 ${dim}`}>
      <h1 class="sr-only">Settings</h1>
      <General />
      <Section title="Grinding settings">
        <Row label="Adjust grind time if DD is adjusted" hint="A recipe by time grinds for longer or shorter as its disc distance is moved" status="Grinding.AdjustTimeForCustomDd">
          <Switch label="Adjust grind time if DD is adjusted" checked={on("Grinding.AdjustTimeForCustomDd")} onChange={(x) => void save("Grinding.AdjustTimeForCustomDd", x)} />
        </Row>
      </Section>
      <Customization />
      <Section title="AGSA motor settings">
        <Row label="Auto adjust to recipe DD" hint="The discs move to a recipe's distance when it is chosen" status="Agsa.AgsaUponRecipeChange">
          <Switch label="Auto adjust to recipe DD" checked={on("Agsa.AgsaUponRecipeChange")} onChange={(x) => void save("Agsa.AgsaUponRecipeChange", x)} />
        </Row>
        <Row label="Show recipe DD" status="Agsa.ShowRecipeDdEnabled">
          <Switch label="Show recipe DD" checked={on("Agsa.ShowRecipeDdEnabled")} onChange={(x) => void save("Agsa.ShowRecipeDdEnabled", x)} />
        </Row>
      </Section>
    </div>
  );
}

// ---- General settings ----

const two = (n: number) => String(n).padStart(2, "0");

// The grinder's clock, ticking here from its last reading.
function useGrinderTime(c: Clock | null): Date | null {
  const tick = useSignal(0);
  const read_at = useRef({ local: "", at: 0 });
  useEffect(() => {
    const t = setInterval(() => tick.value++, 1000);
    return () => clearInterval(t);
  }, []);
  if (!c) return null;
  if (read_at.current.local !== c.local) read_at.current = { local: c.local, at: Date.now() };
  void tick.value;
  const base = Date.parse(`${c.local}Z`);
  return Number.isNaN(base) ? null : new Date(base + Date.now() - read_at.current.at);
}

async function setClock(datetime: string, key: string) {
  const answer = await change("clock", { datetime }).catch(() => ({ ok: false, message: "The grinder did not answer" }));
  tell(key, answer.ok, answer.ok ? "Set" : answer.message);
  await loadClock();
}

// This device's time now, in the grinder's zone, as YYYY-MM-DDTHH:MM; null when this browser does not know the zone.
function hereIn(zone: string): string | null {
  try {
    const parts = Object.fromEntries(
      new Intl.DateTimeFormat("en-GB", { timeZone: zone, year: "numeric", month: "2-digit", day: "2-digit", hour: "2-digit", minute: "2-digit", hourCycle: "h23" })
        .formatToParts(new Date())
        .map((p) => [p.type, p.value]),
    );
    return `${parts.year}-${parts.month}-${parts.day}T${parts.hour}:${parts.minute}`;
  } catch {
    return null;
  }
}

function General() {
  const c = clockNow.value;
  const t = useGrinderTime(c);
  const amPm = on("System.UseAmPm");
  const date = t ? `${t.getUTCFullYear()}-${two(t.getUTCMonth() + 1)}-${two(t.getUTCDate())}` : "";
  const time = t ? `${two(t.getUTCHours())}:${two(t.getUTCMinutes())}` : "";
  const shownTime = !t ? "" : amPm ? `${two(t.getUTCHours() % 12 || 12)}:${two(t.getUTCMinutes())}:${two(t.getUTCSeconds())} ${t.getUTCHours() < 12 ? "AM" : "PM"}` : `${time}:${two(t.getUTCSeconds())}`;
  const zone = v("timezoneId") || c?.zone || "";
  const known = zones.value && zones.value.length > 1 ? zones.value : null;
  return (
    <Section title="General settings">
      <Row wide label="Welcome name" hint="Shown as the grinder starts" status="System.WelcomeName">
        <Field label="Welcome name" value={v("System.WelcomeName")} width="w-56 max-w-full" maxLength={255} commit={(x) => void save("System.WelcomeName", x)} />
      </Row>
      <Row label="Date" hint={c?.synchronized ? "Kept by the network's time" : undefined} status="clock-date">
        <Field label="Date" type="date" width="w-40" value={date} commit={(d) => /^\d{4}-\d\d-\d\d$/.test(d) && void setClock(`${d}T${time}`, "clock-date")} />
      </Row>
      <Row label="Time display format" status="System.UseAmPm">
        <Choice
          label="Time display format"
          options={[
            { value: "24", name: "24 H" },
            { value: "12", name: "12 H" },
          ]}
          value={values.value ? (amPm ? "12" : "24") : null}
          onChange={(x) => void save("System.UseAmPm", x === "12")}
        />
      </Row>
      <Row wide label="Time" hint={shownTime ? <Figure value={shownTime} /> : undefined} status="clock-time">
        <Field label="Time" type="time" width="w-36" value={time} commit={(x) => /^\d\d:\d\d$/.test(x) && void setClock(`${date}T${x}`, "clock-time")} />
        <button
          type="button"
          class="h-11 border border-ink px-3"
          disabled={locked() || !zone}
          onClick={() => {
            const here = hereIn(zone);
            if (here) void setClock(here, "clock-time");
            else tell("clock-time", false, `This browser does not know the zone ${zone}.`);
          }}
        >
          Use this device's time
        </button>
      </Row>
      <Row wide label="Timezone" status="timezoneId">
        {known ? (
          <select class={`${field} w-64 max-w-full`} aria-label="Timezone" disabled={locked()} value={zone} onChange={(e) => void save("timezoneId", (e.target as HTMLSelectElement).value)}>
            {!known.includes(zone) && <option value={zone}>{zone}</option>}
            <option value="UTC">UTC</option>
            {[...new Set(known.filter((z) => z.includes("/")).map((z) => z.slice(0, z.indexOf("/"))))].map((group) => (
              <optgroup key={group} label={group}>
                {known
                  .filter((z) => z.startsWith(`${group}/`))
                  .map((z) => (
                    <option key={z} value={z}>
                      {z.slice(group.length + 1).replaceAll("_", " ")}
                    </option>
                  ))}
              </optgroup>
            ))}
          </select>
        ) : (
          <Field label="Timezone, by its name, such as Europe/Zurich" value={zone} width="w-56 max-w-full" commit={(x) => void save("timezoneId", x.trim())} />
        )}
      </Row>
    </Section>
  );
}

// ---- Customization, with the panel's Standby Mode screen ----

// Display Brightness: Low, Medium, High as the backlight's 5, 6, 7; 5 or below reads Low, 6 Medium, else High.
const brightness = [
  { value: 5, name: "Low" },
  { value: 6, name: "Medium" },
  { value: 7, name: "High" },
];
// Standby After's choices, seconds shown in minutes (standbyActivationTimeUiStringList).
const standby = [180, 300, 600, 1200, 1800].map((s) => ({ value: s, name: `${s / 60} min` }));

function Customization() {
  const b = Number(v("System.Brightness.Backlight") || 7);
  const lighting = on("System.PermanentLedLightingEnabled");
  const fading = on("System.PermanentLedColorFadingEnabled");
  const s = Number(v("Standby.ActivationTimeSec") || 300);
  const nearest = standby.reduce((best, o) => (Math.abs(o.value - s) < Math.abs(best.value - s) ? o : best)).value;
  const led = v("Standby.LedEnabled") !== "false";
  return (
    <Section title="Customization">
      <Row wide label="Display brightness" status="System.Brightness.Backlight">
        <Choice label="Display brightness" options={brightness} value={values.value ? (b <= 5 ? 5 : b === 6 ? 6 : 7) : null} onChange={(x) => void save("System.Brightness.Backlight", x)} />
      </Row>
      <Row label="Permanent LED lighting" hint="The light under the spout, on while the grinder is idle" status="System.PermanentLedLightingEnabled">
        <Switch label="Permanent LED lighting" checked={lighting} onChange={(x) => void save("System.PermanentLedLightingEnabled", x)} />
      </Row>
      {lighting && (
        <Row label="Enable color fading" status="System.PermanentLedColorFadingEnabled">
          <Switch label="Enable color fading" checked={fading} onChange={(x) => void save("System.PermanentLedColorFadingEnabled", x)} />
        </Row>
      )}
      {lighting && !fading && (
        <Row label="Permanent LED color" hint="The light shows each color as it is chosen" status="System.PermanentLedColorRgb">
          <Colour label="Permanent LED color" keyName="System.PermanentLedColorRgb" />
        </Row>
      )}
      <p class="pt-4 pb-1 text-ink-2">Standby mode</p>
      <Row wide label="Standby after" status="Standby.ActivationTimeSec">
        <Choice label="Standby after" options={standby} value={values.value ? nearest : null} onChange={(x) => void save("Standby.ActivationTimeSec", x)} />
      </Row>
      <Row label="Standby LED" status="Standby.LedEnabled">
        <Switch label="Standby LED" checked={led} onChange={(x) => void save("Standby.LedEnabled", x)} />
      </Row>
      {led && (
        <Row label="Standby LED color" hint="The light shows each color as it is chosen" status="Standby.LedColorRgb">
          <Colour label="Standby LED color" keyName="Standby.LedColorRgb" />
        </Row>
      )}
    </Section>
  );
}
