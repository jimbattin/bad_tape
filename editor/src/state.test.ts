import { describe, expect, test } from "bun:test";
import { NO_LINK } from "./link";
import { BOARD, type ParamInfo } from "./protocol";
import { effectiveSaved, initial, isEdited, isOverridden, reducer, type State, shownCode } from "./state";
import { toCode } from "./values";

const knob: ParamInfo = {
  id: 4,
  taper: 0,
  control: 0,
  group: 1,
  defCode: 8192,
  name: "delay_mix",
  unit: "%",
  min: 0,
  max: 100,
};
const plain: ParamInfo = { ...knob, id: 30, control: 0, name: "delay_tape_wow" };
const assignInfo: ParamInfo = {
  id: 108,
  taper: 2,
  control: 0,
  group: 6,
  defCode: 0,
  name: "knob_1_primary",
  unit: "param id (255 = none)",
  min: 0,
  max: 255,
};
// knob_1_primary drives delay_mix (id 4), its factory default.
const assign: ParamInfo = { ...assignInfo, defCode: toCode(assignInfo, 4) };

const linked = { ...NO_LINK, status: "LINKED", linked: true };
const start = (): State =>
  [knob, plain, assign].reduce(
    (s, info) => reducer(s, { type: "msg", msg: { kind: "param", info, code: info.defCode }, now: 0 }),
    reducer(initial, { type: "link", snap: linked }),
  );
const value = (s: State, id: number, code: number, now: number) =>
  reducer(s, { type: "msg", msg: { kind: "value", id, code }, now });
const edited = (s: State, id: number, code: number) => reducer(s, { type: "local", id, code, now: 0 });

describe("editor overrides of pedal controls", () => {
  test("a local edit of a knob parameter marks it", () => {
    expect(isOverridden(edited(start(), knob.id, 12000), knob.id)).toBe(true);
  });

  test("a pedal value while the edit is young keeps the mark (echo of an older throttled SET)", () => {
    const s = value(edited(start(), knob.id, 12000), knob.id, 9000, 100);
    expect(isOverridden(s, knob.id)).toBe(true);
  });

  test("a later pedal value within the slack keeps the mark", () => {
    const s = value(edited(start(), knob.id, 12000), knob.id, 12016, 1000);
    expect(isOverridden(s, knob.id)).toBe(true);
  });

  test("a later pedal value beyond the slack clears the mark (the knob took over)", () => {
    const s = value(edited(start(), knob.id, 12000), knob.id, 11500, 1000);
    expect(isOverridden(s, knob.id)).toBe(false);
  });

  test("a parameter on no switch and no primary knob slot is never marked", () => {
    expect(isOverridden(edited(start(), plain.id, 12000), plain.id)).toBe(false);
  });

  test("losing the link clears every mark", () => {
    const s = reducer(edited(start(), knob.id, 12000), { type: "link", snap: { ...linked, linked: false } });
    expect(isOverridden(s, knob.id)).toBe(false);
  });

  test("a remapped knob 1 moves the mark to its new parameter", () => {
    const s = value(start(), assign.id, toCode(assign, plain.id), 1000);
    expect(isOverridden(edited(s, knob.id, 12000), knob.id)).toBe(false);
    expect(isOverridden(edited(s, plain.id, 12000), plain.id)).toBe(true);
  });

  test("a parameter on a switch is marked; reassigning the switch drops the mark", () => {
    const eq: ParamInfo = { ...knob, id: 72, taper: 2, group: 5, name: "eq_enable", unit: "0 off, 1 on", max: 1 };
    const swInfo: ParamInfo = { ...assignInfo, id: 160, name: "sw1_assign" };
    const sw: ParamInfo = { ...swInfo, defCode: toCode(swInfo, eq.id) };
    const s = [eq, sw].reduce(
      (st, info) => reducer(st, { type: "msg", msg: { kind: "param", info, code: info.defCode }, now: 0 }),
      start(),
    );
    const marked = edited(s, eq.id, 16383);
    expect(isOverridden(marked, eq.id)).toBe(true);
    const none = value(marked, sw.id, toCode(sw, 255), 1000);
    expect(isOverridden(none, eq.id)).toBe(false);
    expect(isOverridden(edited(none, eq.id, 16383), eq.id)).toBe(false);
  });

  test("an editor write to a switch assignment moves the mark", () => {
    const eq: ParamInfo = { ...knob, id: 72, taper: 2, group: 5, name: "eq_enable", unit: "0 off, 1 on", max: 1 };
    const eqPos: ParamInfo = { ...eq, id: 73, name: "eq_position", unit: "0 pre, 1 post" };
    const swInfo: ParamInfo = { ...assignInfo, id: 160, name: "sw1_assign" };
    const sw: ParamInfo = { ...swInfo, defCode: toCode(swInfo, eq.id) };
    const s = [eq, eqPos, sw].reduce(
      (st, info) => reducer(st, { type: "msg", msg: { kind: "param", info, code: info.defCode }, now: 0 }),
      start(),
    );
    const marked = edited(s, eq.id, 16383);
    expect(isOverridden(marked, eq.id)).toBe(true);
    const moved = reducer(marked, { type: "local", id: sw.id, code: toCode(sw, eqPos.id), now: 0 });
    expect(isOverridden(moved, eq.id)).toBe(false);
    expect(isOverridden(edited(moved, eqPos.id, 16383), eqPos.id)).toBe(true);
  });
});

describe("the pedal's board", () => {
  const identity = (s: State, board: number) =>
    reducer(s, { type: "msg", msg: { kind: "identity", board, build: "abc1234" }, now: 0 });
  // pedal_assign drives delay_tape_wow (plain: on no knob slot).
  const pedalInfo: ParamInfo = { ...assignInfo, id: 137, name: "pedal_assign" };
  const pedalAssign: ParamInfo = { ...pedalInfo, defCode: toCode(pedalInfo, plain.id) };
  const withPedal = (board: number) =>
    identity(
      reducer(start(), { type: "msg", msg: { kind: "param", info: pedalAssign, code: pedalAssign.defCode }, now: 0 }),
      board,
    );

  test("an Identity Reply sets the board and build, and losing the link forgets them", () => {
    const s = identity(start(), BOARD.burningBungalow);
    expect(s.board).toBe(BOARD.burningBungalow);
    expect(s.build).toBe("abc1234");
    const lost = reducer(s, { type: "link", snap: { ...linked, linked: false } });
    expect(lost.board).toBeNull();
    expect(lost.build).toBeNull();
  });

  test("on a BurningBungalow or FunBox a local edit of the pedal's parameter marks it", () => {
    expect(isOverridden(edited(withPedal(BOARD.burningBungalow), plain.id, 12000), plain.id)).toBe(true);
    expect(isOverridden(edited(withPedal(BOARD.funbox), plain.id, 12000), plain.id)).toBe(true);
  });

  test("on a HotHouse the pedal assignment is ignored", () => {
    expect(isOverridden(edited(withPedal(BOARD.hothouse), plain.id, 12000), plain.id)).toBe(false);
  });
});

describe("a dump from an older firmware (fewer parameters)", () => {
  test("DUMP END trims what a newer firmware left and completes the table", () => {
    const five = [0, 1, 2, 3, 4].reduce(
      (s, id) => reducer(s, { type: "msg", msg: { kind: "param", info: { ...plain, id }, code: 100 }, now: 0 }),
      reducer(initial, { type: "link", snap: linked }),
    );
    const s = reducer(five, { type: "msg", msg: { kind: "dumpEnd", count: 3 }, now: 0 });
    expect(s.params.length).toBe(3);
    expect(s.dumped).toBe(true);
    expect([...s.current.keys()].sort()).toEqual([0, 1, 2]);
  });
});

test("PRESET and PRESETS END fill the slot list, and losing the link clears it", () => {
  const preset = { kind: "preset", slot: 3, status: 1, version: 1, name: "A☃" } as const;
  let s = reducer(initial, { type: "link", snap: linked });
  s = reducer(s, { type: "msg", msg: preset, now: 0 });
  expect(s.presets.get(3)).toEqual({ status: 1, version: 1, name: "A☃" });
  expect(s.presetsDone).toBe(false);
  s = reducer(s, { type: "msg", msg: { kind: "presetsEnd", count: 10 }, now: 0 });
  expect(s.presetsDone).toBe(true);
  const lost = reducer(s, { type: "link", snap: { ...linked, linked: false } });
  expect(lost.presets.size).toBe(0);
  expect(lost.presetsDone).toBe(false);
});

describe("local edits and power-up values", () => {
  test("a local edit shows for 250 ms, then the pedal's value; a tick drops it", () => {
    const e = edited(start(), knob.id, 12000);
    expect(shownCode(e, knob.id, 249)).toBe(12000);
    expect(shownCode(e, knob.id, 250)).toBe(8192);
    expect(reducer(e, { type: "tick", now: 249 })).toBe(e);
    expect(reducer(e, { type: "tick", now: 250 }).local.size).toBe(0);
  });

  test("a value is edited while it differs from the power-up value", () => {
    const saved = (id: number, has: boolean, code: number) => ({ kind: "saved", id, has, code }) as const;
    const s = start();
    expect(isEdited(s, knob.id)).toBe(false);
    const moved = value(s, knob.id, 9000, 0);
    expect(isEdited(moved, knob.id)).toBe(true);
    const kept = reducer(moved, { type: "msg", msg: saved(knob.id, true, 9000), now: 0 });
    expect(isEdited(kept, knob.id)).toBe(false);
    expect(effectiveSaved(kept, knob.id)).toBe(9000);
    const cleared = reducer(kept, { type: "msg", msg: saved(knob.id, false, 1), now: 0 });
    expect(effectiveSaved(cleared, knob.id)).toBe(8192);
    expect(isEdited(cleared, knob.id)).toBe(true);
  });
});

describe("status lines and the end of a dump", () => {
  const log = (s: State, underruns: number) =>
    reducer(s, {
      type: "msg",
      msg: { kind: "log", text: `load avg 523 max 610 permille underruns ${underruns} bypass off` },
      now: 0,
    });

  test("a status line sets the load, and a growing dropout total flags one xrun", () => {
    const first = log(start(), 2);
    expect(first.load).toEqual({ avg: 523, max: 610, underruns: 2 });
    expect(first.xrun).toBe(false);
    const grown = log(first, 3);
    expect(grown.xrun).toBe(true);
    expect(log(grown, 3).xrun).toBe(false);
  });

  test("DUMP END drops the ids past its count; a table with a gap is not dumped", () => {
    const s = reducer(start(), { type: "msg", msg: { kind: "dumpEnd", count: 31 }, now: 0 });
    expect(s.params[108]).toBeUndefined();
    expect(s.current.has(108)).toBe(false);
    expect(s.current.has(30)).toBe(true);
    expect(s.dumped).toBe(false);
  });

  test("SAVED END completes the saved values", () => {
    expect(reducer(start(), { type: "msg", msg: { kind: "savedEnd", count: 0 }, now: 0 }).savedDone).toBe(true);
  });
});
