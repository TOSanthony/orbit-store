// Crossbar's Library: the games as a list with the focused game's buttons on
// its row and its details beside it, then Files (the drives and their
// folders: CrossbarFiles.tsx). Actions and confirmations are Library's own.
import { useState } from "react";
import { bytes, type LibraryGame, type Storage } from "../types";
import type { LibraryModel } from "../useLibrary";
import { placeName, t, tn } from "../i18n";
import { Artwork } from "../Artwork";
import { GameActions } from "../LibraryActions";
import { CrossbarList, type XbRow } from "./CrossbarList";
import { CrossbarFiles } from "./CrossbarFiles";
import type { FilesModel } from "../useFiles";
import type { LibrarySection } from "../Library";
import { Glyph, type GlyphName } from "./Glyph";

export function CrossbarLibrary({
  model,
  rows,
  section,
  setSection,
  ready,
  busy,
  error,
  drives,
  files,
  consoleBrowser,
}: {
  model: LibraryModel;
  rows: LibraryGame[];
  section: LibrarySection;
  setSection: (section: LibrarySection) => void;
  ready: boolean;
  busy: boolean;
  error: string;
  drives: Storage[];
  files: FilesModel;
  consoleBrowser: boolean;
}) {
  const [current, setCurrent] = useState<string | undefined>();
  const folderRow = (key: string, label: string, sub: string, glyph: GlyphName, open: () => void): XbRow => ({
    key,
    activate: open,
    render: () => (
      <>
        <span className="xb-row-icon">
          <Glyph name={glyph} size={22} />
        </span>
        <span className="xb-row-text">
          <span className="xb-row-title">{label}</span>
          <span className="xb-row-sub">{sub}</span>
        </span>
        <Glyph name="next" size={18} />
      </>
    ),
  });
  if (section === "files")
    return (
      <CrossbarFiles
        files={files}
        drives={drives}
        consoleBrowser={consoleBrowser}
        leave={() => {
          setSection("games");
          setCurrent("folder-files");
        }}
      />
    );
  if (!ready) {
    return (
      <section className="xb-page xb-library">
        <div className="xb-split">
          <div className="xb-column">
            <div className="xb-empty">
              <h2>{busy ? t("Finding your games") : t("Connect your library")}</h2>
              <p>
                {busy
                  ? t("Reading the PKG games installed on your PS5.")
                  : t("Could not read your installed games. Select Try again.")}
              </p>
              {error && <p className="warn">{error}</p>}
              {!busy && (
                <button className="xb-pill primary" disabled={Date.now() < model.refreshAt} onClick={() => void model.read(true)}>
                  {t("Try again")}
                </button>
              )}
            </div>
          </div>
        </div>
      </section>
    );
  }
  const focusedGame = rows.find((g) => `game-${g.titleId}` === current) || rows[0];
  const gameRows: XbRow[] = rows.map((g) => ({
    key: `game-${g.titleId}`,
    render: () => (
      <>
        <span className="xb-row-art">
          {g.cover ? (
            <Artwork src={g.cover} fallbackSrc={g.coverFallback || undefined} alt="" decoding="async" referrerPolicy="no-referrer" />
          ) : (
            <Glyph name="box" size={22} />
          )}
        </span>
        <span className="xb-row-text">
          <span className="xb-row-title">{g.title}</span>
          <span className="xb-row-sub">{placeName(g.location)}</span>
        </span>
      </>
    ),
    actions: <GameActions game={g} model={model} />,
  }));
  const allRows: XbRow[] = [
    ...gameRows,
    folderRow("folder-files", t("Files"), tn(drives.length, "{count} drive", "{count} drives"), "folder", () => {
      setSection("files");
      setCurrent(undefined);
    }),
  ];
  return (
    <section className="xb-page xb-library">
      <div className="xb-split">
        <div className="xb-column">
          <CrossbarList rows={allRows} current={current || (focusedGame ? `game-${focusedGame.titleId}` : undefined)} setCurrent={setCurrent} ariaLabel={t("Library")} />
        </div>
        {focusedGame && (
          <aside className="xb-aside xb-card" aria-live="polite">
            <p className="xb-card-kicker">
              {focusedGame.platform === "unknown" ? t("Platform unknown") : focusedGame.platform.toUpperCase()} · {focusedGame.titleId}
              {model.stale && <span className="xb-tag">{t("Saved snapshot")}</span>}
            </p>
            <h2>{focusedGame.title}</h2>
            <dl className="xb-facts">
              <div>
                <dt>{t("Format")}</dt>
                <dd>{focusedGame.format}</dd>
              </div>
              <div>
                <dt>{t("Location")}</dt>
                <dd>{placeName(focusedGame.location)}</dd>
              </div>
              <div>
                <dt>{t("Path")}</dt>
                <dd className="library-path">{focusedGame.path || t("Not reported")}</dd>
              </div>
              <div>
                <dt>{t("Size")}</dt>
                <dd>{focusedGame.sizeBytes !== null ? bytes(focusedGame.sizeBytes) : t("Unknown")}</dd>
              </div>
            </dl>
            {error && <p className="xb-card-error">{error}</p>}
          </aside>
        )}
      </div>
    </section>
  );
}
