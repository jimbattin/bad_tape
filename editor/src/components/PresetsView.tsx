import { useEffect, useRef, useState } from "preact/hooks";
import { presetNameError } from "../presetBody";
import { isReadable, presetLabel, presetStatusText } from "../presets";
import { PRESET_PARAM, PRESET_SLOTS, PRESET_STATUS } from "../protocol";
import { type State, shownValue } from "../state";
import { paramNamed } from "../values";
import { GroupBox } from "./GroupBox";
import { Lamp } from "./Lamp";

interface Props {
  s: State;
  now: number;
  enabled: boolean;
  onRecall: (slot: number) => void;
  onSave: (slot: number, name: string) => void;
  onRename: (slot: number, name: string) => void;
  onClear: (slot: number) => void;
  /** Downloads the slot's preset as a preset file. */
  onExport: (slot: number) => void;
  /** Downloads every stored preset as one preset file. */
  onExportAll: () => void;
  /** Imports a preset file: its only preset into slot, or (slot null) each preset into its own slot. */
  onImport: (file: File, slot: number | null) => void;
}

/**
 * The Presets tab's slot list: a name, a status and Recall, Save, Rename, Clear, Export and Import per slot; then
 * Export all and Import all.
 */
export function PresetsView(props: Props) {
  const { s, now, enabled, onRecall, onSave, onRename, onClear, onExport, onExportAll, onImport } = props;
  // A name typed into a slot's field, with the stored name it was typed over: a draft ends when the pedal's name moves.
  const [drafts, setDrafts] = useState<Record<number, { from: string | undefined; text: string }>>({});
  // Dropped then, or it would come back when the slot has the old name again (saved, then cleared).
  useEffect(() => {
    if (!s.presetsDone) return;
    setDrafts((all) => {
      const live = Object.entries(all).filter(([slot, d]) => d.from === s.presets.get(Number(slot))?.name);
      return live.length === Object.keys(all).length ? all : Object.fromEntries(live);
    });
  }, [s.presets, s.presetsDone]);
  const fileInput = useRef<HTMLInputElement>(null);
  // The slot the picked file goes to; null: each preset to its own slot.
  const importTarget = useRef<number | null>(null);
  const pickFile = (slot: number | null) => {
    importTarget.current = slot;
    fileInput.current?.click();
  };

  if (s.dumped && paramNamed(s.params, PRESET_PARAM) === undefined)
    return (
      <p class="tab-note">This firmware has no presets. Upload newer firmware (Upload firmware… in the toolbar).</p>
    );
  if (!s.presetsDone) return <p class="tab-empty">Reading the presets…</p>;

  const selected = shownValue(s, PRESET_PARAM, now);
  return (
    <>
      <div class="tab-note tab-note-list">
        <p>
          A preset stores every saveable setting, the control layout included, except bypass, sound on sound on/off and
          Glide.
        </p>
        <ul>
          <li>
            <b>Recall</b>: Program Change 0–9 for presets 1–10 (USB on any channel, MIDI IN on its channel). On the
            pedal, hold FS2 and tap FS1 for the next stored preset. To step through them with FS2 alone, assign Preset
            to the FS2 tap (Controls tab).
          </li>
          <li>
            <b>Save on the pedal</b>: hold FS2 and hold FS1 for 1.5 s. It saves to the selected preset, or to the first
            empty slot if none is selected.
          </li>
          <li>
            <b>After a recall</b>: each value holds until its knob moves or its switch changes position. Glide (below)
            slides continuous values to the preset's.
          </li>
          <li>
            <b>Files</b>: Export saves one preset to a .syx file, Export all saves every stored preset. Import writes a
            file's preset to that slot, Import all writes each preset back to its own slot. A SysEx librarian can send
            these files to the pedal as they are.
          </li>
        </ul>
      </div>
      <GroupBox title="Presets">
        {PRESET_SLOTS.map((slot) => {
          const entry = s.presets.get(slot);
          const status = entry?.status ?? PRESET_STATUS.empty;
          const recallable = isReadable(entry);
          const d = drafts[slot];
          const draft = d && d.from === entry?.name ? d.text : (entry?.name ?? "");
          const error = presetNameError(draft);
          const label = presetLabel(slot, entry);
          return (
            <div class="preset-row" key={slot}>
              <Lamp color={selected === slot ? "green" : null} />
              <span>
                {slot}
                {selected === slot && <span class="visually-hidden"> (selected)</span>}
              </span>
              <input
                type="text"
                class="preset-name"
                aria-label={`Preset ${slot} name`}
                placeholder={`Preset ${slot}`}
                value={draft}
                onInput={(e) => {
                  const v = e.currentTarget.value;
                  setDrafts((all) => ({ ...all, [slot]: { from: entry?.name, text: v } }));
                }}
              />
              {error ? <span class="preset-error">{error}</span> : <span>{presetStatusText(entry)}</span>}
              <span class="preset-buttons">
                <button
                  type="button"
                  class="btn small"
                  disabled={!enabled || !recallable}
                  onClick={() => onRecall(slot)}
                >
                  Recall
                </button>
                <button
                  type="button"
                  class="btn small"
                  disabled={!enabled || error !== null}
                  onClick={() => {
                    if (
                      status !== PRESET_STATUS.empty &&
                      !window.confirm(`Overwrite preset ${slot} (“${label}”) with the pedal's current settings?`)
                    )
                      return;
                    onSave(slot, draft);
                  }}
                >
                  Save
                </button>
                <button
                  type="button"
                  class="btn small"
                  disabled={!enabled || !recallable || error !== null || draft === (entry?.name ?? "")}
                  onClick={() => onRename(slot, draft)}
                >
                  Rename
                </button>
                <button
                  type="button"
                  class="btn small"
                  disabled={!enabled || status === PRESET_STATUS.empty}
                  onClick={() => {
                    if (window.confirm(`Clear preset ${slot} (“${label}”)?`)) onClear(slot);
                  }}
                >
                  Clear
                </button>
                <button
                  type="button"
                  class="btn small"
                  disabled={!enabled || !recallable}
                  onClick={() => onExport(slot)}
                >
                  Export
                </button>
                <button type="button" class="btn small" disabled={!enabled} onClick={() => pickFile(slot)}>
                  Import…
                </button>
              </span>
            </div>
          );
        })}
      </GroupBox>
      <GroupBox title="Preset files">
        <div class="preset-files">
          <button
            type="button"
            class="btn small"
            disabled={!enabled || !PRESET_SLOTS.some((n) => isReadable(s.presets.get(n)))}
            onClick={onExportAll}
          >
            Export all
          </button>
          <button type="button" class="btn small" disabled={!enabled} onClick={() => pickFile(null)}>
            Import all…
          </button>
          <input
            type="file"
            accept=".syx"
            hidden
            ref={fileInput}
            onChange={(e) => {
              const file = e.currentTarget.files?.[0];
              e.currentTarget.value = ""; // picking the same file again still fires
              if (file) onImport(file, importTarget.current);
            }}
          />
        </div>
      </GroupBox>
    </>
  );
}
