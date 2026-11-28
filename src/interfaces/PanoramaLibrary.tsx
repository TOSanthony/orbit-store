// Panorama's Library: the games on one sideways page, then the chosen game's
// own group (its actions as tiles and its details). The Files tab holds the
// drives, their games and folders (PanoramaFiles.tsx). Actions and
// confirmations are Library's own.
import { useRef } from "react";
import { bytes, type LibraryGame, type Storage } from "../types";
import type { LibraryModel } from "../useLibrary";
import { formatDate, formatNumber, placeName, t } from "../i18n";
import { Select } from "../Select";
import { GameActions, LibraryFeedback } from "../LibraryActions";
import { Glyph } from "./Glyph";
import { PnGroup, PnTile } from "./PanoramaParts";
import { PanoramaFiles } from "./PanoramaFiles";
import type { FilesModel } from "../useFiles";
import type { LibrarySection } from "../Library";

export function PanoramaLibrary({
  model,
  games,
  rows,
  section,
  setSection,
  query,
  setQuery,
  location,
  setLocation,
  selected,
  setSelected,
  ready,
  busy,
  stale,
  error,
  lookup,
  dismissLookup,
  drives: orbitDrives,
  files,
  consoleBrowser,
}: {
  model: LibraryModel;
  games: LibraryGame[];
  rows: LibraryGame[];
  section: LibrarySection;
  setSection: (section: LibrarySection) => void;
  query: string;
  setQuery: (value: string) => void;
  location: string;
  setLocation: (value: string) => void;
  selected: string | null;
  setSelected: (titleId: string | null) => void;
  ready: boolean;
  busy: boolean;
  stale: boolean;
  error: string;
  lookup: { title: string } | null;
  dismissLookup: () => void;
  drives: Storage[];
  files: FilesModel;
  consoleBrowser: boolean;
}) {
  const search = useRef<HTMLInputElement>(null);
  const tabs = (
    <div className="collection-tabs" role="group" aria-label={t("Library views")}>
      <button aria-pressed={section === "games"} onClick={() => setSection("games")}>
        {t("Library")}
      </button>
      <button aria-pressed={section === "files"} onClick={() => setSection("files")}>
        {t("Files")}
      </button>
    </div>
  );
  if (section === "files")
    return (
      <PanoramaFiles files={files} drives={orbitDrives} consoleBrowser={consoleBrowser} tabs={tabs} />
    );
  const lookupNotice = lookup && (
    <div className="pn-notice" role="status">
      <strong>{t("Looking for {title}", { title: lookup.title })}</strong>
      <p>
        {t(
          "The completed file is not in the current Library inventory. Check that your game finished installing, then select Try again.",
        )}
      </p>
      <div className="pn-notice-actions">
        <button onClick={dismissLookup}>{t("Dismiss")}</button>
      </div>
    </div>
  );
  if (!ready) {
    return (
      <section className="pn-library">
        {lookupNotice}
        <div className="pn-hero-empty">
          <span className="pn-kicker">{busy ? t("Reading your library") : t("Library isn't answering")}</span>
          <h2>{busy ? t("Finding your games") : t("Connect your library")}</h2>
          <p>
            {busy
              ? t("Reading the PKG games installed on your PS5.")
              : t("Could not read your installed games. Select Try again.")}
          </p>
          {error && <p className="warn">{error}</p>}
          {!busy && (
            <button className="primary" disabled={Date.now() < model.refreshAt} onClick={() => void model.read(true)}>
              {t("Try again")}
            </button>
          )}
        </div>
      </section>
    );
  }
  const current = rows.find((g) => g.titleId === selected) || rows[0];
  const updated = stale && model.snapshot?.updatedAt
    ? t("Saved snapshot · Last refreshed {time}", {
        time: formatDate(new Date(model.snapshot.updatedAt * 1000), { month: "short", day: "numeric", hour: "2-digit", minute: "2-digit" }),
      })
    : "";
  return (
    <section className="pn-library">
      <div className="pn-browse-bar pn-library-bar">
        {tabs}
        <div className="page-heading">
          <label className="search-field">
            <Glyph name="search" size={18} />
            <input
              ref={search}
              aria-label={t("Search library")}
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              placeholder={t("Search your library")}
            />
          </label>
        </div>
        <div className="browse-selects">
          <Select
            inlineLabel
            label={t("Location")}
            value={location}
            onChange={setLocation}
            options={[
              { value: "", label: t("All locations") },
              ...[...new Set(games.map((g) => g.location))].sort().map((value) => ({ value, label: placeName(value) })),
            ]}
          />
        </div>
        {updated && <span className="pn-snapshot">{updated}</span>}
      </div>
      {lookupNotice}
      <div className="pn-library-status">
        <LibraryFeedback model={model} />
        {error && <p className="warn">{error}</p>}
      </div>
      <div className="pn-page" data-scroll="x">
        <PnGroup title={t("Library")} count={formatNumber(rows.length)} className="pn-feature">
          {rows.length ? (
            rows.map((g, i) => (
              <PnTile
                key={g.titleId}
                size={i === 0 ? "large" : "small"}
                art={g.cover || undefined}
                fallback={g.coverFallback || undefined}
                glyph={g.cover ? undefined : "box"}
                title={g.title}
                sub={placeName(g.location)}
                label={t("View library details for {title}", { title: g.title })}
                className="pn-game-tile"
                current={current?.titleId === g.titleId}
                onClick={() => setSelected(g.titleId)}
                onFocus={() => setSelected(g.titleId)}
              />
            ))
          ) : (
            <div className="pn-empty-card wide">
              <strong>{t("No games found")}</strong>
              <small>{t("Try another title, title ID or filter.")}</small>
            </div>
          )}
          <PnTile tone="dark" glyph="search" title={t("Search your library")} onClick={() => search.current?.focus()} />
        </PnGroup>
        {current && (
          <PnGroup title={current.title} className="pn-game-group">
            <GameActions game={current} model={model} />
            <div className="pn-tile large dark pn-details">
              <span className="pn-kicker">{t("Library game details")}</span>
              <dl>
                <div>
                  <dt>{current.platform === "unknown" ? t("Platform unknown") : current.platform.toUpperCase()}</dt>
                  <dd>{current.titleId}</dd>
                </div>
                <div>
                  <dt>{t("Format")}</dt>
                  <dd>{current.format}</dd>
                </div>
                <div>
                  <dt>{t("Path")}</dt>
                  <dd className="library-path">{current.path || t("Not reported")}</dd>
                </div>
                <div>
                  <dt>{t("Size")}</dt>
                  <dd>{current.sizeBytes !== null ? bytes(current.sizeBytes) : t("Unknown")}</dd>
                </div>
              </dl>
            </div>
          </PnGroup>
        )}
      </div>
    </section>
  );
}
