// The Password page: the admin's password, what it is now, and the change of it: a new one, the serial number again,
// or none (../../auth.hpp). The panel never asks for it.
//
// PICTURE  the password in force as the page's title: "Password: the serial number", "Password: your own", "No password"
// FIGURES  none
// LAYOUT   720 px at most; from 768 px what is in force on the left and the changes on the right, ending together;
//          below, one column. The current password first, apart, since every change needs it
// STATES   serial (where it is written on the grinder, and the advice to set one's own); own; none (in orange: anyone
//          on the network can change the grinder); no serial number known; wrong current password; done
// WORDS    "Set password", "Use the serial number", "Remove the password" then "Remove it"; "Password set",
//          "Serial number in use", "Password removed"
import { useSignal } from "@preact/signals";
import { auth, setPassword, type Answer } from "./api";
import { whereTheSerialIs } from "./ui/sign-in";

const least = 8;  // auth.hpp's Auth::least

const field = "h-11 w-full border border-ink-2 bg-ground px-3 text-body text-ink focus-visible:border-ink";
const open = "Anyone on your network can then change the grinder and install firmware.";

export function Password() {
  const a = auth.value;
  const current = useSignal("");
  const next = useSignal("");
  const again = useSignal("");
  const said = useSignal<{ ok: boolean; text: string } | null>(null);
  const confirmRemove = useSignal(false);
  const busy = useSignal(false);
  if (!a) return null;

  const noSerial = a.password === "serial" && !a.serial_known;
  const inForce = noSerial
    ? { title: "No password", line: "The grinder has no serial number, so there is no password to sign in with. Set one.", tone: "text-orange" }
    : {
        serial: {
          title: "Password: the serial number",
          line: `The grinder's serial number is the password until another is set. ${whereTheSerialIs} Anyone who can read the grinder can sign in, so set a password of your own.`,
          tone: "",
        },
        own: { title: "Password: your own", line: "A password of your own is set.", tone: "" },
        none: { title: "No password", line: `There is no password. ${open}`, tone: "text-orange" },
      }[a.password];

  const run = async (set: "own" | "serial" | "none", done: string) => {
    busy.value = true;
    const answer: Answer = await setPassword(current.value, set, next.value).catch(() => ({ ok: false, message: "The grinder did not answer" }));
    busy.value = false;
    confirmRemove.value = false;
    said.value = { ok: answer.ok, text: answer.ok ? done : answer.message };
    if (answer.ok) current.value = next.value = again.value = "";
  };

  const needsCurrent = a.password !== "none" && !noSerial;
  const lacking = needsCurrent && !current.value;
  const mismatch = again.value !== "" && again.value !== next.value;
  const short = next.value !== "" && next.value.length < least;
  const button = "h-11 px-4 disabled:opacity-40 sm:justify-self-start";

  return (
    <div class="grid max-w-180 gap-x-8 border-t border-rule pt-4 md:grid-cols-2">
      <section>
        <h1 class={`font-figure text-title ${inForce.tone}`}>{inForce.title}</h1>
        <p class={`mt-2 ${inForce.tone}`}>{inForce.line}</p>
        <p class="mt-2 text-ink-2">It guards what changes the grinder here. The grinder's own screen never asks for it.</p>
        {said.value && (
          <p class={`mt-4 ${said.value.ok ? "text-mint" : "text-red"}`} role="status">
            {said.value.text}
          </p>
        )}
      </section>

      <div class="grid content-start gap-6 max-md:mt-6 max-md:border-t max-md:border-rule max-md:pt-4">
        <input type="text" name="username" value="admin" autocomplete="username" class="sr-only" tabIndex={-1} aria-hidden="true" readOnly form="password-new" />
        {needsCurrent && (
          <label class="grid gap-1">
            <span class="text-ink-2">Current password, for any change</span>
            <input type="password" autocomplete="current-password" form="password-new" class={field} value={current.value} onInput={(e) => (current.value = (e.target as HTMLInputElement).value)} />
          </label>
        )}

        <form
          id="password-new"
          class="grid gap-4"
          onSubmit={(e) => {
            e.preventDefault();
            void run("own", "Password set");
          }}
        >
          <label class="grid gap-1">
            <span class="text-ink-2">New password, at least {least} characters</span>
            <input type="password" autocomplete="new-password" class={field} value={next.value} onInput={(e) => (next.value = (e.target as HTMLInputElement).value)} />
          </label>
          <label class="grid gap-1">
            <span class="text-ink-2">New password again</span>
            <input type="password" autocomplete="new-password" class={field} value={again.value} onInput={(e) => (again.value = (e.target as HTMLInputElement).value)} />
          </label>
          {(mismatch || short) && <p class="text-red">{short ? `At least ${least} characters.` : "The two do not match."}</p>}
          <button type="submit" class={`${button} bg-ink text-ground`} disabled={busy.value || lacking || next.value.length < least || again.value !== next.value}>
            Set password
          </button>
        </form>

        {a.password !== "serial" && a.serial_known && (
          <div class="grid gap-2 border-t border-rule pt-4">
            <p>The serial number as the password again, as the grinder came.</p>
            <button type="button" class={`${button} border border-ink`} disabled={busy.value || lacking} onClick={() => void run("serial", "Serial number in use")}>
              Use the serial number
            </button>
          </div>
        )}
        {a.password !== "none" && (
          <div class="grid gap-2 border-t border-rule pt-4">
            <p class={confirmRemove.value ? "text-orange" : ""}>No password at all. {open}</p>
            <button
              type="button"
              class={`${button} border ${confirmRemove.value ? "border-red text-red" : "border-ink"}`}
              disabled={busy.value || lacking}
              onClick={() => {
                if (confirmRemove.value) void run("none", "Password removed");
                else {
                  said.value = null;
                  confirmRemove.value = true;
                }
              }}
            >
              {confirmRemove.value ? "Remove it" : "Remove the password"}
            </button>
          </div>
        )}
      </div>
    </div>
  );
}
