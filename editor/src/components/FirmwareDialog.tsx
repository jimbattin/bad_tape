import { useEffect, useRef } from "preact/hooks";
import type { PedalLink } from "../link";
import { boardName } from "../protocol";
import { useFirmwareUpload } from "../useFirmwareUpload";
import { FirmwareBody } from "./FirmwareBody";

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

/** The Upload firmware dialog: its state lives in `useFirmwareUpload` and survives while the dialog is closed. */
export function FirmwareDialog({ open, onClose, link, linked, hasOutput, board, build }: Props) {
  const ref = useRef<HTMLDialogElement>(null);
  const upload = useFirmwareUpload({ link, linked, hasOutput, board });

  useEffect(() => {
    const d = ref.current;
    if (!d) return;
    if (open && !d.open) d.showModal();
    else if (!open && d.open) d.close();
  }, [open]);

  const close = () => {
    upload.reset();
    onClose();
  };
  const pedal = linked
    ? `Pedal: ${board === null ? "unknown board" : boardName(board)}, build ${build ?? "unknown"}`
    : "Pedal: not answering over MIDI";

  return (
    <dialog
      ref={ref}
      class="fw-dialog"
      aria-labelledby="fw-title"
      onCancel={(e) => {
        e.preventDefault();
        if (upload.closable) close();
      }}
      onClose={() => {
        // Chrome may close a modal on a repeated Esc despite preventDefault: keep it up while an upload runs.
        if (!open) return;
        if (upload.closable) close();
        else ref.current?.showModal();
      }}
    >
      <header class="titlebar">
        <h2 id="fw-title">Upload firmware</h2>
      </header>
      {open && <FirmwareBody upload={upload} pedal={pedal} onClose={close} />}
    </dialog>
  );
}
