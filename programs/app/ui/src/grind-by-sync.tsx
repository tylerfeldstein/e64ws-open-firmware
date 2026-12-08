// The Grind by Sync page: ours, not the stock's [my decision, 2026-12-06], a menu of its own on the panel and here, the same
// sections, rows and order on both (../../../screen/, agreed with the panel's session). Its first section is the
// Wendougee Data S, the espresso machine that asks the grinder, over Bluetooth, to grind finer or coarser after each shot
// (../../../../research/wendougee-link.md). Its second is a Bookoo scale, whose shots' brew times move a recipe's next distance by
// the stock's own rule (../../../../guide/04-grind-by-sync.md). One source at a time: either's switch turns the other's off.
//
// PICTURE  the machine's requests, newest first, each a bar from the middle: left for a shot that ran fast (finer),
//          right for one that ran slow (coarser), its length the machine's steps, so that shots swinging from one
//          side to the other show at a glance; beside each, the recipe and its distance before and after
// FIGURES  the shot's error in s (one of the machine's steps a second, past two thirds of its dead band, at most 16);
//          µm before and after; µm per step, ask above, largest change
// LAYOUT   one column, the section's name above it: status, the question if one waits, the last request, the
//          history, the settings. 390: a request in three lines; from 640 px a request a line, the bars sharing one axis
// STATES   loading: the rows standing, the history's place kept; the link down: dimmed, one line under the header;
//          coffee-ares not heard: "Not running" in orange; no requests yet: what makes one; the machine asking: its
//          question first, orange when far off; a refused answer: the grinder's words in red
// WORDS    Status, Data S (the address paired, or "Not paired"; "Pair this Data S", "Forget Data S"), Question, Last
//          Request, Request History, Data S Settings: Bluetooth Link, Apply to Recipe, µm per
//          Step, Ask Above, Largest Change, in sentence case; "Finer, 5 s fast"; "Far off, slow"; "Apply 61 µm",
//          "Keep 69 µm"; Applied, Asking, Skipped, Lapsed, Failed, Shown. Bookoo scale: Status (Connected,
//          Connecting, Not found, Searching, No scale, Off, Not running, as the panel), Scale ("Search", "Pair",
//          "Forget scale"), Grind by Sync, Largest change, No change within (Off, 2 s, 4 s, 6 s), Last
//          shot (Applied, Kept, Ignored)
import { signal } from "@preact/signals";
import { useEffect } from "preact/hooks";
import { change, link, read, state } from "./api";
import { loadRecipeNames, nameOf } from "./recipe";
import { Choice, loadSettings, on, Quantity, Row, save, Switch, v, values } from "./settings";

// ---- what the grinder answers ----

// A change the machine's request makes to a recipe (control.cpp, ares_offer).
interface AresChange {
  id: number;
  recipe: number;
  from_um: number;
  to_um: number;
  direction: number;
  size: number;
  maxed?: boolean;
  cut_from_um?: number;
}
// The state's "ares": the link as coffee-ares says it, the machine's last request and what became of it, the change
// waiting for an answer.
interface Ares {
  link: string;
  peer: string;
  // The machine paired, by its address (Wendougee.Peer), or "".
  paired: string;
  adjustment: { direction: number; size: number; at?: string; state?: string; why?: string; change?: AresChange } | null;
  asking: AresChange | null;
}
// A line of wendougee-requests.jsonl ({"get":"ares_requests"}): a request, with "counter", or an answer to one, with
// "answer", the change's id.
interface Line {
  at: string;
  direction?: number;
  size?: number;
  counter?: number;
  state?: string;
  why?: string;
  change?: AresChange;
  recipe?: number;
  distance_um?: number;
  answer?: number;
}
interface Request {
  at: Date;
  direction: number;
  size: number;
  state: string;
  why?: string;
  change?: AresChange;
  recipe?: number;
  distance_um?: number;
}

// The requests, newest first, each with what its answer made of it.
function requests(lines: Line[]): Request[] {
  const out: Request[] = [];
  const byId = new Map<number, Request>();
  for (const l of lines) {
    if (l.answer !== undefined) {
      const r = byId.get(l.answer);
      if (r && l.state) {
        r.state = l.state;
        r.why = l.why;
      }
    } else if (l.counter !== undefined && l.direction !== undefined && l.size !== undefined) {
      const r: Request = { at: new Date(l.at), direction: l.direction, size: l.size, state: l.state ?? "", why: l.why, change: l.change, recipe: l.recipe, distance_um: l.distance_um };
      if (l.change) byId.set(l.change.id, r);
      out.push(r);
    }
  }
  return out.reverse().slice(0, shownMost);
}

const shownMost = 50;
const history = signal<Request[] | null>(null);
const failed = signal(false);

async function loadHistory() {
  // Two lines at most a request: the request and its answer.
  const a = await read<{ requests: Line[] }>("ares_requests", { n: shownMost * 2 });
  failed.value = !a;
  if (a) history.value = requests(a.requests);
}

// ---- words ----

const linkWords: Record<string, string> = { linked: "Linked", connected: "Connected", advertising: "Searching", disabled: "Off" };
const way = (d: number) => (d === 0 ? "finer" : d === 1 ? "coarser" : "");
const capital = (s: string) => s.charAt(0).toUpperCase() + s.slice(1);
// The machine's size is whole seconds past two thirds of its dead band, cut at 16 (MB-GRIND-03, -04); finer is a shot
// that ran fast.
const most = 16;
// The bar's half is full at 10 s, so that the usual few seconds read; past it, and at 16 in orange, it stays full.
const fullAt = 10;
const error = (d: number, size: number) => (size >= most ? `far off, ${d === 0 ? "fast" : "slow"}` : `${size} s ${d === 0 ? "fast" : "slow"}`);
const became: Record<string, [string, string]> = {
  applied: ["Applied", "text-mint"],
  asking: ["Asking", "text-orange"],
  declined: ["Skipped", "text-ink-2"],
  lapsed: ["Lapsed", "text-ink-2"],
  failed: ["Failed", "text-red"],
  shown: ["Shown", "text-ink-2"],
};
function when(d: Date) {
  if (Number.isNaN(d.getTime())) return "";
  const today = new Date().toDateString() === d.toDateString();
  return today ? d.toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" }) : d.toLocaleString([], { day: "numeric", month: "short", hour: "2-digit", minute: "2-digit" });
}

// ---- the page ----

export function GrindBySync() {
  const ares = (state.value?.ares ?? null) as Ares | null;
  // Read at the opening, when the link comes back, and as a request comes or is answered.
  const moment = `${link.value}|${ares?.adjustment?.at ?? ""}|${ares?.adjustment?.state ?? ""}|${ares?.asking?.id ?? ""}`;
  useEffect(() => {
    if (link.value === "open") void loadHistory();
  }, [moment]);
  useEffect(() => {
    if (link.value === "open") {
      void loadSettings();
      void loadRecipeNames();
    }
  }, [link.value]);

  const dim = link.value !== "open" && values.value ? "opacity-50" : "";
  return (
    <div class={dim}>
      <h1 class="sr-only">Grind by Sync</h1>
      <DataS ares={ares} />
      <BookooScale />
    </div>
  );
}

const aresSaid = signal<{ ok: boolean; text: string } | null>(null);
async function pairing(what: Record<string, unknown>, done: string) {
  const a = await change("ares", what).catch(() => ({ ok: false, message: "The grinder did not answer" }));
  aresSaid.value = a.ok ? { ok: true, text: done } : { ok: false, text: capital(a.message || "The grinder refused it") };
}

// The Data S row, as the panel's: the machine paired, by its address, or "Not paired". With one paired, it can be
// forgotten; with none, the machine connected now, the one Status names, can be paired; with none connected, how to
// connect one.
function Pairing({ ares, status }: { ares: Ares | null; status: string }) {
  const paired = ares?.paired ?? "";
  const peer = ares?.peer ?? "";
  const connected = !!peer && (ares?.link === "connected" || ares?.link === "linked");
  // The Bluetooth service unheard, or the link to the grinder down: nothing can be asked of it.
  const away = status === "Not running" || link.value !== "open";
  const dim = state.value && away ? "opacity-50" : "";
  return (
    <div class="border-t border-rule py-3">
      <div class="flex flex-wrap items-baseline justify-between gap-x-6">
        <h3 class={heading}>Data S</h3>
        <p class={`tabular-nums ${dim}`}>{paired || <span class="text-ink-2">Not paired</span>}</p>
      </div>
      {aresSaid.value && <p class={`mt-1 ${aresSaid.value.ok ? "text-mint" : "text-red"}`} role="status">{aresSaid.value.text}</p>}
      {paired ? (
        <div class={`mt-2 ${dim}`}>
          <button type="button" class="h-11 border border-ink px-4 disabled:opacity-40" disabled={away} onClick={() => void pairing({ forget: true }, "Data S forgotten")}>
            Forget Data S
          </button>
        </div>
      ) : connected ? (
        // The machine connected is the one Status names, by its address, above.
        <div class={`mt-2 ${dim}`}>
          <button type="button" class="h-11 border border-ink px-4 disabled:opacity-40" disabled={away} onClick={() => void pairing({ pair: true }, "Data S paired")}>
            Pair this Data S
          </button>
        </div>
      ) : (
        state.value && <p class="mt-1 text-small text-ink-2">Turn the Data S on near the grinder. Once it connects, pair it here.</p>
      )}
    </div>
  );
}

function DataS({ ares }: { ares: Ares | null }) {
  const linkOn = v("Wendougee.LinkEnabled") !== "false";
  const apply = on("Wendougee.ApplyAdjustments");
  const status = !state.value ? "" : !ares || !ares.link || ares.link === "off" ? "Not running" : (linkWords[ares.link] ?? ares.link);
  return (
    <section class="border-t border-rule pt-3">
      <h2 class="py-2 font-figure text-title">Wendougee Data S</h2>
      <div class="flex flex-wrap items-baseline justify-between gap-x-6 border-t border-rule py-3">
        <div>
          <h3 class={heading}>Status</h3>
          <p class="text-small text-ink-2">
            {status === "Not running" && linkOn ? "The grinder's Bluetooth service has not been heard from." : !linkOn ? "Bluetooth link is off below." : ares?.peer || ""}
          </p>
        </div>
        <p class={status === "Linked" ? "text-mint" : status === "Not running" && linkOn ? "text-orange" : ""}>{status}</p>
      </div>
      <Pairing ares={ares} status={status} />
      {ares?.asking && <Question c={ares.asking} linked={status === "Linked"} />}
      <LastRequest ares={ares} />
      <History />

      <h3 class={`mt-3 border-t border-rule pt-3 pb-1 ${heading}`}>Data S settings</h3>
      <Row label="Bluetooth link" hint="The machine finds the grinder as its ARES grinder" status="Wendougee.LinkEnabled">
        <Switch label="Bluetooth link" checked={linkOn} onChange={(x) => void save("Wendougee.LinkEnabled", x)} />
      </Row>
      <Row label="Apply to recipe" hint="The machine's requests move the distance of the recipe last ground; off, they are only shown. On, it turns the Bookoo scale's Grind by Sync off" status="Wendougee.ApplyAdjustments">
        <Switch label="Apply to recipe" checked={apply} onChange={(x) => void save("Wendougee.ApplyAdjustments", x)} />
      </Row>
      {apply && (
        <>
          <Row label="µm per step" hint="How far one of the machine's steps, a second of the shot's error, moves the discs" status="Wendougee.StepTenthsUm">
            <Quantity label="µm per step" keyName="Wendougee.StepTenthsUm" least={1} most={100} tenths unit="µm" />
          </Row>
          <Row label="Ask above" hint="A larger change asks first; 0 asks always" status="Wendougee.AskAboveUm">
            <Quantity label="Ask above" keyName="Wendougee.AskAboveUm" least={0} most={50} unit="µm" />
          </Row>
          <Row label="Largest change" hint="A larger change is cut to this" status="Wendougee.MaxChangeUm">
            <Quantity label="Largest change" keyName="Wendougee.MaxChangeUm" least={1} most={50} unit="µm" />
          </Row>
        </>
      )}
    </section>
  );
}

// The headings of the section's parts, one style for all, as the panel's are.
const heading = "font-bold";

// ---- Last Request: the machine's last ask, its distances large when it made a change ----

function LastRequest({ ares }: { ares: Ares | null }) {
  const j = ares?.adjustment;
  const c = j?.change;
  const [word, tone] = became[j?.state ?? ""] ?? ["", ""];
  const at = j?.at ? when(new Date(j.at)) : "";
  return (
    <div class="border-t border-rule py-3">
      <div class="flex flex-wrap items-baseline justify-between gap-x-6">
        <h3 class={heading}>Last request</h3>
        <p class="text-small text-ink-2">{at}</p>
      </div>
      {!state.value ? (
        <p class="invisible mt-1 font-figure text-title">0</p>
      ) : !j ? (
        <p class="mt-1 text-ink-2">None since the grinder started.</p>
      ) : j.state === "asking" ? (
        <p class="mt-1 text-orange">Asking, above.</p>
      ) : j.direction === 2 || !j.size ? (
        <p class="mt-1">No change: the shot was within the machine's dead band.</p>
      ) : (
        <>
          <p class="mt-1">
            {capital(way(j.direction))}, {error(j.direction, j.size)}
            {c && <span>, {nameOf(c.recipe)}</span>}
            {word && <span class={tone}>. {word}</span>}
          </p>
          {c && (
            <p class="mt-1 flex flex-wrap items-baseline gap-x-3 font-figure tabular-nums">
              <span class="text-title text-ink-2">{c.from_um}</span>
              <span class="text-ink-2">to</span>
              {/* The distance it went to, in full ink only when it was applied. */}
              <span class={`text-title ${j.state === "applied" ? "" : "text-ink-2"}`}>{c.to_um}</span>
              <span class="text-ink-2">µm</span>
            </p>
          )}
          {j.why && <p class="mt-1 text-small text-ink-2">{capital(j.why)}.</p>}
        </>
      )}
    </div>
  );
}

// ---- Request History ----

function History() {
  const list = history.value;
  return (
    <div class="border-t border-rule py-3">
      <h3 class={heading}>Request history</h3>
      <p class="text-small text-ink-2">
        The shot's error as the machine counts it: whole seconds past two thirds of its dead band, 16 or more far off. Each
        bar runs left for a shot that ran fast, right for one that ran slow, its half full at {fullAt} s.
      </p>
      {failed.value && link.value === "open" && <p class="mt-2 text-red">The grinder did not give its requests. Trying again.</p>}
      {!list ? (
        <div class="mt-2 h-40" />
      ) : list.length === 0 ? (
        <p class="mt-2 text-ink-2">
          No requests yet. The machine sends one after a shot from a preset with its grinder link on, once a recipe has been ground for it.
        </p>
      ) : (
        <ol class="mt-2">
          <li class="hidden text-small text-ink-2 sm:grid sm:grid-cols-[6.5rem_12rem_minmax(0,1fr)_auto_5rem] sm:gap-x-4" aria-hidden="true">
            <span />
            <span class="grid grid-cols-2">
              <span class="pr-2 text-right">Fast</span>
              <span class="pl-2">Slow</span>
            </span>
          </li>
          {list.map((r, i) => (
            <Entry key={i} r={r} />
          ))}
        </ol>
      )}
    </div>
  );
}

// A request: its bar, what the machine asked, the recipe and its distances, what became of it.
function Entry({ r }: { r: Request }) {
  const none = r.direction === 2 || !r.size;
  const c = r.change;
  const [word, tone] = became[r.state] ?? [capital(r.state), "text-ink-2"];
  const recipe = c?.recipe ?? r.recipe;
  const share = Math.min(r.size, fullAt) / fullAt;
  return (
    <li class="grid grid-cols-[minmax(0,1fr)_auto] items-center gap-x-4 gap-y-0.5 border-t border-rule py-2 tabular-nums sm:grid-cols-[6.5rem_12rem_minmax(0,1fr)_auto_5rem]" title={r.why ? capital(r.why) : undefined}>
      <time class="col-start-1 row-start-2 text-small text-ink-2 sm:col-auto sm:row-auto sm:text-body" dateTime={r.at.toISOString()}>
        {when(r.at)}
      </time>
      {/* The bar: from the axis, left for fast, right for slow, the half full at fullAt s; off the scale, a cap at
          its end. From 640 px the axis runs the row's height, so that the rows' axes make one line. */}
      <span class="relative col-start-1 row-start-3 h-3 w-48 max-w-full sm:col-auto sm:row-auto sm:-my-2 sm:h-auto sm:self-stretch" aria-hidden="true">
        <span class="absolute inset-y-0 left-1/2 w-px bg-ink-2" />
        {!none && (
          <span
            class="absolute top-1/2 h-2 -translate-y-1/2 bg-ink"
            style={r.direction === 0 ? { right: "50%", width: `${share * 50}%` } : { left: "50%", width: `${share * 50}%` }}
          />
        )}
        {!none && r.size > fullAt && <span class={`absolute top-1/2 h-4 w-0.5 -translate-y-1/2 bg-ink ${r.direction === 0 ? "left-0" : "right-0"}`} />}
      </span>
      <span class="col-start-1 row-start-1 min-w-0 sm:col-auto sm:row-auto">
        {none ? "No change" : `${capital(way(r.direction))}, ${error(r.direction, r.size)}`}
        {recipe ? <span class="text-ink-2">, {nameOf(recipe)}</span> : null}
      </span>
      <span class="col-start-2 row-start-2 text-right sm:col-auto sm:row-auto">
        {c ? (
          <>
            {c.from_um} <span class="text-ink-2">to</span> {c.to_um} <span class="text-ink-2">µm</span>
          </>
        ) : r.distance_um != null ? (
          <>
            <span class="text-ink-2">at</span> {r.distance_um.toFixed(1)} <span class="text-ink-2">µm</span>
          </>
        ) : null}
      </span>
      <span class={`col-start-2 row-start-1 text-right sm:col-auto sm:row-auto ${tone}`}>{word}</span>
      {r.why && r.state !== "applied" && <span class="col-span-full text-small text-ink-2 sm:col-start-3">{capital(r.why)}.</span>}
    </li>
  );
}

// ---- Question: the machine's change waiting for an answer, as the panel asks it over its main screen; answered
// here or there, whichever is first. Its refusal kept apart from the component, so the next state does not lose it.

const refused = signal<{ id: number; text: string } | null>(null);
const answering = signal(false);

function Question({ c, linked }: { c: AresChange; linked: boolean }) {
  const warn = c.maxed;
  const answer = async (apply: boolean) => {
    answering.value = true;
    const a = await change("ares", { answer: c.id, apply }).catch(() => ({ ok: false, message: "The grinder did not answer" }));
    answering.value = false;
    refused.value = a.ok ? null : { id: c.id, text: a.message };
  };
  const why = [c.maxed && "Shot far off", c.cut_from_um !== undefined && `Cut from ${c.cut_from_um} µm to the largest change`].filter(Boolean) as string[];
  return (
    <section class={`my-3 border p-4 sm:p-6 ${warn ? "border-orange" : "border-ink"}`} aria-live="polite">
      <h2 class={warn ? "text-orange" : "text-ink-2"}>Data S: grind {way(c.direction)}, {nameOf(c.recipe)}</h2>
      {/* The distance it would go to, the page's largest figure. */}
      <p class="mt-2 flex flex-wrap items-baseline gap-x-3 font-figure tabular-nums">
        <span class="text-title text-ink-2">{c.from_um}</span>
        <span class="text-ink-2">to</span>
        <span class="text-figure">{c.to_um}</span>
        <span class="text-title text-ink-2">µm</span>
      </p>
      {why.length > 0 && <p class={`mt-2 ${warn ? "text-orange" : ""}`}>{why.join(". ")}.</p>}
      {!linked && <p class="mt-2 text-ink-2">The link has dropped since it asked. An answer still moves the recipe's distance, or keeps it.</p>}
      {refused.value?.id === c.id && <p class="mt-2 text-red" role="alert">{refused.value.text}</p>}
      <div class="mt-4 grid gap-3 sm:flex">
        <button type="button" class="h-11 bg-ink px-4 text-ground disabled:opacity-40" disabled={answering.value || link.value !== "open"} onClick={() => void answer(true)}>
          Apply {c.to_um} µm
        </button>
        <button type="button" class="h-11 border border-ink px-4 disabled:opacity-40" disabled={answering.value || link.value !== "open"} onClick={() => void answer(false)}>
          Keep {c.from_um} µm
        </button>
      </div>
    </section>
  );
}

// ---- Bookoo Scale (../../../../research/bookoo-link.md): the state's "bookoo", coffee-bookoo's word on the scale ----

interface Found {
  address: string;
  type: number;
  name: string;
  rssi?: number;
}
interface Shot {
  at: string;
  brew_s: number;
  weight_g: number;
  end: string;
  state: "applied" | "kept" | "ignored";
  why?: string;
  recipe?: number;
  target_s?: number;
  ground_um?: number;
  from_um?: number;
  rule_um?: number;
  to_um?: number;
}
interface Bookoo {
  link: string;
  search: boolean;
  searching: boolean;
  found: Found[];
  scale: string;  // "ADDRESS TYPE NAME", or empty
  gbs: boolean;
  pending: { recipe: number; dd_um: number; at: string } | null;
  last_shot: Shot | null;
  weight_g?: number;
  timer_ms?: number;
  flow_gs?: number;
  battery?: number;
}

// The panel's words for the link (screen/settings.cpp, bookoo_status).
const scaleWords: Record<string, string> = {
  connected: "Connected",
  connecting: "Connecting",
  away: "Not found",
  searching: "Searching",
  none: "No scale",
  disabled: "Off",
};
const shotBecame: Record<string, [string, string]> = { applied: ["Applied", "text-mint"], kept: ["Kept", "text-ink-2"], ignored: ["Ignored", "text-ink-2"] };
const scaleName = (s: string) => (s.length > 20 ? s.slice(20) : s.slice(0, 17));
const one = (x: number) => x.toFixed(1);

const bookooSaid = signal<{ ok: boolean; text: string } | null>(null);
async function bookoo(what: Record<string, unknown>, done: string) {
  const a = await change("bookoo", what).catch(() => ({ ok: false, message: "The grinder did not answer" }));
  bookooSaid.value = a.ok ? (done ? { ok: true, text: done } : null) : { ok: false, text: capital(a.message || "The grinder refused it") };
}

function BookooScale() {
  const b = (state.value?.bookoo ?? null) as Bookoo | null;
  const gbs = on("Bookoo.GbsEnabled");
  const status = !state.value ? "" : !b ? "Not running" : (scaleWords[b.link] ?? "Not running");
  const connected = b?.link === "connected";
  const scale = b?.scale ?? "";
  const searching = !!(b?.search || b?.searching);
  // The scale service unheard, or the link to the grinder down: its values dim and nothing can be asked of it.
  const away = status === "Not running" || link.value !== "open";
  const dim = state.value && away ? "opacity-50" : "";
  return (
    <section class="mt-8 border-t border-rule pt-3">
      <h2 class="py-2 font-figure text-title">Bookoo scale</h2>

      <div class="flex flex-wrap items-baseline justify-between gap-x-6 border-t border-rule py-3">
        <div>
          <h3 class={heading}>Status</h3>
          <p class="text-small text-ink-2">
            {!gbs ? "Grind by Sync with the scale is off, so the grinder leaves the scale alone."
              : status === "Not running" ? "The grinder's scale service has not been heard from."
              : status === "Not found" ? "The scale is off, asleep or held by another device, such as the Data S."
              : connected && b?.battery != null ? `Battery ${b.battery} %` : ""}
          </p>
        </div>
        <p class={status === "Connected" ? "text-mint" : status === "Not running" && gbs ? "text-orange" : ""}>{status}</p>
      </div>
      {/* What the scale reads, as it reads it: in place always, dimmed dashes while it is not connected. */}
      <p class={`-mt-1 flex flex-wrap items-baseline gap-x-8 pb-3 font-figure tabular-nums ${connected ? "" : "opacity-50"}`}>
        <span>
            <span class="text-title">{connected ? one((b?.timer_ms ?? 0) / 1000) : "–"}</span> <span class="text-ink-2">s</span>
          </span>
          <span>
            <span class="text-title">{connected ? one(b?.weight_g ?? 0) : "–"}</span> <span class="text-ink-2">g</span>
          </span>
      </p>

      {/* Only the scale's values and controls dim while its service is unheard; the words that say what to do stay
          at full strength. */}
      <div class="border-t border-rule py-3">
        <div class="flex flex-wrap items-baseline justify-between gap-x-6">
          <h3 class={heading}>Scale</h3>
          <p class={dim}>{scale ? scaleName(scale) : <span class="text-ink-2">None paired</span>}</p>
        </div>
        {scale && <p class={`text-small text-ink-2 tabular-nums ${dim}`}>{scale.slice(0, 17)}</p>}
        {bookooSaid.value && <p class={`mt-1 ${bookooSaid.value.ok ? "text-mint" : "text-red"}`} role="status">{bookooSaid.value.text}</p>}
        {gbs ? (
          <>
            <div class={`mt-2 flex flex-wrap gap-3 ${dim}`}>
              <button type="button" class="h-11 border border-ink px-4 disabled:opacity-40" disabled={searching || away} onClick={() => void bookoo({ search: true }, "")}>
                {searching ? "Searching" : "Search"}
              </button>
              {scale && (
                <button type="button" class="h-11 border border-ink px-4 disabled:opacity-40" disabled={away} onClick={() => void bookoo({ forget: true }, "Scale forgotten")}>
                  Forget scale
                </button>
              )}
            </div>
            {/* The scales a search found, but the one paired already, named above. */}
            {(b?.found ?? []).some((f) => !scale.startsWith(f.address)) && (
              <ul class={`mt-2 ${dim}`}>
                {b!.found.filter((f) => !scale.startsWith(f.address)).map((f) => {
                  return (
                    <li key={f.address} class="flex min-h-11 flex-wrap items-center justify-between gap-x-4 border-t border-rule py-1">
                      <span>
                        {f.name}
                        <span class="block text-small text-ink-2 tabular-nums">{f.address}</span>
                      </span>
                      <button type="button" class="h-11 border border-ink px-4 disabled:opacity-40" disabled={away} onClick={() => void bookoo({ pair: { address: f.address, type: f.type, name: f.name } }, `${f.name} paired`)}>
                        Pair
                      </button>
                    </li>
                  );
                })}
              </ul>
            )}
            {!searching && b && b.found.length === 0 && !scale && <p class="mt-2 text-small text-ink-2">Wake the scale, then search. A scale held by the Data S is not found.</p>}
          </>
        ) : (
          <p class="mt-1 text-small text-ink-2">Turn Grind by Sync with the scale on to search for one.</p>
        )}
      </div>

      <Row label="Grind by Sync" hint="Each shot's brew time on the scale moves its recipe's next distance, for a recipe with its own Grind by Sync on. On, it turns the Data S's Apply to recipe off" status="Bookoo.GbsEnabled">
        <Switch label="Grind by Sync with the scale" checked={gbs} onChange={(x) => void save("Bookoo.GbsEnabled", x)} />
      </Row>
      <Row label="Largest change" hint="A larger change from one shot is cut to this" status="Bookoo.MaxChangeUm">
        <Quantity label="Largest change" keyName="Bookoo.MaxChangeUm" least={1} most={50} unit="µm" />
      </Row>
      <Tolerance />
      <LastShot b={b} />
    </section>
  );
}

// The stock's "GbS Brew Time Tolerance" (Gbs.Algo.PreventAgsaBrewtimeRange_ms, its Small, Medium, Large and Off as
// 2, 4, 6 s and 0 [firmware]): a shot whose brew time is nearer its recipe's than this, either way, moves nothing
// (../../../grinding/gbs.hpp's adjust). Only the scale's Grind by Sync reads it (../../../control/bookoo.cpp). Its
// words are the panel's own row's too; a value off the list is said in seconds.
const tolerances = [
  { value: 0, name: "Off" },
  { value: 2000, name: "2 s" },
  { value: 4000, name: "4 s" },
  { value: 6000, name: "6 s" },
];
function Tolerance() {
  const ms = Number(v("Gbs.Algo.PreventAgsaBrewtimeRange_ms") || 0);
  const named = tolerances.some((t) => t.value === ms);
  const hint = "A shot this close to the recipe's brew time leaves the burrs where they are";
  return (
    <Row wide label="No change within" hint={values.value && !named ? `${hint}. Now ${(ms / 1000).toFixed(1)} s` : hint} status="Gbs.Algo.PreventAgsaBrewtimeRange_ms">
      <Choice label="No change within" options={tolerances} value={values.value ? ms : null} onChange={(x) => void save("Gbs.Algo.PreventAgsaBrewtimeRange_ms", x)} />
    </Row>
  );
}

// The last shot the scale gave, and what the stock's rule made of it; the dose waiting for its shot.
function LastShot({ b }: { b: Bookoo | null }) {
  const s = b?.last_shot;
  const [word, tone] = s ? (shotBecame[s.state] ?? [capital(s.state), "text-ink-2"]) : ["", ""];
  return (
    <div class="border-t border-rule py-3">
      <div class="flex flex-wrap items-baseline justify-between gap-x-6">
        <h3 class={heading}>Last shot</h3>
        <p class="text-small text-ink-2">{s ? when(new Date(s.at)) : ""}</p>
      </div>
      {!state.value ? (
        <p class="invisible mt-1 font-figure text-title">0</p>
      ) : !s ? (
        <p class="mt-1 text-ink-2">None since the grinder started.</p>
      ) : (
        <>
          <p class="mt-1 flex flex-wrap items-baseline gap-x-8 font-figure tabular-nums">
            <span>
              <span class="text-title">{one(s.brew_s)}</span> <span class="text-ink-2">s</span>
            </span>
            <span>
              <span class="text-title">{one(s.weight_g)}</span> <span class="text-ink-2">g</span>
            </span>
            {s.target_s != null && <span class="text-ink-2">against {one(s.target_s)} s</span>}
          </p>
          <p class="mt-1">
            {s.recipe ? nameOf(s.recipe) : "No recipe"}
            {s.from_um != null && (
              <span class="tabular-nums">
                , {s.from_um}
                {s.to_um != null && s.to_um !== s.from_um ? <> <span class="text-ink-2">to</span> {s.to_um}</> : null} <span class="text-ink-2">µm</span>
              </span>
            )}
            <span class={tone}>. {word}</span>
          </p>
          <p class="text-small text-ink-2">
            {/* coffee-bookoo's words for its end (bookoo/shot.hpp): "timer stopped", "weight settled", "cup removed". */}
            {[s.end ? capital(s.end) : "", s.why ? capital(s.why) : s.state === "kept" ? "Within the tolerance, or the rule moved nothing" : ""].filter(Boolean).join(". ")}
          </p>
        </>
      )}
      {b?.pending && (
        <p class="mt-2 text-small">
          Waiting for the shot of {nameOf(b.pending.recipe)}, ground at <span class="tabular-nums">{one(b.pending.dd_um)} µm</span>.
        </p>
      )}
    </div>
  );
}
