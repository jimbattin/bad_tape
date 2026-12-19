// The pedal link's lifecycle: the reducer state it feeds, the sync requests on (re)link (Identity, DUMP, SAVED?,
// PRESETS?, WATCH) and their retries, the SAVE/CLEAR round trip and the PRESET GET round trip.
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
import { PendingReply } from "./reply";
import { simBoard, simMidiAccess } from "./sim";
import { type Action, initial, reducer, type State } from "./state";
import { paramNamed } from "./values";

/** A sync request (SYNC) not answered this long after it is sent goes out again. */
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

/** Sends each sync request the pedal supports; with `retry`, only those still unanswered RETRY_MS after their last
 * send. */
function sendSync(link: PedalLink, last: SyncTimes, s: State, now: number, retry: boolean): void {
  for (const r of SYNC) {
    if ((r.when && !r.when(s)) || (retry && (!r.missing(s) || now - last[r.key] < RETRY_MS))) continue;
    last[r.key] = now;
    link.send(r.request());
  }
}

/** Asks a (re)linked pedal for its board, its table, its saved values, its presets and its VALUE stream. */
function requestSync(link: PedalLink, last: SyncTimes, s: State): void {
  sendSync(link, last, s, Date.now(), false);
  link.send(watch(true));
}

export interface Pedal {
  s: State;
  link: PedalLink;
  dispatch: (a: Action) => void;
  /**
   * Sends a SAVE, CLEAR, PRESET SAVE/NAME/CLEAR or PRESET WRITE; resolves on its STORE, rejects on a non-zero status
   * or after STORE_TIMEOUT_MS. One request at a time: a second call rejects the first.
   */
  store: (bytes: number[]) => Promise<void>;
  /** Sends a PRESET GET; resolves on the slot's PRESET DATA, rejects after PRESET_DATA_TIMEOUT_MS. */
  presetData: (slot: number) => Promise<PresetData>;
}

export function usePedal(): Pedal {
  // `?sim` in the URL: the pedal is simulated in the page (sim.ts) instead of a Web MIDI port.
  const [{ link, sim }] = useState(() => {
    const board = simBoard(location.search);
    const sim = board === null ? null : simMidiAccess(board);
    return { link: new PedalLink(sim ? async () => sim.access : undefined), sim };
  });
  const [s, dispatch] = useReducer(reducer, initial);
  const sRef = useRef(s);
  sRef.current = s;
  const lastSync = useRef<SyncTimes>({ identity: 0, dump: 0, saved: 0, presets: 0 });
  const [storeReply] = useState(() => new PendingReply<number>());
  const [dataReplies] = useState(() => new Map<number, PendingReply<PresetData>>());

  useEffect(() => {
    const offChange = link.onChange((snap) => dispatch({ type: "link", snap }));
    const offMsg = link.onMessage((msg) => {
      dispatch({ type: "msg", msg, now: Date.now() });
      if (msg.kind === "store") storeReply.settle(msg.status);
      if (msg.kind === "presetData") dataReplies.get(msg.slot)?.settle(msg);
      // The pedal restarted (or just linked): its WATCH is off and its tables are new.
      if (msg.kind === "log" && isBootLine(msg.text) && Date.now() - lastSync.current.dump >= SYNC_GAP_MS)
        requestSync(link, lastSync.current, sRef.current);
    });
    void link.start();
    const timer = setInterval(() => {
      const now = Date.now();
      dispatch({ type: "tick", now });
      const cur = sRef.current;
      if (cur.link.linked) sendSync(link, lastSync.current, cur, now, true);
    }, 250);
    return () => {
      offChange();
      offMsg();
      clearInterval(timer);
      link.stop();
      sim?.stop();
    };
  }, [link, sim, storeReply, dataReplies]);

  const linked = s.link.linked;
  useEffect(() => {
    if (linked) requestSync(link, lastSync.current, sRef.current);
  }, [link, linked]);

  const store = async (bytes: number[]): Promise<void> => {
    const reply = storeReply.wait(STORE_TIMEOUT_MS, "NO RESPONSE FROM PEDAL");
    link.send(bytes);
    const st = await reply;
    if (st !== STORE.ok) throw new Error(storeText(st));
  };

  const presetData = (slot: number): Promise<PresetData> => {
    const replies = dataReplies.get(slot) ?? new PendingReply<PresetData>();
    dataReplies.set(slot, replies);
    const reply = replies.wait(PRESET_DATA_TIMEOUT_MS, "NO PRESET DATA FROM PEDAL: UPLOAD NEWER FIRMWARE FOR EXPORT");
    link.send(presetGet(slot));
    return reply;
  };

  return { s, link, dispatch, store, presetData };
}
