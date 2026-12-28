import {
  BUG_TYPES,
  PLANT_STATES,
  formatCountdownMs,
  formatSecondsMs,
} from "../lib/plantVideoConfig";

export default function PlantDebugPanel({
  machine,
  loadedCount,
  totalVideos,
  liveMoisture,
  isSimulatingSensor,
  dryThreshold,
  onDryThresholdChange,
  boredDelaySec,
  onBoredDelayChange,
  onInjectSimMoisture,
  onClearSimSensor,
  onClose,
}) {
  const activeBugLabel =
    machine.activeBug === BUG_TYPES.FLY ? "fly (flying_bug.mp4)" : "ladybug (ladybug.mp4)";

  const stateSubLabel =
    machine.state === PLANT_STATES.IDLE
      ? machine.boredPhase === "post_bug_idle"
        ? "post-bug idle"
        : "waiting"
      : machine.state === PLANT_STATES.GETTING_WATERED
        ? `loop ${Math.min(machine.wateringLoopsCompleted + 1, machine.wateringTargetLoops)}/${machine.wateringTargetLoops}`
        : machine.state === PLANT_STATES.BORED_BUG
          ? `watching ${machine.playingBug || machine.activeBug}`
          : machine.state === PLANT_STATES.NEEDS_WATER
            ? "critical loop"
            : `${formatSecondsMs(machine.videoMeta.durationMs)} reaction`;

  const currentMoistureBase = typeof liveMoisture === "number" ? liveMoisture : 15;

  return (
    <aside className="plant-debug-panel" aria-label="Plant State Debug and Demo Panel">
      <div className="plant-debug-header">
        <div>
          <span className="plant-debug-title">Plant State Demo / Debug</span>
          <span className="plant-debug-kbd">Key: D</span>
        </div>
        <button
          type="button"
          className="plant-debug-close"
          onClick={onClose}
          aria-label="Close debug panel"
        >
          ✕
        </button>
      </div>

      <div className="plant-debug-metrics">
        <div className="plant-debug-stat">
          <span className="plant-debug-label">State</span>
          <strong className="plant-debug-value" data-testid="debug-state">
            {machine.state}
          </strong>
          <span className="plant-debug-sub">{stateSubLabel}</span>
        </div>

        <div className="plant-debug-stat">
          <span className="plant-debug-label">Active Media</span>
          <strong className="plant-debug-value" data-testid="debug-video">
            {machine.videoMeta.file}
          </strong>
          <span className="plant-debug-sub">
            {machine.videoMeta.isCustom ? `Custom ${machine.videoMeta.mediaType.toUpperCase()}` : "Default MP4"} · Preloaded {loadedCount}/{totalVideos}
          </span>
        </div>

        <div className="plant-debug-stat">
          <span className="plant-debug-label">Active Bug (localStorage)</span>
          <strong className="plant-debug-value" data-testid="debug-bug">
            {activeBugLabel}
          </strong>
          <span className="plant-debug-sub" data-testid="debug-pending-switch">
            {machine.pendingBugSwitch ? "Switch queued after clip" : "In sync"}
          </span>
        </div>

        <div className="plant-debug-stat">
          <span className="plant-debug-label">Bored Countdown</span>
          <strong className="plant-debug-value" data-testid="debug-bored-countdown">
            {machine.state === PLANT_STATES.IDLE && machine.boredPhase === "waiting"
              ? formatSecondsMs(machine.boredRemainingMs)
              : machine.state === PLANT_STATES.BORED_BUG || machine.boredPhase === "post_bug_idle"
                ? "Bored cycle"
                : "Paused"}
          </strong>
          <span className="plant-debug-sub">Inactivity delay: {boredDelaySec}s</span>
        </div>

        <div className="plant-debug-stat">
          <span className="plant-debug-label">5-Min Bug Switch</span>
          <strong className="plant-debug-value" data-testid="debug-switch-countdown">
            {formatCountdownMs(machine.bugSwitchRemainingMs)}
          </strong>
          <span className="plant-debug-sub">Auto-toggles fly ↔ ladybug</span>
        </div>

        <div className="plant-debug-stat">
          <span className="plant-debug-label">Digital Pot Moisture</span>
          <strong className="plant-debug-value" data-testid="debug-moisture">
            {typeof liveMoisture === "number" ? `${liveMoisture}%` : "No sensor"}
          </strong>
          <span className="plant-debug-sub">
            {isSimulatingSensor
              ? `Simulated · Dry ≤ ${dryThreshold}%`
              : machine.demoMode
                ? `Demo override (${machine.demoMode})`
                : `Live · Dry ≤ ${dryThreshold}%`}
          </span>
        </div>
      </div>

      <div className="plant-debug-section-label">State Triggers</div>
      <div className="plant-debug-actions">
        <button
          type="button"
          className="plant-debug-btn"
          onClick={() => machine.triggerIdle({ isDemo: true })}
        >
          Idle
        </button>
        <button
          type="button"
          className="plant-debug-btn"
          onClick={() => machine.triggerBoredNow({ isDemo: true })}
        >
          Trigger Bored
        </button>
        <button
          type="button"
          className="plant-debug-btn"
          onClick={() => machine.triggerTouchHappy({ bypassDebounce: true, isDemo: true })}
        >
          Touch Happy
        </button>
        <button
          type="button"
          className="plant-debug-btn"
          onClick={() => machine.triggerGettingWatered({ isDemo: true })}
        >
          Getting Watered
        </button>
        <button
          type="button"
          className="plant-debug-btn warn"
          onClick={() => machine.triggerNeedsWater({ isDemo: true })}
        >
          Needs Water
        </button>
        <button
          type="button"
          className="plant-debug-btn accent"
          onClick={() => machine.performBugSwitch()}
        >
          Simulate 5-Min Switch
        </button>
        <button
          type="button"
          className="plant-debug-btn accent"
          onClick={() => machine.simulateReopen()}
        >
          Simulate Reopen
        </button>
      </div>

      <div className="plant-debug-section-label">Digital Pot Sensor Binding Test</div>
      <div className="plant-debug-actions">
        <button
          type="button"
          className="plant-debug-btn warn"
          onClick={() => onInjectSimMoisture(0)}
        >
          Sensor 0% (Dry)
        </button>
        <button
          type="button"
          className="plant-debug-btn warn"
          onClick={() => onInjectSimMoisture(dryThreshold)}
        >
          Sensor {dryThreshold}% (Dry)
        </button>
        <button
          type="button"
          className="plant-debug-btn"
          onClick={() => onInjectSimMoisture(55)}
        >
          Sensor 55% (Healthy)
        </button>
        <button
          type="button"
          className="plant-debug-btn accent"
          onClick={() => onInjectSimMoisture(Math.min(100, currentMoistureBase + 15))}
        >
          Water Spike +15%
        </button>
        {(machine.demoMode !== null || isSimulatingSensor) && (
          <button
            type="button"
            className="plant-debug-btn live"
            onClick={onClearSimSensor}
          >
            Return to Live Sensor
          </button>
        )}
      </div>

      <div className="plant-debug-config">
        <label className="plant-debug-field">
          <span>Dry threshold (≤ %)</span>
          <input
            type="number"
            min="0"
            max="100"
            value={dryThreshold}
            onChange={(e) => {
              const next = Number(e.target.value);
              if (Number.isFinite(next)) onDryThresholdChange(Math.max(0, Math.min(100, next)));
            }}
          />
        </label>
        <label className="plant-debug-field">
          <span>Bored inactivity (s)</span>
          <input
            type="number"
            min="2"
            max="120"
            value={boredDelaySec}
            onChange={(e) => {
              const next = Number(e.target.value);
              if (Number.isFinite(next)) onBoredDelayChange(Math.max(2, Math.min(120, next)));
            }}
          />
        </label>
      </div>
    </aside>
  );
}
