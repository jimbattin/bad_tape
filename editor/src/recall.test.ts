import { expect, test } from "bun:test";
import { LINK_SOURCE } from "./layout";
import { BOARD } from "./protocol";
import { recallSets } from "./recall";
import { parseParamTable } from "./sim";
import { MIDI_DOC } from "./testing/midiDoc";
import { isSaveable, paramNamed, toCode } from "./values";

const PARAMS = parseParamTable(MIDI_DOC);
const SAVEABLE = PARAMS.filter((p) => isSaveable(p, true));
const param = (name: string) => paramNamed(PARAMS, name)!;
/** The factory codes with these values (by parameter name) on top. */
const codes = (values: Record<string, number> = {}): number[] => {
  const c = PARAMS.map((p) => p.defCode);
  for (const [name, v] of Object.entries(values)) c[param(name).id] = toCode(param(name), v);
  return c;
};
const recalled = (from: number[], to: number[]) =>
  recallSets(
    PARAMS,
    SAVEABLE,
    (id) => from[id],
    (id) => to[id]!,
    BOARD.hothouse,
  );
const names = (sets: { id: number }[]) => sets.map((x) => PARAMS[x.id]!.name);

test("a Space goes before every parameter it writes, the unchanged ones too", () => {
  const saved = codes({ plate_size: 30 });
  const sets = recalled(codes({ plate_size: 30, plate_space: 90 }), saved);
  const written = [...LINK_SOURCE].filter(([, source]) => source === "plate_space").map(([name]) => name);
  expect(written).toHaveLength(4);
  expect(names(sets)[0]).toBe("plate_space");
  expect(names(sets).slice(1).sort()).toEqual(written.sort());
  expect(sets.find((x) => x.id === param("plate_size").id)?.code).toBe(saved[param("plate_size").id]!);
});

test("what a knob drove only in the old layout is recalled; what a control keeps is not", () => {
  const release = param("delay_duck_release").id;
  const from = codes({
    knob_1_primary: release,
    delay_duck_release: 700,
    delay_mix: 80,
    reverb_mix: 10,
    delay_type: 2,
  });
  // Knob 2 (reverb_mix) and SW2 (delay_type) own theirs before and after.
  expect(names(recalled(from, codes())).sort()).toEqual(["delay_duck_release", "delay_mix", "knob_1_primary"]);
});

test("the Space knob 3 keeps is the running algorithm's after the recall", () => {
  // The middle position ran the Abyss: knob 3 leaves abyss_space for hall_space.
  const from = codes({ reverb_mid: 7, abyss_space: 90, hall_space: 10 });
  const sets = names(recalled(from, codes()));
  expect(sets.slice(0, 2).sort()).toEqual(["abyss_space", "hall_space"]);
  expect(sets).toContain("reverb_mid");
  expect(names(recalled(codes({ hall_space: 10 }), codes()))).toEqual([]);
});
