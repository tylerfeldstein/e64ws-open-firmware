// A change that cannot be undone, asked twice as the Password page's "Remove the password" asks: a row with its name and
// what it does, its button at the right; the first press says in its place, in orange, what will go, and offers its last
// word, red, beside "Keep", which takes the first button's place and the focus. What became of it is said under the row.
import { useSignal } from "@preact/signals";
import { useEffect, useRef } from "preact/hooks";
import type { Answer } from "../api";

export const button = "h-11 px-4 disabled:opacity-40";

type Reply = Answer & Record<string, unknown>;

export function Confirm({
  title,
  what,
  warning,
  label,
  last,
  done,
  disabled = false,
  act,
}: {
  title: string;           // "Reset disc usage", the row's name
  what: string;            // the line under the name
  warning: string;         // the line once it is asked
  label: string;           // the button: "Reset"
  last: string;            // the button once asked: "Reset it"
  done: string | ((answer: Reply) => string);
  disabled?: boolean;
  act: () => Promise<Reply>;
}) {
  const asked = useSignal(false);
  const busy = useSignal(false);
  const said = useSignal<{ ok: boolean; text: string } | null>(null);
  const run = async () => {
    busy.value = true;
    const answer: Reply = await act().catch(() => ({ ok: false, message: "The grinder did not answer" }));
    busy.value = false;
    asked.value = false;
    said.value = { ok: answer.ok, text: answer.ok ? (typeof done === "string" ? done : done(answer)) : sentence(answer.message) };
  };
  // Asked: the question first, then the red button at the left and Keep where the first button was, the focus on Keep,
  // so that a second click, tap or Enter where the first was keeps what there is.
  const keep = useRef<HTMLButtonElement>(null);
  useEffect(() => {
    if (asked.value) keep.current?.focus();
  }, [asked.value]);
  return (
    <div class="py-1.5">
      <div class="flex min-h-11 flex-wrap items-center justify-between gap-x-6 gap-y-2">
        <div class="min-w-0 flex-1 basis-60">
          <p>{title}</p>
          <p class={`text-small ${asked.value ? "text-orange" : "text-ink-2"}`} role={asked.value ? "alert" : undefined}>
            {asked.value ? warning : what}
          </p>
        </div>
        <div class="flex flex-wrap gap-3">
          {asked.value ? (
            <>
              <button type="button" class={`${button} border border-red text-red`} disabled={disabled || busy.value} onClick={() => void run()}>
                {last}
              </button>
              <button ref={keep} type="button" class={`${button} border border-ink`} disabled={busy.value} onClick={() => (asked.value = false)}>
                Keep
              </button>
            </>
          ) : (
            <button
              type="button"
              class={`${button} border border-ink`}
              disabled={disabled || busy.value}
              onClick={() => {
                said.value = null;
                asked.value = true;
              }}
            >
              {label}
            </button>
          )}
        </div>
      </div>
      {said.value && (
        <p class={`mt-1 ${said.value.ok ? "text-mint" : "text-red"}`} role="status">
          {said.value.text}
        </p>
      )}
    </div>
  );
}

// The control program's words, "the discs' usage is 0 already", as a sentence.
export const sentence = (t: string) => (t ? `${t[0].toUpperCase()}${t.slice(1)}${/[.!?]$/.test(t) ? "" : "."}` : "");
