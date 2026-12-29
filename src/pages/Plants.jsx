import { useState } from "react";
import ClaimPotForm from "../components/ClaimPotForm";
import PlantForm from "../components/PlantForm";
import { METRIC_KEYS, METRICS, PRESETS, fertilizerStatus, formatPotLabel } from "../lib/careRules";
import { deletePlant, markFertilizedToday, savePlant } from "../lib/plantsApi";
import { unclaimPot } from "../lib/potsApi";

export default function Plants({
  user,
  plants,
  loading,
  error,
  myPots,
  potsLoading,
  potsError,
  openPlant,
  openPot,
  goAccount,
}) {
  const [editing, setEditing] = useState(null); // null = list, {} = new plant, plant = edit
  const [claiming, setClaiming] = useState(false);
  const [message, setMessage] = useState("");

  if (user === undefined) return <p className="status-msg">Loading...</p>;
  if (!user) {
    return (
      <div className="panel">
        <h2>My pots &amp; plants</h2>
        <p>Sign in to pair your smart pots and create plant profiles with custom care ranges and notifications.</p>
        <button className="btn primary" onClick={goAccount}>
          Go to Account
        </button>
      </div>
    );
  }

  if (claiming) {
    return (
      <ClaimPotForm
        uid={user.uid}
        onCancel={() => setClaiming(false)}
        onClaimed={(potId) => {
          setClaiming(false);
          setMessage(`Paired ${formatPotLabel(potId)} to your account.`);
          openPot(potId);
        }}
      />
    );
  }

  if (editing) {
    return (
      <PlantForm
        initial={editing.id || editing.name ? editing : null}
        myPots={myPots}
        onCancel={() => setEditing(null)}
        onSave={async (plant) => {
          const id = await savePlant(user.uid, plant);
          setEditing(null);
          setMessage(plant.id ? "Plant updated." : "Plant added.");
          if (!plant.id) openPlant(id);
        }}
      />
    );
  }

  async function remove(plant) {
    if (!window.confirm(`Delete "${plant.name}"? This cannot be undone.`)) return;
    try {
      await deletePlant(user.uid, plant.id);
      setMessage("Plant deleted.");
    } catch (e) {
      setMessage(`Could not delete: ${e.message}`);
    }
  }

  async function fertilized(plant) {
    try {
      await markFertilizedToday(user.uid, plant.id);
      setMessage(`Saved: ${plant.name} was fertilized today.`);
    } catch (e) {
      setMessage(`Could not save: ${e.message}`);
    }
  }

  async function releasePot(pot) {
    const label = formatPotLabel(pot.potId);
    if (
      !window.confirm(
        `Unclaim "${label}"? Your account will stop seeing its data, and someone else can pair it with the PIN on its screen.`
      )
    ) {
      return;
    }
    try {
      await unclaimPot(user.uid, pot.potId);
      setMessage(`Unclaimed ${label}. It is now ready to be paired by another account.`);
    } catch (e) {
      setMessage(`Could not unclaim: ${e.message}`);
    }
  }

  return (
    <>
      {message && <p className="success-msg">{message}</p>}

      <div className="row-between">
        <h2>My pots</h2>
        <button className="btn primary" onClick={() => setClaiming(true)}>
          + Pair pot
        </button>
      </div>

      {potsError && <p className="error-msg">Could not load your pots: {potsError}</p>}
      {potsLoading && <p className="status-msg">Loading...</p>}
      {!potsLoading && !potsError && myPots.length === 0 && (
        <div className="panel">
          <p className="hint">
            No pots paired yet. Tap <b>+ Pair pot</b> and enter the Pot ID &amp; 6-digit PIN shown on your pot's screen.
          </p>
        </div>
      )}
      {myPots.map((pot) => (
        <div className="panel pot-row" key={pot.potId}>
          <div>
            <div className="pot-id-text">{formatPotLabel(pot.potId)}</div>
            <div className="hint" style={{ margin: 0 }}>
              Paired to your account
            </div>
          </div>
          <div className="button-row" style={{ marginTop: 0 }}>
            <button className="btn primary" onClick={() => openPot(pot.potId)}>
              View
            </button>
            <button className="btn danger" onClick={() => releasePot(pot)}>
              Unclaim
            </button>
          </div>
        </div>
      ))}

      <div className="row-between" style={{ marginTop: 20 }}>
        <h2>My plants</h2>
        <button
          className="btn primary"
          onClick={() => (myPots.length === 0 ? setClaiming(true) : setEditing({}))}
        >
          + Add plant
        </button>
      </div>

      {error && (
        <p className="error-msg">
          Could not load your plants: {error}. If it says "permission denied", the database rules have not been
          published yet.
        </p>
      )}
      {loading && <p className="status-msg">Loading...</p>}
      {!loading && !error && plants.length === 0 && (
        <p className="status-msg">
          {myPots.length === 0
            ? "Pair a pot above first, then add a plant profile with your own care ranges."
            : 'No plants yet. Tap "+ Add plant" to create your first profile.'}
        </p>
      )}

      {plants.map((plant) => {
        const fert = fertilizerStatus(plant);
        return (
          <div className="panel plant-card" key={plant.id}>
            <h3>{plant.name}</h3>
            <p className="hint">
              {(PRESETS[plant.type] || PRESETS.custom).label} · {formatPotLabel(plant.potId)} ·{" "}
              {plant.notify && plant.notify.enabled === false ? "Notifications off" : "Notifications on"}
            </p>
            <ul className="ranges">
              {METRIC_KEYS.map((key) => (
                <li key={key}>
                  {METRICS[key].icon} {plant.care && plant.care[key] ? `${plant.care[key].min} to ${plant.care[key].max}` : "-"}{" "}
                  {METRICS[key].unit}
                </li>
              ))}
              {fert.enabled && (
                <li>
                  🧴 Every {plant.fertilizer.everyDays} days
                  {fert.due ? " (due now)" : typeof fert.daysLeft === "number" ? ` (in ${fert.daysLeft} days)` : ""}
                </li>
              )}
            </ul>
            <div className="button-row">
              <button className="btn primary" onClick={() => openPlant(plant.id)}>
                View
              </button>
              <button className="btn" onClick={() => setEditing(plant)}>
                Edit
              </button>
              {fert.enabled && (
                <button className="btn" onClick={() => fertilized(plant)}>
                  Fertilized today
                </button>
              )}
              <button className="btn danger" onClick={() => remove(plant)}>
                Delete
              </button>
            </div>
          </div>
        );
      })}
    </>
  );
}
