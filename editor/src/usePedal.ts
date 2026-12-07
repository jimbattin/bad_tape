// The pedal link's lifecycle: the reducer state it feeds, the sync requests on (re)link (Identity, DUMP, SAVED?,
// WATCH) and their retries, the SAVE/CLEAR round trip and the PRESET GET round trip.
import { useEffect, useReducer, useRef, useState } from "preact/hooks";
import { PedalLink } from "./link";
import {
  dump,
  identityRequest,
  isBootLine,
  PRESET_PARAM,
  type PresetData,
  presetGet,
  presetsQuery,
  STORE,
  savedQuery,
  storeText,
  watch,
} from "./protocol";
import { type Action, initial, reducer, type State } from "./state";
import { paramNamed } from "./values";

/** An Identity Request, DUMP or SAVED? that has not been answered this long after its request is sent again. */
const RETRY_MS = 3000;
/** A boot line this soon after a sync request does not start another (the first line of a new link is one). */
const SYNC_GAP_MS = 500;
/** SAVE/CLEAR take one flash write: up to a few hundred ms. */
const STORE_TIMEOUT_MS = 5000;
/** A PRESET GET's answer is one message; firmware without preset export never answers. */
const PRESET_DATA_TIMEOUT_MS = 3000;

type SyncKey = "identity" | "dump" | "saved" | "presets";
type SyncTimes = Record<SyncKey, number>;
/**
 * The sync requests, in send order: each goes out again every RETRY_MS while its answer is missing (and, with `when`,
 * only while the pedal supports it).
 */
const SYNC: readonly {
  key: SyncKey;
  request: () => number[];
  missing: (s: State) => boolean;
  when?: (s: State) => boolean;
}[] = [
  { key: "identity", request: identityRequest, missing: (s) => s.board === null },
  { key: "dump", request: dump, missing: (s) => !s.dumped },
  { key: "saved", request: savedQuery, missing: (s) => !s.savedDone },
  {
    key: "presets",
    request: presetsQuery,
    missing: (s) => !s.presetsDone,
    when: (s) => paramNamed(s.params, PRESET_PARAM) !== undefined,
  },
];

/** Asks a (re)linked pedal for its board, its table, its saved values and its VALUE stream. */
function requestSync(link: PedalLink, last: SyncTimes, s: State): void {
  const now = Date.now();
  for (const r of SYNC) {
    if (r.when && !r.when(s)) continue;
    last[r.key] = now;
    link.send(r.request());
  }
  link.send(watch(true));
}

export interface Pedal {
  s: State;
  link: PedalLink;
  dispatch: (a: Action) => void;
  /**
   * Sends a SAVE, CLEAR or PRESET SAVE/NAME/CLEAR; resolves on its STORE, rejects on a non-zero status or after
   * STORE_TIMEOUT_MS.
   */
  store: (bytes: number[]) => Promise<void>;
  /** Sends a PRESET GET; resolves on the slot's PRESET DATA, rejects after PRESET_DATA_TIMEOUT_MS. */
  presetData: (slot: number) => Promise<PresetData>;
}

export function usePedal(): Pedal {
  const [link] = useState(() => new PedalLink());
  const [s, dispatch] = useReducer(reducer, initial);
  const sRef = useRef(s);
  sRef.current = s;
  const lastSync = useRef<SyncTimes>({ identity: 0, dump: 0, saved: 0, presets: 0 });
  const storeWaiter = useRef<((status: number) => void) | null>(null);
  const dataWaiters = useRef(new Map<number, (m: PresetData) => void>());

  useEffect(() => {
    const offChange = link.onChange((snap) => dispatch({ type: "link", snap }));
    const offMsg = link.onMessage((msg) => {
      dispatch({ type: "msg", msg, now: Date.now() });
      if (msg.kind === "store") storeWaiter.current?.(msg.status);
      if (msg.kind === "presetData") dataWaiters.current.get(msg.slot)?.(msg);
      // The pedal restarted (or just linked): its WATCH is off and its tables are new.
      if (msg.kind === "log" && isBootLine(msg.text) && Date.now() - lastSync.current.dump >= SYNC_GAP_MS)
        requestSync(link, lastSync.current, sRef.current);
    });
    void link.start();
    const timer = setInterval(() => {
      const now = Date.now();
      dispatch({ type: "tick", now });
      const cur = sRef.current;
      if (!cur.link.linked) return;
      for (const r of SYNC) {
        if ((!r.when || r.when(cur)) && r.missing(cur) && now - lastSync.current[r.key] >= RETRY_MS) {
          lastSync.current[r.key] = now;
          link.send(r.request());
        }
      }
    }, 250);
    return () => {
      offChange();
      offMsg();
      clearInterval(timer);
      link.stop();
    };
  }, [link]);

  const linked = s.link.linked;
  useEffect(() => {
    if (linked) requestSync(link, lastSync.current, sRef.current);
  }, [link, linked]);

  const store = async (bytes: number[]): Promise<void> => {
    const { promise, resolve, reject } = Promise.withResolvers<number>();
    const timer = setTimeout(() => {
      storeWaiter.current = null;
      reject(new Error("NO RESPONSE FROM PEDAL"));
    }, STORE_TIMEOUT_MS);
    storeWaiter.current = (st) => {
      clearTimeout(timer);
      storeWaiter.current = null;
      resolve(st);
    };
    link.send(bytes);
    const st = await promise;
    if (st !== STORE.ok) throw new Error(storeText(st));
  };

  const presetData = async (slot: number): Promise<PresetData> => {
    const { promise, resolve, reject } = Promise.withResolvers<PresetData>();
    const timer = setTimeout(() => {
      dataWaiters.current.delete(slot);
      reject(new Error("NO PRESET DATA FROM PEDAL: UPLOAD NEWER FIRMWARE FOR EXPORT"));
    }, PRESET_DATA_TIMEOUT_MS);
    dataWaiters.current.set(slot, (m) => {
      clearTimeout(timer);
      dataWaiters.current.delete(slot);
      resolve(m);
    });
    link.send(presetGet(slot));
    return promise;
  };

  return { s, link, dispatch, store, presetData };
}
