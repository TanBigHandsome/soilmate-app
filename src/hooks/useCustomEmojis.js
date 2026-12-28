import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import {
  clearAllCustomEmojis,
  deleteCustomEmoji,
  loadAllCustomEmojis,
  saveCustomEmoji,
} from "../lib/customEmojiStore";
import { PLANT_VIDEOS, VIDEO_KEYS } from "../lib/plantVideoConfig";

/**
 * Loads and manages user-uploaded custom plant face animations (.mp4 & .gif)
 * backed by IndexedDB, with strict URL.createObjectURL / revokeObjectURL cleanup.
 */
export function useCustomEmojis() {
  const [records, setRecords] = useState(() => ({}));
  const [urls, setUrls] = useState(() => ({}));
  const [loading, setLoading] = useState(true);
  const [busySlot, setBusySlot] = useState(null);
  const [error, setError] = useState(null);

  const objectUrlsRef = useRef({});

  // Revoke all active blob URLs on unmount
  useEffect(() => {
    const urlMapRef = objectUrlsRef;
    return () => {
      for (const url of Object.values(urlMapRef.current)) {
        if (url) URL.revokeObjectURL(url);
      }
      urlMapRef.current = {};
    };
  }, []);

  // Load persisted IndexedDB custom slots on mount
  useEffect(() => {
    let cancelled = false;

    async function hydrate() {
      try {
        const stored = await loadAllCustomEmojis();
        if (cancelled) return;

        const nextUrls = {};
        for (const [slotKey, rec] of Object.entries(stored)) {
          if (rec && rec.blob instanceof Blob) {
            nextUrls[slotKey] = URL.createObjectURL(rec.blob);
          }
        }

        // Revoke any stale URLs before replacing
        for (const oldUrl of Object.values(objectUrlsRef.current)) {
          if (oldUrl) URL.revokeObjectURL(oldUrl);
        }
        objectUrlsRef.current = nextUrls;

        setRecords(stored);
        setUrls(nextUrls);
      } catch (err) {
        if (!cancelled) {
          setError(err instanceof Error ? err.message : "Could not load saved custom emojis.");
        }
      } finally {
        if (!cancelled) {
          setLoading(false);
        }
      }
    }

    hydrate();
    return () => {
      cancelled = true;
    };
  }, []);

  const uploadSlot = useCallback(async (slotKey, file) => {
    setError(null);
    setBusySlot(slotKey);
    try {
      const saved = await saveCustomEmoji(slotKey, file);
      const nextUrl = URL.createObjectURL(saved.blob);

      const oldUrl = objectUrlsRef.current[slotKey];
      if (oldUrl) {
        URL.revokeObjectURL(oldUrl);
      }
      objectUrlsRef.current[slotKey] = nextUrl;

      setRecords((prev) => ({ ...prev, [slotKey]: saved }));
      setUrls((prev) => ({ ...prev, [slotKey]: nextUrl }));
      return { ok: true, record: saved };
    } catch (err) {
      const message = err instanceof Error ? err.message : "Failed to save custom animation.";
      setError(message);
      return { ok: false, error: message };
    } finally {
      setBusySlot(null);
    }
  }, []);

  const resetSlot = useCallback(async (slotKey) => {
    setError(null);
    setBusySlot(slotKey);
    try {
      await deleteCustomEmoji(slotKey);
      const oldUrl = objectUrlsRef.current[slotKey];
      if (oldUrl) {
        URL.revokeObjectURL(oldUrl);
        delete objectUrlsRef.current[slotKey];
      }

      setRecords((prev) => {
        if (!(slotKey in prev)) return prev;
        const next = { ...prev };
        delete next[slotKey];
        return next;
      });
      setUrls((prev) => {
        if (!(slotKey in prev)) return prev;
        const next = { ...prev };
        delete next[slotKey];
        return next;
      });
      return { ok: true };
    } catch (err) {
      const message = err instanceof Error ? err.message : "Failed to reset slot.";
      setError(message);
      return { ok: false, error: message };
    } finally {
      setBusySlot(null);
    }
  }, []);

  const resetAllSlots = useCallback(async () => {
    setError(null);
    setBusySlot("__all__");
    try {
      await clearAllCustomEmojis();
      for (const oldUrl of Object.values(objectUrlsRef.current)) {
        if (oldUrl) URL.revokeObjectURL(oldUrl);
      }
      objectUrlsRef.current = {};
      setRecords({});
      setUrls({});
      return { ok: true };
    } catch (err) {
      const message = err instanceof Error ? err.message : "Failed to reset custom emojis.";
      setError(message);
      return { ok: false, error: message };
    } finally {
      setBusySlot(null);
    }
  }, []);

  const mediaMap = useMemo(() => {
    const resolved = {};
    for (const key of VIDEO_KEYS) {
      const def = PLANT_VIDEOS[key];
      const custom = records[key];
      const customUrl = urls[key];
      if (custom && customUrl) {
        resolved[key] = {
          ...def,
          src: customUrl,
          file: custom.fileName,
          mediaType: custom.mediaType,
          durationMs: custom.durationMs || def.durationMs,
          defaultFile: def.file,
          defaultDurationMs: def.durationMs,
          isCustom: true,
          sizeBytes: custom.sizeBytes,
          updatedAt: custom.updatedAt,
        };
      } else {
        resolved[key] = {
          ...def,
          defaultFile: def.file,
          defaultDurationMs: def.durationMs,
          isCustom: false,
          sizeBytes: null,
          updatedAt: null,
        };
      }
    }
    return resolved;
  }, [records, urls]);

  const customCount = Object.keys(records).length;

  return {
    mediaMap,
    customCount,
    loading,
    busySlot,
    error,
    clearError: () => setError(null),
    uploadSlot,
    resetSlot,
    resetAllSlots,
  };
}
