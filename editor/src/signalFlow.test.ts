import { expect, test } from "bun:test";
import { DELAY_TABS, subIndex, subPages, subUnassigned, TABS } from "./layout";
import type { ParamInfo } from "./protocol";
import { type Flow, type FlowNode, jumpOf, readFlow } from "./signalFlow";
import { parseParamTable } from "./sim";
import { MIDI_DOC } from "./testing/midiDoc";

const NODES: FlowNode[] = ["eq", "color", "delay", "sos", "delayMix", "reverbIn", "reverb", "reverbMix", "outR"];
const BASE: Flow = {
  bypass: false,
  eq: { on: false, post: false },
  delayMode: 2,
  delayType: 1,
  colorAll: true,
  sosMode: 1,
  sosOn: false,
  routing: 1,
  algo: 1,
  picks: {},
  outR: 0,
};

test("every block jumps to a tab, sub-tab and section the layout has", () => {
  for (const delayType of [0, 1, 2] as const) {
    for (const algo of [0, 1, 2] as const) {
      for (const node of NODES) {
        const j = jumpOf(node, { ...BASE, delayType, algo }, []);
        const tab = TABS.find((t) => t.id === j.tab);
        expect(tab, `${node} → ${j.tab}`).toBeDefined();
        const page = j.sub === undefined ? tab : tab!.subs?.pages.find((p) => p.id === j.sub);
        expect(page, `${node} → ${j.tab} › ${j.sub}`).toBeDefined();
        if (j.section !== undefined) expect(page!.sections.map((s) => s.title)).toContain(j.section);
      }
    }
  }
});

/** A table holding only reverb_algo with this unit (firmware without reverb_mid: the unit names the algorithms). */
const algoTable = (unit: string): ParamInfo[] => [
  { id: 0, name: "reverb_algo", unit, taper: 2, control: 3, group: 0, defCode: 0, min: 0, max: 2 },
];
/** reverb_algo and a reverb_mid of three algorithms, the RMX its default (an earlier build's table). */
const midTable = (): ParamInfo[] => [
  ...algoTable("0 plate, 1 middle, 2 canyon"),
  {
    id: 1,
    name: "reverb_mid",
    unit: "0 rmx, 1 hall, 2 massive",
    taper: 2,
    control: 0,
    group: 0,
    defCode: 0,
    min: 0,
    max: 2,
  },
];
/** midTable and a reverb_up of two algorithms. */
const upTable = (): ParamInfo[] => [
  ...midTable(),
  {
    id: 2,
    name: "reverb_up",
    unit: "0 canyon, 1 flange",
    taper: 2,
    control: 0,
    group: 0,
    defCode: 0,
    min: 0,
    max: 1,
  },
];

test("the sub-tabs are in their enum's value order", () => {
  const subs = (id: string) => TABS.find((t) => t.id === id)?.subs;
  const delay = subs("delay");
  expect(delay?.param).toBe("delay_type");
  expect(delay && subPages(delay, []).map((p) => p.id)).toEqual([...DELAY_TABS]);
  const reverb = subs("reverb");
  expect(reverb?.param).toBe("reverb_algo");
  const order = (unit: string) => reverb && subPages(reverb, algoTable(unit)).map((p) => p.id);
  expect(order("0 plate, 1 rmx, 2 canyon")).toEqual(["plate", "rmx", "canyon"]);
  expect(order("0 plate, 1 hall, 2 canyon")).toEqual(["plate", "hall", "canyon"]);
  expect(reverb && subPages(reverb, []).map((p) => p.id)).toEqual(["plate", "hall", "canyon"]); // before the dump
});

test("the middle algorithm reverb_mid selects is an assigned sub-tab", () => {
  const reverb = TABS.find((t) => t.id === "reverb")?.subs;
  if (!reverb) throw new Error("no reverb sub-tabs");
  // Every offered algorithm has a sub-tab, in ALGO_IDS order; the ones no position runs are unassigned.
  const all = (table: ParamInfo[], mid?: number, up?: number) => subPages(reverb, table, { mid, up }).map((p) => p.id);
  const assigned = (table: ParamInfo[], mid?: number, up?: number) =>
    subPages(reverb, table, { mid, up })
      .filter((p) => !subUnassigned(reverb, p.id, table, { mid, up }))
      .map((p) => p.id);
  expect(all(midTable(), 0)).toEqual(["plate", "hall", "rmx", "massive", "canyon"]);
  expect(assigned(midTable(), 0)).toEqual(["plate", "rmx", "canyon"]);
  expect(assigned(midTable(), 1)).toEqual(["plate", "hall", "canyon"]);
  expect(assigned(midTable(), 2)).toEqual(["plate", "massive", "canyon"]);
  expect(assigned(midTable())).toEqual(["plate", "rmx", "canyon"]); // unknown: reverb_mid's factory default
  // reverb_up picks the third; a table without it keeps the canyon.
  expect(all(upTable())).toEqual(["plate", "hall", "rmx", "massive", "canyon", "flange"]);
  expect(assigned(upTable(), 0, 1)).toEqual(["plate", "rmx", "flange"]);
  expect(assigned(upTable(), 1, 0)).toEqual(["plate", "hall", "canyon"]);
  expect(assigned(upTable())).toEqual(["plate", "rmx", "canyon"]); // unknown: reverb_up's factory default
  expect(assigned(midTable(), 0, 1)).toEqual(["plate", "rmx", "canyon"]);
  // Firmware without reverb_mid ignores a value: reverb_algo's unit names the algorithms, all of them assigned.
  expect(all(algoTable("0 plate, 1 hall, 2 canyon"), 0)).toEqual(["plate", "hall", "canyon"]);
  expect(assigned(algoTable("0 plate, 1 rmx, 2 canyon"), 1)).toEqual(["plate", "rmx", "canyon"]);
});

test("every algorithm has a sub-tab in a fixed order; the positions' picks are the assigned ones", () => {
  const reverb = TABS.find((t) => t.id === "reverb")?.subs;
  if (!reverb) throw new Error("no reverb sub-tabs");
  const doc = parseParamTable(MIDI_DOC);
  const every = ["plate", "hall", "rmx", "massive", "canyon", "flange", "bloom", "abyss"];
  const assigned = (down?: number, mid?: number, up?: number) =>
    subPages(reverb, doc, { down, mid, up })
      .filter((p) => !subUnassigned(reverb, p.id, doc, { down, mid, up }))
      .map((p) => p.id);
  expect(subPages(reverb, doc).map((p): string => p.id)).toEqual(every);
  expect(subPages(reverb, doc, { down: 3, mid: 2, up: 5 }).map((p): string => p.id)).toEqual(every); // never reorders
  expect(assigned()).toEqual(["plate", "hall", "canyon"]); // the factory defaults
  // params.h's units: reverb_down "0 plate, 1 rmx, 2 hall, 3 massive, 4 canyon, 5 flange, 6 bloom, 7 abyss",
  // reverb_mid "0 rmx, 1 hall, 2 massive, 3 plate, 4 canyon, ...", reverb_up "0 canyon, 1 flange, 2 plate, ...".
  expect(assigned(5, 4, 2)).toEqual(["plate", "canyon", "flange"]);
  expect(assigned(3, 2, 0)).toEqual(["massive", "canyon"]);
  expect(assigned(3, 2, 5)).toEqual(["massive"]);
  expect(assigned(6, 1, 0)).toEqual(["hall", "canyon", "bloom"]);
  expect(assigned(6, 7, 0)).toEqual(["canyon", "bloom", "abyss"]);
  // Each reverb_algo value selects the sub-tab of its position's algorithm.
  const picks = { down: 3, mid: 2, up: 0 };
  expect([0, 1, 2].map((v) => subIndex(reverb, doc, v, picks))).toEqual([3, 3, 4]);
  expect(jumpOf("reverb", { ...BASE, algo: 0, picks: { down: 2 } }, doc)).toEqual({ tab: "reverb", sub: "hall" });
  expect(jumpOf("reverb", { ...BASE, algo: 2, picks: { up: 4 } }, doc)).toEqual({ tab: "reverb", sub: "hall" });
});

test("the reverb block jumps to the running algorithm", () => {
  expect(jumpOf("reverb", BASE, algoTable("0 plate, 1 rmx, 2 canyon"))).toEqual({ tab: "reverb", sub: "rmx" });
  expect(jumpOf("reverb", BASE, algoTable("0 plate, 1 hall, 2 canyon"))).toEqual({ tab: "reverb", sub: "hall" });
  expect(jumpOf("reverb", { ...BASE, picks: { mid: 1 } }, midTable())).toEqual({ tab: "reverb", sub: "hall" });
  expect(jumpOf("reverb", { ...BASE, picks: { mid: 0 } }, midTable())).toEqual({ tab: "reverb", sub: "rmx" });
  expect(jumpOf("reverb", { ...BASE, picks: { mid: 2 } }, midTable())).toEqual({ tab: "reverb", sub: "massive" });
  expect(jumpOf("reverb", { ...BASE, algo: 0, picks: { mid: 1 } }, midTable())).toEqual({
    tab: "reverb",
    sub: "plate",
  });
  expect(jumpOf("reverb", { ...BASE, algo: 2, picks: { mid: 0, up: 1 } }, upTable())).toEqual({
    tab: "reverb",
    sub: "flange",
  });
});

const VALUES: Record<string, number> = {
  bypass: 0,
  eq_enable: 1,
  eq_position: 0,
  delay_mode: 2,
  delay_type: 1,
  delay_tape_scope: 1,
  delay_bbd_scope: 0,
  delay_crush_scope: 0,
  delay_sos_mode: 1,
  delay_sos: 0,
  routing: 1,
  reverb_algo: 2,
  out_r: 0,
};

test("readFlow reads the flow from the parameters, and is null while one is unknown", () => {
  expect(readFlow((n) => VALUES[n])).toEqual({
    bypass: false,
    eq: { on: true, post: false },
    delayMode: 2,
    delayType: 1,
    colorAll: true,
    sosMode: 1,
    sosOn: false,
    routing: 1,
    algo: 2,
    picks: { mid: undefined, up: undefined },
    outR: 0,
  });
  expect(readFlow((n) => (n === "routing" ? undefined : VALUES[n]))).toBeNull();
  expect(readFlow((n) => (n === "reverb_mid" ? 1 : n === "reverb_up" ? 1 : VALUES[n]))?.picks).toEqual({
    mid: 1,
    up: 1,
  });
});

test("the color block jumps to the selected delay type's sub-tab and section", () => {
  expect(jumpOf("color", { ...BASE, delayType: 0 }, [])).toEqual({
    tab: "delay",
    sub: "bbd",
    section: "Bucket brigade",
  });
  expect(jumpOf("color", { ...BASE, delayType: 1 }, [])).toEqual({ tab: "delay", sub: "tape", section: "Tape" });
  expect(jumpOf("color", { ...BASE, delayType: 2 }, [])).toEqual({ tab: "delay", sub: "digital", section: "Digital" });
});

test("the other blocks jump to the page that edits them", () => {
  expect(jumpOf("reverb", { ...BASE, algo: 2 }, [])).toEqual({ tab: "reverb", sub: "canyon" });
  expect(jumpOf("sos", BASE, [])).toEqual({ tab: "delay", section: "Sound on sound" });
  expect(jumpOf("outR", BASE, [])).toEqual({ tab: "signal", section: "Outputs" });
  expect(jumpOf("eq", BASE, [])).toEqual({ tab: "eq", section: "Stage" });
});
