import type { OperationalState, ReadingState, SystemEventType } from '../../../shared/src/index.js';

type AnyState = OperationalState | ReadingState | 'no_data';

export function StateBadge({ state }: { state: AnyState }) {
  switch (state) {
    case 'normal':
      return (
        <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-normal-container text-on-normal-container font-label text-label-md">
          <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
            check_circle
          </span>
          Normal
        </span>
      );
    case 'low_alert':
      return (
        <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-low-alert-container text-on-low-alert-container font-label text-label-md">
          <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
            ac_unit
          </span>
          Low Alert
        </span>
      );
    case 'high_alert':
      return (
        <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-high-alert-container text-on-high-alert-container font-label text-label-md">
          <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
            local_fire_department
          </span>
          High Alert
        </span>
      );
    case 'invalid_sensor':
      return (
        <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-invalid-sensor-container text-on-invalid-sensor-container font-label text-label-md">
          <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
            sensors_off
          </span>
          Invalid Sensor
        </span>
      );
    case 'stale':
      return (
        <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-stale-container text-on-stale-container font-label text-label-md">
          <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
            schedule
          </span>
          Stale / Offline
        </span>
      );
    default:
      return (
        <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-surface-container text-on-surface-variant font-label text-label-md">
          <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
            hourglass_empty
          </span>
          No Data
        </span>
      );
  }
}

export function EventTypeBadge({ eventType }: { eventType: SystemEventType }) {
  switch (eventType) {
    case 'alert_low':
      return <StateBadge state="low_alert" />;
    case 'alert_high':
      return <StateBadge state="high_alert" />;
    case 'sensor_fault':
      return <StateBadge state="invalid_sensor" />;
    case 'stale_detected':
      return <StateBadge state="stale" />;
    case 'recovery':
      return (
        <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-normal-container text-on-normal-container font-label text-label-md">
          <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
            restart_alt
          </span>
          Recovery
        </span>
      );
    case 'reconnected':
      return (
        <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-secondary-container text-on-secondary-container font-label text-label-md">
          <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
            wifi
          </span>
          Reconnected
        </span>
      );
    case 'boot':
      return (
        <span className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-surface-container text-on-surface font-label text-label-md">
          <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
            power_settings_new
          </span>
          Boot Session
        </span>
      );
  }
}

export function SimulatedBadge({ compact = false }: { compact?: boolean }) {
  return (
    <span
      role="status"
      className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded bg-sim-container text-on-sim-container border border-sim"
    >
      <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
        science
      </span>
      <span className="font-label text-label-md">{compact ? 'SIMULATED' : 'SIMULATED DATA'}</span>
    </span>
  );
}
