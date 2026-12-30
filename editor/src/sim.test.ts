import { expect, test, vi } from "bun:test";
import { PedalLink } from "./link";
import {
  BOARD,
  clear,
  type DeviceMessage,
  dump,
  hello,
  identityRequest,
  PRESET_STATUS,
  type PresetData,
  parseMessage,
  presetClear,
  presetGet,
  presetName,
  presetSave,
  presetsQuery,
  presetWrite,
  save,
  savedQuery,
  set,
  watch,
} from "./protocol";
import { parseParamTable, SimPedal, simBoard, simMidiAccess } from "./sim";
import { docParams, MIDI_DOC } from "./testing/midiDoc";
import { enumCode, toCode } from "./values";

/** A simulated pedal and, for a frame or a tick, what it sends. */
function rig(board: number = BOARD.hothouse) {
  const out: DeviceMessage[] = [];
  const pedal = new SimPedal(board, (f) => {
    const m = parseMessage(Uint8Array.from(f));
    if (m) out.push(m);
  });
  const drain = (): DeviceMessage[] => out.splice(0);
  const ask = (frame: number[]): DeviceMessage[] => {
    drain();
    pedal.receive(frame);
    return drain();
  };
  const tick = (now: number): DeviceMessage[] => {
    drain();
    pedal.tick(now);
    return drain();
  };
  const id = (name: string): number => pedal.params.find((p) => p.name === name)!.id;
  const setValue = (name: string, v: number): void => {
    ask(set(id(name), toCode(pedal.params[id(name)]!, v)));
  };
  return { pedal, ask, tick, id, setValue };
}

const presetData = (m: DeviceMessage | undefined): PresetData => {
  if (m?.kind !== "presetData") throw new Error("no PRESET DATA");
  return m;
};

test("DUMP sends docs/MIDI.md's table, every id once, then the count", () => {
  const { ask } = rig();
  const msgs = ask(dump());
  const doc = docParams();
  const params = msgs.filter((m) => m.kind === "param");
  expect(params.map((m) => m.info.id)).toEqual(Array.from({ length: doc.size }, (_, i) => i));
  for (const m of params) {
    const row = doc.get(m.info.name)!;
    expect([m.info.min, m.info.max]).toEqual([row.min, row.max]);
  }
  expect(msgs.at(-1)).toEqual({ kind: "dumpEnd", count: doc.size });
});

test("SET answers an enum's canonical code and keeps its option", () => {
  const { pedal, ask, id } = rig();
  const algo = ask(dump())
    .filter((m) => m.kind === "param")
    .find((m) => m.info.name === "reverb_algo")!.info;
  // A code a little under canyon's still rounds to canyon.
  expect(ask(set(id("reverb_algo"), enumCode(algo, 2) - 30))).toEqual([
    { kind: "value", id: id("reverb_algo"), code: enumCode(algo, 2) },
  ]);
  expect(pedal.value("reverb_algo")).toBe(2);
});

test("the status line names the running reverb, its position's pick", () => {
  const { tick, setValue } = rig();
  const algo = (now: number): string | undefined => {
    const log = tick(now).find((m) => m.kind === "log");
    return log?.kind === "log" ? /\balgo (\w+)/.exec(log.text)?.[1] : undefined;
  };
  setValue("reverb_algo", 1);
  expect(algo(1000)).toBe("hall");
  setValue("reverb_mid", 0);
  expect(algo(2000)).toBe("rmx");
  setValue("reverb_mid", 2);
  expect(algo(3000)).toBe("massive");
  setValue("reverb_algo", 2);
  expect(algo(4000)).toBe("canyon");
  setValue("reverb_up", 1);
  expect(algo(5000)).toBe("flange");
  setValue("reverb_up", 5);
  expect(algo(6000)).toBe("massive");
  setValue("reverb_algo", 0);
  expect(algo(7000)).toBe("plate");
  setValue("reverb_down", 4);
  expect(algo(8000)).toBe("canyon");
});

test("a preset recall streams each changed parameter through WATCH once, preset_glide never", () => {
  const { pedal, ask, tick, id, setValue } = rig();
  setValue("delay_mix", 80);
  setValue("preset_glide", 400);
  ask(presetSave(3, "loud"));
  setValue("delay_mix", 10);
  setValue("preset_glide", 100);
  setValue("preset", 0);
  ask(watch(true));
  expect(tick(1)).toEqual([]);
  setValue("preset", 3);
  expect(pedal.value("delay_mix")).toBeCloseTo(80, 1); // a 14-bit code's resolution
  expect(pedal.value("preset_glide")).toBeCloseTo(100, 0); // global: a preset leaves it
  const streamed = tick(2).filter((m) => m.kind === "value");
  expect(streamed.map((m) => m.id)).toContain(id("delay_mix"));
  expect(streamed.map((m) => m.id)).not.toContain(id("preset_glide"));
  expect(tick(3).filter((m) => m.kind === "value")).toEqual([]);
});

test("SAVE, SAVED? and CLEAR keep the power-up values; bypass is refused", () => {
  const { ask, id, setValue } = rig();
  const mix = id("delay_mix");
  setValue("delay_mix", 80);
  const saved = ask(save([mix]));
  expect(saved.at(-1)).toEqual({ kind: "store", status: 0 });
  const query = ask(savedQuery());
  const entry = query.find((m) => m.kind === "saved" && m.id === mix);
  expect(entry).toMatchObject({ has: true });
  const end = query.at(-1);
  expect(end?.kind).toBe("savedEnd");
  expect(end).toEqual({ kind: "savedEnd", count: query.filter((m) => m.kind === "saved").length });
  expect(query.some((m) => m.kind === "saved" && m.id === id("bypass"))).toBe(false);
  ask(clear([mix]));
  expect(ask(savedQuery()).find((m) => m.kind === "saved" && m.id === mix)).toMatchObject({ has: false });
  expect(ask(save([id("bypass")]))).toEqual([expect.objectContaining({ kind: "log" }), { kind: "store", status: 2 }]);
  expect(ask(save([]))).toContainEqual({ kind: "store", status: 2 });
});

test("presets: save, list, export, import to another slot, rename, clear", () => {
  const { pedal, ask, setValue } = rig();
  setValue("delay_time", 700);
  const saved = ask(presetSave(3, "A☃")).filter((m) => m.kind !== "log");
  expect(saved).toEqual([
    { kind: "preset", slot: 3, status: PRESET_STATUS.stored, version: 1, name: "A☃" },
    { kind: "store", status: 0 },
  ]);
  expect(pedal.value("preset")).toBe(3); // a save selects the slot
  const list = ask(presetsQuery());
  expect(list.filter((m) => m.kind === "preset" && m.status === PRESET_STATUS.stored).length).toBe(1);
  expect(list.at(-1)).toEqual({ kind: "presetsEnd", count: 10 });

  const data = presetData(ask(presetGet(3))[0]);
  expect(data.status).toBe(PRESET_STATUS.stored);
  const moved = ask(presetWrite(7, data.body));
  expect(moved[0]).toMatchObject({ kind: "preset", slot: 7, name: "A☃" });
  expect(presetData(ask(presetGet(7))[0]).body).toEqual(data.body);

  expect(ask(presetName(7, "B"))[0]).toMatchObject({ kind: "preset", slot: 7, name: "B" });
  expect(ask(presetClear(7))[0]).toMatchObject({ kind: "preset", slot: 7, status: PRESET_STATUS.empty });
  expect(presetData(ask(presetGet(7))[0])).toMatchObject({ status: PRESET_STATUS.empty });
});

test("a bad preset request answers STORE 2: name on an empty slot, a control character, a slot out of range", () => {
  const { ask } = rig();
  const status = (frame: number[]): unknown => ask(frame).at(-1);
  expect(status(presetName(4, "x"))).toEqual({ kind: "store", status: 2 });
  expect(status(presetSave(4, "a\u0007b"))).toEqual({ kind: "store", status: 2 });
  expect(status(presetSave(11, "x"))).toEqual({ kind: "store", status: 2 });
  expect(status(presetSave(0, "x"))).toEqual({ kind: "store", status: 2 });
  expect(status(presetWrite(2, Uint8Array.from([0, 2, 0])))).toEqual({ kind: "store", status: 2 }); // format 2: too new
});

test("the Identity Reply names the simulated board", () => {
  for (const board of Object.values(BOARD))
    expect(rig(board).ask(identityRequest())).toEqual([{ kind: "identity", board, build: "sim" }]);
});

test("HELLO answers a boot line", () => {
  const [m] = rig(BOARD.terrarium).ask(hello());
  expect(m).toMatchObject({ kind: "log" });
  expect(m?.kind === "log" && m.text).toMatch(/^bad_tape terrarium /);
});

test("simBoard reads ?sim", () => {
  expect(simBoard("")).toBeNull();
  expect(simBoard("?other=1")).toBeNull();
  expect(simBoard("?sim")).toBe(BOARD.hothouse);
  expect(simBoard("?sim=2")).toBe(BOARD.burningBungalow);
  expect(simBoard("?sim=Terrarium")).toBe(BOARD.terrarium);
  expect(simBoard("?sim=4")).toBe(BOARD.funbox);
  expect(simBoard("?sim=funbox")).toBe(BOARD.funbox);
  expect(simBoard("?sim=nonsense")).toBe(BOARD.hothouse);
});

test("PedalLink links to the simulated access and gets a DUMP answered", async () => {
  const sim = simMidiAccess(BOARD.hothouse);
  const link = new PedalLink(async () => sim.access);
  const { promise, resolve } = Promise.withResolvers<DeviceMessage>();
  link.onMessage((m) => m.kind === "dumpEnd" && resolve(m));
  await link.start();
  link.send(dump());
  const end = await promise;
  link.stop();
  sim.stop();
  expect(link.linked).toBe(true);
  expect(end).toEqual({ kind: "dumpEnd", count: docParams().size });
});

test("the parameter table has every id from 0, and a gap is refused", () => {
  expect(parseParamTable(MIDI_DOC).length).toBe(docParams().size);
  const gap = MIDI_DOC.split("\n")
    .filter((line) => !line.startsWith("|5|"))
    .join("\n");
  expect(() => parseParamTable(gap)).toThrow("docs/MIDI.md: no parameter table");
});

test("a GET with a one-byte id is a bad param message", () => {
  const { ask } = rig();
  expect(ask([0xf0, 0x7d, 0x62, 0x02, 0x02, 0x05, 0xf7])).toEqual([
    { kind: "log", text: "link: bad param message 02" },
  ]);
});

test("a send after stop() starts no timer", () => {
  vi.useFakeTimers();
  try {
    const { access, stop } = simMidiAccess(BOARD.hothouse);
    stop();
    (access.outputs.get("sim-out") as MIDIOutput).send(hello());
    expect(vi.getTimerCount()).toBe(0);
  } finally {
    vi.useRealTimers();
  }
});
