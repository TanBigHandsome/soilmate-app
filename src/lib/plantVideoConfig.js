// Configuration, sensor reading parser, and localStorage helpers
// for Soilmate's interactive MP4/GIF plant face.

export const PLANT_STATES = {
  GETTING_WATERED: "GETTING_WATERED",
  NEEDS_WATER: "NEEDS_WATER",
  TOUCH_HAPPY: "TOUCH_HAPPY",
  BORED_BUG: "BORED_BUG",
  IDLE: "IDLE",
};

export const STATE_PRIORITY = {
  [PLANT_STATES.GETTING_WATERED]: 4,
  [PLANT_STATES.NEEDS_WATER]: 3,
  [PLANT_STATES.TOUCH_HAPPY]: 2,
  [PLANT_STATES.BORED_BUG]: 1,
  [PLANT_STATES.IDLE]: 0,
};

export const BUG_TYPES = {
  FLY: "fly",
  LADYBUG: "ladybug",
};

export const ACTIVE_BUG_STORAGE_KEY = "soilmate_active_bug";

export const DEFAULT_DRY_THRESHOLD = 20; // <= 20% (including 0%) triggers NEEDS_WATER
export const DEFAULT_BORED_INACTIVITY_MS = 12000; // 2 idle loops (2 x 6.0s)
export const BUG_SWITCH_INTERVAL_MS = 5 * 60 * 1000; // 5 minutes
export const DEFAULT_WATERING_DELTA_PCT = 5; // +5% sudden moisture rise
export const DEFAULT_WATERING_WINDOW_MS = 60 * 1000;
export const DEFAULT_WATERING_LOOPS = 2; // 2 full loops = 8.0s (1-2 loops per spec)
export const TOUCH_DEBOUNCE_MS = 350;
export const ENDED_FALLBACK_BUFFER_MS = 500;

const BASE_URL = import.meta.env.BASE_URL || "/";

export const PLANT_VIDEOS = {
  idle: {
    key: "idle",
    file: "idle.mp4",
    src: `${BASE_URL}videos/idle.mp4`,
    mediaType: "mp4",
    durationMs: 6000,
    label: "Idle",
    editorTitle: "Idle",
    editorDescription: "Healthy resting face (looks around & smiles)",
  },
  flying_bug: {
    key: "flying_bug",
    file: "flying_bug.mp4",
    src: `${BASE_URL}videos/flying_bug.mp4`,
    mediaType: "mp4",
    durationMs: 9000,
    label: "Flying Bug",
    editorTitle: "Bored — Fly",
    editorDescription: "Untouched bored animation A (watching fly/bee)",
  },
  ladybug: {
    key: "ladybug",
    file: "ladybug.mp4",
    src: `${BASE_URL}videos/ladybug.mp4`,
    mediaType: "mp4",
    durationMs: 7800,
    label: "Ladybug",
    editorTitle: "Bored — Ladybug",
    editorDescription: "Untouched bored animation B (watching ladybug)",
  },
  happy: {
    key: "happy",
    file: "happy.mp4",
    src: `${BASE_URL}videos/happy.mp4`,
    mediaType: "mp4",
    durationMs: 4000,
    label: "Touch Happy",
    editorTitle: "Touch Happy",
    editorDescription: "Plays when you tap or pet the plant screen",
  },
  getting_watered: {
    key: "getting_watered",
    file: "getting_watered.mp4",
    src: `${BASE_URL}videos/getting_watered.mp4`,
    mediaType: "mp4",
    durationMs: 4000,
    label: "Getting Watered",
    editorTitle: "Getting Watered",
    editorDescription: "Plays when live watering or moisture jump (+5%) is detected",
  },
  needs_water: {
    key: "needs_water",
    file: "needs_water.mp4",
    src: `${BASE_URL}videos/needs_water.mp4`,
    mediaType: "mp4",
    durationMs: 4500,
    label: "Needs Water",
    editorTitle: "Needs Water / Thirsty",
    editorDescription: "Loops while soil moisture is critically dry (≤ threshold)",
  },
};

// Display order in the Customize Face modal and stacked player
export const VIDEO_KEYS = [
  "idle",
  "flying_bug",
  "ladybug",
  "happy",
  "getting_watered",
  "needs_water",
];

/**
 * Parse a live Firebase `pots/<potId>` reading from the Soilmate ESP32 uploader.
 * Preserves 0% moisture accurately and supports numeric strings if present.
 */
export function extractPotSensorReading(data) {
  if (!data || typeof data !== "object") {
    return {
      hasReading: false,
      moisture: null,
      wateringEvent: false,
      lastUpdated: null,
    };
  }

  const rawMoisture =
    data.moisture !== undefined
      ? data.moisture
      : data.soilMoisture !== undefined
        ? data.soilMoisture
        : data.soil_moisture;

  let moisture = null;
  if (typeof rawMoisture === "number" && Number.isFinite(rawMoisture)) {
    moisture = rawMoisture;
  } else if (typeof rawMoisture === "string" && rawMoisture.trim() !== "") {
    const parsed = Number(rawMoisture);
    if (Number.isFinite(parsed)) {
      moisture = parsed;
    }
  }

  const rawUpdated = data.lastUpdated;
  const lastUpdated =
    typeof rawUpdated === "number" && Number.isFinite(rawUpdated) && rawUpdated > 0
      ? rawUpdated
      : null;

  const wateringEvent = Boolean(
    data.watering === true ||
      data.isWatering === true ||
      data.wateringActive === true
  );

  return {
    hasReading: moisture !== null || wateringEvent,
    moisture,
    wateringEvent,
    lastUpdated,
  };
}

export function isValidBugType(value) {
  return value === BUG_TYPES.FLY || value === BUG_TYPES.LADYBUG;
}

export function flipBugType(bug) {
  return bug === BUG_TYPES.FLY ? BUG_TYPES.LADYBUG : BUG_TYPES.FLY;
}

export function bugToVideoKey(bug) {
  return bug === BUG_TYPES.LADYBUG ? "ladybug" : "flying_bug";
}

export function readStoredBug() {
  try {
    const raw = window.localStorage.getItem(ACTIVE_BUG_STORAGE_KEY);
    return isValidBugType(raw) ? raw : null;
  } catch {
    return null;
  }
}

export function writeStoredBug(bug) {
  try {
    window.localStorage.setItem(ACTIVE_BUG_STORAGE_KEY, bug);
  } catch {
    /* ignore storage failures in private browsing */
  }
}

// Guard cross-session reopen flip so React StrictMode double-invocations
// during development never flip localStorage twice on the same page load.
let sessionBugInitialized = false;
let sessionInitialBug = BUG_TYPES.FLY;

export function initSessionBug() {
  if (sessionBugInitialized) {
    return sessionInitialBug;
  }
  const previous = readStoredBug();
  const next = previous ? flipBugType(previous) : BUG_TYPES.FLY;
  writeStoredBug(next);
  sessionInitialBug = next;
  sessionBugInitialized = true;
  return next;
}

export function reopenToggleBug() {
  const current = readStoredBug() || sessionInitialBug || BUG_TYPES.FLY;
  const next = flipBugType(current);
  writeStoredBug(next);
  sessionInitialBug = next;
  sessionBugInitialized = true;
  return next;
}

export function formatCountdownMs(ms) {
  const clamped = Math.max(0, ms);
  const totalSec = Math.ceil(clamped / 1000);
  const mins = Math.floor(totalSec / 60);
  const secs = totalSec % 60;
  return `${String(mins).padStart(2, "0")}:${String(secs).padStart(2, "0")}`;
}

export function formatSecondsMs(ms) {
  const clamped = Math.max(0, ms);
  return `${(clamped / 1000).toFixed(1)}s`;
}
