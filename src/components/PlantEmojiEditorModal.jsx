import { useEffect, useRef, useState } from "react";
import { VIDEO_KEYS, formatSecondsMs } from "../lib/plantVideoConfig";
import "./PlantEmojiEditorModal.css";

function formatFileSize(bytes) {
  if (typeof bytes !== "number" || !Number.isFinite(bytes)) return "";
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

function SlotPreviewVideo({ src, scrollRoot }) {
  const videoRef = useRef(null);
  const visibleRef = useRef(true);

  useEffect(() => {
    const el = videoRef.current;
    if (!el) return undefined;

    el.muted = true;
    el.defaultMuted = true;
    el.loop = true;
    el.playsInline = true;

    const tryPlay = () => {
      if (!visibleRef.current) return;
      el.muted = true;
      const p = el.play();
      if (p && typeof p.catch === "function") {
        p.catch(() => {});
      }
    };

    if (typeof window !== "undefined" && "IntersectionObserver" in window) {
      const observer = new window.IntersectionObserver(
        (entries) => {
          const entry = entries[0];
          const isVisible = Boolean(entry && entry.isIntersecting);
          visibleRef.current = isVisible;
          if (isVisible) {
            tryPlay();
          } else if (!el.paused) {
            el.pause();
          }
        },
        { root: scrollRoot || null, threshold: 0.05 }
      );
      observer.observe(el);
      tryPlay();
      return () => {
        observer.disconnect();
        if (!el.paused) el.pause();
      };
    }

    tryPlay();
    return () => {
      if (!el.paused) el.pause();
    };
  }, [src, scrollRoot]);

  return (
    <video
      ref={videoRef}
      src={src}
      className="emoji-slot-media"
      autoPlay
      loop
      muted
      playsInline
      preload="auto"
      disablePictureInPicture
      onLoadedData={(e) => {
        const el = e.currentTarget;
        el.muted = true;
        if (visibleRef.current && el.paused) {
          const p = el.play();
          if (p && typeof p.catch === "function") p.catch(() => {});
        }
      }}
      onCanPlay={(e) => {
        const el = e.currentTarget;
        el.muted = true;
        if (visibleRef.current && el.paused) {
          const p = el.play();
          if (p && typeof p.catch === "function") p.catch(() => {});
        }
      }}
    />
  );
}

export default function PlantEmojiEditorModal({
  open,
  onClose,
  customEmojis,
}) {
  const fileInputRefs = useRef({});
  const [gridEl, setGridEl] = useState(null);
  const [slotErrors, setSlotErrors] = useState(() => ({}));
  const [statusNote, setStatusNote] = useState("");

  // Close modal on Escape key
  useEffect(() => {
    if (!open) return undefined;
    function onKeyDown(e) {
      if (e.key === "Escape") {
        onClose();
      }
    }
    window.addEventListener("keydown", onKeyDown);
    return () => window.removeEventListener("keydown", onKeyDown);
  }, [open, onClose]);

  if (!open) return null;

  const { mediaMap, customCount, busySlot, error, uploadSlot, resetSlot, resetAllSlots } =
    customEmojis;

  async function handleFileSelect(slotKey, event) {
    const input = event.target;
    const file = input.files && input.files[0];
    // Reset input value so re-selecting the same file works cleanly
    input.value = "";
    if (!file) return;

    setStatusNote("");
    setSlotErrors((prev) => {
      if (!prev[slotKey]) return prev;
      const next = { ...prev };
      delete next[slotKey];
      return next;
    });

    const result = await uploadSlot(slotKey, file);
    if (!result.ok) {
      setSlotErrors((prev) => ({ ...prev, [slotKey]: result.error }));
    } else {
      setStatusNote(`Saved custom animation for ${mediaMap[slotKey].editorTitle}.`);
    }
  }

  async function handleResetOne(slotKey) {
    setStatusNote("");
    setSlotErrors((prev) => {
      if (!prev[slotKey]) return prev;
      const next = { ...prev };
      delete next[slotKey];
      return next;
    });
    const res = await resetSlot(slotKey);
    if (res.ok) {
      setStatusNote(`Restored default animation for ${mediaMap[slotKey].editorTitle}.`);
    }
  }

  async function handleResetAll() {
    setStatusNote("");
    setSlotErrors({});
    const res = await resetAllSlots();
    if (res.ok) {
      setStatusNote("All 6 expressions restored to default animations.");
    }
  }

  return (
    <div
      className="emoji-modal-backdrop"
      role="dialog"
      aria-modal="true"
      aria-labelledby="emoji-editor-title"
      data-testid="emoji-editor-modal"
      onClick={(e) => {
        if (e.target === e.currentTarget) onClose();
      }}
    >
      <div className="emoji-modal-sheet">
        <div className="emoji-modal-header">
          <div>
            <h2 id="emoji-editor-title">Customize Plant Face</h2>
            <p className="emoji-modal-subtitle">
              Upload your own <strong>.mp4</strong> or <strong>.gif</strong> (max 20 MB) for any
              expression. Saved locally in IndexedDB so all sensor &amp; touch reactions stay intact.
            </p>
          </div>
          <button
            type="button"
            className="emoji-modal-close"
            onClick={onClose}
            aria-label="Close Customize Face modal"
          >
            ✕
          </button>
        </div>

        {error && (
          <div className="emoji-modal-alert error" role="alert">
            {error}
          </div>
        )}
        {statusNote && (
          <div className="emoji-modal-alert success" role="status">
            {statusNote}
          </div>
        )}

        <div className="emoji-slot-grid" ref={setGridEl}>
          {VIDEO_KEYS.map((slotKey) => {
            const slot = mediaMap[slotKey];
            const isBusy = busySlot === slotKey || busySlot === "__all__";
            const slotErr = slotErrors[slotKey];

            return (
              <div
                key={slotKey}
                className={`emoji-slot-card${slot.isCustom ? " is-custom" : ""}`}
                data-testid={`emoji-slot-${slotKey}`}
              >
                <div
                  className="emoji-slot-preview"
                  role="button"
                  tabIndex={0}
                  title={`Upload custom .mp4 or .gif for ${slot.editorTitle}`}
                  onClick={() => {
                    const input = fileInputRefs.current[slotKey];
                    if (input && !isBusy) input.click();
                  }}
                  onKeyDown={(e) => {
                    if (e.key === "Enter" || e.key === " ") {
                      e.preventDefault();
                      const input = fileInputRefs.current[slotKey];
                      if (input && !isBusy) input.click();
                    }
                  }}
                >
                  {slot.mediaType === "gif" ? (
                    <img
                      src={slot.src}
                      alt={`${slot.editorTitle} preview`}
                      className="emoji-slot-media"
                    />
                  ) : (
                    <SlotPreviewVideo key={slot.src} src={slot.src} scrollRoot={gridEl} />
                  )}
                  <span className={`emoji-slot-badge${slot.isCustom ? " custom" : ""}`}>
                    {slot.isCustom ? `Custom ${slot.mediaType.toUpperCase()}` : "Default"}
                  </span>
                </div>

                <div className="emoji-slot-info">
                  <div className="emoji-slot-title-row">
                    <h3>{slot.editorTitle}</h3>
                    <span className="emoji-slot-duration">{formatSecondsMs(slot.durationMs)}</span>
                  </div>
                  <p className="emoji-slot-desc">{slot.editorDescription}</p>
                  <p className="emoji-slot-file" title={slot.file}>
                    {slot.file}
                    {slot.sizeBytes ? ` · ${formatFileSize(slot.sizeBytes)}` : ""}
                  </p>
                </div>

                {slotErr && (
                  <p className="emoji-slot-error" role="alert">
                    {slotErr}
                  </p>
                )}

                <input
                  ref={(el) => {
                    if (el) fileInputRefs.current[slotKey] = el;
                    else delete fileInputRefs.current[slotKey];
                  }}
                  type="file"
                  accept="video/mp4,image/gif"
                  className="emoji-file-input"
                  data-testid={`emoji-file-input-${slotKey}`}
                  onChange={(e) => handleFileSelect(slotKey, e)}
                />

                <div className="emoji-slot-actions">
                  <button
                    type="button"
                    className="emoji-slot-btn primary"
                    disabled={isBusy}
                    onClick={() => {
                      const input = fileInputRefs.current[slotKey];
                      if (input) input.click();
                    }}
                  >
                    {isBusy ? "Saving..." : "Upload .mp4 / .gif"}
                  </button>
                  <button
                    type="button"
                    className="emoji-slot-btn"
                    data-testid={`emoji-reset-${slotKey}`}
                    disabled={!slot.isCustom || isBusy}
                    onClick={() => handleResetOne(slotKey)}
                  >
                    Reset
                  </button>
                </div>
              </div>
            );
          })}
        </div>

        <div className="emoji-modal-footer">
          <button
            type="button"
            className="emoji-footer-btn danger"
            data-testid="emoji-reset-all"
            disabled={customCount === 0 || busySlot !== null}
            onClick={handleResetAll}
          >
            Reset All to Default {customCount > 0 ? `(${customCount})` : ""}
          </button>
          <button type="button" className="emoji-footer-btn primary" onClick={onClose}>
            Done
          </button>
        </div>
      </div>
    </div>
  );
}
