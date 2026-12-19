// The diagram in viewBox units: the main line at Y, node boxes NODE_H high around it.
export const VIEW_W = 1000;
export const VIEW_H = 300;
export const Y = 130;
export const NODE_H = 44;

export const MODE_NAMES = ["rev", "off", "fwd"] as const;

/** A box's title and detail lines, centred. */
export function Label({ x, y, title, detail }: { x: number; y: number; title: string; detail?: string }) {
  return (
    <>
      <text class="flow-title" x={x} y={y} text-anchor="middle">
        {title}
      </text>
      {detail !== undefined && (
        <text class="flow-detail" x={x} y={y + 16} text-anchor="middle">
          {detail}
        </text>
      )}
    </>
  );
}

/** A wire through points; inactive wires are dashed and dim. */
export function Wire({
  pts,
  active = true,
  kind,
}: {
  pts: [number, number][];
  active?: boolean;
  kind?: "bypass" | "out-r";
}) {
  return (
    <polyline class="flow-wire" data-active={active} data-kind={kind} points={pts.map((p) => p.join(",")).join(" ")} />
  );
}

/** A tap where a signal branches. */
export const Tap = ({ x, y }: { x: number; y: number }) => <circle class="flow-tap" cx={x} cy={y} r={3} />;
