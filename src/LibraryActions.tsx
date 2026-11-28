import { useEffect, useState } from "react";
import { type LibraryGame, type Storage } from "./types";
import type { LibraryModel } from "./useLibrary";
import { t } from "./i18n";

export function LibraryFeedback({
  model,
  titleId,
}: {
  model: LibraryModel;
  titleId?: string;
}) {
  const action = model.snapshot?.action;
  if (!action || (titleId && action.titleId !== titleId)) return null;
  return (
    <p
      className={
        action.state === "error"
          ? "form-error library-feedback"
          : "notice library-feedback"
      }
      role={action.state === "error" ? "alert" : "status"}
    >
      {t(action.message)}
    </p>
  );
}

export function GameActions({ game, model }: { game: LibraryGame; model: LibraryModel }) {
  const [confirming, setConfirming] = useState(false);
  const [error, setError] = useState("");
  const [sending, setSending] = useState(false);
  useEffect(() => {
    setConfirming(false);
    setError("");
  }, [game.sourceKey]);
  async function run() {
    setSending(true);
    setError("");
    try {
      await model.run("delete", {
        titleId: game.titleId,
        sourceKey: game.sourceKey,
        confirmed: true,
      });
      setConfirming(false);
    } catch (e) {
      setError((e as Error).message);
    } finally {
      setSending(false);
    }
  }
  const disabled = model.working || model.stale || sending;
  return (
    <div className="library-game-actions">
      <LibraryFeedback model={model} titleId={game.titleId} />
      <div className="dialog-actions">
        <button disabled={disabled} onClick={() => setConfirming(true)}>
          {t("Delete game")}
        </button>
      </div>
      {confirming && (
        <section className="library-action-confirm" aria-label={t("Delete game confirmation")}>
          <h3>{t("Delete {title}?", { title: game.title })}</h3>
          <p>{t("Uninstalls this game from your PS5 and deletes it.")}</p>
          <div className="dialog-actions">
            <button className="primary" disabled={disabled} onClick={() => void run()}>
              {sending ? t("Deleting…") : t("Confirm delete")}
            </button>
            <button disabled={sending} onClick={() => setConfirming(false)}>
              {t("Back")}
            </button>
          </div>
        </section>
      )}
      {error && (
        <p className="form-error" role="alert">
          {error}
        </p>
      )}
    </div>
  );
}

// A drive's top: Orbit reports each drive by its homebrew folder.
export const driveRoot = (drive: Storage) => drive.path.replace(/\/homebrew$/, "");
