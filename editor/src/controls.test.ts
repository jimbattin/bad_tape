import { expect, test } from "bun:test";
import { assignGroups, NO_PARAM, PEDAL_SLOT, SPACE, slotName, slotParams, switchName, switchParams } from "./controls";
import { PAGES } from "./layout";
import { GROUP, type ParamInfo } from "./protocol";
import { toCode } from "./values";

const TAB_GROUP: Record<string, number> = {
  delay: GROUP.delay,
  bbd: GROUP.delay,
  tape: GROUP.delay,
  digital: GROUP.delay,
  hall: GROUP.hall,
  plate: GROUP.plate,
  canyon: GROUP.canyon,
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

/**
 * Every laid-out row as a parameter (group from its page's TAB_GROUP entry, else global): the factory switch
 * parameters as 3-value enums on their switch, the assignments as 0-255 enums, the rest linear with control 0.
 */
const params: ParamInfo[] = PAGES.flatMap((p) =>
  p.sections.flatMap((sec) => sec.rows.map((r) => ({ name: r.name, group: TAB_GROUP[p.id] ?? 0 }))),
).map(({ name, group }, id) => {
  const control = FACTORY_SWITCH[name];
  if (control !== undefined) return enumOf(id, name, group, control, 2);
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

test("slotParams resolves Space to the active algorithm's and drops none and parameters with a factory control", () => {
  const algo = byName("reverb_algo");
  const assigned: Record<string, number> = {
    [slotName(0)]: byName("plate_space").id,
    [slotName(1)]: NO_PARAM,
    [slotName(2)]: algo.id,
  };
  for (const a of [0, 1, 2]) {
    const codeOf = (id: number): number | undefined => {
      const p = params[id];
      if (!p) return undefined;
      if (p.id === algo.id) return toCode(p, a);
      return toCode(p, assigned[p.name] ?? NO_PARAM);
    };
    const slots = slotParams(params, codeOf, false);
    expect(slots[0]?.name).toBe(SPACE[a]);
    expect(slots[1]).toBeUndefined();
    expect(slots[2]).toBeUndefined();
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
