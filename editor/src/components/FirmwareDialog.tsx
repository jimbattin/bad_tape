import { useEffect, useRef, useState } from "preact/hooks";
import { BOOTLOADER_FILTER, flashImage, isBootloader } from "../dfu";
import { APP_ADDRESS, type FirmwareFile, firmwareWarnings, inspectFirmware, kindLabel } from "../firmware";
import type { PedalLink } from "../link";
import { boardName, dfuRequests } from "../protocol";
import { errorText } from "./StatusLine";

interface Props {
  open: boolean;
  onClose: () => void;
  link: PedalLink;
  linked: boolean;
  /** A MIDI output is selected: the DFU frames can go out. */
  hasOutput: boolean;
  board: number | null;
  build: string | null;
}

interface Picked {
  name: string;
  bytes: Uint8Array<ArrayBuffer>;
  info: FirmwareFile | null;
  error: string | null;
}

type Phase =
  | { step: "choose" }
  | { step: "restart" } // DFU frames sent; waiting for the bootloader
  | { step: "erase" | "write"; done: number; total: number }
  | { step: "reboot" } // leave sent; waiting for the Identity Reply
  | { step: "done"; text: string; error: boolean; retry: boolean };

/** The bootloader's 2.5 s wait plus the firmware's startup and the link's reconnect, with room to spare. */
const REBOOT_WAIT_MS = 20000;
const MANUAL_HINT =
  "If the pedal does not restart into it: tap the Seed's RESET, then press BOOT while its LED pulses. (Holding BOOT while tapping RESET starts the STM32's own bootloader, which cannot write this firmware.)";

/**
 * Upload firmware: pick a .bin, restart the pedal into the Daisy bootloader (the link's DFU frames) and write the
 * image over WebUSB (dfu.ts); done when the restarted pedal sends its Identity Reply.
 */
export function FirmwareDialog({ open, onClose, link, linked, hasOutput, board, build }: Props) {
  const ref = useRef<HTMLDialogElement>(null);
  const [file, setFile] = useState<Picked | null>(null);
  const [ack, setAck] = useState(false);
  const [phase, setPhase] = useState<Phase>({ step: "choose" });
  const runningRef = useRef(false);

  useEffect(() => {
    const d = ref.current;
    if (!d) return;
    if (open && !d.open) d.showModal();
    else if (!open && d.open) d.close();
  }, [open]);

  const closable = phase.step === "choose" || phase.step === "restart" || phase.step === "done";
  const close = () => {
    setFile(null);
    setAck(false);
    setPhase({ step: "choose" });
    onClose();
  };

  // One flash at a time: the connect event and the Connect… chooser can both offer the bootloader.
  const run = async (device: USBDevice) => {
    if (runningRef.current || !file) return;
    runningRef.current = true;
    setPhase({ step: "erase", done: 0, total: 0 });
    try {
      await flashImage(device, file.bytes, APP_ADDRESS, (p) =>
        setPhase({ step: p.phase, done: p.done, total: p.total }),
      );
      setPhase({ step: "reboot" });
    } catch (e) {
      const text = errorText(e);
      const hint = text.startsWith("NOT THE DAISY BOOTLOADER") ? ` ${MANUAL_HINT}` : "";
      setPhase({ step: "done", text: `UPLOAD FAILED: ${text}${hint}`, error: true, retry: true });
    } finally {
      runningRef.current = false;
    }
  };
  const runRef = useRef(run);
  runRef.current = run;

  const start = async () => {
    const present = (await navigator.usb.getDevices()).filter(isBootloader);
    // A granted bootloader already up while the pedal is silent is the pedal (a failed upload, or entered by hand);
    // while the pedal answers, one is another Seed and is never used.
    if (!linked && present.length === 1) {
      await run(present[0]!);
      return;
    }
    if (hasOutput) for (const frame of dfuRequests()) link.send(frame);
    setPhase({ step: "restart" });
  };

  const connect = async () => {
    let device: USBDevice;
    try {
      device = await navigator.usb.requestDevice({ filters: [BOOTLOADER_FILTER] });
    } catch (e) {
      if (e instanceof DOMException && e.name === "NotFoundError") return; // chooser dismissed
      setPhase({ step: "done", text: `UPLOAD FAILED: ${errorText(e)}`, error: true, retry: true });
      return;
    }
    await run(device);
  };

  // Chrome fires connect only for granted devices: after the first grant an upload needs no further clicks.
  useEffect(() => {
    if (phase.step !== "restart") return;
    const h = (e: USBConnectionEvent) => {
      if (isBootloader(e.device)) void runRef.current(e.device);
    };
    navigator.usb.addEventListener("connect", h);
    return () => navigator.usb.removeEventListener("connect", h);
  }, [phase.step]);

  // usePedal sends the Identity Request when the link comes back.
  useEffect(() => {
    if (phase.step !== "reboot") return;
    const off = link.onMessage((m) => {
      if (m.kind === "identity")
        setPhase({
          step: "done",
          text: `Uploaded. The pedal runs build ${m.build} (${boardName(m.board)}).`,
          error: false,
          retry: false,
        });
    });
    const timer = setTimeout(
      () =>
        setPhase({
          step: "done",
          text: "Uploaded, but the pedal sent no Identity Reply within 20 s. Bad Tape pedal firmware answers it; the bench and latency images do not.",
          error: true,
          retry: false,
        }),
      REBOOT_WAIT_MS,
    );
    return () => {
      off();
      clearTimeout(timer);
    };
  }, [link, phase.step]);

  const onPick = async (input: HTMLInputElement) => {
    setAck(false);
    const f = input.files?.[0];
    if (!f) {
      setFile(null);
      return;
    }
    const bytes = new Uint8Array(await f.arrayBuffer());
    try {
      setFile({ name: f.name, bytes, info: inspectFirmware(bytes), error: null });
    } catch (e) {
      setFile({ name: f.name, bytes, info: null, error: errorText(e) });
    }
  };

  const info = file?.info ?? null;
  const warnings = info ? firmwareWarnings(info, board) : [];
  const pedal = linked
    ? `Pedal: ${board === null ? "unknown board" : boardName(board)}, build ${build ?? "unknown"}`
    : "Pedal: not answering over MIDI";

  const body = () => {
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
              <button type="button" class="btn" onClick={close}>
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
              <button type="button" class="btn" onClick={close}>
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
              <button type="button" class="btn" onClick={close}>
                Close
              </button>
            </div>
          </>
        );
    }
  };

  return (
    <dialog
      ref={ref}
      class="fw-dialog"
      aria-labelledby="fw-title"
      onCancel={(e) => {
        e.preventDefault();
        if (closable) close();
      }}
      onClose={() => {
        // Chrome may close a modal on a repeated Esc despite preventDefault: keep it up while an upload runs.
        if (!open) return;
        if (closable) close();
        else ref.current?.showModal();
      }}
    >
      <header class="titlebar">
        <h2 id="fw-title">Upload firmware</h2>
      </header>
      {open && body()}
    </dialog>
  );
}
