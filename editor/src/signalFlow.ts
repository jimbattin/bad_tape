// The pedal's signal flow as the Signal tab draws it (components/SignalFlow.tsx), from the parameters
// (daisy/src/dsp/engine.h: EQ pre or post, the input color, the delay, sound on sound, the mixes, the reverb's input,
// bypass and OUT R's source), and where each block's parameters are edited.
import { DELAY_TABS, type SubId, type TabId } from "./layout";
import { type AlgoPicks, picksOf, runningAlgo } from "./reverbs";
import type { ParamTable } from "./values";

export interface Flow {
  bypass: boolean;
  eq: { on: boolean; post: boolean };
  /** delay_mode: 0 reverse, 1 off, 2 forward. */
  delayMode: 0 | 1 | 2;
  /** delay_type: 0 BBD, 1 tape, 2 digital. */
  delayType: 0 | 1 | 2;
  /** The selected type's scope (delay_bbd_scope / delay_tape_scope / delay_crush_scope) is all: its color is on the
   * chain's input; otherwise it is in the feedback loop. */
  colorAll: boolean;
  /** delay_sos_mode: 0 off, 1 301, 2 501, 3 overdub. */
  sosMode: 0 | 1 | 2 | 3;
  /** delay_sos. */
  sosOn: boolean;
  /** routing, the reverb's input: 0 delay wet, 1 delay mix, 2 dry. */
  routing: 0 | 1 | 2;
  /** reverb_algo: the position, 0 down, 1 middle, 2 up, whose algorithm runs (reverbs.ts positionAlgos). */
  algo: 0 | 1 | 2;
  /** reverb_down, reverb_mid and reverb_up: each position's algorithm (their units name them); each undefined on
   * firmware without it. */
  picks: AlgoPicks;
  /** out_r: 0 left, 1 reverb wet, 2 delay wet, 3 dry. */
  outR: 0 | 1 | 2 | 3;
}

/** The scope parameter of each delay type, in delay_type order. */
const SCOPE_OF_TYPE = ["delay_bbd_scope", "delay_tape_scope", "delay_crush_scope"] as const;

/** The flow from parameter values by name; null while any is unknown. */
export function readFlow(get: (name: string) => number | undefined): Flow | null {
  const names = [
    "bypass",
    "eq_enable",
    "eq_position",
    "delay_mode",
    "delay_type",
    ...SCOPE_OF_TYPE,
    "delay_sos_mode",
    "delay_sos",
    "routing",
    "reverb_algo",
    "out_r",
  ];
  const v = new Map<string, number>();
  for (const n of names) {
    const x = get(n);
    if (x === undefined || !Number.isFinite(x)) return null;
    v.set(n, Math.round(x));
  }
  const at = (n: string): number => v.get(n)!;
  const delayType = at("delay_type") as Flow["delayType"];
  return {
    bypass: at("bypass") === 1,
    eq: { on: at("eq_enable") === 1, post: at("eq_position") === 1 },
    delayMode: at("delay_mode") as Flow["delayMode"],
    delayType,
    colorAll: at(SCOPE_OF_TYPE[delayType]) === 1,
    sosMode: at("delay_sos_mode") as Flow["sosMode"],
    sosOn: at("delay_sos") === 1,
    routing: at("routing") as Flow["routing"],
    algo: at("reverb_algo") as Flow["algo"],
    picks: picksOf(get),
    outR: at("out_r") as Flow["outR"],
  };
}

export type FlowNode = "eq" | "color" | "delay" | "sos" | "delayMix" | "reverbIn" | "reverb" | "reverbMix" | "outR";

/** A place in the editor: a tab, optionally one of its sub-tabs, and a section of that page (its title in layout.ts)
 * or the whole page. */
export interface Jump {
  tab: TabId;
  sub?: SubId;
  section?: string;
}

/** Each delay type's section on its sub-tab, in delay_type order. */
const TYPE_SECTIONS = ["Bucket brigade", "Tape", "Digital"] as const;

/** Where a block of the flow is edited (params: the pedal's table, which names its algorithms). */
export function jumpOf(node: FlowNode, f: Flow, params: ParamTable): Jump {
  switch (node) {
    case "eq":
      return { tab: "eq", section: "Stage" };
    case "color":
      return { tab: "delay", sub: DELAY_TABS[f.delayType], section: TYPE_SECTIONS[f.delayType] };
    case "delay":
    case "delayMix":
      return { tab: "delay", section: "Delay" };
    case "sos":
      return { tab: "delay", section: "Sound on sound" };
    case "reverbIn":
    case "reverbMix":
      return { tab: "reverb", section: "Reverb" };
    case "reverb":
      return { tab: "reverb", sub: runningAlgo(params, f.algo, f.picks) };
    case "outR":
      return { tab: "signal", section: "Outputs" };
  }
}
