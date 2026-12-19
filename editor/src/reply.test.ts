import { afterEach, expect, test, vi } from "bun:test";
import { PendingReply } from "./reply";

afterEach(() => {
  vi.useRealTimers();
});

/** How the promise ends: its value, or `rejected: message`. */
const outcome = <T>(p: Promise<T>): Promise<T | string> => p.catch((e: Error) => `rejected: ${e.message}`);

test("settle resolves the wait, and without a wait does nothing", async () => {
  vi.useFakeTimers();
  const r = new PendingReply<number>();
  r.settle(1);
  const p = outcome(r.wait(1000, "late"));
  r.settle(2);
  expect(await p).toBe(2);
});

test("the wait rejects with its message when the time is up", async () => {
  vi.useFakeTimers();
  const r = new PendingReply<number>();
  const p = outcome(r.wait(1000, "late"));
  vi.advanceTimersByTime(1000);
  expect(await p).toBe("rejected: late");
  r.settle(3); // nothing waits any more
});

test("a second wait rejects the first; the first's timer leaves the second alone", async () => {
  vi.useFakeTimers();
  const r = new PendingReply<number>();
  const first = outcome(r.wait(1000, "first late"));
  vi.advanceTimersByTime(500);
  const second = outcome(r.wait(1000, "second late"));
  expect(await first).toBe("rejected: REQUEST REPLACED");
  vi.advanceTimersByTime(600); // past the first's 1000 ms: its timer must not drop the second
  r.settle(7);
  expect(await second).toBe(7);

  const third = outcome(r.wait(1000, "third late"));
  vi.advanceTimersByTime(1000);
  expect(await third).toBe("rejected: third late");
});

test("a replaced wait's timer never clears the second wait's own timeout", async () => {
  vi.useFakeTimers();
  const r = new PendingReply<number>();
  const first = outcome(r.wait(1000, "first late"));
  vi.advanceTimersByTime(500);
  const second = outcome(r.wait(1000, "second late"));
  expect(await first).toBe("rejected: REQUEST REPLACED");
  vi.advanceTimersByTime(1000);
  expect(await second).toBe("rejected: second late");
});
