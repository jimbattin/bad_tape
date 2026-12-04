// A DfuSe client over WebUSB for the Daisy bootloader (STM32Cube DFU class; dfu-util -a 0 -s ADDRESS:leave). It sets
// the address before every chunk and always writes block 2, as webdfu (the Electrosmith Programmer) does, so the
// written address never depends on the device's transfer size.

/** The Daisy bootloader (and the STM32 ROM bootloader, which the memory check rejects). */
export const BOOTLOADER_FILTER: USBDeviceFilter = { vendorId: 0x0483, productId: 0xdf11 };
export const isBootloader = (d: USBDevice): boolean => d.vendorId === 0x0483 && d.productId === 0xdf11;

/** One group of equal sectors of a DfuSe memory layout. */
export interface Segment {
  start: number;
  sectorSize: number;
  sectors: number;
  erasable: boolean;
  writable: boolean;
}

const GROUP = /^(\d+)\*(\d+)\s*([KM]?)([a-g])$/;

/**
 * The segments of a DfuSe alternate name `@Name/0xADDR/N*SIZEKt,…/0xADDR/…`; [] for a name that is not one. Parsing
 * stops at the first group that does not match.
 */
export function parseLayout(name: string): Segment[] {
  if (!name.startsWith("@")) return [];
  const parts = name.split("/");
  const segments: Segment[] = [];
  for (let i = 1; i + 1 < parts.length; i += 2) {
    let start = Number.parseInt(parts[i]!.trim(), 16);
    if (Number.isNaN(start)) return segments;
    for (const g of parts[i + 1]!.split(",")) {
      const m = GROUP.exec(g.trim());
      if (!m) return segments;
      const sectors = Number(m[1]);
      const sectorSize = Number(m[2]) * (m[3] === "K" ? 1024 : m[3] === "M" ? 1048576 : 1);
      const type = m[4]!.charCodeAt(0) - 0x60;
      segments.push({ start, sectorSize, sectors, erasable: (type & 2) !== 0, writable: (type & 4) !== 0 });
      start += sectors * sectorSize;
    }
  }
  return segments;
}

/**
 * The start address of every sector that [start, start + length) touches, ascending; throws when a byte of the range
 * lies in no erasable and writable segment.
 */
export function sectorsToErase(segments: Segment[], start: number, length: number): number[] {
  const out: number[] = [];
  const end = start + length;
  let addr = start;
  while (addr < end) {
    const seg = segments.find(
      (s) => s.erasable && s.writable && addr >= s.start && addr < s.start + s.sectors * s.sectorSize,
    );
    if (!seg) throw new Error(`0x${addr.toString(16)} IS OUTSIDE THE BOOTLOADER'S WRITABLE MEMORY`);
    const sector = seg.start + Math.floor((addr - seg.start) / seg.sectorSize) * seg.sectorSize;
    out.push(sector);
    addr = sector + seg.sectorSize;
  }
  return out;
}

/** wTransferSize of the configuration's DFU functional descriptor, else 1024. */
export function transferSize(config: Uint8Array): number {
  for (let i = 0; i + 1 < config.length && config[i]! > 0; i += config[i]!) {
    if (config[i + 1] === 0x21 && config[i]! >= 7 && i + 6 < config.length)
      return config[i + 5]! | (config[i + 6]! << 8);
  }
  return 1024;
}

export interface Progress {
  phase: "erase" | "write";
  done: number;
  total: number;
}

const DNLOAD = 1;
const GETSTATUS = 3;
const CLRSTATUS = 4;
const ABORT = 6;
const DFU_IDLE = 2;
const DFU_DNBUSY = 4;
const DFU_DNLOAD_IDLE = 5;
const DFU_ERROR = 10;
const SET_ADDRESS = 0x21;
const ERASE = 0x41;

async function readDescriptor(device: USBDevice, value: number, index: number, length: number): Promise<Uint8Array> {
  const r = await device.controlTransferIn(
    { requestType: "standard", recipient: "device", request: 6, value, index },
    length,
  );
  if (r.status !== "ok" || !r.data) throw new Error(`USB ${r.status}`);
  return new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength);
}

/** An alternate's name: WebUSB's, else its string descriptor (iInterface of its interface descriptor in config). */
async function alternateName(
  device: USBDevice,
  config: Uint8Array,
  n: number,
  alt: USBAlternateInterface,
): Promise<string> {
  if (alt.interfaceName) return alt.interfaceName;
  let iInterface = 0;
  for (let i = 0; i + 8 < config.length && config[i]! > 0; i += config[i]!) {
    if (config[i + 1] === 4 && config[i + 2] === n && config[i + 3] === alt.alternateSetting) {
      iInterface = config[i + 8]!;
      break;
    }
  }
  if (iInterface === 0) return "";
  const d = await readDescriptor(device, 0x0300 | iInterface, 0x0409, 255);
  return new TextDecoder("utf-16le").decode(d.subarray(2, Math.min(d[0]!, d.length)));
}

/**
 * Erases the sectors image needs at address, writes it and leaves DFU (the device restarts into the app). Only the
 * sectors under the image are erased, never the whole memory.
 */
export async function flashImage(
  device: USBDevice,
  image: Uint8Array<ArrayBuffer>,
  address: number,
  onProgress: (p: Progress) => void,
): Promise<void> {
  await device.open();
  try {
    if (!device.configuration) await device.selectConfiguration(1);
    const head = await readDescriptor(device, 0x0200, 0, 9);
    const config = await readDescriptor(device, 0x0200, 0, head[2]! | (head[3]! << 8));

    let target: { n: number; alt: number; sectors: number[] } | null = null;
    const names: string[] = [];
    for (const intf of device.configuration?.interfaces ?? []) {
      for (const a of intf.alternates) {
        if (target || a.interfaceClass !== 0xfe || a.interfaceSubclass !== 0x01) continue;
        const name = await alternateName(device, config, intf.interfaceNumber, a);
        names.push(name);
        try {
          target = {
            n: intf.interfaceNumber,
            alt: a.alternateSetting,
            sectors: sectorsToErase(parseLayout(name), address, image.length),
          };
        } catch {
          /* not this memory */
        }
      }
    }
    if (!target) throw new Error(`NOT THE DAISY BOOTLOADER (its memory: ${names.join(" | ") || "unknown"})`);
    const { n, sectors } = target;
    await device.claimInterface(n);
    await device.selectAlternateInterface(n, target.alt);
    const xfer = transferSize(config);

    const setup = (request: number, value: number): USBControlTransferParameters => ({
      requestType: "class",
      recipient: "interface",
      request,
      value,
      index: n,
    });
    const out = async (request: number, value: number, data?: Uint8Array<ArrayBuffer>): Promise<void> => {
      const r = await device.controlTransferOut(setup(request, value), data);
      if (r.status !== "ok") throw new Error(`USB ${r.status}`);
    };
    const getStatus = async () => {
      const r = await device.controlTransferIn(setup(GETSTATUS, 0), 6);
      if (r.status !== "ok" || !r.data || r.data.byteLength < 6) throw new Error(`USB ${r.status}`);
      const d = r.data;
      return {
        status: d.getUint8(0),
        pollTimeout: d.getUint8(1) | (d.getUint8(2) << 8) | (d.getUint8(3) << 16),
        state: d.getUint8(4),
      };
    };
    const settle = async (what: string, addr: number): Promise<void> => {
      let s = await getStatus();
      while (s.state === DFU_DNBUSY) {
        const { promise, resolve } = Promise.withResolvers<void>();
        setTimeout(resolve, s.pollTimeout);
        await promise;
        s = await getStatus();
      }
      if (s.status !== 0 || s.state !== DFU_DNLOAD_IDLE)
        throw new Error(`${what} FAILED AT 0x${addr.toString(16)} (status ${s.status}, state ${s.state})`);
    };
    const command = async (cmd: number, addr: number, what: string): Promise<void> => {
      await out(
        DNLOAD,
        0,
        new Uint8Array([cmd, addr & 0xff, (addr >> 8) & 0xff, (addr >> 16) & 0xff, (addr >>> 24) & 0xff]),
      );
      await settle(what, addr);
    };

    let st = await getStatus();
    if (st.state === DFU_ERROR) {
      await out(CLRSTATUS, 0);
      st = await getStatus();
    }
    if (st.state !== DFU_IDLE) {
      await out(ABORT, 0);
      st = await getStatus();
    }
    if (st.state !== DFU_IDLE) throw new Error(`BOOTLOADER NOT IDLE (state ${st.state})`);

    for (const [i, sector] of sectors.entries()) {
      await command(ERASE, sector, "ERASE");
      onProgress({ phase: "erase", done: i + 1, total: sectors.length });
    }
    const len = image.length;
    for (let off = 0; off < len; off += xfer) {
      await command(SET_ADDRESS, address + off, "SET ADDRESS");
      await out(DNLOAD, 2, image.subarray(off, off + xfer));
      await settle("WRITE", address + off);
      onProgress({ phase: "write", done: Math.min(off + xfer, len), total: len });
    }

    await command(SET_ADDRESS, address, "SET ADDRESS");
    await out(DNLOAD, 0, new Uint8Array(0));
    // This GETSTATUS starts the manifest and the reset: the device may drop off during it.
    try {
      await getStatus();
    } catch {
      /* restarting */
    }
  } catch (e) {
    try {
      await device.close();
    } catch {
      /* already gone */
    }
    throw e;
  }
  try {
    await device.close();
  } catch {
    /* gone */
  }
}
