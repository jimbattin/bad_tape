// The reverb algorithms and what each reverb_algo position runs (params.h PositionParam, btctl::ToVerb).
import type { ParamInfo } from "./protocol";
import { enumLabels, fromCode, type ParamTable, paramNamed } from "./values";

/** Every algorithm a pedal can run, in the Reverb tab's sub-tab order. */
export const ALGO_IDS = ["plate", "hall", "rmx", "massive", "canyon", "flange", "bloom", "abyss"] as const;
export type AlgoId = (typeof ALGO_IDS)[number];
const isAlgoId = (s: string): s is AlgoId => (ALGO_IDS as readonly string[]).includes(s);

export const ALGO_LABEL: Readonly<Record<AlgoId, string>> = {
  plate: "Plate",
  hall: "Hall",
  rmx: "RMX",
  massive: "Massive",
  canyon: "Canyon",
  flange: "FlangeVerb",
  bloom: "Bloom",
  abyss: "Abyss",
};

/** The factory picks (reverb_down, reverb_mid, reverb_up at their defaults): the positions' algorithms before the
 * table is known, and the fallback for a pick this editor cannot name. */
const FACTORY_ALGOS: readonly AlgoId[] = ["plate", "hall", "canyon"];
/** The parameter picking each reverb_algo position's algorithm, in reverb_algo order. */
const POSITIONS = [
  { name: "reverb_down", pick: "down" },
  { name: "reverb_mid", pick: "mid" },
  { name: "reverb_up", pick: "up" },
] as const;

/** The values of reverb_down, reverb_mid and reverb_up; undefined: the factory default, or the parameter is not in
 * the table. */
export interface AlgoPicks {
  down?: number;
  mid?: number;
  up?: number;
}

/** The positions' picks from values by name: each rounded; undefined while unknown, not finite or not in the table. */
export function picksOf(get: (name: string) => number | undefined): AlgoPicks {
  const at = (name: string): number | undefined => {
    const v = get(name);
    return v !== undefined && Number.isFinite(v) ? Math.round(v) : undefined;
  };
  return { down: at("reverb_down"), mid: at("reverb_mid"), up: at("reverb_up") };
}

/** The pedal picks reverb_algo's middle algorithm with reverb_mid (firmware compiling both, params.h). Older firmware
 * compiles one, named in reverb_algo's unit, and leaves the other middle algorithm inert. */
const hasMidSelect = (params: ParamTable): boolean => paramNamed(params, "reverb_mid") !== undefined;

/**
 * The algorithm each reverb_algo position runs, in reverb_algo order (two may be the same): each position's pick in
 * `picks` (undefined: its factory default), named by its parameter's unit. Firmware without reverb_mid (v4.0.0 and
 * older): the algorithms reverb_algo's unit names ("0 plate, 1 hall, 2 canyon"); FACTORY_ALGOS before the table is
 * known.
 */
export function positionAlgos(params: ParamTable, picks: AlgoPicks = {}): readonly AlgoId[] {
  if (hasMidSelect(params))
    return POSITIONS.map(({ name, pick }, i) => {
      const p = paramNamed(params, name);
      const label = p && enumLabels(p)?.[Math.round((picks[pick] ?? fromCode(p, p.defCode)) - p.min)];
      return label && isAlgoId(label) ? label : FACTORY_ALGOS[i]!;
    });
  const p = paramNamed(params, "reverb_algo");
  const labels = p && enumLabels(p);
  return labels && labels.length > 0 && labels.every(isAlgoId) ? labels : FACTORY_ALGOS;
}

/** Every algorithm the firmware offers, in ALGO_IDS order: those reverb_down, reverb_mid and reverb_up can pick (their
 * units) and those the positions run (positionAlgos: older firmware's compiled ones, FACTORY_ALGOS before the table is
 * known). */
export function offeredAlgos(params: ParamTable, picks: AlgoPicks = {}): readonly AlgoId[] {
  const offered = new Set<string>(positionAlgos(params, picks));
  for (const { name } of POSITIONS) {
    const p = paramNamed(params, name);
    for (const label of (p && enumLabels(p)) ?? []) offered.add(label);
  }
  return ALGO_IDS.filter((a) => offered.has(a));
}

/** The running algorithm: reverb_algo's value `algo` with the positions' values `picks` (params.h btctl::ToVerb);
 * the middle one if `algo` is out of range. */
export function runningAlgo(params: ParamTable, algo: number, picks: AlgoPicks = {}): AlgoId {
  const algos = positionAlgos(params, picks);
  return algos[algo] ?? algos[1]!;
}

/** reverb_algo's value names, the algorithms its positions run (positionAlgos); undefined for every other parameter,
 * whose unit names its values. */
export const algoNames = (params: ParamTable, info: ParamInfo, picks: AlgoPicks = {}): readonly string[] | undefined =>
  info.name === "reverb_algo" ? positionAlgos(params, picks) : undefined;
