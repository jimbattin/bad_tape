interface Props {
  label: string;
  /** The option names in value order, shown left to right. */
  options: readonly string[];
  /** Index into options; -1 = unknown. */
  value: number;
  disabled?: boolean;
  onSelect: (index: number) => void;
}

/** A Platinum bevel-button group: one pressed button per choice. */
export function Segmented({ label, options, value, disabled, onSelect }: Props) {
  return (
    // biome-ignore lint/a11y/useSemanticElements: a bevel-button group laid out like BitMask, not a form fieldset
    <div class="segmented" role="group" aria-label={label}>
      {options.map((name, i) => (
        <button
          key={name}
          type="button"
          aria-pressed={i === value}
          data-on={i === value}
          disabled={disabled}
          title={name}
          onClick={() => {
            if (i !== value) onSelect(i);
          }}
        >
          {name}
        </button>
      ))}
    </div>
  );
}
