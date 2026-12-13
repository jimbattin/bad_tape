import {
  importPlan,
  isReadable,
  PRESETS_FILE_NAME,
  parsePresetFile,
  presetFile,
  presetFileName,
  presetLabel,
} from "./presets";
import {
  PRESET_PARAM,
  PRESET_SLOTS,
  PRESET_STATUS,
  type PresetData,
  presetClear,
  presetName,
  presetSave,
  presetWrite,
} from "./protocol";
import type { State } from "./state";
import { plural } from "./status";
import type { Actions } from "./useActions";
import type { Pedal } from "./usePedal";
import { paramNamed, toCode } from "./values";

/** What the Presets tab does: one handler per button (PresetsView's props). */
export interface PresetActions {
  onRecall(slot: number): void;
  onSave(slot: number, name: string): void;
  onRename(slot: number, name: string): void;
  onClear(slot: number): void;
  onExport(slot: number): void;
  onExportAll(): void;
  onImport(file: File, slot: number | null): void;
}

interface Deps {
  s: State;
  presetData: Pedal["presetData"];
  /** The pedal's store round trip, for the writes inside one action. */
  store: Pedal["store"];
  /** Writes a parameter now (a MIDI write on the pedal). */
  recall: (id: number, code: number) => void;
  act: Actions["act"];
  storeAct: Actions["storeAct"];
}

function download(name: string, bytes: Uint8Array<ArrayBuffer>): void {
  const url = URL.createObjectURL(new Blob([bytes], { type: "application/octet-stream" }));
  const a = document.createElement("a");
  a.href = url;
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export function usePresetActions({ s, presetData, store, recall, act, storeAct }: Deps): PresetActions {
  const presetInfo = paramNamed(s.params, PRESET_PARAM);
  /** The slots' contents from the pedal, in slot order; throws for one that holds no preset. */
  const readPresets = async (slots: number[]): Promise<PresetData[]> => {
    const out: PresetData[] = [];
    for (const slot of slots) {
      const d = await presetData(slot);
      if (!isReadable(d)) throw new Error(`Preset ${slot} holds no preset to export`);
      out.push(d);
    }
    return out;
  };
  return {
    onRecall: (slot) => {
      if (presetInfo) recall(presetInfo.id, toCode(presetInfo, slot));
    },
    onSave: (slot, name) => void storeAct("SAVING PRESET…", presetSave(slot, name), `Saved preset ${slot}`),
    onRename: (slot, name) => void storeAct("RENAMING PRESET…", presetName(slot, name), `Renamed preset ${slot}`),
    onClear: (slot) => void storeAct("CLEARING PRESET…", presetClear(slot), `Cleared preset ${slot}`),
    onExport: (slot) =>
      void act("EXPORTING PRESET…", async () => {
        download(presetFileName(slot, s.presets.get(slot)?.name ?? ""), presetFile(await readPresets([slot])));
        return `Exported preset ${slot}`;
      }),
    onExportAll: () =>
      void act("EXPORTING PRESETS…", async () => {
        const slots = PRESET_SLOTS.filter((n) => isReadable(s.presets.get(n)));
        if (slots.length === 0) throw new Error("No stored presets to export");
        download(PRESETS_FILE_NAME, presetFile(await readPresets(slots)));
        return `Exported ${plural(slots.length, "preset")}`;
      }),
    /** Writes a preset file's presets: to their own slots (slot null) or its only preset to slot. */
    onImport: (file, slot) =>
      void act("IMPORTING PRESETS…", async () => {
        const plan = importPlan(parsePresetFile(new Uint8Array(await file.arrayBuffer())), slot);
        const taken = plan.filter(
          (w) => (s.presets.get(w.slot)?.status ?? PRESET_STATUS.empty) !== PRESET_STATUS.empty,
        );
        const overwritten = taken.map((w) => `preset ${w.slot} (“${presetLabel(w.slot, s.presets.get(w.slot))}”)`);
        if (taken.length > 0 && !window.confirm(`Overwrite ${overwritten.join(", ")}?`)) return "Import cancelled";
        for (const w of plan) await store(presetWrite(w.slot, w.entry.body));
        const first = plan[0]!;
        return plan.length === 1
          ? `Imported “${presetLabel(first.slot, first.entry)}” to preset ${first.slot}`
          : `Imported ${plan.length} presets`;
      }),
  };
}
