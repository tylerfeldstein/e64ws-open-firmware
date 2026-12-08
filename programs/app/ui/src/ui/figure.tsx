// Figures as the app writes them (../../../design.md): one decimal, held still as they change.

// One decimal, and never "-0.0": the scale's noise around nothing is nothing.
export const one = (v: number) => (Math.abs(v) < 0.05 ? 0 : v).toFixed(1);

// A figure that holds still as it changes: D-DIN has no tabular figures, so each digit gets a cell one zero wide.
export function Figure({ value, class: cls = "" }: { value: string; class?: string }) {
  return (
    <span class={cls}>
      {[...value].map((c, i) => (/[0-9]/.test(c) ? <span key={i} class="inline-block w-[1ch] text-center">{c}</span> : c))}
    </span>
  );
}

