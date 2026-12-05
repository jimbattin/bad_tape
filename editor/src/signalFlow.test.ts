import { expect, test } from "bun:test";
import { ALGO_TABS, TABS } from "./layout";
import { type Flow, type FlowNode, jumpOf } from "./signalFlow";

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
  outR: 0,
};

test("every block jumps to a tab, sub-tab and section the layout has", () => {
  for (const delayType of [0, 1, 2] as const) {
    for (const algo of [0, 1, 2] as const) {
      for (const node of NODES) {
        const j = jumpOf(node, { ...BASE, delayType, algo });
        const tab = TABS.find((t) => t.id === j.tab);
        expect(tab, `${node} → ${j.tab}`).toBeDefined();
        const page = j.sub === undefined ? tab : tab!.subs?.find((p) => p.id === j.sub);
        expect(page, `${node} → ${j.tab} › ${j.sub}`).toBeDefined();
        if (j.section !== undefined) expect(page!.sections.map((s) => s.title)).toContain(j.section);
      }
    }
  }
});

test("the algorithm sub-tabs are in reverb_algo order", () => {
  expect(TABS.find((t) => t.id === "reverb")?.subs?.map((p) => p.id)).toEqual([...ALGO_TABS]);
});
