import { render, screen } from '@testing-library/react';
import { describe, expect, it } from 'vitest';
import { HeroStatusSection } from '../../frontend/src/components/HeroStatusSection';
import type { DeviceStatusSummary, StoredReading } from '../../shared/src/index.js';

const NOW_MS = Date.parse('2026-12-11T09:24:12.000Z');

function makeDevice(readingOverrides: Partial<StoredReading>): DeviceStatusSummary {
  const reading: StoredReading = {
    id: 1,
    device_id: 'VC-SIM-01',
    boot_session_id: 'BOOT-89A4',
    sequence_number: 418,
    device_uptime_seconds: 8075,
    sensor_valid: true,
    temperature_c: 4.6,
    raw_temperature_c: null,
    event_type: 'periodic_reading',
    reading_state: 'normal',
    data_source: 'simulated',
    is_simulated: true,
    notes: null,
    received_at: '2026-12-11T09:24:00.000Z',
    ...readingOverrides,
  };

  return {
    device_id: 'VC-SIM-01',
    display_name: 'VC-SIM-01 (WHO PQS-E004)',
    data_source: 'simulated',
    is_simulated: true,
    operational_state: reading.reading_state,
    is_stale: false,
    age_seconds: 12,
    server_time: new Date(NOW_MS).toISOString(),
    stale_threshold_seconds: 300,
    nominal_range_c: { min: 2.0, max: 8.0 },
    latest_reading: reading,
    total_readings: 14,
    total_events: 4,
  };
}

describe('HeroStatusSection — 5 mutually exclusive operational states', () => {
  it('renders Normal state with simulated label and separated server time vs device uptime', () => {
    render(
      <HeroStatusSection device={makeDevice({})} nowMs={NOW_MS} staleThresholdSeconds={300} />,
    );

    expect(screen.getByTestId('operational-state-banner')).toHaveAttribute(
      'data-operational-state',
      'normal',
    );
    expect(screen.getByText(/NORMAL — Within 2\.0–8\.0 °C Safe Range/i)).toBeInTheDocument();
    expect(screen.getByTestId('temperature-readout')).toHaveTextContent('4.6 °C');
    expect(screen.getByText('Last Received (Server Time)')).toBeInTheDocument();
    expect(screen.getByText('Device Uptime (Independent Clock)')).toBeInTheDocument();
    expect(screen.getByText('02h 14m 35s')).toBeInTheDocument();
    expect(screen.getAllByText('SIMULATED DATA').length).toBeGreaterThanOrEqual(1);
  });

  it('renders Low Alert state when temperature is below 2.0 °C', () => {
    render(
      <HeroStatusSection
        device={makeDevice({ temperature_c: 1.2, reading_state: 'low_alert' })}
        nowMs={NOW_MS}
        staleThresholdSeconds={300}
      />,
    );

    expect(screen.getByTestId('operational-state-banner')).toHaveAttribute(
      'data-operational-state',
      'low_alert',
    );
    expect(screen.getByText(/LOW ALERT — Freeze Risk/i)).toBeInTheDocument();
    expect(screen.getByTestId('temperature-readout')).toHaveTextContent('1.2 °C');
  });

  it('renders High Alert state when temperature exceeds 8.0 °C', () => {
    render(
      <HeroStatusSection
        device={makeDevice({ temperature_c: 9.8, reading_state: 'high_alert' })}
        nowMs={NOW_MS}
        staleThresholdSeconds={300}
      />,
    );

    expect(screen.getByTestId('operational-state-banner')).toHaveAttribute(
      'data-operational-state',
      'high_alert',
    );
    expect(screen.getByText(/HIGH ALERT — Heat Excursion/i)).toBeInTheDocument();
    expect(screen.getByTestId('temperature-readout')).toHaveTextContent('9.8 °C');
  });

  it('suppresses misleading temperature in Invalid Sensor state', () => {
    render(
      <HeroStatusSection
        device={makeDevice({
          sensor_valid: false,
          temperature_c: null,
          raw_temperature_c: 99.9,
          reading_state: 'invalid_sensor',
        })}
        nowMs={NOW_MS}
        staleThresholdSeconds={300}
      />,
    );

    expect(screen.getByTestId('operational-state-banner')).toHaveAttribute(
      'data-operational-state',
      'invalid_sensor',
    );
    expect(screen.getByTestId('temperature-readout')).toHaveTextContent('--.- °C');
    expect(screen.getByText('Raw: 99.9 °C')).toBeInTheDocument();
    expect(screen.getByText('Gauge Suspended — Sensor Fault')).toBeInTheDocument();
  });

  it('overrides a prior normal 4.6 °C reading to Stale / Offline when aged past threshold', () => {
    render(
      <HeroStatusSection
        device={makeDevice({
          temperature_c: 4.6,
          reading_state: 'normal',
          received_at: '2026-12-11T09:06:12.000Z', // 18 minutes prior to NOW_MS
        })}
        nowMs={NOW_MS}
        staleThresholdSeconds={300}
      />,
    );

    expect(screen.getByTestId('operational-state-banner')).toHaveAttribute(
      'data-operational-state',
      'stale',
    );
    expect(screen.getByText(/STALE — Last received 18m ago/i)).toBeInTheDocument();
    expect(screen.getByText('Data Stale — Range Unverified')).toBeInTheDocument();
    expect(screen.queryByText(/NORMAL — Within 2\.0–8\.0 °C Safe Range/i)).not.toBeInTheDocument();
  });
});
