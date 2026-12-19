// The Presets tab's rules: the slot texts and the preset files: `.syx` files of PRESET WRITE frames (link.h), which a
// SysEx librarian can also send as is.
import { decodePresetBody } from "./presetBody";
import { CMD, LINK_HEADER, PRESET_STATUS, PRESETS, presetWrite } from "./protocol";
import type { PresetEntry } from "./state";
import { errorText } from "./status";

/** The slot's shown name: its stored name, else "Preset N". */
export const presetLabel = (slot: number, entry: { name: string } | undefined): string =>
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
export const isReadable = (entry: { status: number } | undefined): boolean =>
  entry?.status === PRESET_STATUS.stored || entry?.status === PRESET_STATUS.older;

/** One preset of a preset file: the slot its frame names, its name and its PRESET WRITE body. */
interface PresetFileEntry {
  slot: number;
  name: string;
  body: Uint8Array;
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
    if (m.length < 7 || LINK_HEADER.some((b, k) => m[k] !== b) || m[4] !== CMD.presetWrite)
      throw new Error(`Message ${n} is not a Bad Tape preset`);
    const slot = m[5]!;
    if (slot < 1 || slot > PRESETS) throw new Error(`Message ${n}: no preset slot ${slot}`);
    if (out.some((e) => e.slot === slot)) throw new Error(`Preset ${slot} is in the file twice`);
    const body = m.slice(6, -1);
    try {
      out.push({ slot, name: decodePresetBody(body).name, body });
    } catch (e) {
      throw new Error(`Message ${n}: ${errorText(e)}`);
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

/** The file name of every stored preset's file (Export all). */
export const PRESETS_FILE_NAME = "bad-tape-presets.syx";

/** One preset's file name, from its slot and name. */
export function presetFileName(slot: number, name: string): string {
  const safe = name.replace(/[^\p{L}\p{N}_-]+/gu, "-").replace(/^-+|-+$/g, "");
  return `bad-tape-preset-${slot}${safe ? `-${safe}` : ""}.syx`;
}
