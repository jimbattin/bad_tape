import type { ComponentChildren } from "preact";
import { spaceOf } from "../controls";
import { DELAY_TABS, pageLabel } from "../layout";
import { runningAlgo } from "../reverbs";
import { type Flow, type FlowNode, type Jump, jumpOf } from "../signalFlow";
import type { ParamTable } from "../values";
import { Label, MODE_NAMES, NODE_H, Tap, Wire, Y } from "./flowParts";

interface Props {
  f: Flow;
  /** The pedal's parameter table: it names the reverb algorithms. */
  params: ParamTable;
  /** One output jack (a Terrarium): no OUT R, the output labelled OUT. */
  mono: boolean;
  /** A parameter's formatted value, "—" before the pedal answers. */
  readout: (name: string) => string;
  /** A block was clicked: open where it is edited. */
  onJump: (j: Jump) => void;
}

/** The blocks and wires of the signal flow in viewBox units (flowParts.tsx); a block links to where it is edited. */
export function FlowDiagram({ f, params, mono, readout, onJump }: Props) {
  /** A clickable block: a link to where it is edited, by mouse or Enter/Space. */
  const node = (
    id: FlowNode,
    title: string,
    attrs: { active?: boolean; on?: boolean },
    children: ComponentChildren,
  ) => {
    const j = jumpOf(id, f, params);
    const place = [pageLabel(j.tab), ...(j.sub ? [pageLabel(j.sub)] : []), ...(j.section ? [j.section] : [])];
    const text = `${title}: open ${place.join(" › ")}`;
    // As EqGraph's handles: an SVG group made focusable, since SVG has no link without a URL.
    const link = {
      role: "link" as const,
      tabindex: 0,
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

  const typeName = pageLabel(DELAY_TABS[f.delayType]);
  const algoLabel = pageLabel(runningAlgo(params, f.algo, f.picks));
  const eqNode = (x0: number, x1: number) =>
    node(
      "eq",
      "EQ",
      { active: f.eq.on },
      <>
        {box(x0, x1)}
        <Label x={(x0 + x1) / 2} y={Y - 3} title="EQ" detail={f.eq.on ? (f.eq.post ? "post" : "pre") : "off"} />
      </>,
    );
  // OUT R's source point, in out_r order: OUT L, the reverb wet, the delay wet, the raw input.
  const taps = [
    [940, Y],
    [700, 40],
    [416, Y],
    [44, Y],
  ] as const;
  const outRFrom = taps[f.outR];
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
      {!mono && (
        <Wire
          kind="out-r"
          pts={[
            [outRFrom[0], outRFrom[1]],
            [outRFrom[0], 270],
            [970, 270],
          ]}
        />
      )}

      <Tap x={30} y={Y} />
      <text class="flow-title" x={30} y={Y - 12} text-anchor="middle">
        IN
      </text>
      {(f.bypass || (!mono && f.outR === 3)) && <Tap x={44} y={Y} />}
      {!f.eq.post && eqNode(60, 130)}
      {f.colorAll &&
        node(
          "color",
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
            "Sound on sound",
            { on: f.sosOn },
            <>
              {box(280, 400, 196, 232)}
              <Label x={340} y={210} title={`SOS ${readout("delay_sos_mode")}`} detail={f.sosOn ? "on" : "off"} />
            </>,
          )}
        </>
      )}
      <Tap x={416} y={Y} />
      {node(
        "delayMix",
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
        "Reverb input",
        {},
        <>
          {box(500, 560, 24, 56)}
          <Label x={530} y={37} title="Input" detail={readout("routing")} />
        </>,
      )}
      {node(
        "reverb",
        `${algoLabel} reverb`,
        {},
        <>
          {box(580, 680, 18, 62)}
          <Label x={630} y={37} title={algoLabel} detail={`space ${readout(spaceOf(params, f.algo, f.picks))}`} />
        </>,
      )}
      <Tap x={700} y={40} />
      {node(
        "reverbMix",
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
          "OUT R",
          {},
          <>
            <rect class="flow-hit" x={924} y={244} width={74} height={52} rx={3} />
            <Tap x={970} y={270} />
            <text class="flow-title" x={970} y={258} text-anchor="middle">
              OUT R
            </text>
            <text class="flow-detail" x={996} y={290} text-anchor="end">
              {readout("out_r")}
            </text>
          </>,
        )}
    </>
  );
}
