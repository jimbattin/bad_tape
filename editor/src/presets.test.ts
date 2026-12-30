import { expect, test } from "bun:test";
import { readFileSync } from "node:fs";
import { NO_PARAM } from "./controls";
import { decodePresetBody } from "./presetBody";
import { importPlan, parsePresetFile, presetFile, presetFileName, presetLabel, presetStatusText } from "./presets";
import { presetSave } from "./protocol";
import { parseParamTable } from "./sim";
import { MIDI_DOC } from "./testing/midiDoc";
import { SMALL_PRESET_BODY } from "./testing/presetData";

const BODY = Uint8Array.from(SMALL_PRESET_BODY);
const HEAD = [0xf0, 0x7d, 0x62, 0x02];
/** A PRESET WRITE frame with this slot and body. */
const write = (slot: number, body: readonly number[]) => [...HEAD, 0x0f, slot, ...body, 0xf7];
const error = (bytes: number[]): string => {
  try {
    parsePresetFile(Uint8Array.from(bytes));
  } catch (e) {
    return (e as Error).message;
  }
  return "parsed";
};

test("a preset file is its presets' PRESET WRITE frames, and reads back", () => {
  const file = presetFile([
    { slot: 2, body: BODY },
    { slot: 9, body: BODY },
  ]);
  expect([...file]).toEqual([...write(2, SMALL_PRESET_BODY), ...write(9, SMALL_PRESET_BODY)]);
  expect(parsePresetFile(file)).toEqual([
    { slot: 2, name: "A☃", body: BODY },
    { slot: 9, name: "A☃", body: BODY },
  ]);
});

test("a preset file with anything else is refused, naming what is wrong", () => {
  expect(error([])).toBe("No presets in the file");
  expect(error([0x00, 0x01])).toBe("Not a SysEx file");
  expect(error([...write(2, SMALL_PRESET_BODY).slice(0, -1)])).toBe("Not a SysEx file"); // no F7
  expect(error([...write(2, SMALL_PRESET_BODY), 0x90, 0x40, 0x7f])).toBe("Not a SysEx file");
  expect(error([...write(1, SMALL_PRESET_BODY), ...presetSave(3, "x")])).toBe("Message 2 is not a Bad Tape preset");
  expect(error([0xf0, 0x7d, 0x62, 0x01, 0x0f, 0x02, ...SMALL_PRESET_BODY, 0xf7])).toBe(
    "Message 1 is not a Bad Tape preset",
  ); // link version 01
  expect(error(write(11, SMALL_PRESET_BODY))).toBe("Message 1: no preset slot 11");
  expect(error([...write(4, SMALL_PRESET_BODY), ...write(4, SMALL_PRESET_BODY)])).toBe("Preset 4 is in the file twice");
  const body = (patch: (b: number[]) => void) => {
    const b = [...SMALL_PRESET_BODY];
    patch(b);
    return write(2, b);
  };
  expect(error(body((b) => (b[1] = 0)))).toBe("Message 1: malformed preset"); // format 0
  expect(error(body((b) => (b[4] = 0x0a)))).toBe("Message 1: preset name: No control characters");
  expect(error(body((b) => (b[5] = 0x03)))).toBe("Message 1: malformed preset name"); // a pair above 0xFF
  expect(error(body((b) => (b[6] = 0x02)))).toBe("Message 1: malformed preset name"); // E2 → 82: not UTF-8
  expect(error(body((b) => (b[13] = 0x10)))).toBe("Message 1: malformed preset values");
  expect(error(body((b) => b.pop()))).toBe("Message 1: malformed preset values");
  expect(error(body((b) => (b[2] = 60)))).toBe("Message 1: malformed preset");
});

test("an import writes each preset to its own slot, or a file's only preset to the chosen one", () => {
  const [a, b] = parsePresetFile(Uint8Array.from([...write(2, SMALL_PRESET_BODY), ...write(9, SMALL_PRESET_BODY)]));
  expect(importPlan([a!, b!], null)).toEqual([
    { slot: 2, entry: a! },
    { slot: 9, entry: b! },
  ]);
  expect(importPlan([b!], 4)).toEqual([{ slot: 4, entry: b! }]);
  expect(() => importPlan([a!, b!], 4)).toThrow("The file holds 2 presets: Import all writes each to its own slot");
});

test("the factory presets leave the expression pedal on none: its input floats on a FunBox v1 or v2", () => {
  const pedal = parseParamTable(MIDI_DOC).find((p) => p.name === "pedal_assign")!.id;
  const presets = parsePresetFile(readFileSync(new URL("../../factory-presets.syx", import.meta.url)));
  expect(presets.map((p) => decodePresetBody(p.body).values.get(pedal))).toEqual(new Array(10).fill(NO_PARAM));
});

test("preset file names", () => {
  expect(presetFileName(3, "Big Room/Hall ☃")).toBe("bad-tape-preset-3-Big-Room-Hall.syx");
  expect(presetFileName(3, "Écho")).toBe("bad-tape-preset-3-Écho.syx");
  expect(presetFileName(3, "")).toBe("bad-tape-preset-3.syx");
});

test("an empty name shows as Preset N", () => {
  expect(presetLabel(4, { name: "" })).toBe("Preset 4");
  expect(presetLabel(4, undefined)).toBe("Preset 4");
  expect(presetLabel(4, { name: "Lead" })).toBe("Lead");
});

test("status texts", () => {
  expect(presetStatusText(undefined)).toBe("Empty");
  expect(presetStatusText({ status: 0, version: 0, name: "" })).toBe("Empty");
  expect(presetStatusText({ status: 1, version: 1, name: "" })).toBe("Stored");
  expect(presetStatusText({ status: 2, version: 1, name: "" })).toBe("Older format v1: Save or Rename updates it");
  expect(presetStatusText({ status: 3, version: 2, name: "" })).toBe(
    "Format v2 is newer than this firmware: update the firmware to use it",
  );
});
