import { useState, useEffect } from "react";
import { ref, onValue } from "firebase/database";
import { db } from "../firebase";

const NONE = [];

// Live list of physical pots claimed by the signed-in user
export function useMyPots(uid) {
  const [state, setState] = useState({ uid: null, pots: NONE, error: null });

  useEffect(() => {
    if (!uid) return undefined;
    const unsubscribe = onValue(
      ref(db, `users/${uid}/pots`),
      (snapshot) => {
        const value = snapshot.val() || {};
        const pots = Object.entries(value)
          .filter(([, p]) => p && typeof p === "object")
          .map(([potId, p]) => ({ potId, ...p }))
          .sort((a, b) => (a.claimedAt || 0) - (b.claimedAt || 0));
        setState({ uid, pots, error: null });
      },
      (error) => setState({ uid, pots: NONE, error: error.message })
    );
    return () => unsubscribe();
  }, [uid]);

  if (!uid || state.uid !== uid) return { pots: NONE, loading: !!uid, error: null };
  return { pots: state.pots, loading: false, error: state.error };
}
