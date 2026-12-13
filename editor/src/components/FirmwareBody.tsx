import { kindLabel } from "../firmware";
import { boardName } from "../protocol";
import { type FirmwareUpload, MANUAL_HINT } from "../useFirmwareUpload";

interface Props {
  upload: FirmwareUpload;
  /** The pedal's line: board and build, or that it is not answering. */
  pedal: string;
  onClose: () => void;
}

/** The dialog's content for the upload's phase. */
export function FirmwareBody({ upload, pedal, onClose }: Props) {
  const { file, info, warnings, ack, setAck, phase, onPick, start, connect } = upload;
  switch (phase.step) {
    case "choose":
      return (
        <>
          <div class="fw-body">
            <p>{pedal}</p>
            <label>
              Firmware file <input type="file" accept=".bin" onChange={(e) => void onPick(e.currentTarget)} />
            </label>
            {file && info && (
              <p>
                {file.name}: {(info.size / 1024).toFixed(1)} KiB, {kindLabel[info.kind]},{" "}
                {info.board === null ? "no board" : boardName(info.board)}
              </p>
            )}
            {file?.error && <p class="fw-error">{file.error}</p>}
            {warnings.length > 0 && (
              <>
                <ul class="fw-warnings">
                  {warnings.map((w) => (
                    <li key={w}>{w}</li>
                  ))}
                </ul>
                <label>
                  <input type="checkbox" checked={ack} onChange={(e) => setAck(e.currentTarget.checked)} /> Upload
                  anyway
                </label>
              </>
            )}
            <p class="fw-note">
              The pedal restarts into its bootloader for the upload and keeps its saved values. Keep it powered and
              connected until it restarts.
            </p>
          </div>
          <div class="fw-actions">
            <button type="button" class="btn" onClick={onClose}>
              Cancel
            </button>
            <button
              type="button"
              class="btn"
              disabled={info === null || (warnings.length > 0 && !ack)}
              onClick={() => void start()}
            >
              Upload
            </button>
          </div>
        </>
      );
    case "restart":
      return (
        <>
          <div class="fw-body">
            <p>Waiting for the pedal's bootloader…</p>
            <p class="fw-note">The first time, Chrome asks for the device: choose “Daisy Bootloader”.</p>
            <p class="fw-note">{MANUAL_HINT}</p>
          </div>
          <div class="fw-actions">
            <button type="button" class="btn" onClick={onClose}>
              Cancel
            </button>
            <button type="button" class="btn" onClick={() => void connect()}>
              Connect…
            </button>
          </div>
        </>
      );
    case "erase":
    case "write":
      return (
        <div class="fw-body">
          <p>
            {phase.step === "erase"
              ? `Erasing ${phase.done} of ${phase.total} sectors`
              : `Writing ${(phase.done / 1024).toFixed(0)} of ${(phase.total / 1024).toFixed(0)} KiB`}
          </p>
          <progress max={phase.total} value={phase.done} />
        </div>
      );
    case "reboot":
      return (
        <div class="fw-body">
          <p>Restarting the pedal…</p>
        </div>
      );
    case "done":
      return (
        <>
          <div class="fw-body">
            <p class={phase.error ? "fw-error" : undefined}>{phase.text}</p>
          </div>
          <div class="fw-actions">
            {phase.retry && (
              <button type="button" class="btn" onClick={() => void start()}>
                Retry
              </button>
            )}
            <button type="button" class="btn" onClick={onClose}>
              Close
            </button>
          </div>
        </>
      );
  }
}
