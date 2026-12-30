import { expect, test } from "bun:test";
import { firmwareWarnings, inspectFirmware } from "./firmware";
import { BOARD } from "./protocol";

/** A 4096-byte BOOT_SRAM-like image: SP 0x20020000, reset 0x24000795, then the given ASCII strings. */
function image(texts: string[] = [], size = 4096, reset = 0x24000795): Uint8Array {
  const b = new Uint8Array(size);
  const v = new DataView(b.buffer);
  v.setUint32(0, 0x20020000, true);
  v.setUint32(4, reset, true);
  let at = 64;
  for (const t of texts) {
    for (const [i, c] of [...t].entries()) b[at + i] = c.charCodeAt(0);
    at += t.length + 1;
  }
  return b;
}

test("a pedal image names its kind and board", () => {
  expect(inspectFirmware(image(["bad_tape %s sysclk", "hothouse"]))).toEqual({
    size: 4096,
    kind: "pedal",
    board: BOARD.hothouse,
  });
  expect(inspectFirmware(image(["bad_tape %s sysclk", "terrarium"])).board).toBe(BOARD.terrarium);
  expect(inspectFirmware(image(["bad_tape_bench %s"])).kind).toBe("bench");
});

test("files that are not a Daisy SRAM image are refused", () => {
  expect(() => inspectFirmware(new Uint8Array(0))).toThrow("EMPTY FILE");
  expect(() => inspectFirmware(image([], 491521))).toThrow("TOO LARGE");
  expect(() => inspectFirmware(image([], 4096, 0x08000201))).toThrow("NOT A DAISY SRAM FIRMWARE IMAGE");
});

test("a board mismatch warns, a match does not", () => {
  const w = firmwareWarnings({ kind: "pedal", board: BOARD.hothouse }, BOARD.burningBungalow);
  expect(w).toHaveLength(1);
  expect(w[0]).toContain("HotHouse");
  expect(w[0]).toContain("BurningBungalow");
  expect(firmwareWarnings({ kind: "pedal", board: BOARD.burningBungalow }, BOARD.burningBungalow)).toEqual([]);
});

test("latency and BurningBungalow images name themselves", () => {
  expect(inspectFirmware(image(["bad_tape_latency %s"])).kind).toBe("latency");
  expect(inspectFirmware(image(["bad_tape %s sysclk", "burningbungalow"])).board).toBe(BOARD.burningBungalow);
});

test("a FunBox image names its board and warns that it is experimental, even on a FunBox", () => {
  const f = inspectFirmware(image(["bad_tape %s sysclk", "funbox"]));
  expect(f.board).toBe(BOARD.funbox);
  const w = firmwareWarnings(f, BOARD.funbox);
  expect(w).toHaveLength(1);
  expect(w[0]).toContain("experimental");
});

test("a reset vector without the Thumb bit is refused", () => {
  expect(() => inspectFirmware(image([], 4096, 0x24000794))).toThrow("NOT A DAISY SRAM FIRMWARE IMAGE");
});

test("a bench image, or a pedal image naming no board, warns once", () => {
  const bench = firmwareWarnings({ kind: "bench", board: null }, BOARD.hothouse);
  expect(bench).toHaveLength(1);
  expect(bench[0]).toContain("DSP benchmark image");
  const noBoard = firmwareWarnings({ kind: "pedal", board: null }, BOARD.hothouse);
  expect(noBoard).toHaveLength(1);
  expect(noBoard[0]).toContain("names no board");
});
