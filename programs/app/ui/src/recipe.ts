// A recipe by its name, as every page says it: its own name when it has one, else "Recipe N". The stock's recipes have
// no names; ours do [my decision, 2026-12-06]: at most 16 characters, spaces at either end taken off, none a control
// character, empty for none (../../../control/control.cpp, {"do":"recipe","field":"name"}).
import { signal } from "@preact/signals";
import { read } from "./api";

export const nameMost = 16;

// What a name typed in is once saved: the spaces at either end taken off, as control.cpp's recipe_name does; and why
// the grinder would refuse it, else null: more than 16 code points, or a C0 or C1 control character, DEL among them.
export const trimmed = (name: string) => name.replace(/^ +| +$/g, "");
export function nameRefusal(name: string): string | null {
  const t = trimmed(name);
  if ([...t].length > nameMost) return `At most ${nameMost} characters.`;
  if (/[\u0000-\u001f\u007f-\u009f]/.test(t)) return "No tabs or other control characters.";
  return null;
}

// "Recipe 3" for one with no name, wherever its name would stand.
export const recipeName = (n: number, name?: string | null) => (name && trimmed(name) ? trimmed(name) : `Recipe ${n}`);

// The names by recipe, for the pages that say a recipe by its number alone (the log, the Data S's requests); the
// Recipes page keeps them current as it reads the recipes.
export const recipeNames = signal<Map<number, string>>(new Map());
export function keepNames(list: { recipe_index: number; name?: string | null }[]) {
  recipeNames.value = new Map(list.map((r) => [r.recipe_index, r.name ?? ""]));
}
export async function loadRecipeNames() {
  const a = await read<{ recipes: { recipe_index: number; name?: string | null }[] }>("recipes");
  if (a) keepNames(a.recipes);
}
export const nameOf = (n: number) => recipeName(n, recipeNames.value.get(n));
