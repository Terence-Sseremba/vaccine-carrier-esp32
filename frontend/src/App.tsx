import { useCallback, useEffect, useMemo, useState } from 'react';
import {
  DEFAULT_SIMULATED_DEVICES,
  DEFAULT_STALE_THRESHOLD_SECONDS,
  PROTOTYPE_DISCLAIMER,
  buildScenarioPayload,
  evaluateOperationalState,
  formatRelativeAge,
  type DeviceStatusSummary,
  type SimulatorScenarioKey,
  type StoredEvent,
  type StoredReading,
} from '../../shared/src/index.js';
import { HeroStatusSection } from './components/HeroStatusSection';
import { HistoryEventsSection, type HistoryFiltersState } from './components/HistoryEventsSection';
import { SimulatorDrawer } from './components/SimulatorDrawer';
import { TemperatureTrendChart } from './components/TemperatureTrendChart';
import {
  fetchDevices,
  fetchEvents,
  fetchHealth,
  fetchReadings,
  submitTelemetry,
  triggerResetSimulation,
  triggerSeedSimulation,
  triggerStaleSimulation,
  type ApiSubmissionResult,
} from './lib/api';

const INITIAL_FILTERS: HistoryFiltersState = {
  states: [],
  validity: 'all',
  sessionId: '',
  sort: 'newest',
};

export function App() {
  const [devices, setDevices] = useState<DeviceStatusSummary[]>([]);
  const [selectedDeviceId, setSelectedDeviceId] = useState<string>(
    DEFAULT_SIMULATED_DEVICES[0].device_id,
  );
  const [chartReadings, setChartReadings] = useState<StoredReading[]>([]);
  const [tableReadings, setTableReadings] = useState<StoredReading[]>([]);
  const [totalReadings, setTotalReadings] = useState<number>(0);
  const [events, setEvents] = useState<StoredEvent[]>([]);
  const [totalEvents, setTotalEvents] = useState<number>(0);
  const [staleThresholdSeconds, setStaleThresholdSeconds] = useState<number>(
    DEFAULT_STALE_THRESHOLD_SECONDS,
  );

  const [activeTab, setActiveTab] = useState<'readings' | 'events'>('readings');
  const [filters, setFilters] = useState<HistoryFiltersState>(INITIAL_FILTERS);
  const [drawerOpen, setDrawerOpen] = useState<boolean>(false);
  const [apiKey, setApiKey] = useState<string>(import.meta.env.VITE_DEMO_INGEST_KEY ?? '');
  const [feedbackLog, setFeedbackLog] = useState<ApiSubmissionResult[]>([]);
  const [loading, setLoading] = useState<boolean>(true);
  const [busy, setBusy] = useState<boolean>(false);
  const [errorBanner, setErrorBanner] = useState<string | null>(null);
  const [nowMs, setNowMs] = useState<number>(() => Date.now());

  // Tick local freshness display every second so staleness updates immediately
  useEffect(() => {
    const id = window.setInterval(() => setNowMs(Date.now()), 1000);
    return () => window.clearInterval(id);
  }, []);

  const loadHealth = useCallback(async () => {
    try {
      const health = await fetchHealth();
      setStaleThresholdSeconds(health.stale_threshold_seconds);
    } catch {
      // Handled by main data refresh error banner
    }
  }, []);

  const refreshData = useCallback(async () => {
    try {
      const [devicesRes, chartRes, tableRes, eventsRes] = await Promise.all([
        fetchDevices(),
        fetchReadings({ deviceId: selectedDeviceId, sort: 'newest', limit: 60 }),
        fetchReadings({
          deviceId: selectedDeviceId,
          states: filters.states,
          sensorValid: filters.validity,
          bootSessionId: filters.sessionId || undefined,
          sort: filters.sort,
          limit: 100,
        }),
        fetchEvents({
          deviceId: selectedDeviceId,
          bootSessionId: filters.sessionId || undefined,
          sort: filters.sort,
          limit: 100,
        }),
      ]);

      setDevices(devicesRes.items);
      setChartReadings(chartRes.items);
      setTableReadings(tableRes.items);
      setTotalReadings(tableRes.total);
      setEvents(eventsRes.items);
      setTotalEvents(eventsRes.total);
      setErrorBanner(null);

      // If current selectedDeviceId has no data but other devices exist, keep selector usable
      if (
        devicesRes.items.length > 0 &&
        !devicesRes.items.some((d) => d.device_id === selectedDeviceId)
      ) {
        setSelectedDeviceId(devicesRes.items[0].device_id);
      }
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : 'Unable to reach telemetry backend API.');
    } finally {
      setLoading(false);
    }
  }, [selectedDeviceId, filters]);

  useEffect(() => {
    void loadHealth();
  }, [loadHealth]);

  useEffect(() => {
    void refreshData();
    const poll = window.setInterval(() => {
      void refreshData();
    }, 10_000);
    return () => window.clearInterval(poll);
  }, [refreshData]);

  const activeDevice = useMemo(() => {
    return devices.find((d) => d.device_id === selectedDeviceId) ?? null;
  }, [devices, selectedDeviceId]);

  const availableSessions = useMemo(() => {
    const sessions = new Set<string>();
    for (const r of chartReadings) sessions.add(r.boot_session_id);
    return Array.from(sessions).sort();
  }, [chartReadings]);

  const headerFreshness = useMemo(() => {
    const latest = activeDevice?.latest_reading ?? null;
    return evaluateOperationalState({
      latestReadingState: latest ? latest.reading_state : null,
      lastReceivedAtIso: latest ? latest.received_at : null,
      nowMs,
      staleThresholdSeconds,
    });
  }, [activeDevice, nowMs, staleThresholdSeconds]);

  function pushFeedback(entry: Omit<ApiSubmissionResult, 'id' | 'timestampIso'>) {
    setFeedbackLog((prev) => [
      {
        ...entry,
        id: `${Date.now()}-${Math.random().toString(16).slice(2, 7)}`,
        timestampIso: new Date().toISOString(),
      },
      ...prev.slice(0, 5),
    ]);
  }

  async function handleRunScenario(scenario: SimulatorScenarioKey) {
    setBusy(true);
    try {
      if (scenario === 'stale') {
        const res = await triggerStaleSimulation(selectedDeviceId, 18, apiKey);
        pushFeedback({
          httpStatus: res.httpStatus,
          statusLabel: res.ok ? 'Stale Simulated' : 'Rejected',
          ok: res.ok,
          summary: res.ok
            ? `Device ${selectedDeviceId} aged to 18m ago · stale override active`
            : String(res.body.message ?? 'Failed to simulate stale condition'),
        });
        await refreshData();
        return;
      }

      const defaultDev = DEFAULT_SIMULATED_DEVICES.find((d) => d.device_id === selectedDeviceId);
      const bootSessionId =
        activeDevice?.latest_reading?.boot_session_id ?? defaultDev?.boot_session_id ?? 'BOOT-89A4';
      const nextSeq = (activeDevice?.latest_reading?.sequence_number ?? 418) + 1;
      const nextUptime = (activeDevice?.latest_reading?.device_uptime_seconds ?? 8075) + 60;

      const payload = buildScenarioPayload({
        scenario,
        deviceId: selectedDeviceId,
        bootSessionId,
        sequenceNumber: nextSeq,
        deviceUptimeSeconds: nextUptime,
      });

      const res = await submitTelemetry(payload, apiKey);
      const tempSummary =
        payload.sensor_valid &&
        payload.temperature_c !== null &&
        payload.temperature_c !== undefined
          ? `temp=${payload.temperature_c.toFixed(1)} °C`
          : `sensor_valid=false (raw=${payload.raw_temperature_c ?? 'null'})`;

      pushFeedback({
        httpStatus: res.httpStatus,
        statusLabel: res.ok
          ? res.body.duplicate
            ? 'Duplicate (Idempotent)'
            : 'Accepted'
          : res.httpStatus === 401
            ? 'Unauthorized'
            : 'Rejected',
        ok: res.ok,
        summary: res.ok
          ? `Seq #${String(nextSeq).padStart(4, '0')} · ${tempSummary} · source=simulated`
          : String(res.body.message ?? 'Request rejected'),
      });
      await refreshData();
    } finally {
      setBusy(false);
    }
  }

  async function handleTestMalformed() {
    setBusy(true);
    try {
      const malformedPayload = {
        device_id: selectedDeviceId,
        sequence_number: 9999,
        temperature_c: 4.5,
        // Intentionally missing boot_session_id, device_uptime_seconds, sensor_valid, event_type
      };
      const res = await submitTelemetry(malformedPayload, apiKey);
      const details = Array.isArray(res.body.details)
        ? (res.body.details as Array<{ path: string; message: string }>)
            .map((d) => `${d.path}: ${d.message}`)
            .slice(0, 2)
            .join('; ')
        : String(res.body.message ?? 'Malformed payload rejected');

      pushFeedback({
        httpStatus: res.httpStatus,
        statusLabel: res.httpStatus === 400 ? 'Rejected (Malformed)' : 'Unexpected Response',
        ok: false,
        summary: details,
      });
    } finally {
      setBusy(false);
    }
  }

  async function handleTestUnauthorized() {
    setBusy(true);
    try {
      const payload = buildScenarioPayload({
        scenario: 'normal',
        deviceId: selectedDeviceId,
        bootSessionId: 'BOOT-UNAUTH',
        sequenceNumber: 1,
        deviceUptimeSeconds: 60,
      });
      const res = await submitTelemetry(payload, null);
      pushFeedback({
        httpStatus: res.httpStatus,
        statusLabel: res.httpStatus === 401 ? 'Rejected (Unauthorized)' : 'Unexpected Response',
        ok: false,
        summary: String(res.body.message ?? 'Missing API key rejected'),
      });
    } finally {
      setBusy(false);
    }
  }

  async function handleSeedDemo() {
    setBusy(true);
    try {
      const res = await triggerSeedSimulation(apiKey);
      pushFeedback({
        httpStatus: res.httpStatus,
        statusLabel: res.ok ? 'Demo Seeded' : 'Rejected',
        ok: res.ok,
        summary: res.ok
          ? `Inserted ${res.body.inserted ?? 0} fixtures (${res.body.duplicates ?? 0} already present)`
          : String(res.body.message ?? 'Seed failed'),
      });
      await refreshData();
    } finally {
      setBusy(false);
    }
  }

  async function handleResetSimulated() {
    setBusy(true);
    try {
      const res = await triggerResetSimulation(undefined, apiKey);
      pushFeedback({
        httpStatus: res.httpStatus,
        statusLabel: res.ok ? 'Simulated Data Cleared' : 'Rejected',
        ok: res.ok,
        summary: res.ok
          ? `Removed ${res.body.deleted_readings ?? 0} readings and ${res.body.deleted_events ?? 0} events`
          : String(res.body.message ?? 'Reset failed'),
      });
      setFilters(INITIAL_FILTERS);
      await refreshData();
    } finally {
      setBusy(false);
    }
  }

  const deviceOptions = useMemo(() => {
    const map = new Map<string, string>();
    for (const def of DEFAULT_SIMULATED_DEVICES) {
      map.set(def.device_id, def.display_name);
    }
    for (const dev of devices) {
      map.set(dev.device_id, dev.display_name);
    }
    return Array.from(map.entries());
  }, [devices]);

  return (
    <div className="min-h-screen flex flex-col bg-surface text-on-surface">
      {/* Top Prototype Disclaimer Strip */}
      <div className="bg-surface-container-low border-b border-outline-variant px-page-margin-mobile sm:px-page-margin py-gutter-xs">
        <div className="max-w-7xl mx-auto flex flex-wrap items-center justify-between gap-gutter-sm">
          <div className="flex items-center gap-gutter-xs text-on-surface-variant">
            <span className="material-symbols-outlined text-body-md" aria-hidden="true">
              info
            </span>
            <span className="font-body text-body-sm">{PROTOTYPE_DISCLAIMER}</span>
          </div>
          <span className="hidden md:inline font-body text-body-sm text-on-surface-variant">
            Milestone 1 Telemetry · Not a replacement for local OLED, GSM/SMS, or SD-card alerts
          </span>
        </div>
      </div>

      {/* Top Header Bar */}
      <header className="bg-surface-container-lowest border-b border-outline-variant px-page-margin-mobile sm:px-page-margin py-gutter-md sm:py-gutter-lg sticky top-0 z-20">
        <div className="max-w-7xl mx-auto flex flex-wrap items-center justify-between gap-gutter-md">
          <div className="flex items-center gap-gutter-md">
            <div className="w-10 h-10 rounded bg-primary text-on-primary flex items-center justify-center shrink-0">
              <span className="material-symbols-outlined text-headline-md" aria-hidden="true">
                vaccines
              </span>
            </div>
            <div className="flex flex-col">
              <div className="flex flex-wrap items-center gap-gutter-sm">
                <h1 className="font-headline text-headline-sm sm:text-headline-md text-on-surface">
                  Vaccine Carrier Monitor
                </h1>
                <span
                  role="status"
                  className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-sim-container text-on-sim-container border border-sim"
                >
                  <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                    science
                  </span>
                  <span className="font-label text-label-md">SIMULATED</span>
                </span>
              </div>
              <p className="font-body text-body-sm text-on-surface-variant">
                Cold-Chain Thermal Compliance (2.0 °C – 8.0 °C)
              </p>
            </div>
          </div>

          <div className="flex flex-wrap items-center gap-gutter-sm sm:gap-gutter-md">
            {/* Device Selector */}
            <div className="flex items-center gap-gutter-sm bg-surface-container-low border border-outline-variant rounded px-gutter-md py-gutter-xs">
              <span
                className="material-symbols-outlined text-body-md text-on-surface-variant"
                aria-hidden="true"
              >
                memory
              </span>
              <label htmlFor="device-select" className="sr-only">
                Active Device
              </label>
              <select
                id="device-select"
                value={selectedDeviceId}
                onChange={(e) => {
                  setSelectedDeviceId(e.target.value);
                  setFilters(INITIAL_FILTERS);
                }}
                className="bg-transparent border-none p-0 pr-6 font-mono text-mono-sm text-on-surface focus:ring-0"
              >
                {deviceOptions.map(([id, label]) => (
                  <option key={id} value={id}>
                    {label}
                  </option>
                ))}
              </select>
            </div>

            {/* Freshness Pill */}
            {headerFreshness.operationalState === 'no_data' ? (
              <span className="inline-flex items-center gap-gutter-xs px-gutter-md py-gutter-xs rounded-full bg-surface-container text-on-surface-variant border border-outline-variant">
                <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                  hourglass_empty
                </span>
                <span className="font-label text-label-md">No Data</span>
              </span>
            ) : headerFreshness.isStale ? (
              <span className="inline-flex items-center gap-gutter-xs px-gutter-md py-gutter-xs rounded-full bg-stale-container text-on-stale-container border border-stale">
                <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                  wifi_off
                </span>
                <span className="font-label text-label-md tabular-nums">
                  Stale · {formatRelativeAge(headerFreshness.ageSeconds)}
                </span>
              </span>
            ) : (
              <span className="inline-flex items-center gap-gutter-xs px-gutter-md py-gutter-xs rounded-full bg-normal-container text-on-normal-container border border-normal">
                <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                  wifi
                </span>
                <span className="font-label text-label-md tabular-nums">
                  Fresh · {formatRelativeAge(headerFreshness.ageSeconds)}
                </span>
              </span>
            )}

            {/* Simulator Controls Toggle */}
            <button
              type="button"
              onClick={() => setDrawerOpen((prev) => !prev)}
              aria-expanded={drawerOpen}
              className={`inline-flex items-center justify-center gap-gutter-sm px-gutter-lg py-gutter-sm rounded transition-colors duration-state-change ease-state-change focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-primary ${
                drawerOpen
                  ? 'bg-primary-container text-on-primary-container'
                  : 'bg-primary text-on-primary hover:bg-primary-container'
              }`}
            >
              <span className="material-symbols-outlined text-body-lg" aria-hidden="true">
                tune
              </span>
              <span className="font-label text-label-lg">
                {drawerOpen ? 'Simulator Open' : 'Simulator Controls'}
              </span>
            </button>
          </div>
        </div>
      </header>

      {/* Main Split Workspace */}
      <div className="flex-1 flex flex-col lg:flex-row">
        <main className="flex-1 px-page-margin-mobile sm:px-page-margin py-gutter-lg sm:py-gutter-xl overflow-x-hidden">
          <div className="max-w-7xl mx-auto flex flex-col gap-gutter-xl">
            {errorBanner && (
              <div
                role="alert"
                className="bg-error-container text-on-error-container border border-error rounded-lg px-gutter-lg py-gutter-md flex items-center justify-between gap-gutter-md"
              >
                <span className="font-body text-body-sm flex items-center gap-gutter-sm">
                  <span className="material-symbols-outlined text-body-lg" aria-hidden="true">
                    error
                  </span>
                  {errorBanner}
                </span>
                <button
                  type="button"
                  onClick={() => void refreshData()}
                  className="px-gutter-md py-gutter-xs rounded bg-surface-container-lowest text-on-error-container border border-error font-label text-label-md"
                >
                  Retry
                </button>
              </div>
            )}

            <HeroStatusSection
              device={activeDevice}
              nowMs={nowMs}
              staleThresholdSeconds={staleThresholdSeconds}
            />

            <TemperatureTrendChart
              readings={chartReadings}
              staleThresholdSeconds={staleThresholdSeconds}
            />

            <HistoryEventsSection
              activeTab={activeTab}
              onTabChange={setActiveTab}
              readings={tableReadings}
              totalReadings={totalReadings}
              events={events}
              totalEvents={totalEvents}
              availableSessions={availableSessions}
              filters={filters}
              onFiltersChange={setFilters}
              onResetFilters={() => setFilters(INITIAL_FILTERS)}
              loading={loading}
            />
          </div>
        </main>

        <SimulatorDrawer
          open={drawerOpen}
          onClose={() => setDrawerOpen(false)}
          deviceId={selectedDeviceId}
          apiKey={apiKey}
          onApiKeyChange={setApiKey}
          busy={busy}
          onRunScenario={(scenario) => void handleRunScenario(scenario)}
          onTestMalformed={() => void handleTestMalformed()}
          onTestUnauthorized={() => void handleTestUnauthorized()}
          onSeedDemo={() => void handleSeedDemo()}
          onResetSimulated={() => void handleResetSimulated()}
          feedbackLog={feedbackLog}
        />
      </div>

      {/* Persistent Footer Disclaimer */}
      <footer className="bg-surface-container-low border-t border-outline-variant px-page-margin-mobile sm:px-page-margin py-gutter-md">
        <div className="max-w-7xl mx-auto flex flex-wrap items-center justify-between gap-gutter-sm text-on-surface-variant">
          <span className="font-body text-body-sm">{PROTOTYPE_DISCLAIMER}</span>
          <span className="font-mono text-mono-sm">
            Environment: SIMULATED · VC-WEB-001 Milestone 1
          </span>
        </div>
      </footer>
    </div>
  );
}
