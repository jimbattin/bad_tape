import { useLayoutEffect, useMemo, useRef } from "preact/hooks";
import type { LogLine } from "../state";

interface Props {
  lines: readonly LogLine[];
}

const TIME = new Intl.DateTimeFormat("en-GB", { hour: "2-digit", minute: "2-digit", second: "2-digit" });

/**
 * The pedal's log (boot, loads, stores, one status line a second), oldest first, each line with its local receive time.
 * It follows new lines while scrolled to the end; scrolling up or selecting text holds the lines shown until the view is
 * back at the end with nothing selected.
 */
export function LogView({ lines }: Props) {
  const box = useRef<HTMLPreElement>(null);
  const follow = useRef(true);
  // The app renders several times a second; format the lines only when they change.
  const text = useMemo(() => lines.map(({ t, text }) => `${TIME.format(t)}  ${text}`).join("\n"), [lines]);
  const shown = useRef(text);
  const selection = window.getSelection();
  const selecting =
    box.current !== null &&
    selection !== null &&
    !selection.isCollapsed &&
    selection.getRangeAt(0).intersectsNode(box.current);
  if (follow.current && !selecting) shown.current = text;
  const held = shown.current;
  // biome-ignore lint/correctness/useExhaustiveDependencies: runs after each new text to keep the end in view
  useLayoutEffect(() => {
    const el = box.current;
    if (el && follow.current) el.scrollTop = el.scrollHeight;
  }, [held]);
  if (lines.length === 0) return <p class="tab-empty">No log lines yet.</p>;
  return (
    <pre
      ref={box}
      class="log"
      role="log"
      onScroll={(e) => {
        const el = e.currentTarget;
        follow.current = el.scrollHeight - el.scrollTop - el.clientHeight < 4;
      }}
    >
      {held}
    </pre>
  );
}
