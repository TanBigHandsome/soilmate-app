import { useSensorData } from "../hooks/useSensorData";
import { useNow } from "../hooks/useNow";
import {
  DEFAULT_CARE,
  OFFLINE_UI_SEC,
  evaluateReading,
  fertilizerStatus,
  formatPotLabel,
  getMood,
} from "../lib/careRules";
import { formatAge, formatDateTime } from "../lib/format";
import { extractPotSensorReading } from "../lib/plantVideoConfig";
import PlantEmojiDisplay from "../components/PlantEmojiDisplay";

function SensorCard({ icon, label, value, unit, warn }) {
  return (
    <div className={`card${warn ? " card-warn" : ""}`}>
      <div className="card-icon">{icon}</div>
      <div className="card-label">{label}</div>
      <div className="card-value">
        {value ?? "--"}
        <span className="card-unit">{unit}</span>
      </div>
    </div>
  );
}

function WeightCard({ grams }) {
  const formattedG = Number(grams).toFixed(1);
  const formattedKg = (Number(grams) / 1000).toFixed(3);
  return (
    <div className="card card-wide">
      <div className="card-meta">
        <div className="card-icon">⚖️</div>
        <div>
          <div className="card-label">Pot Weight</div>
          <div className="card-sub">{formattedKg} kg</div>
        </div>
      </div>
      <div className="card-value">
        {formattedG}
        <span className="card-unit">g</span>
      </div>
    </div>
  );
}

export default function Home({ user, potId, plant, loadingAccountData, goAccount, goPlants }) {
  const { data, loading, error } = useSensorData(user ? potId : null);
  const now = useNow(5000);

  if (user === undefined || loadingAccountData) return <p className="status-msg">Loading...</p>;

  if (!user) {
    return (
      <>
        <PlantEmojiDisplay potId="preview" sensorReading={null} mood={null} />
        <div className="panel">
          <h2>Welcome to Soilmate</h2>
          <p className="hint">Sign in to pair your smart pots and view live sensor data privately.</p>
          <button className="btn primary" onClick={goAccount}>
            Sign in / Create account
          </button>
        </div>
      </>
    );
  }

  if (!potId) {
    return (
      <>
        <PlantEmojiDisplay potId="preview" sensorReading={null} mood={null} />
        <div className="panel">
          <h2>No pots paired yet</h2>
          <p className="hint">
            Pair your pot using the <b>Pot ID</b> and <b>6-digit PIN</b> shown on its screen to start monitoring your
            plant.
          </p>
          <button className="btn primary" onClick={goPlants}>
            Pair a pot
          </button>
        </div>
      </>
    );
  }

  const hasData = !loading && !error && data !== undefined && data !== null;
  const sensorReading = hasData ? extractPotSensorReading(data) : null;
  const care = plant ? plant.care : DEFAULT_CARE;
  const mood = hasData ? getMood(data.moisture, care) : null;
  const issues = hasData && plant ? evaluateReading(plant, data) : [];
  const flagged = new Set(issues.map((i) => i.metric));
  const fert = plant ? fertilizerStatus(plant) : { enabled: false, due: false };

  const hasTime = hasData && typeof data.lastUpdated === "number" && data.lastUpdated > 0;
  const age = hasTime ? Math.max(0, now - data.lastUpdated) : null;
  const isOffline = hasTime && age > OFFLINE_UI_SEC;

  return (
    <>
      <h2 className="plant-title">
        {plant ? plant.name : formatPotLabel(potId)}
        {plant && <span className="pot-badge">{formatPotLabel(potId)}</span>}
      </h2>

      <PlantEmojiDisplay potId={potId} sensorReading={sensorReading} mood={mood} />

      {(loading || data === undefined) && <p className="status-msg">Loading sensor data...</p>}

      {error && (
        <div className="panel">
          <p className="error-msg">
            Could not access {formatPotLabel(potId)}: {error}. If this pot was unclaimed or paired by another account,
            pair it again in the Plants tab.
          </p>
          <button className="btn" onClick={goPlants}>
            Manage pots
          </button>
        </div>
      )}

      {!loading && !error && data === null && (
        <p className="status-msg">
          No data from {formatPotLabel(potId)} yet. Once the pot uploads a reading over Wi-Fi, it will appear here.
        </p>
      )}

      {hasData && (
        <>
          {plant && (issues.length > 0 || fert.enabled) && (
            <section className="chips">
              {issues.map((issue) => (
                <span key={issue.key} className="chip chip-warn">
                  {issue.short}
                </span>
              ))}
              {fert.enabled && fert.due && <span className="chip chip-warn">🧴 Fertilizer due</span>}
              {fert.enabled && !fert.due && typeof fert.daysLeft === "number" && (
                <span className="chip">
                  🧴 Fertilizer in {fert.daysLeft} day{fert.daysLeft === 1 ? "" : "s"}
                </span>
              )}
            </section>
          )}

          <section className="grid">
            <SensorCard icon="💧" label="Soil Moisture" value={data.moisture} unit="%" warn={flagged.has("moisture")} />
            <SensorCard icon="🌡️" label="Temperature" value={data.temperature} unit="°C" warn={flagged.has("temperature")} />
            <SensorCard icon="☁️" label="Humidity" value={data.humidity} unit="%" warn={flagged.has("humidity")} />
            <SensorCard icon="☀️" label="Light" value={data.light} unit="lux" warn={flagged.has("light")} />
            {typeof data.weight === "number" && Number.isFinite(data.weight) && <WeightCard grams={data.weight} />}
          </section>

          {hasTime ? (
            <p className="updated">
              Last updated: {formatDateTime(data.lastUpdated)} ({formatAge(age)})
            </p>
          ) : (
            <p className="updated">No time received from the sensor yet</p>
          )}

          {isOffline && (
            <p className="offline-note">
              ⚠️ No new data for {formatAge(age).replace(" ago", "")}. The sensor may be offline, so the numbers above
              could be old.
            </p>
          )}
        </>
      )}
    </>
  );
}
