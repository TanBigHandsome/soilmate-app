import { useCallback, useEffect, useLayoutEffect, useRef, useState } from "react";
import {
  BUG_SWITCH_INTERVAL_MS,
  DEFAULT_BORED_INACTIVITY_MS,
  DEFAULT_DRY_THRESHOLD,
  DEFAULT_WATERING_DELTA_PCT,
  DEFAULT_WATERING_LOOPS,
  DEFAULT_WATERING_WINDOW_MS,
  ENDED_FALLBACK_BUFFER_MS,
  PLANT_STATES,
  PLANT_VIDEOS,
  TOUCH_DEBOUNCE_MS,
  bugToVideoKey,
  flipBugType,
  initSessionBug,
  reopenToggleBug,
  writeStoredBug,
} from "../lib/plantVideoConfig";

function isValidNumber(v) {
  return typeof v === "number" && Number.isFinite(v);
}

function createInitialMachine({ moisture, dryThreshold, wateringLoops, bugSwitchIntervalMs }) {
  const now = Date.now();
  const initialBug = initSessionBug();
  // Dry condition: moisture <= dryThreshold (e.g. <= 20% or 0%)
  const startsDry = isValidNumber(moisture) && moisture <= dryThreshold;
  return {
    state: startsDry ? PLANT_STATES.NEEDS_WATER : PLANT_STATES.IDLE,
    videoKey: startsDry ? "needs_water" : "idle",
    boredPhase: "waiting", // "waiting" | "playing_bug" | "post_bug_idle"
    activeBug: initialBug,
    playingBug: null,
    pendingBugSwitch: false,
    wateringLoopsCompleted: 0,
    wateringTargetLoops: wateringLoops,
    lastInteractionTime: now,
    nextBugSwitchAt: now + bugSwitchIntervalMs,
    playToken: 1,
    demoMode: null, // null | "needs_water" | "healthy"
    lastTouchAt: 0,
    now,
  };
}

/**
 * Priority-based state machine for Soilmate's 60fps MP4 / custom GIF plant face.
 *
 * Priority order (higher immediately interrupts lower):
 *   1. GETTING_WATERED (getting_watered.mp4 or custom media, 4.0s x 1-2 loops)
 *   2. NEEDS_WATER     (needs_water.mp4 or custom media, 4.5s continuous loop while moisture <= dryThreshold)
 *   3. TOUCH_HAPPY     (happy.mp4 or custom media, 4.0s x 1 cycle when healthy & touched)
 *   4. IDLE <-> BORED_BUG loop (idle.mp4 6.0s <-> flying_bug.mp4 9.0s / ladybug.mp4 7.8s)
 */
export function usePlantStateMachine({
  potId = "pot1",
  moisture = null,
  wateringEvent = false,
  lastUpdated = null,
  mediaMap = null,
  dryThreshold = DEFAULT_DRY_THRESHOLD,
  boredInactivityMs = DEFAULT_BORED_INACTIVITY_MS,
  bugSwitchIntervalMs = BUG_SWITCH_INTERVAL_MS,
  wateringDeltaPct = DEFAULT_WATERING_DELTA_PCT,
  wateringWindowMs = DEFAULT_WATERING_WINDOW_MS,
  wateringLoops = DEFAULT_WATERING_LOOPS,
} = {}) {
  const [snapshot, setSnapshot] = useState(() =>
    createInitialMachine({
      moisture,
      dryThreshold,
      wateringLoops,
      bugSwitchIntervalMs,
    })
  );

  const optionsRef = useRef({
    dryThreshold,
    boredInactivityMs,
    bugSwitchIntervalMs,
    wateringDeltaPct,
    wateringWindowMs,
    wateringLoops,
    moisture,
    mediaMap,
  });

  const machineRef = useRef(null);

  useLayoutEffect(() => {
    optionsRef.current = {
      dryThreshold,
      boredInactivityMs,
      bugSwitchIntervalMs,
      wateringDeltaPct,
      wateringWindowMs,
      wateringLoops,
      moisture,
      mediaMap,
    };
  });

  useLayoutEffect(() => {
    if (machineRef.current === null) {
      machineRef.current = { ...snapshot };
    }
  }, [snapshot]);

  const moistureSamplesRef = useRef([]);
  const lastPotIdRef = useRef(potId);
  const prevWateringFlagRef = useRef(Boolean(wateringEvent));

  const syncView = useCallback((now = Date.now()) => {
    setSnapshot({
      ...machineRef.current,
      now,
    });
  }, []);

  const isCurrentlyDry = useCallback(() => {
    const m = machineRef.current;
    if (m.demoMode === "needs_water") return true;
    if (m.demoMode === "healthy") return false;
    const { moisture: liveMoisture, dryThreshold: threshold } = optionsRef.current;
    return isValidNumber(liveMoisture) && liveMoisture <= threshold;
  }, []);

  const enterIdleWaiting = useCallback(
    ({ resetInteraction = true, forceRestart = false, now = Date.now() } = {}) => {
      const m = machineRef.current;
      const shouldBumpToken = forceRestart || m.videoKey !== "idle" || m.boredPhase === "post_bug_idle";
      m.state = PLANT_STATES.IDLE;
      m.videoKey = "idle";
      m.boredPhase = "waiting";
      m.playingBug = null;
      m.wateringLoopsCompleted = 0;
      if (resetInteraction) {
        m.lastInteractionTime = now;
      }
      if (shouldBumpToken) {
        m.playToken += 1;
      }
      syncView(now);
    },
    [syncView]
  );

  const enterBoredBug = useCallback(
    (now = Date.now()) => {
      const m = machineRef.current;
      if (m.state === PLANT_STATES.GETTING_WATERED || m.state === PLANT_STATES.NEEDS_WATER) {
        return;
      }
      m.playingBug = m.activeBug;
      m.pendingBugSwitch = false;
      m.state = PLANT_STATES.BORED_BUG;
      m.videoKey = bugToVideoKey(m.playingBug);
      m.boredPhase = "playing_bug";
      m.playToken += 1;
      syncView(now);
    },
    [syncView]
  );

  const enterPostBugIdle = useCallback(
    (now = Date.now()) => {
      const m = machineRef.current;
      m.state = PLANT_STATES.IDLE;
      m.videoKey = "idle";
      m.boredPhase = "post_bug_idle";
      m.playingBug = null;
      m.playToken += 1;
      syncView(now);
    },
    [syncView]
  );

  const triggerGettingWatered = useCallback(
    ({ loops, isDemo = false, now = Date.now() } = {}) => {
      const m = machineRef.current;
      const targetLoops = Math.max(1, loops ?? optionsRef.current.wateringLoops ?? DEFAULT_WATERING_LOOPS);
      if (isDemo) {
        m.demoMode = "healthy";
      }
      m.lastInteractionTime = now;
      m.wateringTargetLoops = targetLoops;
      m.wateringLoopsCompleted = 0;
      m.boredPhase = "waiting";
      m.playingBug = null;
      m.pendingBugSwitch = false;

      if (m.state !== PLANT_STATES.GETTING_WATERED) {
        m.state = PLANT_STATES.GETTING_WATERED;
        m.videoKey = "getting_watered";
        m.playToken += 1;
      }
      syncView(now);
    },
    [syncView]
  );

  const triggerNeedsWater = useCallback(
    ({ isDemo = false, now = Date.now() } = {}) => {
      const m = machineRef.current;
      if (isDemo) {
        m.demoMode = "needs_water";
      }
      // Priority 1 (GETTING_WATERED) cannot be interrupted by Priority 2 (NEEDS_WATER)
      if (m.state === PLANT_STATES.GETTING_WATERED) {
        syncView(now);
        return;
      }
      if (m.state === PLANT_STATES.NEEDS_WATER && m.videoKey === "needs_water") {
        syncView(now);
        return;
      }
      m.state = PLANT_STATES.NEEDS_WATER;
      m.videoKey = "needs_water";
      m.boredPhase = "waiting";
      m.playingBug = null;
      m.pendingBugSwitch = false;
      m.playToken += 1;
      syncView(now);
    },
    [syncView]
  );

  const triggerTouchHappy = useCallback(
    ({ bypassDebounce = false, isDemo = false, now = Date.now() } = {}) => {
      const m = machineRef.current;
      if (!bypassDebounce && now - m.lastTouchAt < TOUCH_DEBOUNCE_MS) {
        return;
      }
      m.lastTouchAt = now;

      if (isDemo) {
        m.demoMode = "healthy";
      } else if (m.state === PLANT_STATES.GETTING_WATERED || m.state === PLANT_STATES.NEEDS_WATER) {
        // Priority 1 & 2 outrank TOUCH_HAPPY; ignore screen touch while watering or thirsty.
        return;
      }

      // Always reset inactivity timer on user interaction
      m.lastInteractionTime = now;

      // Debounce rapid repeated taps while already playing happy animation without flickering
      if (m.state === PLANT_STATES.TOUCH_HAPPY) {
        syncView(now);
        return;
      }

      m.state = PLANT_STATES.TOUCH_HAPPY;
      m.videoKey = "happy";
      m.boredPhase = "waiting";
      m.playingBug = null;
      m.pendingBugSwitch = false;
      m.playToken += 1;
      syncView(now);
    },
    [syncView]
  );

  const triggerIdle = useCallback(
    ({ isDemo = false, now = Date.now() } = {}) => {
      const m = machineRef.current;
      if (isDemo) {
        m.demoMode = "healthy";
      }
      m.pendingBugSwitch = false;
      enterIdleWaiting({ resetInteraction: true, forceRestart: true, now });
    },
    [enterIdleWaiting]
  );

  const triggerBoredNow = useCallback(
    ({ isDemo = true, now = Date.now() } = {}) => {
      const m = machineRef.current;
      if (isDemo) {
        m.demoMode = "healthy";
      } else if (m.state === PLANT_STATES.GETTING_WATERED || m.state === PLANT_STATES.NEEDS_WATER) {
        return;
      }
      m.lastInteractionTime = now - optionsRef.current.boredInactivityMs;
      enterBoredBug(now);
    },
    [enterBoredBug]
  );

  const performBugSwitch = useCallback(
    (now = Date.now()) => {
      const m = machineRef.current;
      const nextBug = flipBugType(m.activeBug);
      m.activeBug = nextBug;
      writeStoredBug(nextBug);
      m.nextBugSwitchAt = now + optionsRef.current.bugSwitchIntervalMs;

      // Graceful handoff: if a bug clip is currently playing, do NOT cut it off mid-clip.
      if (m.state === PLANT_STATES.BORED_BUG) {
        m.pendingBugSwitch = true;
      } else {
        m.pendingBugSwitch = false;
      }
      syncView(now);
    },
    [syncView]
  );

  const simulateReopen = useCallback(
    (now = Date.now()) => {
      const m = machineRef.current;
      const nextBug = reopenToggleBug();
      m.activeBug = nextBug;
      m.nextBugSwitchAt = now + optionsRef.current.bugSwitchIntervalMs;
      m.pendingBugSwitch = false;
      m.demoMode = null;

      if (isCurrentlyDry()) {
        m.state = PLANT_STATES.NEEDS_WATER;
        m.videoKey = "needs_water";
        m.boredPhase = "waiting";
        m.playingBug = null;
        m.lastInteractionTime = now;
        m.playToken += 1;
        syncView(now);
      } else {
        enterIdleWaiting({ resetInteraction: true, forceRestart: true, now });
      }
    },
    [enterIdleWaiting, isCurrentlyDry, syncView]
  );

  const clearDemoOverride = useCallback(
    (now = Date.now()) => {
      const m = machineRef.current;
      m.demoMode = null;
      if (isCurrentlyDry()) {
        triggerNeedsWater({ isDemo: false, now });
      } else {
        enterIdleWaiting({ resetInteraction: true, forceRestart: false, now });
      }
    },
    [enterIdleWaiting, isCurrentlyDry, triggerNeedsWater]
  );

  const handleVideoEnded = useCallback(
    (endedVideoKey, endedToken) => {
      const m = machineRef.current;
      if (endedToken !== m.playToken || endedVideoKey !== m.videoKey) {
        return;
      }
      const now = Date.now();

      if (m.state === PLANT_STATES.GETTING_WATERED) {
        m.wateringLoopsCompleted += 1;
        m.lastInteractionTime = now;
        if (m.wateringLoopsCompleted < m.wateringTargetLoops) {
          m.playToken += 1;
          syncView(now);
        } else if (isCurrentlyDry()) {
          m.state = PLANT_STATES.NEEDS_WATER;
          m.videoKey = "needs_water";
          m.boredPhase = "waiting";
          m.playingBug = null;
          m.playToken += 1;
          syncView(now);
        } else {
          enterIdleWaiting({ resetInteraction: true, forceRestart: true, now });
        }
        return;
      }

      if (m.state === PLANT_STATES.TOUCH_HAPPY) {
        m.lastInteractionTime = now;
        if (isCurrentlyDry()) {
          m.state = PLANT_STATES.NEEDS_WATER;
          m.videoKey = "needs_water";
          m.boredPhase = "waiting";
          m.playingBug = null;
          m.playToken += 1;
          syncView(now);
        } else {
          enterIdleWaiting({ resetInteraction: true, forceRestart: true, now });
        }
        return;
      }

      if (m.state === PLANT_STATES.BORED_BUG) {
        // After bug leaves, immediately play idle (6.0s or custom GIF duration) for 1 full cycle
        enterPostBugIdle(now);
        return;
      }

      if (m.state === PLANT_STATES.IDLE) {
        if (m.boredPhase === "post_bug_idle") {
          // User still hasn't touched the screen -> loop back to active bug clip
          enterBoredBug(now);
        } else if (now - m.lastInteractionTime >= optionsRef.current.boredInactivityMs) {
          enterBoredBug(now);
        } else {
          // Keep looping idle cleanly
          m.playToken += 1;
          syncView(now);
        }
      }
    },
    [enterBoredBug, enterIdleWaiting, enterPostBugIdle, isCurrentlyDry, syncView]
  );

  const activeState = snapshot.state;
  const activeVideoKey = snapshot.videoKey;
  const activeBoredPhase = snapshot.boredPhase;
  const activePlayToken = snapshot.playToken;

  const resolvedMedia =
    (mediaMap && mediaMap[activeVideoKey]) || PLANT_VIDEOS[activeVideoKey];
  const activeMediaType = resolvedMedia ? resolvedMedia.mediaType : "mp4";
  const activeDurationMs = resolvedMedia ? resolvedMedia.durationMs : 4000;

  // Cycle completion timer:
  // - For custom GIF slots (no native <video> ended event): fires at exact GIF/default cycle duration.
  // - For MP4 slots: safety fallback timer (+500ms buffer) in case native ended event is throttled.
  useEffect(() => {
    const needsEndTimer =
      activeState === PLANT_STATES.GETTING_WATERED ||
      activeState === PLANT_STATES.TOUCH_HAPPY ||
      activeState === PLANT_STATES.BORED_BUG ||
      (activeState === PLANT_STATES.IDLE && activeBoredPhase === "post_bug_idle");

    if (!needsEndTimer) return undefined;

    const delayMs =
      activeMediaType === "gif"
        ? activeDurationMs
        : activeDurationMs + ENDED_FALLBACK_BUFFER_MS;

    const timerId = window.setTimeout(() => {
      handleVideoEnded(activeVideoKey, activePlayToken);
    }, delayMs);

    return () => window.clearTimeout(timerId);
  }, [
    activeState,
    activeVideoKey,
    activeBoredPhase,
    activePlayToken,
    activeMediaType,
    activeDurationMs,
    handleVideoEnded,
  ]);

  // 250ms ticker: updates countdowns, checks boredom inactivity threshold, and checks 5-min bug switch
  useEffect(() => {
    const intervalId = window.setInterval(() => {
      const now = Date.now();
      const m = machineRef.current;
      const { boredInactivityMs: inactivityLimit } = optionsRef.current;

      if (now >= m.nextBugSwitchAt) {
        performBugSwitch(now);
        return;
      }

      if (
        m.state === PLANT_STATES.IDLE &&
        m.boredPhase === "waiting" &&
        now - m.lastInteractionTime >= inactivityLimit
      ) {
        enterBoredBug(now);
        return;
      }

      syncView(now);
    }, 250);

    return () => window.clearInterval(intervalId);
  }, [enterBoredBug, performBugSwitch, syncView]);

  // Strict Digital Pot sensor / Firebase binding (watering spike + dry threshold <= DRY_THRESHOLD)
  useEffect(() => {
    const now = Date.now();
    if (lastPotIdRef.current !== potId) {
      lastPotIdRef.current = potId;
      moistureSamplesRef.current = [];
      prevWateringFlagRef.current = Boolean(wateringEvent);
    }

    const m = machineRef.current;

    // 1. Explicit real-time watering event flag (rising edge)
    const isWateringNow = Boolean(wateringEvent);
    if (isWateringNow && !prevWateringFlagRef.current) {
      prevWateringFlagRef.current = true;
      m.demoMode = null;
      triggerGettingWatered({ isDemo: false, now });
      return;
    }
    prevWateringFlagRef.current = isWateringNow;

    if (!isValidNumber(moisture)) return;

    // 2. Sudden moisture increase detection (+5% within short interval)
    const cutoff = now - wateringWindowMs;
    const recent = moistureSamplesRef.current.filter((s) => s.ts >= cutoff);
    let detectedWateringSpike = false;

    if (recent.length > 0) {
      let minRecent = recent[0].moisture;
      for (let i = 1; i < recent.length; i += 1) {
        if (recent[i].moisture < minRecent) minRecent = recent[i].moisture;
      }
      if (moisture - minRecent >= wateringDeltaPct) {
        detectedWateringSpike = true;
      }
    }

    if (detectedWateringSpike) {
      moistureSamplesRef.current = [{ ts: now, moisture }];
      m.demoMode = null;
      triggerGettingWatered({ isDemo: false, now });
      return;
    }

    recent.push({ ts: now, moisture });
    moistureSamplesRef.current = recent.slice(-20);

    // 3. Dry threshold handling (moisture <= dryThreshold, including 0% and 20%)
    if (m.demoMode !== null) return;

    if (moisture <= dryThreshold) {
      triggerNeedsWater({ isDemo: false, now });
    } else if (m.state === PLANT_STATES.NEEDS_WATER) {
      enterIdleWaiting({ resetInteraction: true, forceRestart: true, now });
    }
  }, [
    potId,
    moisture,
    wateringEvent,
    lastUpdated,
    dryThreshold,
    wateringDeltaPct,
    wateringWindowMs,
    triggerGettingWatered,
    triggerNeedsWater,
    enterIdleWaiting,
  ]);

  const boredRemainingMs =
    snapshot.state === PLANT_STATES.IDLE && snapshot.boredPhase === "waiting"
      ? Math.max(0, boredInactivityMs - (snapshot.now - snapshot.lastInteractionTime))
      : 0;

  const bugSwitchRemainingMs = Math.max(0, snapshot.nextBugSwitchAt - snapshot.now);

  const shouldLoopVideo =
    snapshot.videoKey === "needs_water" ||
    (snapshot.videoKey === "idle" &&
      snapshot.state === PLANT_STATES.IDLE &&
      snapshot.boredPhase === "waiting");

  return {
    state: snapshot.state,
    videoKey: snapshot.videoKey,
    videoMeta: resolvedMedia,
    boredPhase: snapshot.boredPhase,
    activeBug: snapshot.activeBug,
    playingBug: snapshot.playingBug,
    pendingBugSwitch: snapshot.pendingBugSwitch,
    wateringLoopsCompleted: snapshot.wateringLoopsCompleted,
    wateringTargetLoops: snapshot.wateringTargetLoops,
    playToken: snapshot.playToken,
    demoMode: snapshot.demoMode,
    boredRemainingMs,
    bugSwitchRemainingMs,
    shouldLoopVideo,
    handleVideoEnded,
    triggerTouchHappy,
    triggerIdle,
    triggerBoredNow,
    triggerGettingWatered,
    triggerNeedsWater,
    performBugSwitch,
    simulateReopen,
    clearDemoOverride,
  };
}
