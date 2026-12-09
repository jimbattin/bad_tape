import { useEffect, useRef, useState } from "preact/hooks";
import { isReadable, presetLabel, presetNameError, presetStatusText } from "../presets";
import { PRESET_PARAM, PRESET_STATUS, PRESETS } from "../protocol";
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

const SLOTS = Array.from({ length: PRESETS }, (_, i) => i + 1);

/**
 * The Presets tab's slot list: a name, a status and Recall, Save, Rename, Clear, Export and Import per slot; then
 * Export all and Import all.
 */
export function PresetsView(props: Props) {
  const { s, now, enabled, onRecall, onSave, onRename, onClear, onExport, onExportAll, onImport } = props;
  const [drafts, setDrafts] = useState<Record<number, string>>({});
  const fileInput = useRef<HTMLInputElement>(null);
  // The slot the picked file goes to; null: each preset to its own slot.
  const importTarget = useRef<number | null>(null);
  const pickFile = (slot: number | null) => {
    importTarget.current = slot;
    fileInput.current?.click();
  };
  // A draft the pedal now stores is no longer a draft.
  useEffect(() => {
    setDrafts((d) => {
      const next = Object.fromEntries(Object.entries(d).filter(([k, v]) => s.presets.get(Number(k))?.name !== v));
      return Object.keys(next).length === Object.keys(d).length ? d : next;
    });
  }, [s.presets]);

  if (s.dumped && paramNamed(s.params, PRESET_PARAM) === undefined)
    return (
      <p class="tab-note">This firmware has no presets. Upload newer firmware (Upload firmware… in the toolbar).</p>
    );
  if (!s.presetsDone) return <p class="tab-empty">Reading the presets…</p>;

  const selected = shownValue(s, PRESET_PARAM, now);
  return (
    <>
      <p class="tab-note">
        A preset holds every saveable setting, the control layout included, but not bypass, sound on sound on/off or
        Glide. Program Change 0–9 recalls presets 1–10 (USB on any channel; MIDI IN on its channel). On the pedal, hold
        FS2 and tap FS1 for the next stored preset; hold FS2 and hold FS1 for 1.5 s to save to the selected preset (none
        selected: the first empty slot). Assign Preset to the FS2 tap (Controls tab) to step with FS2 alone. A recalled
        value holds until its knob moves or its switch changes position; Glide below slides continuous values to the
        preset's. Export saves a preset (Export all: every stored one) to a .syx file; Import writes a file's preset to
        a slot, Import all writes each preset of a file to the slot it came from. A SysEx librarian can send these files
        to the pedal as they are.
      </p>
      <GroupBox title="Presets">
        {SLOTS.map((slot) => {
          const entry = s.presets.get(slot);
          const status = entry?.status ?? PRESET_STATUS.empty;
          const recallable = isReadable(entry);
          const draft = drafts[slot] ?? entry?.name ?? "";
          const error = presetNameError(draft);
          const label = presetLabel(slot, entry);
          return (
            <div class="preset-row" key={slot}>
              <Lamp color={selected === slot ? "green" : null} />
              <span>{slot}</span>
              <input
                type="text"
                class="preset-name"
                aria-label={`Preset ${slot} name`}
                placeholder={`Preset ${slot}`}
                value={draft}
                onInput={(e) => {
                  const v = e.currentTarget.value;
                  setDrafts((d) => ({ ...d, [slot]: v }));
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
            disabled={!enabled || !SLOTS.some((n) => isReadable(s.presets.get(n)))}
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
