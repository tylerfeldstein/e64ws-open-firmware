// The theme switch in the header [my decision, 2026-12-05]: one button, named by the theme in use, each press the next of
// the system's, light and dark.
import { theme, type Theme } from "../theme";

const next: Record<Theme, Theme> = { system: "light", light: "dark", dark: "system" };
const names: Record<Theme, string> = { system: "System theme", light: "Light", dark: "Dark" };

export function ThemeToggle() {
  const t = theme.value;
  return (
    <button
      type="button"
      class="-mr-3 h-11 px-3 text-ink-2 hover:text-ink"
      aria-label={`${names[t]}. Change to ${names[next[t]].toLowerCase()}`}
      onClick={() => (theme.value = next[t])}
    >
      {names[t]}
    </button>
  );
}
