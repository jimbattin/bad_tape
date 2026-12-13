import { expect, test } from "bun:test";
import { flashImage, parseLayout, sectorsToErase, transferSize } from "./dfu";

// The Daisy bootloader v6.4's alternate name (DaisyBootloader shared/dfu.cpp) and the STM32 ROM bootloader's.
const DAISY = "@Flash /0x90000000/64*4Kg/0x90040000/60*64Kg/0x90400000/60*64Kg";
const ST = "@Internal Flash  /0x08000000/01*128Kg";
const FUNCTIONAL = [0x09, 0x21, 0x0b, 0x00, 0x00, 0x00, 0x10, 0x1a, 0x01]; // wTransferSize 4096

test("the Daisy layout: three erasable, writable segments", () => {
  expect(parseLayout(DAISY)).toEqual([
    { start: 0x90000000, sectorSize: 4096, sectors: 64, erasable: true, writable: true },
    { start: 0x90040000, sectorSize: 65536, sectors: 60, erasable: true, writable: true },
    { start: 0x90400000, sectorSize: 65536, sectors: 60, erasable: true, writable: true },
  ]);
});

test("only the sectors under the image are erased", () => {
  expect(sectorsToErase(parseLayout(DAISY), 0x90040000, 227820)).toEqual([
    0x90040000, 0x90050000, 0x90060000, 0x90070000,
  ]);
  expect(() => sectorsToErase(parseLayout(ST), 0x90040000, 1000)).toThrow("OUTSIDE");
});

test("a range crossing from the 4 KB segment into the 64 KB one erases the sector each end falls in", () => {
  expect(sectorsToErase(parseLayout(DAISY), 0x9003f800, 0x1000)).toEqual([0x9003f000, 0x90040000]);
});

test("transferSize reads the DFU functional descriptor", () => {
  const config = [0x09, 0x02, 27, 0, 1, 1, 0, 0x80, 50, 0x09, 0x04, 0, 0, 0, 0xfe, 0x01, 0x02, 4, ...FUNCTIONAL];
  expect(transferSize(Uint8Array.from(config))).toBe(4096);
  expect(transferSize(Uint8Array.from(config.slice(0, 18)))).toBe(1024);
});

interface Out {
  request: number;
  value: number;
  data: Uint8Array;
}

/**
 * A DfuSe device: idle at start, dfuDNBUSY then dfuDNLOAD_IDLE after each DNLOAD, gone at the GETSTATUS after the
 * zero-length DNLOAD; with failWrite = k, the k-th write ends in errVERIFY.
 */
function fakeDevice(name: string, failWrite = 0) {
  const outs: Out[] = [];
  const intf = [0x09, 0x04, 0, 0, 0, 0xfe, 0x01, 0x02, 4];
  const total = 9 + intf.length + FUNCTIONAL.length;
  const config = Uint8Array.from([0x09, 0x02, total, 0, 1, 1, 0, 0x80, 50, ...intf, ...FUNCTIONAL]);
  const view = (b: number[]) => new DataView(Uint8Array.from(b).buffer);
  let status = 0;
  let state = 2;
  let busy = false;
  let leaving = false;
  let writes = 0;
  const device = {
    vendorId: 0x0483,
    productId: 0xdf11,
    configuration: {
      configurationValue: 1,
      interfaces: [
        {
          interfaceNumber: 0,
          alternates: [
            {
              alternateSetting: 0,
              interfaceClass: 0xfe,
              interfaceSubclass: 0x01,
              interfaceProtocol: 2,
              interfaceName: name,
            },
          ],
        },
      ],
    },
    open: async () => {},
    close: async () => {},
    selectConfiguration: async () => {},
    claimInterface: async () => {},
    selectAlternateInterface: async () => {},
    controlTransferIn: async (setup: USBControlTransferParameters, length: number) => {
      if (setup.requestType === "standard")
        return { status: "ok", data: new DataView(config.buffer, 0, Math.min(length, config.length)) };
      if (leaving) throw new Error("device gone");
      if (busy) {
        busy = false;
        return { status: "ok", data: view([0, 0, 0, 0, 4, 0]) };
      }
      return { status: "ok", data: view([status, 0, 0, 0, state, 0]) };
    },
    controlTransferOut: async (setup: USBControlTransferParameters, data?: Uint8Array) => {
      const bytes = data ? data.slice() : new Uint8Array(0);
      outs.push({ request: setup.request, value: setup.value, data: bytes });
      if (setup.request === 1) {
        if (bytes.length === 0) leaving = true;
        else {
          busy = true;
          state = 5;
          if (setup.value === 2 && ++writes === failWrite) {
            status = 0x0a;
            state = 10;
          }
        }
      }
      return { status: "ok", bytesWritten: bytes.length };
    },
  };
  return { device: device as unknown as USBDevice, outs };
}

const addrOf = (d: Uint8Array): number => (d[1]! | (d[2]! << 8) | (d[3]! << 16) | (d[4]! << 24)) >>> 0;

test("flashImage erases, writes chunk by chunk at explicit addresses and leaves", async () => {
  const image = Uint8Array.from({ length: 70000 }, (_, i) => (i * 7) & 0xff);
  const { device, outs } = fakeDevice(DAISY);
  await flashImage(device, image, 0x90040000, () => {});
  const dnloads = outs.filter((o) => o.request === 1);
  const erases = dnloads.filter((o) => o.value === 0 && o.data[0] === 0x41).map((o) => addrOf(o.data));
  expect(erases).toEqual([0x90040000, 0x90050000]);
  const body = dnloads.slice(2);
  // 18 × (SET_ADDRESS, write), then SET_ADDRESS at the start and the zero-length DNLOAD.
  expect(body).toHaveLength(18 * 2 + 2);
  const written = new Uint8Array(image.length);
  for (let k = 0; k < 18; k++) {
    const set = body[2 * k]!;
    const write = body[2 * k + 1]!;
    expect(set.value).toBe(0);
    expect(set.data[0]).toBe(0x21);
    expect(addrOf(set.data)).toBe(0x90040000 + k * 4096);
    expect(write.value).toBe(2);
    written.set(write.data, k * 4096);
  }
  expect(written).toEqual(image);
  expect(body[36]!.data[0]).toBe(0x21);
  expect(addrOf(body[36]!.data)).toBe(0x90040000);
  expect(body[37]!.data.length).toBe(0);
  for (const o of dnloads) if (o.data.length === 5) expect(addrOf(o.data)).toBeLessThan(0x903f0000);
});

test("flashImage refuses a bootloader without the app's memory", async () => {
  const { device, outs } = fakeDevice(ST);
  await expect(flashImage(device, new Uint8Array(1000), 0x90040000, () => {})).rejects.toThrow(
    "NOT THE DAISY BOOTLOADER",
  );
  expect(outs.filter((o) => o.request === 1)).toEqual([]);
});

test("flashImage reports a failed write with its address", async () => {
  const { device } = fakeDevice(DAISY, 3);
  await expect(flashImage(device, new Uint8Array(70000), 0x90040000, () => {})).rejects.toThrow(
    "WRITE FAILED AT 0x90042000",
  );
});
