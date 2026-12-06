import { useEffect, useMemo, useRef, useState } from "preact/hooks";
import { AssignSelect } from "./components/AssignSelect";
import { ChannelSelect, channelText } from "./components/ChannelSelect";
import { ControlsNote } from "./components/ControlsNote";
import { EqGraph } from "./components/EqGraph";
import { FirmwareDialog } from "./components/FirmwareDialog";
import { FrontPanel } from "./components/FrontPanel";
import { LogView } from "./components/LogView";
import { ParamRow, type ParamRowProps, ParamRowsHead } from "./components/ParamRow";
import { ParamSection } from "./components/ParamSection";
import { SignalFlow } from "./components/SignalFlow";
import { errorText, NO_STATUS, type Status, StatusLine } from "./components/StatusLine";
import { type NavTab, TabNav } from "./components/TabNav";
import { Toolbar } from "./components/Toolbar";
import {
  type AssignGroup,
  type AssignKind,
  assignGroups,
  assignKind,
  assignLabel,
  assignValue,
  controlMark,
  controlsOf,
  FS2_ASSIGN,
  SLOTS,
  SWITCHES,
  slotName,
  switchName,
} from "./controls";
import { readEqSettings } from "./eqModel";
import {
  type PageDef,
  type PageId,
  type RowDef,
  type SectionDef,
  type SubId,
  type SubTabs,
  sectionId,
  TABS,
  type TabId,
  unplacedRows,
} from "./layout";
import { clear, GROUP, isBurningBungalow, type ParamInfo, save, set } from "./protocol";
import type { Jump } from "./signalFlow";
import { effectiveSaved, isEdited, shownCode, shownValue } from "./state";
import { usePedal } from "./usePedal";
import { enumCode, enumIndex, fromCode, isSaveable, paramNamed, toCode } from "./values";

const valueCount = (n: number): string => `${n} value${n === 1 ? "" : "s"}`;

export function App() {
  const { s, link, dispatch, store } = usePedal();
  const [tab, setTab] = useState<TabId>("delay");
  // The sub-tab picked on each tab with sub-tabs; absent or null follows its enum's value.
  const [subPick, setSubPick] = useState<Partial<Record<TabId, SubId | null>>>({});
  const [busy, setBusy] = useState<string | null>(null);
  const [fwOpen, setFwOpen] = useState(false);
  const busyRef = useRef(false);
  const [status, setStatus] = useState<Status>(NO_STATUS);
  // The signal flow's last jump: the element to scroll to and whether it flashes (a new object per click).
  const [jump, setJump] = useState<{ id: string; flash: boolean } | null>(null);
  useEffect(() => {
    const el = jump && document.getElementById(jump.id);
    if (!el) return;
    el.scrollIntoView({ block: "start", behavior: "smooth" });
    if (jump.flash) {
      el.removeAttribute("data-flash");
      void el.offsetWidth; // restarts the animation on a repeated jump
      el.setAttribute("data-flash", "true");
      el.addEventListener("animationend", () => el.removeAttribute("data-flash"), { once: true });
    }
  }, [jump]);

  const now = Date.now();
  /** The sub-tab the enum's value selects (before the DUMP, its factory default). */
  const runningSub = (subs: SubTabs): PageDef<SubId> | undefined => {
    const info = paramNamed(s.params, subs.param);
    const v = shownValue(s, subs.param, now) ?? (info && fromCode(info, info.defCode));
    return subs.pages[v === undefined ? 0 : Math.round(v)];
  };
  // Picking the sub-tab the enum's value selects goes back to following it.
  const pickSub = (t: TabId, id: SubId) => {
    const subs = TABS.find((x) => x.id === t)?.subs;
    setSubPick((p) => ({ ...p, [t]: subs && id === runningSub(subs)?.id ? null : id }));
  };
  const goTo = (j: Jump) => {
    setTab(j.tab);
    if (j.sub) pickSub(j.tab, j.sub);
    setJump({
      id: j.section ? sectionId(j.sub ?? j.tab, j.section) : j.sub ? "subtabs" : "tabpanel",
      flash: j.section !== undefined,
    });
  };
  const linked = s.link.linked;
  const ready = linked && s.dumped && s.savedDone && busy === null;
  const hasSwitchAssign = paramNamed(s.params, switchName(0)) !== undefined;
  const saveable = useMemo(
    () => s.params.filter((p): p is ParamInfo => p !== undefined && isSaveable(p, hasSwitchAssign)),
    [s.params, hasSwitchAssign],
  );
  const bungalow = isBurningBungalow(s.board);
  const controls = controlsOf(s.params, (id) => shownCode(s, id, now), bungalow);
  const groups = useMemo(
    (): Record<AssignKind, AssignGroup[]> => ({
      knob: assignGroups(s.params, "knob"),
      switch: assignGroups(s.params, "switch"),
      fs2: assignGroups(s.params, "fs2"),
    }),
    [s.params],
  );
  // A parameter a knob primary, the pedal or a switch owns is that control's: it sets it at power-up, so its value is
  // not stored.
  const stored = saveable.filter((p) => controlMark(controls, p.id) === undefined);

  // One store operation at a time.
  const act = async (label: string, fn: () => Promise<string>): Promise<void> => {
    if (busyRef.current) return;
    busyRef.current = true;
    setStatus(NO_STATUS);
    setBusy(label);
    try {
      setStatus({ text: await fn(), error: false });
    } catch (e) {
      setStatus({ text: errorText(e), error: true });
    } finally {
      busyRef.current = false;
      setBusy(null);
    }
  };
  const saveIds = (ids: number[], what: string) =>
    act("SAVING…", async () => {
      await store(save(ids));
      return `Saved ${what}`;
    });
  const clearIds = (ids: number[], what: string) =>
    act("CLEARING…", async () => {
      await store(clear(ids));
      return `Cleared ${what}`;
    });

  const edited = stored.filter((p) => isEdited(s, p.id));
  const withSaved = saveable.filter((p) => s.saved.get(p.id)?.has);

  const onEdit = (id: number, c: number) => {
    dispatch({ type: "local", id, code: c, now: Date.now() });
    link.sendThrottled(`p${id}`, set(id, c));
  };
  const recall = (id: number, c: number) => {
    dispatch({ type: "local", id, code: c, now: Date.now() });
    link.sendNow(`p${id}`, set(id, c));
  };
  const recallMany = (targets: { id: number; code: number }[]) => {
    const t = Date.now();
    for (const x of targets) dispatch({ type: "local", id: x.id, code: x.code, now: t });
    link.sendPaced(targets.map((x) => ({ key: `p${x.id}`, bytes: set(x.id, x.code) })));
  };

  const onSaveAll = () =>
    void saveIds(
      edited.map((p) => p.id),
      valueCount(edited.length),
    );
  const onRecallSaved = () => recallMany(edited.map((p) => ({ id: p.id, code: effectiveSaved(s, p.id) })));
  const onRecallFactory = () => {
    if (!window.confirm("Set every parameter to its factory default? Saved values are kept.")) return;
    recallMany(stored.filter((p) => s.current.get(p.id) !== p.defCode).map((p) => ({ id: p.id, code: p.defCode })));
  };
  const onClearSaved = () => {
    if (!window.confirm("Forget every saved value? The pedal powers up with its factory defaults.")) return;
    void clearIds(
      withSaved.map((p) => p.id),
      valueCount(withSaved.length),
    );
  };

  const others = useMemo(() => unplacedRows(saveable), [saveable]);

  const infoByName = useMemo(() => new Map(saveable.map((p) => [p.name, p])), [saveable]);
  const assignments = [
    ...Array.from({ length: SLOTS }, (_, i) => slotName(i)),
    ...Array.from({ length: SWITCHES }, (_, t) => switchName(t)),
    FS2_ASSIGN,
  ]
    .map((n) => infoByName.get(n))
    .filter((p): p is ParamInfo => p !== undefined);
  const layoutChanged = assignments.some((p) => shownCode(s, p.id, now) !== p.defCode);
  const onFactoryLayout = () => recallMany(assignments.map((p) => ({ id: p.id, code: p.defCode })));
  /** A row's own control (a MIDI channel or assignment menu) and readout, else its control and Space marks. */
  const rowExtras = (
    c: RowDef,
    info: ParamInfo,
    code: number | undefined,
    label: string,
  ): Pick<ParamRowProps, "widget" | "format" | "control" | "link"> => {
    const disabled = !ready || code === undefined;
    if (c.channel) {
      return {
        widget: (
          <ChannelSelect
            label={label}
            value={code === undefined ? 0 : enumIndex(info, code)}
            disabled={disabled}
            onSelect={(n) => onEdit(info.id, enumCode(info, n))}
          />
        ),
        format: (v) => channelText(enumIndex(info, v)),
      };
    }
    if (info.group === GROUP.knobs) {
      return {
        widget: (
          <AssignSelect
            label={label}
            groups={groups[assignKind(info.name)]}
            value={code === undefined ? -1 : assignValue(s.params, info, code)}
            disabled={disabled}
            onSelect={(id) => onEdit(info.id, toCode(info, id))}
          />
        ),
        format: (v) => assignLabel(s.params[assignValue(s.params, info, v)]?.name ?? ""),
      };
    }
    return {
      control: controlMark(controls, info.id),
      link: controls.slots.some((p) => p?.id === info.id) ? undefined : c.link,
    };
  };
  const renderRow = (c: RowDef, sectionTitle: string) => {
    const info = infoByName.get(c.name);
    if (!info) return null;
    const powerUp = effectiveSaved(s, info.id);
    const code = shownCode(s, info.id, now);
    return (
      <ParamRow
        key={c.name}
        info={info}
        label={c.label}
        {...rowExtras(c, info, code, `${sectionTitle} ${c.label}`)}
        mask={c.mask}
        menu={c.menu}
        options={c.options}
        code={code}
        powerUp={powerUp}
        saved={s.saved.get(info.id)}
        enabled={ready}
        onEdit={(v) => onEdit(info.id, v)}
        onSave={() => void saveIds([info.id], info.name)}
        onClear={() => void clearIds([info.id], info.name)}
        onRecallSaved={() => recall(info.id, powerUp)}
        onRecallFactory={() => recall(info.id, info.defCode)}
      />
    );
  };
  const renderSection = (sec: SectionDef, page: PageId) => {
    if (sec.board !== undefined && sec.board !== s.board) return null;
    if (!sec.rows.some((r) => infoByName.has(r.name))) return null; // e.g. the switch assignments on older firmware
    const w = sec.activeWhen;
    const active = w ? shownValue(s, w.name, now) === w.value : undefined;
    return (
      <ParamSection
        key={sec.title}
        id={sectionId(page, sec.title)}
        title={sec.title}
        active={s.dumped ? active : undefined}
      >
        {sec.rows.map((r) => renderRow(r, sec.title))}
      </ParamSection>
    );
  };
  /** A page's sections, then its "Other" section of the parameters the layout misses. */
  const renderPage = (page: PageDef) => {
    const extra = others.get(page.id);
    return (
      <>
        {page.sections.map((sec) => renderSection(sec, page.id))}
        {extra && <ParamSection title="Other">{extra.map((r) => renderRow(r, "Other"))}</ParamSection>}
      </>
    );
  };
  const eqSettings = readEqSettings((n) => shownValue(s, n, now));
  const onEqSet = (name: string, v: number) => {
    const info = infoByName.get(name);
    if (info) onEdit(info.id, toCode(info, v));
  };

  /** A tab's lamp: its section is in use on the pedal; undefined: no lamp. */
  const tabLit = (id: TabId): boolean | undefined => {
    if (!s.dumped) return undefined;
    switch (id) {
      case "delay":
        return shownValue(s, "delay_mode", now) !== 1;
      case "eq":
        return shownValue(s, "eq_enable", now) === 1;
      case "controls":
      case "signal":
      case "log":
        return undefined;
      case "reverb":
        return (shownValue(s, "reverb_mix", now) ?? 0) > 0;
    }
  };
  const tabs: NavTab<TabId>[] = TABS.map((t) => ({ id: t.id, label: t.label, lit: tabLit(t.id) }));
  const current = TABS.find((t) => t.id === tab);
  const subs = current?.subs;
  const running = subs && runningSub(subs);
  const onSwitch = subs ? controls.switches.findIndex((p) => p?.name === subs.param) : -1;
  const sub = subs && (subs.pages.find((p) => p.id === subPick[tab]) ?? running);
  const subTabs: NavTab<SubId>[] = (subs?.pages ?? []).map((p) => ({
    id: p.id,
    label: p.label,
    lit: s.dumped ? p.id === running?.id : undefined,
  }));

  return (
    <main class="window">
      <header class="titlebar">
        <h1>Bad Tape</h1>
      </header>
      <Toolbar
        link={s.link}
        onInput={(id) => link.selectInput(id)}
        onOutput={(id) => link.selectOutput(id)}
        edited={edited.length}
        saved={withSaved.length}
        enabled={ready}
        onSaveAll={onSaveAll}
        onRecallSaved={onRecallSaved}
        onRecallFactory={onRecallFactory}
        onClearSaved={onClearSaved}
        uploadEnabled={"usb" in navigator && busy === null}
        onUploadFirmware={() => setFwOpen(true)}
      />
      <div class="window-body">
        <FrontPanel s={s} now={now} controls={controls} enabled={ready} onEdit={onEdit} />
        <div class="workspace">
          <TabNav tabs={tabs} active={tab} onSelect={setTab} label="Sections" prefix="tab" />
          <div class="tabpanel" role="tabpanel" id="tabpanel" aria-labelledby={`tab-${tab}`}>
            {tab === "log" ? (
              <LogView lines={s.log} />
            ) : !s.dumped && saveable.length === 0 ? (
              <p class="tab-empty">{linked ? "Reading the pedal…" : "Waiting for the pedal."}</p>
            ) : (
              <>
                {tab === "eq" && <EqGraph settings={eqSettings} enabled={ready} onSet={onEqSet} />}
                {tab === "signal" && <SignalFlow s={s} now={now} onJump={goTo} />}
                {tab === "controls" && (
                  <ControlsNote
                    bungalow={bungalow}
                    canReset={ready && layoutChanged}
                    onFactoryLayout={onFactoryLayout}
                  />
                )}
                <ParamRowsHead />
                {current && renderPage(current)}
                {subs && sub && (
                  <div class="subtabs" id="subtabs">
                    <TabNav
                      tabs={subTabs}
                      active={sub.id}
                      onSelect={(id) => pickSub(tab, id)}
                      label={subs.label}
                      prefix="subtab"
                    />
                    <div class="subpanel" role="tabpanel" id="subtabpanel" aria-labelledby={`subtab-${sub.id}`}>
                      {s.dumped && running && sub.id !== running.id && (
                        <p class="subpanel-note">
                          Not selected on pedal ({onSwitch >= 0 ? `SW${onSwitch + 1}` : subs.param}: {running.label}) ·
                          still editable
                        </p>
                      )}
                      {renderPage(sub)}
                    </div>
                  </div>
                )}
              </>
            )}
          </div>
        </div>
      </div>
      <StatusLine text={busy ?? status.text} error={busy === null && status.error} />
      <FirmwareDialog
        open={fwOpen}
        onClose={() => setFwOpen(false)}
        link={link}
        linked={linked}
        hasOutput={s.link.outputId !== ""}
        board={s.board}
        build={s.build}
      />
    </main>
  );
}
