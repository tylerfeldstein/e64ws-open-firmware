// The sign-in, in place of a page that changes the grinder, for one who is not signed in (../../../auth.hpp).
//
// PICTURE  the password field itself, with what the password is written above it in full
// FIGURES  none; the seconds to wait after too many wrong passwords
// LAYOUT   one column of 560 px at most, at every width; its button sized to its word from 640 px
// STATES   the serial number in force: where to find it said first; an own password; wrong; held back; no link
// WORDS    "Sign in"; "Wrong password"; "Too many wrong passwords. Try again in N s"
import { useSignal } from "@preact/signals";
import { auth, link, signIn } from "../api";

export const whereTheSerialIs = "It is on the type plate on the grinder, and on the grinder's screen: open Menu, then Info, then Machine Info, and read Grinder SN.";

export function SignIn({ why }: { why: string }) {
  const password = useSignal("");
  const said = useSignal("");
  const busy = useSignal(false);
  const a = auth.value;

  const submit = async (e: Event) => {
    e.preventDefault();
    busy.value = true;
    const answer = await signIn(password.value).catch(() => ({ ok: false, message: "The grinder did not answer" }));
    busy.value = false;
    if (answer.ok) password.value = "";
    else said.value = answer.message;
  };

  return (
    <section class="max-w-140 border-t border-rule pt-4">
      <h2 class="font-figure text-title">Sign in</h2>
      <p class="mt-2 text-ink-2">{why}</p>
      {a?.password === "serial" && (
        <p class="mt-4">
          The password is the grinder's serial number until it is changed. {whereTheSerialIs}
        </p>
      )}
      <form class="mt-6 grid gap-3" onSubmit={(e) => void submit(e)}>
        <input type="text" name="username" value="admin" autocomplete="username" class="sr-only" tabIndex={-1} aria-hidden="true" readOnly />
        <label class="grid gap-1">
          <span class="text-ink-2">Password for admin</span>
          <input
            type="password"
            autocomplete="current-password"
            required
            class="h-11 w-full border border-ink-2 bg-ground px-3 text-body text-ink focus-visible:border-ink"
            value={password.value}
            onInput={(e) => {
              password.value = (e.target as HTMLInputElement).value;
              said.value = "";
            }}
          />
        </label>
        {said.value && (
          <p class="text-red" role="alert">
            {said.value}
          </p>
        )}
        <button type="submit" class="h-11 bg-ink px-4 text-ground disabled:opacity-40 sm:justify-self-start" disabled={busy.value || !password.value || link.value !== "open"}>
          Sign in
        </button>
      </form>
    </section>
  );
}
