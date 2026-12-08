// The account in the header's right, as in any web app with a sign-in: "Sign in" for one not signed in; once signed in,
// "admin", opening a menu with the Password page and "Sign out". With no password in force the menu says so, in orange,
// and has no "Sign out", there being nothing to sign in with (../../../auth.hpp).
//
// PICTURE  the word "admin", or "Sign in"
// LAYOUT   in the header, left of the theme switch; the menu hangs below it, its right edge on the button's
// STATES   unknown (nothing shown); signed out; signed in; open to all; the menu open or shut
// WORDS    "Sign in", "admin", "Signed in as admin", "No password: open to all", "Password", "Sign out"
import { useSignal, useSignalEffect } from "@preact/signals";
import { useRef } from "preact/hooks";
import { auth, signOut } from "../api";
import { go, path } from "../route";

const item = "grid h-11 w-full items-center px-4 text-left hover:bg-rule focus-visible:bg-rule";

export function Account() {
  const a = auth.value;
  const shown = useSignal(false);
  const box = useRef<HTMLDivElement>(null);
  const button = useRef<HTMLButtonElement>(null);

  // Shut by a click elsewhere, by Escape (the focus back on the button), and by going to another page.
  useSignalEffect(() => {
    if (!shown.value) return;
    const away = (e: Event) => {
      if (!box.current?.contains(e.target as Node)) shown.value = false;
    };
    const key = (e: KeyboardEvent) => {
      if (e.key !== "Escape") return;
      shown.value = false;
      button.current?.focus();
    };
    addEventListener("pointerdown", away);
    addEventListener("keydown", key);
    return () => {
      removeEventListener("pointerdown", away);
      removeEventListener("keydown", key);
    };
  });
  useSignalEffect(() => {
    void path.value;
    shown.value = false;
  });

  if (!a) return null;
  const open = a.password === "none" || (a.password === "serial" && !a.serial_known);

  if (!a.signed_in && !open)
    return (
      <a
        href="/sign-in"
        class={`grid h-11 place-items-center whitespace-nowrap px-2 sm:px-3 ${path.value === "/sign-in" ? "text-ink" : "text-ink-2 hover:text-ink"}`}
        onClick={(e) => {
          if (e.metaKey || e.ctrlKey || e.shiftKey) return;
          e.preventDefault();
          go(`/sign-in?then=${encodeURIComponent(path.value)}`);
        }}
      >
        Sign in
      </a>
    );

  return (
    <div ref={box} class="relative">
      <button
        ref={button}
        type="button"
        aria-expanded={shown.value}
        aria-controls="account-menu"
        class={`h-11 px-2 sm:px-3 ${shown.value ? "text-ink" : open ? "text-orange" : "text-ink-2 hover:text-ink"}`}
        onClick={() => (shown.value = !shown.value)}
      >
        admin
      </button>
      {shown.value && (
        <div id="account-menu" class="absolute right-0 top-full z-10 w-60 border border-rule bg-ground py-2">
          <p class={`px-4 pb-2 text-small ${open ? "text-orange" : "text-ink-2"}`}>{open ? "No password: open to all" : "Signed in as admin"}</p>
          <a
            href="/password"
            class={item}
            aria-current={path.value === "/password" ? "page" : undefined}
            onClick={(e) => {
              if (e.metaKey || e.ctrlKey || e.shiftKey) return;
              e.preventDefault();
              go("/password");
            }}
          >
            Password
          </a>
          {!open && (
            <button
              type="button"
              class={item}
              onClick={() => {
                shown.value = false;
                void signOut();
              }}
            >
              Sign out
            </button>
          )}
        </div>
      )}
    </div>
  );
}
