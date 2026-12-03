import { expect, test } from "bun:test";
import { TABS } from "./layout";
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

test("every block jumps to a tab and section the layout has", () => {
  for (const delayType of [0, 1, 2] as const) {
    for (const algo of [0, 1, 2] as const) {
      for (const node of NODES) {
        const j = jumpOf(node, { ...BASE, delayType, algo });
        const tab = TABS.find((t) => t.id === j.tab);
        expect(tab, `${node} → ${j.tab}`).toBeDefined();
        if (j.section !== undefined) expect(tab!.sections.map((s) => s.title)).toContain(j.section);
      }
    }
  }
});
