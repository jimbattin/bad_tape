import type { AssignGroup } from "../controls";

interface Props {
  label: string;
  groups: AssignGroup[];
  /** The selected parameter id (controls.ts NO_PARAM = none). */
  value: number;
  disabled: boolean;
  onSelect: (id: number) => void;
}

/**
 * An assignment's parameter (knob or pedal slot, switch, FS2 tap): a menu of the parameters it can drive, by page (a
 * tab or an algorithm sub-tab); the unlabelled group has no heading.
 */
export function AssignSelect({ label, groups, value, disabled, onSelect }: Props) {
  const options = (g: AssignGroup) =>
    g.options.map((o) => (
      <option key={o.id} value={String(o.id)}>
        {o.label}
      </option>
    ));
  return (
    <select
      aria-label={label}
      value={String(value)}
      disabled={disabled}
      onChange={(e) => onSelect(Number(e.currentTarget.value))}
    >
      {groups.map((g) =>
        g.label === "" ? (
          options(g)
        ) : (
          <optgroup key={g.label} label={g.label}>
            {options(g)}
          </optgroup>
        ),
      )}
    </select>
  );
}
