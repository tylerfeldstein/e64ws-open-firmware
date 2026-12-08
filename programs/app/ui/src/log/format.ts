// How the Log and Service pages write the control program's records: names, times and durations.

// A name of the stock's, "DiscCalibrationMissing", as words, "Disc calibration missing".
export const words = (name: string) =>
  name.replace(/([a-z0-9])([A-Z])/g, "$1 $2").replace(/ [A-Z](?=[a-z])/g, (w) => w.toLowerCase());

// A time of the logs, "2026-12-01T08:00:00Z" or without its zone, which the logs keep in UTC (records.cpp).
export function parseTime(t: string | null | undefined): Date | null {
  if (!t) return null;
  const d = new Date(/[zZ]|[+-]\d\d:?\d\d$/.test(t) ? t : `${t}Z`);
  return Number.isNaN(d.getTime()) ? null : d;
}

// A log's time on this browser's clock: the time alone today, the day and the time this year, the year too before.
export function when(t: string | null | undefined): string {
  const d = parseTime(t);
  if (!d) return "";
  const now = new Date();
  const time = d.toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" });
  if (d.toDateString() === now.toDateString()) return time;
  const day = d.toLocaleDateString([], d.getFullYear() === now.getFullYear() ? { day: "numeric", month: "short" } : { day: "numeric", month: "short", year: "numeric" });
  return `${day} ${time}`;
}

// A date in full, for "since".
export function date(t: string | null | undefined): string {
  const d = parseTime(t);
  return d ? d.toLocaleString([], { day: "numeric", month: "short", year: "numeric", hour: "2-digit", minute: "2-digit" }) : "";
}

// A long time, as hours and minutes: "250 h", "2 h 21 min", "4 min", "12 s".
export function hours(seconds: number): string {
  const s = Math.max(0, Math.round(seconds));
  if (s < 60) return `${s} s`;
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  return h === 0 ? `${m} min` : m === 0 ? `${h} h` : `${h} h ${m} min`;
}

// Grams from milligrams, one decimal, never "-0.0".
export const grams = (mg: number) => (Math.abs(mg) < 50 ? 0 : mg / 1000).toFixed(1);
// Seconds from milliseconds, one decimal.
export const seconds = (ms: number) => (ms / 1000).toFixed(1);
