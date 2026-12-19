interface Slot<T> {
  resolve: (v: T) => void;
  reject: (e: Error) => void;
  timer: ReturnType<typeof setTimeout>;
}

/** One request awaiting its reply: `wait` returns a promise that `settle` resolves or the timeout rejects. */
export class PendingReply<T> {
  private slot: Slot<T> | null = null;

  /** Starts waiting; a still-pending earlier wait is rejected with "REQUEST REPLACED". */
  wait(ms: number, timeoutMessage: string): Promise<T> {
    if (this.slot) {
      clearTimeout(this.slot.timer);
      this.slot.reject(new Error("REQUEST REPLACED"));
    }
    const { promise, resolve, reject } = Promise.withResolvers<T>();
    const mine: Slot<T> = {
      resolve,
      reject,
      timer: setTimeout(() => {
        if (this.slot === mine) this.slot = null;
        reject(new Error(timeoutMessage));
      }, ms),
    };
    this.slot = mine;
    return promise;
  }

  /** Resolves the pending wait with value; no-op without one. */
  settle(value: T): void {
    const slot = this.slot;
    if (!slot) return;
    clearTimeout(slot.timer);
    this.slot = null;
    slot.resolve(value);
  }
}
