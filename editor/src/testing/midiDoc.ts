// docs/MIDI.md, for the tests that check the editor against the pedal's parameter table.
import { readFileSync } from "node:fs";

/** docs/MIDI.md's text. */
export const MIDI_DOC = readFileSync(new URL("../../../docs/MIDI.md", import.meta.url), "utf8");

/** One row of the parameter table. */
export interface DocParam {
  min: number;
  max: number;
  /** The Factory control column; "" for none. */
  control: string;
}

/** The parameter table, by name. */
export function docParams(): Map<string, DocParam> {
  const rows = new Map<string, DocParam>();
  for (const line of MIDI_DOC.split("\n")) {
    const c = line.split("|");
    // |Id|`name`|Unit|Min|Max|Default|Taper|Factory control|CC|Smoothing ms|Group|
    if (c.length === 13 && /^\d+$/.test(c[1]!))
      rows.set(c[2]!.replaceAll("`", ""), { min: Number(c[4]), max: Number(c[5]), control: c[8]! });
  }
  return rows;
}
