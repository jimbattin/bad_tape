// The EQ graph's plot geometry and response paths: the viewBox, the axes and the curves as SVG paths.
import { BANDS, type BandId, type EqSettings, eqCurves } from "./eqModel";
import { clamp } from "./values";

// The plot: log frequency 20 Hz - 20 kHz across, -24..+24 dB down, in viewBox units.
export const VIEW_W = 800;
export const VIEW_H = 320;
export const X0 = 48;
export const X1 = 788;
export const Y0 = 12;
export const Y1 = 292;
const F_MIN = 20;
const F_MAX = 20000;
const DB_MAX = 24;
export const DB_CLAMP = 25;
export const GRID_HZ: [number, string][] = [
  [20, "20"],
  [50, "50"],
  [100, "100"],
  [200, "200"],
  [500, "500"],
  [1000, "1k"],
  [2000, "2k"],
  [5000, "5k"],
  [10000, "10k"],
  [20000, "20k"],
];
export const DB_LINES = [-24, -18, -12, -6, 0, 6, 12, 18, 24];
export const DB_LABELS = new Set([-24, -12, 0, 12, 24]);
/** 1/24 octave from 20 Hz to 20 kHz. */
const FREQS = Array.from({ length: 241 }, (_, i) => F_MIN * (F_MAX / F_MIN) ** (i / 240));

export const xOf = (f: number) => X0 + ((X1 - X0) * Math.log(f / F_MIN)) / Math.log(F_MAX / F_MIN);
export const fOf = (x: number) => F_MIN * (F_MAX / F_MIN) ** ((x - X0) / (X1 - X0));
export const yOf = (db: number) => Y0 + ((Y1 - Y0) * (DB_MAX - db)) / (2 * DB_MAX);
export const dbOf = (y: number) => DB_MAX - ((y - Y0) * 2 * DB_MAX) / (Y1 - Y0);

export const fmtHz = (f: number) => (f < 1000 ? `${Math.round(f)} Hz` : `${(f / 1000).toFixed(f < 10000 ? 2 : 1)} kHz`);
export const fmtDb = (db: number) => `${db >= 0 ? "+" : "−"}${Math.abs(db).toFixed(1)} dB`;
const path = (dbs: number[]) =>
  dbs
    .map((db, i) => {
      const y = yOf(clamp(db, -DB_CLAMP, DB_CLAMP));
      return `${i === 0 ? "M" : "L"}${xOf(FREQS[i]!).toFixed(1)},${y.toFixed(1)}`;
    })
    .join("");

interface Plot {
  total: string;
  fill: string;
  bands: Record<BandId, string>;
}
/** The response curves as SVG paths: the whole EQ, its fill to 0 dB, each band alone. */
export function plotPaths(s: EqSettings): Plot {
  const c = eqCurves(s, FREQS);
  const total = path(c.total);
  const zeroY = yOf(0);
  return {
    total,
    fill: `M${X0},${zeroY}L${total.slice(1)}L${X1},${zeroY}Z`,
    bands: Object.fromEntries(BANDS.map((b) => [b.id, path(c[b.id])])) as Record<BandId, string>,
  };
}
