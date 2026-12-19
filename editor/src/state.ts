// The editor's view of the pedal: what its messages and the user's edits leave behind (usePedal's reducer).
import { type Controls, controlMark, controlsOf } from "./controls";
import { type LinkSnapshot, NO_LINK } from "./link";
import { type DeviceMessage, droppedSince, GROUP, type ParamInfo, type PedalLoad, parseLoad } from "./protocol";
import { type AlgoPicks, picksOf } from "./reverbs";
import { fromCode, type ParamTable, paramNamed } from "./values";

const LOG_LINES = 1000;
/**
 * A local edit this young wins over the pedal's value: VALUE echoes of older throttled SETs must not snap a drag
 * back.
 */
const LOCAL_HOLD_MS = 250;
/** A pedal value within this many codes of the editor's write still counts as the editor's (rounding, knob jitter). */
const OVERRIDE_SLACK = 16;

export interface LogLine {
  t: number;
  text: string;
}

export interface SavedEntry {
  has: boolean;
  code: number;
}

export interface PresetEntry {
  status: number;
  version: number;
  name: string;
}

export interface State {
  link: LinkSnapshot;
  /** The pedal's parameter table, as the DUMP delivered it. */
  params: ParamTable;
  /** The DUMP is complete (every parameter has arrived). */
  dumped: boolean;
  /** Current code per id. */
  current: ReadonlyMap<number, number>;
  /** The saved power-up values per saveable id. */
  saved: ReadonlyMap<number, SavedEntry>;
  /** The SAVED? answer is complete. */
  savedDone: boolean;
  /** The user's own edits, until they are LOCAL_HOLD_MS old. */
  local: ReadonlyMap<number, { code: number; t: number }>;
  /**
   * Parameters a control (knob primary, pedal, switch) owns that the editor wrote and the pedal still holds: id → the
   * code written.
   */
  overrides: ReadonlyMap<number, number>;
  /** The Identity Reply's board byte (protocol.ts BOARD); null until it arrives. */
  board: number | null;
  /** The Identity Reply's build id; null until it arrives. */
  build: string | null;
  load: PedalLoad | null;
  /** A dropout total grew at the last status line. */
  xrun: boolean;
  log: LogLine[];
  /** The PRESET answers per slot 1-10. */
  presets: ReadonlyMap<number, PresetEntry>;
  /** The PRESETS? answer is complete. */
  presetsDone: boolean;
}

export type Action =
  | { type: "link"; snap: LinkSnapshot }
  | { type: "msg"; msg: DeviceMessage; now: number }
  | { type: "local"; id: number; code: number; now: number }
  | { type: "tick"; now: number };

export const initial: State = {
  link: NO_LINK,
  params: [],
  dumped: false,
  current: new Map(),
  saved: new Map(),
  savedDone: false,
  local: new Map(),
  overrides: new Map(),
  board: null,
  build: null,
  load: null,
  xrun: false,
  log: [],
  presets: new Map(),
  presetsDone: false,
};

/**
 * The overrides once the pedal reports `code` for id: the mark goes when the pedal's value leaves the editor's write
 * (a knob took over, a switch moved, another MIDI source), but not for echoes of the editor's own throttled SETs.
 */
function released(s: State, id: number, code: number, now: number): ReadonlyMap<number, number> {
  const written = s.overrides.get(id);
  if (written === undefined) return s.overrides;
  const l = s.local.get(id);
  if (l && now - l.t < LOCAL_HOLD_MS) return s.overrides;
  if (Math.abs(code - written) <= OVERRIDE_SLACK) return s.overrides;
  const overrides = new Map(s.overrides);
  overrides.delete(id);
  return overrides;
}

/** What the controls drive in s at now (shownCode). */
const controlsAt = (s: State, now: number): Controls => controlsOf(s.params, (id) => shownCode(s, id, now), s.board);

/** overrides limited to the parameters a control (knob primary, pedal, switch) owns in c. */
function owned(c: Controls, overrides: ReadonlyMap<number, number>): Map<number, number> {
  return new Map([...overrides].filter(([id]) => controlMark(c, id) !== undefined));
}

function applyMessage(s: State, m: DeviceMessage, now: number): State {
  switch (m.kind) {
    case "param": {
      const params = s.params.slice();
      params[m.info.id] = m.info;
      // The first PARAM starts a dump: the table is not complete until its DUMP END.
      const dumped = m.info.id === 0 ? false : s.dumped;
      return {
        ...s,
        params,
        dumped,
        current: new Map(s.current).set(m.info.id, m.code),
        overrides: released(s, m.info.id, m.code, now),
      };
    }
    case "dumpEnd": {
      // Ids are dense 0..count-1 (host_session.cpp DUMP): anything past them is left over from a newer firmware.
      const params = s.params.slice(0, m.count);
      return {
        ...s,
        params,
        current: new Map([...s.current].filter(([id]) => id < m.count)),
        saved: new Map([...s.saved].filter(([id]) => id < m.count)),
        dumped: m.count === params.filter((p) => p !== undefined).length,
      };
    }
    case "value": {
      const next = { ...s, current: new Map(s.current).set(m.id, m.code), overrides: released(s, m.id, m.code, now) };
      // An assignment changed: drop the marks of the parameters no control owns any more.
      return s.params[m.id]?.group === GROUP.knobs
        ? { ...next, overrides: owned(controlsAt(next, now), next.overrides) }
        : next;
    }
    case "saved":
      return { ...s, saved: new Map(s.saved).set(m.id, { has: m.has, code: m.code }) };
    case "savedEnd":
      return { ...s, savedDone: true };
    case "store":
      return s; // usePedal awaits it
    case "log": {
      const log = [...s.log, { t: now, text: m.text }].slice(-LOG_LINES);
      const load = parseLoad(m.text);
      return load ? { ...s, log, load, xrun: droppedSince(s.load, load) } : { ...s, log };
    }
    case "identity":
      return { ...s, board: m.board, build: m.build };
    case "preset":
      return {
        ...s,
        presets: new Map(s.presets).set(m.slot, { status: m.status, version: m.version, name: m.name }),
      };
    case "presetsEnd":
      return { ...s, presetsDone: true };
    case "presetData":
      return s; // usePedal's presetData awaits it
  }
}

export function reducer(s: State, a: Action): State {
  switch (a.type) {
    case "link":
      // Offline the page keeps its last values, greyed; a new link starts with a fresh DUMP and SAVED?.
      return a.snap.linked
        ? { ...s, link: a.snap }
        : {
            ...s,
            link: a.snap,
            dumped: false,
            savedDone: false,
            local: new Map(),
            overrides: new Map(),
            board: null,
            build: null,
            presets: new Map(),
            presetsDone: false,
          };
    case "msg":
      return applyMessage(s, a.msg, a.now);
    case "local": {
      const next = { ...s, local: new Map(s.local).set(a.id, { code: a.code, t: a.now }) };
      // The mapping after the write: a write to an assignment moves the marks with it.
      const c = controlsAt(next, a.now);
      const overrides = owned(c, s.overrides);
      if (controlMark(c, a.id) !== undefined) overrides.set(a.id, a.code);
      return { ...next, overrides };
    }
    case "tick": {
      if (![...s.local.values()].some((l) => a.now - l.t >= LOCAL_HOLD_MS)) return s;
      const local = new Map([...s.local].filter(([, l]) => a.now - l.t < LOCAL_HOLD_MS));
      return { ...s, local };
    }
  }
}

/** The code to show for id: a young local edit, else the pedal's current value. */
export function shownCode(s: State, id: number, now: number): number | undefined {
  const l = s.local.get(id);
  return l && now - l.t < LOCAL_HOLD_MS ? l.code : s.current.get(id);
}

/** The code the pedal powers up with: the saved value, else the factory default. */
export function effectiveSaved(s: State, id: number): number {
  const e = s.saved.get(id);
  return e?.has ? e.code : (s.params[id]?.defCode ?? 0);
}

/** The current value differs from the power-up value. */
export function isEdited(s: State, id: number): boolean {
  const cur = s.current.get(id);
  return cur !== undefined && cur !== effectiveSaved(s, id);
}

/** The editor set this knob, pedal or switch parameter and the pedal still holds the editor's value. */
export const isOverridden = (s: State, id: number): boolean => s.overrides.has(id);

interface ShownParam {
  info: ParamInfo;
  code: number;
}

/** The parameter by name with its shown code (see shownCode); undefined until the DUMP delivers it. */
export function shownParam(s: State, name: string, now: number): ShownParam | undefined {
  const info = paramNamed(s.params, name);
  const code = info && shownCode(s, info.id, now);
  return info && code !== undefined ? { info, code } : undefined;
}

/** The parameter's value as shown (see shownCode) in its own unit. */
export function shownValue(s: State, name: string, now: number): number | undefined {
  const p = shownParam(s, name, now);
  return p && fromCode(p.info, p.code);
}

/** The reverb_algo position shown (0 down, 1 middle, 2 up: reverbs.ts positionAlgos names their algorithms); undefined
 * until the DUMP delivers it. */
export function shownAlgo(s: State, now: number): number | undefined {
  const v = shownValue(s, "reverb_algo", now);
  return v === undefined ? undefined : Math.round(v);
}

/** The values shown of reverb_down, reverb_mid and reverb_up, the algorithms the reverb_algo positions run (their
 * units name them); each undefined until the DUMP delivers it, and on older firmware, which lacks the parameter. */
export function shownPicks(s: State, now: number): AlgoPicks {
  return picksOf((name) => shownValue(s, name, now));
}
