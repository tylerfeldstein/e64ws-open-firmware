// The app's frame: the header with the pages and the theme, the line that says when the grinder does not answer, and
// the page the path names (route.ts).
import { auth, link, state } from "./api";
import { GrindBySync } from "./grind-by-sync";
import { Home } from "./home";
import { Log } from "./log";
import { Network } from "./network";
import { Recipes } from "./recipes";
import { Service } from "./service";
import { Settings } from "./settings";
import { System } from "./system";
import { Password } from "./password";
import { go, path, query } from "./route";
import { Account } from "./ui/account";
import { SignIn } from "./ui/sign-in";
import { ThemeToggle } from "./ui/theme-toggle";
import { Update } from "./update";

// A page that changes the grinder is the admin's [my decision, 2026-12-05]: for one not signed in, the sign-in in its place.
// The nav has the grinder's pages; the account's (the password, the sign-in) are in the header's account menu.
const pages = [
  { to: "/", name: "Grinder", page: Home, admin: "", nav: true },
  { to: "/recipes", name: "Recipes", page: Recipes, admin: "Recipes and portafilters are for the admin.", nav: true },
  { to: "/log", name: "Log", page: Log, admin: "The grind log is for the admin.", nav: true },
  { to: "/settings", name: "Settings", page: Settings, admin: "Changing the settings is for the admin.", nav: true },
  { to: "/grind-by-sync", name: "Grind by Sync", page: GrindBySync, admin: "Grind by Sync is for the admin.", nav: true },
  { to: "/service", name: "Service", page: Service, admin: "The service menu is for the admin.", nav: true },
  { to: "/network", name: "Network", page: Network, admin: "The Wi-Fi is for the admin.", nav: true },
  { to: "/system", name: "System", page: System, admin: "The system is for the admin.", nav: true },
  { to: "/update", name: "Firmware", page: Update, admin: "", nav: true },  // its slots to anyone, the sign-in in place of the install
  { to: "/password", name: "Password", page: Password, admin: "Changing the password is for the admin.", nav: false },
  { to: "/sign-in", name: "Sign in", page: SignInPage, admin: "", nav: false },
];

// The header's "Sign in": back to the page it was pressed on once signed in.
function SignInPage() {
  const then = query.value.get("then");
  const back = then?.startsWith("/") && !then.startsWith("//") && then !== "/sign-in" ? then : "/";
  const a = auth.value;
  if (a?.signed_in) {
    queueMicrotask(() => go(back));
    return null;
  }
  return (
    <>
      <h1 class="sr-only">Sign in</h1>
      <SignIn why="Installing firmware and the password are for the admin." />
    </>
  );
}

export function App() {
  const current = pages.find((p) => p.to === path.value) ?? pages[0];
  const Page = current.page;
  const a = auth.value;
  const body = !current.admin ? <Page /> : !a ? null : a.signed_in ? <Page /> : (
      <>
        <h1 class="sr-only">{current.name}</h1>
        <SignIn why={current.admin} />
      </>
    );
  const dim = link.value !== "open" && state.value && current.to === "/";
  return (
    <div class="min-h-dvh">
      {/* One row from 1024 px; below, the pages in a row of their own under the name, the account and the theme,
          scrolling sideways when they do not fit, the page shown kept in view. */}
      <header class="mx-auto flex max-w-300 flex-wrap items-center gap-x-6 px-4 sm:px-6 lg:h-14 lg:flex-nowrap">
        <span class="flex h-14 items-center font-bold lg:h-auto">E64 WS</span>
        <nav class="order-last -mx-4 flex w-[calc(100%+2rem)] gap-1 overflow-x-auto px-2 [scrollbar-width:none] [mask-image:linear-gradient(to_right,black_calc(100%-3rem),transparent)] lg:[mask-image:none] sm:-mx-6 sm:w-[calc(100%+3rem)] sm:px-4 lg:order-none lg:mx-0 lg:w-auto lg:overflow-visible lg:px-0">
          {pages.filter((p) => p.nav).map((p) => (
            <a
              key={p.to}
              href={p.to}
              aria-current={p === current ? "page" : undefined}
              ref={(el) => {
                if (el && p === current) el.scrollIntoView({ block: "nearest", inline: "nearest" });
              }}
              class={`grid h-11 shrink-0 place-items-center whitespace-nowrap px-2 ${p === current ? "text-ink" : "text-ink-2 hover:text-ink"}`}
              onClick={(e) => {
                if (e.metaKey || e.ctrlKey || e.shiftKey) return;
                e.preventDefault();
                go(p.to);
              }}
            >
              {p.name}
            </a>
          ))}
        </nav>
        <span class="ml-auto flex">
          <Account />
          <ThemeToggle />
        </span>
      </header>
      <LinkLine />
      <main class={`mx-auto max-w-300 px-4 pb-12 sm:px-6 ${dim ? "opacity-50" : ""}`}>
        {body}
      </main>
    </div>
  );
}

// Nothing while the grinder answers; one line when it does not.
function LinkLine() {
  if (link.value === "open") return null;
  const text =
    link.value === "no-control"
      ? "The grinder's control program does not answer. Its last values are shown."
      : link.value === "closed"
        ? "No connection to the grinder. Trying again."
        : "Connecting to the grinder.";
  return <p class="mx-auto max-w-300 px-4 pb-3 text-orange sm:px-6">{text}</p>;
}
