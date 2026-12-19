import { expect, test } from "bun:test";
import { decodePresetBody, decodePresetName, encodePresetBody, presetNameError } from "./presetBody";
import { SMALL_PRESET_BODY } from "./testing/presetData";

test("names: 24 code points at most, no control characters", () => {
  expect(presetNameError("☃".repeat(24))).toBeNull();
  expect(presetNameError("☃".repeat(25))).toBe("24 characters at most");
  expect(presetNameError("a\nb")).toBe("No control characters");
  expect(presetNameError("")).toBeNull();
});

test("the vector the firmware tests build decodes and encodes", () => {
  expect(decodePresetBody(SMALL_PRESET_BODY)).toEqual({
    name: "A☃",
    values: new Map([
      [4, 50],
      [6, 350],
    ]),
  });
  expect(
    encodePresetBody(
      "A☃",
      new Map([
        [6, 350],
        [4, 50],
      ]),
    ),
  ).toEqual(SMALL_PRESET_BODY);
});

test("a value round-trips as the float32 it is", () => {
  const body = encodePresetBody("x", new Map([[7, 0.1]]));
  expect(decodePresetBody(body).values.get(7)).toBe(Math.fround(0.1));
});

test("a later entry for an id wins and a non-finite value is skipped", () => {
  const entry = (id: number, v: number) => encodePresetBody("", new Map([[id, v]])).slice(3);
  const nan = encodePresetBody("", new Map([[9, Number.NaN]])).slice(3);
  const body = [0, 1, 0, ...entry(5, 1), ...entry(5, 2), ...nan];
  expect(decodePresetBody(body).values).toEqual(new Map([[5, 2]]));
});

const message = (body: number[]): string => {
  try {
    decodePresetBody(body);
  } catch (e) {
    return e instanceof Error ? e.message : String(e);
  }
  return "decoded";
};

test("a body the pedal refuses is refused with what is wrong", () => {
  const entry = SMALL_PRESET_BODY.slice(11, 18);
  expect(message([0, 0, 0])).toBe("malformed preset");
  expect(message([0, 1])).toBe("malformed preset");
  expect(message([0, 1, 0, 1, 2, 3, 4, 5, 6])).toBe("malformed preset values");
  expect(message([0, 1, 0, ...entry.slice(0, 2), 0x10, 0, 0, 0, 0])).toBe("malformed preset values");
  expect(message([0, 1, 1, 0x7f, 0x7f])).toBe("malformed preset name");
  expect(message([0, 1, 1, 0x01, 0x7f])).toBe("malformed preset name");
  expect(message([0, 1, 1, 0, 10])).toBe("preset name: No control characters");
});

test("a name is two 7-bit bytes per UTF-8 byte", () => {
  expect(decodePresetName([9, 0x00, 0x41, 0x01, 0x62, 0x01, 0x18, 0x01, 0x03], 1, 8)).toBe("A☃");
  expect(() => decodePresetName([0, 0x41, 0], 0, 3)).toThrow("malformed preset name");
});
