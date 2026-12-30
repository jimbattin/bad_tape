// What Recall saved and Recall factory send to bring the pedal to a set of codes.
import { controlMark, controlsOf, isSpace } from "./controls";
import { LINK_SOURCE } from "./layout";
import type { ParamInfo } from "./protocol";
import type { ParamTable } from "./values";

/**
 * The SETs, in send order, that bring `saveable` from the codes `shown` to `target`. Left out: a parameter a control
 * owns both now and in the target's layout (the control's position is its value). The Space macros go first, each
 * followed by every parameter it writes, changed or not: the pedal writes those when Space moves (params.h kLinks).
 */
export function recallSets(
  params: ParamTable,
  saveable: readonly ParamInfo[],
  shown: (id: number) => number | undefined,
  target: (id: number) => number,
  board: number | null,
): { id: number; code: number }[] {
  const before = controlsOf(params, shown, board);
  const layout = controlsOf(params, target, board);
  const keptIn = (c: typeof before, id: number): boolean =>
    controlMark(before, id) !== undefined && controlMark(c, id) !== undefined;
  // A switch may keep reverb_algo, and the algorithm running then decides which Space a knob on Space owns.
  const after = controlsOf(params, (id) => (keptIn(layout, id) ? shown(id) : target(id)), board);
  const free = saveable.filter((p) => !keptIn(after, p.id));
  const changed = new Set(free.filter((p) => shown(p.id) !== target(p.id)));
  const spaces = [...changed].filter((p) => isSpace(p.name));
  const moved = new Set(spaces.map((p) => p.name));
  const rest = free.filter((p) => !isSpace(p.name) && (changed.has(p) || moved.has(LINK_SOURCE.get(p.name) ?? "")));
  return [...spaces, ...rest].map((p) => ({ id: p.id, code: target(p.id) }));
}
