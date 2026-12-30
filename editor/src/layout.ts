// Where each saveable parameter sits in the editor: tabs of sections of rows, after the pedal's parameter table
// (daisy/src/params.h; layout.test.ts checks every saveable parameter of docs/MIDI.md appears exactly once). The
// Delay and Reverb tabs hold the settings every type or algorithm shares, then one sub-tab per value of the enum that
// selects it (delay_type's types, reverb_algo's algorithms). A saveable parameter missing here still shows, in the
// "Other" section of its group's page (unplacedRows).
import { BOARD, GROUP, type ParamInfo, PEDAL_BOARDS } from "./protocol";
import { ALGO_IDS, ALGO_LABEL, type AlgoId, type AlgoPicks, offeredAlgos, positionAlgos, runningAlgo } from "./reverbs";
import type { ParamTable } from "./values";

export type TabId = "delay" | "reverb" | "eq" | "controls" | "signal" | "presets" | "log";
/** The Delay tab's sub-tabs, one per delay type. */
type DelayTypeId = "bbd" | "tape" | "digital";
/** A sub-tab: a delay type, or an algorithm a reverb_algo position runs. */
export type SubId = DelayTypeId | AlgoId;
/** A page of sections: a tab's own, or one of its sub-tabs. */
export type PageId = TabId | SubId;

export interface RowDef {
  name: string;
  label: string;
  /** The reverb's Space macro (a `*_space` parameter) that writes this one when Space changes. */
  link?: string;
  /** A MIDI channel, 0 omni or 1-16: ChannelSelect. */
  channel?: boolean;
  /** An enum shown as a menu (ParamRow menu): its labels are too long for choice buttons. */
  menu?: boolean;
  /** An enum's option names, overriding its unit's (enumLabels): shown as a menu. */
  options?: string[];
  /** A mask whose bits act only while an enum parameter has one of these values (`bits`, default every bit): their
   * toggles are disabled otherwise, titled `why`. */
  maskWhen?: { name: string; values: readonly number[]; bits?: number; why: string };
  /** The parameter does nothing while every condition holds: the row is dimmed but stays editable, titled `why`. */
  idleWhen?: { all: readonly ParamIs[]; why: string };
  /** The parameter is this algorithm's (its gate): dimmed like idleWhen while no reverb_algo position runs it. */
  algo?: AlgoId;
  /** Shown only on a pedal whose Identity board byte is one of these (protocol.ts BOARD); hidden while the board is
   * unknown. */
  boards?: readonly number[];
}

/** An enum parameter's condition: it has one of `values` (`not`: none of them). */
interface ParamIs {
  name: string;
  values: readonly number[];
  not?: boolean;
}

/** The row's idleWhen `why` while every condition holds, or while its `algo` is in none of `positions` (the
 * algorithms the reverb_algo positions run: positionAlgos); undefined while one fails or its value is unknown. */
export function idleReason(
  c: RowDef,
  value: (name: string) => number | undefined,
  positions: readonly AlgoId[] = [],
): string | undefined {
  if (c.algo && positions.length > 0 && !positions.includes(c.algo))
    return `${ALGO_LABEL[c.algo]} not selected for Down, Middle or Up`;
  const w = c.idleWhen;
  if (!w) return undefined;
  for (const cond of w.all) {
    const v = value(cond.name);
    if (v === undefined || cond.values.includes(v) === Boolean(cond.not)) return undefined;
  }
  return w.why;
}

export interface SectionDef {
  title: string;
  rows: RowDef[];
  /** The section is in use while this enum parameter has this value; otherwise it is dimmed. */
  activeWhen?: { name: string; value: number };
  /** Shown only on a pedal whose Identity board byte is one of these (protocol.ts BOARD); hidden while the board is
   * unknown. */
  boards?: readonly number[];
}

export interface PageDef<T extends PageId = PageId> {
  id: T;
  label: string;
  sections: SectionDef[];
}

/** A tab's sub-tabs, one per value of an enum parameter (subPages: in its value order). */
export interface SubTabs {
  /** The enum whose value is the index of the sub-tab the pedal runs. */
  param: string;
  /** The sub-tab list's accessible name. */
  label: string;
  /** Every sub-tab page; subPages gives the ones the pedal runs, in the enum's value order. */
  pages: PageDef<SubId>[];
}

export interface TabDef extends PageDef<TabId> {
  /** Sub-tabs shown under the tab's own sections, which they share. */
  subs?: SubTabs;
}

const row = (name: string, label: string, link?: string): RowDef => ({ name, label, link });
/** `prefix` 1..n as rows labelled "<label> i". */
const numbered = (prefix: string, label: string, n: number): RowDef[] =>
  Array.from({ length: n }, (_, i) => row(`${prefix}_${i + 1}`, `${label} ${i + 1}`));

const EQ_ON = { name: "eq_enable", value: 1 };
/** The tape's four-head models (Multivox, Binson): head 4 acts only there. */
const FOUR_HEADS = { name: "delay_tape_spacing", values: [2, 3], why: "Multivox and Binson models only" };
/** The tape's Multivox model: the Repeat heads act only there. */
const MULTIVOX = { name: "delay_tape_spacing", values: [2], why: "Multivox model only" };
/** The tape's Binson model (an Echorec drum): no wow, flutter or dropouts; its drum mode picks the loop's heads. */
const BINSON: ParamIs = { name: "delay_tape_spacing", values: [3] };
const BINSON_DRUM = { all: [BINSON], why: "Binson model: the drum has no wow, flutter or dropouts" };

/** reverb_gate_sync's options: 0 the ms hold, 1-32 sixteenths of the MIDI clock's beat. */
const GATE_SYNC_OPTIONS = [
  "Off (ms hold)",
  ...Array.from({ length: 32 }, (_, i) => `${i + 1}/16 (${(i + 1) / 4} beat${i + 1 === 4 ? "" : "s"})`),
];

/** delay_crush_glitch_beats' options: 0 off, 1-64 beats of the MIDI clock between glitches. */
const GLITCH_BEATS_OPTIONS = ["Off", ...Array.from({ length: 64 }, (_, i) => `Every ${i + 1} beat${i ? "s" : ""}`)];

/** delay_crush_glitch_length's options: 0 the Shortest-Longest ms range, 1-8 beats of the MIDI clock. */
const GLITCH_LENGTH_OPTIONS = [
  "Shortest–Longest",
  ...Array.from({ length: 8 }, (_, i) => `${i + 1} beat${i ? "s" : ""}`),
];

/** The delay type sub-tabs in `delay_type` order (params.h: 0 bbd, 1 tape, 2 digital). */
export const DELAY_TABS = ["bbd", "tape", "digital"] as const satisfies readonly DelayTypeId[];

export const TABS: TabDef[] = [
  {
    id: "delay",
    label: "Delay",
    sections: [
      {
        title: "Delay",
        rows: [
          row("delay_mode", "Direction"),
          row("delay_type", "Type"),
          row("delay_mix", "Mix"),
          row("delay_time", "Time"),
          {
            ...row("delay_feedback", "Feedback"),
            idleWhen: {
              all: [{ name: "delay_type", values: [1] }, BINSON, { name: "delay_tape_binson_mode", values: [0] }],
              why: "Tape Binson model in Echo drum mode: nothing feeds back",
            },
          },
          row("delay_color", "Color"),
        ],
      },
      {
        title: "Sound on sound",
        rows: [
          row("delay_sos_mode", "Mode"),
          row("delay_sos_length", "Length"),
          row("delay_sos_ratio", "501 head"),
          row("delay_sos_feedback", "Overdub keep"),
          row("delay_sos_level", "Level"),
        ],
      },
      {
        title: "Ducking",
        rows: [
          row("delay_duck_threshold", "Threshold"),
          row("delay_duck_depth", "Depth"),
          row("delay_duck_release", "Release"),
        ],
      },
    ],
    subs: {
      param: "delay_type",
      label: "Delay types",
      pages: [
        {
          id: "bbd",
          label: "BBD",
          sections: [
            {
              title: "Bucket brigade",
              rows: [
                row("delay_bbd_scope", "Colors"),
                row("delay_bbd_duck", "Ducking"),
                row("delay_bbd_stages", "Stages"),
                row("delay_bbd_tone", "Tone"),
                row("delay_bbd_drive", "Drive"),
                row("delay_bbd_noise", "Noise"),
                row("delay_bbd_clock", "Clock"),
                row("delay_bbd_mod_rate", "Mod rate"),
                row("delay_bbd_mod_depth", "Mod depth"),
              ],
            },
          ],
        },
        {
          id: "tape",
          label: "Tape",
          sections: [
            {
              title: "Tape",
              rows: [
                row("delay_tape_scope", "Colors"),
                row("delay_tape_duck", "Ducking"),
                { ...row("delay_tape_wow", "Wow"), idleWhen: BINSON_DRUM },
                { ...row("delay_tape_flutter", "Flutter"), idleWhen: BINSON_DRUM },
                row("delay_tape_drive", "Drive"),
                row("delay_tape_tone", "Tone"),
                row("delay_tape_bump", "Head bump"),
                row("delay_tape_hiss", "Hiss"),
                { ...row("delay_tape_dropouts", "Dropouts"), idleWhen: BINSON_DRUM },
              ],
            },
            {
              title: "Heads",
              rows: [
                { name: "delay_tape_spacing", label: "Model", menu: true },
                { ...row("delay_tape_heads", "Playback heads"), maskWhen: { ...FOUR_HEADS, bits: 0b1000 } },
                { ...row("delay_tape_repeat_heads", "Repeat heads"), maskWhen: MULTIVOX },
                {
                  ...row("delay_tape_binson_mode", "Drum Mode"),
                  idleWhen: { all: [{ ...BINSON, not: true }], why: "Binson model only" },
                },
              ],
            },
          ],
        },
        {
          id: "digital",
          label: "Digital",
          sections: [
            {
              title: "Digital",
              rows: [
                row("delay_crush_scope", "Colors"),
                row("delay_crush_duck", "Ducking"),
                row("delay_crush_drive", "Drive"),
                row("delay_crush_rate", "Hold rate"),
                row("delay_crush_aa", "Anti-alias"),
                row("delay_crush_tone", "Tone"),
                row("delay_crush_open", "Open filters"),
                row("delay_crush_clock", "Clock follows time"),
                row("delay_crush_wrap", "Wrap"),
                row("delay_crush_bits", "Bit invert"),
                row("delay_crush_mask", "Invert mask"),
              ],
            },
            {
              title: "Glitch",
              rows: [
                row("delay_crush_glitch_sync", "Starts on"),
                row("delay_crush_glitch_rate", "Rate"),
                { name: "delay_crush_glitch_beats", label: "Beats", options: GLITCH_BEATS_OPTIONS },
                { name: "delay_crush_glitch_length", label: "Length", options: GLITCH_LENGTH_OPTIONS },
                row("delay_crush_glitch_min_time", "Shortest"),
                row("delay_crush_glitch_max_time", "Longest"),
                row("delay_crush_glitch_min_color", "Color from"),
                row("delay_crush_glitch_max_color", "Color to"),
                row("delay_crush_glitch_ramp", "Ramp"),
              ],
            },
          ],
        },
      ],
    },
  },
  {
    id: "reverb",
    label: "Reverb",
    sections: [
      {
        title: "Reverb",
        rows: [
          row("reverb_algo", "Algorithm"),
          { ...row("reverb_down", "Down"), menu: true },
          { ...row("reverb_mid", "Middle"), menu: true },
          { ...row("reverb_up", "Up"), menu: true },
          row("routing", "Input"),
          row("reverb_mix", "Mix"),
        ],
      },
      {
        title: "Gate",
        rows: [
          ...ALGO_IDS.map((a): RowDef => ({ ...row(`${a}_gate`, ALGO_LABEL[a]), algo: a })),
          row("reverb_gate_threshold", "Threshold"),
          row("reverb_gate_hold", "Hold"),
          { name: "reverb_gate_sync", label: "Clock hold", options: GATE_SYNC_OPTIONS },
          row("reverb_gate_release", "Release"),
        ],
      },
    ],
    subs: {
      param: "reverb_algo",
      label: "Reverb algorithms",
      pages: [
        {
          id: "plate",
          label: ALGO_LABEL.plate,
          sections: [
            {
              title: "Decay",
              rows: [
                row("plate_mid_decay", "Mid decay", "plate_space"),
                row("plate_lf_decay", "LF decay", "plate_space"),
                row("plate_crossover", "Crossover"),
                row("plate_treble_decay", "Treble decay"),
                row("plate_hf_bandwidth", "HF bandwidth"),
              ],
            },
            {
              title: "Space",
              rows: [
                row("plate_space", "Macro"),
                row("plate_size", "Size", "plate_space"),
                row("plate_depth", "Depth", "plate_space"),
                row("plate_predelay", "Predelay"),
                row("plate_diffusion", "Diffusion"),
                row("plate_definition", "Definition"),
                row("plate_chorus", "Chorus"),
                row("plate_decay_opt", "Decay opt"),
              ],
            },
            {
              title: "Stop",
              rows: [
                row("plate_stop_decay", "Stop decay"),
                row("plate_lf_stop_decay", "LF stop decay"),
                row("plate_mid_stop_decay", "Mid stop decay"),
                row("plate_stop_delay", "Stop delay"),
              ],
            },
          ],
        },
        {
          id: "hall",
          label: ALGO_LABEL.hall,
          sections: [
            {
              title: "Decay",
              rows: [
                row("hall_rt_mid", "RT mid", "hall_space"),
                row("hall_bass_mult", "Bass mult"),
                row("hall_crossover", "Crossover"),
                row("hall_rt_hf_cut", "RT HF cut"),
                row("hall_hf_cutoff", "HF cutoff"),
              ],
            },
            {
              title: "Space",
              rows: [
                row("hall_space", "Macro"),
                row("hall_size", "Size", "hall_space"),
                row("hall_shape", "Shape", "hall_space"),
                row("hall_spread", "Spread", "hall_space"),
                row("hall_diffusion", "Diffusion"),
                row("hall_predelay", "Predelay"),
              ],
            },
            {
              title: "Motion & output",
              rows: [row("hall_spin", "Spin"), row("hall_wander", "Wander"), row("hall_output_shelf", "Output shelf")],
            },
            {
              title: "Echoes",
              rows: [...numbered("hall_echo_level", "Level", 4), ...numbered("hall_echo_delay", "Delay", 4)],
            },
          ],
        },
        {
          id: "rmx",
          label: ALGO_LABEL.rmx,
          sections: [
            {
              title: "Decay",
              rows: [row("rmx_decay", "Decay", "rmx_space"), row("rmx_hi", "HI"), row("rmx_lo", "LO")],
            },
            {
              title: "Space",
              rows: [row("rmx_space", "Macro"), row("rmx_size", "Size", "rmx_space"), row("rmx_predelay", "Predelay")],
            },
            { title: "Character", rows: [row("rmx_grit", "Grit")] },
          ],
        },
        {
          id: "massive",
          label: ALGO_LABEL.massive,
          sections: [
            {
              title: "Decay",
              rows: [
                row("massive_decay", "Decay", "massive_space"),
                row("massive_hf_damping", "HF damping"),
                row("massive_hf_bandwidth", "HF bandwidth"),
              ],
            },
            { title: "Space", rows: [row("massive_space", "Macro"), row("massive_predelay", "Predelay")] },
            { title: "Character", rows: [row("massive_detune", "Detune")] },
            {
              title: "Units",
              rows: [
                row("massive_level_a", "Hall"),
                row("massive_level_b", "Large plate"),
                row("massive_level_c", "Large room"),
                row("massive_level_d", "Small room"),
              ],
            },
          ],
        },
        {
          id: "canyon",
          label: ALGO_LABEL.canyon,
          sections: [
            {
              title: "Master",
              rows: [
                row("canyon_space", "Space macro"),
                row("canyon_feedback", "Feedback", "canyon_space"),
                row("canyon_feedback_invert", "Invert"),
                row("canyon_master_delay", "Delay", "canyon_space"),
                row("canyon_master_rate", "Rate"),
                row("canyon_master_depth", "Depth", "canyon_space"),
                row("canyon_glide_rate", "Glide rate"),
                row("canyon_delay_gliding", "Gliding"),
              ],
            },
            {
              title: "Levels",
              rows: [row("canyon_mix", "Mix"), row("canyon_in_trim", "In trim"), row("canyon_out_trim", "Out trim")],
            },
            {
              title: "Lines",
              rows: [
                ...numbered("canyon_delay", "Delay", 6),
                ...numbered("canyon_rate", "Rate", 6),
                ...numbered("canyon_depth", "Depth", 6),
              ],
            },
          ],
        },
        {
          id: "flange",
          label: ALGO_LABEL.flange,
          sections: [
            {
              title: "Master",
              rows: [
                row("flange_space", "Space macro"),
                row("flange_feedback", "Feedback", "flange_space"),
                row("flange_master_delay", "Delay"),
                row("flange_master_rate", "Rate"),
                row("flange_master_depth", "Depth", "flange_space"),
                row("flange_glide_rate", "Glide rate"),
                row("flange_delay_gliding", "Gliding"),
              ],
            },
            {
              title: "Levels",
              rows: [
                row("flange_mix", "Mix"),
                row("flange_in_trim", "In trim"),
                row("flange_out_trim", "Out trim", "flange_space"),
              ],
            },
            {
              title: "Lines",
              rows: [
                ...numbered("flange_delay", "Delay", 6).map((r) =>
                  r.name === "flange_delay_5" ? { ...r, link: "flange_space" } : r,
                ),
                ...numbered("flange_rate", "Rate", 6),
                ...numbered("flange_depth", "Depth", 6),
              ],
            },
          ],
        },
        {
          id: "bloom",
          label: ALGO_LABEL.bloom,
          sections: [
            { title: "Decay", rows: [row("bloom_decay", "Decay", "bloom_space"), row("bloom_damping", "Damping")] },
            {
              title: "Space",
              rows: [
                row("bloom_space", "Macro"),
                row("bloom_size", "Size", "bloom_space"),
                row("bloom_predelay", "Predelay"),
              ],
            },
            { title: "Input", rows: [row("bloom_bandwidth", "Bandwidth")] },
          ],
        },
        {
          id: "abyss",
          label: ALGO_LABEL.abyss,
          sections: [
            {
              title: "Space",
              rows: [
                row("abyss_space", "Macro"),
                row("abyss_size_a", "Size A", "abyss_space"),
                row("abyss_size_b", "Size B", "abyss_space"),
              ],
            },
            {
              title: "Diffusion",
              rows: [
                row("abyss_diff_a", "Diffusion A", "abyss_space"),
                row("abyss_diff_b", "Diffusion B", "abyss_space"),
              ],
            },
            {
              title: "Motion",
              rows: [
                row("abyss_depth_a", "Depth A", "abyss_space"),
                row("abyss_depth_b", "Depth B", "abyss_space"),
                row("abyss_rate", "Rate", "abyss_space"),
                row("abyss_spread", "Spread"),
                row("abyss_glide", "Glide"),
              ],
            },
            { title: "Tone", rows: [row("abyss_hicut", "High cut")] },
          ],
        },
      ],
    },
  },
  {
    id: "eq",
    label: "EQ",
    sections: [
      { title: "Stage", rows: [row("eq_enable", "EQ"), row("eq_position", "Position")] },
      { title: "Low shelf", activeWhen: EQ_ON, rows: [row("eq_low_gain", "Gain"), row("eq_low_freq", "Freq")] },
      ...[1, 2, 3].map((n) => ({
        title: `Mid ${n}`,
        activeWhen: EQ_ON,
        rows: [row(`eq_mid_gain_${n}`, "Gain"), row(`eq_mid_freq_${n}`, "Freq"), row(`eq_mid_q_${n}`, "Q")],
      })),
      { title: "High shelf", activeWhen: EQ_ON, rows: [row("eq_high_gain", "Gain"), row("eq_high_freq", "Freq")] },
    ],
  },
  {
    id: "controls",
    label: "Controls",
    sections: [
      ...[1, 2, 3, 4, 5, 6].map((k) => ({
        title: `Knob ${k}`,
        rows: [row(`knob_${k}_primary`, "Primary"), row(`knob_${k}_secondary`, "FS2")],
      })),
      {
        title: "Switches",
        rows: [
          row("sw1_assign", "SW1"),
          row("sw2_assign", "SW2"),
          row("sw3_assign", "SW3"),
          { ...row("sw4_assign", "SW4"), boards: [BOARD.terrarium] },
          ...[1, 2, 3, 4].map((t) => ({ ...row(`sw${t}_positions`, `SW${t} down/up`), boards: [BOARD.terrarium] })),
        ],
      },
      { title: "Footswitch", rows: [row("fs2_assign", "FS2 tap")] },
      { title: "Expression pedal", boards: PEDAL_BOARDS, rows: [row("pedal_assign", "Parameter")] },
      {
        title: "MIDI IN",
        boards: PEDAL_BOARDS,
        rows: [{ name: "midi_in_channel", label: "Channel", channel: true }],
      },
    ],
  },
  {
    id: "signal",
    label: "Signal",
    sections: [
      {
        title: "Outputs",
        boards: [BOARD.hothouse, BOARD.burningBungalow, BOARD.funbox],
        rows: [{ name: "out_r", label: "Out R", menu: true }],
      },
    ],
  },
  { id: "presets", label: "Presets", sections: [{ title: "Recall", rows: [row("preset_glide", "Glide")] }] },
  { id: "log", label: "Log", sections: [] },
];

/** A tab's sub-tab pages in its enum's value order; for reverb_algo every algorithm the firmware offers, in ALGO_IDS
 * order (offeredAlgos, with `picks`), whether or not a position runs it. */
export function subPages(subs: SubTabs, params: ParamTable, picks: AlgoPicks = {}): readonly PageDef<SubId>[] {
  if (subs.param !== "reverb_algo") return subs.pages;
  const offered: readonly string[] = offeredAlgos(params, picks);
  return subs.pages.filter((p) => offered.includes(p.id));
}

/** The sub-tab is a reverb algorithm no reverb_algo position runs (positionAlgos, with `picks`). */
export function subUnassigned(subs: SubTabs, id: SubId, params: ParamTable, picks: AlgoPicks = {}): boolean {
  return subs.param === "reverb_algo" && !(positionAlgos(params, picks) as readonly string[]).includes(id);
}

/** The position in subPages of the sub-tab enum value `v` selects (for reverb_algo: the page of the algorithm its
 * position `v` runs); -1 if none. */
export function subIndex(subs: SubTabs, params: ParamTable, v: number, picks: AlgoPicks = {}): number {
  if (subs.param !== "reverb_algo") return v;
  const id = runningAlgo(params, v, picks);
  return subPages(subs, params, picks).findIndex((p) => p.id === id);
}

/** Every page, each tab's before its sub-tabs, in tab order. */
export const PAGES: readonly PageDef[] = TABS.flatMap((t) => [t, ...(t.subs?.pages ?? [])]);

/** A page's label: its tab or sub-tab's. */
export const pageLabel = (id: PageId): string => PAGES.find((p) => p.id === id)?.label ?? id;

/** An enum option's name as shown: the page's label when the option names a page (BBD, RMX), otherwise capitalised. */
export const optionLabel = (s: string): string =>
  PAGES.find((p) => p.id === s)?.label ?? s.charAt(0).toUpperCase() + s.slice(1);

/** A section's element id, the target of the signal flow's jumps. */
export const sectionId = (page: PageId, title: string): string =>
  `sec-${page}-${title.toLowerCase().replace(/[^a-z0-9]+/g, "-")}`;

/** Every laid-out row, in page order. */
export const ROWS: readonly RowDef[] = PAGES.flatMap((p) => p.sections.flatMap((s) => s.rows));

/** The Space macro that writes each linked parameter, by name (RowDef link). */
export const LINK_SOURCE: ReadonlyMap<string, string> = new Map(
  ROWS.flatMap((r) => (r.link ? [[r.name, r.link] as const] : [])),
);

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

/** A parameter's place in the layout: "<section> · <row>" or "<page> <section> · <row>"; bypass, delay_sos and
 * preset by name; else its parameter name. */
export const placeLabel = (name: string): string => PLACE.get(name) ?? FIXED_LABEL[name] ?? name;

/** The layout has a row for the parameter. */
export const isPlaced = (name: string): boolean => PLACE.has(name);

/** The page of a group's parameters that the layout does not place. */
const PAGE_OF_GROUP: Record<number, PageId> = {
  [GROUP.global]: "delay",
  [GROUP.delay]: "delay",
  [GROUP.hall]: "hall",
  [GROUP.plate]: "plate",
  [GROUP.canyon]: "canyon",
  [GROUP.eq]: "eq",
  [GROUP.knobs]: "controls",
  [GROUP.midi]: "controls",
  [GROUP.rmx]: "rmx",
  [GROUP.flange]: "flange",
  [GROUP.massive]: "massive",
  [GROUP.bloom]: "bloom",
  [GROUP.abyss]: "abyss",
};

/** Saveable parameters the layout does not place, by their group's page, labelled with their name. */
export function unplacedRows(saveable: readonly ParamInfo[]): Map<PageId, RowDef[]> {
  const byPage = new Map<PageId, RowDef[]>();
  for (const p of saveable) {
    if (isPlaced(p.name)) continue;
    const page = PAGE_OF_GROUP[p.group] ?? "delay";
    const rows = byPage.get(page) ?? [];
    rows.push({ name: p.name, label: p.name });
    byPage.set(page, rows);
  }
  return byPage;
}
