import type { MaskShape } from "../values";

interface Props {
  label: string;
  shape: MaskShape;
  /** The mask; -1 = unknown. */
  value: number;
  disabled?: boolean;
  /** Bits whose toggles are disabled (not in use), titled with `why`. */
  offBits?: number;
  why?: string;
  onChange: (mask: number) => void;
}

/** A mask as a bevel-button group, one toggle per bit, laid out as its shape says. */
export function BitMask({ label, shape, value, disabled, offBits = 0, why, onChange }: Props) {
  return (
    // biome-ignore lint/a11y/useSemanticElements: a bevel-button group laid out like Segmented, not a form fieldset
    <div class="segmented" role="group" aria-label={label}>
      {shape.bits.map((b) => {
        const off = (offBits & (1 << b)) !== 0;
        // A disabled bit shows off (it does nothing on the pedal) but keeps its value: switching back restores it.
        const on = value >= 0 && (value & (1 << b)) !== 0 && !off;
        return (
          <button
            key={b}
            type="button"
            aria-pressed={on}
            data-on={on}
            disabled={disabled || off}
            title={off && why ? `${shape.title(b)} (${why})` : shape.title(b)}
            onClick={() => onChange(value ^ (1 << b))}
          >
            {shape.button(b)}
          </button>
        );
      })}
    </div>
  );
}
