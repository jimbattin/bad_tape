/** A MIDI channel setting (0 omni, 1-16) as text. */
export const channelText = (n: number): string => (n === 0 ? "Omni" : `Ch ${n}`);

interface Props {
  label: string;
  /** 0 omni (every channel), 1-16 one channel. */
  value: number;
  disabled: boolean;
  onSelect: (channel: number) => void;
}

const CHANNELS = Array.from({ length: 16 }, (_, i) => i + 1);

/** A MIDI channel menu: Omni, then channels 1-16. */
export function ChannelSelect({ label, value, disabled, onSelect }: Props) {
  return (
    <select
      aria-label={label}
      value={String(value)}
      disabled={disabled}
      onChange={(e) => onSelect(Number(e.currentTarget.value))}
    >
      <option value="0">Omni (every channel)</option>
      {CHANNELS.map((n) => (
        <option key={n} value={String(n)}>
          Channel {n}
        </option>
      ))}
    </select>
  );
}
