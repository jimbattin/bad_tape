// Where each saveable parameter sits in the editor: tabs of sections of rows, after the pedal's parameter table
// (daisy/src/params.h; layout.test.ts checks every saveable parameter of docs/MIDI.md appears exactly once). A
// saveable parameter missing here still shows, in the "Other" section of its group's tab (unplacedRows).
import { BOARD, GROUP, type ParamInfo } from "./protocol";

export type TabId = "delay" | "plate" | "hall" | "canyon" | "eq" | "knobs" | "signal" | "log";

export interface RowDef {
  /** The parameter's name (params.h). */
  name: string;
  label: string;
  /** The reverb's Space macro (a `*_space` parameter) that writes this one when Space changes. */
  link?: string;
  /** An 8-bit mask: one toggle button per bit (BitMask). */
  mask?: boolean;
  /** A MIDI channel, 0 omni or 1-16: ChannelSelect. */
  channel?: boolean;
  /** An enum shown as a menu (ParamRow menu): its labels are too long for choice buttons. */
  menu?: boolean;
  /** An enum's option names, overriding its unit's (enumLabels): shown as a menu. */
  options?: string[];
}

export interface SectionDef {
  title: string;
  rows: RowDef[];
  /** The section is in use while this enum parameter has this value; otherwise it is dimmed. */
  activeWhen?: { name: string; value: number };
  /** Shown only on a pedal whose Identity board byte is this (protocol.ts BOARD). */
  board?: number;
}

interface TabDef {
  id: TabId;
  label: string;
  sections: SectionDef[];
}

const row = (name: string, label: string, link?: string): RowDef => ({ name, label, link });
/** `prefix` 1..n as rows labelled "<label> i". */
const numbered = (prefix: string, label: string, n: number): RowDef[] =>
  Array.from({ length: n }, (_, i) => row(`${prefix}_${i + 1}`, `${label} ${i + 1}`));

const EQ_ON = { name: "eq_enable", value: 1 };

/** reverb_gate_sync's options: 0 the ms hold, 1-32 sixteenths of the MIDI clock's beat. */
export const GATE_SYNC_OPTIONS = [
  "Off (ms hold)",
  ...Array.from({ length: 32 }, (_, i) => `${i + 1}/16 (${(i + 1) / 4} beat${i + 1 === 4 ? "" : "s"})`),
];

/** The reverb tabs in `reverb_algo` order (params.h: 0 plate, 1 hall, 2 canyon). */
export const ALGO_TABS = ["plate", "hall", "canyon"] as const satisfies readonly TabId[];

export const TABS: TabDef[] = [
  {
    id: "delay",
    label: "Delay",
    sections: [
      {
        title: "Delay",
        rows: [
          row("delay_mix", "Mix"),
          row("delay_time", "Time"),
          row("delay_feedback", "Feedback"),
          row("delay_color", "Color"),
        ],
      },
      { title: "Reverb", rows: [row("reverb_mix", "Mix"), row("routing", "Input")] },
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
      {
        title: "Reverb gate",
        rows: [
          row("reverb_gate_threshold", "Threshold"),
          row("reverb_gate_hold", "Hold"),
          { name: "reverb_gate_sync", label: "Clock hold", options: GATE_SYNC_OPTIONS },
          row("reverb_gate_release", "Release"),
        ],
      },
      {
        title: "Bucket brigade",
        activeWhen: { name: "delay_type", value: 0 },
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
      {
        title: "Tape",
        activeWhen: { name: "delay_type", value: 1 },
        rows: [
          row("delay_tape_scope", "Colors"),
          row("delay_tape_duck", "Ducking"),
          row("delay_tape_wow", "Wow"),
          row("delay_tape_flutter", "Flutter"),
          row("delay_tape_drive", "Drive"),
          row("delay_tape_tone", "Tone"),
          row("delay_tape_bump", "Head bump"),
          row("delay_tape_hiss", "Hiss"),
          row("delay_tape_dropouts", "Dropouts"),
        ],
      },
      {
        title: "Digital",
        activeWhen: { name: "delay_type", value: 2 },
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
          { name: "delay_crush_mask", label: "Invert mask", mask: true },
        ],
      },
    ],
  },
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
      { title: "Gate", rows: [row("plate_gate", "Gate")] },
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
      { title: "Gate", rows: [row("hall_gate", "Gate")] },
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
      { title: "Gate", rows: [row("canyon_gate", "Gate")] },
    ],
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
    id: "knobs",
    label: "Knobs",
    sections: [
      ...[1, 2, 3, 4, 5, 6].map((k) => ({
        title: `Knob ${k}`,
        rows: [row(`knob_${k}_primary`, "Primary"), row(`knob_${k}_secondary`, "FS2")],
      })),
      { title: "Expression pedal", board: BOARD.burningBungalow, rows: [row("pedal_assign", "Parameter")] },
      {
        title: "MIDI IN",
        board: BOARD.burningBungalow,
        rows: [{ name: "midi_in_channel", label: "Channel", channel: true }],
      },
    ],
  },
  {
    id: "signal",
    label: "Signal",
    sections: [{ title: "Outputs", rows: [{ name: "out_r", label: "Out R", menu: true }] }],
  },
  { id: "log", label: "Log", sections: [] },
];

/** A section's element id, the target of the signal flow's jumps. */
export const sectionId = (tab: TabId, title: string): string =>
  `sec-${tab}-${title.toLowerCase().replace(/[^a-z0-9]+/g, "-")}`;

/** Every laid-out row, in tab order. */
export const ROWS: readonly RowDef[] = TABS.flatMap((t) => t.sections.flatMap((s) => s.rows));
const PLACED = new Set(ROWS.map((r) => r.name));

/** The tab of a group's parameters that the layout does not place. */
const TAB_OF_GROUP: Record<number, TabId> = {
  [GROUP.global]: "delay",
  [GROUP.delay]: "delay",
  [GROUP.hall]: "hall",
  [GROUP.plate]: "plate",
  [GROUP.canyon]: "canyon",
  [GROUP.eq]: "eq",
  [GROUP.knobs]: "knobs",
  [GROUP.midi]: "knobs",
};

/** Saveable parameters the layout does not place, by their group's tab, labelled with their name. */
export function unplacedRows(saveable: readonly ParamInfo[]): Map<TabId, RowDef[]> {
  const byTab = new Map<TabId, RowDef[]>();
  for (const p of saveable) {
    if (PLACED.has(p.name)) continue;
    const tab = TAB_OF_GROUP[p.group] ?? "delay";
    const rows = byTab.get(tab) ?? [];
    rows.push({ name: p.name, label: p.name });
    byTab.set(tab, rows);
  }
  return byTab;
}
