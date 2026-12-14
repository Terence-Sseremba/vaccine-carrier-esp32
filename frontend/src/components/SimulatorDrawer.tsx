import { formatUtcTimestamp, type SimulatorScenarioKey } from '../../../shared/src/index.js';
import type { ApiSubmissionResult } from '../lib/api';

interface SimulatorDrawerProps {
  open: boolean;
  onClose: () => void;
  deviceId: string;
  apiKey: string;
  onApiKeyChange: (val: string) => void;
  busy: boolean;
  onRunScenario: (scenario: SimulatorScenarioKey) => void;
  onTestMalformed: () => void;
  onTestUnauthorized: () => void;
  onSeedDemo: () => void;
  onResetSimulated: () => void;
  feedbackLog: ApiSubmissionResult[];
}

export function SimulatorDrawer({
  open,
  onClose,
  deviceId,
  apiKey,
  onApiKeyChange,
  busy,
  onRunScenario,
  onTestMalformed,
  onTestUnauthorized,
  onSeedDemo,
  onResetSimulated,
  feedbackLog,
}: SimulatorDrawerProps) {
  if (!open) return null;

  return (
    <aside
      aria-labelledby="drawer-sim-title"
      className="w-full lg:w-[400px] bg-surface-container-lowest border-t lg:border-t-0 lg:border-l border-outline-variant shadow-xl flex flex-col shrink-0 transition-transform duration-drawer-enter ease-drawer-enter"
    >
      <header className="px-gutter-xl py-gutter-lg border-b border-outline-variant flex items-center justify-between gap-gutter-sm">
        <div className="flex items-center gap-gutter-sm">
          <span className="material-symbols-outlined text-sim" aria-hidden="true">
            science
          </span>
          <h2 id="drawer-sim-title" className="font-headline text-headline-sm text-on-surface">
            Simulator Controls
          </h2>
        </div>
        <button
          type="button"
          onClick={onClose}
          aria-label="Close simulator drawer"
          className="inline-flex items-center justify-center w-8 h-8 rounded text-on-surface-variant hover:bg-surface-container-low"
        >
          <span className="material-symbols-outlined text-headline-md">close</span>
        </button>
      </header>

      <div className="p-gutter-xl flex flex-col gap-gutter-lg flex-1 overflow-y-auto">
        <div className="bg-sim-container text-on-sim-container border border-sim rounded p-gutter-md flex items-start gap-gutter-sm">
          <span className="material-symbols-outlined text-body-lg shrink-0" aria-hidden="true">
            warning
          </span>
          <p className="font-body text-body-sm">
            Milestone 1 Demo Tool: Injects simulated payloads tagged as{' '}
            <span className="font-semibold">SIMULATED</span> for{' '}
            <span className="font-mono font-semibold">{deviceId}</span> via authenticated{' '}
            <code className="font-mono text-mono-sm">POST /api/v1/telemetry</code>.
          </p>
        </div>

        {/* Ingestion API Key Input */}
        <div className="flex flex-col gap-gutter-xs">
          <label htmlFor="sim-api-key" className="font-label text-label-md text-on-surface-variant">
            Ingestion API Key (<code className="font-mono">X-API-Key</code>)
          </label>
          <input
            id="sim-api-key"
            type="password"
            value={apiKey}
            onChange={(e) => onApiKeyChange(e.target.value)}
            placeholder="Enter local INGEST_API_KEY"
            className="w-full rounded border-outline-variant bg-surface-container-low font-mono text-mono-sm text-on-surface px-gutter-md py-gutter-sm focus:border-primary focus:ring-primary"
          />
        </div>

        {/* One-Click Test Scenarios */}
        <div className="flex flex-col gap-gutter-sm">
          <span className="font-label text-label-md text-on-surface-variant">
            One-Click Test Scenarios
          </span>

          <button
            type="button"
            disabled={busy}
            onClick={() => onRunScenario('normal')}
            className="w-full text-left px-gutter-md py-gutter-md rounded border border-normal bg-normal-container text-on-normal-container flex items-center justify-between hover:opacity-90 disabled:opacity-50"
          >
            <span className="flex items-center gap-gutter-sm font-label text-label-lg">
              <span className="material-symbols-outlined text-body-lg" aria-hidden="true">
                check_circle
              </span>
              Normal (2–8 °C)
            </span>
            <span className="font-mono text-mono-sm">4.6 °C</span>
          </button>

          <button
            type="button"
            disabled={busy}
            onClick={() => onRunScenario('low')}
            className="w-full text-left px-gutter-md py-gutter-md rounded border border-low-alert bg-low-alert-container text-on-low-alert-container flex items-center justify-between hover:opacity-90 disabled:opacity-50"
          >
            <span className="flex items-center gap-gutter-sm font-label text-label-lg">
              <span className="material-symbols-outlined text-body-lg" aria-hidden="true">
                ac_unit
              </span>
              Low (&lt; 2 °C)
            </span>
            <span className="font-mono text-mono-sm">1.2 °C</span>
          </button>

          <button
            type="button"
            disabled={busy}
            onClick={() => onRunScenario('high')}
            className="w-full text-left px-gutter-md py-gutter-md rounded border border-high-alert bg-high-alert-container text-on-high-alert-container flex items-center justify-between hover:opacity-90 disabled:opacity-50"
          >
            <span className="flex items-center gap-gutter-sm font-label text-label-lg">
              <span className="material-symbols-outlined text-body-lg" aria-hidden="true">
                local_fire_department
              </span>
              High (&gt; 8 °C)
            </span>
            <span className="font-mono text-mono-sm">9.8 °C</span>
          </button>

          <button
            type="button"
            disabled={busy}
            onClick={() => onRunScenario('invalid')}
            className="w-full text-left px-gutter-md py-gutter-md rounded border border-invalid-sensor bg-invalid-sensor-container text-on-invalid-sensor-container flex items-center justify-between hover:opacity-90 disabled:opacity-50"
          >
            <span className="flex items-center gap-gutter-sm font-label text-label-lg">
              <span className="material-symbols-outlined text-body-lg" aria-hidden="true">
                sensors_off
              </span>
              Invalid Sensor
            </span>
            <span className="font-mono text-mono-sm">FAULT</span>
          </button>

          <button
            type="button"
            disabled={busy}
            onClick={() => onRunScenario('recovery')}
            className="w-full text-left px-gutter-md py-gutter-md rounded border border-primary bg-surface-container-low text-on-surface flex items-center justify-between hover:bg-surface-container disabled:opacity-50"
          >
            <span className="flex items-center gap-gutter-sm font-label text-label-lg">
              <span
                className="material-symbols-outlined text-body-lg text-primary"
                aria-hidden="true"
              >
                restart_alt
              </span>
              Recovery (Return to 2–8 °C)
            </span>
            <span className="font-mono text-mono-sm">4.4 °C</span>
          </button>

          <button
            type="button"
            disabled={busy}
            onClick={() => onRunScenario('stale')}
            className="w-full text-left px-gutter-md py-gutter-md rounded border border-stale bg-stale-container text-on-stale-container flex items-center justify-between hover:opacity-90 disabled:opacity-50"
          >
            <span className="flex items-center gap-gutter-sm font-label text-label-lg">
              <span className="material-symbols-outlined text-body-lg" aria-hidden="true">
                schedule
              </span>
              Stale / Disconnected
            </span>
            <span className="font-mono text-mono-sm">+18m gap</span>
          </button>
        </div>

        {/* Contract Rejection & Fixture Verification */}
        <div className="flex flex-col gap-gutter-sm pt-gutter-md border-t border-outline-variant">
          <span className="font-label text-label-md text-on-surface-variant">
            Validation, Auth &amp; Fixture Checks
          </span>
          <div className="grid grid-cols-2 gap-gutter-sm">
            <button
              type="button"
              disabled={busy}
              onClick={onTestMalformed}
              className="px-gutter-md py-gutter-sm rounded border border-error bg-error-container text-on-error-container font-label text-label-md hover:opacity-90 disabled:opacity-50"
            >
              Test 400 Malformed
            </button>
            <button
              type="button"
              disabled={busy}
              onClick={onTestUnauthorized}
              className="px-gutter-md py-gutter-sm rounded border border-error bg-error-container text-on-error-container font-label text-label-md hover:opacity-90 disabled:opacity-50"
            >
              Test 401 Unauth
            </button>
            <button
              type="button"
              disabled={busy}
              onClick={onSeedDemo}
              className="px-gutter-md py-gutter-sm rounded border border-outline-variant bg-surface-container-low text-on-surface font-label text-label-md hover:bg-surface-container disabled:opacity-50"
            >
              Seed Demo Data
            </button>
            <button
              type="button"
              disabled={busy}
              onClick={onResetSimulated}
              className="px-gutter-md py-gutter-sm rounded border border-outline-variant bg-surface-container-low text-on-surface-variant font-label text-label-md hover:bg-surface-container disabled:opacity-50"
            >
              Reset Sim Data
            </button>
          </div>
        </div>

        {/* Recent API Submission Feedback */}
        <div className="flex flex-col gap-gutter-sm pt-gutter-md border-t border-outline-variant">
          <span className="font-label text-label-md text-on-surface-variant">
            Recent API Submission Feedback
          </span>

          {feedbackLog.length === 0 ? (
            <p className="font-body text-body-sm text-on-surface-variant bg-surface-container-low rounded p-gutter-md border border-outline-variant">
              Trigger any scenario or validation check above to inspect live API responses.
            </p>
          ) : (
            feedbackLog.map((entry) => (
              <div
                key={entry.id}
                className={`rounded border p-gutter-md flex flex-col gap-gutter-xs ${
                  entry.ok
                    ? 'border-normal bg-normal-container text-on-normal-container'
                    : 'border-error bg-error-container text-on-error-container'
                }`}
              >
                <div className="flex items-center justify-between gap-gutter-sm">
                  <span className="font-label text-label-md flex items-center gap-gutter-xs">
                    <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                      {entry.ok ? 'check_circle' : 'error'}
                    </span>
                    {entry.httpStatus} {entry.statusLabel}
                  </span>
                  <span className="font-mono text-mono-sm tabular-nums">
                    {formatUtcTimestamp(entry.timestampIso).replace(/^\d{4}-\d{2}-\d{2}\s/, '')}
                  </span>
                </div>
                <p className="font-mono text-mono-sm break-words">{entry.summary}</p>
              </div>
            ))
          )}
        </div>
      </div>
    </aside>
  );
}
