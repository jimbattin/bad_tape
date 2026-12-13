// The PRESET DATA / PRESET WRITE body (daisy/src/link.h): <format> <name length> <name> <entries>.
import { nameBytes, u14, u14At } from "./protocol";

/** The format this editor writes (preset_store.h kFormatVersion). */
export const PRESET_FORMAT = 1;
/** A preset name's longest length in code points. */
const PRESET_NAME_CHARS = 24;
/** A preset name's longest UTF-8 length (preset_store.h kNameBytes). */
const PRESET_NAME_BYTES = 96;
/** A body entry: <id hi> <id lo> and the value's five float32 bytes (link.h kPresetEntryBytes). */
const PRESET_ENTRY_BYTES = 7;

/** Why name cannot be a preset name (at most PRESET_NAME_CHARS code points, no control characters), or null. */
export function presetNameError(name: string): string | null {
  if ([...name].length > PRESET_NAME_CHARS) return `${PRESET_NAME_CHARS} characters at most`;
  // biome-ignore lint/suspicious/noControlCharactersInRegex: the control characters are what it rejects
  if (/[\u0000-\u001f\u007f]/.test(name)) return "No control characters";
  return null;
}

/** A float32 as five 7-bit bytes, most significant first (4, 7, 7, 7, 7 bits; link.h PutF32). */
function putF32(v: number): number[] {
  const bits = new DataView(new ArrayBuffer(4));
  bits.setFloat32(0, v);
  const u = bits.getUint32(0);
  return [u >>> 28, ...[1, 2, 3, 4].map((k) => (u >>> (28 - 7 * k)) & 0x7f)];
}

/** The float32 five 7-bit bytes at b[i] hold; null when the first byte has bits above the 4 it carries. */
function getF32(b: ArrayLike<number>, i: number): number | null {
  if (b[i]! > 0x0f) return null;
  let u = b[i]!;
  for (let k = 1; k < 5; k++) u = ((u << 7) | b[i + k]!) >>> 0;
  const bits = new DataView(new ArrayBuffer(4));
  bits.setUint32(0, u);
  return bits.getFloat32(0);
}

/** A body: the format, the name and an entry per value in id order. */
export function encodePresetBody(name: string, values: ReadonlyMap<number, number>): number[] {
  const bytes = nameBytes(name);
  const entries = [...values.keys()].sort((a, b) => a - b).flatMap((id) => [...u14(id), ...putF32(values.get(id)!)]);
  return [...u14(PRESET_FORMAT), bytes.length / 2, ...bytes, ...entries];
}

/**
 * The name `bytes` 7-bit bytes at b[start…] hold (two per UTF-8 byte, link.h DecodeBytes); throws for an odd count, a
 * name longer than PRESET_NAME_BYTES, a pair above 0xFF, invalid UTF-8 or a name the pedal refuses.
 */
export function decodePresetName(b: ArrayLike<number>, start: number, bytes: number): string {
  if (bytes % 2 !== 0 || bytes / 2 > PRESET_NAME_BYTES) throw new Error("malformed preset name");
  const pairs = Array.from({ length: bytes / 2 }, (_, i) => u14At(b, start + 2 * i));
  let name: string;
  try {
    if (pairs.some((v) => v > 0xff)) throw new Error();
    name = new TextDecoder("utf-8", { fatal: true }).decode(Uint8Array.from(pairs));
  } catch {
    throw new Error("malformed preset name");
  }
  const error = presetNameError(name);
  if (error) throw new Error(`preset name: ${error}`);
  return name;
}

/** A preset body's content: its name and its value for each id it holds. */
export interface PresetContent {
  name: string;
  values: Map<number, number>;
}

/**
 * A body's name and values (link.h DecodePresetBody); throws an Error for a body the pedal refuses for its shape.
 * Entries with a non-finite value are skipped and a later entry for an id wins.
 */
export function decodePresetBody(body: ArrayLike<number>): PresetContent {
  const nameLen = body[2] ?? 0;
  const entries = body.length - 3 - 2 * nameLen;
  if (body.length < 3 || u14At(body, 0) < 1 || nameLen > PRESET_NAME_BYTES || entries < 0)
    throw new Error("malformed preset");
  if (entries % PRESET_ENTRY_BYTES !== 0) throw new Error("malformed preset values");
  const name = decodePresetName(body, 3, 2 * nameLen);
  const values = new Map<number, number>();
  for (let e = 3 + 2 * nameLen; e < body.length; e += PRESET_ENTRY_BYTES) {
    const v = getF32(body, e + 2);
    if (v === null) throw new Error("malformed preset values");
    if (Number.isFinite(v)) values.set(u14At(body, e), v);
  }
  return { name, values };
}
