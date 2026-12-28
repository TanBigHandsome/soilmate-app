import { useCallback, useEffect, useRef, useState } from "react";
import { useCustomEmojis } from "../hooks/useCustomEmojis";
import { usePlantStateMachine } from "../hooks/usePlantStateMachine";
import {
  DEFAULT_BORED_INACTIVITY_MS,
  DEFAULT_DRY_THRESHOLD,
  PLANT_STATES,
  VIDEO_KEYS,
} from "../lib/plantVideoConfig";
import PlantDebugPanel from "./PlantDebugPanel";
import PlantEmojiEditorModal from "./PlantEmojiEditorModal";
import "./PlantEmojiDisplay.css";

function getStateBanner(state, playingBug, fallbackMood) {
  if (state === PLANT_STATES.GETTING_WATERED) {
    return { cls: "wet", text: "Ahh, refreshing! Thank you for the water 💧" };
  }
  if (state === PLANT_STATES.NEEDS_WATER) {
    return { cls: "thirsty", text: "I'm really thirsty! Please water me 🥀" };
  }
  if (state === PLANT_STATES.TOUCH_HAPPY) {
    return { cls: "happy", text: "Hehe, that makes me so happy! ✨" };
  }
  if (state === PLANT_STATES.BORED_BUG) {
    return {
      cls: "happy",
      text:
        playingBug === "ladybug"
          ? "Ooh, look! A cute ladybug dropped by 🐞"
          : "Hmm... watching a little flying bug buzz by 🐝",
    };
  }
  if (fallbackMood) return fallbackMood;
  return { cls: "happy", text: "Tap my face to say hello! 🌱" };
}

export default function PlantEmojiDisplay({
  potId = "pot1",
  sensorReading = null,
  mood = null,
  defaultDryThreshold = DEFAULT_DRY_THRESHOLD,
}) {
  const [debugOpen, setDebugOpen] = useState(false);
  const [editorOpen, setEditorOpen] = useState(false);
  const [dryThreshold, setDryThreshold] = useState(defaultDryThreshold);
  const [boredDelaySec, setBoredDelaySec] = useState(DEFAULT_BORED_INACTIVITY_MS / 1000);
  const [loadedMap, setLoadedMap] = useState(() => ({}));
  const [simSensor, setSimSensor] = useState(null); // null or { moisture: number, updatedAt: number }

  const videoRefs = useRef({});
  const lastActiveKeyRef = useRef(null);
  const lastPointerDownAtRef = useRef(0);
  const shouldLoopRef = useRef(true);

  const customEmojis = useCustomEmojis();
  const { mediaMap, customCount } = customEmojis;

  const liveMoisture =
    sensorReading && typeof sensorReading.moisture === "number" ? sensorReading.moisture : null;
  const effectiveMoisture = simSensor !== null ? simSensor.moisture : liveMoisture;
  const effectiveWateringEvent =
    simSensor !== null ? false : Boolean(sensorReading && sensorReading.wateringEvent);
  const effectiveLastUpdated =
    simSensor !== null ? simSensor.updatedAt : sensorReading ? sensorReading.lastUpdated : null;

  const machine = usePlantStateMachine({
    potId,
    moisture: effectiveMoisture,
    wateringEvent: effectiveWateringEvent,
    lastUpdated: effectiveLastUpdated,
    mediaMap,
    dryThreshold,
    boredInactivityMs: boredDelaySec * 1000,
  });

  const activeMedia = mediaMap[machine.videoKey];

  // Detect any MP4 videos already ready from cache on mount (async via rAF to avoid cascading render)
  useEffect(() => {
    const rafId = window.requestAnimationFrame(() => {
      const alreadyReady = {};
      for (const key of VIDEO_KEYS) {
        const media = mediaMap[key];
        if (media && media.mediaType === "gif") {
          alreadyReady[key] = true;
          continue;
        }
        const el = videoRefs.current[key];
        if (el && el.readyState >= 2) {
          alreadyReady[key] = true;
        }
      }
      if (Object.keys(alreadyReady).length > 0) {
        setLoadedMap((prev) => ({ ...prev, ...alreadyReady }));
      }
    });
    return () => window.cancelAnimationFrame(rafId);
  }, [mediaMap]);

  // Keep the active video's loop property synced without restarting playback
  useEffect(() => {
    shouldLoopRef.current = machine.shouldLoopVideo;
    const activeEl = videoRefs.current[machine.videoKey];
    if (activeEl) {
      activeEl.loop = machine.shouldLoopVideo;
    }
  }, [machine.videoKey, machine.shouldLoopVideo]);

  // Keyboard shortcut 'D' toggles the Demo/Debug Panel (ignored while Customize modal is open)
  useEffect(() => {
    function onKeyDown(e) {
      if (editorOpen) return;
      if (e.ctrlKey || e.metaKey || e.altKey) return;
      const tag = e.target && e.target.tagName ? e.target.tagName.toLowerCase() : "";
      if (tag === "input" || tag === "textarea" || tag === "select" || e.target?.isContentEditable) {
        return;
      }
      if (e.key === "d" || e.key === "D") {
        setDebugOpen((open) => !open);
      }
    }
    window.addEventListener("keydown", onKeyDown);
    return () => window.removeEventListener("keydown", onKeyDown);
  }, [editorOpen]);

  // Zero-flicker playback controller for mixed MP4 (<video>) + GIF (<img>) slots.
  const activeSrc = activeMedia ? activeMedia.src : "";
  const activeMediaType = activeMedia ? activeMedia.mediaType : "mp4";

  useEffect(() => {
    const activeKey = machine.videoKey;
    const previousKey = lastActiveKeyRef.current;
    lastActiveKeyRef.current = activeKey;

    if (activeMediaType === "mp4") {
      const activeEl = videoRefs.current[activeKey];
      if (activeEl) {
        activeEl.muted = true;
        activeEl.loop = shouldLoopRef.current;
        try {
          activeEl.currentTime = 0;
        } catch {
          /* video metadata may still be loading */
        }
        const playPromise = activeEl.play();
        if (playPromise && typeof playPromise.catch === "function") {
          playPromise.catch(() => {
            /* Autoplay blocked or interrupted before ready; onCanPlay will retry */
          });
        }
      }
    }

    // Keep previous video layered under active layer for 1 paint frame, then pause & rewind others
    if (previousKey && previousKey !== activeKey) {
      const prevEl = videoRefs.current[previousKey];
      if (prevEl) {
        prevEl.classList.add("is-prev");
      }
    }

    const rafId = window.requestAnimationFrame(() => {
      for (const key of VIDEO_KEYS) {
        if (key === activeKey) continue;
        const el = videoRefs.current[key];
        if (!el) continue;
        el.classList.remove("is-prev");
        if (!el.paused) {
          el.pause();
        }
        try {
          if (el.readyState >= 2 && el.currentTime !== 0) {
            el.currentTime = 0;
          }
        } catch {
          /* ignore seek errors while loading */
        }
      }
    });

    return () => window.cancelAnimationFrame(rafId);
  }, [machine.videoKey, machine.playToken, activeSrc, activeMediaType]);

  const handleLoaded = useCallback(
    (key) => {
      setLoadedMap((prev) => (prev[key] ? prev : { ...prev, [key]: true }));
      if (key === machine.videoKey) {
        const el = videoRefs.current[key];
        if (el && el.paused) {
          el.muted = true;
          el.loop = shouldLoopRef.current;
          const p = el.play();
          if (p && typeof p.catch === "function") {
            p.catch(() => {});
          }
        }
      }
    },
    [machine.videoKey]
  );

  const handlePointerDown = useCallback(
    (e) => {
      if (e.button !== undefined && e.button !== 0) return;
      lastPointerDownAtRef.current = Date.now();
      machine.triggerTouchHappy();
    },
    [machine]
  );

  const handleClick = useCallback(() => {
    if (Date.now() - lastPointerDownAtRef.current < 500) {
      return;
    }
    machine.triggerTouchHappy();
  }, [machine]);

  const handleKeyDownStage = useCallback(
    (e) => {
      if (e.key === "Enter" || e.key === " ") {
        e.preventDefault();
        machine.triggerTouchHappy();
      }
    },
    [machine]
  );

  const handleInjectSimMoisture = useCallback(
    (nextMoisture) => {
      machine.clearDemoOverride();
      setSimSensor({
        moisture: Math.max(0, Math.min(100, nextMoisture)),
        updatedAt: Date.now(),
      });
    },
    [machine]
  );

  const handleClearSimSensor = useCallback(() => {
    setSimSensor(null);
    machine.clearDemoOverride();
  }, [machine]);

  const loadedCount = VIDEO_KEYS.filter((k) => Boolean(loadedMap[k])).length;
  const banner = getStateBanner(machine.state, machine.playingBug, mood);

  const sensorBadge =
    simSensor !== null
      ? {
          cls: simSensor.moisture <= dryThreshold ? "warn" : "sim",
          text: `Sim Pot · ${simSensor.moisture}%`,
        }
      : liveMoisture !== null
        ? {
            cls: liveMoisture <= dryThreshold ? "warn" : "live",
            text: `Live Pot · ${liveMoisture}%`,
          }
        : {
            cls: "idle",
            text: "Waiting for Pot Sensor",
          };

  return (
    <section
      className="pet pet-oled-card"
      data-plant-state={machine.state}
      data-active-video={activeMedia.file}
      data-active-media-type={activeMedia.mediaType}
      data-active-custom={activeMedia.isCustom ? "true" : "false"}
    >
      <div className="plant-card-toolbar">
        <span className={`plant-sensor-pill ${sensorBadge.cls}`} data-testid="sensor-binding-pill">
          <span className="plant-sensor-dot" aria-hidden="true" />
          {sensorBadge.text}
        </span>

        <button
          type="button"
          className="plant-customize-btn"
          data-testid="open-emoji-editor"
          onClick={() => setEditorOpen(true)}
        >
          <span aria-hidden="true">🎨</span>
          <span>Edit Emoji</span>
          {customCount > 0 && <span className="plant-customize-count">{customCount}</span>}
        </button>
      </div>

      <div
        className="plant-oled-stage"
        role="button"
        tabIndex={0}
        aria-label="Interactive plant face. Tap or click to pet your plant."
        onPointerDown={handlePointerDown}
        onClick={handleClick}
        onKeyDown={handleKeyDownStage}
      >
        {VIDEO_KEYS.map((key) => {
          const media = mediaMap[key];
          const isActive = key === machine.videoKey;

          if (media.mediaType === "gif") {
            return (
              <img
                key={`${key}-gif-${media.src}-${isActive ? machine.playToken : "idle"}`}
                className={`plant-video plant-gif${isActive ? " is-active" : ""}`}
                src={media.src}
                alt={media.editorTitle}
                data-video-key={key}
                data-media-type="gif"
                onLoad={() => handleLoaded(key)}
              />
            );
          }

          return (
            <video
              key={`${key}-mp4-${media.src}`}
              ref={(node) => {
                if (node) {
                  videoRefs.current[key] = node;
                } else {
                  delete videoRefs.current[key];
                }
              }}
              className={`plant-video${isActive ? " is-active" : ""}`}
              src={media.src}
              muted
              playsInline
              preload="auto"
              disablePictureInPicture
              controlsList="nodownload noplaybackrate noremoteplayback"
              data-video-key={key}
              data-media-type="mp4"
              onLoadedData={() => handleLoaded(key)}
              onCanPlay={() => handleLoaded(key)}
              onEnded={() => {
                if (key === machine.videoKey) {
                  machine.handleVideoEnded(key, machine.playToken);
                }
              }}
            />
          );
        })}

        <button
          type="button"
          className={`plant-debug-toggle${debugOpen ? " active" : ""}`}
          title="Toggle Plant State Demo / Debug Panel (Key: D)"
          aria-label="Toggle Demo and Debug Panel"
          aria-expanded={debugOpen}
          onPointerDown={(e) => e.stopPropagation()}
          onClick={(e) => {
            e.stopPropagation();
            setDebugOpen((open) => !open);
          }}
        >
          D
        </button>
      </div>

      <div className={`banner ${banner.cls}`}>{banner.text}</div>

      {debugOpen && (
        <PlantDebugPanel
          machine={machine}
          loadedCount={loadedCount}
          totalVideos={VIDEO_KEYS.length}
          liveMoisture={effectiveMoisture}
          isSimulatingSensor={simSensor !== null}
          dryThreshold={dryThreshold}
          onDryThresholdChange={setDryThreshold}
          boredDelaySec={boredDelaySec}
          onBoredDelayChange={setBoredDelaySec}
          onInjectSimMoisture={handleInjectSimMoisture}
          onClearSimSensor={handleClearSimSensor}
          onClose={() => setDebugOpen(false)}
        />
      )}

      <PlantEmojiEditorModal
        open={editorOpen}
        onClose={() => setEditorOpen(false)}
        customEmojis={customEmojis}
      />
    </section>
  );
}
