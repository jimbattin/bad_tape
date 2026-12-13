import { expect, test } from "bun:test";
import { BANDS, readEqSettings } from "./eqModel";
import { dbOf, fmtDb, fmtHz, fOf, plotPaths, X0, X1, xOf, yOf } from "./eqPlot";

test("the axes round-trip, and the ends of the frequency axis are the plot's edges", () => {
  for (const f of [30, 100, 1000, 7777, 15000]) expect(fOf(xOf(f))).toBeCloseTo(f, 9);
  for (const db of [-20, -3.5, 0, 6, 18]) expect(dbOf(yOf(db))).toBeCloseTo(db, 9);
  expect(xOf(20)).toBe(X0);
  expect(xOf(20000)).toBeCloseTo(X1, 9);
});

test("readouts", () => {
  expect(fmtHz(999)).toBe("999 Hz");
  expect(fmtHz(1500)).toBe("1.50 kHz");
  expect(fmtHz(12000)).toBe("12.0 kHz");
  expect(fmtDb(-3.04)).toBe("−3.0 dB");
  expect(fmtDb(0)).toBe("+0.0 dB");
});

test("a flat EQ plots a line at 0 dB, filled down to it", () => {
  const band = (n: string) => BANDS.find((b) => b.gain === n || b.freq === n || b.q === n)!;
  const settings = readEqSettings((n) => {
    if (n === "eq_enable") return 1;
    if (n === "eq_position") return 0;
    const b = band(n);
    return n === b.gain ? 0 : n === b.freq ? Math.sqrt(b.minHz * b.maxHz) : 1;
  });
  const plot = plotPaths(settings!);
  const ys = [...plot.total.matchAll(/[ML][\d.]+,([\d.]+)/g)].map((m) => m[1]);
  expect(ys.length).toBe(241);
  for (const y of ys) expect(y).toBe(yOf(0).toFixed(1));
  expect(plot.fill.startsWith(`M${X0},${yOf(0)}L`)).toBe(true);
  expect(plot.fill.endsWith("Z")).toBe(true);
});
