import { useEffect, useState } from "preact/hooks";
import type { NavTab } from "./components/TabNav";
import {
  type PageDef,
  type SubId,
  type SubTabs,
  sectionId,
  subIndex,
  subPages,
  subUnassigned,
  TABS,
  type TabDef,
  type TabId,
} from "./layout";
import type { Jump } from "./signalFlow";
import { type State, shownPicks, shownValue } from "./state";
import { fromCode, paramNamed } from "./values";

interface Tabs {
  tab: TabId;
  setTab(t: TabId): void;
  /** The shown tab's page. */
  current: TabDef | undefined;
  /** The shown tab's sub-tabs, if it has any. */
  subs: SubTabs | undefined;
  /** The sub-tab the pedal's enum selects now. */
  running: PageDef<SubId> | undefined;
  /** The shown sub-tab: the pick, else the running one. */
  sub: PageDef<SubId> | undefined;
  subTabs: NavTab<SubId>[];
  pickSub(t: TabId, id: SubId): void;
  /** Opens a signal-flow target: its tab and sub-tab, scrolled to (and flashing) its section. */
  goTo(j: Jump): void;
}

/** The tab and sub-tab choice, and the scroll to a signal-flow jump's target. */
export function useTabs(s: State, now: number): Tabs {
  const [tab, setTab] = useState<TabId>("delay");
  // The sub-tab picked on each tab with sub-tabs; absent or null follows its enum's value.
  const [subPick, setSubPick] = useState<Partial<Record<TabId, SubId | null>>>({});
  // The last signal-flow jump: the element to scroll to; a new object per click.
  const [jump, setJump] = useState<{ id: string; flash: boolean } | null>(null);
  useEffect(() => {
    const el = jump && document.getElementById(jump.id);
    if (!el) return;
    el.scrollIntoView({ block: "start", behavior: "smooth" });
    if (jump.flash) {
      el.removeAttribute("data-flash");
      void el.offsetWidth; // restarts the animation on a repeated jump
      el.setAttribute("data-flash", "true");
      el.onanimationend = () => el.removeAttribute("data-flash");
    }
  }, [jump]);

  // The Reverb tab's sub-tabs are every algorithm the firmware offers; those reverb_down, reverb_mid and reverb_up do
  // not select are dimmed (before the DUMP, their factory defaults).
  const picks = shownPicks(s, now);
  /** The position of the sub-tab the enum's value selects (before the DUMP, its factory default). */
  const runningAt = (subs: SubTabs): number => {
    const info = paramNamed(s.params, subs.param);
    const v = shownValue(s, subs.param, now) ?? (info && fromCode(info, info.defCode));
    return v === undefined ? 0 : subIndex(subs, s.params, Math.round(v), picks);
  };
  // Picking the sub-tab the enum's value selects goes back to following it.
  const pickSub = (t: TabId, id: SubId) => {
    const subs = TABS.find((x) => x.id === t)?.subs;
    const pages = subs ? subPages(subs, s.params, picks) : [];
    const picked = subs && pages.some((p) => p.id === id) && id !== pages[runningAt(subs)]?.id;
    setSubPick((p) => ({ ...p, [t]: picked ? id : null }));
  };
  const goTo = (j: Jump) => {
    setTab(j.tab);
    if (j.sub) pickSub(j.tab, j.sub);
    setJump({
      id: j.section ? sectionId(j.sub ?? j.tab, j.section) : j.sub ? "subtabs" : "tabpanel",
      flash: j.section !== undefined,
    });
  };

  const current = TABS.find((t) => t.id === tab);
  const subs = current?.subs;
  const pages = subs ? subPages(subs, s.params, picks) : [];
  const running = subs && pages[runningAt(subs)];
  const sub = subs && (pages.find((p) => p.id === subPick[tab]) ?? running);
  const subTabs: NavTab<SubId>[] = pages.map((p) => ({
    id: p.id,
    label: p.label,
    lit: s.dumped ? p.id === running?.id : undefined,
    unassigned: subs && subUnassigned(subs, p.id, s.params, picks),
  }));
  return { tab, setTab, current, subs, running, sub, subTabs, pickSub, goTo };
}
