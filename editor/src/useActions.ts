import { useRef, useState } from "preact/hooks";
import { errorText, NO_STATUS, type Status } from "./status";

export interface Actions {
  /** The running action's label, null while idle. */
  busy: string | null;
  /** The progress, result or error of the last action. */
  status: Status;
  /** Runs fn as the one action in flight (a call during another is dropped); its text or error is the status. */
  act: (label: string, fn: () => Promise<string>) => Promise<void>;
  /** An action that sends bytes through `store` and reports `done`. */
  storeAct: (label: string, bytes: number[], done: string) => Promise<void>;
}

/** The one-at-a-time store actions of the window: busy label, status text and the runners. */
export function useActions(store: (bytes: number[]) => Promise<void>): Actions {
  const [busy, setBusy] = useState<string | null>(null);
  const [status, setStatus] = useState<Status>(NO_STATUS);
  const busyRef = useRef(false);
  const act = async (label: string, fn: () => Promise<string>): Promise<void> => {
    if (busyRef.current) return;
    busyRef.current = true;
    setStatus(NO_STATUS);
    setBusy(label);
    try {
      setStatus({ text: await fn(), error: false });
    } catch (e) {
      setStatus({ text: errorText(e), error: true });
    } finally {
      busyRef.current = false;
      setBusy(null);
    }
  };
  const storeAct = (label: string, bytes: number[], done: string): Promise<void> =>
    act(label, async () => {
      await store(bytes);
      return done;
    });
  return { busy, status, act, storeAct };
}
