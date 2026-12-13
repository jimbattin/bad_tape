import { expect, test } from "bun:test";
import { idleReason, pageLabel, ROWS, unplacedRows } from "./layout";
import { GROUP, type ParamInfo } from "./protocol";
import { ALGO_IDS, type AlgoId } from "./reverbs";
import { docParams, MIDI_DOC } from "./testing/midiDoc";

test("every saveable parameter (all but bypass, delay_sos and preset) is laid out exactly once", () => {
  const rows = docParams();
  expect(rows.size).toBeGreaterThan(100);
  const saveable = [...rows.keys()].filter((name) => name !== "bypass" && name !== "delay_sos" && name !== "preset");
  expect(ROWS.map((r) => r.name).sort()).toEqual(saveable.sort());
});

test("link marks are the Arbitration section's source/target pairs", () => {
  const pairs = [...MIDI_DOC.matchAll(/`(\w+)` writes `(\w+)` =/g)].map((m) => `${m[1]}>${m[2]}`);
  expect(pairs.length).toBe(18);
  const marked = ROWS.filter((r) => r.link).map((r) => `${r.link}>${r.name}`);
  expect(marked.sort()).toEqual(pairs.sort());
});

test("the Binson rows dim only where the firmware ignores them", () => {
  const idle = (name: string, values: Record<string, number>) => {
    const r = ROWS.find((x) => x.name === name);
    if (!r) throw new Error(name);
    return idleReason(r, (n) => values[n]) !== undefined;
  };
  const binsonEcho = { delay_type: 1, delay_tape_spacing: 3, delay_tape_binson_mode: 0 };
  expect(idle("delay_feedback", binsonEcho)).toBe(true);
  expect(idle("delay_feedback", { ...binsonEcho, delay_tape_binson_mode: 2 })).toBe(false);
  expect(idle("delay_feedback", { ...binsonEcho, delay_type: 2 })).toBe(false);
  expect(idle("delay_feedback", { ...binsonEcho, delay_tape_spacing: 2 })).toBe(false);
  expect(idle("delay_feedback", {})).toBe(false);
  for (const name of ["delay_tape_wow", "delay_tape_flutter", "delay_tape_dropouts"]) {
    expect(idle(name, { delay_tape_spacing: 3 })).toBe(true);
    expect(idle(name, { delay_tape_spacing: 2 })).toBe(false);
  }
  expect(idle("delay_tape_binson_mode", { delay_tape_spacing: 3 })).toBe(false);
  for (const s of [0, 1, 2]) expect(idle("delay_tape_binson_mode", { delay_tape_spacing: s })).toBe(true);
  expect(idle("delay_tape_binson_mode", {})).toBe(false);
});

test("an algorithm's gate dims while no reverb_algo position runs it", () => {
  const idle = (algo: AlgoId, positions: readonly AlgoId[]) => {
    const r = ROWS.find((x) => x.name === `${algo}_gate`);
    if (!r) throw new Error(algo);
    return idleReason(r, () => undefined, positions);
  };
  for (const algo of ALGO_IDS) {
    const why = `${pageLabel(algo)} not selected for Down, Middle or Up`;
    expect(idle(algo, ["plate", "rmx", "canyon"])).toBe(["plate", "rmx", "canyon"].includes(algo) ? undefined : why);
    // Every position on Massive: only its gate acts.
    expect(idle(algo, ["massive", "massive", "massive"])).toBe(algo === "massive" ? undefined : why);
    // Positions unknown: none dims.
    expect(idle(algo, [])).toBeUndefined();
  }
});

test("a parameter the layout misses is listed on its group's page; a placed one is not", () => {
  const info = (name: string, group: number): ParamInfo => ({
    id: 0,
    taper: 0,
    control: 0,
    group,
    defCode: 0,
    name,
    unit: "",
    min: 0,
    max: 1,
  });
  const rows = unplacedRows([info("x_new", GROUP.hall), info("delay_mix", GROUP.delay)]);
  expect(rows.get("hall")).toEqual([{ name: "x_new", label: "x_new" }]);
  expect(rows.has("delay")).toBe(false);
});
