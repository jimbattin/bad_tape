// The pedal's parameters: a port of daisy/src/params.h (lookup, tapers, codes) and the readouts the editor shows.
import { CODE_MAX, CONTROL, type ParamInfo, PRESET_PARAM, TAPER } from "./protocol";

/** The pedal's parameter table by id; an id stays undefined until the DUMP delivers it. */
export type ParamTable = readonly (ParamInfo | undefined)[];

export const paramNamed = (params: ParamTable, name: string): ParamInfo | undefined =>
  params.find((p) => p?.name === name);

export const clamp = (v: number, lo: number, hi: number): number => Math.min(Math.max(v, lo), hi);

/** v along p's taper as 0..1 (clamped). */
function toNorm(p: ParamInfo, v: number): number {
  const c = clamp(v, p.min, p.max);
  if (p.taper === TAPER.log) return Math.log(c / p.min) / Math.log(p.max / p.min);
  if (p.taper === TAPER.audio) return Math.log2(1 + (31 * (c - p.min)) / (p.max - p.min)) / 5;
  return (c - p.min) / (p.max - p.min);
}

/** 0..1 (clamped) along p's taper; exactly min at 0 and max at 1. */
function fromNorm(p: ParamInfo, n: number): number {
  if (!(n > 0)) return p.min;
  if (n >= 1) return p.max;
  if (p.taper === TAPER.log) return p.min * (p.max / p.min) ** n;
  if (p.taper === TAPER.audio) return p.min + ((p.max - p.min) * (2 ** (5 * n) - 1)) / 31;
  if (p.taper === TAPER.enum) return p.min + Math.round(n * (p.max - p.min));
  return p.min + n * (p.max - p.min);
}

/** A code as a position 0..1 (sliders). */
export const codeToNorm = (code: number): number => Math.min(code, CODE_MAX) / CODE_MAX;
/** A position 0..1 as the nearest code. */
export const normToCode = (n: number): number => Math.round(n * CODE_MAX);
export const fromCode = (p: ParamInfo, code: number): number => fromNorm(p, codeToNorm(code));
export const toCode = (p: ParamInfo, v: number): number => normToCode(toNorm(p, v));
/** An enum code as its option index (value − min). */
export const enumIndex = (p: ParamInfo, code: number): number => Math.round(fromCode(p, code) - p.min);
/** An enum option index as its code. */
export const enumCode = (p: ParamInfo, index: number): number => toCode(p, p.min + index);

/** Saveable (params.h IsSaveable): not bypass, delay_sos or preset; switch parameters only on a firmware with switch
 * assignments (`hasSwitchAssign`: the table has sw1_assign; older firmware refuses to save them). */
export const isSaveable = (p: ParamInfo, hasSwitchAssign: boolean): boolean =>
  p.name !== PRESET_PARAM && (p.control === CONTROL.none || (hasSwitchAssign && p.control <= CONTROL.sw3));

/** How a mask parameter shows: its bits left to right, each toggle's text and tooltip, and the value as text. */
export interface MaskShape {
  /** The bit numbers (0 = the LSB), left to right. */
  bits: readonly number[];
  button: (bit: number) => string;
  title: (bit: number) => string;
  text: (mask: number) => string;
}

/** An 8-bit mask (delay_crush_mask): bit 7 (the MSB) first, numbered 8..1, shown as `0000 1100`. */
const BYTE_MASK: MaskShape = {
  bits: [7, 6, 5, 4, 3, 2, 1, 0],
  button: (b) => String(b + 1),
  title: (b) => `Bit ${b + 1}${b === 7 ? " (MSB)" : ""}`,
  text: (mask) => {
    const b = mask.toString(2).padStart(8, "0");
    return `${b.slice(0, 4)} ${b.slice(4)}`;
  },
};

/** The tape's head masks (delay_tape_heads, delay_tape_repeat_heads): bit k is head k + 1, the toggles' tooltip noun. */
const HEAD_NOUNS: Readonly<Record<string, string>> = {
  delay_tape_heads: "Playback head",
  delay_tape_repeat_heads: "Repeat head",
};
/** The head mask shapes made so far, by name and head count. */
const headShapes = new Map<string, MaskShape>();

/** A head mask of n heads: heads 1..n left to right, shown as `1+3` (none: `none`). */
function headsShape(noun: string, n: number): MaskShape {
  const bits = Array.from({ length: n }, (_, b) => b);
  return {
    bits,
    button: (b) => String(b + 1),
    title: (b) => `${noun} ${b + 1}`,
    text: (mask) => {
      const on = bits.filter((b) => (mask & (1 << b)) !== 0).map((b) => b + 1);
      return on.length > 0 ? on.join("+") : "none";
    },
  };
}

/**
 * The shape of a mask parameter (delay_crush_mask, a tape head mask), else undefined. A head mask has as many heads
 * as its max has bits: 3, or 4 on firmware with the Multivox spacing.
 */
export const maskShape = (p: ParamInfo): MaskShape | undefined => {
  if (p.name === "delay_crush_mask") return BYTE_MASK;
  const noun = HEAD_NOUNS[p.name];
  if (!noun) return undefined;
  const n = Math.round(p.max).toString(2).length;
  const key = `${p.name}:${n}`;
  let shape = headShapes.get(key);
  if (!shape) {
    shape = headsShape(noun, n);
    headShapes.set(key, shape);
  }
  return shape;
};

/**
 * An enum's value names in value order (index = value − min), parsed from its unit "0 reverse, 1 off, …"; else
 * null (also for a mask, whose values are bits, not names).
 */
export function enumLabels(p: ParamInfo): string[] | null {
  if (p.taper !== TAPER.enum || maskShape(p)) return null;
  return p.unit.split(",").map((s) => s.trim().replace(/^-?\d+\s+/, ""));
}

/** v to 2, 1 or 0 decimals by magnitude. */
function fmtNumber(v: number): string {
  const a = Math.abs(v);
  return v.toFixed(a >= 100 ? 0 : a >= 10 ? 1 : 2);
}

/** v as the editor shows it: "350 ms", "2.00 s", "5.50 kHz", "+3.0 dB", "off", an enum's label, a mask's bits. */
export function formatValue(p: ParamInfo, v: number): string {
  const mask = maskShape(p);
  if (mask) return mask.text(Math.round(v));
  const labels = enumLabels(p);
  if (labels) return labels[Math.round(v - p.min)] ?? String(v);
  if (p.unit.includes("= off") && v <= p.min) return "off";
  // "dB (-60 = off)" and "dBFS RMS" print only their first word.
  if (p.unit.startsWith("dB")) {
    const tenths = Math.round(v * 10) / 10;
    return `${tenths > 0 ? "+" : ""}${tenths.toFixed(1)} ${p.unit.split(" ")[0]}`;
  }
  if (p.unit === "Hz" && v >= 1000) return `${fmtNumber(v / 1000)} kHz`;
  const text = p.unit === "%" || p.unit === "ms" ? v.toFixed(Math.abs(v) >= 10 ? 0 : 1) : fmtNumber(v);
  return p.unit ? `${text} ${p.unit}` : text;
}

export const formatCode = (p: ParamInfo, code: number): string => formatValue(p, fromCode(p, code));

/** A code as shown, by its name in `names` (index = value − min) when given, else formatCode. */
export const formatNamed = (p: ParamInfo, code: number, names: readonly string[] | undefined): string =>
  names?.[enumIndex(p, code)] ?? formatCode(p, code);
