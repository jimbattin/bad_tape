import { afterEach, expect, test, vi } from "bun:test";
import { type LinkSnapshot, PedalLink } from "./link";
import type { DeviceMessage } from "./protocol";
import { fakeAccess } from "./testing/midiAccess";

afterEach(() => {
  vi.useRealTimers();
});

test("a paced recall cancels the parameter's pending throttled send", () => {
  vi.useFakeTimers();
  const link = new PedalLink();
  const sent: number[][] = [];
  link.send = (b) => {
    sent.push(b);
  };
  link.sendThrottled("p5", [1]); // goes out at once
  link.sendThrottled("p5", [2]); // waits for the throttle
  link.sendPaced([{ key: "p5", bytes: [3] }]);
  vi.advanceTimersByTime(100);
  link.stop();
  expect(sent).toEqual([[1], [3]]);
});

/** A started link on a fake access, and the messages it delivers. */
async function started(ports?: Parameters<typeof fakeAccess>[0]) {
  const fake = fakeAccess(ports);
  const link = new PedalLink(async () => fake.access);
  const messages: DeviceMessage[] = [];
  const snaps: LinkSnapshot[] = [];
  link.onMessage((m) => messages.push(m));
  link.onChange((s) => snaps.push(s));
  await link.start();
  return { ...fake, link, messages, snaps };
}
const DUMP_END = [0xf0, 0x7d, 0x62, 0x02, 0x15];

test("a realtime byte inside a frame is skipped", async () => {
  const { link, feed, messages } = await started();
  feed([...DUMP_END, 0xf8, 0x01, 0x00, 0xf7]);
  link.stop();
  expect(messages).toEqual([{ kind: "dumpEnd", count: 128 }]);
});

test("a status byte inside a frame drops that frame; the next one parses", async () => {
  const { link, feed, messages } = await started();
  feed([...DUMP_END, 0x90, 0x01, 0x00, 0xf7]);
  feed([...DUMP_END, 0x00, 0x02, 0xf7]);
  link.stop();
  expect(messages).toEqual([{ kind: "dumpEnd", count: 2 }]);
});

test("an oversize frame is dropped; the next one still parses", async () => {
  const { link, feed, messages } = await started();
  feed([...DUMP_END, ...new Array<number>(4100).fill(0x01), 0xf7]);
  expect(messages).toEqual([]);
  feed([...DUMP_END, 0x01, 0x00, 0xf7]);
  link.stop();
  expect(messages).toEqual([{ kind: "dumpEnd", count: 128 }]);
});

test("the status follows the pedal's answers: no response, linked, no response again", async () => {
  vi.useFakeTimers();
  const { link, feed, snaps } = await started();
  feed([...DUMP_END, 0x00, 0x02, 0xf7]);
  vi.advanceTimersByTime(4250);
  link.stop();
  expect(snaps.map((s) => s.status)).toEqual(["NO RESPONSE", "LINKED", "NO RESPONSE"]);
});

test("a throttled key sends the first at once and the latest when 20 ms are up", () => {
  vi.useFakeTimers();
  const link = new PedalLink();
  const sent: number[][] = [];
  link.send = (b) => {
    sent.push(b);
  };
  link.sendThrottled("k", [1]);
  link.sendThrottled("k", [2]);
  link.sendThrottled("k", [3]);
  vi.advanceTimersByTime(19);
  expect(sent).toEqual([[1]]);
  vi.advanceTimersByTime(1);
  link.stop();
  expect(sent).toEqual([[1], [3]]);
});

test("a paced burst goes out 16 messages every 20 ms", () => {
  vi.useFakeTimers();
  const link = new PedalLink();
  const sent: number[][] = [];
  link.send = (b) => {
    sent.push(b);
  };
  link.sendPaced(Array.from({ length: 40 }, (_, i) => ({ key: `k${i}`, bytes: [i] })));
  expect(sent).toHaveLength(16);
  vi.advanceTimersByTime(20);
  expect(sent).toHaveLength(32);
  vi.advanceTimersByTime(20);
  link.stop();
  expect(sent).toHaveLength(40);
});

test("a write during a paced burst goes out after it, replacing the key's queued message", () => {
  vi.useFakeTimers();
  const link = new PedalLink();
  const sent: number[][] = [];
  link.send = (b) => {
    sent.push(b);
  };
  link.sendPaced(Array.from({ length: 20 }, (_, i) => ({ key: `k${i}`, bytes: [i] })));
  link.sendThrottled("k18", [100]);
  link.sendNow("preset", [101]);
  vi.advanceTimersByTime(100);
  link.stop();
  expect(sent.slice(16)).toEqual([[16], [17], [19], [100], [101]]);
});

test("another device's statechange sends the pedal nothing", async () => {
  const { link, access, sent } = await started();
  const before = sent.length;
  access.onstatechange?.(new Event("statechange") as MIDIConnectionEvent);
  link.stop();
  expect(before).toBe(1); // the HELLO
  expect(sent).toHaveLength(before);
});

test("the Daisy port wins over the first port, and a selected port over both", async () => {
  const { link, snaps } = await started({
    inputs: [
      { id: "i1", name: "Other" },
      { id: "i2", name: "Daisy Seed" },
    ],
    outputs: [
      { id: "o1", name: "Other" },
      { id: "o2", name: "Daisy Seed" },
    ],
  });
  expect(snaps.at(-1)).toMatchObject({ inputId: "i2", outputId: "o2" });
  link.selectOutput("o1");
  link.stop();
  expect(snaps.at(-1)).toMatchObject({ inputId: "i2", outputId: "o1" });
});
