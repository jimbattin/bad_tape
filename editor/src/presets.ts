// The Presets tab's rules: name checks (link.h PRESET SAVE/NAME; preset_store.h ValidName), the slot texts, and the
// preset files: `.syx` files of PRESET WRITE frames (link.h), which a SysEx librarian can also send as is.
import { LINK_HEADER, PRESET_NAME_CHARS, PRESET_STATUS, PRESET_WRITE_CMD, PRESETS, presetWrite } from "./protocol";
import type { PresetEntry } from "./state";

/** Why name cannot be a preset name (at most PRESET_NAME_CHARS code points, no control characters), or null. */
export function presetNameError(name: string): string | null {
  if ([...name].length > PRESET_NAME_CHARS) return `${PRESET_NAME_CHARS} characters at most`;
  // biome-ignore lint/suspicious/noControlCharactersInRegex: the control characters are what it rejects
  if (/[\u0000-\u001f\u007f]/.test(name)) return "No control characters";
  return null;
}

/** The slot's shown name: its stored name, else "Preset N". */
export const presetLabel = (slot: number, entry: PresetEntry | undefined): string =>
  entry?.name ? entry.name : `Preset ${slot}`;

/** The slot's status text. */
export function presetStatusText(entry: PresetEntry | undefined): string {
  switch (entry?.status) {
    case PRESET_STATUS.stored:
      return "Stored";
    case PRESET_STATUS.older:
      return `Older format v${entry.version}: Save or Rename updates it`;
    case PRESET_STATUS.unreadable:
      return `Format v${entry.version} is newer than this firmware: update the firmware to use it`;
    default:
      return "Empty";
  }
}

/** The slot holds a preset the pedal can recall and export (stored or an older format). */
export const isReadable = (entry: PresetEntry | undefined): boolean =>
  entry?.status === PRESET_STATUS.stored || entry?.status === PRESET_STATUS.older;

/** One preset of a preset file: the slot its frame names, its name and its PRESET WRITE body. */
export interface PresetFileEntry {
  slot: number;
  name: string;
  body: Uint8Array;
}

/** A body entry: <id hi> <id lo> and the value's five float32 bytes (link.h kPresetEntryBytes). */
const ENTRY_BYTES = 7;
/** A preset name's longest UTF-8 length (preset_store.h kNameBytes). */
const NAME_BYTES = 96;

/**
 * The name of a PRESET WRITE body (link.h: <fmt hi> <fmt lo> <name len> <name> <entries>); throws for a body the pedal
 * refuses for its shape (it also refuses a format newer than its own).
 */
function bodyName(body: Uint8Array): string {
  const nameLen = body[2] ?? 0;
  const entries = body.length - 3 - 2 * nameLen;
  if (body.length < 3 || ((body[0]! << 7) | body[1]!) < 1 || nameLen > NAME_BYTES || entries < 0)
    throw new Error("malformed preset");
  if (entries % ENTRY_BYTES !== 0) throw new Error("malformed preset values");
  const pairs = Array.from({ length: nameLen }, (_, i) => (body[3 + 2 * i]! << 7) | body[4 + 2 * i]!);
  let name: string;
  try {
    if (pairs.some((b) => b > 0xff)) throw new Error();
    name = new TextDecoder("utf-8", { fatal: true }).decode(Uint8Array.from(pairs));
  } catch {
    throw new Error("malformed preset name");
  }
  const nameError = presetNameError(name);
  if (nameError) throw new Error(`preset name: ${nameError}`);
  for (let e = 3 + 2 * nameLen; e < body.length; e += ENTRY_BYTES)
    if (body[e + 2]! > 0x0f) throw new Error("malformed preset values");
  return name;
}

/** The preset file of these presets (PRESET DATA answers): a PRESET WRITE frame each, to its own slot. */
export function presetFile(presets: readonly { slot: number; body: Uint8Array }[]): Uint8Array<ArrayBuffer> {
  return Uint8Array.from(presets.flatMap((p) => presetWrite(p.slot, p.body)));
}

/** The presets of a preset file (.syx of PRESET WRITE frames, link.h); throws an Error naming what is wrong. */
export function parsePresetFile(bytes: Uint8Array): PresetFileEntry[] {
  const out: PresetFileEntry[] = [];
  for (let i = 0; i < bytes.length; ) {
    const n = out.length + 1;
    const end = bytes.indexOf(0xf7, i);
    if (bytes[i] !== 0xf0 || end < 0) throw new Error("Not a SysEx file");
    const m = bytes.subarray(i, end + 1);
    i = end + 1;
    if (m.subarray(1, -1).some((b) => b > 0x7f)) throw new Error("Not a SysEx file");
    if (m.length < 7 || LINK_HEADER.some((b, k) => m[k] !== b) || m[4] !== PRESET_WRITE_CMD)
      throw new Error(`Message ${n} is not a Bad Tape preset`);
    const slot = m[5]!;
    if (slot < 1 || slot > PRESETS) throw new Error(`Message ${n}: no preset slot ${slot}`);
    if (out.some((e) => e.slot === slot)) throw new Error(`Preset ${slot} is in the file twice`);
    const body = m.slice(6, -1);
    try {
      out.push({ slot, name: bodyName(body), body });
    } catch (e) {
      throw new Error(`Message ${n}: ${(e as Error).message}`);
    }
  }
  if (out.length === 0) throw new Error("No presets in the file");
  return out;
}

/**
 * The writes of an import: with slot null every preset to the slot it was exported from; with a slot, the file's
 * only preset to it (throws for a file with more).
 */
export function importPlan(
  entries: readonly PresetFileEntry[],
  slot: number | null,
): { slot: number; entry: PresetFileEntry }[] {
  if (slot === null) return entries.map((entry) => ({ slot: entry.slot, entry }));
  if (entries.length !== 1)
    throw new Error(`The file holds ${entries.length} presets: Import all writes each to its own slot`);
  return [{ slot, entry: entries[0]! }];
}

/** A preset file's name: one preset's slot and name, or the bank's (slot null). */
export function presetFileName(slot: number | null, name: string): string {
  if (slot === null) return "bad-tape-presets.syx";
  const safe = name.replace(/[^\p{L}\p{N}_-]+/gu, "-").replace(/^-+|-+$/g, "");
  return `bad-tape-preset-${slot}${safe ? `-${safe}` : ""}.syx`;
}
