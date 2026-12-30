// What a firmware file the user picked is, before it is written to the pedal (FirmwareDialog).
import { BOARD, boardName, isFunBox } from "./protocol";

/** Where the Daisy bootloader keeps the app (dfu-util -s 0x90040000). */
export const APP_ADDRESS = 0x90040000;
/** A BOOT_SRAM image runs from AXI SRAM: 512 KiB less the bootloader's 32 KiB (the linker script's SRAM). */
const MAX_IMAGE_BYTES = 491520;

export type FirmwareKind = "pedal" | "bench" | "latency" | "other";

export interface FirmwareFile {
  size: number;
  kind: FirmwareKind;
  /** protocol.ts BOARD, null when the file names none */
  board: number | null;
}

export const kindLabel: Record<FirmwareKind, string> = {
  pedal: "Bad Tape pedal firmware",
  bench: "DSP benchmark image",
  latency: "latency test image",
  other: "unknown firmware",
};

const u32At = (b: Uint8Array, i: number): number =>
  (b[i]! | (b[i + 1]! << 8) | (b[i + 2]! << 16) | (b[i + 3]! << 24)) >>> 0;

function hasAscii(b: Uint8Array, s: string): boolean {
  const first = s.charCodeAt(0);
  const last = b.length - s.length;
  for (let i = b.indexOf(first); i !== -1 && i <= last; i = b.indexOf(first, i + 1)) {
    let j = 1;
    while (j < s.length && b[i + j] === s.charCodeAt(j)) j++;
    if (j === s.length) return true;
  }
  return false;
}

/**
 * The kind and board of a Daisy BOOT_SRAM image (its vector table: the stack in DTCM or AXI SRAM, the reset handler
 * in AXI SRAM below the bootloader); throws Error(reason) for anything else (internal-flash and BOOT_QSPI images too).
 */
export function inspectFirmware(b: Uint8Array): FirmwareFile {
  const n = b.length;
  if (n === 0) throw new Error("EMPTY FILE");
  if (n > MAX_IMAGE_BYTES) throw new Error(`TOO LARGE: ${n} BYTES (AT MOST ${MAX_IMAGE_BYTES})`);
  const notImage = new Error("NOT A DAISY SRAM FIRMWARE IMAGE");
  if (n < 8) throw notImage;
  const sp = u32At(b, 0);
  const reset = u32At(b, 4);
  const spOk = (sp >= 0x20000000 && sp <= 0x20020000) || (sp >= 0x24000000 && sp <= 0x24080000);
  const handler = (reset & ~1) >>> 0;
  if (!spOk || (reset & 1) === 0 || handler < 0x24000000 || handler >= 0x24078000) throw notImage;
  const kind: FirmwareKind = hasAscii(b, "bad_tape %s sysclk")
    ? "pedal"
    : hasAscii(b, "bad_tape_bench %s")
      ? "bench"
      : hasAscii(b, "bad_tape_latency %s")
        ? "latency"
        : "other";
  const board = hasAscii(b, "burningbungalow")
    ? BOARD.burningBungalow
    : hasAscii(b, "terrarium")
      ? BOARD.terrarium
      : hasAscii(b, "funbox")
        ? BOARD.funbox
        : hasAscii(b, "hothouse")
          ? BOARD.hothouse
          : null;
  return { size: n, kind, board };
}

/** What the user must accept before this file goes to a pedal whose board is pedalBoard (null: unknown). */
export function firmwareWarnings(f: Pick<FirmwareFile, "kind" | "board">, pedalBoard: number | null): string[] {
  const w: string[] = [];
  if (f.kind === "bench" || f.kind === "latency")
    w.push(
      `This is the ${kindLabel[f.kind]}, not the pedal firmware: the pedal is not a pedal until pedal firmware is uploaded again.`,
    );
  if (f.kind === "other") w.push("This file is not Bad Tape firmware.");
  if (f.kind === "pedal" && f.board === null) w.push("The file names no board.");
  if (f.kind === "pedal" && isFunBox(f.board))
    w.push("FunBox firmware is experimental: it was written from the FunBox design files and never tried on a FunBox.");
  if (f.board !== null && pedalBoard !== null && f.board !== pedalBoard)
    w.push(`This firmware is for a ${boardName(f.board)}; this pedal is a ${boardName(pedalBoard)}.`);
  return w;
}
