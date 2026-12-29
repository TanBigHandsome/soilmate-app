import { formatPotLabel } from "../lib/careRules";

// Dropdown to choose which of the signed-in user's plants or paired pots to view
export default function ViewSelect({ view, setView, plants, myPots }) {
  if (plants.length === 0 && myPots.length === 0) return null;

  return (
    <select
      className="pot-select"
      value={view}
      onChange={(e) => setView(e.target.value)}
      aria-label="Choose plant or pot"
    >
      {plants.length > 0 && (
        <optgroup label="My plants">
          {plants.map((p) => (
            <option key={p.id} value={`plant:${p.id}`}>
              {p.name || "Unnamed plant"} ({formatPotLabel(p.potId)})
            </option>
          ))}
        </optgroup>
      )}
      {myPots.length > 0 && (
        <optgroup label="My paired pots">
          {myPots.map((p) => (
            <option key={p.potId} value={`pot:${p.potId}`}>
              {formatPotLabel(p.potId)}
            </option>
          ))}
        </optgroup>
      )}
    </select>
  );
}
