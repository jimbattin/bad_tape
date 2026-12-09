// Where each saveable parameter sits in the editor: tabs of sections of rows, after the pedal's parameter table
// (daisy/src/params.h; layout.test.ts checks every saveable parameter of docs/MIDI.md appears exactly once). The
// Delay and Reverb tabs hold the settings every type or algorithm shares, then one sub-tab per value of the enum that
// selects it (delay_type's types, reverb_algo's algorithms). A saveable parameter missing here still shows, in the
// "Other" section of its group's page (unplacedRows).
import { BOARD, GROUP, type ParamInfo } from "./protocol";

export type TabId = "delay" | "reverb" | "eq" | "controls" | "signal" | "presets" | "log";
/** The Delay tab's sub-tabs, one per delay type. */
export type DelayTypeId = "bbd" | "tape" | "digital";
/** The Reverb tab's sub-tabs, one per algorithm. */
export type AlgoId = "plate" | "hall" | "canyon";
export type SubId = DelayTypeId | AlgoId;
/** A page of sections: a tab's own, or one of its sub-tabs. */
export type PageId = TabId | SubId;

export interface RowDef {
  /** The parameter's name (params.h). */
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
  /** Shown only on a pedal whose Identity board byte is one of these (protocol.ts BOARD); hidden while the board is
   * unknown. */
  boards?: readonly number[];
}

/** An enum parameter's condition: it has one of `values` (`not`: none of them). */
export interface ParamIs {
  name: string;
  values: readonly number[];
  not?: boolean;
}

/** The row's idleWhen `why` while every condition holds; undefined while one fails or its value is unknown. */
export function idleReason(c: RowDef, value: (name: string) => number | undefined): string | undefined {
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

/** A tab's sub-tabs, one per value of an enum parameter, in its value order. */
export interface SubTabs {
  /** The enum whose value is the index of the sub-tab the pedal runs. */
  param: string;
  /** The sub-tab list's accessible name. */
  label: string;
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

/** The algorithm sub-tabs in `reverb_algo` order (params.h: 0 plate, 1 hall, 2 canyon). */
export const ALGO_TABS = ["plate", "hall", "canyon"] as const satisfies readonly AlgoId[];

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
      { title: "Reverb", rows: [row("reverb_algo", "Algorithm"), row("routing", "Input"), row("reverb_mix", "Mix")] },
      {
        title: "Gate",
        rows: [
          row("plate_gate", "Plate"),
          row("hall_gate", "Hall"),
          row("canyon_gate", "Canyon"),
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
          label: "Plate",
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
          label: "Hall",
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
          id: "canyon",
          label: "Canyon",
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
      { title: "Expression pedal", boards: [BOARD.burningBungalow], rows: [row("pedal_assign", "Parameter")] },
      {
        title: "MIDI IN",
        boards: [BOARD.burningBungalow],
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
        boards: [BOARD.hothouse, BOARD.burningBungalow],
        rows: [{ name: "out_r", label: "Out R", menu: true }],
      },
    ],
  },
  { id: "presets", label: "Presets", sections: [{ title: "Recall", rows: [row("preset_glide", "Glide")] }] },
  { id: "log", label: "Log", sections: [] },
];

/** Every page, each tab's before its sub-tabs, in tab order. */
export const PAGES: readonly PageDef[] = TABS.flatMap((t) => [t, ...(t.subs?.pages ?? [])]);

/** A page's label: its tab or sub-tab's. */
export const pageLabel = (id: PageId): string => PAGES.find((p) => p.id === id)?.label ?? id;

/** A section's element id, the target of the signal flow's jumps. */
export const sectionId = (page: PageId, title: string): string =>
  `sec-${page}-${title.toLowerCase().replace(/[^a-z0-9]+/g, "-")}`;

/** Every laid-out row, in page order. */
export const ROWS: readonly RowDef[] = PAGES.flatMap((p) => p.sections.flatMap((s) => s.rows));
const PLACED = new Set(ROWS.map((r) => r.name));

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
};

/** Saveable parameters the layout does not place, by their group's page, labelled with their name. */
export function unplacedRows(saveable: readonly ParamInfo[]): Map<PageId, RowDef[]> {
  const byPage = new Map<PageId, RowDef[]>();
  for (const p of saveable) {
    if (PLACED.has(p.name)) continue;
    const page = PAGE_OF_GROUP[p.group] ?? "delay";
    const rows = byPage.get(page) ?? [];
    rows.push({ name: p.name, label: p.name });
    byPage.set(page, rows);
  }
  return byPage;
}
