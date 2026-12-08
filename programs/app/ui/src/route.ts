// The app's pages by the browser's path, without a reload: coffee-app gives index.html for every path with no file
// extension (../../server.hpp), and the path is read here, its query apart.
import { signal } from "@preact/signals";

export const path = signal(location.pathname);
export const query = signal(new URLSearchParams(location.search));

export function go(to: string): void {
  const url = new URL(to, location.href);
  if (url.pathname === path.value && url.search === location.search) return;
  history.pushState(null, "", url.pathname + url.search);
  path.value = url.pathname;
  query.value = url.searchParams;
  scrollTo(0, 0);
}

addEventListener("popstate", () => {
  path.value = location.pathname;
  query.value = new URLSearchParams(location.search);
});
