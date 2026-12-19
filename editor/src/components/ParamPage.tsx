import {
  type AssignGroup,
  type AssignKind,
  assignKind,
  assignLabel,
  assignValue,
  type Controls,
  controlMark,
  isAssignment,
} from "../controls";
import { idleReason, type PageDef, type PageId, placeLabel, type RowDef, type SectionDef, sectionId } from "../layout";
import type { ParamInfo } from "../protocol";
import { type AlgoPicks, algoNames, positionAlgos } from "../reverbs";
import { effectiveSaved, type State, shownCode, shownValue } from "../state";
import { enumCode, enumIndex, toCode } from "../values";
import { AssignSelect } from "./AssignSelect";
import { ChannelSelect, channelText } from "./ChannelSelect";
import { ParamRow, type ParamRowProps } from "./ParamRow";
import { ParamSection } from "./ParamSection";

/** What a page of parameter rows reads and does. */
export interface PageEnv {
  s: State;
  now: number;
  /** The pedal is linked, synced and idle: edits are accepted. */
  ready: boolean;
  infoByName: ReadonlyMap<string, ParamInfo>;
  controls: Controls;
  groups: Record<AssignKind, AssignGroup[]>;
  /** The parameters the layout misses, by page. */
  others: ReadonlyMap<PageId, RowDef[]>;
  /** The positions' picks as shown (shownPicks). */
  picks: AlgoPicks;
  onEdit(id: number, code: number): void;
  recall(id: number, code: number): void;
  saveIds(ids: number[], what: string): void;
  clearIds(ids: number[], what: string): void;
}

/** A row's own control (a MIDI channel or assignment menu) and readout, else its control and Space marks. */
function rowExtras(
  env: PageEnv,
  c: RowDef,
  info: ParamInfo,
  code: number | undefined,
  label: string,
): Pick<ParamRowProps, "widget" | "format" | "control" | "link"> {
  const { s, ready, controls, groups, onEdit } = env;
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
  if (isAssignment(info)) {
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
}

/** The row or section is shown on this pedal (layout.ts boards). */
const onBoard = ({ s }: PageEnv, boards: readonly number[] | undefined): boolean =>
  boards === undefined || (s.board !== null && boards.includes(s.board));

function renderRow(env: PageEnv, c: RowDef, sectionTitle: string) {
  const { s, now, ready, infoByName, picks, onEdit, recall, saveIds, clearIds } = env;
  const info = infoByName.get(c.name);
  if (!info || !onBoard(env, c.boards)) return null;
  const powerUp = effectiveSaved(s, info.id);
  const code = shownCode(s, info.id, now);
  const w = c.maskWhen;
  const v = w && shownValue(s, w.name, now);
  const offBits = w && v !== undefined && !w.values.includes(v) ? (w.bits ?? -1) : 0;
  const idle = s.dumped
    ? idleReason(c, (n) => shownValue(s, n, now), c.algo ? positionAlgos(s.params, picks) : undefined)
    : undefined;
  return (
    <ParamRow
      key={c.name}
      info={info}
      label={c.label}
      {...rowExtras(env, c, info, code, `${sectionTitle} ${c.label}`)}
      menu={c.menu}
      names={algoNames(s.params, info, picks)}
      offBits={offBits}
      offWhy={w?.why}
      idle={idle}
      options={c.options}
      code={code}
      powerUp={powerUp}
      saved={s.saved.get(info.id)}
      enabled={ready}
      onEdit={(value) => onEdit(info.id, value)}
      onSave={() => void saveIds([info.id], placeLabel(info.name))}
      onClear={() => void clearIds([info.id], placeLabel(info.name))}
      onRecallSaved={() => recall(info.id, powerUp)}
      onRecallFactory={() => recall(info.id, info.defCode)}
    />
  );
}

/** The section has a row on this pedal (none: e.g. the switch assignments on older firmware, OUT R on a Terrarium). */
const sectionShown = (env: PageEnv, sec: SectionDef): boolean =>
  onBoard(env, sec.boards) && sec.rows.some((r) => env.infoByName.has(r.name) && onBoard(env, r.boards));

function renderSection(env: PageEnv, sec: SectionDef, page: PageId) {
  if (!sectionShown(env, sec)) return null;
  const { s, now } = env;
  const w = sec.activeWhen;
  const active = w ? shownValue(s, w.name, now) === w.value : undefined;
  return (
    <ParamSection
      key={sec.title}
      id={sectionId(page, sec.title)}
      title={sec.title}
      active={s.dumped ? active : undefined}
    >
      {sec.rows.map((r) => renderRow(env, r, sec.title))}
    </ParamSection>
  );
}

/** A page's sections, then its "Other" section of the parameters the layout misses. */
export function ParamPage({ page, env }: { page: PageDef; env: PageEnv }) {
  const extra = env.others.get(page.id);
  return (
    <>
      {page.sections.map((sec) => renderSection(env, sec, page.id))}
      {extra && <ParamSection title="Other">{extra.map((r) => renderRow(env, r, "Other"))}</ParamSection>}
    </>
  );
}

/** The page shows a row: it has an "Other" section or a section with a row on this pedal. */
export const pageHasRows = (page: PageDef, env: PageEnv): boolean =>
  env.others.has(page.id) || page.sections.some((sec) => sectionShown(env, sec));
