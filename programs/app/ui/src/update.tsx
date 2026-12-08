// The firmware page: the grinder's two slots, and a new firmware package uploaded and installed into the slot that is
// not running, as the stock's page does it (stock index.php "Firmware update", upload_swu.php [firmware]).
//
// PICTURE  the two slots side by side, the running one's version large; during an update, its four steps as one track, the
//          step under way filling, its figure (the upload's percent, else the time it has taken) drawn large
// FIGURES  the version running and the package's, MB sent of MB, percent, minutes and seconds
// LAYOUT   one column of 720 px at most: the slots one beside the other, then the package or the update under way;
//          at 390 the track as four rows, the buttons stacked
// STATES   loading: the slots standing with no versions; nothing chosen; a package newer, the same, older, not ours;
//          grinding; uploading; checking; installing; restarting, the link down; updated; failed; rolled back
// WORDS    "Choose a package", "Install V…", "Cancel upload"; the grinder's own reasons as it gives them
import { signal, useSignal, useSignalEffect } from "@preact/signals";
import { useRef } from "preact/hooks";
import { auth, info, link, loadInfo, packageVersion, state, updateStatus, uploadAndInstall, versionNumber } from "./api";
import type { UpdateStatus } from "./types";
import { Figure } from "./ui/figure";
import { SignIn } from "./ui/sign-in";

const status = signal<UpdateStatus | null>(null);
const refresh = async () => {
  status.value = await updateStatus();
};

// The upload as this page sends it: bytes sent of all; null while it sends none.
const sending = signal<{ sent: number; total: number } | null>(null);
let cancel = false;

const steps = ["Upload", "Check", "Install", "Restart"];

// coffee-update's state (the stock's names) as a step of the track, and how it ended.
function stepOf(name: string): { step: number; end?: "done" | "failed" | "back" } {
  switch (name) {
    case "UPLOAD_STARTED":
    case "UPLOAD_IN_PROGRESS":
      return { step: 0 };
    case "UPLOAD_FAILED":
    case "TIMEOUT":
      return { step: 0, end: "failed" };
    case "UPLOAD_COMPLETED":
    case "EVALUATE_PACKAGE":
      return { step: 1 };
    case "PACKAGE_FAILED":
    case "PACKAGE_NO_UPGRADE":
      return { step: 1, end: "failed" };
    case "UNPACK_ROOTFS":
      return { step: 2 };
    case "UNPACK_ROOTFS_FAILED":
    case "UPDATE_FAILED":
      return { step: 2, end: "failed" };
    case "UPDATE_COMPLETED":
    case "REBOOT":
      return { step: 3 };
    case "UPDATE_CONFIRMED":
      return { step: 4, end: "done" };
    case "ROLLED_BACK":
      return { step: 3, end: "back" };
    default:
      return { step: -1 };
  }
}

const slotOf = (device: string) => (device.endsWith("p4") ? "A" : device.endsWith("p5") ? "B" : "");
const mb = (bytes: number) => (bytes / 1048576).toFixed(1);
const clock = (s: number) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, "0")}`;

export function Update() {
  // The slots at the page's opening, and again each time the grinder answers after it did not: after a restart.
  useSignalEffect(() => {
    if (link.value === "open") void refresh();
  });

  const st = status.value;
  const version = info.value?.software_version ?? st?.version ?? "";
  const server = state.value?.update.state ?? null;
  const at = sending.value ? { step: 0 } : server ? stepOf(server.state) : { step: -1 };
  const busy = sending.value !== null || (at.step >= 0 && !at.end);
  const running = st ? slotOf(st.root) : "";
  const other = st ? slotOf(st.other) : "";

  return (
    <div class="max-w-180">
      <h1 class="sr-only">Firmware</h1>
      <Slots st={st} version={version} />
      {state.value?.grinding && <p class="mt-4 text-orange">The grinder is grinding. It can be updated once the grind ends.</p>}
      {auth.value && !auth.value.signed_in ? (
        <div class="mt-8">
          <SignIn why="Installing firmware is for the admin." />
        </div>
      ) : busy ? <Track at={at} reason={server?.errorReason ?? ""} other={other} /> : <Choose version={version} other={other} running={running} last={st ? server : null} />}
    </div>
  );
}

// The two slots: the running one's version drawn large, the other's beside it, the one an update would replace.
function Slots({ st, version }: { st: UpdateStatus | null; version: string }) {
  const otherVersion = !st ? "" : st.other_version === "stock" ? "The stock system" : st.other_version || "None of ours";
  return (
    <section class="grid grid-cols-[minmax(0,3fr)_minmax(0,2fr)] gap-x-6 border-t border-rule pt-4">
      <div>
        <h2 class="text-ink-2">
          Running, slot <span class="text-ink">{st ? slotOf(st.root) : ""}</span>
        </h2>
        <p class={`mt-1 font-figure text-title wrap-anywhere ${st ? "" : "invisible"}`}>{version || "Not known"}</p>
      </div>
      <div>
        <h2 class="text-ink-2">
          Fallback, slot <span class="text-ink">{st ? slotOf(st.other) : ""}</span>
        </h2>
        <p class={`mt-1 wrap-anywhere ${st ? "" : "invisible"}`}>{otherVersion || "0"}</p>
      </div>
    </section>
  );
}

// Nothing under way: the last update's end, until a package is chosen, and the package to choose.
function Choose({ version, other, running, last }: { version: string; other: string; running: string; last: { state: string; errorReason: string } | null }) {
  const file = useSignal<File | null>(null);
  const fileVersion = useSignal<string | null>(null);
  const dragging = useSignal(false);
  const refused = useSignal("");

  const take = async (f: File | undefined) => {
    if (!f) return;
    file.value = f;
    refused.value = "";
    fileVersion.value = await packageVersion(f);
  };

  const ended = last && !file.value && version ? stepOf(last.state) : null;
  const f = file.value;
  const v = fileVersion.value;
  const newer = v && version ? (versionNumber(v) ?? 0) - (versionNumber(version) ?? 0) : null;
  const grinding = state.value?.grinding ?? false;
  const verdict = !f
    ? null
    : !v
      ? { ok: false, text: "This is not a firmware package of this grinder. Choose a coffee.swu built for the E64 WS.", tone: "text-red" }
      : newer !== null && newer < 0
        ? { ok: false, text: `Older than ${version}, which runs now. The grinder installs only the same version or a newer one.`, tone: "text-red" }
        : newer === 0
          ? { ok: true, text: "The version that runs now. It can be installed again.", tone: "text-ink-2" }
          : { ok: true, text: `Newer than ${version}, which runs now.`, tone: "text-mint" };

  const install = async () => {
    if (!f) return;
    cancel = false;
    refused.value = "";
    sending.value = { sent: 0, total: f.size };
    const answer = await uploadAndInstall(f, (sent) => (sending.value = { sent, total: f.size }), () => cancel);
    sending.value = null;
    if (!answer.ok) refused.value = answer.message;
    else file.value = null;
  };

  return (
    <section class="mt-8">
      {ended?.end === "done" && <p class="mb-4 text-mint">Updated. The grinder runs {version} from slot {running}.</p>}
      {ended?.end === "back" && <p class="mb-4 text-orange">{last?.errorReason || "The new system did not start, so the grinder went back to the slot it had."}</p>}
      {ended?.end === "failed" && <p class="mb-4 text-red">The last update stopped: {last?.errorReason || "no reason given"}.</p>}
      {refused.value && <p class="mb-4 text-red">{refused.value}</p>}

      <div
        class={`border p-4 sm:p-6 ${dragging.value ? "border-mint" : "border-rule"}`}
        onDragOver={(e) => {
          e.preventDefault();
          dragging.value = true;
        }}
        onDragLeave={() => (dragging.value = false)}
        onDrop={(e) => {
          e.preventDefault();
          dragging.value = false;
          void take(e.dataTransfer?.files[0]);
        }}
      >
        <h2 class="text-ink-2">New firmware</h2>
        {f ? (
          <div class="mt-2">
            {v && <p class="font-figure text-title">{v}</p>}
            <p class={`wrap-anywhere ${v ? "mt-1 text-ink-2" : ""}`}>
              {f.name}, {mb(f.size)} MB
            </p>
            {verdict && <p class={`mt-2 ${verdict.tone}`}>{verdict.text}</p>}
          </div>
        ) : (
          <p class="mt-2">Choose the .swu package, or drop it here.</p>
        )}
        <div class="mt-4 grid gap-3 sm:flex">
          {f && verdict?.ok && (
            <button
              type="button"
              class="h-11 bg-ink px-4 text-ground disabled:opacity-40"
              disabled={grinding || link.value !== "open"}
              onClick={() => void install()}
            >
              Install into slot {other}
            </button>
          )}
          <label class="grid h-11 cursor-pointer place-items-center border border-ink px-4 focus-within:outline-2 focus-within:outline-mint">
            {f ? "Choose another" : "Choose a package"}
            <input type="file" accept=".swu,application/octet-stream" class="sr-only" onChange={(e) => void take((e.target as HTMLInputElement).files?.[0])} />
          </label>
        </div>
        {f && verdict?.ok && (
          <p class="mt-3 text-small text-ink-2">
            Slot {running} stays as it is. If slot {other} does not start, the grinder goes back to it by itself.
          </p>
        )}
      </div>
    </section>
  );
}

// An update under way: the four steps, the one under way with its figure.
function Track({ at, reason, other }: { at: { step: number; end?: string }; reason: string; other: string }) {
  const since = useRef({ step: at.step, t: Date.now() });
  const now = useSignal(Date.now());
  useSignalEffect(() => {
    const timer = setInterval(() => (now.value = Date.now()), 1000);
    return () => clearInterval(timer);
  });
  if (since.current.step !== at.step) since.current = { step: at.step, t: Date.now() };
  const up = sending.value;
  const percent = up ? Math.floor((up.sent / up.total) * 100) : (state.value?.update.state?.progress ?? 0);
  const restarting = at.step === 3;
  const lines = [
    up ? `${mb(up.sent)} of ${mb(up.total)} MB sent` : "The package is going to the grinder",
    "The grinder checks the package: its signature, that it is for this grinder, and that it is not older",
    `Written into slot ${other}. The running slot is not touched`,
    link.value === "open" ? `The grinder restarts into slot ${other}` : `The grinder is restarting into slot ${other}. This page reconnects by itself`,
  ];

  return (
    <section class="mt-8 border-t border-rule pt-4" aria-live="polite">
      <h2 class="flex items-baseline justify-between gap-4 text-ink-2">
        <span>
          Updating: <span class="text-ink">{steps[at.step]}</span>
        </span>
        {reason && <span class="text-red">{reason}</span>}
      </h2>
      <p class="mt-2 font-figure text-figure">
        {at.step === 0 ? (
          <>
            <Figure value={String(percent)} />
            <span class="ml-2 text-title text-ink-2">%</span>
          </>
        ) : (
          <Figure value={clock(Math.max(0, now.value - since.current.t) / 1000)} />
        )}
      </p>
      <p class="mt-2">{lines[at.step]}</p>

      <ol class="mt-6 grid gap-3 sm:grid-cols-4">
        {steps.map((name, i) => {
          const done = i < at.step;
          const current = i === at.step;
          const fill = done ? "100%" : current && i === 0 ? `${percent}%` : current ? "100%" : "0%";
          return (
            <li key={name} class="max-sm:grid max-sm:grid-cols-[6rem_minmax(0,1fr)] max-sm:items-center max-sm:gap-3">
              <span class={current ? "text-ink" : "text-ink-2"}>{name}</span>
              <div class="h-1 bg-bar-ground sm:mt-2">
                <div class={`h-full ${done ? "bg-ink" : "bg-mint"} ${current && i > 0 ? "opacity-60" : ""}`} style={{ width: fill }} />
              </div>
            </li>
          );
        })}
      </ol>

      {up && (
        <button type="button" class="mt-6 h-11 border border-ink px-4" onClick={() => (cancel = true)}>
          Cancel upload
        </button>
      )}
      {restarting && link.value !== "open" && <p class="mt-6 text-ink-2">Waiting for the grinder.</p>}
      {at.step > 0 && !up && <p class="mt-6 text-small text-ink-2">Leaving this page does not stop the update.</p>}
      <Reload />
    </section>
  );
}

// After the restart the grinder runs another version: its information is read again when the link comes back.
function Reload() {
  useSignalEffect(() => {
    if (link.value === "open") void loadInfo();
  });
  return null;
}
