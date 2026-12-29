// The "view" is what the signed-in user is looking at: "plant:<id>" or "pot:<potId>".
// Only resolves to plants or pots owned by the current user.
export function resolveView(view, plants, myPots = []) {
  const ownedIds = new Set(myPots.map((p) => p.potId));

  if (typeof view === "string" && view.startsWith("plant:")) {
    const plant = plants.find((p) => p.id === view.slice(6));
    if (plant && plant.potId) return { potId: plant.potId, plant, viewKey: `plant:${plant.id}` };
  }
  if (typeof view === "string" && view.startsWith("pot:")) {
    const potId = view.slice(4);
    if (ownedIds.has(potId)) return { potId, plant: null, viewKey: `pot:${potId}` };
  }

  // Fallback to the user's first plant, or first paired pot
  if (plants.length > 0 && plants[0].potId) {
    return { potId: plants[0].potId, plant: plants[0], viewKey: `plant:${plants[0].id}` };
  }
  if (myPots.length > 0) {
    return { potId: myPots[0].potId, plant: null, viewKey: `pot:${myPots[0].potId}` };
  }
  return { potId: null, plant: null, viewKey: "" };
}
