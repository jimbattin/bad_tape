import { expect, test } from "bun:test";
import { ROWS } from "./layout";
import { docParams, MIDI_DOC } from "./testing/midiDoc";

test("every saveable parameter is laid out exactly once", () => {
  const rows = docParams();
  expect(rows.size).toBeGreaterThan(100);
  const saveable = [...rows].filter(([, p]) => p.control === "").map(([name]) => name);
  expect(ROWS.map((r) => r.name).sort()).toEqual(saveable.sort());
});

test("link marks are the Arbitration section's source/target pairs", () => {
  const pairs = [...MIDI_DOC.matchAll(/`(\w+)` writes `(\w+)` =/g)].map((m) => `${m[1]}>${m[2]}`);
  expect(pairs.length).toBe(11);
  const marked = ROWS.filter((r) => r.link).map((r) => `${r.link}>${r.name}`);
  expect(marked.sort()).toEqual(pairs.sort());
});
