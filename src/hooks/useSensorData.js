import { useState, useEffect } from "react";
import { ref, onValue } from "firebase/database";
import { db } from "../firebase";

// Returns { data, loading, error } for one pot.
// data: undefined = loading, null = no data yet, object = latest reading
export function useSensorData(potId) {
  const [state, setState] = useState({ potId: null, value: undefined, error: null });

  useEffect(() => {
    if (!potId) return undefined;
    const potRef = ref(db, `pots/${potId}`);
    const unsubscribe = onValue(
      potRef,
      (snapshot) => setState({ potId, value: snapshot.val(), error: null }),
      (error) => {
        console.error("Could not read pot data:", error);
        setState({ potId, value: null, error: error.message });
      }
    );
    return () => unsubscribe();
  }, [potId]);

  if (!potId) return { data: null, loading: false, error: null };
  if (state.potId !== potId) return { data: undefined, loading: true, error: null };
  return { data: state.value, loading: false, error: state.error };
}
