// Wire formats between the editor and the pedal (daisy/src/link.h; docs/MIDI.md has the table).

/** A frame's first bytes, F0 7D 62 02, before the command. */
export const LINK_HEADER: readonly number[] = [0xf0, 0x7d, 0x62, 0x02];

/** Host → pedal commands (link.h); GET is used by the simulator only. */
export const CMD = {
  hello: 0x01,
  get: 0x02,
  set: 0x03,
  dump: 0x04,
  watch: 0x05,
  dfu: 0x06,
  save: 0x07,
  clear: 0x08,
  savedQuery: 0x09,
  presetsQuery: 0x0a,
  presetSave: 0x0b,
  presetName: 0x0c,
  presetClear: 0x0d,
  presetGet: 0x0e,
  presetWrite: 0x0f,
} as const;
/** Pedal → host messages (link.h kLog…kPresetData). */
export const MSG = {
  log: 0x12,
  value: 0x13,
  param: 0x14,
  dumpEnd: 0x15,
  saved: 0x16,
  store: 0x17,
  savedEnd: 0x18,
  preset: 0x19,
  presetsEnd: 0x1a,
  presetData: 0x1b,
} as const;

/** The largest 14-bit code. */
export const CODE_MAX = 16383;
/** STORE's status byte. */
export const STORE = { ok: 0, failed: 1, badRequest: 2 } as const;
/** PARAM's group byte. */
export const GROUP = {
  global: 0,
  delay: 1,
  hall: 2,
  plate: 3,
  canyon: 4,
  eq: 5,
  knobs: 6,
  midi: 7,
  rmx: 8,
  flange: 9,
  massive: 10,
  bloom: 11,
  abyss: 12,
} as const;
/** PARAM's control byte: the factory control. */
export const CONTROL = { none: 0, sw1: 1, sw2: 2, sw3: 3, fs1: 4, fs2: 5 } as const;
/** The Identity Reply's board byte (daisy/src/board.h kBoardId). */
export const BOARD = { hothouse: 1, burningBungalow: 2, terrarium: 3, funbox: 4 } as const;
/** The boards whose firmware reads an expression pedal jack and a MIDI IN (board.h kHasPedal, kHasMidiIn). */
export const PEDAL_BOARDS: readonly number[] = [BOARD.burningBungalow, BOARD.funbox];
/** The pedal reads an expression pedal jack and a MIDI IN; false while its board is unknown. */
export const hasPedalJack = (board: number | null): boolean => board !== null && PEDAL_BOARDS.includes(board);
/** GuitarML FunBox v1-v3 (experimental: never run on the hardware); false while its board is unknown. */
export const isFunBox = (board: number | null): boolean => board === BOARD.funbox;
/** The pedal has four on/on switches and one output jack (no OUT R); false while its board is unknown. */
export const isTerrarium = (board: number | null): boolean => board === BOARD.terrarium;
const BOARD_NAME: Readonly<Record<number, string>> = {
  [BOARD.hothouse]: "HotHouse",
  [BOARD.burningBungalow]: "BurningBungalow",
  [BOARD.terrarium]: "Terrarium",
  [BOARD.funbox]: "FunBox",
};
export const boardName = (b: number): string => BOARD_NAME[b] ?? `board ${b}`;

/** PARAM's taper byte (params.h Taper). */
export const TAPER = { linear: 0, log: 1, enum: 2, audio: 3 } as const;
export type Taper = (typeof TAPER)[keyof typeof TAPER];

/** One table entry of the pedal (a PARAM message; params.h ParamDef). */
export interface ParamInfo {
  id: number;
  taper: Taper;
  /** The factory control: 0 none, 1-3 SW1-SW3, 4 FS1, 5 FS2. */
  control: number;
  group: number;
  /** The factory default's code. */
  defCode: number;
  name: string;
  unit: string;
  min: number;
  max: number;
}

/** One frame to the pedal: header, command, payload (link.h). */
export const frame = (cmd: number, ...payload: number[]): number[] => [...LINK_HEADER, cmd, ...payload, 0xf7];
/** An id, a count or a code as two 7-bit bytes, hi = v >> 7, lo = v & 0x7F. */
export const u14 = (v: number): number[] => [(v >> 7) & 0x7f, v & 0x7f];
/** The two 7-bit bytes at p[i] as one value (link.h GetU14). */
export const u14At = (p: ArrayLike<number>, i: number): number => (p[i]! << 7) | p[i + 1]!;

export const hello = (): number[] => frame(CMD.hello);
/** The universal Identity Request (any device); the pedal answers with its Identity Reply. */
export const identityRequest = (): number[] => [0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7];
/** SET: `code` is clamped to 0..16383 and rounded. */
export const set = (id: number, code: number): number[] =>
  frame(CMD.set, ...u14(id), ...u14(Math.min(Math.max(Math.round(code), 0), CODE_MAX)));
export const dump = (): number[] => frame(CMD.dump);
export const watch = (on: boolean): number[] => frame(CMD.watch, on ? 1 : 0);
const idsMsg = (cmd: number, ids: readonly number[]): number[] => frame(cmd, ...ids.flatMap((id) => u14(id)));
export const save = (ids: readonly number[]): number[] => idsMsg(CMD.save, ids);
export const clear = (ids: readonly number[]): number[] => idsMsg(CMD.clear, ids);
export const savedQuery = (): number[] => frame(CMD.savedQuery);
/** The preset parameter (params.h kPreset): 1-10 a slot, 0 none. */
export const PRESET_PARAM = "preset";
/** The pedal's preset slots, numbered 1..PRESETS. */
export const PRESETS = 10;
export const PRESET_SLOTS: readonly number[] = Array.from({ length: PRESETS }, (_, i) => i + 1);
/** PRESET's status byte. */
export const PRESET_STATUS = { empty: 0, stored: 1, older: 2, unreadable: 3 } as const;
/** A name as UTF-8, two 7-bit bytes per byte. */
export const nameBytes = (name: string): number[] => [...new TextEncoder().encode(name)].flatMap((b) => u14(b));
export const presetsQuery = (): number[] => frame(CMD.presetsQuery);
export const presetSave = (slot: number, name: string): number[] => frame(CMD.presetSave, slot, ...nameBytes(name));
export const presetName = (slot: number, name: string): number[] => frame(CMD.presetName, slot, ...nameBytes(name));
export const presetClear = (slot: number): number[] => frame(CMD.presetClear, slot);
export const presetGet = (slot: number): number[] => frame(CMD.presetGet, slot);
/** PRESET WRITE: a PRESET DATA body (format, name, entries) into the slot; the frame a preset file holds. */
export const presetWrite = (slot: number, body: Uint8Array): number[] => frame(CMD.presetWrite, slot, ...body);
/**
 * The DFU frames, link versions 01 and 02 (link.h; usb_log.py --dfu): each firmware restarts into its bootloader on
 * one.
 */
export const dfuRequests = (): number[][] => [[0xf0, 0x7d, 0x62, 0x01, 0x06, 0xf7], frame(CMD.dfu)];

export type DeviceMessage =
  | { kind: "log"; text: string }
  | { kind: "value"; id: number; code: number }
  | { kind: "param"; info: ParamInfo; code: number }
  | { kind: "dumpEnd"; count: number }
  | { kind: "saved"; id: number; has: boolean; code: number }
  | { kind: "store"; status: number }
  | { kind: "savedEnd"; count: number }
  | { kind: "identity"; board: number; build: string }
  | { kind: "preset"; slot: number; status: number; version: number; name: string }
  | { kind: "presetsEnd"; count: number }
  /** body: the preset's format, name and entries (link.h), empty unless status is stored or older. */
  | { kind: "presetData"; slot: number; status: number; body: Uint8Array };
/** A PRESET DATA answer (presetGet). */
export type PresetData = Extract<DeviceMessage, { kind: "presetData" }>;

const ascii = (b: Uint8Array): string => String.fromCharCode(...b);

/**
 * A complete F0…F7 message from the pedal (the Identity Reply is `identity`), or null for another device's frame, a
 * wrong length or an unknown message.
 */
export function parseMessage(m: Uint8Array): DeviceMessage | null {
  if (m.length < 6 || m[0] !== 0xf0 || m[m.length - 1] !== 0xf7) return null;
  if (
    m.length >= 16 &&
    m[1] === 0x7e &&
    m[3] === 0x06 &&
    m[4] === 0x02 &&
    m[5] === LINK_HEADER[1] &&
    m[6] === LINK_HEADER[2]
  )
    return { kind: "identity", board: m[8]!, build: ascii(m.subarray(14, m.length - 1)) };
  if (m[1] !== LINK_HEADER[1] || m[2] !== LINK_HEADER[2] || m[3] !== LINK_HEADER[3]) return null;
  const p = m.subarray(5, m.length - 1);
  switch (m[4]) {
    case MSG.log:
      return { kind: "log", text: ascii(p) };
    case MSG.value:
      return p.length === 4 ? { kind: "value", id: u14At(p, 0), code: u14At(p, 2) } : null;
    case MSG.param: {
      if (p.length < 11 || p[2]! > TAPER.audio || p[3]! > CONTROL.fs2 || p[5]! > GROUP.abyss) return null;
      const parts = ascii(p.subarray(10)).split("|");
      if (parts.length < 4) return null;
      const min = Number(parts[parts.length - 2]);
      const max = Number(parts[parts.length - 1]);
      if (!Number.isFinite(min) || !Number.isFinite(max)) return null;
      const info: ParamInfo = {
        id: u14At(p, 0),
        taper: p[2]! as Taper,
        control: p[3]!,
        // p[4]: the CC number (unused here)
        group: p[5]!,
        defCode: u14At(p, 6),
        name: parts[0]!,
        unit: parts.slice(1, -2).join("|"),
        min,
        max,
      };
      return { kind: "param", info, code: u14At(p, 8) };
    }
    case MSG.dumpEnd:
      return p.length === 2 ? { kind: "dumpEnd", count: u14At(p, 0) } : null;
    case MSG.saved:
      return p.length === 5 && p[2]! <= 1
        ? { kind: "saved", id: u14At(p, 0), has: p[2] === 1, code: u14At(p, 3) }
        : null;
    case MSG.store:
      return p.length === 1 ? { kind: "store", status: p[0]! } : null;
    case MSG.savedEnd:
      return p.length === 2 ? { kind: "savedEnd", count: u14At(p, 0) } : null;
    case MSG.preset: {
      if (p.length < 4 || (p.length - 4) % 2 !== 0 || p[1]! > PRESET_STATUS.unreadable) return null;
      const pairs = Array.from({ length: (p.length - 4) / 2 }, (_, i) => u14At(p, 4 + 2 * i));
      if (pairs.some((v) => v > 0xff)) return null;
      const bytes = Uint8Array.from(pairs);
      return {
        kind: "preset",
        slot: p[0]!,
        status: p[1]!,
        version: u14At(p, 2),
        name: new TextDecoder().decode(bytes),
      };
    }
    case MSG.presetsEnd:
      return p.length === 2 ? { kind: "presetsEnd", count: u14At(p, 0) } : null;
    case MSG.presetData: {
      if (p.length < 2 || p[1]! > PRESET_STATUS.unreadable) return null;
      const body = p.slice(2);
      const full = p[1] === PRESET_STATUS.stored || p[1] === PRESET_STATUS.older;
      return (full ? body.length >= 3 : body.length === 0)
        ? { kind: "presetData", slot: p[0]!, status: p[1]!, body }
        : null;
    }
    default:
      return null;
  }
}

/** The pedal's CPU load and dropouts from a status LOG line; load in per mille of the block period. */
export interface PedalLoad {
  avg: number;
  max: number;
  underruns: number;
}

const STATUS = /^load avg (\d+) max (\d+) permille underruns (\d+) /;

/** The load fields of a status LOG line, or null for any other log line. */
export function parseLoad(text: string): PedalLoad | null {
  const m = STATUS.exec(text);
  return m ? { avg: +m[1]!, max: +m[2]!, underruns: +m[3]! } : null;
}

/** True when the dropout total grew since `prev`; prev null = the first line seen. */
export const droppedSince = (prev: PedalLoad | null, next: PedalLoad): boolean =>
  prev !== null && next.underruns > prev.underruns;

/** The boot line, also the HELLO answer. A reboot clears the pedal's WATCH; the editor re-syncs on either. */
export const isBootLine = (text: string): boolean => /^bad_tape /.test(text);

const STORE_TEXT: Record<number, string> = {
  [STORE.ok]: "OK",
  [STORE.failed]: "FLASH WRITE FAILED",
  [STORE.badRequest]: "BAD REQUEST",
};
export const storeText = (status: number): string => STORE_TEXT[status] ?? `ERROR ${status}`;
