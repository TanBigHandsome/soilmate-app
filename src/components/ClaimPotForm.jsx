import { useState } from "react";
import { claimPot } from "../lib/potsApi";

export default function ClaimPotForm({ uid, onClaimed, onCancel }) {
  const [potId, setPotId] = useState("");
  const [pin, setPin] = useState("");
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState("");

  async function submit(e) {
    e.preventDefault();
    setError("");
    setBusy(true);
    try {
      const claimedId = await claimPot(uid, potId, pin);
      onClaimed(claimedId);
    } catch (err) {
      setError(err.message);
      setBusy(false);
    }
  }

  return (
    <form className="panel" onSubmit={submit} noValidate>
      <h2>Pair a pot</h2>
      <p className="hint">
        Connect your pot to Wi-Fi first, then tap its touch button to view the <b>Pot ID</b> and <b>6-digit PIN</b> on
        its screen.
      </p>

      <label className="field">
        <span>Pot ID</span>
        <input
          type="text"
          value={potId}
          maxLength={32}
          autoCapitalize="characters"
          autoCorrect="off"
          spellCheck={false}
          placeholder="e.g. SM-A4F2C8"
          onChange={(e) => setPotId(e.target.value.toUpperCase())}
        />
      </label>

      <label className="field">
        <span>6-digit Pairing PIN</span>
        <input
          type="text"
          inputMode="numeric"
          maxLength={6}
          placeholder="e.g. 482910"
          value={pin}
          onChange={(e) => setPin(e.target.value.replace(/\D/g, "").slice(0, 6))}
        />
      </label>

      {error && <p className="error-msg">{error}</p>}

      <div className="button-row">
        <button type="submit" className="btn primary" disabled={busy}>
          {busy ? "Pairing..." : "Pair pot"}
        </button>
        {onCancel && (
          <button type="button" className="btn" onClick={onCancel} disabled={busy}>
            Cancel
          </button>
        )}
      </div>
    </form>
  );
}
