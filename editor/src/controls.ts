// The pedal's controls and what they drive: the knob slots (daisy/src/params.h knob_N_primary / knob_N_secondary),
// each holding the id of the parameter knob N drives without FS2 (primary) or with FS2 held (secondary); the
// expression pedal's slot (pedal_assign, a BurningBungalow only); the switch and FS2 tap assignments
// (sw1_assign-sw3_assign, plus sw4_assign on a Terrarium, and fs2_assign), holding the id of the enum the switches set
// from their position (2-3 values) and the one an FS2 tap steps (2-5 values); a Terrarium's sw1_positions-sw4_positions
// (the two values an on/on switch gives a 3-value enum). The preset parameter goes on the FS2 tap only, whatever its
// value count (a tap steps to the next stored preset). A port of params.h IsAssignable, IsEnumAssignable,
// ResolveSlot and ResolveEnum.
import { ALGO_TABS, DELAY_TABS, PAGES, type PageId } from "./layout";
import { BOARD, CONTROL, GROUP, isBurningBungalow, type ParamInfo, PRESET_PARAM } from "./protocol";
import { fromCode, type ParamTable, paramNamed } from "./values";

export const NO_PARAM = 255;
export const KNOBS = 6;
/** The expression pedal's slot (params.h kPedalSlot). */
export const PEDAL_SLOT = 2 * KNOBS;
/**
 * Slot s: 0..KNOBS-1 the primary of knob s+1, KNOBS..2*KNOBS-1 the FS2 parameter of knob s-KNOBS+1, PEDAL_SLOT the
 * pedal.
 */
export const SLOTS = 2 * KNOBS + 1;
export const slotName = (s: number): string =>
  s === PEDAL_SLOT ? "pedal_assign" : s < KNOBS ? `knob_${s + 1}_primary` : `knob_${s - KNOBS + 1}_secondary`;
/** The Space macros; index = reverb_algo. */
export const SPACE: readonly string[] = ALGO_TABS.map((t) => `${t}_space`);
type CodeOf = (id: number) => number | undefined;

const isAssignable = (p: ParamInfo): boolean =>
  p.control === CONTROL.none && p.group !== GROUP.knobs && p.group !== GROUP.midi && p.name !== PRESET_PARAM;

/** The most switches a pedal has (a Terrarium's SW1-SW4; params.h kSwitches). */
export const SWITCHES = 4;
/** The pedal's switch count: four on/on switches on a Terrarium, else three on/off/on toggles (also while the board
 * is unknown). */
export const switchCount = (board: number | null): number => (board === BOARD.terrarium ? 4 : 3);
/** Switch t's assignment parameter (t 0-3: SW1-SW4). */
export const switchName = (t: number): string => `sw${t + 1}_assign`;
/** Switch t's positions parameter (a Terrarium's; t 0-3: SW1-SW4). */
export const positionsName = (t: number): string => `sw${t + 1}_positions`;
const POSITIONS: ReadonlySet<string> = new Set(Array.from({ length: SWITCHES }, (_, t) => positionsName(t)));
/** An assignment parameter (an id a knob, pedal, switch or FS2 drives): the Controls group but the switch positions. */
export const isAssignment = (p: ParamInfo): boolean => p.group === GROUP.knobs && !POSITIONS.has(p.name);
export const FS2_ASSIGN = "fs2_assign";
/** What an assignment parameter drives: a knob or pedal slot, a switch (2-3 values) or the FS2 tap (2-5). */
export type AssignKind = "knob" | "switch" | "fs2";
const SWITCH_ASSIGN: ReadonlySet<string> = new Set(Array.from({ length: SWITCHES }, (_, t) => switchName(t)));
export const assignKind = (name: string): AssignKind =>
  name === FS2_ASSIGN ? "fs2" : SWITCH_ASSIGN.has(name) ? "switch" : "knob";
/** An enum's number of values (params.h EnumValues); 0 for other tapers. */
export const enumValues = (p: ParamInfo): number => (p.taper === 2 ? p.max - p.min + 1 : 0);
const fits = (kind: AssignKind, p: ParamInfo): boolean => {
  if (p.name === PRESET_PARAM) return kind === "fs2";
  if (kind === "knob") return isAssignable(p);
  const n = enumValues(p);
  return p.group !== GROUP.knobs && n >= 2 && n <= (kind === "switch" ? 3 : 5);
};
/** One of the three `*_space` macros: on a slot it means the active algorithm's Space. */
export const isSpace = (name: string): boolean => SPACE.includes(name);

/**
 * The assignment's parameter id (a select value): NO_PARAM for none or anything its kind (assignKind) cannot drive;
 * any *_space id → hall_space's id.
 */
export function assignValue(params: ParamTable, info: ParamInfo, code: number): number {
  const v = Math.round(fromCode(info, code));
  const p = params[v];
  if (!p || !fits(assignKind(info.name), p)) return NO_PARAM;
  return isSpace(p.name) ? (paramNamed(params, "hall_space")?.id ?? v) : v;
}

/** Each slot's driven parameter (index = slot); undefined = none or not yet dumped. */
export type Slots = readonly (ParamInfo | undefined)[];

/**
 * Each slot's driven parameter, as params.h ResolveSlot (Space → SPACE[reverb_algo]); the pedal slot only when the
 * pedal has the jack (`pedal`: a BurningBungalow), as param_store.h.
 */
export function slotParams(params: ParamTable, codeOf: CodeOf, pedal: boolean): Slots {
  const algoInfo = paramNamed(params, "reverb_algo");
  const algoCode = algoInfo && codeOf(algoInfo.id);
  const algo = algoInfo && algoCode !== undefined ? Math.round(fromCode(algoInfo, algoCode)) : 1;
  const space = paramNamed(params, SPACE[algo] ?? "hall_space");
  return Array.from({ length: SLOTS }, (_, s) => {
    if (s === PEDAL_SLOT && !pedal) return undefined;
    const info = paramNamed(params, slotName(s));
    const code = info && codeOf(info.id);
    if (!info || code === undefined) return undefined;
    const p = params[assignValue(params, info, code)];
    return p && isSpace(p.name) ? space : p;
  });
}

/** In slotParams' result: the knob (1-6) whose primary drives id, the lowest knob if several; undefined if none. */
function primaryIn(slots: Slots, id: number): number | undefined {
  const k = slots.slice(0, KNOBS).findIndex((p) => p?.id === id);
  return k < 0 ? undefined : k + 1;
}

/** The parameter assignment `name` drives (undefined = none or not yet dumped); without the assignment in the table
 * (firmware older than the switch assignments) the parameter whose factory control is `control`, if any. */
function assigned(
  params: ParamTable,
  codeOf: CodeOf,
  name: string,
  control: number | undefined,
): ParamInfo | undefined {
  const info = paramNamed(params, name);
  if (!info) return control === undefined ? undefined : params.find((p) => p?.control === control);
  const code = codeOf(info.id);
  return code === undefined ? undefined : params[assignValue(params, info, code)];
}

/** Each switch's parameter (index = switch 0..count-1), as params.h ResolveEnum; undefined = none or not yet dumped. */
export const switchParams = (params: ParamTable, codeOf: CodeOf, count: number): (ParamInfo | undefined)[] =>
  Array.from({ length: count }, (_, t) => assigned(params, codeOf, switchName(t), t < 3 ? CONTROL.sw1 + t : undefined));

/** The parameter an FS2 tap steps, as params.h ResolveEnum; undefined = none or not yet dumped. */
export const fs2Param = (params: ParamTable, codeOf: CodeOf): ParamInfo | undefined =>
  assigned(params, codeOf, FS2_ASSIGN, CONTROL.fs2);

/** What the pedal's controls drive now. */
export interface Controls {
  /** Each knob slot's and the pedal's parameter (slotParams). */
  slots: Slots;
  /** Each switch's parameter, index 0..2 or 0..3 = SW1-SW3 or SW1-SW4 (switchParams). */
  switches: readonly (ParamInfo | undefined)[];
  /** The FS2 tap's parameter (fs2Param). */
  fs2: ParamInfo | undefined;
}
/** What board's controls drive (board: the Identity board byte, null while unknown). */
export const controlsOf = (params: ParamTable, codeOf: CodeOf, board: number | null): Controls => ({
  slots: slotParams(params, codeOf, isBurningBungalow(board)),
  switches: switchParams(params, codeOf, switchCount(board)),
  fs2: fs2Param(params, codeOf),
});
/** A control that sets its parameter at power-up and holds an editor write until it moves. */
export type ControlMark = { kind: "knob"; n: number } | { kind: "pedal" } | { kind: "switch"; n: number };
/** The control that owns id: the lowest knob whose primary drives it, else the pedal, else the lowest switch. */
export function controlMark(c: Controls, id: number): ControlMark | undefined {
  const k = primaryIn(c.slots, id);
  if (k !== undefined) return { kind: "knob", n: k };
  if (c.slots[PEDAL_SLOT]?.id === id) return { kind: "pedal" };
  const t = c.switches.findIndex((p) => p?.id === id);
  return t < 0 ? undefined : { kind: "switch", n: t + 1 };
}

/** The Delay tab's pages, whose rows' places need no page name. */
const DELAY_PAGES: ReadonlySet<PageId> = new Set(["delay", ...DELAY_TABS]);

/** Each laid-out row's place: name → "<section> · <row>" on the Delay tab's pages and in a section titled as its
 * page, "<page> <section> · <row>" elsewhere. */
const PLACE = new Map(
  PAGES.flatMap((pg) =>
    pg.sections.flatMap((sec) =>
      sec.rows.map((r) => {
        const place = `${sec.title} · ${r.label}`;
        return [r.name, DELAY_PAGES.has(pg.id) || sec.title === pg.label ? place : `${pg.label} ${place}`] as const;
      }),
    ),
  ),
);

/** Labels of the parameters with no layout row that a switch or FS2 can drive. */
const FIXED_LABEL: Record<string, string> = {
  bypass: "Bypass",
  delay_sos: "Sound on sound",
  preset: "Preset (next stored)",
};

/** A parameter's place in the layout (layout.ts PAGES): "<section> · <row>" or "<page> <section> · <row>"; bypass
 * and delay_sos by name; else its parameter name. */
export const placeLabel = (name: string): string => PLACE.get(name) ?? FIXED_LABEL[name] ?? name;

/** "None", "Space (active reverb)", else the parameter's place (placeLabel). */
export function assignLabel(name: string): string {
  if (name === "") return "None";
  if (isSpace(name)) return "Space (active reverb)";
  return placeLabel(name);
}

export interface AssignGroup {
  label: string;
  options: { id: number; label: string }[];
}

/**
 * The options of an assignment of `kind`: first group "" = [None] (knobs: and Space (active reverb)); then one group
 * per layout page with rows of that kind, in layout order, except *_space, labelled by assignLabel; last "Other",
 * the parameters of that kind with no layout row (bypass, delay_sos), if any.
 */
export function assignGroups(params: ParamTable, kind: AssignKind): AssignGroup[] {
  const hallSpace = kind === "knob" ? paramNamed(params, "hall_space") : undefined;
  const first: AssignGroup = {
    label: "",
    options: [
      { id: NO_PARAM, label: assignLabel("") },
      ...(hallSpace ? [{ id: hallSpace.id, label: assignLabel(hallSpace.name) }] : []),
    ],
  };
  const pages = PAGES.map((pg) => ({
    label: pg.label,
    options: pg.sections.flatMap((sec) =>
      sec.rows.flatMap((r) => {
        const p = paramNamed(params, r.name);
        return p && fits(kind, p) && !isSpace(p.name) ? [{ id: p.id, label: assignLabel(p.name) }] : [];
      }),
    ),
  }));
  const other: AssignGroup = {
    label: "Other",
    options: params.flatMap((p) =>
      p && fits(kind, p) && !PLACE.has(p.name) ? [{ id: p.id, label: assignLabel(p.name) }] : [],
    ),
  };
  return [first, ...pages.filter((g) => g.options.length > 0), ...(other.options.length > 0 ? [other] : [])];
}
