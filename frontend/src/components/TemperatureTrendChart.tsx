import { useState } from 'react';
import {
  formatUptimeSeconds,
  formatUtcTimestamp,
  type StoredReading,
} from '../../../shared/src/index.js';

interface TemperatureTrendChartProps {
  readings: StoredReading[];
  staleThresholdSeconds: number;
}

const CHART_WIDTH = 1120;
const CHART_HEIGHT = 260;
const PLOT_LEFT = 56;
const PLOT_RIGHT = 1096;
const PLOT_TOP = 20;
const PLOT_BOTTOM = 220;
const Y_MIN_C = 0;
const Y_MAX_C = 12;

function tempToY(tempC: number): number {
  const clamped = Math.max(Y_MIN_C, Math.min(Y_MAX_C, tempC));
  const ratio = (clamped - Y_MIN_C) / (Y_MAX_C - Y_MIN_C);
  return PLOT_BOTTOM - ratio * (PLOT_BOTTOM - PLOT_TOP);
}

function formatShortUtc(iso: string): string {
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return '';
  const hh = String(d.getUTCHours()).padStart(2, '0');
  const mm = String(d.getUTCMinutes()).padStart(2, '0');
  return `${hh}:${mm}`;
}

export function TemperatureTrendChart({
  readings,
  staleThresholdSeconds,
}: TemperatureTrendChartProps) {
  const [hoveredId, setHoveredId] = useState<number | null>(null);

  // Order chronologically (oldest -> newest) for time-series plotting
  const ordered = [...readings].sort((a, b) => {
    const dt = Date.parse(a.received_at) - Date.parse(b.received_at);
    return dt !== 0 ? dt : a.id - b.id;
  });

  const y8 = tempToY(8);
  const y2 = tempToY(2);

  if (ordered.length === 0) {
    return (
      <section
        aria-labelledby="chart-heading"
        className="bg-surface-container-lowest border border-outline-variant rounded-lg p-gutter-xl flex flex-col gap-gutter-md"
      >
        <h2 id="chart-heading" className="font-headline text-headline-sm text-on-surface">
          Temperature Trend (Server Receipt Time)
        </h2>
        <div className="py-12 text-center text-on-surface-variant font-body text-body-md bg-surface-container-low rounded border border-dashed border-outline-variant">
          No readings available to plot yet. Use Simulator Controls to inject simulated telemetry.
        </div>
      </section>
    );
  }

  const timestamps = ordered.map((r) => Date.parse(r.received_at));
  const minTs = Math.min(...timestamps);
  const maxTs = Math.max(...timestamps);
  const spanMs = Math.max(60_000, maxTs - minTs);

  const points = ordered.map((reading, idx) => {
    const ts = timestamps[idx];
    const x =
      ordered.length === 1
        ? (PLOT_LEFT + PLOT_RIGHT) / 2
        : PLOT_LEFT + 20 + ((ts - minTs) / spanMs) * (PLOT_RIGHT - PLOT_LEFT - 40);
    const y =
      reading.sensor_valid && reading.temperature_c !== null
        ? tempToY(reading.temperature_c)
        : tempToY(5.0);
    return { reading, x, y, ts };
  });

  // Identify stale gaps where consecutive readings exceed staleThresholdSeconds
  const staleGaps: Array<{ x1: number; x2: number; gapMinutes: number }> = [];
  const lineSegments: Array<Array<{ x: number; y: number }>> = [];
  const gapConnectors: Array<{ x1: number; y1: number; x2: number; y2: number }> = [];

  let currentSegment: Array<{ x: number; y: number }> = [];

  for (let i = 0; i < points.length; i += 1) {
    const pt = points[i];
    const prev = i > 0 ? points[i - 1] : null;
    const isGap = prev !== null && (pt.ts - prev.ts) / 1000 > staleThresholdSeconds;

    if (isGap && prev) {
      staleGaps.push({
        x1: prev.x,
        x2: pt.x,
        gapMinutes: Math.round((pt.ts - prev.ts) / 60_000),
      });
      if (currentSegment.length > 0) {
        lineSegments.push(currentSegment);
        currentSegment = [];
      }
      if (prev.reading.sensor_valid && pt.reading.sensor_valid) {
        gapConnectors.push({ x1: prev.x, y1: prev.y, x2: pt.x, y2: pt.y });
      }
    }

    if (pt.reading.sensor_valid && pt.reading.temperature_c !== null) {
      currentSegment.push({ x: pt.x, y: pt.y });
    }
  }
  if (currentSegment.length > 0) {
    lineSegments.push(currentSegment);
  }

  // Pick up to 5 evenly spaced X-axis labels
  const labelIndices = Array.from(
    new Set([
      0,
      Math.floor((points.length - 1) * 0.25),
      Math.floor((points.length - 1) * 0.5),
      Math.floor((points.length - 1) * 0.75),
      points.length - 1,
    ]),
  ).sort((a, b) => a - b);

  const hovered = hoveredId !== null ? points.find((p) => p.reading.id === hoveredId) : null;
  const latestPoint = points[points.length - 1];

  return (
    <section
      aria-labelledby="chart-heading"
      className="bg-surface-container-lowest border border-outline-variant rounded-lg p-gutter-lg sm:p-gutter-xl flex flex-col gap-gutter-lg"
    >
      <div className="flex flex-wrap items-center justify-between gap-gutter-md">
        <div className="flex flex-col gap-gutter-xs">
          <div className="flex flex-wrap items-center gap-gutter-sm">
            <h2 id="chart-heading" className="font-headline text-headline-sm text-on-surface">
              Temperature Trend (Server Receipt Time)
            </h2>
            {ordered.some((r) => r.is_simulated) && (
              <span className="px-gutter-sm py-gutter-xs rounded bg-sim-container text-on-sim-container font-label text-label-md">
                SIMULATED DATA
              </span>
            )}
          </div>
          <p className="font-body text-body-sm text-on-surface-variant">
            Showing {ordered.length} stored readings · Shaded band indicates 2.0–8.0 °C nominal safe
            range
          </p>
        </div>

        {/* Legend */}
        <div className="flex flex-wrap items-center gap-gutter-md text-on-surface-variant">
          <span className="inline-flex items-center gap-gutter-xs font-label text-label-md">
            <span className="w-3 h-3 rounded-sm bg-normal-container border border-normal" />
            2–8 °C Safe
          </span>
          <span className="inline-flex items-center gap-gutter-xs font-label text-label-md">
            <span className="w-2.5 h-2.5 rounded-full bg-low-alert" />
            Low (&lt;2 °C)
          </span>
          <span className="inline-flex items-center gap-gutter-xs font-label text-label-md">
            <span className="w-2.5 h-2.5 rounded-full bg-high-alert" />
            High (&gt;8 °C)
          </span>
          <span className="inline-flex items-center gap-gutter-xs font-label text-label-md">
            <span className="w-2.5 h-2.5 rounded-sm bg-invalid-sensor" />
            Invalid
          </span>
          <span className="inline-flex items-center gap-gutter-xs font-label text-label-md">
            <span className="w-3 h-3 rounded-sm bg-stale-container border border-stale" />
            Stale Gap
          </span>
        </div>
      </div>

      {/* Hover inspection bar */}
      <div className="min-h-[24px] flex flex-wrap items-center justify-between gap-gutter-sm text-body-sm font-mono text-on-surface-variant bg-surface-container-low rounded px-gutter-md py-gutter-xs border border-outline-variant">
        {hovered ? (
          <>
            <span className="text-on-surface font-semibold">
              Seq #{String(hovered.reading.sequence_number).padStart(4, '0')} ·{' '}
              {hovered.reading.sensor_valid && hovered.reading.temperature_c !== null
                ? `${hovered.reading.temperature_c.toFixed(1)} °C`
                : `INVALID${hovered.reading.raw_temperature_c !== null ? ` (raw ${hovered.reading.raw_temperature_c.toFixed(1)} °C)` : ''}`}
            </span>
            <span>
              Server Receipt: {formatUtcTimestamp(hovered.reading.received_at)} · Uptime:{' '}
              {formatUptimeSeconds(hovered.reading.device_uptime_seconds)}
            </span>
          </>
        ) : (
          <span>Hover or focus any plotted reading to inspect server receipt time and uptime.</span>
        )}
      </div>

      {/* Crisp Inline SVG Time-Series Chart */}
      <div className="w-full overflow-x-auto">
        <svg
          viewBox={`0 0 ${CHART_WIDTH} ${CHART_HEIGHT}`}
          className="w-full min-w-[640px] h-auto"
          role="img"
          aria-label="Temperature trend chart plotted by server receipt time with 2 to 8 degree Celsius nominal safe band"
        >
          {/* Top 12°C gridline */}
          <line x1={PLOT_LEFT} y1={PLOT_TOP} x2={PLOT_RIGHT} y2={PLOT_TOP} stroke="#E0E3E1" />
          <text
            x={PLOT_LEFT - 12}
            y={PLOT_TOP + 4}
            textAnchor="end"
            fontFamily="Fira Code"
            fontSize="11"
            fill="#3E4947"
          >
            12 °C
          </text>

          {/* 2–8 °C Nominal Safe Band */}
          <rect
            x={PLOT_LEFT}
            y={y8}
            width={PLOT_RIGHT - PLOT_LEFT}
            height={y2 - y8}
            fill="#CCFBF1"
            fillOpacity="0.45"
          />

          {/* Stale Gap Periods */}
          {staleGaps.map((gap, idx) => (
            <g key={`gap-${idx}`}>
              <rect
                x={gap.x1}
                y={PLOT_TOP}
                width={Math.max(4, gap.x2 - gap.x1)}
                height={PLOT_BOTTOM - PLOT_TOP}
                fill="#FEF3C7"
                fillOpacity="0.55"
              />
              <line
                x1={gap.x1}
                y1={PLOT_TOP}
                x2={gap.x1}
                y2={PLOT_BOTTOM}
                stroke="#475569"
                strokeDasharray="4 4"
              />
              <line
                x1={gap.x2}
                y1={PLOT_TOP}
                x2={gap.x2}
                y2={PLOT_BOTTOM}
                stroke="#475569"
                strokeDasharray="4 4"
              />
              {gap.x2 - gap.x1 > 54 && (
                <text
                  x={(gap.x1 + gap.x2) / 2}
                  y={PLOT_TOP + 22}
                  textAnchor="middle"
                  fontFamily="Radio Canada Big"
                  fontSize="11"
                  fontWeight="600"
                  fill="#78350F"
                >
                  Stale Gap ({gap.gapMinutes}m)
                </text>
              )}
            </g>
          ))}

          {/* Threshold Lines */}
          <line
            x1={PLOT_LEFT}
            y1={y8}
            x2={PLOT_RIGHT}
            y2={y8}
            stroke="#C2410C"
            strokeWidth="1.5"
            strokeDasharray="6 4"
          />
          <text
            x={PLOT_LEFT - 12}
            y={y8 + 4}
            textAnchor="end"
            fontFamily="Fira Code"
            fontSize="11"
            fontWeight="600"
            fill="#C2410C"
          >
            8.0 °C
          </text>

          <line
            x1={PLOT_LEFT}
            y1={y2}
            x2={PLOT_RIGHT}
            y2={y2}
            stroke="#1D4ED8"
            strokeWidth="1.5"
            strokeDasharray="6 4"
          />
          <text
            x={PLOT_LEFT - 12}
            y={y2 + 4}
            textAnchor="end"
            fontFamily="Fira Code"
            fontSize="11"
            fontWeight="600"
            fill="#1D4ED8"
          >
            2.0 °C
          </text>

          <line x1={PLOT_LEFT} y1={PLOT_BOTTOM} x2={PLOT_RIGHT} y2={PLOT_BOTTOM} stroke="#BDC9C6" />
          <text
            x={PLOT_LEFT - 12}
            y={PLOT_BOTTOM + 4}
            textAnchor="end"
            fontFamily="Fira Code"
            fontSize="11"
            fill="#3E4947"
          >
            0 °C
          </text>

          {/* Valid Temperature Line Segments */}
          {lineSegments.map((seg, idx) =>
            seg.length > 1 ? (
              <polyline
                key={`seg-${idx}`}
                fill="none"
                stroke="#0F766E"
                strokeWidth="2.5"
                strokeLinejoin="round"
                points={seg.map((p) => `${p.x.toFixed(1)},${p.y.toFixed(1)}`).join(' ')}
              />
            ) : null,
          )}

          {/* Dashed connectors across stale gaps */}
          {gapConnectors.map((conn, idx) => (
            <line
              key={`conn-${idx}`}
              x1={conn.x1}
              y1={conn.y1}
              x2={conn.x2}
              y2={conn.y2}
              stroke="#475569"
              strokeWidth="1.5"
              strokeDasharray="4 4"
            />
          ))}

          {/* Plotted Data Points */}
          {points.map((pt, idx) => {
            const isLast = idx === points.length - 1;
            const state = pt.reading.reading_state;

            if (state === 'invalid_sensor') {
              return (
                <g
                  key={pt.reading.id}
                  tabIndex={0}
                  className="cursor-pointer outline-none"
                  onMouseEnter={() => setHoveredId(pt.reading.id)}
                  onMouseLeave={() => setHoveredId(null)}
                  onFocus={() => setHoveredId(pt.reading.id)}
                  onBlur={() => setHoveredId(null)}
                >
                  <rect
                    x={pt.x - 5}
                    y={pt.y - 5}
                    width="10"
                    height="10"
                    rx="2"
                    fill="#6D28D9"
                    stroke="#FFFFFF"
                    strokeWidth="1.5"
                  />
                  <text
                    x={pt.x}
                    y={pt.y - 11}
                    textAnchor="middle"
                    fontFamily="Radio Canada Big"
                    fontSize="10"
                    fontWeight="600"
                    fill="#6D28D9"
                  >
                    Invalid
                  </text>
                </g>
              );
            }

            const fill =
              state === 'low_alert' ? '#1D4ED8' : state === 'high_alert' ? '#C2410C' : '#0F766E';
            const radius = isLast ? 6 : state === 'normal' ? 4 : 5;

            return (
              <g
                key={pt.reading.id}
                tabIndex={0}
                className="cursor-pointer outline-none"
                onMouseEnter={() => setHoveredId(pt.reading.id)}
                onMouseLeave={() => setHoveredId(null)}
                onFocus={() => setHoveredId(pt.reading.id)}
                onBlur={() => setHoveredId(null)}
              >
                <circle
                  cx={pt.x}
                  cy={pt.y}
                  r={radius}
                  fill={fill}
                  stroke={isLast || state !== 'normal' ? '#FFFFFF' : 'none'}
                  strokeWidth={isLast ? 2 : 1.5}
                />
              </g>
            );
          })}

          {/* Latest Value Callout */}
          {latestPoint &&
            latestPoint.reading.sensor_valid &&
            latestPoint.reading.temperature_c !== null && (
              <text
                x={Math.min(PLOT_RIGHT, latestPoint.x)}
                y={Math.max(PLOT_TOP + 12, latestPoint.y - 12)}
                textAnchor="end"
                fontFamily="Fira Code"
                fontSize="11"
                fontWeight="600"
                fill={
                  latestPoint.reading.reading_state === 'low_alert'
                    ? '#1D4ED8'
                    : latestPoint.reading.reading_state === 'high_alert'
                      ? '#C2410C'
                      : '#0F766E'
                }
              >
                {latestPoint.reading.temperature_c.toFixed(1)} °C
              </text>
            )}

          {/* X-Axis Labels */}
          {labelIndices.map((idx, i) => {
            const pt = points[idx];
            const isLast = i === labelIndices.length - 1;
            return (
              <text
                key={`xlabel-${idx}`}
                x={pt.x}
                y={244}
                textAnchor={isLast ? 'end' : i === 0 ? 'start' : 'middle'}
                fontFamily="Fira Code"
                fontSize="11"
                fill="#3E4947"
              >
                {formatShortUtc(pt.reading.received_at)}
                {isLast ? ' UTC' : ''}
              </text>
            );
          })}
        </svg>
      </div>
    </section>
  );
}
