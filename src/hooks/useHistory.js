import { useState, useEffect } from "react";
import { ref, query, orderByKey, startAt, limitToLast, onValue } from "firebase/database";
import { db } from "../firebase";
import { parseHistory } from "../lib/history";

// Returns { points, loading, error } for the last `seconds` seconds of one pot
export function useHistory(potId, seconds) {
  const queryId = potId ? `${potId}|${seconds}` : null;
  const [state, setState] = useState({ queryId: null, points: [], error: null });

  useEffect(() => {
    if (!potId) return undefined;
    const from = Math.floor(Date.now() / 1000) - seconds;
    const q = query(ref(db, `history/${potId}`), orderByKey(), startAt(String(from)), limitToLast(2200));
    const unsubscribe = onValue(
      q,
      (snapshot) => setState({ queryId, points: parseHistory(snapshot.val()), error: null }),
      (error) => setState({ queryId, points: [], error: error.message })
    );
    return () => unsubscribe();
  }, [potId, seconds, queryId]);

  if (!potId) return { points: [], loading: false, error: null };
  if (state.queryId !== queryId) return { points: [], loading: true, error: null };
  return { points: state.points, loading: false, error: state.error };
}
