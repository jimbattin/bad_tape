// A simulated pedal for the editor (?sim): the pedal's side of the USB MIDI link (daisy/src/link.h) in the page, behind
// a fake Web MIDI access. Values, saved values and presets live in memory and start fresh on every load. Left out:
// knobs, switches and footswitches, Program Change, MIDI clock, preset glide, the DSP, the Space macros' link writes
// (params.h LinkValue), WATCH's 8-code deadband, and the STORE 1 / older-format / unreadable statuses.
import MIDI_DOC from "../../docs/MIDI.md" with { type: "text" };
import { decodePresetBody, decodePresetName, encodePresetBody, PRESET_FORMAT, type PresetContent } from "./presetBody";
import {
  BOARD,
  boardName,
  CMD,
  CONTROL,
  frame,
  GROUP,
  LINK_HEADER,
  MSG,
  nameBytes,
  type ParamInfo,
  PRESET_PARAM,
  PRESET_STATUS,
  PRESETS,
  STORE,
  TAPER,
  u14,
  u14At,
} from "./protocol";
import { picksOf, runningAlgo } from "./reverbs";
import { clamp, enumLabels, fromCode, isSaveable, toCode } from "./values";

/** The longest LOG line (link.h kMaxLog). */
const MAX_LOG = 120;
/** The firmware's WATCH checks every 20 ms. */
const WATCH_MS = 20;
const STATUS_MS = 1000;

const CONTROLS: ReadonlyMap<string, number> = new Map([
  ["", CONTROL.none],
  ["SW1", CONTROL.sw1],
  ["SW2", CONTROL.sw2],
  ["SW3", CONTROL.sw3],
  ["FS1", CONTROL.fs1],
  ["FS2", CONTROL.fs2],
]);
/** A table row: the PARAM message's fields, and the row's default as a value. */
interface SimParam extends ParamInfo {
  cc: number;
  def: number;
}

/** The parameter table of docs/MIDI.md's text: |Id|Name|Unit|Min|Max|Default|Taper|Factory control|CC|Smoothing|Group|. */
export function parseParamTable(doc: string): SimParam[] {
  const byId = new Map<number, SimParam>();
  for (const line of doc.split("\n")) {
    const c = line.split("|");
    if (c.length !== 13 || !/^\d+$/.test(c[1]!)) continue;
    const control = CONTROLS.get(c[8]!);
    if (!Object.hasOwn(TAPER, c[7]!) || control === undefined || !Object.hasOwn(GROUP, c[11]!))
      throw new Error(`bad row: ${line}`);
    const p: SimParam = {
      id: Number(c[1]),
      name: c[2]!.replaceAll("`", ""),
      // The firmware sends printable ASCII only (link.h Printable).
      unit: c[3]!.replace(/[^\x20-\x7e]/g, "?"),
      min: Number(c[4]),
      max: Number(c[5]),
      def: Number(c[6]),
      taper: TAPER[c[7] as keyof typeof TAPER],
      control,
      cc: Number(c[9]) || 0,
      group: GROUP[c[11] as keyof typeof GROUP],
      defCode: 0,
    };
    p.defCode = toCode(p, p.def);
    byId.set(p.id, p);
  }
  const rows = Array.from({ length: byId.size }, (_, i) => byId.get(i));
  if (rows.length === 0 || rows.some((r) => r === undefined)) throw new Error("docs/MIDI.md: no parameter table");
  return rows as SimParam[];
}

const ascii = (s: string): number[] => [...s].map((ch) => (ch >= " " && ch <= "~" ? ch.charCodeAt(0) : 0x3f));
const hex = (n: number): string => n.toString(16).toUpperCase().padStart(2, "0");

interface Preset {
  name: string;
  /** The stored value of each preset parameter; one without an entry recalls its default. */
  values: Map<number, number>;
}

/**
 * The pedal's end of the link. `receive` takes one frame from the host and answers through `send`, as the firmware
 * does; `tick` runs the WATCH stream and the once-a-second status line.
 */
export class SimPedal {
  readonly params: readonly SimParam[];
  private readonly values: number[];
  private readonly saved = new Map<number, number>();
  private readonly presets: (Preset | undefined)[] = Array.from({ length: PRESETS + 1 }, () => undefined);
  private watchOn = false;
  private readonly sentCodes = new Map<number, number>();
  private lastStatus = 0;
  private readonly presetId: number;
  private readonly glideId: number;

  constructor(
    readonly board: number,
    private readonly send: (frame: number[]) => void,
    params: readonly SimParam[] = parseParamTable(MIDI_DOC),
  ) {
    this.params = params;
    this.values = params.map((p) => p.def);
    this.presetId = this.idOf(PRESET_PARAM);
    this.glideId = this.idOf("preset_glide");
  }

  private idOf(name: string): number {
    const p = this.params.find((q) => q.name === name);
    if (!p) throw new Error(`docs/MIDI.md has no parameter ${name}`);
    return p.id;
  }

  value(name: string): number {
    return this.values[this.idOf(name)]!;
  }

  /** params.h IsSaveable (this table has the switch assignments). */
  private saveable(id: number): boolean {
    const p = this.params[id];
    return p !== undefined && isSaveable(p, true);
  }
  /** A preset holds every saveable parameter but preset_glide. */
  private presetParam(id: number): boolean {
    return this.saveable(id) && id !== this.glideId;
  }

  private code(id: number): number {
    return toCode(this.params[id]!, this.values[id]!);
  }
  private setCode(id: number, code: number): void {
    this.values[id] = fromCode(this.params[id]!, code);
  }
  private sendValue(id: number): void {
    const code = this.code(id);
    this.sentCodes.set(id, code);
    this.send(frame(MSG.value, ...u14(id), ...u14(code)));
  }
  private log(text: string): void {
    this.send(frame(MSG.log, ...ascii(text.slice(0, MAX_LOG))));
  }
  private store(status: number): void {
    this.send(frame(MSG.store, status));
  }

  /** One complete frame from the host (F0 … F7). Anything for another device is ignored, as on the pedal. */
  receive(bytes: ArrayLike<number>): void {
    const n = bytes.length;
    if (n < 6 || bytes[0] !== 0xf0 || bytes[n - 1] !== 0xf7) return;
    if (bytes[1] === 0x7e && bytes[3] === 0x06 && bytes[4] === 0x01) {
      this.send([0xf0, 0x7e, 0x7f, 0x06, 0x02, 0x7d, 0x62, 0x00, this.board, 0, 0, 0, 0, 0, ...ascii("sim"), 0xf7]);
      return;
    }
    if (LINK_HEADER.some((b, i) => i > 0 && bytes[i] !== b)) return;
    const cmd = bytes[4]!;
    const p = Array.from({ length: n - 6 }, (_, i) => bytes[5 + i]!);
    switch (cmd) {
      case CMD.hello:
        this.boot();
        break;
      case CMD.get:
        if (p.length === 2 && u14At(p, 0) < this.params.length) this.sendValue(u14At(p, 0));
        else this.bad("param", cmd);
        break;
      case CMD.set:
        this.onSet(p);
        break;
      case CMD.dump:
        this.onDump();
        break;
      case CMD.watch:
        this.onWatch(p);
        break;
      case CMD.save:
      case CMD.clear:
        this.onSaveClear(cmd, p);
        break;
      case CMD.savedQuery:
        this.onSavedQuery();
        break;
      case CMD.presetsQuery:
        for (let slot = 1; slot <= PRESETS; slot++) this.sendPreset(slot);
        this.send(frame(MSG.presetsEnd, ...u14(PRESETS)));
        break;
      case CMD.presetSave:
      case CMD.presetName:
        this.onPresetNameOrSave(cmd, p);
        break;
      case CMD.presetClear:
        this.onPresetClear(p);
        break;
      case CMD.presetGet:
        this.onPresetGet(p);
        break;
      case CMD.presetWrite:
        this.onPresetWrite(p);
        break;
      case CMD.dfu: // a simulated pedal has no bootloader
        this.log("dfu reset (simulated: ignored)");
        break;
      default:
        this.log(`link: unknown command ${hex(cmd)}`);
    }
  }

  /** host_session.cpp's text for a request it refuses. */
  private bad(kind: "param" | "preset" | "save", cmd: number): void {
    this.log(`link: bad ${kind} message ${hex(cmd)}`);
  }

  private boot(): void {
    this.log(`bad_tape ${boardName(this.board).toLowerCase()} sysclk 480 MHz sim`);
  }

  private onSet(p: number[]): void {
    if (p.length !== 4 || u14At(p, 0) >= this.params.length) {
      this.bad("param", CMD.set);
      return;
    }
    const id = u14At(p, 0);
    this.setCode(id, u14At(p, 2));
    if (id === this.presetId) this.selectPreset();
    this.sendValue(id);
  }

  /** `preset` was set: a stored slot is recalled, an empty or no slot only selected. */
  private selectPreset(): void {
    const slot = Math.round(this.values[this.presetId]!);
    const preset = this.presets[slot];
    if (!preset) {
      this.log(slot === 0 ? "preset none" : `preset ${slot} empty, selected`);
      return;
    }
    for (const q of this.params) {
      if (!this.presetParam(q.id)) continue;
      this.values[q.id] = preset.values.get(q.id) ?? q.def;
    }
    this.log(`preset ${slot} recall`);
  }

  private onDump(): void {
    for (const q of this.params) {
      const text = `${q.name}|${q.unit}|${q.min}|${q.max}`;
      this.send(
        frame(
          MSG.param,
          ...u14(q.id),
          q.taper,
          q.control,
          q.cc,
          q.group,
          ...u14(q.defCode),
          ...u14(this.code(q.id)),
          ...ascii(text).slice(0, MAX_LOG - 10),
        ),
      );
    }
    this.send(frame(MSG.dumpEnd, ...u14(this.params.length)));
  }

  private onWatch(p: number[]): void {
    if (p.length !== 1 || p[0]! > 1) {
      this.log("link: bad watch message");
      return;
    }
    this.watchOn = p[0] === 1;
    this.sentCodes.clear();
    if (this.watchOn) for (const q of this.params) this.sentCodes.set(q.id, this.code(q.id));
  }

  private sendSaved(id: number): void {
    const has = this.saved.has(id);
    const p = this.params[id]!;
    this.send(frame(MSG.saved, ...u14(id), has ? 1 : 0, ...u14(has ? toCode(p, this.saved.get(id)!) : p.defCode)));
  }

  private onSaveClear(cmd: number, p: number[]): void {
    const save = cmd === CMD.save;
    const ids = Array.from({ length: p.length / 2 }, (_, i) => u14At(p, 2 * i));
    if (p.length === 0 || p.length % 2 !== 0 || ids.some((id) => !this.saveable(id))) {
      this.bad("save", cmd);
      this.store(STORE.badRequest);
      return;
    }
    for (const id of ids) {
      if (save) this.saved.set(id, this.values[id]!);
      else this.saved.delete(id);
    }
    for (const id of ids) this.sendSaved(id);
    this.store(STORE.ok);
  }

  private onSavedQuery(): void {
    let count = 0;
    for (const q of this.params) {
      if (!this.saveable(q.id)) continue;
      this.sendSaved(q.id);
      count++;
    }
    this.send(frame(MSG.savedEnd, ...u14(count)));
  }

  private sendPreset(slot: number): void {
    const preset = this.presets[slot];
    this.send(
      frame(
        MSG.preset,
        slot,
        preset ? PRESET_STATUS.stored : PRESET_STATUS.empty,
        ...u14(preset ? PRESET_FORMAT : 0),
        ...(preset ? nameBytes(preset.name) : []),
      ),
    );
  }

  /** A slot byte 1..10 at p[0], else a bad request (STORE 2). */
  private slotOf(cmd: number, p: number[]): number | null {
    const slot = p[0] ?? 0;
    if (slot >= 1 && slot <= PRESETS) return slot;
    this.bad("preset", cmd);
    this.store(STORE.badRequest);
    return null;
  }

  /** The value of every preset parameter now. */
  private presetValues(): Map<number, number> {
    const values = new Map<number, number>();
    for (const q of this.params) if (this.presetParam(q.id)) values.set(q.id, this.values[q.id]!);
    return values;
  }

  private onPresetNameOrSave(cmd: number, p: number[]): void {
    const slot = this.slotOf(cmd, p);
    if (slot === null) return;
    const save = cmd === CMD.presetSave;
    let name: string | null;
    try {
      name = decodePresetName(p, 1, p.length - 1);
    } catch {
      name = null;
    }
    const values = save ? this.presetValues() : this.presets[slot]?.values;
    if (name === null || !values) {
      this.bad("preset", cmd);
      this.store(STORE.badRequest);
      return;
    }
    this.presets[slot] = { name, values };
    if (save) {
      this.values[this.presetId] = slot;
      this.log(`preset ${slot} saved`);
    }
    this.sendPreset(slot);
    this.store(STORE.ok);
  }

  private onPresetClear(p: number[]): void {
    const slot = this.slotOf(CMD.presetClear, p);
    if (slot === null) return;
    this.presets[slot] = undefined;
    this.sendPreset(slot);
    this.store(STORE.ok);
  }

  private onPresetGet(p: number[]): void {
    const slot = p.length === 1 && p[0]! >= 1 && p[0]! <= PRESETS ? p[0]! : null;
    if (slot === null) {
      this.bad("preset", CMD.presetGet);
      return;
    }
    const preset = this.presets[slot];
    this.send(
      frame(
        MSG.presetData,
        slot,
        preset ? PRESET_STATUS.stored : PRESET_STATUS.empty,
        ...(preset ? encodePresetBody(preset.name, preset.values) : []),
      ),
    );
  }

  private onPresetWrite(p: number[]): void {
    const slot = this.slotOf(CMD.presetWrite, p);
    if (slot === null) return;
    const preset = this.parsePreset(p.slice(1));
    if (!preset) {
      this.bad("preset", CMD.presetWrite);
      this.store(STORE.badRequest);
      return;
    }
    this.presets[slot] = preset;
    this.sendPreset(slot);
    this.store(STORE.ok);
  }

  /**
   * link.h DecodePresetBody: null for a shape the pedal refuses or a format newer than its own; ids it has no preset
   * parameter for are skipped.
   */
  private parsePreset(body: number[]): Preset | null {
    if (u14At(body, 0) > PRESET_FORMAT) return null;
    let decoded: PresetContent;
    try {
      decoded = decodePresetBody(body);
    } catch {
      return null;
    }
    const values = new Map<number, number>();
    for (const [id, v] of decoded.values) {
      if (!this.presetParam(id)) continue;
      const q = this.params[id]!;
      values.set(id, clamp(v, q.min, q.max));
    }
    return { name: decoded.name, values };
  }

  /** The WATCH stream (a VALUE per changed code) and the status line, from a clock in ms. */
  tick(now: number): void {
    if (this.watchOn) {
      for (const q of this.params) if (this.code(q.id) !== this.sentCodes.get(q.id)) this.sendValue(q.id);
    }
    if (now - this.lastStatus >= STATUS_MS) {
      this.lastStatus = now;
      this.status(now);
    }
  }

  private label(name: string, fallback: string): string {
    const p = this.params.find((q) => q.name === name);
    const labels = p ? enumLabels(p) : null;
    return (p && labels?.[Math.round(this.value(name) - p.min)]) || fallback;
  }

  /** The status line, as daisy/README.md "Log lines" has it; the load wobbles so the meter moves. */
  private status(now: number): void {
    const avg = 180 + Math.round(40 * Math.sin(now / 3000));
    const sos = this.label("delay_sos_mode", "off");
    const algo = runningAlgo(
      this.params,
      Math.round(this.value("reverb_algo")),
      picksOf((name) => (this.params.some((q) => q.name === name) ? this.value(name) : undefined)),
    );
    this.log(
      `load avg ${avg} max ${avg + 60} permille underruns 0 bypass ${this.value("bypass") === 1 ? "on" : "off"} ` +
        `delay ${this.label("delay_mode", "fwd")} route ${this.label("routing", "mix")} ` +
        `algo ${algo} in -40 dBFS sos ${sos} ${this.value("delay_sos") === 1 ? "on" : "off"}`,
    );
  }
}

/**
 * The simulated pedal's board from a URL query string (`?sim`, `?sim=2`, `?sim=terrarium`), or null without `sim`.
 * A value that names no board is a HotHouse.
 */
export function simBoard(search: string): number | null {
  const v = new URLSearchParams(search).get("sim");
  if (v === null) return null;
  const byName = Object.values(BOARD).find((b) => boardName(b).toLowerCase() === v.toLowerCase());
  if (byName !== undefined) return byName;
  const board = Number(v);
  return board === BOARD.burningBungalow || board === BOARD.terrarium ? board : BOARD.hothouse;
}

const PORT_NAME = "Daisy Seed (simulated)";

/**
 * A Web MIDI access with one input and one output, both the simulated pedal: what `PedalLink` is given in place of
 * the browser's. The pedal's answers arrive on a microtask, as a port's messages arrive after the send.
 */
export function simMidiAccess(board: number): { access: MIDIAccess; pedal: SimPedal; stop: () => void } {
  const input = { id: "sim-in", name: PORT_NAME, state: "connected", onmidimessage: null } as {
    id: string;
    name: string;
    state: string;
    onmidimessage: ((e: { data: Uint8Array }) => void) | null;
  };
  const pedal = new SimPedal(board, (bytes) => {
    const data = Uint8Array.from(bytes);
    queueMicrotask(() => input.onmidimessage?.({ data }));
  });
  let timer: ReturnType<typeof setInterval> | undefined;
  let stopped = false;
  const output = {
    id: "sim-out",
    name: PORT_NAME,
    state: "connected",
    send: (bytes: ArrayLike<number>) => {
      if (stopped) return;
      timer ??= setInterval(() => pedal.tick(Date.now()), WATCH_MS);
      pedal.receive(bytes);
    },
  };
  const access = {
    inputs: new Map([[input.id, input]]),
    outputs: new Map([[output.id, output]]),
    onstatechange: null,
  } as unknown as MIDIAccess;
  return {
    access,
    pedal,
    stop: () => {
      stopped = true;
      clearInterval(timer);
    },
  };
}
