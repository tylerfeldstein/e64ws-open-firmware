// The log page: what the grinder has ground and what has happened to it, newest first: the grind log (the panel's Shot
// log), the alert history, the service log, and the stock's statistics (its StatisticsManager: shots and kilograms
// today and since the reset, and each recipe's over a timeframe), all from the control program (../../../control/
// records.cpp, control.hpp). The panel has them in Menu, Info and Alerts; here they are on one page.
//
// PICTURE  the grind log: one dense row a grind, its weight, time and disc distance in columns of their own
// FIGURES  shots today and total; kg today and total; per grind g, s, µm; per recipe count, average s and g, its µm
// LAYOUT   390: the four totals two by two, then the grinds, two lines each, then recipes, alerts, service log
//          720: the totals in one row; the grinds one line each, in columns under their names
//          1280: the totals across; the grinds on the left, recipes, alerts and the service log on the right
// STATES   loading: the totals standing, empty, the lists with no rows; empty: what goes there and what makes it;
//          link down: one line under the header (app.tsx), all dimmed; a grind that failed: "Failed" in red;
//          a new grind or alert: the lists read again as it ends
// WORDS    "Grinds", "Recipes", "Alert history", "Service log"; "Show the last 200"; "Reset statistics" then "Reset
//          them"; "No grinds yet. Each grind of a recipe is written here as it ends."
import { signal, useSignal } from "@preact/signals";
import type { ComponentChildren } from "preact";
import { useEffect } from "preact/hooks";
import { change, link, read, state } from "./api";
import { date, grams, parseTime, seconds, when, words } from "./log/format";
import { loadRecipeNames, nameOf } from "./recipe";
import { Confirm } from "./service/confirm";

// ---- what the grinder answers, as this page reads it ----

// {"get":"grinds"} and {"get":"shot_log"}: grind_log's rows, newest first (Database::grind_log).
interface Grind {
  grind_id: number;
  time: string;
  recipe_index: number | null;
  ddd: number;  // tenths of a µm
  duration_ms: number;
  weight_mg: number;
  successful: number;
  trigger: number;
}

// {"get":"service_log"}: event_log's rows, newest first; details a JSON object as text, or empty.
interface LogEvent {
  id: number;
  name: string | null;
  type: number;
  time: string;
  details: string | null;
}

// {"get":"alert_history"}: every alert raised, grouped by its type (Alerts::history).
interface AlertGroup {
  type: string;
  skipped: boolean;
  alerts: { type: string; uuid: string; time: string }[];
}

interface Totals {
  count: number;
  duration_ms: number;
  weight_mg: number;
}
interface RecipeStatistic {
  recipe_data_id: number;
  mode: string | null;
  icon: string | null;
  dd_um: number;
  amount: number;
  count: number;
  duration_avg_ms: number;
  weight_avg_mg: number;
}
// {"get":"statistics","timeframe":T}: 0 since the reset, 1 today, 2 this week, 3 this month.
interface Statistics {
  today: Totals;
  total: Totals;
  reset: string | null;
  timeframe: number;
  from: string;
  recipes: RecipeStatistic[];
}

// ---- read at the opening, as each grind ends and as the alerts change ----

const few = 50;
const grinds = signal<Grind[] | null>(null);
const all = signal(false);
const events = signal<LogEvent[] | null>(null);
const groups = signal<AlertGroup[] | null>(null);
const statistics = signal<Statistics | null>(null);
const timeframe = signal(0);

async function loadGrinds() {
  const a = all.value ? await read<{ grinds: Grind[] }>("shot_log") : await read<{ grinds: Grind[] }>("grinds", { n: few });
  if (a) grinds.value = a.grinds;
}
async function loadStatistics() {
  const a = await read<Statistics>("statistics", { timeframe: timeframe.value });
  if (a) statistics.value = a;
}
async function loadAll() {
  await Promise.all([
    loadGrinds(),
    loadStatistics(),
    loadRecipeNames(),
    read<{ events: LogEvent[] }>("service_log").then((a) => a && (events.value = a.events)),
    read<{ groups: AlertGroup[] }>("alert_history").then((a) => a && (groups.value = a.groups)),
  ]);
}

export function Log() {
  const s = state.value;
  // A grind's end and a new alert are what change the logs.
  const moment = `${link.value}|${s?.grinding ?? ""}|${(s?.alerts ?? []).map((a) => a.uuid ?? a.type).join()}`;
  useEffect(() => {
    if (link.value === "open" && !s?.grinding) void loadAll();
  }, [moment]);

  const dim = link.value !== "open" && grinds.value ? "opacity-50" : "";
  return (
    <div class={dim}>
      <h1 class="sr-only">Log</h1>
      <Totals st={statistics.value} />
      <div class="grid gap-x-12 lg:grid-cols-[minmax(0,7fr)_minmax(0,5fr)]">
        <Grinds />
        <div>
          <Recipes />
          <Alerts />
          <Services />
        </div>
      </div>
    </div>
  );
}

// ---- the parts ----

function Section({ title, aside, children }: { title: string; aside?: ComponentChildren; children: ComponentChildren }) {
  return (
    <section class="border-t border-rule pt-3 pb-6">
      <h2 class="flex min-h-7 items-baseline justify-between gap-4 text-ink-2">
        {title}
        {aside}
      </h2>
      <div class="mt-2">{children}</div>
    </section>
  );
}

// Ground coffee: grams to 1 kg, then kilograms, never padded with zeros.
const ground = (mg: number): [string, string] => (mg < 1e6 ? [String(+grams(mg)), "g"] : [String(+(mg / 1e6).toFixed(2)), "kg"]);

function Totals({ st }: { st: Statistics | null }) {
  const items: [string, string, string][] = [
    ["Shots today", st ? String(st.today.count) : "0", ""],
    ["Shots total", st ? String(st.total.count) : "0", ""],
    ["Ground today", ...(st ? ground(st.today.weight_mg) : (["0", "g"] as [string, string]))],
    ["Ground total", ...(st ? ground(st.total.weight_mg) : (["0", "g"] as [string, string]))],
  ];
  return (
    <section class="border-t border-rule pt-3 pb-6">
      <h2 class="flex flex-wrap items-baseline justify-between gap-x-4 text-ink-2">
        Statistics
        <span class="text-small">{st ? (st.reset ? `Since ${date(st.reset)}` : "Never reset") : ""}</span>
      </h2>
      <dl class="mt-2 grid grid-cols-2 gap-x-6 gap-y-4 sm:grid-cols-4">
        {items.map(([name, value, unit]) => (
          <div key={name}>
            <dt class="text-ink-2">{name}</dt>
            <dd class={`flex items-baseline gap-2 font-figure text-title tabular-nums ${st ? "" : "invisible"}`}>
              {value}
              {unit && <span class="text-body text-ink-2">{unit}</span>}
            </dd>
          </div>
        ))}
      </dl>
    </section>
  );
}

// The stock's grind triggers (grind_trigger_modes).
const triggers: Record<number, string> = { 1: "button", 2: "portafilter switch", 3: "portafilter" };

const columns = "sm:grid sm:grid-cols-[8.5rem_minmax(0,1fr)_4.5rem_4rem_5.5rem] sm:gap-x-4";

function Grinds() {
  const g = grinds.value;
  const loading = useSignal(false);
  const more = async () => {
    loading.value = true;
    all.value = true;
    await loadGrinds();
    loading.value = false;
  };
  return (
    <Section title="Grinds" aside={g && g.length > 0 && <span class="text-small">{g.length === 1 ? "1 grind" : `${g.length} newest`}</span>}>
      {!g ? (
        <p class="invisible min-h-16">0</p>
      ) : g.length === 0 ? (
        <p class="text-ink-2">No grinds yet. Each grind of a recipe is written here as it ends.</p>
      ) : (
        <>
          <div class={`hidden pb-1 text-small text-ink-2 ${columns}`} aria-hidden="true">
            <span>When</span>
            <span>Recipe</span>
            <span class="text-right">Weight</span>
            <span class="text-right">Time</span>
            <span class="text-right">Distance</span>
          </div>
          <ol>
            {g.map((r) => (
              <GrindRow key={r.grind_id} r={r} />
            ))}
          </ol>
          {!all.value && g.length >= few && (
            <button type="button" class="mt-3 h-11 border border-ink px-4 disabled:opacity-40" disabled={loading.value || link.value !== "open"} onClick={() => void more()}>
              Show the last 200
            </button>
          )}
        </>
      )}
    </Section>
  );
}

function GrindRow({ r }: { r: Grind }) {
  // A recipe's name as it is now: grind_log keeps the number alone.
  const what = r.recipe_index && r.recipe_index > 0 ? nameOf(r.recipe_index) : "By hand";
  const by = triggers[r.trigger];
  const failed = !r.successful;
  const um = `${(r.ddd / 10).toFixed(1)} µm`;
  return (
    <li class={`grid grid-cols-[minmax(0,1fr)_auto] gap-x-4 border-t border-rule py-1.5 tabular-nums ${columns}`}>
      <time class="col-start-1 row-start-2 text-small text-ink-2 sm:col-auto sm:row-auto sm:text-body" dateTime={parseTime(r.time)?.toISOString()}>
        {when(r.time)}
      </time>
      <span class="col-start-1 row-start-1 min-w-0 truncate sm:col-auto sm:row-auto">
        {what}
        {by && <span class="text-ink-2">, {by}</span>}
        {failed && <span class="text-red">, failed</span>}
      </span>
      <span class="col-start-2 row-start-1 text-right sm:col-auto sm:row-auto">
        <span class="sm:hidden">{grams(r.weight_mg)} g, {seconds(r.duration_ms)} s</span>
        <span class="max-sm:hidden">{grams(r.weight_mg)} g</span>
      </span>
      <span class="text-right max-sm:hidden">{seconds(r.duration_ms)} s</span>
      <span class="col-start-2 row-start-2 text-right text-small text-ink-2 sm:col-auto sm:row-auto sm:text-body sm:text-ink">{um}</span>
    </li>
  );
}

// ---- the recipes' statistics ----

const frames = ["Since reset", "Today", "This week", "This month"];

function Recipes() {
  const st = statistics.value;
  const pick = async (t: number) => {
    timeframe.value = t;
    await loadStatistics();
  };
  const list = st?.recipes ?? [];
  return (
    <Section title="Recipes" aside={st && <span class="text-small">{st.from ? `Since ${date(st.from)}` : "All time"}</span>}>
      <div role="radiogroup" aria-label="Timeframe" class="flex flex-wrap">
        {frames.map((name, i) => {
          const chosen = (st?.timeframe ?? timeframe.value) === i;
          return (
            <button
              key={name}
              type="button"
              role="radio"
              aria-checked={chosen}
              disabled={link.value !== "open"}
              class={`relative h-11 border px-3 disabled:opacity-50 ${i > 0 ? "-ml-px" : ""} ${chosen ? "z-10 border-mint text-mint" : "border-rule text-ink-2 hover:text-ink"}`}
              onClick={() => !chosen && void pick(i)}
            >
              {name}
            </button>
          );
        })}
      </div>
      {st && st.timeframe !== timeframe.value && <p class="mt-2 text-small text-orange">The grinder gives no figures for {frames[timeframe.value].toLowerCase()}: shown {frames[st.timeframe].toLowerCase()}.</p>}
      {!st ? (
        <p class="invisible mt-3 min-h-12">0</p>
      ) : list.length === 0 ? (
        <p class="mt-3 text-ink-2">No grinds of a recipe in this time.</p>
      ) : (
        <ul class="mt-3">
          {list.map((r) => {
            const byWeight = r.mode === "ByWeight";
            const amount = r.mode === "ByWeight" ? `${grams(r.amount)} g` : r.mode === "ByTime" ? `${seconds(r.amount)} s` : "";
            return (
              <li key={r.recipe_data_id} class="border-t border-rule py-1.5 tabular-nums">
                <p class="flex items-baseline justify-between gap-4">
                  <span>
                    {r.icon ? words(r.icon) : "A recipe since removed"}
                    <span class="text-ink-2">
                      {r.mode && `, ${words(r.mode).toLowerCase()}`}
                      {amount && `, ${amount}`}, {r.dd_um} µm
                    </span>
                  </span>
                  <span>{r.count === 1 ? "1 shot" : `${r.count} shots`}</span>
                </p>
                <p class="text-small text-ink-2">
                  {byWeight ? `${grams(r.weight_avg_mg)} g in ${seconds(r.duration_avg_ms)} s on average` : `${seconds(r.duration_avg_ms)} s on average`}
                </p>
              </li>
            );
          })}
        </ul>
      )}
      <div class="mt-3 border-t border-rule">
        <Confirm
          title="Reset statistics"
          what="The totals and the recipes count again from now; no grind is deleted"
          warning="Reset the statistics? They count again from now."
          label="Reset"
          last="Reset them"
          done="Reset of statistics was done!"
          disabled={link.value !== "open"}
          act={async () => {
            const a = await change("statistics_reset");
            await loadStatistics();
            return a;
          }}
        />
      </div>
    </Section>
  );
}

// ---- the alert history ----

function Alerts() {
  const g = groups.value;
  // Each type by its latest, the latest first.
  const sorted = (g ?? [])
    .map((x) => ({ ...x, alerts: [...x.alerts].sort((a, b) => (parseTime(b.time)?.getTime() ?? 0) - (parseTime(a.time)?.getTime() ?? 0)) }))
    .sort((a, b) => (parseTime(b.alerts[0]?.time)?.getTime() ?? 0) - (parseTime(a.alerts[0]?.time)?.getTime() ?? 0));
  return (
    <Section title="Alert history">
      {!g ? (
        <p class="invisible min-h-16">0</p>
      ) : sorted.length === 0 ? (
        <p class="text-ink-2">No alert has been raised.</p>
      ) : (
        <ul>
          {sorted.map((x) => (
            <li key={x.type} class="border-t border-rule">
              <details class="group">
                <summary class="flex min-h-11 cursor-pointer list-none items-center justify-between gap-4 tabular-nums [&::-webkit-details-marker]:hidden">
                  <span class="min-w-0">
                    {words(x.type)}
                    <span class="text-ink-2">
                      , {x.alerts.length}
                      {x.skipped ? " or more" : ""} {x.alerts.length === 1 && !x.skipped ? "time" : "times"}
                    </span>
                  </span>
                  <span class="shrink-0 text-ink-2">{when(x.alerts[0]?.time)}</span>
                </summary>
                <ol class="pb-2 text-small text-ink-2 tabular-nums">
                  {x.alerts.map((a) => (
                    <li key={a.uuid}>{date(a.time)}</li>
                  ))}
                </ol>
              </details>
            </li>
          ))}
        </ul>
      )}
    </Section>
  );
}

// ---- the service log ----

// An event's details, as the stock's rows keep them (control.cpp, devices.cpp, records.cpp), in words.
function details(e: LogEvent): string {
  if (!e.details) return "";
  let d: Record<string, unknown>;
  try {
    d = JSON.parse(e.details) as Record<string, unknown>;
  } catch {
    return e.details;
  }
  const n = (k: string) => Number(d[k] ?? 0);
  switch (d["@type"]) {
    case "DiscUsageReset":
      return `Was ${(n("oldDiscUsage100ms") / 36000).toFixed(1)} h`;
    case "LoadcellCalibration":
      return n("customWeightUsed") ? `Custom weight, ${grams(n("customWeightMg"))} g` : "Reference weight";
    case "LoadcellEnable":
      return d.enabled ? "Enabled" : `Disabled${n("numOfConvertedRecipes") ? `, ${n("numOfConvertedRecipes")} recipes made by time` : ""}`;
    case "LoadcellGbwResolutionChange":
      return `${String(d.from)} to ${String(d.to)}`;
    case "AgsaLowerLimitSet":
      return `${n("fromAsIntUm")} to ${n("toAsIntUm")} µm`;
    default:
      return Object.entries(d)
        .filter(([k]) => k !== "@type")
        .map(([k, x]) => `${words(k).toLowerCase()} ${String(x)}`)
        .join(", ");
  }
}

// The stock's names where words alone do not say it.
const eventNames: Record<string, string> = {
  GrinderStartUp: "Grinder started",
  AgsaCalibration: "Disc distance calibrated",
  AgsaLowerLimitSet: "DD lower limit set",
  LoadcellCalibration: "Load cell calibrated",
  LoadcellEnable: "Load cell",
  LoadcellGbwResolutionChange: "GbW resolution",
};

function Services() {
  const list = events.value;
  const shown = useSignal(30);
  return (
    <Section title="Service log" aside={list && list.length > 0 && <span class="text-small">{list.length === 1 ? "1 event" : `${list.length} events`}</span>}>
      {!list ? (
        <p class="invisible">0</p>
      ) : list.length === 0 ? (
        <p class="text-ink-2">Empty. Calibrations, resets and changes of the service settings are written here.</p>
      ) : (
        <>
          <ol>
            {list.slice(0, shown.value).map((e) => {
              const name = e.name ? (eventNames[e.name] ?? words(e.name)) : `Event ${e.type}`;
              const more = details(e);
              return (
                <li key={e.id} class="grid grid-cols-[minmax(0,1fr)_auto] gap-x-4 border-t border-rule py-1.5 tabular-nums">
                  <span class="min-w-0">
                    {name}
                    {more && <span class="text-ink-2">, {more}</span>}
                  </span>
                  <time class="text-ink-2" dateTime={parseTime(e.time)?.toISOString()}>
                    {when(e.time)}
                  </time>
                </li>
              );
            })}
          </ol>
          {list.length > shown.value && (
            <button type="button" class="mt-3 h-11 border border-ink px-4" onClick={() => (shown.value = list.length)}>
              Show all {list.length}
            </button>
          )}
        </>
      )}
    </Section>
  );
}
