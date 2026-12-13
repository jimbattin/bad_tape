import type { Status } from "../status";

/** The window's status bar; it keeps its height while the text is empty. */
export function StatusLine({ text, error }: Status) {
  return (
    <p class={error ? "statusbar error" : "statusbar"} role="status">
      {text || "\u00a0"}
    </p>
  );
}
