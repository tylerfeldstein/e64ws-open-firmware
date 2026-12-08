// Light, dark, or the system's: the choice kept in this browser, the system's followed as it changes. index.html sets
// the first one before the page paints.
import { effect, signal } from "@preact/signals";

export type Theme = "light" | "dark" | "system";

const stored = localStorage.getItem("theme");
export const theme = signal<Theme>(stored === "light" || stored === "dark" ? stored : "system");

const media = matchMedia("(prefers-color-scheme: dark)");

function apply(): void {
  const dark = theme.value === "dark" || (theme.value === "system" && media.matches);
  document.documentElement.classList.toggle("dark", dark);
}

effect(() => {
  if (theme.value === "system") localStorage.removeItem("theme");
  else localStorage.setItem("theme", theme.value);
  apply();
});
media.addEventListener("change", apply);
