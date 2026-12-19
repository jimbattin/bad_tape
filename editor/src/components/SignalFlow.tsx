import { type Jump, readFlow } from "../signalFlow";
import { type State, shownParam, shownValue } from "../state";
import { formatCode } from "../values";
import { FlowDiagram } from "./FlowDiagram";
import { VIEW_H, VIEW_W } from "./flowParts";
import { GroupBox } from "./GroupBox";

interface Props {
  /** The editor's state: the pedal's values and the local edits, as shown. */
  s: State;
  now: number;
  /** One output jack (a Terrarium): no OUT R, the output labelled OUT. */
  mono: boolean;
  /** A block was clicked: open where it is edited. */
  onJump: (j: Jump) => void;
}

/** The signal flow as configured now; a block opens the section that edits it. */
export function SignalFlow({ s, now, mono, onJump }: Props) {
  const flow = readFlow((n) => shownValue(s, n, now));
  const readout = (name: string): string => {
    const p = shownParam(s, name, now);
    return p ? formatCode(p.info, p.code) : "—";
  };

  return (
    <GroupBox
      class="signal-flow"
      title={
        <>
          Signal flow <span class="badge">{!flow ? "—" : flow.bypass ? "BYPASS" : "ON"}</span>
        </>
      }
    >
      <svg viewBox={`0 0 ${VIEW_W} ${VIEW_H}`}>
        <title>Signal flow</title>
        {flow ? (
          <FlowDiagram f={flow} params={s.params} mono={mono} readout={readout} onJump={onJump} />
        ) : (
          <text class="flow-detail" x={VIEW_W / 2} y={VIEW_H / 2} text-anchor="middle">
            —
          </text>
        )}
      </svg>
      {mono && (
        <p class="tab-note">
          Terrarium: mono in, mono out. Its one output jack carries the chain; there is no OUT R, so the pedal ignores
          out_r.
        </p>
      )}
    </GroupBox>
  );
}
