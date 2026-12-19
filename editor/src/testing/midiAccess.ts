// Test-only: a fake Web MIDI access for PedalLink: ports in Maps, what the link sends, and a way to feed bytes in.

interface FakePort {
  id: string;
  name: string;
}
interface FakeInput extends FakePort {
  state: "connected";
  onmidimessage: ((e: { data: Uint8Array }) => void) | null;
}

/**
 * One input and one output named "Daisy Seed" ("in" and "out"), or the given ports in place of them. `feed` delivers
 * bytes as one MIDI message on the input with this id (the first by default); `sent` holds every message the link sent.
 */
export function fakeAccess(ports: { inputs?: FakePort[]; outputs?: FakePort[] } = {}) {
  const sent: number[][] = [];
  const inputs: FakeInput[] = (ports.inputs ?? [{ id: "in", name: "Daisy Seed" }]).map((p) => ({
    ...p,
    state: "connected",
    onmidimessage: null,
  }));
  const outputs = (ports.outputs ?? [{ id: "out", name: "Daisy Seed" }]).map((p) => ({
    ...p,
    state: "connected",
    send: (bytes: ArrayLike<number>) => void sent.push(Array.from(bytes)),
  }));
  const access = {
    inputs: new Map(inputs.map((p) => [p.id, p])),
    outputs: new Map(outputs.map((p) => [p.id, p])),
    onstatechange: null,
  } as unknown as MIDIAccess;
  const feed = (bytes: number[], id = inputs[0]!.id): void => {
    inputs.find((p) => p.id === id)?.onmidimessage?.({ data: Uint8Array.from(bytes) });
  };
  return { access, sent, feed };
}
