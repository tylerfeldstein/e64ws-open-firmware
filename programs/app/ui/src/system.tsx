// The System page: the grinder's information as the panel's Info menu has it (../../../screen/info.cpp: Machine Info,
// Release Notes, Burr Health) [firmware], its clock, a copy of its database, and its restart.
//
// PICTURE  the discs' use, the one large figure, on the panel's health bar: the one thing here about the grinder's state
// FIGURES  disc use in h of 250 h; the time, hh:mm:ss, ticking, in the grinder's zone
// LAYOUT   390: burr health, the information as ruled rows, date and time, the actions, the release notes
//          720: the same, each row's name in a column of its own
//          1280: burr health, information and the time on the left; the actions and the release notes on the right
// STATES   loading: the rows standing, empty; the link down: values dimmed, one line; grinding or the discs moving: the
//          restart held, said why; restart asked, restarting (the link down, waiting), back; refused, in the grinder's
//          words; no release notes; a serial number not known
// WORDS    "Download the database", "Restart the grinder" then "Restart it", "Install new firmware on the Firmware page"; "Restarting", "Restarted"
import type { ComponentChildren } from "preact";
import { signal, useSignal, useSignalEffect } from "@preact/signals";
import { info, link, read, reboot, state } from "./api";
import { go } from "./route";
import type { GrinderInfo } from "./types";
import { Figure, one } from "./ui/figure";

// {"get":"counters"} (../../../control/records.cpp).
interface Counters {
  counters: { discUsageTime100ms?: number; motorRunsCount?: number; motorTime100ms?: number; powerOnCycles?: number };
  disc_health: number;
  disc_life_100ms: number;
}

// {"get":"clock"} (../../../control/clock.hpp): local and UTC as YYYY-MM-DDTHH:MM:SS.
interface Clock {
  local: string;
  utc: string;
  zone: string;
  synchronized: boolean;
}

// The restart, kept across a change of page: asked, sent, the link seen down, and back.
type Restart = "idle" | "asking" | "sending" | "waiting" | "down" | "back" | "late";
const restart = signal<Restart>("idle");
const refused = signal("");
let restartAt = 0;

const hours = (tenths: number) => one(tenths / 36000);

export function System() {
  const counters = useSignal<Counters | null>(null);
  const clock = useSignal<{ c: Clock; at: number } | null>(null);
  const ampm = useSignal(false);

  useSignalEffect(() => {
    let stop = false;
    const poll = async () => {
      const [k, c] = await Promise.all([read<Counters>("counters"), read<Clock>("clock")]);
      if (stop) return;
      if (k) counters.value = k;
      if (c) clock.value = { c, at: Date.now() };
    };
    void read<{ settings: Record<string, string> }>("settings").then((s) => (ampm.value = s?.settings["System.UseAmPm"] === "true"));
    void poll();
    const timer = setInterval(() => void poll(), 30000);
    return () => {
      stop = true;
      clearInterval(timer);
    };
  });

  const down = link.value !== "open";
  return (
    <div class={down && restart.value === "idle" ? "opacity-50" : ""}>
      <h1 class="sr-only">System</h1>
      {down && restart.value === "idle" && <p class="mb-4 text-orange">The grinder does not answer. The values are the last it gave.</p>}
      <div class="grid gap-x-12 lg:grid-cols-2">
        <div>
          <Burrs k={counters.value} />
          <About i={info.value} />
          <Time v={clock.value} ampm={ampm.value} />
        </div>
        <div class="max-lg:mt-6">
          <Actions />
          <Notes i={info.value} />
        </div>
      </div>
    </div>
  );
}

function Row({ name, children }: { name: string; children: ComponentChildren }) {
  return (
    <div class="grid grid-cols-[7.5rem_minmax(0,1fr)] gap-x-4 border-t border-rule py-3 sm:grid-cols-[10rem_minmax(0,1fr)] sm:gap-x-6">
      <dt class="text-ink-2">{name}</dt>
      <dd class="wrap-anywhere">{children}</dd>
    </div>
  );
}

// Machine Info.
function About({ i }: { i: GrinderInfo | null }) {
  return (
    <section class="mt-6">
      <h2 class="sr-only">Machine info</h2>
      <dl class={i ? "" : "invisible"}>
        <Row name="Software version">{i?.software_version || <span class="text-ink-2">Not known</span>}</Row>
        <Row name="Grinder serial">{i?.grinder_sn || <span class="text-ink-2">Not known</span>}</Row>
        <Row name="Board serial">{i?.hmi_sn || <span class="text-ink-2">Not known</span>}</Row>
      </dl>
    </section>
  );
}

// Release Notes: the version's own words.
function Notes({ i }: { i: GrinderInfo | null }) {
  const notes = i?.release_notes ?? "";
  return (
    <section class="mt-6 border-t border-rule pt-4">
      <h2 class="text-ink-2">Release notes</h2>
      {notes ? <p class="mt-2 whitespace-pre-line">{notes}</p> : <p class={`mt-2 text-ink-2 ${i ? "" : "invisible"}`}>This version has no release notes.</p>}
    </section>
  );
}

// Burr Health: the panel's bar, the discs' use of their 250 hours (BurrHealtBar.qml), at least 1%.
function Burrs({ k }: { k: Counters | null }) {
  const used = k?.counters.discUsageTime100ms ?? 0;
  const life = k?.disc_life_100ms ?? 9000000;
  const share = Math.min(1, Math.max(0, k?.disc_health ?? 0));
  const worn = share >= 1;
  return (
    <section class="border-t border-rule pt-4">
      <h2 class="flex items-baseline justify-between gap-4 text-ink-2">
        Burr health
        {k && <span class={worn ? "text-orange" : ""}>{worn ? "Due for new discs" : `${Math.round(share * 100)}% used`}</span>}
      </h2>
      <p class={`mt-2 flex items-baseline gap-2 font-figure ${k ? "" : "invisible"}`}>
        <Figure class="text-title" value={hours(used)} />
        <span class="text-ink-2">h of {Math.round(life / 36000)} h</span>
      </p>
      <div
        class="mt-3 h-2 bg-bar-ground"
        role="meter"
        aria-label="Burr use"
        aria-valuemin={0}
        aria-valuemax={100}
        aria-valuenow={Math.round(share * 100)}
      >
        <div class={`h-full ${worn ? "bg-orange" : "bg-bar"}`} style={{ width: k ? `${share * 100}%` : "0%" }} />
      </div>
      <p class="mt-2 text-small text-ink-2">The discs' grinding time, set back to 0 when new discs are fitted.</p>
    </section>
  );
}

// The date and time: the grinder's clock, ticking from its last reading.
function Time({ v, ampm }: { v: { c: Clock; at: number } | null; ampm: boolean }) {
  const now = useSignal(Date.now());
  useSignalEffect(() => {
    const timer = setInterval(() => (now.value = Date.now()), 1000);
    return () => clearInterval(timer);
  });
  let date = "";
  let time = "";
  if (v) {
    // The local time as a UTC instant, so the browser's own zone plays no part.
    const t = new Date(Date.parse(`${v.c.local}Z`) + Math.max(0, now.value - v.at));
    date = t.toLocaleDateString([], { timeZone: "UTC", day: "numeric", month: "long", year: "numeric" });
    const h = t.getUTCHours();
    const ms = `${String(t.getUTCMinutes()).padStart(2, "0")}:${String(t.getUTCSeconds()).padStart(2, "0")}`;
    time = ampm ? `${h % 12 || 12}:${ms} ${h < 12 ? "AM" : "PM"}` : `${String(h).padStart(2, "0")}:${ms}`;
  }
  return (
    <section class="mt-6 border-t border-rule pt-4">
      <h2 class="flex items-baseline justify-between gap-4 text-ink-2">
        Date and time
        {v && <span class={v.c.synchronized ? "" : "text-orange"}>{v.c.synchronized ? "From the internet" : "Not synchronized"}</span>}
      </h2>
      <p class={`mt-2 ${v ? "" : "invisible"}`}>
        <Figure value={time || "00:00:00"} /> <span class="text-ink-2">{v?.c.zone ?? ""}</span>
      </p>
      <p class={v ? "" : "invisible"}>{date || "0"}</p>
    </section>
  );
}

// The firmware, the database's copy, and the restart.
function Actions() {
  const s = state.value;
  const busy = s?.grinding || s?.moving;
  const r = restart.value;

  // The restart followed by the link: down, then open again; told after 3 minutes when it has not come back.
  useSignalEffect(() => {
    const l = link.value;
    if ((restart.value === "waiting" || restart.value === "late") && l !== "open") restart.value = "down";
    else if ((restart.value === "down" || restart.value === "late") && l === "open") restart.value = "back";
  });
  useSignalEffect(() => {
    if (restart.value !== "down" && restart.value !== "waiting") return;
    const timer = setTimeout(() => {
      if (restart.value === "down" || restart.value === "waiting") restart.value = "late";
    }, Math.max(0, restartAt + 180000 - Date.now()));
    return () => clearTimeout(timer);
  });

  const send = async () => {
    restart.value = "sending";
    refused.value = "";
    const a = await reboot().catch(() => ({ ok: false, message: "The grinder did not answer" }));
    if (a.ok) {
      restartAt = Date.now();
      restart.value = "waiting";
    } else {
      refused.value = a.message;
      restart.value = "idle";
    }
  };

  const restarting = r === "sending" || r === "waiting" || r === "down" || r === "late";
  const line =
    r === "asking"
      ? "The grinder restarts. This page loses it for about a minute, then reconnects by itself."
      : r === "waiting" || r === "sending"
        ? "Restarting. This page loses the grinder for about a minute, then reconnects by itself."
        : r === "down"
          ? "Restarting. Waiting for the grinder."
          : r === "late"
            ? "The grinder has not come back in 3 minutes. Look at its screen."
            : r === "back"
              ? "Restarted."
              : "A restart takes about a minute.";

  return (
    <section class="grid gap-4 border-t border-rule pt-4" aria-live="polite">
      <h2 class="text-ink-2">The grinder</h2>
      <div class="grid gap-2">
        <a
          href="/update"
          class="inline-flex min-h-11 items-center justify-self-start underline underline-offset-4"
          onClick={(e) => {
            if (e.metaKey || e.ctrlKey || e.shiftKey) return;
            e.preventDefault();
            go("/update");
          }}
        >
          Install new firmware on the Firmware page
        </a>
      </div>
      <div class="grid gap-2 border-t border-rule pt-4">
        <p>A copy of the grinder's database: its recipes, portafilters, settings and logs, as one file.</p>
        <a href="/api/system/database" download class="grid h-11 place-items-center border border-ink px-4 sm:justify-self-start">
          Download the database
        </a>
      </div>
      <div class="grid gap-2 border-t border-rule pt-4">
        <p class={r === "asking" || r === "late" ? "text-orange" : r === "back" ? "text-mint" : ""}>{line}</p>
        {refused.value && <p class="text-red">{refused.value}</p>}
        {busy && !restarting && <p class="text-ink-2">{s?.grinding ? "The grinder is grinding." : "The discs are moving."} It can restart once they stop.</p>}
        <div class="grid gap-3 sm:flex">
          <button
            type="button"
            class={`h-11 px-4 disabled:opacity-40 border ${r === "asking" ? "border-red text-red" : "border-ink"}`}
            disabled={!!busy || restarting || link.value !== "open"}
            onClick={() => {
              if (r === "asking") void send();
              else {
                refused.value = "";
                restart.value = "asking";
              }
            }}
          >
            {r === "asking" ? "Restart it" : restarting ? "Restarting" : "Restart the grinder"}
          </button>
          {r === "asking" && (
            <button type="button" class="h-11 border border-ink px-4" onClick={() => (restart.value = "idle")}>
              Cancel
            </button>
          )}
        </div>
      </div>
    </section>
  );
}
