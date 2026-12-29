import { useEffect, useState } from "react";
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

  const [manualTipOpen, setManualTipOpen] = useState(false);

  // Close popup on Escape key
  useEffect(() => {
    if (isInstalled || dismissed) return undefined;
    function onKeyDown(e) {
      if (e.key === "Escape") dismiss();
    }
    window.addEventListener("keydown", onKeyDown);
    return () => window.removeEventListener("keydown", onKeyDown);
  }, [isInstalled, dismissed, dismiss]);

  // Hide completely once opened from Home Screen / installed as a standalone Web App
  if (isInstalled || dismissed) return null;

  async function handlePrimaryInstallClick() {
    if (canNativeInstall) {
      await triggerInstall();
    } else {
      setManualTipOpen(true);
    }
  }

  return (
    <div
      className="install-modal-backdrop"
      role="dialog"
      aria-modal="true"
      aria-labelledby="install-modal-title"
      data-testid="install-app-modal"
      onClick={(e) => {
        if (e.target === e.currentTarget) dismiss();
      }}
    >
      <div className="install-modal-card">
        <button
          type="button"
          className="install-modal-close"
          aria-label="Close install popup"
          onClick={dismiss}
        >
          ✕
        </button>

        <div className="install-modal-icon-wrap">
          <img
            src={`${import.meta.env.BASE_URL}icon-512.png?v=2`}
            alt="Soilmate App Icon"
            className="install-modal-icon"
          />
        </div>

        <span className="install-modal-pill">Smart Pot Web App</span>
        <h2 id="install-modal-title" className="install-modal-title">
          Install Soilmate
        </h2>
        <p className="install-modal-desc">
          Add the Soilmate icon to your home screen for <strong>1-tap full-screen access</strong>—just
          like a real app!
        </p>

        {canNativeInstall ? (
          <button
            type="button"
            className="install-modal-cta"
            data-testid="install-modal-cta"
            disabled={installing}
            onClick={handlePrimaryInstallClick}
          >
            {installing ? "Installing..." : "📲 Install App to Home Screen"}
          </button>
        ) : (
          <>
            {!manualTipOpen && (
              <button
                type="button"
                className="install-modal-cta"
                data-testid="install-modal-cta"
                onClick={handlePrimaryInstallClick}
              >
                📲 Add Soilmate Icon to Home Screen
              </button>
            )}

            {(manualTipOpen || isIos) && (
              <div className="install-modal-steps" data-testid="install-modal-steps">
                <strong>Quick 2-Step Install:</strong>
                <ol>
                  {isIos ? (
                    <>
                      <li>
                        Tap the <strong>Share</strong> button (<code>↑</code>) at the bottom of Safari.
                      </li>
                      <li>
                        Tap <strong>Add to Home Screen</strong> → <strong>Add</strong>.
                      </li>
                    </>
                  ) : (
                    <>
                      <li>
                        Tap your browser menu (<strong>⋮</strong> on Chrome / <strong>⋯</strong> on Edge).
                      </li>
                      <li>
                        Tap <strong>Install app</strong> or <strong>Add to Home screen</strong> → <strong>Install</strong>.
                      </li>
                    </>
                  )}
                </ol>
              </div>
            )}
          </>
        )}

        <button
          type="button"
          className="install-modal-later"
          data-testid="install-modal-later"
          onClick={dismiss}
        >
          Continue in browser for now
        </button>
      </div>
    </div>
  );
}
