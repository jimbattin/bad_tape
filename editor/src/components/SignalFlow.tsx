import type { ComponentChildren } from "preact";
import { SPACE } from "../controls";
import { ALGO_TABS, DELAY_TABS, pageLabel } from "../layout";
import { type Flow, type FlowNode, type Jump, jumpOf, readFlow } from "../signalFlow";
import { type State, shownParam, shownValue } from "../state";
import { formatCode } from "../values";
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

// The diagram in viewBox units: the main line at Y, node boxes NODE_H high around it.
const VIEW_W = 1000;
const VIEW_H = 300;
const Y = 130;
const NODE_H = 44;

const MODE_NAMES = ["rev", "off", "fwd"] as const;
const SOS_NAMES = ["off", "301", "501", "overdub"] as const;
const ROUTING_NAMES = ["wet", "mix", "dry"] as const;
const OUT_R_NAMES = ["left", "reverb wet", "delay wet", "dry"] as const;

/** A box's title and detail lines, centred. */
function Label({ x, y, title, detail }: { x: number; y: number; title: string; detail?: string }) {
  return (
    <>
      <text class="flow-title" x={x} y={y} text-anchor="middle">
        {title}
      </text>
      {detail !== undefined && (
        <text class="flow-detail" x={x} y={y + 16} text-anchor="middle">
          {detail}
        </text>
      )}
    </>
  );
}

/** A wire through points; inactive wires are dashed and dim. */
function Wire({ pts, active = true, kind }: { pts: [number, number][]; active?: boolean; kind?: string }) {
  return (
    <polyline class="flow-wire" data-active={active} data-kind={kind} points={pts.map((p) => p.join(",")).join(" ")} />
  );
}

/** A tap where a signal branches. */
const Tap = ({ x, y }: { x: number; y: number }) => <circle class="flow-tap" cx={x} cy={y} r={3} />;

/** The pedal's signal flow as configured now (EQ placement, input color, delay, SOS, routing, reverb, bypass and OUT
 * R's source, none on a mono-output pedal); a block opens the tab section that edits it. */
export function SignalFlow({ s, now, mono, onJump }: Props) {
  const flow = readFlow((n) => shownValue(s, n, now));
  const readout = (name: string): string => {
    const p = shownParam(s, name, now);
    return p ? formatCode(p.info, p.code) : "—";
  };

  /** A clickable block: a link to where it is edited, by mouse or Enter/Space. */
  const node = (
    id: FlowNode,
    f: Flow,
    title: string,
    attrs: { active?: boolean; on?: boolean },
    children: ComponentChildren,
  ) => {
    const j = jumpOf(id, f);
    const place = [pageLabel(j.tab), ...(j.sub ? [pageLabel(j.sub)] : []), ...(j.section ? [j.section] : [])];
    const text = `${title}: open ${place.join(" › ")}`;
    // As EqGraph's handles: an SVG group made focusable, since SVG has no link without a URL.
    const link = {
      role: "link" as const,
      tabindex: 0, // an SVG attribute is case-sensitive: preact would write "tabIndex", which focuses nothing
      "aria-label": text,
      onClick: () => onJump(j),
      onKeyDown: (e: KeyboardEvent) => {
        if (e.key !== "Enter" && e.key !== " ") return;
        e.preventDefault();
        onJump(j);
      },
    };
    return (
      <g class="flow-node" {...link} data-active={attrs.active} data-on={attrs.on}>
        <title>{text}</title>
        {children}
      </g>
    );
  };
  /** A rectangular block from x0 to x1, y0 to y1. */
  const box = (x0: number, x1: number, y0 = Y - NODE_H / 2, y1 = Y + NODE_H / 2) => (
    <rect class="flow-box" x={x0} y={y0} width={x1 - x0} height={y1 - y0} rx={3} />
  );

  const diagram = (f: Flow) => {
    const typeName = pageLabel(DELAY_TABS[f.delayType]);
    const algoLabel = pageLabel(ALGO_TABS[f.algo]);
    const eqNode = (x0: number, x1: number) =>
      node(
        "eq",
        f,
        "EQ",
        { active: f.eq.on },
        <>
          {box(x0, x1)}
          <Label x={(x0 + x1) / 2} y={Y - 3} title="EQ" detail={f.eq.on ? (f.eq.post ? "post" : "pre") : "off"} />
        </>,
      );
    // OUT R's source tap, in out_r order: L (OUT L), V (reverb wet), W (delay wet), R0 (raw input).
    const taps: [number, number][] = [
      [940, Y],
      [700, 40],
      [416, Y],
      [44, Y],
    ];
    const outRFrom = taps[f.outR] ?? taps[0]!;
    return (
      <>
        {/* The main line IN → X, under the pre EQ and the input color. */}
        <Wire
          pts={[
            [30, Y],
            [262, Y],
          ]}
        />
        <Wire
          pts={[
            [262, Y],
            [280, Y],
          ]}
          active={f.delayMode !== 1}
        />
        {/* The delay's wet W into the delay mix, the mix D on to the reverb mix, and on to OUT L. */}
        <Wire
          pts={[
            [400, Y],
            [430, Y],
          ]}
        />
        <Wire
          pts={[
            [470, Y],
            [720, Y],
          ]}
        />
        <Wire
          pts={[
            [760, Y],
            [970, Y],
          ]}
        />
        {/* The delay mix's dry: X around the delay. */}
        <Wire
          pts={[
            [262, Y],
            [262, 176],
            [450, 176],
            [450, 150],
          ]}
        />
        {/* The feedback loop. */}
        <Wire
          pts={[
            [400, 118],
            [412, 118],
            [412, 88],
            [268, 88],
            [268, 118],
            [280, 118],
          ]}
        />
        {/* The reverb's input: X (dry), W (delay wet) or D (delay mix). */}
        <Wire
          pts={[
            [262, Y],
            [262, 30],
            [500, 30],
          ]}
          active={f.routing === 2}
        />
        <Wire
          pts={[
            [416, Y],
            [416, 40],
            [500, 40],
          ]}
          active={f.routing === 0}
        />
        <Wire
          pts={[
            [486, Y],
            [486, 50],
            [500, 50],
          ]}
          active={f.routing === 1}
        />
        <Wire
          pts={[
            [560, 40],
            [580, 40],
          ]}
        />
        <Wire
          pts={[
            [680, 40],
            [740, 40],
            [740, 110],
          ]}
        />
        {f.bypass && (
          <Wire
            kind="bypass"
            pts={[
              [44, Y],
              [44, 8],
              [893, 8],
              [893, 108],
            ]}
          />
        )}
        {!mono && <Wire kind="out-r" pts={[outRFrom, [outRFrom[0], 270], [970, 270]]} />}

        <Tap x={30} y={Y} />
        <text class="flow-title" x={30} y={Y - 12} text-anchor="middle">
          IN
        </text>
        {(f.bypass || (!mono && f.outR === 3)) && <Tap x={44} y={Y} />}
        {!f.eq.post && eqNode(60, 130)}
        {f.colorAll &&
          node(
            "color",
            f,
            `${typeName} color`,
            {},
            <>
              {box(150, 250)}
              <Label x={200} y={Y - 3} title={`${typeName} color`} detail={readout("delay_color")} />
            </>,
          )}
        <Tap x={262} y={Y} />
        {node(
          "delay",
          f,
          "Delay",
          { active: f.delayMode !== 1 },
          <>
            {box(280, 400, 100, 160)}
            <Label x={340} y={117} title="Delay" detail={`${typeName} · ${MODE_NAMES[f.delayMode] ?? "—"}`} />
            <text class="flow-detail" x={340} y={150} text-anchor="middle">
              {`${readout("delay_time")} · fb ${readout("delay_feedback")}`}
            </text>
          </>,
        )}
        {!f.colorAll &&
          node(
            "color",
            f,
            `${typeName} color`,
            {},
            <>
              {box(300, 380, 76, 100)}
              <text class="flow-detail" x={340} y={92} text-anchor="middle">
                {`color ${readout("delay_color")}`}
              </text>
            </>,
          )}
        {f.sosMode !== 0 && (
          <>
            <line class="flow-wire" data-active={f.sosOn} x1={340} y1={160} x2={340} y2={196} />
            {node(
              "sos",
              f,
              "Sound on sound",
              { on: f.sosOn },
              <>
                {box(280, 400, 196, 232)}
                <Label x={340} y={210} title={`SOS ${SOS_NAMES[f.sosMode]}`} detail={f.sosOn ? "on" : "off"} />
              </>,
            )}
          </>
        )}
        <Tap x={416} y={Y} />
        {node(
          "delayMix",
          f,
          "Delay mix",
          {},
          <>
            <circle class="flow-box" cx={450} cy={Y} r={20} />
            <text class="flow-title" x={450} y={Y + 4} text-anchor="middle">
              Mix
            </text>
            <text class="flow-detail" x={472} y={170}>
              {readout("delay_mix")}
            </text>
          </>,
        )}
        <Tap x={486} y={Y} />
        {node(
          "reverbIn",
          f,
          "Reverb input",
          {},
          <>
            {box(500, 560, 24, 56)}
            <Label x={530} y={37} title="Input" detail={ROUTING_NAMES[f.routing]} />
          </>,
        )}
        {node(
          "reverb",
          f,
          `${algoLabel} reverb`,
          {},
          <>
            {box(580, 680, 18, 62)}
            <Label x={630} y={37} title={algoLabel} detail={`space ${readout(SPACE[f.algo] ?? "hall_space")}`} />
          </>,
        )}
        <Tap x={700} y={40} />
        {node(
          "reverbMix",
          f,
          "Reverb mix",
          {},
          <>
            <circle class="flow-box" cx={740} cy={Y} r={20} />
            <text class="flow-title" x={740} y={Y + 4} text-anchor="middle">
              Mix
            </text>
            <text class="flow-detail" x={740} y={168} text-anchor="middle">
              {readout("reverb_mix")}
            </text>
          </>,
        )}
        {f.eq.post && eqNode(780, 850)}
        <g class="flow-node" data-on={!f.bypass} data-bypass={f.bypass}>
          {box(866, 920)}
          <Label x={893} y={Y - 3} title="FS1" detail={f.bypass ? "bypass" : "on"} />
        </g>
        <Tap x={940} y={Y} />
        <Tap x={970} y={Y} />
        <text class="flow-title" x={970} y={Y - 12} text-anchor="middle">
          {mono ? "OUT" : "OUT L"}
        </text>
        {!mono &&
          node(
            "outR",
            f,
            "OUT R",
            {},
            <>
              <rect class="flow-hit" x={924} y={244} width={74} height={52} rx={3} />
              <Tap x={970} y={270} />
              <text class="flow-title" x={970} y={258} text-anchor="middle">
                OUT R
              </text>
              <text class="flow-detail" x={996} y={290} text-anchor="end">
                {OUT_R_NAMES[f.outR]}
              </text>
            </>,
          )}
      </>
    );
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
          diagram(flow)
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
