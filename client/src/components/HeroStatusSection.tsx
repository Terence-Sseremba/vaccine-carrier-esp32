import {
  NOMINAL_TEMP_MAX_C,
  NOMINAL_TEMP_MIN_C,
  evaluateOperationalState,
  formatRelativeAge,
  formatUptimeSeconds,
  formatUtcTimestamp,
  type DeviceStatusSummary,
} from '../../../shared/src/index.js';
import { SimulatedBadge } from './StateBadge';

interface HeroStatusSectionProps {
  device: DeviceStatusSummary | null;
  nowMs: number;
  staleThresholdSeconds: number;
}

const GAUGE_MIN_C = -2.0;
const GAUGE_MAX_C = 12.0;

function computeGaugePercent(tempC: number): number {
  const ratio = (tempC - GAUGE_MIN_C) / (GAUGE_MAX_C - GAUGE_MIN_C);
  return Math.max(1, Math.min(99, ratio * 100));
}

export function HeroStatusSection({
  device,
  nowMs,
  staleThresholdSeconds,
}: HeroStatusSectionProps) {
  const latest = device?.latest_reading ?? null;

  const liveEval = evaluateOperationalState({
    latestReadingState: latest ? latest.reading_state : null,
    lastReceivedAtIso: latest ? latest.received_at : null,
    nowMs,
    staleThresholdSeconds,
  });

  const opState = liveEval.operationalState;
  const ageText = formatRelativeAge(liveEval.ageSeconds);
  const ageMinutes = liveEval.ageSeconds !== null ? Math.floor(liveEval.ageSeconds / 60) : null;

  const isStale = opState === 'stale';
  const isInvalid = opState === 'invalid_sensor';
  const isLow = opState === 'low_alert';
  const isHigh = opState === 'high_alert';
  const isNormal = opState === 'normal';
  const isNoData = opState === 'no_data';

  const bannerConfig = (() => {
    switch (opState) {
      case 'normal':
        return {
          containerClass: 'bg-normal-container text-on-normal-container border-normal',
          iconBgClass: 'bg-normal text-on-normal',
          pillClass: 'text-on-normal-container border-normal',
          icon: 'check_circle',
          title: 'NORMAL — Within 2.0–8.0 °C Safe Range',
          description:
            'Sensor reading is valid and packet receipt is fresh. No thermal excursion detected.',
          pillText: 'State: 1 of 5 (Normal)',
        };
      case 'low_alert':
        return {
          containerClass: 'bg-low-alert-container text-on-low-alert-container border-low-alert',
          iconBgClass: 'bg-low-alert text-on-low-alert',
          pillClass: 'text-on-low-alert-container border-low-alert',
          icon: 'ac_unit',
          title: 'LOW ALERT — Freeze Risk (< 2.0 °C)',
          description:
            'Carrier temperature dropped below 2.0 °C threshold. Inspect ice-pack conditioning immediately.',
          pillText: 'State 2: Low Alert',
        };
      case 'high_alert':
        return {
          containerClass: 'bg-high-alert-container text-on-high-alert-container border-high-alert',
          iconBgClass: 'bg-high-alert text-on-high-alert',
          pillClass: 'text-on-high-alert-container border-high-alert',
          icon: 'local_fire_department',
          title: 'HIGH ALERT — Heat Excursion (> 8.0 °C)',
          description: 'Carrier exceeded 8.0 °C upper threshold. Check lid seal and thermal mass.',
          pillText: 'State 3: High Alert',
        };
      case 'invalid_sensor':
        return {
          containerClass:
            'bg-invalid-sensor-container text-on-invalid-sensor-container border-invalid-sensor',
          iconBgClass: 'bg-invalid-sensor text-on-invalid-sensor',
          pillClass: 'text-on-invalid-sensor-container border-invalid-sensor',
          icon: 'sensors_off',
          title: 'INVALID SENSOR — Probe Fault Detected',
          description:
            'Malformed or out-of-bounds reading suppressed to prevent misleading temperature display.',
          pillText: 'State 4: Invalid Sensor',
        };
      case 'stale':
        return {
          containerClass: 'bg-stale-container text-on-stale-container border-stale',
          iconBgClass: 'bg-stale text-on-stale',
          pillClass: 'text-on-stale-container border-stale',
          icon: 'schedule',
          title: `STALE — Last received ${ageText}`,
          description:
            'No recent telemetry packet received. Current carrier temperature is UNKNOWN; prior safe styling overridden.',
          pillText: 'State 5: Stale / Offline',
        };
      default:
        return {
          containerClass: 'bg-surface-container text-on-surface border-outline',
          iconBgClass: 'bg-outline text-on-primary',
          pillClass: 'text-on-surface-variant border-outline',
          icon: 'hourglass_empty',
          title: 'NO TELEMETRY DATA — Awaiting First Packet',
          description:
            'No readings stored for this carrier yet. Open Simulator Controls to inject simulated Milestone 1 test scenarios.',
          pillText: 'Awaiting Data',
        };
    }
  })();

  const deltaLabel = (() => {
    if (!latest || latest.temperature_c === null || !latest.sensor_valid || isStale) return null;
    if (isLow) {
      const diff = (latest.temperature_c - NOMINAL_TEMP_MIN_C).toFixed(1);
      return `${diff} °C below min`;
    }
    if (isHigh) {
      const diff = (latest.temperature_c - NOMINAL_TEMP_MAX_C).toFixed(1);
      return `+${diff} °C above max`;
    }
    return `Target: ${NOMINAL_TEMP_MIN_C.toFixed(1)} – ${NOMINAL_TEMP_MAX_C.toFixed(1)} °C`;
  })();

  const tempColorClass = isNormal
    ? 'text-normal'
    : isLow
      ? 'text-low-alert'
      : isHigh
        ? 'text-high-alert'
        : isInvalid
          ? 'text-invalid-sensor'
          : 'text-on-surface-variant opacity-60';

  const markerColorClass = isLow ? 'bg-low-alert' : isHigh ? 'bg-high-alert' : 'bg-normal';

  const outerCardClass = isStale
    ? 'bg-surface-container-low border-2 border-stale'
    : 'bg-surface-container-lowest border border-outline-variant';

  return (
    <section aria-labelledby="hero-heading" className="flex flex-col gap-gutter-lg">
      <div className="flex flex-wrap items-center justify-between gap-gutter-sm">
        <h2 id="hero-heading" className="font-headline text-headline-sm text-on-surface">
          Live Carrier Status
        </h2>
        {(!device || device.is_simulated) && <SimulatedBadge />}
      </div>

      {/* Operational State Banner */}
      <div
        role="status"
        data-testid="operational-state-banner"
        data-operational-state={opState}
        className={`${bannerConfig.containerClass} border rounded-lg px-gutter-lg sm:px-gutter-xl py-gutter-lg flex flex-wrap items-center justify-between gap-gutter-md transition-colors duration-state-change ease-state-change`}
      >
        <div className="flex items-start sm:items-center gap-gutter-md">
          <div
            className={`w-10 h-10 rounded-full ${bannerConfig.iconBgClass} flex items-center justify-center shrink-0`}
          >
            <span className="material-symbols-outlined text-headline-md" aria-hidden="true">
              {bannerConfig.icon}
            </span>
          </div>
          <div className="flex flex-col gap-gutter-xs">
            <span className="font-headline text-headline-sm">{bannerConfig.title}</span>
            <p className="font-body text-body-sm">{bannerConfig.description}</p>
          </div>
        </div>
        <span
          className={`font-label text-label-md px-gutter-md py-gutter-xs rounded-full bg-surface-container-lowest border ${bannerConfig.pillClass} tabular-nums`}
        >
          {bannerConfig.pillText}
        </span>
      </div>

      {/* Hero 2-Card Grid */}
      <div className="grid grid-cols-1 lg:grid-cols-12 gap-gutter-lg items-stretch">
        {/* 1. Current Temperature Card (5 cols) */}
        <article
          data-testid="temperature-card"
          className={`lg:col-span-5 ${outerCardClass} rounded-lg p-gutter-lg sm:p-gutter-xl flex flex-col justify-between gap-gutter-lg h-full`}
        >
          <header className="flex flex-wrap items-center justify-between gap-gutter-sm">
            <span className="font-label text-label-lg text-on-surface-variant">
              Current Temperature
            </span>
            {(!device || device.is_simulated) && (
              <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded bg-sim-container text-on-sim-container">
                <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                  science
                </span>
                <span className="font-label text-label-md">SIMULATED DATA</span>
              </span>
            )}
          </header>

          <div className="flex flex-wrap items-baseline justify-between gap-gutter-md">
            <p
              data-testid="temperature-readout"
              className={`font-display text-display-lg-mobile sm:text-display-lg ${tempColorClass} tabular-nums`}
            >
              {isNoData || isInvalid
                ? '--.- °C'
                : latest?.temperature_c !== null && latest?.temperature_c !== undefined
                  ? `${latest.temperature_c.toFixed(1)} °C`
                  : '--.- °C'}
            </p>

            {isStale && (
              <span className="px-gutter-sm py-gutter-xs rounded bg-stale-container text-on-stale-container font-label text-label-md tabular-nums">
                Last Known ({ageMinutes !== null && ageMinutes >= 1 ? `${ageMinutes}m` : ageText}{' '}
                old)
              </span>
            )}

            {isInvalid &&
              latest?.raw_temperature_c !== null &&
              latest?.raw_temperature_c !== undefined && (
                <span className="font-mono text-mono-sm text-invalid-sensor line-through tabular-nums">
                  Raw: {latest.raw_temperature_c.toFixed(1)} °C
                </span>
              )}

            {!isStale && !isInvalid && !isNoData && deltaLabel && (
              <span
                className={`font-mono text-mono-sm font-semibold tabular-nums ${
                  isLow ? 'text-low-alert' : isHigh ? 'text-high-alert' : 'text-on-surface-variant'
                }`}
              >
                {deltaLabel}
              </span>
            )}
          </div>

          {/* Visual 2–8 °C Gauge / Range Bar */}
          <div className="flex flex-col gap-gutter-sm">
            {isStale ? (
              <div className="h-5 w-full rounded-full bg-surface-container border border-stale flex items-center justify-center px-gutter-sm">
                <span className="font-label text-label-md text-on-surface-variant">
                  Data Stale — Range Unverified
                </span>
              </div>
            ) : isInvalid ? (
              <div className="h-5 w-full rounded-full bg-invalid-sensor-container border border-invalid-sensor flex items-center justify-center px-gutter-sm">
                <span className="font-label text-label-md text-on-invalid-sensor-container">
                  Gauge Suspended — Sensor Fault
                </span>
              </div>
            ) : isNoData ? (
              <div className="h-5 w-full rounded-full bg-surface-container border border-outline-variant flex items-center justify-center px-gutter-sm">
                <span className="font-label text-label-md text-on-surface-variant">
                  Awaiting Valid Telemetry
                </span>
              </div>
            ) : (
              <>
                <div className="relative h-4 w-full rounded-full bg-surface-container flex overflow-hidden border border-outline-variant">
                  <div
                    className="h-full bg-low-alert-container w-[28.57%]"
                    title="Low Alert (< 2.0 °C)"
                  />
                  <div
                    className="h-full bg-normal-container w-[42.86%] border-x border-normal"
                    title="Nominal Safe Range (2.0–8.0 °C)"
                  />
                  <div
                    className="h-full bg-high-alert-container w-[28.57%]"
                    title="High Alert (> 8.0 °C)"
                  />
                  {latest?.temperature_c !== null && latest?.temperature_c !== undefined && (
                    <div
                      className={`absolute top-0 bottom-0 w-1.5 ${markerColorClass} rounded-full -translate-x-1/2`}
                      style={{ left: `${computeGaugePercent(latest.temperature_c)}%` }}
                    />
                  )}
                </div>
                <div className="flex items-center justify-between text-on-surface-variant font-mono text-mono-sm tabular-nums">
                  <span>-2 °C</span>
                  <span className="text-low-alert font-semibold">2.0 °C</span>
                  {latest?.temperature_c !== null && latest?.temperature_c !== undefined && (
                    <span className={`${tempColorClass} font-semibold`}>
                      {latest.temperature_c.toFixed(1)} °C
                    </span>
                  )}
                  <span className="text-high-alert font-semibold">8.0 °C</span>
                  <span>12 °C</span>
                </div>
              </>
            )}
          </div>
        </article>

        {/* 2. Reading Metadata & Timing Card (7 cols) */}
        <article
          className={`lg:col-span-7 ${outerCardClass} rounded-lg p-gutter-lg sm:p-gutter-xl flex flex-col justify-between gap-gutter-lg h-full`}
        >
          <header className="flex flex-wrap items-center justify-between gap-gutter-sm">
            <span className="font-label text-label-lg text-on-surface-variant">
              Reading Metadata &amp; Timing
            </span>
            {isNoData ? (
              <span className="inline-flex items-center gap-gutter-xs px-gutter-md py-gutter-xs rounded-full bg-surface-container text-on-surface-variant border border-outline-variant">
                <span className="font-label text-label-md">Validity: —</span>
              </span>
            ) : isStale ? (
              <span className="inline-flex items-center gap-gutter-xs px-gutter-md py-gutter-xs rounded-full bg-stale-container text-on-stale-container border border-stale">
                <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                  schedule
                </span>
                <span className="font-label text-label-md">Freshness: Stale ({ageText})</span>
              </span>
            ) : latest?.sensor_valid ? (
              <span className="inline-flex items-center gap-gutter-xs px-gutter-md py-gutter-xs rounded-full bg-normal-container text-on-normal-container border border-normal">
                <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                  verified
                </span>
                <span className="font-label text-label-md">Validity: Valid</span>
              </span>
            ) : (
              <span className="inline-flex items-center gap-gutter-xs px-gutter-md py-gutter-xs rounded-full bg-invalid-sensor-container text-on-invalid-sensor-container border border-invalid-sensor">
                <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                  sensors_off
                </span>
                <span className="font-label text-label-md">Validity: Invalid</span>
              </span>
            )}
          </header>

          {/* Timing Separation: Server Time vs Independent Device Uptime */}
          <div className="grid grid-cols-1 sm:grid-cols-2 gap-gutter-lg">
            <div className="bg-surface-container-low rounded p-gutter-md border border-outline-variant flex flex-col gap-gutter-xs">
              <div className="flex items-center gap-gutter-xs text-on-surface-variant">
                <span className="material-symbols-outlined text-body-md" aria-hidden="true">
                  dns
                </span>
                <span className="font-label text-label-md">Last Received (Server Time)</span>
              </div>
              <p
                className={`font-mono text-mono-lg tabular-nums ${
                  isStale ? 'text-on-stale-container' : 'text-on-surface'
                }`}
              >
                {ageText}
              </p>
              <p className="font-mono text-mono-sm text-on-surface-variant tabular-nums">
                {formatUtcTimestamp(latest?.received_at)}
              </p>
            </div>

            <div className="bg-surface-container-low rounded p-gutter-md border border-outline-variant flex flex-col gap-gutter-xs">
              <div className="flex items-center gap-gutter-xs text-on-surface-variant">
                <span className="material-symbols-outlined text-body-md" aria-hidden="true">
                  timer
                </span>
                <span className="font-label text-label-md">Device Uptime (Independent Clock)</span>
              </div>
              <p className="font-mono text-mono-lg text-on-surface tabular-nums">
                {latest ? formatUptimeSeconds(latest.device_uptime_seconds) : '—'}
              </p>
              <p className="font-body text-body-sm text-on-surface-variant">
                {isStale
                  ? 'Last reported uptime before silence (current uptime unknown)'
                  : 'Elapsed since last MCU boot (not a wall clock)'}
              </p>
            </div>
          </div>

          {/* Session Metadata Row */}
          <div className="grid grid-cols-3 gap-gutter-md pt-gutter-md border-t border-outline-variant">
            <div className="flex flex-col gap-gutter-xs">
              <span className="font-label text-label-md text-on-surface-variant">Device ID</span>
              <span className="font-mono text-mono-md text-on-surface tabular-nums">
                {device?.device_id ?? '—'}
              </span>
            </div>
            <div className="flex flex-col gap-gutter-xs">
              <span className="font-label text-label-md text-on-surface-variant">
                Boot / Session ID
              </span>
              <span className="font-mono text-mono-md text-on-surface tabular-nums">
                {latest?.boot_session_id ?? '—'}
              </span>
            </div>
            <div className="flex flex-col gap-gutter-xs">
              <span className="font-label text-label-md text-on-surface-variant">Sequence #</span>
              <span className="font-mono text-mono-md text-on-surface tabular-nums">
                {latest ? `#${String(latest.sequence_number).padStart(4, '0')}` : '—'}
              </span>
            </div>
          </div>
        </article>
      </div>
    </section>
  );
}
