import { useState } from "react";
import { usePwaInstall } from "../hooks/usePwaInstall";
import "./InstallAppBanner.css";

export default function InstallAppBanner() {
  const {
    isInstalled,
    isIos,
    canNativeInstall,
    installing,
    dismissed,
    triggerInstall,
    dismiss,
  } = usePwaInstall();
  const [showGuide, setShowGuide] = useState(false);

  // Hide completely once opened from Home Screen / installed as a standalone Web App
  if (isInstalled || dismissed) return null;

  // Show when native 1-tap install is available, on iOS Safari, or offer manual guide
  return (
    <section className="install-banner" aria-label="Install Soilmate Web App" data-testid="install-app-banner">
      <div className="install-banner-row">
        <img src="/icon-192.png" alt="Soilmate icon" className="install-banner-icon" />
        <div className="install-banner-text">
          <strong>Add Soilmate to Home Screen</strong>
          <span>
            {canNativeInstall
              ? "Install as an app icon for 1-tap full-screen access."
              : isIos
                ? "Tap Share (↑) then \"Add to Home Screen\" to save an icon."
                : "Save an app icon to your phone or desktop for 1-tap access."}
          </span>
        </div>

        <div className="install-banner-actions">
          {canNativeInstall ? (
            <button
              type="button"
              className="install-banner-btn"
              disabled={installing}
              onClick={triggerInstall}
            >
              {installing ? "Installing..." : "Install"}
            </button>
          ) : (
            <button
              type="button"
              className="install-banner-btn"
              onClick={() => setShowGuide((v) => !v)}
            >
              {showGuide ? "Hide" : "How?"}
            </button>
          )}
          <button
            type="button"
            className="install-banner-close"
            aria-label="Dismiss install banner"
            onClick={dismiss}
          >
            ✕
          </button>
        </div>
      </div>

      {showGuide && !canNativeInstall && (
        <ol className="install-guide">
          {isIos ? (
            <>
              <li>Tap the <strong>Share</strong> icon (square with upward arrow) in Safari.</li>
              <li>Scroll down and tap <strong>Add to Home Screen</strong>.</li>
              <li>Tap <strong>Add</strong> — the Soilmate icon will appear on your home screen.</li>
            </>
          ) : (
            <>
              <li>Open your browser menu (<strong>⋮</strong> on Chrome/Android or <strong>⋯</strong> on Edge).</li>
              <li>Tap <strong>Install app</strong> or <strong>Add to Home screen</strong>.</li>
              <li>Confirm to place the Soilmate icon on your home screen / desktop.</li>
            </>
          )}
        </ol>
      )}
    </section>
  );
}
