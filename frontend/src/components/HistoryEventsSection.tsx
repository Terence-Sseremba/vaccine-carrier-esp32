import {
  formatUptimeSeconds,
  formatUtcTimestamp,
  type ReadingState,
  type StoredEvent,
  type StoredReading,
} from '../../../shared/src/index.js';
import { EventTypeBadge, StateBadge } from './StateBadge';

export interface HistoryFiltersState {
  states: ReadingState[];
  validity: 'all' | 'valid' | 'invalid';
  sessionId: string;
  sort: 'newest' | 'oldest';
}

interface HistoryEventsSectionProps {
  activeTab: 'readings' | 'events';
  onTabChange: (tab: 'readings' | 'events') => void;
  readings: StoredReading[];
  totalReadings: number;
  events: StoredEvent[];
  totalEvents: number;
  availableSessions: string[];
  filters: HistoryFiltersState;
  onFiltersChange: (next: HistoryFiltersState) => void;
  onResetFilters: () => void;
  loading: boolean;
}

const STATE_OPTIONS: Array<{ value: ReadingState; label: string; chipClass: string }> = [
  {
    value: 'normal',
    label: 'Normal',
    chipClass: 'bg-normal-container text-on-normal-container',
  },
  {
    value: 'low_alert',
    label: 'Low Alert',
    chipClass: 'bg-low-alert-container text-on-low-alert-container',
  },
  {
    value: 'high_alert',
    label: 'High Alert',
    chipClass: 'bg-high-alert-container text-on-high-alert-container',
  },
  {
    value: 'invalid_sensor',
    label: 'Invalid Sensor',
    chipClass: 'bg-invalid-sensor-container text-on-invalid-sensor-container',
  },
];

export function HistoryEventsSection({
  activeTab,
  onTabChange,
  readings,
  totalReadings,
  events,
  totalEvents,
  availableSessions,
  filters,
  onFiltersChange,
  onResetFilters,
  loading,
}: HistoryEventsSectionProps) {
  const hasActiveFilters =
    filters.states.length > 0 || filters.validity !== 'all' || filters.sessionId !== '';

  function handleStateSelect(value: string) {
    if (value === 'all') {
      onFiltersChange({ ...filters, states: [] });
      return;
    }
    const typed = value as ReadingState;
    if (filters.states.includes(typed)) {
      onFiltersChange({
        ...filters,
        states: filters.states.filter((s) => s !== typed),
      });
    } else {
      onFiltersChange({
        ...filters,
        states: [...filters.states, typed],
      });
    }
  }

  function removeStateFilter(state: ReadingState) {
    onFiltersChange({
      ...filters,
      states: filters.states.filter((s) => s !== state),
    });
  }

  return (
    <section
      aria-labelledby="history-heading"
      className="bg-surface-container-lowest border border-outline-variant rounded-lg p-gutter-lg sm:p-gutter-xl flex flex-col gap-gutter-lg"
    >
      {/* Section Header + Tabs + Controls */}
      <div className="flex flex-wrap items-center justify-between gap-gutter-md">
        <div className="flex flex-wrap items-center gap-gutter-sm">
          <h2 id="history-heading" className="font-headline text-headline-sm text-on-surface">
            History &amp; Events
          </h2>
          <div
            className="inline-flex rounded bg-surface-container-low p-gutter-xs border border-outline-variant"
            role="tablist"
            aria-label="History views"
          >
            <button
              type="button"
              role="tab"
              aria-selected={activeTab === 'readings'}
              onClick={() => onTabChange('readings')}
              className={`px-gutter-md py-gutter-xs rounded font-label text-label-md transition-colors duration-state-change ${
                activeTab === 'readings'
                  ? 'bg-surface-container-lowest text-on-surface shadow-sm'
                  : 'text-on-surface-variant hover:text-on-surface'
              }`}
            >
              Readings History ({totalReadings})
            </button>
            <button
              type="button"
              role="tab"
              aria-selected={activeTab === 'events'}
              onClick={() => onTabChange('events')}
              className={`px-gutter-md py-gutter-xs rounded font-label text-label-md transition-colors duration-state-change ${
                activeTab === 'events'
                  ? 'bg-surface-container-lowest text-on-surface shadow-sm'
                  : 'text-on-surface-variant hover:text-on-surface'
              }`}
            >
              Event Log ({totalEvents})
            </button>
          </div>
        </div>

        {/* Filter Controls */}
        <div className="flex flex-wrap items-center gap-gutter-sm">
          {activeTab === 'readings' && (
            <>
              <select
                aria-label="Filter by state"
                value={filters.states.length === 1 ? filters.states[0] : 'all'}
                onChange={(e) => handleStateSelect(e.target.value)}
                className="rounded border-outline-variant bg-surface-container-lowest font-body text-body-sm text-on-surface py-gutter-xs pl-gutter-md pr-8 focus:border-primary focus:ring-primary"
              >
                <option value="all">
                  {filters.states.length > 1
                    ? `States (${filters.states.length} active)`
                    : 'State: All'}
                </option>
                {STATE_OPTIONS.map((opt) => (
                  <option key={opt.value} value={opt.value}>
                    {filters.states.includes(opt.value) ? `✓ ${opt.label}` : opt.label}
                  </option>
                ))}
              </select>

              <select
                aria-label="Filter by validity"
                value={filters.validity}
                onChange={(e) =>
                  onFiltersChange({
                    ...filters,
                    validity: e.target.value as HistoryFiltersState['validity'],
                  })
                }
                className="rounded border-outline-variant bg-surface-container-lowest font-body text-body-sm text-on-surface py-gutter-xs pl-gutter-md pr-8 focus:border-primary focus:ring-primary"
              >
                <option value="all">Validity: All</option>
                <option value="valid">Validity: Valid</option>
                <option value="invalid">Validity: Invalid</option>
              </select>
            </>
          )}

          {availableSessions.length > 0 && (
            <select
              aria-label="Filter by boot session"
              value={filters.sessionId}
              onChange={(e) => onFiltersChange({ ...filters, sessionId: e.target.value })}
              className="rounded border-outline-variant bg-surface-container-lowest font-mono text-mono-sm text-on-surface py-gutter-xs pl-gutter-md pr-8 focus:border-primary focus:ring-primary"
            >
              <option value="">Session: All</option>
              {availableSessions.map((session) => (
                <option key={session} value={session}>
                  {session}
                </option>
              ))}
            </select>
          )}

          <select
            aria-label="Sort order"
            value={filters.sort}
            onChange={(e) =>
              onFiltersChange({
                ...filters,
                sort: e.target.value as 'newest' | 'oldest',
              })
            }
            className="rounded border-outline-variant bg-surface-container-lowest font-body text-body-sm text-on-surface py-gutter-xs pl-gutter-md pr-8 focus:border-primary focus:ring-primary"
          >
            <option value="newest">Sort: Newest First</option>
            <option value="oldest">Sort: Oldest First</option>
          </select>

          {hasActiveFilters && (
            <button
              type="button"
              onClick={onResetFilters}
              className="px-gutter-md py-gutter-xs rounded bg-surface-container-lowest text-on-surface border border-outline-variant hover:bg-surface-container-low font-label text-label-md"
            >
              Reset Filters
            </button>
          )}
        </div>
      </div>

      {/* Quick Multi-State Toggle Chips & Active Filter Bar */}
      {activeTab === 'readings' && (
        <div className="bg-surface-container-low border border-outline-variant rounded-lg px-gutter-lg py-gutter-md flex flex-wrap items-center gap-gutter-sm">
          <span className="font-label text-label-md text-on-surface-variant mr-gutter-xs">
            Quick State Filter:
          </span>
          {STATE_OPTIONS.map((opt) => {
            const active = filters.states.includes(opt.value);
            return (
              <button
                key={opt.value}
                type="button"
                onClick={() => handleStateSelect(opt.value)}
                className={`inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full font-label text-label-md border transition-colors duration-state-change ${
                  active
                    ? `${opt.chipClass} border-current`
                    : 'bg-surface-container-lowest text-on-surface-variant border-outline-variant hover:text-on-surface'
                }`}
              >
                {opt.label}
                {active && (
                  <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                    close
                  </span>
                )}
              </button>
            );
          })}

          {filters.sessionId && (
            <button
              type="button"
              onClick={() => onFiltersChange({ ...filters, sessionId: '' })}
              className="inline-flex items-center gap-gutter-xs px-gutter-sm py-gutter-xs rounded-full bg-surface-container text-on-surface font-mono text-mono-sm border border-outline-variant"
            >
              Session: {filters.sessionId}
              <span className="material-symbols-outlined text-body-sm" aria-hidden="true">
                close
              </span>
            </button>
          )}

          {filters.states.length > 0 && (
            <button
              type="button"
              onClick={() => filters.states.forEach((s) => removeStateFilter(s))}
              className="ml-auto font-label text-label-md text-primary hover:underline"
            >
              Clear state filter
            </button>
          )}
        </div>
      )}

      {/* Content Area */}
      {loading && readings.length === 0 && events.length === 0 ? (
        <div className="py-10 text-center font-body text-body-md text-on-surface-variant">
          Loading persistent telemetry records…
        </div>
      ) : activeTab === 'readings' ? (
        readings.length === 0 ? (
          <div className="py-10 text-center bg-surface-container-low rounded-lg border border-dashed border-outline-variant flex flex-col items-center gap-gutter-sm">
            <span className="material-symbols-outlined text-headline-lg text-on-surface-variant">
              filter_list_off
            </span>
            <p className="font-body text-body-md text-on-surface-variant">
              No stored readings match the current filters.
            </p>
            {hasActiveFilters && (
              <button
                type="button"
                onClick={onResetFilters}
                className="px-gutter-md py-gutter-xs rounded bg-primary text-on-primary font-label text-label-md"
              >
                Reset Filters
              </button>
            )}
          </div>
        ) : (
          <div className="bg-surface-container-lowest border border-outline-variant rounded-lg overflow-hidden">
            {/* Desktop Table */}
            <div className="hidden md:block overflow-x-auto">
              <table className="w-full text-left border-collapse">
                <thead className="bg-surface-container-low border-b border-outline-variant">
                  <tr>
                    <th
                      scope="col"
                      aria-sort={filters.sort === 'newest' ? 'descending' : 'ascending'}
                      className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                    >
                      Server Receipt Time
                    </th>
                    <th
                      scope="col"
                      className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                    >
                      Temperature
                    </th>
                    <th
                      scope="col"
                      className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                    >
                      State
                    </th>
                    <th
                      scope="col"
                      className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                    >
                      Validity
                    </th>
                    <th
                      scope="col"
                      className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                    >
                      Device Uptime
                    </th>
                    <th
                      scope="col"
                      className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                    >
                      Boot/Session ID
                    </th>
                    <th
                      scope="col"
                      className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                    >
                      Seq #
                    </th>
                    <th
                      scope="col"
                      className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                    >
                      Source
                    </th>
                  </tr>
                </thead>
                <tbody className="divide-y divide-outline-variant">
                  {readings.map((row) => (
                    <tr key={row.id} className="hover:bg-surface-container-low">
                      <td className="px-gutter-lg py-gutter-md font-mono text-mono-sm text-on-surface tabular-nums whitespace-nowrap">
                        {formatUtcTimestamp(row.received_at)}
                      </td>
                      <td className="px-gutter-lg py-gutter-md whitespace-nowrap">
                        {row.sensor_valid && row.temperature_c !== null ? (
                          <span
                            className={`font-mono text-mono-md tabular-nums ${
                              row.reading_state === 'low_alert'
                                ? 'text-low-alert font-semibold'
                                : row.reading_state === 'high_alert'
                                  ? 'text-high-alert font-semibold'
                                  : 'text-on-surface'
                            }`}
                          >
                            {row.temperature_c.toFixed(1)} °C
                          </span>
                        ) : (
                          <span className="font-mono text-mono-md text-invalid-sensor line-through tabular-nums">
                            {row.raw_temperature_c !== null
                              ? `${row.raw_temperature_c.toFixed(1)} °C`
                              : 'FAULT'}
                          </span>
                        )}
                      </td>
                      <td className="px-gutter-lg py-gutter-md whitespace-nowrap">
                        <StateBadge state={row.reading_state} />
                      </td>
                      <td className="px-gutter-lg py-gutter-md whitespace-nowrap">
                        <span
                          className={`font-label text-label-md ${
                            row.sensor_valid ? 'text-normal' : 'text-invalid-sensor'
                          }`}
                        >
                          {row.sensor_valid ? 'Valid' : 'Invalid'}
                        </span>
                      </td>
                      <td className="px-gutter-lg py-gutter-md font-mono text-mono-sm text-on-surface-variant tabular-nums whitespace-nowrap">
                        {formatUptimeSeconds(row.device_uptime_seconds)}
                      </td>
                      <td className="px-gutter-lg py-gutter-md font-mono text-mono-sm text-on-surface-variant tabular-nums whitespace-nowrap">
                        {row.boot_session_id}
                      </td>
                      <td className="px-gutter-lg py-gutter-md font-mono text-mono-sm text-on-surface-variant tabular-nums whitespace-nowrap">
                        #{String(row.sequence_number).padStart(4, '0')}
                      </td>
                      <td className="px-gutter-lg py-gutter-md whitespace-nowrap">
                        <span className="px-gutter-sm py-gutter-xs rounded bg-sim-container text-on-sim-container font-label text-label-md">
                          {row.is_simulated ? 'Simulated' : 'Device'}
                        </span>
                      </td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>

            {/* Mobile Card List */}
            <div className="md:hidden divide-y divide-outline-variant">
              {readings.map((row) => (
                <div
                  key={row.id}
                  className="p-gutter-lg flex items-center justify-between gap-gutter-sm"
                >
                  <div className="flex flex-col gap-gutter-xs">
                    {row.sensor_valid && row.temperature_c !== null ? (
                      <span className="font-mono text-mono-md text-on-surface tabular-nums">
                        {row.temperature_c.toFixed(1)} °C
                      </span>
                    ) : (
                      <span className="font-mono text-mono-md text-invalid-sensor line-through tabular-nums">
                        {row.raw_temperature_c !== null
                          ? `${row.raw_temperature_c.toFixed(1)} °C`
                          : 'FAULT'}
                      </span>
                    )}
                    <span className="font-mono text-mono-sm text-on-surface-variant tabular-nums">
                      {formatUtcTimestamp(row.received_at)} · #
                      {String(row.sequence_number).padStart(4, '0')}
                    </span>
                    <span className="font-mono text-mono-sm text-on-surface-variant tabular-nums">
                      Uptime: {formatUptimeSeconds(row.device_uptime_seconds)} ·{' '}
                      {row.boot_session_id}
                    </span>
                  </div>
                  <div className="flex flex-col items-end gap-gutter-xs">
                    <StateBadge state={row.reading_state} />
                    <span className="px-gutter-sm py-0.5 rounded bg-sim-container text-on-sim-container font-label text-label-sm">
                      {row.is_simulated ? 'Simulated' : 'Device'}
                    </span>
                  </div>
                </div>
              ))}
            </div>
          </div>
        )
      ) : events.length === 0 ? (
        <div className="py-10 text-center bg-surface-container-low rounded-lg border border-dashed border-outline-variant font-body text-body-md text-on-surface-variant">
          No cold-chain state transition events recorded yet.
        </div>
      ) : (
        <div className="bg-surface-container-lowest border border-outline-variant rounded-lg overflow-hidden">
          <div className="overflow-x-auto">
            <table className="w-full text-left border-collapse">
              <thead className="bg-surface-container-low border-b border-outline-variant">
                <tr>
                  <th
                    scope="col"
                    className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                  >
                    Server Event Time
                  </th>
                  <th
                    scope="col"
                    className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                  >
                    Event
                  </th>
                  <th
                    scope="col"
                    className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                  >
                    Details
                  </th>
                  <th
                    scope="col"
                    className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                  >
                    Session / Seq
                  </th>
                  <th
                    scope="col"
                    className="px-gutter-lg py-gutter-md font-label text-label-md text-on-surface-variant"
                  >
                    Source
                  </th>
                </tr>
              </thead>
              <tbody className="divide-y divide-outline-variant">
                {events.map((ev) => (
                  <tr key={ev.id} className="hover:bg-surface-container-low">
                    <td className="px-gutter-lg py-gutter-md font-mono text-mono-sm text-on-surface tabular-nums whitespace-nowrap">
                      {formatUtcTimestamp(ev.created_at)}
                    </td>
                    <td className="px-gutter-lg py-gutter-md whitespace-nowrap">
                      <EventTypeBadge eventType={ev.event_type} />
                    </td>
                    <td className="px-gutter-lg py-gutter-md font-body text-body-sm text-on-surface">
                      {ev.message}
                    </td>
                    <td className="px-gutter-lg py-gutter-md font-mono text-mono-sm text-on-surface-variant tabular-nums whitespace-nowrap">
                      {ev.boot_session_id}
                      {ev.sequence_number !== null
                        ? ` · #${String(ev.sequence_number).padStart(4, '0')}`
                        : ''}
                    </td>
                    <td className="px-gutter-lg py-gutter-md whitespace-nowrap">
                      <span className="px-gutter-sm py-gutter-xs rounded bg-sim-container text-on-sim-container font-label text-label-md">
                        {ev.is_simulated ? 'Simulated' : 'Device'}
                      </span>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </div>
      )}
    </section>
  );
}
