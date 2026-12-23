import { expect, test } from "bun:test";
import {
  assignGroups,
  assignValue,
  FS2_ASSIGN,
  fs2Param,
  NO_PARAM,
  PEDAL_SLOT,
  slotName,
  slotParams,
  switchName,
  switchParams,
} from "./controls";
import { PAGES } from "./layout";
import { GROUP, type ParamInfo } from "./protocol";
import { parseParamTable } from "./sim";
import { MIDI_DOC } from "./testing/midiDoc";
import { type ParamTable, toCode } from "./values";

const TAB_GROUP: Record<string, number> = {
  delay: GROUP.delay,
  bbd: GROUP.delay,
  tape: GROUP.delay,
  digital: GROUP.delay,
  hall: GROUP.hall,
  rmx: GROUP.rmx,
  massive: GROUP.massive,
  bloom: GROUP.bloom,
  abyss: GROUP.abyss,
  plate: GROUP.plate,
  canyon: GROUP.canyon,
  flange: GROUP.flange,
  eq: GROUP.eq,
  controls: GROUP.knobs,
};
const base = { taper: 0, control: 0, defCode: 0, unit: "", min: 0, max: 1 } as const;
const enumOf = (id: number, name: string, group: number, control: number, max: number): ParamInfo => ({
  ...base,
  id,
  name,
  group,
  control,
  taper: 2,
  max,
});

/** The laid-out parameters with a factory switch, and its control byte. */
const FACTORY_SWITCH: Record<string, number> = { delay_mode: 1, delay_type: 2, reverb_algo: 3 };
/** The reverb_algo positions' pick parameters with params.h's units, which name their algorithms. */
const POSITION_UNITS: Record<string, string> = {
  reverb_down: "0 plate, 1 rmx, 2 hall, 3 massive, 4 canyon, 5 flange, 6 bloom, 7 abyss",
  reverb_mid: "0 rmx, 1 hall, 2 massive, 3 plate, 4 canyon, 5 flange, 6 bloom, 7 abyss",
  reverb_up: "0 canyon, 1 flange, 2 plate, 3 rmx, 4 hall, 5 massive, 6 bloom, 7 abyss",
};

/**
 * Every laid-out row as a parameter (group from its page's TAB_GROUP entry, else global): the factory switch
 * parameters as 3-value enums on their switch, the positions' picks as 8-value enums, the assignments as 0-255 enums,
 * the rest linear with control 0.
 */
const params: ParamInfo[] = PAGES.flatMap((p) =>
  p.sections.flatMap((sec) => sec.rows.map((r) => ({ name: r.name, group: TAB_GROUP[p.id] ?? 0 }))),
).map(({ name, group }, id) => {
  const control = FACTORY_SWITCH[name];
  if (control !== undefined) return enumOf(id, name, group, control, 2);
  const unit = POSITION_UNITS[name];
  if (unit !== undefined) return { ...enumOf(id, name, group, 0, 7), unit };
  return group === GROUP.knobs ? enumOf(id, name, group, 0, 255) : { ...base, id, name, group };
});
const byName = (name: string): ParamInfo => {
  const p = params.find((q) => q.name === name);
  if (!p) throw new Error(name);
  return p;
};

test("every assignment option label is unique", () => {
  const labels = assignGroups(params, "knob").flatMap((g) => g.options.map((o) => o.label));
  expect(labels.length).toBeGreaterThan(100);
  expect(new Set(labels).size).toBe(labels.length);
});

test("slotParams resolves Space to the running algorithm's and drops none and parameters with a factory control", () => {
  const algo = byName("reverb_algo");
  const down = byName("reverb_down");
  const mid = byName("reverb_mid");
  const up = byName("reverb_up");
  const assigned: Record<string, number> = {
    [slotName(0)]: byName("plate_space").id,
    [slotName(1)]: NO_PARAM,
    [slotName(2)]: algo.id,
  };
  const running = [
    ["plate_space", "rmx_space", "canyon_space"],
    ["plate_space", "hall_space", "canyon_space"],
    ["plate_space", "rmx_space", "flange_space"],
    ["plate_space", "massive_space", "canyon_space"],
    ["massive_space", "plate_space", "hall_space"],
    ["flange_space", "flange_space", "rmx_space"],
  ];
  for (const [d, m, u, row] of [
    [0, 0, 0, 0],
    [0, 1, 0, 1],
    [0, 0, 1, 2],
    [0, 2, 0, 3],
    [3, 3, 4, 4],
    [5, 5, 3, 5],
  ] as const) {
    for (const a of [0, 1, 2]) {
      const codeOf = (id: number): number | undefined => {
        const p = params[id];
        if (!p) return undefined;
        if (p.id === algo.id) return toCode(p, a);
        if (p.id === down.id) return toCode(p, d);
        if (p.id === mid.id) return toCode(p, m);
        if (p.id === up.id) return toCode(p, u);
        return toCode(p, assigned[p.name] ?? NO_PARAM);
      };
      const slots = slotParams(params, codeOf, false);
      expect(slots[0]?.name).toBe(running[row]![a]!);
      expect(slots[1]).toBeUndefined();
      expect(slots[2]).toBeUndefined();
    }
  }
});

test("slotParams resolves the pedal slot from pedal_assign only with a pedal jack", () => {
  const target = byName("delay_mix");
  const codeOf = (id: number): number | undefined => {
    const p = params[id];
    if (!p) return undefined;
    return toCode(p, p.name === "pedal_assign" ? target.id : p.name === "reverb_algo" ? 1 : NO_PARAM);
  };
  expect(slotParams(params, codeOf, false)[PEDAL_SLOT]).toBeUndefined();
  expect(slotParams(params, codeOf, true)[PEDAL_SLOT]?.name).toBe("delay_mix");
});

/** A small table, ids = index: enums of 2-33 values, a linear parameter and the factory switch/footswitch ones. */
const small: ParamInfo[] = [
  enumOf(0, "eq_enable", GROUP.eq, 0, 1),
  enumOf(1, "delay_mode", GROUP.delay, 1, 2),
  enumOf(2, "out_r", GROUP.global, 0, 3),
  enumOf(3, "reverb_gate_sync", GROUP.global, 0, 32),
  { ...base, id: 4, name: "delay_time", group: GROUP.delay },
  enumOf(5, "bypass", GROUP.global, 4, 1),
  enumOf(6, "delay_sos", GROUP.delay, 5, 1),
];
const optionIds = (kind: "knob" | "switch" | "fs2"): number[] =>
  assignGroups(small, kind)
    .flatMap((g) => g.options.map((o) => o.id))
    .filter((id) => id !== NO_PARAM)
    .sort((a, b) => a - b);

test("switch options are 2-3 value enums, FS2's 2-5", () => {
  expect(optionIds("switch")).toEqual([0, 1, 5, 6]);
  expect(optionIds("fs2")).toEqual([0, 1, 2, 5, 6]);
  expect(optionIds("knob")).toEqual([0, 2, 3, 4]);
});

test("switchParams resolves assignments, drops misfits and falls back to the factory switch", () => {
  const table: ParamInfo[] = [
    ...small,
    enumOf(7, "reverb_algo", GROUP.global, 3, 2),
    enumOf(8, switchName(0), GROUP.knobs, 0, 255),
    enumOf(9, switchName(1), GROUP.knobs, 0, 255),
  ];
  const assigned: Record<string, number> = { [switchName(0)]: 2, [switchName(1)]: 0 }; // out_r (4 values), eq_enable
  const codeOf = (id: number): number | undefined => {
    const p = table[id];
    return p && toCode(p, assigned[p.name] ?? 0);
  };
  const sw = switchParams(table, codeOf, 3);
  expect(sw[0]).toBeUndefined();
  expect(sw[1]?.name).toBe("eq_enable");
  expect(sw[2]?.name).toBe("reverb_algo"); // no sw3_assign (older firmware): the factory SW3 parameter
});

test("a Terrarium's SW4 resolves sw4_assign, never a positions parameter, and has no factory fallback", () => {
  const table: ParamInfo[] = [
    ...small,
    enumOf(7, "reverb_algo", GROUP.global, 3, 2),
    enumOf(8, switchName(3), GROUP.knobs, 0, 255),
    enumOf(9, "sw1_positions", GROUP.knobs, 0, 2),
  ];
  const codes =
    (sw4: number) =>
    (id: number): number | undefined => {
      const p = table[id];
      return p && toCode(p, p.name === switchName(3) ? sw4 : 0);
    };
  expect(switchParams(table, codes(7), 4)[3]?.name).toBe("reverb_algo");
  expect(switchParams(table, codes(9), 4)[3]).toBeUndefined(); // a 3-value enum, but a switch setting
  expect(switchParams(small, codes(7), 4)[3]).toBeUndefined(); // no sw4_assign: no factory SW4 to fall back to
});

test("preset goes on the FS2 tap only", () => {
  const all = [...params, enumOf(params.length, "preset", GROUP.global, 0, 10)];
  const labels = (kind: "knob" | "switch" | "fs2") =>
    assignGroups(all, kind).flatMap((g) => g.options.map((o) => `${g.label}:${o.label}`));
  expect(labels("fs2")).toContain("Other:Preset (next stored)");
  expect(labels("knob").some((l) => l.includes("Preset (next stored)"))).toBe(false);
  expect(labels("switch").some((l) => l.includes("Preset (next stored)"))).toBe(false);
});

test("fs2Param follows fs2_assign, and falls back to the factory FS2 parameter without it", () => {
  expect(fs2Param(small, () => 0)?.name).toBe("delay_sos"); // no fs2_assign (older firmware): control 5
  const table: ParamInfo[] = [...small, enumOf(7, FS2_ASSIGN, GROUP.knobs, 0, 255)];
  const codeOf = (id: number): number | undefined => {
    const p = table[id];
    return p && toCode(p, p.name === FS2_ASSIGN ? 1 : 0);
  };
  expect(fs2Param(table, codeOf)?.name).toBe("delay_mode");
});

const doc = parseParamTable(MIDI_DOC);
const docId = (name: string) => doc.find((p) => p.name === name)!.id;
const knob1 = doc.find((p) => p.name === slotName(0))!;
/** A table without reverb_mid (v4.0.0 and older): reverb_algo's unit names `mid` the middle algorithm. */
const olderBuild = (mid: "rmx" | "hall"): ParamTable =>
  doc.map((p) =>
    p.name === "reverb_mid" ? undefined : p.name === "reverb_algo" ? { ...p, unit: `0 plate, 1 ${mid}, 2 canyon` } : p,
  );
/** What knob 1 drives with it assigned `assign` and reverb_algo, reverb_mid, reverb_up, reverb_down at `algo`, `mid`,
 * `up`, `down`. */
const knob1Drives = (
  table: ParamTable,
  assign: string,
  algo: number,
  mid: number,
  up = 0,
  down = 0,
): string | undefined => {
  const values: Record<string, number> = {
    [slotName(0)]: docId(assign),
    reverb_algo: algo,
    reverb_down: down,
    reverb_mid: mid,
    reverb_up: up,
  };
  const codeOf = (id: number): number | undefined => {
    const p = table[id];
    return p && toCode(p, values[p.name] ?? NO_PARAM);
  };
  return slotParams(table, codeOf, false)[0]?.name;
};

test("assignValue maps every Space macro to the middle algorithm's Space and refuses a parameter a control owns", () => {
  for (const s of [
    "plate_space",
    "hall_space",
    "rmx_space",
    "canyon_space",
    "flange_space",
    "massive_space",
    "bloom_space",
    "abyss_space",
  ])
    expect(assignValue(doc, knob1, toCode(knob1, docId(s)))).toBe(docId("hall_space")); // reverb_mid's default
  expect(assignValue(doc, knob1, toCode(knob1, docId("reverb_algo")))).toBe(NO_PARAM);
  expect(assignValue(doc, knob1, toCode(knob1, docId("delay_mix")))).toBe(docId("delay_mix"));
  // Without reverb_mid: the Space of the middle algorithm reverb_algo's unit names.
  expect(assignValue(olderBuild("hall"), knob1, toCode(knob1, docId("rmx_space")))).toBe(docId("hall_space"));
  expect(assignValue(olderBuild("rmx"), knob1, toCode(knob1, docId("hall_space")))).toBe(docId("rmx_space"));
});

test("a Space knob drives the Space of the algorithm reverb_algo's position runs", () => {
  expect(knob1Drives(doc, "rmx_space", 1, 1)).toBe("hall_space");
  expect(knob1Drives(doc, "hall_space", 1, 0)).toBe("rmx_space");
  expect(knob1Drives(doc, "rmx_space", 1, 2)).toBe("massive_space");
  expect(knob1Drives(doc, "rmx_space", 0, 1)).toBe("plate_space");
  expect(knob1Drives(doc, "rmx_space", 2, 1)).toBe("canyon_space");
  expect(knob1Drives(doc, "rmx_space", 2, 1, 1)).toBe("flange_space");
  expect(knob1Drives(doc, "rmx_space", 0, 0, 0, 3)).toBe("massive_space");
  expect(knob1Drives(doc, "rmx_space", 1, 6)).toBe("bloom_space");
  expect(knob1Drives(doc, "rmx_space", 1, 7)).toBe("abyss_space");
  expect(knob1Drives(doc, "rmx_space", 2, 0, 4)).toBe("hall_space");
  // Without reverb_mid: the middle algorithm reverb_algo's unit names.
  expect(knob1Drives(olderBuild("hall"), "rmx_space", 1, 0)).toBe("hall_space");
  expect(knob1Drives(olderBuild("rmx"), "rmx_space", 1, 1)).toBe("rmx_space");
});

const offered = (table: ParamTable) =>
  assignGroups(table, "knob").flatMap((g) => g.options.map((o) => table[o.id]?.name));

test("both middle algorithms are offered", () => {
  expect(offered(doc)).toContain("rmx_decay");
  expect(offered(doc)).toContain("hall_rt_mid");
});
