import { useEffect, useMemo, useRef, useState } from "react";
import { Icon, Modal } from "./components";
import {
  bytes,
  type LibraryGame,
  type LibraryTarget,
  type Storage,
} from "./types";
import type { LibraryModel } from "./useLibrary";
import { GameActions, LibraryFeedback } from "./LibraryActions";
import { LocalCover } from "./LocalCover";
import { Select } from "./Select";
import { useInfiniteList } from "./infiniteList";
import { formatDate, placeName, t, tn } from "./i18n";
import { useInterfacePrefs } from "./interfaces/choice";
import { CrossbarLibrary } from "./interfaces/CrossbarLibrary";
import { PanoramaLibrary } from "./interfaces/PanoramaLibrary";
import { Files } from "./Files";
import { useFiles } from "./useFiles";

const emptyGames: LibraryGame[] = [];
const checkedTime = (value: number) =>
  formatDate(new Date(value * 1000), {
    month: "short",
    day: "numeric",
    hour: "2-digit",
    minute: "2-digit",
  });

export function Library({
  paired,
  pair,
  model,
  target,
  drives,
  consoleBrowser,
}: {
  paired: boolean;
  pair: () => void;
  model: LibraryModel;
  target: LibraryTarget | null;
  drives: Storage[];
  consoleBrowser: boolean;
}) {
  return paired ? (
    <Inventory model={model} target={target} drives={drives} consoleBrowser={consoleBrowser} />
  ) : (
    <section className="page library">
      <h1>{t("Library")}</h1>
      <div className="empty">
        <Icon name="sources" />
        <h2>{t("See the games on your PS5")}</h2>
        <p>
          {t(
            "Pair this device to see installed games and games available on your drives.",
          )}
        </p>
        <button className="primary" onClick={pair}>
          {t("Pair with your PS5")}
        </button>
      </div>
    </section>
  );
}
// Files replaced Storage: Orbit's drives and their folders, only files.
export type LibrarySection = "games" | "files";
function Inventory({
  model,
  target,
  drives,
  consoleBrowser,
}: {
  model: LibraryModel;
  target: LibraryTarget | null;
  drives: Storage[];
  consoleBrowser: boolean;
}) {
  const { snapshot, error, refreshAt } = model;
  const iface = useInterfacePrefs().prefs.name;
  const [section, setSection] = useState<LibrarySection>("games");
  const files = useFiles(true, section === "files");
  useEffect(() => {
    if (section !== "files") return;
    const back = (event: Event) => {
      event.preventDefault();
      if (!files.up()) setSection("games");
    };
    document.addEventListener("orbit-page-back", back);
    return () => document.removeEventListener("orbit-page-back", back);
  }, [section, files.up]);
  const [lookup, setLookup] = useState<LibraryTarget | null>(null);
  const consumed = useRef(0);
  const [query, setQuery] = useState("");
  const [location, setLocation] = useState("");
  const [selected, setSelected] = useState<string | null>(null);
  const games = snapshot?.games || emptyGames;
  const rows = useMemo(
    () =>
      games
        .filter(
          (g) =>
            (!location || g.location === location) &&
            `${g.title} ${g.titleId} ${g.path} ${g.platform}`
              .toLowerCase()
              .includes(query.trim().toLowerCase()),
        )
        .sort(
          (a, b) =>
            a.title.localeCompare(b.title) ||
            a.titleId.localeCompare(b.titleId),
        ),
    [games, location, query],
  );
  const list = useInfiniteList(rows.length, 48, `${location}\n${query}`);
  const current = games.find((g) => g.titleId === selected);
  const stale = model.stale;
  const busy = (!snapshot && !error) || (!error && !!snapshot?.busy);
  const ready = !!snapshot?.updatedAt;
  useEffect(() => {
    if (!target || consumed.current === target.request) return;
    consumed.current = target.request;
    setSection("games");
    setLocation("");
    setQuery(target.titleId || "");
    setLookup(target);
    void model.read(true);
  }, [target, model.read]);
  useEffect(() => {
    if (!lookup) return;
    const found = games.find((g) =>
      lookup.path ? g.path === lookup.path : g.titleId === lookup.titleId,
    );
    if (found) {
      setSelected(found.titleId);
      setLookup(null);
    }
  }, [games, lookup]);
  useEffect(() => {
    if (selected && !current) setSelected(null);
  }, [selected, current]);
  useEffect(() => {
    // Do not leave a hidden filter active after a drive disappears.
    if (location && !games.some((g) => g.location === location)) {
      setLocation("");
    }
  }, [games, location]);
  function reset() {
    setQuery("");
    setLocation("");
  }
  if (iface === "crossbar")
    return (
      <CrossbarLibrary
        model={model}
        rows={rows}
        section={section}
        setSection={setSection}
        ready={ready}
        busy={busy}
        error={error || (snapshot?.message ? t(snapshot.message) : "")}
        drives={drives}
        files={files}
        consoleBrowser={consoleBrowser}
      />
    );
  if (iface === "panorama")
    return (
      <PanoramaLibrary
        model={model}
        games={games}
        rows={rows}
        section={section}
        setSection={setSection}
        query={query}
        setQuery={setQuery}
        location={location}
        setLocation={setLocation}
        selected={selected}
        setSelected={setSelected}
        ready={ready}
        busy={busy}
        stale={!!stale}
        error={error || (snapshot?.message ? t(snapshot.message) : "")}
        lookup={lookup}
        dismissLookup={() => setLookup(null)}
        drives={drives}
        files={files}
        consoleBrowser={consoleBrowser}
      />
    );
  return (
    <section className="page library">
      <div className="library-heading">
        <div className="page-heading">
          <h1>{t("Library")}</h1>
          <span>{section === "files" ? t("Files") : tn(rows.length, "{count} game", "{count} games")}</span>
        </div>
        <div className="library-heading-actions">
          <button onClick={() => setSection(section === "games" ? "files" : "games")}>
            <Icon name={section === "games" ? "folder" : "sources"} />
            {section === "games" ? t("Files") : t("Games")}
          </button>
          {section !== "files" && !ready && !busy && (
            <button
              onClick={() => void model.read(true)}
              disabled={Date.now() < refreshAt}
            >
              {t("Try again")}
            </button>
          )}
        </div>
      </div>
      {section === "files" ? (
        <Files files={files} drives={drives} consoleBrowser={consoleBrowser} />
      ) : (
      <>
      {stale && (
        <p className="library-sync" role="status">
          {ready
            ? t("Saved snapshot · Last refreshed {time}", {
                time: checkedTime(snapshot!.updatedAt),
              })
            : t("Saved snapshot · Not refreshed yet")}
        </p>
      )}
      {(error || snapshot?.message) && (
        <div className="notice library-notice" role="status">
          <strong>{error || t(snapshot?.message || "")}</strong>
          {ready && (
            <p>
              {t(
                "Showing the last successful result. Game status may have changed.",
              )}
            </p>
          )}
        </div>
      )}
      <LibraryFeedback model={model} />
      {lookup && (
        <div className="notice" role="status">
          <strong>{t("Looking for {title}", { title: lookup.title })}</strong>
          <p>
            {t(
              "The completed file is not in the current Library inventory. Check that your game finished installing, then select Try again.",
            )}
          </p>
          <button onClick={() => setLookup(null)}>{t("Dismiss")}</button>
        </div>
      )}
      {!ready ? (
        <div className="empty compact">
          <Icon name="sources" />
          <h2>{busy ? t("Finding your games") : t("Connect your library")}</h2>
          <p>
            {busy
              ? t("Reading the PKG games installed on your PS5.")
              : t("Could not read your installed games. Select Try again.")}
          </p>
        </div>
      ) : (
        <>
              <div className="library-toolbar">
                <div className="library-filters">
                  <label className="search-field">
                    <Icon name="search" />
                    <input
                      aria-label={t("Search library")}
                      value={query}
                      onChange={(e) => {
                        setQuery(e.target.value);
                      }}
                      placeholder={t("Search your library")}
                    />
                  </label>
                  <Select
                    label={t("Location")}
                    value={location}
                    onChange={(value) => {
                      setLocation(value);
                    }}
                    options={[
                      { value: "", label: t("All locations") },
                      ...[...new Set(games.map((g) => g.location))]
                        .sort()
                        .map((value) => ({ value, label: placeName(value) })),
                    ]}
                  />
                </div>
              </div>
              {rows.length ? (
                <div className="library-grid">
                  {rows
                    .slice(0, list.visible)
                    .map((g) => (
                      <button
                        key={g.titleId}
                        className="library-card"
                        onClick={() => setSelected(g.titleId)}
                        aria-label={t("View library details for {title}", {
                          title: g.title,
                        })}
                      >
                        <LocalCover
                          titleId={g.titleId}
                          cover={g.cover}
                          fallback={g.coverFallback}
                        />
                        <span className="library-card-content">
                          <span className="library-title">{g.title}</span>
                          <span className="library-status-line">
                            {placeName(g.location)}
                          </span>
                        </span>
                      </button>
                    ))}
                </div>
              ) : (
                <div className="empty compact">
                  <h2>
                    {games.length
                      ? t("No matching games")
                      : t("No games reported yet")}
                  </h2>
                  <p>
                    {games.length
                      ? t("Try a different title or location.")
                      : t("Orbit hasn't found any installed PKG games yet.")}
                  </p>
                  {games.length > 0 && (
                    <button onClick={reset}>
                      {t("Reset library filters")}
                    </button>
                  )}
                </div>
              )}
              <div ref={list.end} aria-hidden="true" />
              <div
                className="library-capacity"
                aria-label={t("Available storage")}
              >
                {drives.map((drive) => (
                  <span key={drive.id}>
                    <Icon name={drive.id === "internal" ? "storage" : "usb"} />
                    {placeName(drive.label)}{" "}
                    <span>
                      {t("{size} free", { size: bytes(drive.freeBytes) })}
                    </span>
                  </span>
                ))}
              </div>
        </>
      )}
      </>
      )}
      {current && (
        <Modal
          title={t("Library game details")}
          close={() => setSelected(null)}
          className="library-details"
        >
          <p className="library-eyebrow">
            {current.platform === "unknown" ? t("Platform unknown") : current.platform.toUpperCase()} · {current.titleId}
          </p>
          <h1>{current.title}</h1>
          {stale && (
            <p className="notice">
              {t(
                "Saved snapshot. This status may have changed.",
              )}
            </p>
          )}
          <GameActions game={current} model={model} />
          <dl className="library-facts">
            <div>
              <dt>{t("Format")}</dt>
              <dd>{current.format}</dd>
            </div>
            <div>
              <dt>{t("Location")}</dt>
              <dd>{placeName(current.location)}</dd>
            </div>
            <div>
              <dt>{t("Path")}</dt>
              <dd className="library-path">
                {current.path || t("Not reported")}
              </dd>
            </div>
            <div>
              <dt>{t("Size")}</dt>
              <dd>
                {current.sizeBytes !== null
                  ? bytes(current.sizeBytes)
                  : t("Unknown")}
              </dd>
            </div>
          </dl>
        </Modal>
      )}
    </section>
  );
}
