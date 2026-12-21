import { Lamp } from "./Lamp";

export interface NavTab<T extends string> {
  id: T;
  label: string;
  /** A lamp beside the label: the section is in use on the pedal. */
  lit?: boolean;
  /** Dimmed but selectable: no reverb_algo position runs it (a reverb algorithm). */
  unassigned?: boolean;
}

interface Props<T extends string> {
  tabs: readonly NavTab<T>[];
  active: T;
  onSelect: (id: T) => void;
  /** The list's accessible name. */
  label: string;
  /** Each tab's element id is "<prefix>-<id>"; the panel's is "<prefix>panel". */
  prefix: string;
}

/** Horizontal WAI-ARIA tab list; the panel is the element with id "<prefix>panel". Left/Right cycle, Home/End jump. */
export function TabNav<T extends string>({ tabs, active, onSelect, label, prefix }: Props<T>) {
  const onKeyDown = (e: KeyboardEvent) => {
    const i = tabs.findIndex((t) => t.id === active);
    const n = tabs.length;
    let to: number;
    switch (e.key) {
      case "ArrowRight":
        to = (i + 1) % n;
        break;
      case "ArrowLeft":
        to = (i - 1 + n) % n;
        break;
      case "Home":
        to = 0;
        break;
      case "End":
        to = n - 1;
        break;
      default:
        return;
    }
    const next = tabs[to];
    if (!next) return;
    e.preventDefault();
    onSelect(next.id);
    document.getElementById(`${prefix}-${next.id}`)?.focus();
  };
  return (
    <nav class="tabnav" aria-label={label}>
      <div role="tablist" aria-orientation="horizontal" onKeyDown={onKeyDown}>
        {tabs.map((t) => (
          <button
            key={t.id}
            type="button"
            role="tab"
            id={`${prefix}-${t.id}`}
            class={t.unassigned ? "tab unassigned" : "tab"}
            aria-selected={t.id === active}
            aria-controls={`${prefix}panel`}
            tabIndex={t.id === active ? 0 : -1}
            onClick={() => onSelect(t.id)}
          >
            {t.lit !== undefined && <Lamp color={t.lit ? "green" : null} />}
            {t.label}
            {t.lit && <span class="visually-hidden"> (active on the pedal)</span>}
            {t.unassigned && <span class="visually-hidden"> (no position runs it)</span>}
          </button>
        ))}
      </div>
    </nav>
  );
}
