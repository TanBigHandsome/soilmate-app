import { ref, set, remove, update } from "firebase/database";
import { db } from "../firebase";
import { isValidPin, isValidPotId, normalizePotId } from "./careRules";

// Claims an unclaimed pot using the Pot ID and 6-digit Pairing PIN shown on its screen.
// Firebase database rules enforce that ownerUid can only be written if the PIN matches
// pots/<potId>/pairPin and the pot is not already claimed by another user.
export async function claimPot(uid, rawPotId, rawPin) {
  const potId = normalizePotId(rawPotId);
  const pin = typeof rawPin === "string" ? rawPin.trim() : "";

  if (!isValidPotId(potId)) {
    throw new Error("Enter a valid Pot ID (for example: SM-A4F2C8).");
  }
  if (!isValidPin(pin)) {
    throw new Error("Enter the 6-digit Pairing PIN shown on the pot's screen.");
  }

  try {
    await update(ref(db, `pots/${potId}`), {
      ownerUid: uid,
      claimPin: pin,
    });
  } catch (error) {
    const msg = String((error && (error.code || error.message)) || "");
    if (/permission/i.test(msg)) {
      throw new Error(
        "Could not pair this pot. Check that the Pot ID and 6-digit PIN match the pot's screen, the pot is connected to Wi-Fi, and it isn't already paired to another account."
      );
    }
    throw error;
  }

  await set(ref(db, `users/${uid}/pots/${potId}`), {
    potId,
    claimedAt: Date.now(),
  });
  return potId;
}

// Releases ownership of a pot so it can be paired by another account (e.g. when giving it away).
export async function unclaimPot(uid, potId) {
  try {
    await update(ref(db, `pots/${potId}`), {
      ownerUid: null,
      claimPin: null,
    });
  } catch {
    // If the pot was already unclaimed or deleted, still remove it from the user's list
  }
  await remove(ref(db, `users/${uid}/pots/${potId}`));
}
