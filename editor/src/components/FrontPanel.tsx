import { assignLabel, type Controls, enumValues, isSpace, KNOBS } from "../controls";
import { ALGO_TABS, DELAY_TABS, pageLabel } from "../layout";
import type { ParamInfo } from "../protocol";
import { isOverridden, type State, shownAlgo, shownCode, shownParam, shownValue } from "../state";
import { codeToNorm, enumCode, enumIndex, enumLabels, formatCode, normToCode } from "../values";
import { CpuMeter } from "./CpuMeter";
import { GroupBox } from "./GroupBox";
import { Lamp } from "./Lamp";
import { Segmented } from "./Segmented";
import { Slider } from "./Slider";

interface Props {
  s: State;
  /** Date.now() of this render: local edits younger than the hold win over the pedal's value. */
  now: number;
  /** What the knob slots, the pedal, the switches and the FS2 tap drive (controls.ts controlsOf). */
  controls: Controls;
  /** Editing is possible (linked and synced). */
  enabled: boolean;
  onEdit: (id: number, code: number) => void;
}

const ALGO_LABELS = ALGO_TABS.map(pageLabel);
const TYPE_LABELS = DELAY_TABS.map(pageLabel);
const COLOR = ["BBD degrade", "Tape age", "Bitcrush"] as const;
/** The factory switch parameters' short labels and option names; other parameters use assignLabel and their unit. */
const SWITCH_LABEL: Record<string, string> = { delay_mode: "Delay", delay_type: "Type", reverb_algo: "Reverb" };
const SWITCH_OPTIONS: Record<string, readonly string[]> = {
  delay_mode: ["Reverse", "Off", "Forward"],
  delay_type: TYPE_LABELS,
  reverb_algo: ALGO_LABELS,
};

const KNOB_TITLE = "Set from the editor: the pedal holds this value until the knob moves more than 3 %";
const SWITCH_TITLE = "Set from the editor: the pedal holds this value until the switch changes position";

function EditorBadge({ title }: { title: string }) {
  return (
    <span class="badge" title={title}>
      Editor
    </span>
  );
}

/**
 * The pedal's own controls (what you see is what you get): the switches with what they set (switches on one
 * parameter share a row), FS1 and FS2 with what it taps, the six knobs with the parameters their slots drive (primary,
 * and FS2 below), the CPU load. Editing one is a MIDI write: the pedal holds it until the knob moves more than 3 % or
 * the switch changes position.
 */
export function FrontPanel({ s, now, controls, enabled, onEdit }: Props) {
  const { slots, switches, fs2 } = controls;
  const algo = shownAlgo(s, now) ?? 1;
  const delayType = Math.round(shownValue(s, "delay_type", now) ?? 1);
  const nameOf = (p: ParamInfo): string =>
    isSpace(p.name)
      ? `${ALGO_LABELS[algo] ?? "Hall"} space`
      : p.name === "delay_color"
        ? (COLOR[delayType] ?? "Tape age")
        : assignLabel(p.name);

  /** A switch row: sw names the switches (joined with "+" when several share p). */
  const switchRow = (p: ParamInfo | undefined, sw: string) => {
    if (!p) {
      return (
        <div class="pedal-row" key={sw}>
          <span>
            <span class="pedal-id">{sw}</span> None
          </span>
        </div>
      );
    }
    const label = SWITCH_LABEL[p.name] ?? assignLabel(p.name);
    const code = shownCode(s, p.id, now);
    return (
      <div class="pedal-row" key={sw}>
        <span>
          <span class="pedal-id">{sw}</span> {label}
        </span>
        <Segmented
          label={`${sw} ${label}`}
          options={SWITCH_OPTIONS[p.name] ?? enumLabels(p) ?? []}
          value={code !== undefined ? enumIndex(p, code) : -1}
          disabled={!enabled || code === undefined}
          onSelect={(i) => onEdit(p.id, enumCode(p, i))}
        />
        <span>{isOverridden(s, p.id) && <EditorBadge title={SWITCH_TITLE} />}</span>
      </div>
    );
  };
  /** One row per parameter at its lowest switch, its switches' ids joined with "+"; a switch on none has its own. */
  const switchRows = switches.flatMap((p, t) => {
    if (!p) return [switchRow(undefined, `SW${t + 1}`)];
    if (switches.findIndex((q) => q?.id === p.id) < t) return [];
    return [switchRow(p, switches.flatMap((q, u) => (q?.id === p.id ? [`SW${u + 1}`] : [])).join("+"))];
  });

  /** FS2's row when it taps something other than delay_sos: a button stepping it to its next value. */
  const fs2Row = (p: ParamInfo | undefined) => {
    const code = p && shownCode(s, p.id, now);
    return (
      <div class="pedal-row">
        <span>
          <span class="pedal-id">FS2</span> {p ? assignLabel(p.name) : "None"}
        </span>
        {p && (
          <button
            type="button"
            class="btn"
            disabled={!enabled || code === undefined}
            onClick={() => code !== undefined && onEdit(p.id, enumCode(p, (enumIndex(p, code) + 1) % enumValues(p)))}
          >
            {code !== undefined ? formatCode(p, code) : "—"}
          </button>
        )}
      </div>
    );
  };

  const knob = (k: number) => {
    const p = slots[k - 1];
    const code = p && shownCode(s, p.id, now);
    const label = p ? nameOf(p) : "None";
    const text = p && code !== undefined ? formatCode(p, code) : "—";
    const fs2Slot = slots[k - 1 + KNOBS];
    const fs2SlotCode = fs2Slot && shownCode(s, fs2Slot.id, now);
    return (
      <div key={k}>
        <div class="pedal-knob-head">
          <span class="pedal-id">K{k}</span>
          <span class="pedal-knob-name">{label}</span>
          {p && isOverridden(s, p.id) && <EditorBadge title={KNOB_TITLE} />}
          <output>{text}</output>
        </div>
        <Slider
          label={`Knob ${k} ${label}`}
          norm={code !== undefined ? codeToNorm(code) : 0}
          text={text}
          ticks
          disabled={!enabled || code === undefined}
          onNorm={(n) => p && onEdit(p.id, normToCode(n))}
          onReset={() => p && onEdit(p.id, p.defCode)}
        />
        <div class="pedal-knob-fs2">
          {fs2Slot
            ? `FS2 ${nameOf(fs2Slot)} ${fs2SlotCode !== undefined ? formatCode(fs2Slot, fs2SlotCode) : "—"}`
            : "FS2 None"}
        </div>
      </div>
    );
  };

  const fs1 = shownParam(s, "bypass", now);
  const effectOn = fs1 !== undefined && enumIndex(fs1.info, fs1.code) === 0;
  const sos = shownParam(s, "delay_sos", now);
  const sosMode = shownParam(s, "delay_sos_mode", now);
  const sosArmed = sosMode !== undefined && enumIndex(sosMode.info, sosMode.code) !== 0;
  const sosOn = sos !== undefined && enumIndex(sos.info, sos.code) === 1;

  return (
    <aside class="pedal" aria-label="Pedal controls">
      <GroupBox title="Switches and footswitches">
        <div class="group-body">
          {switchRows}
          <div class="pedal-row">
            <span>
              <span class="pedal-id">FS1</span> Effect
            </span>
            <button
              type="button"
              class="btn"
              aria-pressed={effectOn}
              disabled={!enabled || !fs1}
              onClick={() => fs1 && onEdit(fs1.info.id, enumCode(fs1.info, effectOn ? 1 : 0))}
            >
              <Lamp color={effectOn ? "green" : null} />
              {effectOn ? "Effect on" : "Bypassed"}
            </button>
          </div>
          {fs2?.name === "delay_sos" ? (
            <div class="pedal-row">
              <span>
                <span class="pedal-id">FS2</span> Sound on sound
              </span>
              <button
                type="button"
                class="btn"
                aria-pressed={sosOn}
                disabled={!enabled || !sos || !sosArmed}
                onClick={() => sos && onEdit(sos.info.id, enumCode(sos.info, sosOn ? 0 : 1))}
              >
                <Lamp color={sosOn && sosArmed ? "amber" : null} />
                {sosOn ? "SOS on" : "SOS off"}
              </button>
            </div>
          ) : (
            fs2Row(fs2)
          )}
        </div>
      </GroupBox>
      <GroupBox title="Knobs">
        <div class="group-body">{Array.from({ length: KNOBS }, (_, i) => knob(i + 1))}</div>
      </GroupBox>
      <GroupBox title="CPU load">
        <div class="group-body">
          <CpuMeter load={s.load} xrun={s.xrun} />
        </div>
      </GroupBox>
    </aside>
  );
}
