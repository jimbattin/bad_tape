/** The Controls tab's note on how the controls drive their parameters, and its Factory layout button. */
export function ControlsNote({
  bungalow,
  canReset,
  onFactoryLayout,
}: {
  bungalow: boolean;
  canReset: boolean;
  onFactoryLayout: () => void;
}) {
  return (
    <div class="tab-note">
      <p>
        Hold FS2 and turn a knob to set its FS2 parameter. That knob's primary keeps its value until the knob moves more
        than 3 % again without FS2. Each switch sets its parameter from its position (3 values: down, middle, up; 2
        values: up on, middle and down off), and a tap of FS2 steps its parameter to the next value, wrapping around; a
        newly assigned parameter keeps its value until the switch moves or FS2 is tapped. FS1 is always bypass. Save (or
        Save all edits) stores the layout as the power-up layout.
        {bungalow &&
          " The expression pedal drives its parameter like a knob, with or without FS2; leave it on None to ignore it. MIDI IN takes CC and NRPN on its channel; USB takes every channel."}
      </p>
      <button type="button" class="btn" disabled={!canReset} onClick={onFactoryLayout}>
        Factory layout
      </button>
    </div>
  );
}
