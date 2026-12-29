import { useState, useEffect } from "react";
import "./App.css";
import { useAuth } from "./hooks/useAuth";
import { usePlants } from "./hooks/usePlants";
import { useMyPots } from "./hooks/useMyPots";
import { resolveView } from "./lib/view";
import { enabledOnThisDevice, listenForeground } from "./lib/notifications";
import ViewSelect from "./components/ViewSelect";
import InstallAppBanner from "./components/InstallAppBanner";
import Home from "./pages/Home";
import Chart from "./pages/Chart";
import Plants from "./pages/Plants";
import Account from "./pages/Account";

const VIEW_KEY = "soilmate.view";

function readSavedView() {
  try {
    return localStorage.getItem(VIEW_KEY) || "";
  } catch {
    return "";
  }
}

const TABS = [
  { key: "home", icon: "🏠", label: "Home" },
  { key: "chart", icon: "📈", label: "Chart" },
  { key: "plants", icon: "🪴", label: "Plants" },
  { key: "account", icon: "👤", label: "Account" },
];

export default function App() {
  const user = useAuth(); // undefined = checking, null = signed out
  const uid = user ? user.uid : null;
  const { plants, loading: plantsLoading, error: plantsError } = usePlants(uid);
  const { pots: myPots, loading: potsLoading, error: potsError } = useMyPots(uid);
  const [tab, setTab] = useState("home");
  const [view, setViewState] = useState(readSavedView);
  const [notifRev, setNotifRev] = useState(0);

  function setView(next) {
    setViewState(next);
    try {
      localStorage.setItem(VIEW_KEY, next);
    } catch {
      /* ignore */
    }
  }

  // While the app is open, also show incoming pushes as notifications
  useEffect(() => {
    if (!user || !enabledOnThisDevice()) return undefined;
    return listenForeground();
  }, [user, notifRev]);

  const { potId, plant, viewKey } = resolveView(view, plants, myPots);
  const loadingAccountData = !!uid && (plantsLoading || potsLoading);

  return (
    <div className="app">
      <header className="header">
        <h1 className="brand-title">
          <img src={`${import.meta.env.BASE_URL}icon-192.png?v=2`} alt="" className="brand-logo" />
          <span>Soilmate</span>
        </h1>
        {user && (tab === "home" || tab === "chart") && (
          <ViewSelect view={viewKey} setView={setView} plants={plants} myPots={myPots} />
        )}
      </header>

      <InstallAppBanner />

      <main>
        {tab === "home" && (
          <Home
            user={user}
            potId={potId}
            plant={plant}
            loadingAccountData={loadingAccountData}
            goAccount={() => setTab("account")}
            goPlants={() => setTab("plants")}
          />
        )}
        {tab === "chart" && (
          <Chart
            user={user}
            potId={potId}
            plant={plant}
            loadingAccountData={loadingAccountData}
            goAccount={() => setTab("account")}
            goPlants={() => setTab("plants")}
          />
        )}
        {tab === "plants" && (
          <Plants
            user={user}
            plants={plants}
            loading={plantsLoading}
            error={plantsError}
            myPots={myPots}
            potsLoading={potsLoading}
            potsError={potsError}
            goAccount={() => setTab("account")}
            openPlant={(id) => {
              setView(`plant:${id}`);
              setTab("home");
            }}
            openPot={(id) => {
              setView(`pot:${id}`);
              setTab("home");
            }}
          />
        )}
        {tab === "account" && (
          <Account user={user} onNotificationsChanged={() => setNotifRev((n) => n + 1)} />
        )}
      </main>

      <nav className="tabbar">
        {TABS.map((t) => (
          <button key={t.key} className={t.key === tab ? "active" : ""} onClick={() => setTab(t.key)}>
            <span className="tab-icon">{t.icon}</span>
            {t.label}
          </button>
        ))}
      </nav>
    </div>
  );
}
