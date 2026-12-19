import type { ComponentChildren } from "preact";
import type { ControlMark } from "../controls";
import { optionLabel } from "../layout";
import type { ParamInfo } from "../protocol";
import type { SavedEntry } from "../state";
import { codeToNorm, enumCode, enumIndex, enumLabels, formatNamed, maskShape, normToCode } from "../values";
import { BitMask } from "./BitMask";
import { Lamp } from "./Lamp";
import { Segmented } from "./Segmented";
import { Slider } from "./Slider";

export interface ParamRowProps {
  info: ParamInfo;
  label: string;
  /** The Space macro that writes this parameter, if any. */
  link?: string;
  /** Replaces the slider or choice buttons. */
  widget?: ComponentChildren;
  /** Replaces formatCode for the current, factory and saved values. */
  format?: (code: number) => string;
  /** An enum as a menu instead of choice buttons, for labels too long for the buttons. */
  menu?: boolean;
  /** A mask's bits whose toggles are disabled (not in use), titled with `offWhy`. */
  offBits?: number;
  offWhy?: string;
  /** Why the parameter does nothing right now (layout.ts idleWhen): the row is dimmed but stays editable. */
  idle?: string;
  /** An enum's option names, overriding its unit's (enumLabels): shown as a menu. */
  options?: string[];
  /** An enum's value names, overriding its unit's (enumLabels): the choice buttons (optionLabel) and the readouts
   * (reverb_algo's, the algorithms its positions run: reverbs.ts algoNames). */
  names?: readonly string[];
  /** The control that owns this parameter (controls.ts controlMark), if any. */
  control?: ControlMark;
  /** The current code; undefined until the pedal has reported it. */
  code: number | undefined;
  /** The code the pedal powers up with: the saved value, else the factory default. */
  powerUp: number;
  saved: SavedEntry | undefined;
  enabled: boolean;
  onEdit: (code: number) => void;
  onSave: () => void;
  onClear: () => void;
  onRecallSaved: () => void;
  onRecallFactory: () => void;
}

const LINK_TITLE =
  "The reverb's Space macro writes this when Space changes; a value set here or saved holds until Space moves more than 3 %";
const knobTitle = (k: number): string =>
  `On knob ${k} (what you see is what you get): a value set here holds until the knob moves more than 3 %; at power-up the knob sets it`;
const PEDAL_TITLE =
  "On the expression pedal (what you see is what you get): a value set here holds until the pedal moves more than 3 %; at power-up the pedal sets it";
const switchTitle = (t: number): string =>
  `On SW${t} (what you see is what you get): a value set here holds until the switch changes position; at power-up the switch sets it`;

/** One saveable parameter on one line: edited lamp, name, control, current, factory and saved values, memory buttons. */
export function ParamRow(p: ParamRowProps) {
  const { info, code, saved, enabled, control } = p;
  const badge =
    control?.kind === "knob"
      ? { text: `K${control.n}`, title: knobTitle(control.n) }
      : control?.kind === "pedal"
        ? { text: "Pedal", title: PEDAL_TITLE }
        : control?.kind === "switch"
          ? { text: `SW${control.n}`, title: switchTitle(control.n) }
          : p.link
            ? { text: "Space", title: LINK_TITLE }
            : null;
  const onControl = control !== undefined;
  const edited = code !== undefined && code !== p.powerUp;
  // Amber only when the value differs from the power-up value; a control's parameter is the control's, never edited.
  const showEdited = edited && !onControl;
  const names = p.options ?? p.names;
  const text = p.format ?? ((c: number) => formatNamed(info, c, names));
  const mask = maskShape(info);
  const labels = names ?? enumLabels(info);
  const index = code === undefined ? -1 : enumIndex(info, code);
  // A mask's disabled bits do nothing on the pedal: the readout shows the bits in use (the toggles show them off).
  const readout = code === undefined ? "—" : mask && p.offBits ? mask.text(index & ~p.offBits) : text(code);
  const factory = text(info.defCode);
  const savedText = saved?.has ? text(saved.code) : "—";
  const off = !enabled || code === undefined;
  return (
    <div class={p.idle ? "row idle" : "row"}>
      <span>{showEdited && <Lamp color="amber" />}</span>
      <span class="row-label" title={p.idle ? `${info.name} · ${p.idle}` : info.name}>
        <span class="row-name">{p.label}</span>
        {showEdited && <span class="visually-hidden"> (edited)</span>}
        {p.idle && <span class="visually-hidden"> (not in use: {p.idle})</span>}
        {badge && (
          <span class="badge" title={badge.title}>
            {badge.text}
          </span>
        )}
      </span>
      <span class="row-control">
        {p.widget ??
          (mask ? (
            <BitMask
              label={p.label}
              shape={mask}
              value={index}
              disabled={off}
              offBits={p.offBits}
              why={p.offWhy}
              onChange={(m) => p.onEdit(enumCode(info, m))}
            />
          ) : labels && (p.menu || p.options) ? (
            <select
              aria-label={p.label}
              value={String(index)}
              disabled={off}
              onChange={(e) => p.onEdit(enumCode(info, Number(e.currentTarget.value)))}
            >
              {index < 0 && <option value="-1">—</option>}
              {labels.map((name, i) => (
                <option key={name} value={String(i)}>
                  {optionLabel(name)}
                </option>
              ))}
            </select>
          ) : labels ? (
            <Segmented
              label={p.label}
              options={labels.map(optionLabel)}
              value={index}
              disabled={off}
              onSelect={(i) => p.onEdit(enumCode(info, i))}
            />
          ) : (
            <Slider
              label={p.label}
              norm={codeToNorm(code ?? 0)}
              text={readout}
              disabled={off}
              onNorm={(n) => p.onEdit(normToCode(n))}
              onReset={() => p.onEdit(info.defCode)}
            />
          ))}
      </span>
      <output class="row-value" title={`Factory ${factory} · Saved ${savedText}`}>
        {readout}
      </output>
      <span class="row-factory" title="Factory default">
        {factory}
      </span>
      <span class="row-saved" title="Saved power-up value">
        {savedText}
      </span>
      <span class="row-buttons">
        <button
          type="button"
          class="btn small"
          title="Save the current value as the power-up value"
          disabled={!enabled || !edited || onControl}
          onClick={p.onSave}
        >
          Save
        </button>
        <button
          type="button"
          class="btn small"
          title="Back to the power-up value"
          disabled={!enabled || !edited || onControl}
          onClick={p.onRecallSaved}
        >
          ↺ Saved
        </button>
        <button
          type="button"
          class="btn small"
          title="Back to the factory default"
          disabled={!enabled || code === info.defCode}
          onClick={p.onRecallFactory}
        >
          ↺ Factory
        </button>
        <button
          type="button"
          class="btn small"
          title="Forget the saved value: power up with the factory default"
          disabled={!enabled || !saved?.has}
          onClick={p.onClear}
        >
          Clear
        </button>
      </span>
    </div>
  );
}

/** The column headings above a tab's rows (the same grid as ParamRow). */
export function ParamRowsHead() {
  return (
    <div class="rows-head" aria-hidden="true">
      <span />
      <span>Parameter</span>
      <span />
      <span class="row-value">Value</span>
      <span class="row-factory">Factory</span>
      <span class="row-saved">Saved</span>
      <span />
    </div>
  );
}
