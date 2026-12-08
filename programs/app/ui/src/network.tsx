// The Network page: the grinder's Wi-Fi, as the panel's Connectivity menu has it (../../../screen/connectivity.cpp:
// WifiSettingsMenu, WifiConnectionWizard, ConnectivityDiagnosisMenu) and as the stock's wifi.php offered it on the web
// [firmware], asked of the control program (../../../control/network.hpp). No password is ever read
// back: the grinder does not give one.
//
// PICTURE  the network the grinder is on, its name large, the state beside it in its colour: Connected in mint,
//          Connecting in orange, Failed in red, Off in grey
// FIGURES  signal in dBm, with the panel's four steps; IP and MAC addresses
// LAYOUT   390: the connection, the diagnosis, the networks, the Wi-Fi switch and reset, one column of ruled rows
//          720: the same, each row's name in a column of its own
//          1280: the connection and the diagnosis on the left, the networks and the switch on the right; with the
//          Wi-Fi off, one column of 720 px, the switch under the state
// STATES   loading: the rows standing, empty; the link down: values dimmed, one line; Wi-Fi off; connecting; failed;
//          access point; scanning; no networks found; a change refused, in the grinder's words; each change that may
//          cut this page off from the grinder warned of before it is made
// WORDS    "Connect to S", "Scan again", "A network not listed", "Turn Wi-Fi off" then "Turn it off", "Turn Wi-Fi on",
//          "Reset the Wi-Fi" then "Reset it"; "No networks found"
import type { ComponentChildren } from "preact";
import { signal, useSignal, useSignalEffect } from "@preact/signals";
import { change, link, read } from "./api";

// {"get":"network"}, ConnectivityManager's properties (../../../control/network.hpp).
interface NetworkStatus {
  enabled: boolean;
  mode: string; // "Off", "Accesspoint", "Station", "AP/Station", "unknown"
  state: number; // 0 Off, 1 Disconnected, 2 Connecting, 3..6 Connected by the signal
  connected: boolean;
  gateway_lost: boolean; // the station's gateway stopped answering: the network carries nothing
  rssi: number;
  ap_ssid: string;
  ap_ip: string;
  ap_mac: string;
  sta_ssid: string;
  sta_ip: string;
  sta_mac: string;
  scan_running: boolean;
  scan: { ssid: string; rssi: number }[];
  ip_eth0: string;
  applying: boolean;
}

// {"get":"network_diagnosis"}: ConnectivityDiagnosis's, the cloud's left out (ours has none).
interface Diagnosis {
  gateway_ip: string;
  gateway_available: boolean;
  internet_available: boolean;
  clock: { known: boolean; utc: string; ntp: string; from_user: boolean };
}

type Tone = "mint" | "orange" | "red" | "ink-2" | "";
const toneClass: Record<Tone, string> = { mint: "text-mint", orange: "text-orange", red: "text-red", "ink-2": "text-ink-2", "": "" };

// wifiStateString (connectivity.cpp) [firmware], in its colour.
const stateWord = (n: NetworkStatus): { word: string; tone: Tone } =>
  !n.enabled || n.state === 0
    ? { word: "Off", tone: "ink-2" }
    : n.state === 1
      ? { word: "Failed", tone: "red" }
      : n.state === 2
        ? { word: "Connecting", tone: "orange" }
        : { word: "Connected", tone: "mint" };

const modeWord: Record<string, string> = {
  Off: "Off",
  Accesspoint: "Access point: the grinder's own network",
  Station: "Station: on your network",
  "AP/Station": "Access point and station",
};

// The panel's steps of the signal (control/network.cpp: −55, −67 and −75 dBm), as 1 to 4 bars.
const bars = (rssi: number) => (rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -75 ? 2 : 1);
const dbm = (rssi: number) => `${rssi < 0 ? "−" : ""}${Math.abs(rssi)} dBm`;

const field = "h-11 w-full border border-ink-2 bg-ground px-3 text-body text-ink focus-visible:border-ink";
const button = "h-11 px-4 disabled:opacity-40 sm:justify-self-start";
const where = "the grinder's screen: Menu, Connectivity, WiFi Settings";

// The last reading failed: the control program, or the grinder, did not answer.
const lost = signal(false);
const unreachable = () => link.value !== "open" || lost.value;

export function Network() {
  const net = useSignal<NetworkStatus | null>(null);
  const diag = useSignal<Diagnosis | null>(null);

  // As the panel asks: the network every second or two, the diagnosis every 2 s; one scan at the opening.
  useSignalEffect(() => {
    let stop = false;
    let scanned = false;
    const poll = async () => {
      const [n, d] = await Promise.all([read<NetworkStatus>("network"), read<Diagnosis>("network_diagnosis")]);
      if (stop) return;
      lost.value = !n;
      if (n) net.value = n;
      if (d) diag.value = d;
      if (n?.enabled && !scanned) {
        scanned = true;
        void change("wifi_scan", { on: true });
      }
    };
    void poll();
    const timer = setInterval(() => void poll(), 2000);
    return () => {
      stop = true;
      clearInterval(timer);
      void change("wifi_scan", { on: false });
    };
  });

  const n = net.value;
  const down = unreachable();
  // Whether this page reaches the grinder over its Wi-Fi: by the address it was opened at; null when the address
  // does not say (a name, or a forwarded port).
  const host = location.hostname;
  const overWifi = !n ? null : host === n.sta_ip || host === n.ap_ip ? true : host === n.ip_eth0 ? false : null;

  return (
    <>
      <h1 class="sr-only">Network</h1>
      {down && <p class="mb-4 text-orange">The grinder does not answer. The values are the last it gave.</p>}
      <div class={`grid gap-x-12 ${n && !n.enabled ? "max-w-180" : "lg:grid-cols-2"} ${down && n ? "opacity-50" : ""}`}>
        <div>
          <Connection n={n} />
          <Diagnose n={n} d={diag.value} />
        </div>
        <div class={n && !n.enabled ? "mt-6" : "max-lg:mt-6"}>
          {n?.enabled && <Networks n={n} overWifi={overWifi} refresh={(next) => (net.value = next)} />}
          <Switch n={n} overWifi={overWifi} />
        </div>
      </div>
    </>
  );
}

// A row: its name, and beside or under it what it holds.
function Row({ name, children, tone = "", help }: { name: string; children: ComponentChildren; tone?: Tone; help?: string }) {
  return (
    <div class="grid grid-cols-[7.5rem_minmax(0,1fr)] gap-x-4 border-t border-rule py-3 sm:grid-cols-[10rem_minmax(0,1fr)] sm:gap-x-6">
      <dt class="text-ink-2">{name}</dt>
      <dd class="wrap-anywhere">
        <span class={toneClass[tone]}>{children}</span>
        {help && <span class="mt-1 block text-small text-ink-2">{help}</span>}
      </dd>
    </div>
  );
}

function Bars({ n, of = 4 }: { n: number; of?: number }) {
  return (
    <svg class="inline-block h-4 w-5 align-[-0.125rem]" viewBox="0 0 20 16" aria-hidden="true">
      {Array.from({ length: of }, (_, i) => (
        <rect key={i} x={i * 5} y={12 - i * 4} width="3" height={4 + i * 4} class={i < n ? "fill-ink" : "fill-bar-ground"} />
      ))}
    </svg>
  );
}

// The connection now: WifiSettingsMenu's rows.
function Connection({ n }: { n: NetworkStatus | null }) {
  const s = n ? stateWord(n) : null;
  const ap = n?.mode === "Accesspoint";
  const name = !n ? "" : !n.enabled ? "Wi-Fi off" : ap ? n.ap_ssid || "The grinder's own network" : n.sta_ssid || "No network";
  const ip = !n ? "" : ap ? n.ap_ip : n.sta_ip;
  const mac = !n ? "" : ap ? n.ap_mac : n.sta_mac;
  const on = n?.enabled ?? false;
  return (
    <section class="border-t border-rule pt-4">
      <h2 class="flex items-baseline justify-between gap-4 text-ink-2">
        Wi-Fi
        {s && n?.enabled && <span class={toneClass[s.tone]}>{s.word}</span>}
      </h2>
      <p class={`mt-2 mb-4 font-figure text-title wrap-anywhere ${n ? "" : "invisible"}`}>{name || "0"}</p>
      <dl>
        {(on || !n) && <Row name="Mode">{n ? (modeWord[n.mode] ?? "Not set") : ""}</Row>}
        {on && <Row name="IP address">{ip || "None yet"}</Row>}
        {on && mac && <Row name="MAC address">{mac}</Row>}
        {on && n?.connected && !ap && (
          <Row name="Signal">
            <span class="tabular-nums">{dbm(n.rssi)}</span> <Bars n={Math.max(0, n.state - 2)} />
          </Row>
        )}
        {n?.ip_eth0 && <Row name="Cable IP">{n.ip_eth0}</Row>}
      </dl>
    </section>
  );
}

// ConnectivityDiagnosisMenu's rows and their help, the cloud's left out: ours has none.
function Diagnose({ n, d }: { n: NetworkStatus | null; d: Diagnosis | null }) {
  if (!n?.enabled) return null;
  const router = "If it stays so, check the Wi-Fi router.";
  const ap = n.mode === "Accesspoint";
  const ntp: Record<string, { word: string; tone: Tone }> = {
    Success: { word: "Synchronized", tone: "mint" },
    Ongoing: { word: "Synchronizing", tone: "orange" },
    Off: { word: "Off", tone: "orange" },
    Failed: { word: "Failed", tone: "red" },
  };
  const t = d ? (ntp[d.clock.ntp] ?? { word: "Not known", tone: "red" as Tone }) : null;
  return (
    <section class="mt-6 border-t border-rule pt-4">
      <h2 class="text-ink-2">Diagnosis</h2>
      <dl class={`mt-2 ${d ? "" : "invisible"}`}>
        {ap && <Row name="Internet" tone="orange" help="The internet needs the grinder on your network, as a station.">None: the grinder is an access point</Row>}
        {n.state === 1 && n.gateway_lost && (
          <Row name="Status" tone="red" help="The router stopped answering the grinder. Turn the grinder off and on again.">Failed</Row>
        )}
        {n.state === 1 && !n.gateway_lost && <Row name="Status" tone="red" help={`Connect again with the right password. ${router}`}>Failed</Row>}
        {n.state === 2 && <Row name="Status" tone="orange" help="Wait a few seconds until the Wi-Fi is connected.">Connecting</Row>}
        {!ap && d && (
          <>
            <Row
              name="Gateway"
              tone={d.gateway_ip && d.gateway_available ? "mint" : "red"}
              help={d.gateway_ip && d.gateway_available ? undefined : `Usually the Wi-Fi router. Disconnect and connect again. ${router}`}
            >
              {d.gateway_ip ? `${d.gateway_ip}, ${d.gateway_available ? "answers" : "does not answer"}` : "None"}
            </Row>
            <Row name="Internet" tone={d.internet_available ? "mint" : "red"} help={d.internet_available ? undefined : "Check the router's own connection to the internet."}>
              {d.internet_available ? "Answers" : "Does not answer"}
            </Row>
          </>
        )}
        {t && (
          <Row name="Internet time" tone={t.tone}>
            {t.word}
            {d?.clock.from_user && d.clock.ntp !== "Success" ? ", the time set by hand" : ""}
          </Row>
        )}
      </dl>
    </section>
  );
}

// The networks the scan found, and connecting to one: WifiConnectionWizard's, and wifi.php's name and password.
function Networks({ n, overWifi, refresh }: { n: NetworkStatus; overWifi: boolean | null; refresh: (n: NetworkStatus) => void }) {
  const chosen = useSignal<string | null>(null);
  const other = useSignal(false);
  const ssid = useSignal("");
  const password = useSignal("");
  const busy = useSignal(false);
  const said = useSignal<{ ok: boolean; text: string } | null>(null);

  // The strongest of each name, strongest first.
  const best = new Map<string, number>();
  for (const s of n.scan) best.set(s.ssid, Math.max(best.get(s.ssid) ?? -200, s.rssi));
  const list = [...best].sort((a, b) => b[1] - a[1]);

  const target = other.value ? ssid.value.trim() : (chosen.value ?? "");
  const bytes = (s: string) => new TextEncoder().encode(s).length;
  const tooLong = bytes(password.value) > 63 ? "The password takes at most 63 characters." : bytes(target) > 32 ? "The name takes at most 32 characters." : "";
  const current = n.mode === "Station" || n.mode === "AP/Station" ? n.sta_ssid : "";
  const cut =
    overWifi === false
      ? ""
      : `${overWifi ? "This page reaches the grinder over its Wi-Fi, so it loses the grinder while it changes network." : "If this page reaches the grinder over its Wi-Fi, it loses the grinder while it changes network."} Open it again at the grinder's new address, shown on ${where}. With a wrong password the grinder is on no network until the Wi-Fi is set on its screen.`;

  const scan = async () => {
    said.value = null;
    const a = await change("wifi_scan", { on: true });
    if (!a.ok) said.value = { ok: false, text: a.message };
    else refresh({ ...n, scan_running: true });
  };

  const connect = async (e: Event) => {
    e.preventDefault();
    busy.value = true;
    const a = await change("wifi_connect", { ssid: target, password: password.value });
    busy.value = false;
    said.value = { ok: a.ok, text: a.ok ? `The grinder is joining ${target}.` : a.message };
    if (a.ok) {
      password.value = "";
      chosen.value = null;
      other.value = false;
    }
  };

  const pick = (name: string | null) => {
    said.value = null;
    password.value = "";
    other.value = name === null;
    chosen.value = name;
  };

  const form = (
    <form class="grid gap-3 pt-2 pb-4" onSubmit={(e) => void connect(e)}>
      {other.value && (
        <label class="grid gap-1">
          <span class="text-ink-2">Network name</span>
          <input class={field} autocomplete="off" spellcheck={false} value={ssid.value} onInput={(e) => (ssid.value = (e.target as HTMLInputElement).value)} />
        </label>
      )}
      <label class="grid gap-1">
        <span class="text-ink-2">Password, empty for an open network</span>
        <input type="password" class={field} autocomplete="off" autoFocus={!other.value} value={password.value} onInput={(e) => (password.value = (e.target as HTMLInputElement).value)} />
      </label>
      {tooLong && <p class="text-red">{tooLong}</p>}
      {cut && <p class="text-orange">{current && current !== target ? `The grinder leaves ${current}. ` : ""}{cut}</p>}
      <div class="grid gap-3 sm:flex">
        <button type="submit" class={`${button} bg-ink text-ground`} disabled={busy.value || !target || !!tooLong || n.applying || unreachable()}>
          Connect to {target || "the network"}
        </button>
        <button type="button" class={`${button} border border-ink`} onClick={() => pick("")}>
          Cancel
        </button>
      </div>
    </form>
  );

  return (
    <section class="border-t border-rule pt-4">
      <h2 class="flex items-baseline justify-between gap-4 text-ink-2">
        Networks nearby
        {n.scan_running && <span>Scanning</span>}
      </h2>
      {said.value && (
        <p class={`mt-2 ${said.value.ok ? "text-mint" : "text-red"}`} role="status">
          {said.value.text}
        </p>
      )}
      {n.applying && <p class="mt-2 text-orange">The Wi-Fi is being set up. A change waits until it is done.</p>}
      <ul class="mt-2">
        {list.map(([name, rssi]) => (
          <li key={name} class="border-t border-rule">
            <button
              type="button"
              aria-expanded={chosen.value === name}
              class="flex min-h-11 w-full items-center justify-between gap-4 py-2 text-left"
              onClick={() => pick(chosen.value === name ? "" : name)}
            >
              <span class="wrap-anywhere">
                {name}
                {name === current && n.connected && <span class="text-mint">, connected</span>}
              </span>
              <span class="flex shrink-0 items-center gap-2 text-ink-2 tabular-nums">
                {dbm(rssi)} <Bars n={bars(rssi)} />
              </span>
            </button>
            {chosen.value === name && form}
          </li>
        ))}
        {list.length === 0 && (
          <li class="border-t border-rule py-3 text-ink-2">
            {n.scan_running ? "Looking for networks." : "No networks found. Scan again, or give the network's name."}
          </li>
        )}
        <li class="border-t border-rule">
          <button type="button" aria-expanded={other.value} class="flex min-h-11 w-full items-center py-2 text-left" onClick={() => pick(other.value ? "" : null)}>
            A network not listed
          </button>
          {other.value && form}
        </li>
      </ul>
      <button type="button" class={`${button} mt-2 w-full border border-ink sm:w-auto`} disabled={n.scan_running || unreachable()} onClick={() => void scan()}>
        Scan again
      </button>
    </section>
  );
}

// The Wi-Fi on or off, and its reset: WifiSettingsMenu's "Enable WiFi" and "Reset WiFi".
function Switch({ n, overWifi }: { n: NetworkStatus | null; overWifi: boolean | null }) {
  const asking = useSignal<"off" | "reset" | null>(null);
  const busy = useSignal(false);
  const said = useSignal<{ ok: boolean; text: string } | null>(null);
  if (!n) return null;

  const lose =
    overWifi === false
      ? "This page reaches the grinder by cable, so it stays."
      : `${overWifi ? "This page reaches the grinder over this Wi-Fi and loses it" : "If this page reaches the grinder over its Wi-Fi, it loses it"} until the Wi-Fi is turned on again on ${where}.`;
  const remembered = n.sta_ssid ? `forgets ${n.sta_ssid} and its password` : "forgets the network it was set to join";

  const run = async (what: "on" | "off" | "reset") => {
    busy.value = true;
    const a = what === "reset" ? await change("wifi_reset") : await change("wifi_enabled", { on: what === "on" });
    busy.value = false;
    asking.value = null;
    said.value = { ok: a.ok, text: a.ok ? { on: "Wi-Fi turned on.", off: "Wi-Fi turned off.", reset: "Wi-Fi reset." }[what] : a.message };
  };
  const disabled = busy.value || n.applying || unreachable();

  return (
    <section class={`grid gap-4 border-t border-rule pt-4 ${n.enabled ? "mt-6" : ""}`}>
      <h2 class="text-ink-2">On, off and reset</h2>
      {said.value && (
        <p class={said.value.ok ? "text-mint" : "text-red"} role="status">
          {said.value.text}
        </p>
      )}
      {n.enabled ? (
        <div class="grid gap-2">
          {asking.value === "off" && <p class="text-orange">The Wi-Fi turns off. {lose}</p>}
          <div class="grid gap-3 sm:flex">
            <button
              type="button"
              class={`${button} border ${asking.value === "off" ? "border-red text-red" : "border-ink"}`}
              disabled={disabled}
              onClick={() => (asking.value === "off" ? void run("off") : ((said.value = null), (asking.value = "off")))}
            >
              {asking.value === "off" ? "Turn it off" : "Turn Wi-Fi off"}
            </button>
            {asking.value === "off" && (
              <button type="button" class={`${button} border border-ink`} onClick={() => (asking.value = null)}>
                Cancel
              </button>
            )}
          </div>
        </div>
      ) : (
        <div class="grid gap-2">
          <p>The Wi-Fi is off. Turned on, it comes back as it was set: on your network, or the grinder's own.</p>
          <button type="button" class={`${button} bg-ink text-ground`} disabled={disabled} onClick={() => void run("on")}>
            Turn Wi-Fi on
          </button>
        </div>
      )}
      <div class="grid gap-2 border-t border-rule pt-4">
        <p class={asking.value === "reset" ? "text-orange" : ""}>
          The reset turns the Wi-Fi off and {remembered}. Turned on again, the grinder makes its own network.
          {asking.value === "reset" && n.enabled ? ` ${lose}` : ""}
        </p>
        <div class="grid gap-3 sm:flex">
          <button
            type="button"
            class={`${button} border ${asking.value === "reset" ? "border-red text-red" : "border-ink"}`}
            disabled={disabled}
            onClick={() => (asking.value === "reset" ? void run("reset") : ((said.value = null), (asking.value = "reset")))}
          >
            {asking.value === "reset" ? "Reset it" : "Reset the Wi-Fi"}
          </button>
          {asking.value === "reset" && (
            <button type="button" class={`${button} border border-ink`} onClick={() => (asking.value = null)}>
              Cancel
            </button>
          )}
        </div>
      </div>
    </section>
  );
}
