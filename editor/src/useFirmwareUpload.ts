import { useEffect, useRef, useState } from "preact/hooks";
import { BOOTLOADER_FILTER, flashImage, isBootloader } from "./dfu";
import { APP_ADDRESS, type FirmwareFile, firmwareWarnings, inspectFirmware } from "./firmware";
import type { PedalLink } from "./link";
import { boardName, dfuRequests } from "./protocol";
import { errorText } from "./status";

/** The firmware file the user picked: its bytes, what they are, or why they are refused. */
export interface Picked {
  name: string;
  bytes: Uint8Array<ArrayBuffer>;
  info: FirmwareFile | null;
  error: string | null;
}

export type Phase =
  | { step: "choose" }
  | { step: "restart" } // DFU frames sent; waiting for the bootloader
  | { step: "erase" | "write"; done: number; total: number }
  | { step: "reboot" } // leave sent; waiting for the Identity Reply
  | { step: "done"; text: string; error: boolean; retry: boolean };

/** The bootloader's 2.5 s wait plus the firmware's startup and the link's reconnect, with room to spare. */
const REBOOT_WAIT_MS = 20000;
export const MANUAL_HINT =
  "If the pedal does not restart into it: tap the Seed's RESET, then press BOOT while its LED pulses. (Holding BOOT while tapping RESET starts the STM32's own bootloader, which cannot write this firmware.)";

export interface FirmwareUpload {
  file: Picked | null;
  /** The user accepted the file's warnings. */
  ack: boolean;
  setAck(v: boolean): void;
  phase: Phase;
  /** The dialog may be closed: no flash is running. */
  closable: boolean;
  info: FirmwareFile | null;
  warnings: string[];
  onPick(input: HTMLInputElement): Promise<void>;
  start(): Promise<void>;
  /** Asks for a bootloader device by hand. */
  connect(): Promise<void>;
  /** Back to choosing a file. */
  reset(): void;
}

interface Deps {
  link: PedalLink;
  linked: boolean;
  /** A MIDI output is selected: the DFU frames can go out. */
  hasOutput: boolean;
  board: number | null;
}

/**
 * Upload firmware: pick a .bin, restart the pedal into the Daisy bootloader (the link's DFU frames) and write the
 * image over WebUSB (dfu.ts); done when the restarted pedal sends its Identity Reply.
 */
export function useFirmwareUpload({ link, linked, hasOutput, board }: Deps): FirmwareUpload {
  const [file, setFile] = useState<Picked | null>(null);
  const [ack, setAck] = useState(false);
  const [phase, setPhase] = useState<Phase>({ step: "choose" });
  const runningRef = useRef(false);

  const closable = phase.step === "choose" || phase.step === "restart" || phase.step === "done";
  const reset = () => {
    setFile(null);
    setAck(false);
    setPhase({ step: "choose" });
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
    // A bootloader up while the pedal is silent is this pedal (a failed upload, or entered by hand); never another
    // Seed while the pedal answers.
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
          text: `Uploaded, but the pedal sent no Identity Reply within ${REBOOT_WAIT_MS / 1000} s. Bad Tape pedal firmware answers it; the bench and latency images do not.`,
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
  return { file, ack, setAck, phase, closable, info, warnings, onPick, start, connect, reset };
}
