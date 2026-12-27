// Configuration and localStorage helpers for Soilmate's interactive MP4 plant face.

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

export const DEFAULT_DRY_THRESHOLD = 20;
export const DEFAULT_BORED_INACTIVITY_MS = 12000; // 2 idle loops (2 x 6.0s)
export const BUG_SWITCH_INTERVAL_MS = 5 * 60 * 1000; // 5 minutes
export const DEFAULT_WATERING_DELTA_PCT = 5; // +5% sudden moisture rise
export const DEFAULT_WATERING_WINDOW_MS = 60 * 1000;
export const DEFAULT_WATERING_LOOPS = 2; // 2 full loops = 8.0s (1-2 loops per spec)
export const TOUCH_DEBOUNCE_MS = 350;
export const ENDED_FALLBACK_BUFFER_MS = 500;

export const PLANT_VIDEOS = {
  idle: {
    key: "idle",
    file: "idle.mp4",
    src: "/videos/idle.mp4",
    durationMs: 6000,
    label: "Idle",
  },
  flying_bug: {
    key: "flying_bug",
    file: "flying_bug.mp4",
    src: "/videos/flying_bug.mp4",
    durationMs: 9000,
    label: "Flying Bug",
  },
  ladybug: {
    key: "ladybug",
    file: "ladybug.mp4",
    src: "/videos/ladybug.mp4",
    durationMs: 7800,
    label: "Ladybug",
  },
  getting_watered: {
    key: "getting_watered",
    file: "getting_watered.mp4",
    src: "/videos/getting_watered.mp4",
    durationMs: 4000,
    label: "Getting Watered",
  },
  happy: {
    key: "happy",
    file: "happy.mp4",
    src: "/videos/happy.mp4",
    durationMs: 4000,
    label: "Touch Happy",
  },
  needs_water: {
    key: "needs_water",
    file: "needs_water.mp4",
    src: "/videos/needs_water.mp4",
    durationMs: 4500,
    label: "Needs Water",
  },
};

export const VIDEO_KEYS = [
  "idle",
  "flying_bug",
  "ladybug",
  "getting_watered",
  "happy",
  "needs_water",
];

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
