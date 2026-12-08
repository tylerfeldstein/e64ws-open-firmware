// The app's one line to the grinder: coffee-app's WebSocket, /api/events (../../server.hpp), which sends the control
// program's state whenever it changes, and says when the control program stops answering. Every page reads the
// signals here; none asks the grinder for its state by itself.
import { signal } from "@preact/signals";
import type { Auth, GrinderInfo, GrinderState, UpdateStatus } from "./types";

export type Link = "connecting" | "open" | "no-control" | "closed";

export const state = signal<GrinderState | null>(null);
export const link = signal<Link>("connecting");
export const info = signal<GrinderInfo | null>(null);

// The scale's last minute, a value every 250 ms while the link is open: the state is sent only when it changes, so the
// weight is taken at a steady pace here.
export const weightHistory = signal<number[]>([]);
const historyLength = 240;
setInterval(() => {
  if (link.value !== "open" || !state.value) return;
  weightHistory.value = [...weightHistory.value.slice(-(historyLength - 1)), state.value.weight_g];
}, 250);

const retry_ms = [500, 1000, 2000, 5000];

// What the WebSocket is sent depends on whether it was opened signed in: the state whole for the admin, its surface
// alone for anyone else (../../server.hpp). So it is opened again whenever that changes.
let socket: WebSocket | null = null;
let socketSignedIn: boolean | null = null;

export function connect(attempt = 0): void {
  const scheme = location.protocol === "https:" ? "wss" : "ws";
  const ws = new WebSocket(`${scheme}://${location.host}/api/events`);
  socket = ws;
  socketSignedIn = null;
  link.value = "connecting";
  ws.onopen = () => {
    attempt = 0;
    link.value = "open";
    void loadAuth();
  };
  ws.onmessage = (event) => {
    const message = JSON.parse(event.data as string);
    if (message.type === "state") {
      state.value = message.state as GrinderState;
      link.value = "open";
    } else if (message.type === "control") {
      link.value = message.connected ? "open" : "no-control";
    }
  };
  ws.onclose = () => {
    link.value = "closed";
    setTimeout(() => connect(attempt + 1), retry_ms[Math.min(attempt, retry_ms.length - 1)]);
  };
}

export async function loadInfo(): Promise<void> {
  const answer = await fetch("/api/info");
  if (answer.ok) info.value = (await answer.json()) as GrinderInfo;
}

// ---- the firmware's update (../../server.hpp, /api/update) ----

export async function updateStatus(): Promise<UpdateStatus | null> {
  const answer = await fetch("/api/update").catch(() => null);
  return answer?.ok ? ((await answer.json()) as UpdateStatus) : null;
}

export interface Answer {
  ok: boolean;
  message: string;
  requestPos?: number;
  wait_s?: number;
}

// A request that changes something: a POST's body is JSON, said so, which coffee-app asks of every POST. A 401 means the
// session is over: the auth is read again, and the page asks to sign in.
export async function send(method: string, url: string, body?: BodyInit): Promise<Answer> {
  const headers: Record<string, string> = method === "POST" ? { "Content-Type": "application/json" } : {};
  const answer = await fetch(url, { method, body: body ?? (method === "POST" ? "{}" : undefined), headers });
  if (answer.status === 401) void loadAuth();
  const json = (await answer.json().catch(() => null)) as Answer | { error: string } | null;
  if (json && "ok" in json) return json;
  return { ok: false, message: json && "error" in json ? json.error : `The grinder answered ${answer.status}` };
}

const chunk_bytes = 1 << 20;

// A package uploaded a chunk at a time, as the stock's page sends it: each chunk at the place the grinder asks for
// next, a chunk that fails sent again up to three times. Then the install, which the grinder runs by itself.
export async function uploadAndInstall(file: File, progress: (sent: number) => void, cancelled: () => boolean): Promise<Answer> {
  let answer = await send("POST", "/api/update/prepare");
  if (!answer.ok) return answer;
  let pos = 0;
  let tries = 0;
  while (pos < file.size) {
    if (cancelled()) {
      await send("POST", "/api/update/cancel", JSON.stringify({ message: "Upload cancelled" })).catch(() => null);
      return { ok: false, message: "Upload cancelled" };
    }
    try {
      answer = await send("PUT", `/api/update/upload?pos=${pos}&total=${file.size}`, file.slice(pos, pos + chunk_bytes));
    } catch {
      answer = { ok: false, message: "The connection to the grinder was lost" };
    }
    if (answer.ok && answer.requestPos !== undefined) {
      pos = answer.requestPos;
      tries = 0;
      progress(pos);
    } else if (++tries > 3) {
      await send("POST", "/api/update/cancel", JSON.stringify({ message: answer.message })).catch(() => null);
      return answer;
    } else if (answer.requestPos !== undefined) {
      pos = answer.requestPos;
    }
  }
  return send("POST", "/api/update/install");
}

// A package's version, from its sw-description, the archive's first member, as coffee-update reads it: null when the
// file is not a package of ours.
export async function packageVersion(file: File): Promise<string | null> {
  const head = await file.slice(0, 65536).text();
  return /description = "coffee (V\d+\.\d+-\d+)"/.exec(head)?.[1] ?? null;
}

// V00.01-20261205 as a number to compare: the stock's page compares its files' versions so [firmware].
export function versionNumber(v: string): number | null {
  const m = /^V(\d+)\.(\d+)-(\d+)$/.exec(v);
  return m ? Number(m[1]) * 1e12 + Number(m[2]) * 1e8 + Number(m[3]) : null;
}

// ---- the admin's password (../../auth.hpp, /api/auth) ----

export const auth = signal<Auth | null>(null);

export async function loadAuth(): Promise<void> {
  const answer = await fetch("/api/auth").catch(() => null);
  if (answer?.ok) auth.value = (await answer.json()) as Auth;
  const now = auth.value?.signed_in ?? null;
  if (socket?.readyState === WebSocket.OPEN && now !== null) {
    if (socketSignedIn === null) socketSignedIn = now;
    else if (socketSignedIn !== now) socket.close();  // opened again at once, by its onclose
  }
  void loadInfo();  // the serial numbers come with a sign-in, and go with it
}

export async function signIn(password: string): Promise<Answer> {
  const answer = await send("POST", "/api/auth/sign-in", JSON.stringify({ password }));
  await loadAuth();
  return answer;
}

export async function signOut(): Promise<void> {
  await send("POST", "/api/auth/sign-out").catch(() => null);
  await loadAuth();
}

export async function setPassword(current: string, set: "own" | "serial" | "none", password = ""): Promise<Answer> {
  const answer = await send("POST", "/api/auth/password", JSON.stringify({ current, set, password }));
  await loadAuth();
  return answer;
}

// ---- the control program's readings and changes (../../server.hpp, /api/control), the admin's ----

// One reading, {"get": name}, as the control program gives it; null when it did not answer or refused. A 401 reads the
// auth again, as send does.
export async function read<T = Record<string, unknown>>(name: string, params: Record<string, string | number> = {}): Promise<T | null> {
  const query = new URLSearchParams({ get: name, ...Object.fromEntries(Object.entries(params).map(([k, v]) => [k, String(v)])) });
  const answer = await fetch(`/api/control?${query}`).catch(() => null);
  if (answer?.status === 401) void loadAuth();
  if (!answer?.ok) return null;
  const json = (await answer.json().catch(() => null)) as (T & { ok?: boolean }) | null;
  return json && json.ok !== false ? json : null;
}

// One change, {"do": name, ...}, as the panel's menus make it; its answer, with the control program's own words when
// it refuses (the error's text, as the panel shows it).
export async function change(name: string, fields: Record<string, unknown> = {}): Promise<Answer & Record<string, unknown>> {
  const answer = await send("POST", "/api/control", JSON.stringify({ do: name, ...fields })).catch(() => ({ ok: false, message: "The grinder did not answer" }));
  return answer as Answer & Record<string, unknown>;
}

// A setting changed, as the panel's rows change it: {"do":"setting","key":K,"value":V}.
export const setSetting = (key: string, value: string | number | boolean) => change("setting", { key, value });

// The system: the grinder restarted; a copy of its database (a plain link, /api/system/database, downloads it).
export const reboot = () => send("POST", "/api/system/reboot");
