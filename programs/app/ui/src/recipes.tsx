// The Recipes page: the panel's Edit Recipes and Portafilter Management, as the screen's ports of the stock QML make
// them (../../../screen/recipes.cpp, ../../../screen/portafilters.cpp), their rows, words, ranges and requests
// (../../../control/control.hpp). It never starts a grind.
//
// PICTURE  the open recipe's amount, drawn as large as the panel's value screen draws it, its unit beside it; the
//          recipes listed beside it as the panel's menu lists them, each by its amount, its icon and its name
// FIGURES  amount g or s; disc distance µm; brew weight g; a portafilter's weight and tolerance g; the scan's weight g
// LAYOUT   390: the recipes as rows, then the open recipe's rows, then the portafilters
//          720: the same, each row's name in a column of its own beside its control
//          1280: the recipes on the left, the open recipe on the right ending level with them; the portafilters under
//          both, full width
// STATES   loading: the rows standing, their figures empty; link down: everything dimmed and still, one line under the
//          header; a refusal: the grinder's own words in red under the row; the load cell disabled: by time only, no
//          portafilters; detection off: the portafilters kept, no scan; a scan: its rising weight, then the result
// WORDS    a recipe by its name, else "Recipe 1"; "Save name", "Name removed"; the icons by the stock's pictures and
//          names, "Single cup"; "Weight based", "Time based"; "Show recipe"; "Select on the grinder"; "Add portafilter",
//          "Put the portafilter on the scale", "PF scan failed", "Scan again", "Delete PF1?"; "Saved"
import type { ComponentChildren } from "preact";
import { useSignal, useSignalEffect, type Signal } from "@preact/signals";
import { useEffect, useRef } from "preact/hooks";
import { change, link, read, setSetting, state, type Answer } from "./api";
import { keepNames, nameMost, nameRefusal, recipeName, trimmed } from "./recipe";
import { Figure } from "./ui/figure";
import { RecipeIcon } from "./ui/recipe-icon";

// ---- What the control program answers ({"get":"recipes"}, {"get":"portafilters"}, {"get":"settings"}) ----

type Mode = "ByWeight" | "ByTime" | "Manually";

interface Recipe {
  recipe_index: number;
  active: number | boolean;
  mode: Mode;
  amount: number | null;          // mg by weight, ms by time
  brew_weight_mg: number | null;
  coarseness_um: number | null;
  type: string;                   // NgxSqliteTypes::RecipeType's name
  icon: string;                   // RecipeIcon's name
  name?: string;                  // ours, "" for none (./recipe.ts)
  brew_time_ms?: number | null;
  gbs?: boolean;                  // its Grind by Sync on, and the scale's (recipeHasStandardGbs)
  gbs_data?: string | null;       // {"gbsMode":1,"start_um":N,"algo":{...}}
}

interface Portafilter {
  portafilter_id: number;
  recipe_index: number | null;
  weight_mg: number;
  weight_tolerance_mg: number;
}

interface Scan {
  state: "Idle" | "Scanning" | "Succeeded" | "Failed";
  weight_mg: number;
}

type Said = { ok: boolean; text: string } | null;

// ---- The stock's ranges and names (screen/recipes.cpp, screen/portafilters.cpp, control/control.cpp) ----

// RecipeMetrics.weightRange and timeRange [firmware]: 5.0 to 30.0 g, 0.2 to 60.0 s, a tenth at a time.
const weightRange = { least: 5000, most: 30000 };
const timeRange = { least: 200, most: 60000 };
// Recipe::brewWeightRange [firmware]: 10 to 80 g, whole grams.
const brewRange = { least: 10000, most: 80000 };
// RecipeMetrics.ddRange [firmware]: 2 to 500 µm, narrowed to the stock's limits (the state's dd_limits_um).
const ddRange = { least: 2, most: 500 };
// RecipeMetrics.portafilterWeightToleranceRange [firmware]: 0.5 to 10.0 g.
const toleranceRange = { least: 500, most: 10000 };
// PortafilterManager: at most 6 (portafiltersExhausted) [firmware].
const mostPortafilters = 6;

// RecipeMetrics::recipeTypeName and Recipe::listOfAvailableTypes on the E64 WS's board (HSG, no grind by sync).
const typeNames: Record<string, string> = {
  SingleShot: "Single shot",
  DoubleShot: "Double shot",
  Custom: "Custom",
  Filter: "Filter",
  SingleLongShot: "Single long shot",
  DoubleLongShot: "Double long shot",
};
const typesOffered = ["SingleShot", "DoubleShot", "Custom"];
// With Grind by Sync, Recipe::listOfAvailableTypes(true) and listOfAvailableIcons(type, true) on the E64 WS's board:
// a single shot in its single cup, a double in its double cup (screen/recipes.cpp, available_types, available_icons).
const gbsTypes = ["SingleShot", "DoubleShot"];
const gbsIcon: Record<string, string> = { SingleShot: "SingleCup", DoubleShot: "DoubleCup" };
// RecipeMetrics.brewTimeRange: 15 to 50 s, a tenth at a time.
const brewTimeRange = { least: 15000, most: 50000 };

// Recipe::listOfAvailableIcons by type, without grind by sync [firmware].
const iconNames: Record<string, string> = {
  SingleCup: "Single cup",
  SinglePortafilter: "Single portafilter",
  DoubleCup: "Double cup",
  DoublePortafilter: "Double portafilter",
  BottomlessCup: "Bottomless cup",
};
const iconsOffered = (type: string): string[] =>
  type === "SingleShot" ? ["SingleCup", "SinglePortafilter"]
  : type === "SingleLongShot" ? ["SingleCup"]
  : type === "DoubleShot" ? ["DoubleCup", "DoublePortafilter"]
  : type === "DoubleLongShot" ? ["DoubleCup"]
  : ["BottomlessCup", "DoubleCup", "DoublePortafilter", "SingleCup", "SinglePortafilter"];

// RecipeMetrics::recipeModeName.
const modeNames: Record<Mode, string> = { ByWeight: "Weight based", ByTime: "Time based", Manually: "Manual based" };

const shown = (r: Recipe) => r.active === true || r.active === 1;
const tenth = (raw: number) => (raw / 1000).toFixed(1);
const amountUnit = (m: Mode) => (m === "ByWeight" ? "g" : "s");
const pfName = (i: number) => `PF${i + 1}`;
const capital = (s: string) => s.charAt(0).toUpperCase() + s.slice(1);
const bits = (mask: number) => [...Array(mostPortafilters).keys()].filter((i) => (mask >> i) & 1);
const said = (a: Answer, done: string): Said => ({ ok: a.ok, text: a.ok ? done : capital(a.message || "The grinder refused it") });

const button = "h-11 px-4 disabled:opacity-40";
const quiet = `${button} border border-ink`;
const field = "h-11 w-28 border border-ink-2 bg-ground px-3 text-body text-ink tabular-nums focus-visible:border-ink invalid:border-red";

export function Recipes() {
  const recipes = useSignal<Recipe[] | null>(null);
  const portafilters = useSignal<Portafilter[] | null>(null);
  const settings = useSignal<Record<string, string> | null>(null);
  const open = useSignal<number | null>(null);
  const failed = useSignal(false);

  const load = async () => {
    const [r, p, s] = await Promise.all([
      read<{ recipes: Recipe[] }>("recipes"),
      read<{ portafilters: Portafilter[] }>("portafilters"),
      read<{ settings: Record<string, string> }>("settings"),
    ]);
    failed.value = !r || !p || !s;
    if (r) {
      recipes.value = r.recipes;
      keepNames(r.recipes);
    }
    if (p) portafilters.value = p.portafilters;
    if (s) settings.value = s.settings;
  };

  // Read when the page opens, when the link comes back, and every 5 s while it is shown, so that a change made on the
  // panel shows here too.
  useSignalEffect(() => {
    if (link.value === "open") void load();
  });
  useEffect(() => {
    const timer = setInterval(() => {
      if (document.visibilityState === "visible" && link.value === "open") void load();
    }, 5000);
    return () => clearInterval(timer);
  }, []);

  const s = state.value;
  const live = link.value === "open";
  const list = recipes.value;
  // -1 is none: the portafilter detection.
  const selected = s?.selected_recipe != null && s.selected_recipe >= 0 ? s.selected_recipe : null;
  const current = list?.find((r) => r.recipe_index === open.value) ?? list?.find((r) => r.recipe_index === selected) ?? list?.[0] ?? null;
  const loadCell = settings.value ? settings.value["Grinding.LoadCell.Disabled"] !== "true" : true;
  const detection = settings.value?.["Grinding.Portafilter.DetectionEnabled"] === "true";

  return (
    <fieldset disabled={!live} class={`min-w-0 ${live ? "" : "opacity-50"}`}>
      <h1 class="sr-only">Recipes</h1>
      {failed.value && live && <p class="mb-4 text-red">The grinder did not give its recipes. Trying again.</p>}
      {/* From 1024 px the recipes and the portafilters on the left, the open recipe on the right beside both. */}
      <div class="grid gap-x-12 lg:grid-cols-[minmax(0,5fr)_minmax(0,7fr)] lg:grid-rows-[auto_1fr]">
        <RecipeList list={list} open={current?.recipe_index ?? null} selected={selected} detection={detection} portafilters={portafilters.value ?? []}
          onOpen={(n) => {
            open.value = n;
            if (!matchMedia("(min-width: 64rem)").matches) document.getElementById("recipe-open")?.scrollIntoView({ block: "start" });
          }}
        />
        <RecipeEditor
          r={current}
          all={list ?? []}
          loaded={list != null}
          portafilters={portafilters.value ?? []}
          selected={selected}
          loadCell={loadCell}
          scaleGbs={settings.value?.["Bookoo.GbsEnabled"] === "true"}
          detection={detection}
          reload={load}
        />
        <Portafilters list={portafilters.value} recipes={list ?? []} loadCell={loadCell} detection={detection} known={!!settings.value} reload={load} />
      </div>
    </fieldset>
  );
}

// ---- The recipes, as RecipeMenuScreen lists them: each by its amount, its icon, shown or hidden, its portafilters ----

function RecipeList(p: { list: Recipe[] | null; open: number | null; selected: number | null; detection: boolean; portafilters: Portafilter[]; onOpen: (n: number) => void }) {
  return (
    <section class="border-t border-rule pt-4">
      <h2 class="text-ink-2">Recipes</h2>
      <ul class="mt-2">
        {(p.list ?? [null, null, null]).map((r, i) => {
          if (!r) return <li key={i} class="h-[4.5rem] border-b border-rule last:border-b-0" />;
          const pfs = p.portafilters.flatMap((pf, k) => (pf.recipe_index === r.recipe_index ? [pfName(k)] : []));
          const isOpen = r.recipe_index === p.open;
          return (
            <li key={r.recipe_index} class="border-b border-rule last:border-b-0">
              <button
                type="button"
                aria-current={isOpen ? "true" : undefined}
                class={`grid min-h-[4.5rem] w-full grid-cols-[5.5rem_2.5rem_minmax(0,1fr)] items-center gap-x-3 border-l-2 py-2 pr-2 text-left ${isOpen ? "border-mint" : "border-transparent"}`}
                onClick={() => p.onOpen(r.recipe_index)}
              >
                <span class={`flex items-baseline justify-end gap-1 font-figure tabular-nums ${shown(r) ? "" : "text-ink-2"}`}>
                  {r.mode === "Manually" || r.amount == null ? (
                    <span class="text-title">Manual</span>
                  ) : (
                    <>
                      <Figure class="text-title" value={tenth(r.amount)} />
                      <span class="text-ink-2">{amountUnit(r.mode)}</span>
                    </>
                  )}
                </span>
                <RecipeIcon icon={r.icon} type={r.type} size={2.5} label={iconNames[r.icon] ?? r.icon} class={shown(r) ? "" : "opacity-50"} />
                <span class="min-w-0">
                  <span class="flex items-baseline justify-between gap-3">
                    <span class={`min-w-0 [overflow-wrap:anywhere] ${isOpen ? "font-bold" : ""}`}>{recipeName(r.recipe_index, r.name)}</span>
                    {r.recipe_index === p.selected && <span class="shrink-0 text-mint">Selected</span>}
                  </span>
                  <span class="block text-small text-ink-2">
                    {[r.name && trimmed(r.name) ? `Recipe ${r.recipe_index}` : "", typeNames[r.type] ?? r.type, shown(r) ? "" : "Hidden", pfs.join(", ")].filter(Boolean).join(", ")}
                  </span>
                </span>
              </button>
            </li>
          );
        })}
      </ul>
      {p.list && p.list.length === 0 && <p class="text-ink-2">The grinder holds no recipes. A factory reset in the service menu brings back the stock's.</p>}
      {/* Grinding.SelectedRecipeIndex -1: none, the carousel's "Portafilter Detection" entry, while detection is on. */}
      {p.list && p.list.length > 0 && p.detection && (
        <div class="flex min-h-11 flex-wrap items-center justify-between gap-x-4 border-t border-rule py-2">
          <span>
            Portafilter detection
            <span class="block text-small text-ink-2">The portafilter put on picks the recipe</span>
          </span>
          {p.selected == null ? (
            <span class="text-mint">Selected</span>
          ) : (
            <button type="button" class="h-11 underline underline-offset-4 disabled:no-underline disabled:opacity-40" disabled={state.value?.grinding} onClick={() => void change("select", { recipe: -1 })}>
              Select on the grinder
            </button>
          )}
        </div>
      )}
    </section>
  );
}

// ---- A recipe's rows, as RecipeSettingsScreen gives them ----

function RecipeEditor(p: {
  r: Recipe | null;
  all: Recipe[];
  loaded: boolean;
  portafilters: Portafilter[];
  selected: number | null;
  loadCell: boolean;
  scaleGbs: boolean;
  detection: boolean;
  reload: () => Promise<void>;
}) {
  const r = p.r;
  const note = useSignal<{ row: string; said: Said } | null>(null);
  const askTime = useSignal<number | null>(null);  // ddVolumePopup: the distance waiting for an answer
  const s = state.value;
  const n = r?.recipe_index ?? 0;
  useEffect(() => {
    note.value = null;
    askTime.value = null;
  }, [n]);

  const run = async (row: string, ask: () => Promise<Answer>, done = "Saved"): Promise<Answer> => {
    const a = await ask();
    const n2 = { row, said: a.ok && !done ? null : said(a, done) };
    note.value = n2;
    if (a.ok) setTimeout(() => note.value === n2 && (note.value = null), 3000);
    await p.reload();
    return a;
  };
  const set = (row: string, fieldName: string, value: unknown, extra: Record<string, unknown> = {}) =>
    run(row, () => change("recipe", { recipe: n, field: fieldName, value, ...extra }));
  const noteOf = (row: string) => (note.value?.row === row ? note.value.said : null);

  // The disc distance confirmed, as set_recipe_dd does it: the distance, then the discs told (changeRecipeDd).
  const setDd = async (um: number, adjust: boolean) => {
    askTime.value = null;
    return run("dd", async () => {
      const a = await change("recipe", { recipe: n, field: "coarseness", value: um, ...(adjust ? { adjust_time: true } : {}) });
      if (!a.ok) return a;
      return change("recipe_dd_changed", { recipe: n });
    });
  };

  if (!r) {
    return (
      <section id="recipe-open" class="mt-6 border-t border-rule pt-4 lg:col-start-2 lg:row-span-2 lg:row-start-1 lg:mt-0">
        <h2 class="text-ink-2">{p.loaded && p.all.length === 0 ? "No recipe" : <span class="invisible">Recipe</span>}</h2>
        <p class="mt-2 font-figure text-figure invisible">0</p>
      </section>
    );
  }

  const mode = r.mode;
  const limits = s?.dd_limits_um ?? [ddRange.least, ddRange.most];
  const ddLeast = Math.max(ddRange.least, limits[0]);
  const ddMost = Math.min(ddRange.most, limits[1]);
  const dd = r.coarseness_um ?? 0;
  const shownCount = p.all.filter(shown).length;
  const mask = p.portafilters.reduce((m, pf, i) => (pf.recipe_index === n ? m | (1 << i) : m), 0);
  const range = mode === "ByWeight" ? weightRange : timeRange;

  return (
    <section id="recipe-open" class="mt-6 scroll-mt-4 border-t border-rule pt-4 lg:col-start-2 lg:row-span-2 lg:row-start-1 lg:mt-0">
      <div class="flex flex-wrap items-baseline justify-between gap-x-4 gap-y-2">
        <h2 class="min-w-0 font-figure text-title [overflow-wrap:anywhere]">
          {recipeName(n, r.name)}
          {r.name && trimmed(r.name) && <span class="whitespace-nowrap text-ink-2">, recipe {n}</span>}
          {!shown(r) && <span class="text-ink-2">, hidden</span>}
        </h2>
        {n === p.selected ? (
          <span class="text-mint">Selected on the grinder</span>
        ) : (
          <button
            type="button"
            class="-my-3 h-11 underline underline-offset-4 disabled:no-underline disabled:opacity-40"
            disabled={!shown(r) || s?.grinding}
            onClick={() => void run("select", () => change("select", { recipe: n }), "")}
          >
            Select on the grinder
          </button>
        )}
      </div>
      <Said said={noteOf("select")} />

      {/* The amount large; beside it from 640 px, the distance and the brew weight it is ground for. */}
      <div class="mt-2 flex flex-wrap items-end justify-between gap-x-8 gap-y-2">
        <p class="flex items-baseline gap-3 font-figure tabular-nums">
          {mode === "Manually" || r.amount == null ? (
            <span class="text-figure">Manual</span>
          ) : (
            <>
              <Figure class="text-figure" value={tenth(r.amount)} />
              <span class="text-title text-ink-2">{amountUnit(mode)}</span>
            </>
          )}
        </p>
        <dl class="hidden gap-8 pb-2 sm:flex">
          <div>
            <dt class="text-small text-ink-2">Disc distance</dt>
            <dd class="flex items-baseline gap-1 font-figure tabular-nums">
              <Figure class="text-title" value={String(dd)} />
              <span class="text-ink-2">µm</span>
            </dd>
          </div>
          <div>
            <dt class="text-small text-ink-2">Brew weight</dt>
            <dd class="flex items-baseline gap-1 font-figure tabular-nums">
              <Figure class="text-title" value={r.brew_weight_mg != null ? (r.brew_weight_mg / 1000).toFixed(0) : ""} />
              <span class="text-ink-2">g</span>
            </dd>
          </div>
        </dl>
      </div>

      <div class="mt-4">
        <Row name="Name" said={noteOf("name")}>
          <NameField key={n} n={n} name={r.name ?? ""} onSave={(v) => run("name", () => change("recipe", { recipe: n, field: "name", value: v }), v ? "Saved" : "Name removed")} />
        </Row>

        <Row name="Mode" said={noteOf("mode")}>
          {r.gbs ? (
            <p>
              {modeNames[mode]}
              <span class="block text-small text-ink-2">{gbsLocked("the mode")}</span>
            </p>
          ) : p.loadCell ? (
            <Choice
              options={(["ByWeight", "ByTime"] as Mode[]).map((m) => [m, modeNames[m]])}
              value={mode}
              label="Mode"
              onPick={(m) => void set("mode", "mode", m)}
            />
          ) : (
            <p>
              {modeNames[mode]}
              <span class="block text-small text-ink-2">The load cell is disabled in the service menu, so every recipe is time based.</span>
            </p>
          )}
          {mode === "Manually" && <p class="mt-1 text-small text-ink-2">Manual based is not offered on this grinder. Choose weight or time.</p>}
        </Row>

        {mode !== "Manually" && (
          <Row name={mode === "ByWeight" ? "Weight" : "Time"} said={noteOf("amount")}>
            <Quantity
              key={`${n}-${mode}`}
              raw={r.amount ?? range.least}
              least={range.least}
              most={range.most}
              step={100}
              scale={1000}
              decimals={1}
              unit={amountUnit(mode)}
              label={mode === "ByWeight" ? "Weight" : "Time"}
              onSave={(v) => set("amount", "amount", v)}
            />
          </Row>
        )}

        <Row name="Type" said={noteOf("type")}>
          <Choice
            options={(r.gbs ? gbsTypes : typesOffered).map((t) => [t, typeNames[t]])}
            value={r.type}
            label="Type"
            onPick={(t) =>
              void run("type", async () => {
                const a = await change("recipe", { recipe: n, field: "type", value: t });
                // checkAndFixRecipeIcon: an icon the type does not offer becomes the first it offers, as the panel's
                // icon screen sets it when left without a choice.
                const offered = r.gbs ? [gbsIcon[t]] : iconsOffered(t);
                if (a.ok && !offered.includes(r.icon)) return change("recipe", { recipe: n, field: "icon", value: offered[0] });
                return a;
              })
            }
          />
        </Row>

        <Row name="Icon" said={noteOf("icon")}>
          {/* In Grind by Sync the dose has one icon only: shown, not offered. */}
          {r.gbs && gbsIcon[r.type] ? (
            <p class="flex items-center gap-3">
              <RecipeIcon icon={gbsIcon[r.type]} type={r.type} size={2} />
              <span>
                {iconNames[gbsIcon[r.type]] ?? gbsIcon[r.type]}
                <span class="block text-small text-ink-2">Grind by Sync's icon for this dose.</span>
              </span>
            </p>
          ) : (
            <IconPicker icons={iconsOffered(r.type)} type={r.type} value={r.icon} onPick={(i) => void set("icon", "icon", i)} />
          )}
        </Row>

        {p.loadCell && p.portafilters.length > 0 && (
          <Row name="Portafilters" said={noteOf("pf")}>
            <div class="flex flex-wrap gap-x-6">
              {p.portafilters.map((pf, i) => {
                const mine = pf.recipe_index === n;
                const free = pf.recipe_index == null || mine;
                return (
                  <label key={pf.portafilter_id} class={`flex h-11 items-center gap-2 ${free ? "cursor-pointer" : "text-ink-2"}`}>
                    <input
                      type="checkbox"
                      class="size-5 accent-mint"
                      checked={mine}
                      disabled={!free}
                      onChange={() => void run("pf", () => change("portafilter_mask", { recipe: n, mask: mask ^ (1 << i) }))}
                    />
                    <span>
                      {pfName(i)} <span class="text-ink-2 tabular-nums">{tenth(pf.weight_mg)} g</span>
                      {!free && pf.recipe_index != null && <span class="text-small"> on {recipeName(pf.recipe_index, p.all.find((x) => x.recipe_index === pf.recipe_index)?.name)}</span>}
                    </span>
                  </label>
                );
              })}
            </div>
            {!p.detection && <p class="text-small text-ink-2">Portafilter detection is off, so the grinder does not look for them.</p>}
          </Row>
        )}

        <Row name="Disc distance" said={noteOf("dd")}>
          {r.gbs ? (
            <p class="tabular-nums">
              {dd} µm
              <span class="block text-small text-ink-2">{gbsLocked("the disc distance")}</span>
            </p>
          ) : askTime.value == null ? (
            <Quantity
              key={`${n}-dd`}
              raw={dd}
              least={ddLeast}
              most={ddMost}
              step={1}
              scale={1}
              decimals={0}
              unit="µm"
              label="Disc distance"
              onSave={async (um) => {
                if (mode !== "ByTime" || um === dd) return setDd(um, false);
                askTime.value = um;
                return { ok: true, message: "" };
              }}
            />
          ) : (
            <div role="group" aria-label="Adjust the time">
              <p>
                <span class="tabular-nums">{askTime.value} µm</span>. Coarseness influences grinding speed. Should time be adjusted for this?
              </p>
              <div class="mt-2 flex flex-wrap gap-3">
                <button type="button" class={`${button} bg-ink text-ground`} onClick={() => void setDd(askTime.value!, true)}>
                  Yes
                </button>
                <button type="button" class={quiet} onClick={() => void setDd(askTime.value!, false)}>
                  No
                </button>
                <button type="button" class={quiet} onClick={() => (askTime.value = null)}>
                  Cancel
                </button>
              </div>
            </div>
          )}
        </Row>

        {/* "Enable GbS", with the scale's Grind by Sync on (gbsAllowedForRecipe); with it on, "Brew Time" and "GbS
            start DD", as RecipeSettingsScreen gives them. */}
        {p.scaleGbs && (
          <Row name="Grind by Sync" said={noteOf("gbs")}>
            <GbsEnable key={n} r={r} run={run} />
          </Row>
        )}
        {r.gbs && (
          <Row name="Brew time" said={noteOf("brewtime")}>
            <Quantity
              key={`${n}-brewtime`}
              raw={r.brew_time_ms ?? 25000}
              least={brewTimeRange.least}
              most={brewTimeRange.most}
              step={100}
              scale={1000}
              decimals={1}
              unit="s"
              label="Brew time"
              onSave={(v) => set("brewtime", "brew_time", v)}
            />
            <p class="text-small text-ink-2">The brew time Grind by Sync aims for. It started this recipe at {gbsStart(r) ?? dd} µm (the panel's GbS start DD).</p>
          </Row>
        )}

        <Row name="Brew weight" said={noteOf("brew")}>
          <Quantity
            key={`${n}-brew`}
            raw={r.brew_weight_mg ?? brewRange.least}
            least={brewRange.least}
            most={brewRange.most}
            step={1000}
            scale={1000}
            decimals={0}
            unit="g"
            label="Brew weight"
            onSave={(v) => set("brew", "brew_weight", v)}
          />
        </Row>

        <Row name="Show recipe" said={noteOf("active")}>
          <label class={`flex h-11 items-center gap-3 ${shownCount > 1 || !shown(r) ? "cursor-pointer" : "text-ink-2"}`}>
            <input
              type="checkbox"
              class="size-5 accent-mint"
              checked={shown(r)}
              disabled={shown(r) && shownCount <= 1}
              onChange={() => void set("active", "active", !shown(r))}
            />
            {shown(r) ? "Shown on the grinder" : "Hidden on the grinder"}
          </label>
          {shown(r) && shownCount <= 1 && <p class="text-small text-ink-2">The last recipe shown cannot be hidden.</p>}
        </Row>
      </div>
    </section>
  );
}

// ---- The portafilters, as PortafilterMenu and PortafilterSettings give them ----

type ScanFor = { add: true } | { index: number };

function Portafilters(p: { list: Portafilter[] | null; recipes: Recipe[]; loadCell: boolean; detection: boolean; known: boolean; reload: () => Promise<void> }) {
  const note = useSignal<Said>(null);
  const scanning = useSignal<ScanFor | null>(null);
  const deleting = useSignal<number | null>(null);
  const fresh = useSignal<number | null>(null);  // the one just added
  const s = state.value;
  const detected = ((s?.portafilter as { index?: number } | undefined)?.index ?? -1) as number;
  const list = p.list;

  // An edit's answer, as PortafilterMenu.qml and PortafilterSettings.qml switch on it: a RangeOverlap says with which.
  const edit = async (fields: Record<string, unknown>, overlap: string, done: string): Promise<Answer> => {
    const a = await change("portafilter", fields);
    const mask = typeof a.overlap_mask === "number" ? a.overlap_mask : 0;
    note.value = a.result === "RangeOverlap" ? { ok: false, text: `${overlap} ${bits(mask).map(pfName).join(", ")}.` }
      : a.result === "PortafiltersExhausted" ? { ok: false, text: `The grinder holds ${mostPortafilters} portafilters at most.` }
      : said(a, done);
    const shownNote = note.value;
    if (a.ok) setTimeout(() => note.value === shownNote && (note.value = null), 3000);
    await p.reload();
    return a;
  };

  const toggleDetection = async () => {
    note.value = said(await setSetting("Grinding.Portafilter.DetectionEnabled", !p.detection), p.detection ? "Portafilter detection off" : "Portafilter detection on");
    await p.reload();
  };

  return (
    <section class="mt-8 border-t border-rule pt-4 lg:col-start-1">
      <h2 class="flex items-baseline justify-between gap-4 text-ink-2">
        Portafilters
        {list && <span class="tabular-nums">{list.length} of {mostPortafilters}</span>}
      </h2>

      {!p.loadCell ? (
        <p class="mt-2 text-ink-2">The load cell is disabled in the service menu, so portafilters are not used.</p>
      ) : (
        <>
          <label class={`mt-2 flex h-11 items-center gap-3 ${p.known ? "cursor-pointer" : "invisible"}`}>
            <input type="checkbox" class="size-5 accent-mint" checked={p.detection} onChange={() => void toggleDetection()} />
            Portafilter detection mode
          </label>
          <Said said={note.value} />

          {scanning.value && (
            <ScanPanel
              what={"add" in scanning.value ? "Add portafilter" : `Scan ${pfName(scanning.value.index)} again`}
              onDone={async (weight) => {
                const target = scanning.value;
                scanning.value = null;
                if (!target) return;
                if ("add" in target) {
                  const before = list?.length ?? 0;
                  const a = await edit({ action: "add", weight_mg: weight }, "Portafilter weight overlaps with existing portafilter", "Portafilter added");
                  if (a.ok) fresh.value = before;
                } else {
                  await edit({ action: "weight", index: target.index, weight_mg: weight }, "Portafilter weight overlaps with existing portafilter", "Weight saved");
                }
              }}
              onCancel={() => (scanning.value = null)}
            />
          )}

          <ul class="mt-2 grid gap-x-12 md:grid-cols-2 lg:grid-cols-1">
            {(list ?? []).map((pf, i) => {
              const here = detected === i;
              const recipe = pf.recipe_index;
              return (
                <li key={pf.portafilter_id} class="border-t border-rule py-3">
                  <div class="flex items-baseline justify-between gap-4">
                    <span class={here ? "text-mint" : fresh.value === i ? "font-bold" : ""}>
                      Portafilter {i + 1}
                      {here && <span>, on the grinder now</span>}
                    </span>
                    <span class={`flex items-baseline gap-1 font-figure tabular-nums ${here ? "text-mint" : ""}`}>
                      <Figure class="text-title" value={tenth(pf.weight_mg)} />
                      <span class="text-ink-2">g</span>
                    </span>
                  </div>
                  <p class="text-small text-ink-2">
                    {recipe != null && p.recipes.some((r) => r.recipe_index === recipe)
                      ? `Grinds ${recipeName(recipe, p.recipes.find((r) => r.recipe_index === recipe)?.name)}`
                      : "No recipe"}. Taken from{" "}
                    <span class="tabular-nums">
                      {tenth(pf.weight_mg - pf.weight_tolerance_mg)} to {tenth(pf.weight_mg + pf.weight_tolerance_mg)} g
                    </span>
                  </p>
                  <div class="mt-2 grid gap-x-4 gap-y-1 sm:grid-cols-[9rem_minmax(0,1fr)] sm:items-start">
                    <span class="text-ink-2 sm:pt-2.5">Tolerance +/-</span>
                    <Quantity
                      key={`${pf.portafilter_id}-tol`}
                      raw={pf.weight_tolerance_mg}
                      least={toleranceRange.least}
                      most={toleranceRange.most}
                      step={100}
                      scale={1000}
                      decimals={1}
                      unit="g"
                      label={`Tolerance of portafilter ${i + 1}`}
                      onSave={(v) => edit({ action: "tolerance", index: i, tolerance_mg: v }, "Portafilter tolerance overlaps with existing portafilter", "Tolerance saved")}
                    />
                  </div>
                  <div class="mt-3 flex flex-wrap gap-3">
                    {deleting.value === i ? (
                      <>
                        <span class="flex h-11 items-center text-red">Delete {pfName(i)}?</span>
                        <button type="button" class={quiet} onClick={() => (deleting.value = null)}>
                          Cancel
                        </button>
                        <button
                          type="button"
                          class={`${button} border border-red text-red`}
                          onClick={() => {
                            deleting.value = null;
                            fresh.value = null;
                            void edit({ action: "delete", index: i }, "Portafilter weight overlaps with existing portafilter", `${pfName(i)} deleted`);
                          }}
                        >
                          Delete
                        </button>
                      </>
                    ) : (
                      <>
                        <button
                          type="button"
                          class={quiet}
                          disabled={!!scanning.value || s?.grinding}
                          onClick={() => {
                            note.value = null;
                            scanning.value = { index: i };
                          }}
                        >
                          Scan again
                        </button>
                        <button type="button" class={quiet} disabled={!!scanning.value} onClick={() => (deleting.value = i)}>
                          Delete
                        </button>
                      </>
                    )}
                  </div>
                </li>
              );
            })}
          </ul>

          {list && list.length === 0 && (
            <p class="mt-2 text-ink-2">
              {p.detection ? "No portafilters yet. Add one by putting it on the scale." : "No portafilters yet. Turn on portafilter detection mode to add one."}
            </p>
          )}
          {/* "Add Portafilter": while detection is on and there are fewer than six. */}
          {p.detection && list && list.length < mostPortafilters && !scanning.value && (
            <button
              type="button"
              class={`mt-4 ${quiet}`}
              disabled={s?.grinding}
              onClick={() => {
                note.value = null;
                fresh.value = null;
                scanning.value = { add: true };
              }}
            >
              Add portafilter
            </button>
          )}
          {s?.grinding && <p class="mt-2 text-small text-ink-2">A portafilter is scanned once the grind ends.</p>}
        </>
      )}
    </section>
  );
}

// PortafilterScan.qml: the scan started as it opens and stopped as it is left; its rising weight; Succeeded holds the
// weight in mint for a second, then hands it on; Failed asks "PF scan failed" with Retry and Cancel. A state from before
// this scan began is passed over until the scan is seen.
function ScanPanel(p: { what: string; onDone: (weight_mg: number) => void; onCancel: () => void }) {
  const phase = useSignal<"starting" | "scanning" | "read" | "failed" | "refused">("starting");
  const weight = useSignal(0);
  const refusal = useSignal("");
  const seen = useRef(false);
  const handed = useRef(false);

  const start = async () => {
    seen.current = false;
    phase.value = "starting";
    weight.value = 0;
    const a = await change("portafilter_scan", { on: true });
    if (!a.ok) {
      refusal.value = capital(a.message || "The grinder refused the scan");
      phase.value = "refused";
    } else if (phase.value === "starting") {
      phase.value = "scanning";
    }
  };
  const stop = () => void change("portafilter_scan", { on: false });

  useEffect(() => {
    void start();
    return () => {
      if (!handed.current) stop();
    };
  }, []);

  useSignalEffect(() => {
    const scan = (state.value?.portafilter as { scan?: Scan } | undefined)?.scan;
    if (!scan || (phase.value !== "scanning" && phase.value !== "starting")) return;
    if (scan.state === "Scanning") {
      seen.current = true;
      weight.value = scan.weight_mg;
    } else if (seen.current && scan.state === "Succeeded") {
      weight.value = scan.weight_mg;
      phase.value = "read";
      setTimeout(() => {
        handed.current = true;
        stop();
        p.onDone(scan.weight_mg);
      }, 1000);
    } else if (seen.current && scan.state === "Failed") {
      phase.value = "failed";
    }
  });

  return (
    <div class="mt-4 border border-rule p-4" aria-live="polite">
      <h3 class="text-ink-2">{p.what}</h3>
      <p class="mt-1">
        {phase.value === "refused" ? <span class="text-red">{refusal.value}</span>
          : phase.value === "failed" ? <span class="text-red">PF scan failed</span>
          : phase.value === "read" ? "Weight read"
          : "Put the portafilter on the scale"}
      </p>
      <p class={`mt-2 flex items-baseline gap-2 font-figure tabular-nums ${phase.value === "read" ? "text-mint" : ""} ${phase.value === "refused" ? "invisible" : ""}`}>
        <Figure class="text-title" value={(weight.value / 1000).toFixed(1)} />
        <span class="text-ink-2">g</span>
      </p>
      <div class="mt-3 flex flex-wrap gap-3">
        {phase.value === "failed" && (
          <button type="button" class={`${button} bg-ink text-ground`} onClick={() => { stop(); void start(); }}>
            Retry
          </button>
        )}
        {phase.value !== "read" && (
          <button type="button" class={quiet} onClick={() => { stop(); handed.current = true; p.onCancel(); }}>
            Cancel
          </button>
        )}
      </div>
    </div>
  );
}

// ---- The parts ----

// A row of the open recipe: its name, and beside or above it its control and what the grinder said to it.
function Row({ name, said: s, children }: { name: string; said: Said; children: ComponentChildren }) {
  return (
    <div class="grid gap-x-6 gap-y-1 border-t border-rule py-3 sm:grid-cols-[9rem_minmax(0,1fr)] sm:items-start">
      {/* "Saved" beside the row's name, so nothing below it moves; a refusal under the control, to be read. */}
      <h3 class="flex items-baseline justify-between gap-3 text-ink-2 sm:block sm:pt-2.5">
        {name}
        {s?.ok && <span class="text-small text-mint sm:block" role="status">{s.text}</span>}
      </h3>
      <div class="min-w-0">
        {children}
        {s && !s.ok && <Said said={s} />}
      </div>
    </div>
  );
}

function Said({ said: s }: { said: Said }) {
  if (!s) return null;
  return (
    <p class={`mt-1 ${s.ok ? "text-mint" : "text-red"}`} role="status">
      {s.text}
    </p>
  );
}

// One of a few, as the panel's mode, type and icon screens offer them: the one in use in mint, as the panel marks it.
function Choice({ options, value, label, onPick }: { options: [string, string][]; value: string; label: string; onPick: (v: string) => void }) {
  return (
    <div role="group" aria-label={label} class="flex flex-wrap gap-2">
      {options.map(([v, name]) => (
        <button
          key={v}
          type="button"
          aria-pressed={v === value}
          class={`h-11 border px-3 ${v === value ? "border-mint text-mint" : "border-ink-2 hover:border-ink"}`}
          onClick={() => v !== value && onPick(v)}
        >
          {name}
        </button>
      ))}
    </div>
  );
}

// GbsInfoScreen.qml's words, for a row Grind by Sync holds.
const gbsLocked = (what: string) => `Set by Grind by Sync. To change ${what}, turn it off below.`;
// The distance Grind by Sync started from, as recipes.gbsEnable kept it.
function gbsStart(r: Recipe): number | null {
  try {
    const d = r.gbs_data ? JSON.parse(r.gbs_data) : null;
    return typeof d?.start_um === "number" ? d.start_um : null;
  } catch {
    return null;
  }
}

// "Enable GbS", as GbsEnableScreen asks it: on, its start value, "Recipe DD" or "Current DD"; then, when the recipe's
// type and icon are not Grind by Sync's, its dose type, a single or a double shot in its cup; set, "You activated GbS.".
// Off at once, what it learnt gone.
function GbsEnable({ r, run }: { r: Recipe; run: (row: string, ask: () => Promise<Answer>, done?: string) => Promise<Answer> }) {
  const step = useSignal<null | "start" | { start: string }>(null);
  const n = r.recipe_index;
  const ready = gbsTypes.includes(r.type) && gbsIcon[r.type] === r.icon;
  const enable = (start: string, type: string) =>
    void run("gbs", async () => {
      step.value = null;
      if (type !== r.type || gbsIcon[type] !== r.icon) {
        const a = await change("recipe", { recipe: n, field: "type", value: type });
        if (!a.ok) return a;
        const b = await change("recipe", { recipe: n, field: "icon", value: gbsIcon[type] });
        if (!b.ok) return b;
      }
      return change("recipe", { recipe: n, field: "gbs", value: true, start });
    }, "GbS on");
  if (r.gbs)
    return (
      <div class="flex flex-wrap items-center gap-3">
        <span class="text-mint">On</span>
        <button type="button" class={quiet} onClick={() => void run("gbs", () => change("recipe", { recipe: n, field: "gbs", value: false }), "GbS off")}>
          Turn off
        </button>
        <p class="basis-full text-small text-ink-2">Each shot on the scale moves this recipe's distance; turning it off ends what it has learnt of this recipe. The grinder adjusts the grind time itself when it needs to, to keep the output steady.</p>
      </div>
    );
  if (step.value === null)
    return (
      <div class="flex flex-wrap items-center gap-3">
        <span class="text-ink-2">Off</span>
        <button type="button" class={quiet} onClick={() => (step.value = "start")}>
          Enable GbS
        </button>
      </div>
    );
  if (step.value === "start")
    return (
      <div role="group" aria-label="Select start value">
        <p>Select start value</p>
        <div class="mt-2 flex flex-wrap gap-3">
          {[["recipe", "Recipe DD"], ["current", "Current DD"]].map(([v, name]) => (
            <button key={v} type="button" class={quiet} onClick={() => (ready ? enable(v, r.type) : (step.value = { start: v }))}>
              {name}
            </button>
          ))}
          <button type="button" class={`${button} underline underline-offset-4`} onClick={() => (step.value = null)}>
            Cancel
          </button>
        </div>
        <p class="mt-1 text-small text-ink-2">Recipe DD starts from the recipe's {r.coarseness_um ?? ""} µm; Current DD from where the discs are now.</p>
      </div>
    );
  const start = step.value.start;
  return (
    <div role="group" aria-label="Select dose type">
      <p>Select dose type</p>
      <div class="mt-2 flex flex-wrap gap-2">
        {gbsTypes.map((t) => (
          <button key={t} type="button" class="grid w-28 justify-items-center gap-1 border border-ink-2 px-1 pt-2 pb-1.5 text-small hover:border-ink" onClick={() => enable(start, t)}>
            <RecipeIcon icon={gbsIcon[t]} type={t} size={3} />
            <span class="leading-tight">{typeNames[t]}</span>
          </button>
        ))}
        <button type="button" class={`${button} self-center underline underline-offset-4`} onClick={() => (step.value = null)}>
          Cancel
        </button>
      </div>
    </div>
  );
}

// The recipe's name, ours [my decision, 2026-12-06]: typed in, saved by its button or Enter; empty takes it away.
function NameField({ n, name, onSave }: { n: number; name: string; onSave: (v: string) => Promise<Answer> }) {
  const text = useSignal(name);
  const dirty = useSignal(false);
  const busy = useSignal(false);
  useEffect(() => {
    if (!dirty.value) text.value = name;
  }, [name]);
  const refusal = nameRefusal(text.value);
  const next = trimmed(text.value);
  const changed = dirty.value && next !== name;
  const count = [...next].length;
  return (
    <form
      class="grid gap-1"
      onSubmit={async (e) => {
        e.preventDefault();
        if (!changed || refusal || busy.value) return;
        busy.value = true;
        const a = await onSave(next);
        busy.value = false;
        if (a.ok) {
          dirty.value = false;
          text.value = next;
        }
      }}
    >
      <div class="flex flex-wrap items-center gap-3">
        <input
          type="text"
          autocomplete="off"
          spellcheck={false}
          aria-label={`Name of recipe ${n}, at most ${nameMost} characters`}
          aria-invalid={!!refusal}
          aria-describedby={`recipe-name-${n}`}
          placeholder={`Recipe ${n}`}
          class={`h-11 w-full max-w-64 border bg-ground px-3 text-body text-ink placeholder:text-ink-2 ${refusal ? "border-red" : "border-ink-2 focus-visible:border-ink"}`}
          value={text.value}
          onInput={(e) => {
            text.value = (e.target as HTMLInputElement).value;
            dirty.value = true;
          }}
          onBlur={() => {
            if (!changed) {
              dirty.value = false;
              text.value = name;
            }
          }}
        />
        {changed && (
          <button type="submit" class={`${button} bg-ink text-ground`} disabled={busy.value || !!refusal}>
            {next ? "Save name" : "Remove name"}
          </button>
        )}
      </div>
      <span id={`recipe-name-${n}`} class={`text-small tabular-nums ${refusal ? "text-red" : "text-ink-2"}`}>
        {refusal ?? (dirty.value ? `${count} of ${nameMost} characters` : `${nameMost} characters at most`)}
      </span>
    </form>
  );
}

// RecipeIconScreen: the icons the type offers, each the stock's picture, the one in use in mint, as the panel marks it.
function IconPicker({ icons, type, value, onPick }: { icons: string[]; type: string; value: string; onPick: (v: string) => void }) {
  return (
    <div role="group" aria-label="Icon" class="flex flex-wrap gap-2">
      {icons.map((i) => {
        const chosen = i === value;
        return (
          <button
            key={i}
            type="button"
            aria-pressed={chosen}
            class={`grid w-28 justify-items-center gap-1 border px-1 pt-2 pb-1.5 text-small ${chosen ? "border-mint text-mint" : "border-ink-2 hover:border-ink"}`}
            onClick={() => !chosen && onPick(i)}
          >
            <RecipeIcon icon={i} type={type} size={3} />
            <span class="leading-tight">{iconNames[i] ?? i}</span>
          </button>
        );
      })}
    </div>
  );
}

// A quantity typed in, in the panel's unit and range, a step at a time; saved by its button or Enter. RAW is the stored
// value (mg, ms or µm); SCALE the raw units in one of UNIT.
function Quantity(p: {
  raw: number;
  least: number;
  most: number;
  step: number;
  scale: number;
  decimals: number;
  unit: string;
  label: string;
  onSave: (raw: number) => Promise<Answer>;
}) {
  const show = (raw: number) => (raw / p.scale).toFixed(p.decimals);
  const text: Signal<string> = useSignal(show(p.raw));
  const dirty = useSignal(false);
  const busy = useSignal(false);
  // The stored value changed elsewhere (the panel, another row): taken unless this one is being typed in.
  useEffect(() => {
    if (!dirty.value) text.value = show(p.raw);
  }, [p.raw]);

  const parsed = Number(text.value.replace(",", "."));
  const raw = Math.round((parsed * p.scale) / p.step) * p.step;
  const valid = text.value.trim() !== "" && Number.isFinite(parsed) && raw >= p.least && raw <= p.most;
  const changed = dirty.value && valid && raw !== p.raw;

  return (
    <form
      class="grid gap-1"
      onSubmit={async (e) => {
        e.preventDefault();
        if (!changed || busy.value) return;
        busy.value = true;
        const a = await p.onSave(raw);
        busy.value = false;
        if (a.ok) {
          dirty.value = false;
          text.value = show(raw);
        }
      }}
    >
      <div class="flex flex-wrap items-center gap-3">
        <span class="flex items-center gap-2">
          <input
            type="text"
            inputMode={p.decimals ? "decimal" : "numeric"}
            aria-label={`${p.label}, ${show(p.least)} to ${show(p.most)} ${p.unit}`}
            aria-invalid={!valid}
            class={`${field} ${valid ? "" : "border-red"}`}
            value={text.value}
            onInput={(e) => {
              text.value = (e.target as HTMLInputElement).value;
              dirty.value = true;
            }}
            onBlur={() => {
              if (!changed && valid) {
                dirty.value = false;
                text.value = show(p.raw);
              }
            }}
          />
          <span class="text-ink-2">{p.unit}</span>
        </span>
        {changed && (
          <button type="submit" class={`${button} bg-ink text-ground`} disabled={busy.value}>
            Save
          </button>
        )}
      </div>
      <span class={`text-small ${valid ? "text-ink-2" : "text-red"}`}>
        {show(p.least)} to {show(p.most)} {p.unit}
      </span>
    </form>
  );
}
