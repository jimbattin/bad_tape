import { expect, test } from "bun:test";
import { idleReason, ROWS } from "./layout";
import { docParams, MIDI_DOC } from "./testing/midiDoc";

test("every saveable parameter (all but bypass, delay_sos and preset) is laid out exactly once", () => {
  const rows = docParams();
  expect(rows.size).toBeGreaterThan(100);
  const saveable = [...rows.keys()].filter((name) => name !== "bypass" && name !== "delay_sos" && name !== "preset");
  expect(ROWS.map((r) => r.name).sort()).toEqual(saveable.sort());
});

test("link marks are the Arbitration section's source/target pairs", () => {
  const pairs = [...MIDI_DOC.matchAll(/`(\w+)` writes `(\w+)` =/g)].map((m) => `${m[1]}>${m[2]}`);
  expect(pairs.length).toBe(11);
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
