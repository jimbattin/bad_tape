import { hasPedalJack, isFunBox, isTerrarium } from "../protocol";

/** The Controls tab's note on how the controls drive their parameters, and its Factory layout button. */
export function ControlsNote({
  board,
  canReset,
  onFactoryLayout,
}: {
  /** The Identity board byte (protocol.ts BOARD); null while unknown. */
  board: number | null;
  canReset: boolean;
  onFactoryLayout: () => void;
}) {
  return (
    <div class="tab-note">
      <p>
        {isFunBox(board) &&
          "FunBox support is experimental: it was written from the design files and never tried on a FunBox. The toggles lie sideways: right is up, left is down. Only a v3 has the expression jack: on a v1 or v2 leave the pedal's parameter on None, or it moves at random. A v1 has no MIDI IN. The DIP switches do nothing. "}
        Hold FS2 and turn a knob to set its FS2 parameter. That knob's primary keeps its value until the knob moves more
        than 3 % again without FS2.{" "}
        {isTerrarium(board)
          ? "Each switch is up or down: on a 2-value parameter up is on and down off; on a 3-value parameter its Down/up setting picks the two values it gives (first/last, middle/last, first/middle). Switches on the same parameter combine: the highest-numbered switch that is up gives its up value, and with all of them down the lowest gives its down value (factory: SW4 up the middle algorithm; SW4 down, SW3 up the up algorithm or down the down algorithm, the Reverb tab's Middle, Up and Down). A new Down/up setting takes effect when its switch next moves."
          : "Each switch sets its parameter from its position (3 values: down, middle, up; 2 values: up on, middle and down off)."}{" "}
        A tap of FS2 steps its parameter to the next value, wrapping around; a newly assigned parameter keeps its value
        until the switch moves or FS2 is tapped. FS1 is always bypass. Save (or Save all edits) stores the layout as the
        power-up layout.
        {hasPedalJack(board) &&
          " The expression pedal drives its parameter like a knob, with or without FS2; leave it on None to ignore it. MIDI IN takes CC and NRPN on its channel; USB takes every channel."}
      </p>
      <button type="button" class="btn" disabled={!canReset} onClick={onFactoryLayout}>
        Factory layout
      </button>
    </div>
  );
}
