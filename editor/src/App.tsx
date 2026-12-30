import { useMemo, useState } from "preact/hooks";
import { ControlsNote } from "./components/ControlsNote";
import { EqGraph } from "./components/EqGraph";
import { FirmwareDialog } from "./components/FirmwareDialog";
import { FrontPanel } from "./components/FrontPanel";
import { LogView } from "./components/LogView";
import { type PageEnv, ParamPage, pageHasRows } from "./components/ParamPage";
import { ParamRowsHead } from "./components/ParamRow";
import { PresetsView } from "./components/PresetsView";
import { SignalFlow } from "./components/SignalFlow";
import { StatusLine } from "./components/StatusLine";
import { TabNav } from "./components/TabNav";
import { Toolbar } from "./components/Toolbar";
import {
  type AssignGroup,
  type AssignKind,
  assignGroups,
  controlMark,
  controlsOf,
  FS2_ASSIGN,
  positionsName,
  SLOTS,
  SWITCHES,
  slotName,
  switchIds,
  switchName,
} from "./controls";
import { readEqSettings } from "./eqModel";
import { TABS, unplacedRows } from "./layout";
import { clear, isTerrarium, type ParamInfo, save, set } from "./protocol";
import { recallSets } from "./recall";
import { effectiveSaved, isEdited, shownCode, shownPicks, shownValue } from "./state";
import { plural } from "./status";
import { useActions } from "./useActions";
import { usePedal } from "./usePedal";
import { usePresetActions } from "./usePresetActions";
import { useTabs } from "./useTabs";
import { isSaveable, paramNamed, toCode } from "./values";

export function App() {
  const { s, link, dispatch, store, presetData } = usePedal();
  const { busy, status, act, storeAct } = useActions(store);
  const [fwOpen, setFwOpen] = useState(false);
  const now = Date.now();
  const { tab, setTab, current, subs, running, sub, subTabs, pickSub, goTo } = useTabs(s, now);
  const linked = s.link.linked;
  const ready = linked && s.dumped && s.savedDone && busy === null;
  const hasSwitchAssign = paramNamed(s.params, switchName(0)) !== undefined;
  const saveable = useMemo(
    () => s.params.filter((p): p is ParamInfo => p !== undefined && isSaveable(p, hasSwitchAssign)),
    [s.params, hasSwitchAssign],
  );
  const controls = controlsOf(s.params, (id) => shownCode(s, id, now), s.board);
  const groups = useMemo(
    (): Record<AssignKind, AssignGroup[]> => ({
      knob: assignGroups(s.params, "knob"),
      switch: assignGroups(s.params, "switch"),
      fs2: assignGroups(s.params, "fs2"),
    }),
    [s.params],
  );
  // A parameter a control owns sets its own power-up value, so it is not stored.
  const stored = saveable.filter((p) => controlMark(controls, p.id) === undefined);

  const saveIds = (ids: number[], what: string) => storeAct("SAVING…", save(ids), `Saved ${what}`);
  const clearIds = (ids: number[], what: string) => storeAct("CLEARING…", clear(ids), `Cleared ${what}`);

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
  const recallMany = (targets: readonly { id: number; code: number }[]) => {
    const t = Date.now();
    for (const x of targets) dispatch({ type: "local", id: x.id, code: x.code, now: t });
    link.sendPaced(targets.map((x) => ({ key: `p${x.id}`, bytes: set(x.id, x.code) })));
  };

  /** Brings every parameter to its target code, but those a control keeps (recall.ts). */
  const recallAll = (target: (id: number) => number) => {
    const t = Date.now();
    recallMany(recallSets(s.params, saveable, (id) => shownCode(s, id, t), target, s.board));
  };

  const presetActions = usePresetActions({ s, presetData, store, recall, act, storeAct });

  const onSaveAll = () =>
    void saveIds(
      edited.map((p) => p.id),
      plural(edited.length, "value"),
    );
  const onRecallSaved = () => recallAll((id) => effectiveSaved(s, id));
  const onRecallFactory = () => {
    if (!window.confirm("Set every parameter to its factory default? Saved values are kept.")) return;
    recallAll((id) => s.params[id]?.defCode ?? 0);
  };
  const onClearSaved = () => {
    if (!window.confirm("Forget every saved value? The pedal powers up with its factory defaults.")) return;
    void clearIds(
      withSaved.map((p) => p.id),
      plural(withSaved.length, "value"),
    );
  };

  const others = useMemo(() => unplacedRows(saveable), [saveable]);

  const infoByName = useMemo(() => new Map(saveable.map((p) => [p.name, p])), [saveable]);
  const assignments = [
    ...Array.from({ length: SLOTS }, (_, i) => slotName(i)),
    ...Array.from({ length: SWITCHES }, (_, t) => switchName(t)),
    ...Array.from({ length: SWITCHES }, (_, t) => positionsName(t)),
    FS2_ASSIGN,
  ]
    .map((n) => infoByName.get(n))
    .filter((p): p is ParamInfo => p !== undefined);
  const layoutChanged = assignments.some((p) => shownCode(s, p.id, now) !== p.defCode);
  const onFactoryLayout = () => recallMany(assignments.map((p) => ({ id: p.id, code: p.defCode })));
  const env: PageEnv = {
    s,
    now,
    ready,
    infoByName,
    controls,
    groups,
    others,
    picks: shownPicks(s, now),
    onEdit,
    recall,
    saveIds,
    clearIds,
  };
  const eqSettings = readEqSettings((n) => shownValue(s, n, now));
  const onEqSet = (name: string, v: number) => {
    const info = infoByName.get(name);
    if (info) onEdit(info.id, toCode(info, v));
  };

  const onSwitches = subs ? switchIds(controls.switches, subs.param) : [];
  // What selects the shown sub-tab: its switches, else its parameter.
  const selector = onSwitches.length > 0 ? onSwitches.join("+") : subs?.param;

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
          <TabNav tabs={TABS} active={tab} onSelect={setTab} label="Sections" prefix="tab" />
          <div class="tabpanel" role="tabpanel" id="tabpanel" aria-labelledby={`tab-${tab}`}>
            {tab === "log" ? (
              <LogView lines={s.log} />
            ) : !s.dumped && saveable.length === 0 ? (
              <p class="tab-empty">{linked ? "Reading the pedal…" : "Waiting for the pedal."}</p>
            ) : (
              <>
                {tab === "eq" && <EqGraph settings={eqSettings} enabled={ready} onSet={onEqSet} />}
                {tab === "signal" && <SignalFlow s={s} now={now} mono={isTerrarium(s.board)} onJump={goTo} />}
                {tab === "controls" && (
                  <ControlsNote board={s.board} canReset={ready && layoutChanged} onFactoryLayout={onFactoryLayout} />
                )}
                {tab === "presets" && <PresetsView s={s} now={now} enabled={ready} {...presetActions} />}
                {(subs || (current && pageHasRows(current, env))) && <ParamRowsHead />}
                {current && <ParamPage page={current} env={env} />}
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
                      {s.dumped &&
                        running &&
                        sub.id !== running.id &&
                        (subTabs.find((t) => t.id === sub.id)?.unassigned ? (
                          <p class="subpanel-note">
                            On no {selector} position: pick it in Down, Middle or Up to run it · still editable
                          </p>
                        ) : (
                          <p class="subpanel-note">
                            Not selected on pedal ({selector}: {running.label}) · still editable
                          </p>
                        ))}
                      <ParamPage page={sub} env={env} />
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
