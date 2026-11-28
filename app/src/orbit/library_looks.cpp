// Orbit Store TV app - Library in Crossbar: any notice first, then search,
// location, the games, Files. A game opens like a folder: Delete is its only
// row, and its details sit on the right. Confirmations are bands. Files'
// own rows are in files.cpp.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "orbit/i18n.hpp"
#include "orbit/look.hpp"
#include "orbit/screens.hpp"
#include "orbit/thread.hpp"

#include <algorithm>
#include <map>

namespace orbit
{

namespace
{

// The catalogue game with this title ID, for its cover.
// The picture of an installed game: Orbit gives the console's own icon, else the best catalogue row
// (GET /api/v1/art/local-<title id>/cover), the same way for every look and client.
const Game *art_of(const Snapshot &, std::string_view title_id)
{
    if (title_id.empty())
        return nullptr;
    static std::map<std::string, Game> locals; // node addresses stay put
    auto at = locals.find(std::string(title_id));
    if (at == locals.end())
    {
        Game local;
        local.id = "local-" + std::string(title_id);
        local.title = std::string(title_id);
        at = locals.emplace(std::string(title_id), std::move(local)).first;
    }
    return &at->second;
}

std::string game_key(const LibraryGame &game)
{
    return "g:" + game.title_id + "|" + game.source_key;
}

std::string last_refreshed(const LibrarySnapshot &library)
{
    return library.updated_at > 0.0 ? tr("Saved snapshot \xC2\xB7 Last refreshed {time}",
                                         {{"time", format_age(library.updated_at, unix_seconds())}})
                                    : std::string(tr("Saved snapshot \xC2\xB7 Not refreshed yet"));
}

} // namespace

std::vector<LibraryScreen::XbEntry> LibraryScreen::crossbar_entries() const
{
    const Snapshot &state = ctx_.store.state();
    const LibrarySnapshot &library = state.library;
    std::vector<XbEntry> out;
    if (!selected_.empty())
    {
        // A game: just delete.
        const LibraryGame *game = selected_game();
        if (game == nullptr)
            return {{'x', 0}};
        out.push_back({'X', 0});
        return out;
    }
    if (section_ == 1)
        return files_crossbar_entries();
    if (!state.have_library || !library.ready())
        return {{'L', 0}, {'S', 0}};
    if (library.stale)
        out.push_back({'s', 0});
    if (!state.library_error.empty() || !library.message.empty())
        out.push_back({'m', 0});
    out.push_back({'q', 0});
    out.push_back({'l', 0});
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
        out.push_back({'g', i});
    if (rows_.empty())
        out.push_back({library.games.empty() ? 'n' : 'e', 0});
    // Game updates, as the Library's button is in the Store look.
    out.push_back({'U', 0});
    out.push_back({'S', 0});
    return out;
}

xb::List LibraryScreen::crossbar_list() const
{
    xb::List list;
    const std::vector<XbEntry> entries = crossbar_entries();
    list.size = static_cast<int>(entries.size());
    list.fill = [this, entries](int i, xb::Row &row)
    {
        const Snapshot &state = ctx_.store.state();
        const LibrarySnapshot &library = state.library;
        const XbEntry entry = entries[static_cast<std::size_t>(i)];
        row.has_icon = true;
        if (section_ == 1 && selected_.empty())
        {
            fill_files_row(entry, row);
            return;
        }
        switch (entry.kind)
        {
        case 'L':
        {
            // Not read yet, or not answering.
            const bool busy = !state.have_library || library.busy;
            row.key = "connect";
            row.icon = icons::Icon::books;
            row.title = busy ? tr("Finding your games") : tr("Connect your library");
            row.sub = busy ? tr("Reading the PKG games installed on your PS5.")
                           : tr("Could not read your installed games. Select Try again.");
            if (!busy)
            {
                if (!state.library_error.empty())
                    row.detail = tr(std::string_view(state.library_error));
                row.hint = tr("Try again");
            }
            break;
        }
        case 's':
            row.key = "stale";
            row.icon = icons::Icon::history;
            row.title = last_refreshed(library);
            row.sub = tr("Showing the last successful result. Game status may have changed.");
            row.warn = true;
            break;
        case 'm':
            row.key = "message";
            row.icon = icons::Icon::warn;
            row.title = tr(std::string_view(!state.library_error.empty() ? state.library_error : library.message));
            row.warn = true;
            break;
        case 'q':
            row.key = "search";
            row.icon = icons::Icon::search;
            row.title = query_.empty() ? std::string(tr("Search your library")) : "\xE2\x80\x9C" + query_ + "\xE2\x80\x9D";
            if (!query_.empty())
                row.sub = trn(static_cast<long>(rows_.size()), "{count} game", "{count} games");
            break;
        case 'l':
            row.key = "location";
            row.icon = icons::Icon::drive;
            row.title = tr("Location");
            row.value = location_.empty() ? std::string(tr("All locations")) : i18n::place(location_);
            break;
        case 'g':
        {
            const LibraryGame &game = library.games[static_cast<std::size_t>(rows_[static_cast<std::size_t>(entry.index)])];
            row.key = game_key(game);
            row.game = art_of(state, game.title_id);
            row.has_icon = row.game == nullptr;
            row.mark = row.game == nullptr;
            row.title = game.title;
            if (game.platform == "ps5" || game.platform == "ps4")
                row.tag = game.platform == "ps5" ? "PS5" : "PS4";
            row.sub = i18n::place(game.location);
            break;
        }
        case 'e':
            row.key = "empty";
            row.icon = icons::Icon::search;
            row.title = tr("No matching games");
            row.sub = tr("Try a different title or location.");
            row.hint = tr("Reset library filters");
            break;
        case 'n':
            row.key = "none";
            row.icon = icons::Icon::books;
            row.title = tr("No games reported yet");
            row.sub = tr("Orbit hasn't found any installed PKG games yet.");
            break;
        case 'S':
        {
            double free = 0.0;
            for (const Drive &drive : state.drives)
                free += drive.free_bytes;
            row.key = "files";
            row.icon = icons::Icon::folder;
            row.folder = true;
            row.title = tr("Files");
            row.sub = trn(static_cast<long>(state.drives.size()), "{count} drive", "{count} drives") + " \xC2\xB7 " +
                      tr("{size} free", {{"size", format_bytes(free)}});
            break;
        }
        case 'U':
            row.key = "updates";
            row.icon = icons::Icon::update;
            row.title = state.game_update_status.checking ? tr("Checking\xE2\x80\xA6")
                        : state.game_updates > 0           ? std::string(tr("Updates")) + " (" + std::to_string(state.game_updates) + ")"
                                                           : tr("Check for updates");
            row.sub = tr("Installed games with a patch on Sony\xE2\x80\x99s servers");
            row.folder = state.game_updates > 0;
            row.off = state.game_update_status.checking;
            break;
        case 'P':
            row.key = "dlc";
            row.icon = icons::Icon::box;
            row.title = std::string(tr("DLC")) + " (" + std::to_string(state.game_dlc) + ")";
            row.sub = tr("DLC on your NAS that your installed games do not have yet");
            row.folder = true;
            break;
        case 'x':
            row.key = "gone";
            row.icon = icons::Icon::warn;
            row.title = tr("This game is no longer reported");
            row.sub = tr("Go back to see the current list.");
            row.warn = true;
            break;
        default:
        {
            // A game's only action: delete.
            const LibraryGame *game = selected_game();
            const bool blocked = library.working() || ctx_.store.library_action().busy || library.stale || game == nullptr;
            if (entry.kind == 'X')
            {
                row.key = "delete";
                row.icon = icons::Icon::trash;
                row.title = tr("Delete game");
                row.off = blocked;
                row.sub = tr("Uninstall it and remove its files from the drive.");
            }
            break;
        }
        }
    };
    return list;
}

xb::Band LibraryScreen::crossbar_band() const
{
    // A game's delete, as Store's dialogs ask it.
    xb::Band band;
    if (const LibraryGame *game = selected_game(); game != nullptr && mode_ != 0)
    {
        band.title = tr("Delete {title}?", {{"title", game->title}});
        band.body = tr("This uninstalls the game from the console and deletes it. This cannot be undone.");
        const char *confirm = ctx_.store.library_action().busy ? tr("Starting\xE2\x80\xA6") : tr("Confirm deletion");
        band.buttons = {confirm, tr("Back")};
    }
    if (!error_.empty())
        band.error = tr(std::string_view(error_));
    band.focus = xb_band_;
    return band;
}

std::vector<xb::MenuItem> LibraryScreen::crossbar_menu() const
{
    const Snapshot &state = ctx_.store.state();
    const LibrarySnapshot &library = state.library;
    std::vector<xb::MenuItem> items;
    if (xb_menu_kind_ == 0)
    {
        // Location, with how many games each holds.
        const std::vector<std::string> values = [&]
        {
            std::vector<std::string> out;
            for (const LibraryGame &game : library.games)
                if (!game.location.empty() && std::find(out.begin(), out.end(), game.location) == out.end())
                    out.push_back(game.location);
            std::sort(out.begin(), out.end());
            return out;
        }();
        items.push_back(xb::choice(tr("All locations"), location_.empty()));
        for (const std::string &value : values)
        {
            const long count = std::count_if(library.games.begin(), library.games.end(),
                                             [&](const LibraryGame &g) { return g.location == value; });
            items.push_back(xb::choice(i18n::place(value), value == location_, trn(count, "{count} game", "{count} games")));
        }
    }
    else if (const FileEntry *entry = file_entry(files_pick_))
    {
        // An entry in Files: every action, the way in first.
        for (const FileAct &act : file_actions(*entry))
        {
            xb::MenuItem item = xb::action(act.icon, act.label, act.enabled);
            item.danger = act.key == 'd';
            items.push_back(std::move(item));
        }
    }
    return items;
}

void LibraryScreen::leave_crossbar(Feedback &feedback)
{
    // Out of a game or Files, back to the row that opened it.
    std::string to;
    if (!selected_.empty())
    {
        if (const LibraryGame *game = selected_game())
            to = game_key(*game);
        selected_.clear();
        mode_ = 0;
        error_.clear();
    }
    else if (section_ == 1)
    {
        leave_files();
        to = "files";
    }
    xb_.focus_key(crossbar_list(), to);
    feedback.play(hui::audio::Cue::back);
}

void LibraryScreen::update_band(const InputFrame &input, Feedback &feedback)
{
    const LibrarySnapshot &library = ctx_.store.state().library;
    const xb::Band question = crossbar_band();
    const int count = static_cast<int>(question.buttons.size());
    int to = xb_band_;
    if (input.nav == Direction::left)
        to = xb_band_ > 0 ? xb_band_ - 1 : -1;
    else if (input.nav == Direction::right)
        to = xb_band_ + 1 < count ? xb_band_ + 1 : -1;
    if (input.nav != Direction::none)
    {
        if (to >= 0 && to < count)
        {
            xb_band_ = to;
            feedback.play(hui::audio::Cue::focus);
        }
        else
            refuse(feedback, input);
    }
    const bool back = input.is_pressed(Action::back) || (input.is_pressed(Action::confirm) && xb_band_ == count - 1);
    if (back)
    {
        mode_ = 0;
        error_.clear();
        feedback.play(hui::audio::Cue::modal_close);
    }
    else if (input.is_pressed(Action::confirm))
    {
        const LibraryGame *game = selected_game();
        const bool blocked = library.working() || ctx_.store.library_action().busy;
        if (game == nullptr || blocked || library.stale)
            refuse(feedback, input);
        else
            run_library("delete", true, game, {}, 0, feedback);
    }
}

Intent LibraryScreen::update_crossbar(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    Intent intent;
    const Snapshot &state = ctx_.store.state();
    const LibrarySnapshot &library = state.library;
    // Rows that come and go above the focus in Files (Paste here, the operation)
    // leave it on its row, whether they change between frames or with this input.
    const std::string place = files_drive_ + ":" + files_path_;
    std::string before;
    if (section_ == 1)
    {
        const xb::List now = crossbar_list();
        if (!xb_key_.empty() && now.size > 0 && xb_.focused_key(now) != xb_key_)
            xb_.focus_key(now, xb_key_);
        before = xb_.focused_key(crossbar_list());
    }
    const xb::List list = crossbar_list();
    xb_.clamp(list);
    xb::Row row;
    if (list.size > 0)
        list.fill(xb_.index, row);
    const bool band = !selected_.empty() && mode_ != 0;
    if (focused && keyboard_open_)
        update_keyboard(input, feedback);
    else if (focused && band)
        update_band(input, feedback);
    else if (focused && section_ == 1 && selected_.empty() && update_files_crossbar(input, feedback, row))
    {
        // Files used it.
    }
    else if (focused && xb_menu_.open)
    {
        const int chosen = xb_menu_.update(input, crossbar_menu(), feedback);
        if (chosen >= 0 && xb_menu_kind_ == 0)
        {
            std::vector<std::string> values;
            for (const LibraryGame &game : library.games)
                if (!game.location.empty() && std::find(values.begin(), values.end(), game.location) == values.end())
                    values.push_back(game.location);
            std::sort(values.begin(), values.end());
            location_ = chosen > 0 && chosen <= static_cast<int>(values.size()) ? values[static_cast<std::size_t>(chosen - 1)]
                                                                                 : std::string();
            refilter();
        }
    }
    else if (focused)
    {
        if (input.nav == Direction::up || input.nav == Direction::down)
            xb_.move(list, input, feedback);
        else if (input.is_pressed(Action::back) && (!selected_.empty() || section_ == 1))
            leave_crossbar(feedback);
        else if (input.is_pressed(Action::west) && selected_.empty() && section_ == 0 && state.have_library && library.ready())
        {
            keyboard_open_ = true;
            keyboard_.enter();
            keyboard_.set_length(static_cast<int>(query_.size()));
            feedback.play(hui::audio::Cue::modal_open);
        }
        else if (input.is_pressed(Action::confirm) && list.size > 0)
        {
            const std::string &key = row.key;
            const LibraryGame *game = selected_game();
            if (row.off)
                refuse(feedback, input);
            else if (key == "connect")
            {
                if (!state.have_library || library.busy)
                    refuse(feedback, input);
                else
                {
                    ctx_.store.refresh_library();
                    feedback.play(hui::audio::Cue::select);
                }
            }
            else if (key == "search")
            {
                keyboard_open_ = true;
                keyboard_.enter();
                keyboard_.set_length(static_cast<int>(query_.size()));
                feedback.play(hui::audio::Cue::modal_open);
            }
            else if (key == "location")
            {
                xb_menu_kind_ = 0;
                int at = 0;
                const std::vector<xb::MenuItem> items = crossbar_menu();
                for (int i = 0; i < static_cast<int>(items.size()); ++i)
                    if (items[static_cast<std::size_t>(i)].checked)
                        at = i;
                xb_menu_.show(at);
                feedback.play(hui::audio::Cue::modal_open);
            }
            else if (key.rfind("g:", 0) == 0)
            {
                const std::size_t bar = key.find('|');
                show_game(key.substr(2, bar - 2), key.substr(bar + 1));
                xb_.index = 0;
                xb_.snap();
                feedback.play(hui::audio::Cue::open);
            }
            else if (key == "empty")
            {
                query_.clear();
                location_.clear();
                format_.clear();
                refilter();
                feedback.play(hui::audio::Cue::toggle);
            }
            else if (key == "updates")
            {
                if (state.game_updates > 0)
                {
                    intent.kind = Intent::Kind::open_updates;
                    intent.tab = 1;
                    feedback.play(hui::audio::Cue::open);
                }
                else if (!state.game_update_status.checking && !ctx_.store.setting_result().busy)
                {
                    ctx_.store.check_game_updates();
                    intent.toast = tr("Checking\xE2\x80\xA6");
                    feedback.play(hui::audio::Cue::select);
                }
                else
                    refuse(feedback, input);
            }
            else if (key == "dlc")
            {
                intent.kind = Intent::Kind::open_updates;
                intent.tab = 2;
                feedback.play(hui::audio::Cue::open);
            }
            else if (key == "files")
            {
                section_ = 1;
                ctx_.store.want_files(true);
                open_folder({}, {});
                feedback.play(hui::audio::Cue::open);
            }
            else if (key == "delete" && game != nullptr)
            {
                mode_ = 4;
                xb_band_ = 1; // on "Back": a deletion is never one press from the row
                feedback.play(hui::audio::Cue::modal_open);
            }
            else
                refuse(feedback, input);
        }
    }
    keyboard_.set_bounds(xb::keyboard_keys());
    keyboard_.set_active(keyboard_open_);
    keyboard_.update(dt);
    keyboard_in_.target = keyboard_open_ ? 1.0f : 0.0f;
    keyboard_in_.update(dt, 14.0f);
    xb_band_in_.target = !keyboard_open_ && ((!selected_.empty() && mode_ != 0) || file_dialog_ != 0 || activity_open()) ? 1.0f : 0.0f;
    xb_band_in_.update(dt, 16.0f);
    xb_.animate(dt);
    xb_menu_.animate(dt);
    if (section_ == 1 && selected_.empty() && input.nav == Direction::none && !before.empty() &&
        place == files_drive_ + ":" + files_path_)
    {
        const xb::List after = crossbar_list();
        if (xb_.focused_key(after) != before)
            xb_.focus_key(after, before);
    }
    xb_key_ = section_ == 1 ? xb_.focused_key(crossbar_list()) : std::string();
    return intent;
}

void LibraryScreen::draw_crossbar(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const Snapshot &state = ctx_.store.state();
    const LibrarySnapshot &library = state.library;
    const ui::Type &type = ctx_.type;
    // The bar: a game or Files takes Library's place.
    std::vector<xb::BarItem> bar = xb::sections(ctx_, false);
    int current = section::library;
    const LibraryGame *game = selected_game();
    if (!selected_.empty() || section_ == 1)
    {
        xb::BarItem here;
        if (!selected_.empty())
        {
            here.game = game != nullptr ? art_of(state, game->title_id) : nullptr;
            here.icon = icons::Icon::box;
            here.label = game != nullptr ? game->title : std::string();
        }
        else
        {
            here.icon = icons::Icon::folder;
            here.label = files_drive_.empty() ? std::string(tr("Files")) : files_title();
        }
        bar = {bar[section::library], here};
        current = 1;
    }
    xb::draw_bar(ctx_, list, bar, current);
    const xb::List rows = crossbar_list();
    xb_.draw(ctx_, list, rows);
    xb::Row row;
    if (rows.size > 0)
        rows.fill(std::clamp(xb_.index, 0, rows.size - 1), row);
    const float hide = std::max({xb_menu_.in.value, keyboard_in_.value});
    list.push_opacity(1.0f - hide);
    if (!selected_.empty() && game != nullptr)
    {
        // The game's facts, as Store's details list them.
        std::vector<std::pair<std::string, std::string>> facts = {
            {tr("Format"), game->format},
            {tr("Location"), i18n::place(game->location)},
            {tr("Size"), game->size >= 0.0 ? format_bytes(game->size) : std::string(tr("Unknown"))}};
        const std::string kicker = (game->platform == "ps5"   ? std::string("PS5")
                                    : game->platform == "ps4" ? std::string("PS4")
                                                              : std::string(tr("Platform unknown"))) +
                                   " \xC2\xB7 " + game->title_id;
        std::vector<std::string> notes;
        if (library.has_action && library.action.title_id == game->title_id && !library.action.message.empty())
            notes.push_back(std::string(tr(std::string_view(library.action.message))));
        if (library.stale)
            notes.push_back(tr("Saved snapshot. This status may have changed."));
        if (!error_.empty() && mode_ == 0)
            notes.push_back(std::string(tr(std::string_view(error_))));
        xb::draw_panel(list, 400.0f, 0.0f, 0.0f, [&](hui::gfx::DrawList &out, float x, float y, float w)
        {
            y = xb::draw_label(ctx_, out, x, y, kicker);
            y = xb::draw_facts(ctx_, out, x, y + 18.0f, w, facts, 2);
            ui::text(out, type.regular, tr("Path"), x, y + 22.0f + 14.4f + 5.9f, 18.0f, ui::Color::rgb(0xffffff, 0.62f));
            y += 22.0f + 28.8f + 4.0f;
            const std::string path = game->path.empty() ? std::string(tr("Not reported")) : game->path;
            y = ui::paragraph(out, type.regular, path, x, y + 14.4f + 5.9f, 18.0f, w, 26.0f, ui::Color::rgb(0xffffff), 3) - 20.3f + 26.0f;
            for (const std::string &note : notes)
                y = ui::paragraph(out, type.regular, note, x, y + 16.0f + 12.0f + 5.3f, 17.0f, w, 24.0f, ui::Color::rgb(0xffd27a), 3) -
                    17.3f + 24.0f + 4.0f;
            return y;
        });
    }
    else if (section_ == 1)
        draw_files_crossbar(frame, row);
    else if (library.ready())
    {
        // The snapshot: when it was read, the drives' space.
        std::vector<std::pair<std::string, std::string>> drives;
        for (const Drive &drive : state.drives)
            drives.emplace_back(i18n::place(drive.label), tr("{size} free", {{"size", format_bytes(drive.free_bytes)}}));
        xb::draw_panel(list, 430.0f, 0.0f, 0.0f, [&](hui::gfx::DrawList &out, float x, float y, float w)
        {
            y = xb::draw_label(ctx_, out, x, y, last_refreshed(library));
            y += 22.0f;
            for (const auto &[label, value] : drives)
            {
                ui::text_fit(out, type.regular, label, x, y + 12.8f + 5.3f, 16.0f, w, ui::Color::rgb(0xffffff, 0.62f));
                ui::text_fit(out, type.regular, value, x, y + 29.6f + 15.2f + 6.3f, 19.0f, w, ui::Color::rgb(0xffffff));
                y += 60.0f + 14.0f;
            }
            return y - 14.0f;
        });
    }
    list.pop_opacity();
    if (xb_menu_.in.value > 0.01f)
    {
        std::string title = tr("Location");
        if (xb_menu_kind_ == 3)
            title = files_pick_;
        xb::draw_menu(ctx_, frame.overlay, title, crossbar_menu(), xb_menu_);
    }
    xb::draw_band(ctx_, frame.overlay, file_dialog_ != 0 || activity_open() ? files_band() : crossbar_band(), xb_band_in_.value);
    if (keyboard_for_ == 2)
        xb::draw_keyboard(ctx_, frame, keyboard_,
                          file_dialog_ == 1   ? tr("Rename {name}", {{"name", file_dialog_entry_}})
                          : file_dialog_ == 2 ? std::string(tr("New folder"))
                                              : std::string(tr("Password")),
                          file_text_, file_dialog_ == 4, keyboard_in_.value);
    else if (keyboard_for_ == 1)
        xb::draw_keyboard(ctx_, frame, keyboard_, tr("Search this folder"), files_query_, false, keyboard_in_.value);
    else
        xb::draw_keyboard(ctx_, frame, keyboard_, tr("Search your library"), query_, false, keyboard_in_.value);
}

std::vector<hui::ui::Hint> LibraryScreen::crossbar_hints() const
{
    if (keyboard_open_)
        return {{hui::ui::Button::square, tr("Delete")},
                {hui::ui::Button::triangle, tr("Space")},
                {hui::ui::Button::circle, tr("Close")}};
    if ((!selected_.empty() && mode_ != 0) || file_dialog_ != 0 || activity_open())
        return {{hui::ui::Button::cross, tr("Select")}, {hui::ui::Button::circle, tr("Back")}};
    if (xb_menu_.open)
        return {{hui::ui::Button::cross, tr("Choose")}, {hui::ui::Button::circle, tr("Close")}};
    const xb::List rows = crossbar_list();
    xb::Row row;
    if (rows.size > 0)
        rows.fill(std::clamp(xb_.index, 0, rows.size - 1), row);
    if (section_ == 1 && selected_.empty())
    {
        // Files: Cross opens, Options lists every action, Square searches the folder.
        std::vector<hui::ui::Hint> hints = {{hui::ui::Button::cross, tr("Open")}};
        if (row.key.rfind("e:", 0) == 0)
            hints.push_back({hui::ui::Button::options, tr("Actions")});
        if (!files_drive_.empty())
            hints.push_back({hui::ui::Button::square, tr("Search this folder")});
        hints.push_back({hui::ui::Button::triangle, tr("Refresh")});
        hints.push_back({hui::ui::Button::circle, tr("Back")});
        return hints;
    }
    if (!selected_.empty() || section_ == 1)
        return {{hui::ui::Button::cross, tr("Select")}, {hui::ui::Button::circle, tr("Back")}};
    std::vector<hui::ui::Hint> hints;
    if (row.key == "connect")
    {
        if (!row.hint.empty())
            hints.push_back({hui::ui::Button::cross, tr("Try again")});
    }
    else if (row.key == "empty")
        hints.push_back({hui::ui::Button::cross, tr("Reset library filters")});
    else if (row.key == "location")
        hints.push_back({hui::ui::Button::cross, tr("Change")});
    else if (row.key != "none" && row.key != "message" && row.key != "stale")
        hints.push_back({hui::ui::Button::cross, tr("Open")});
    hints.push_back({hui::ui::Button::l1, tr("Categories"), hui::ui::Button::r1});
    return hints;
}

// Cinema shows Store's Library in its palette (ui::color::use_cinema), so L1 and
// R1 switch the app's tabs as they do in Store.
bool LibraryScreen::page(int step)
{
    (void)step;
    return false;
}

// ---------------------------------------------------------------- Panorama

const LibraryGame *LibraryScreen::panorama_game() const
{
    // The game chosen last in the games group, else the first one shown.
    const LibrarySnapshot &library = ctx_.store.state().library;
    for (const LibraryGame &g : library.games)
        if (game_key(g) == pn_game_)
            return &g;
    return rows_.empty() ? nullptr : &library.games[static_cast<std::size_t>(rows_.front())];
}

std::vector<std::pair<char, std::string>> LibraryScreen::panorama_actions(const LibraryGame &) const
{
    // A game's own group: Delete, then Details.
    std::vector<std::pair<char, std::string>> out;
    out.emplace_back('X', tr("Delete game"));
    out.emplace_back('D', tr("Details"));
    return out;
}

pano::Page LibraryScreen::panorama_page() const
{
    pano::Page page;
    const Snapshot &state = ctx_.store.state();
    const LibrarySnapshot &library = state.library;
    if (!state.have_library || !library.ready() || rows_.empty())
        return page;
    const bool blocked = library.working() || ctx_.store.library_action().busy || library.stale;

    // The games, then Search your library.
    pano::Group games;
    games.title = !query_.empty()    ? "\xE2\x80\x9C" + query_ + "\xE2\x80\x9D"
                  : !location_.empty() ? pano::lower(i18n::place(location_))
                                       : pano::lower(tr("All games"));
    games.count = i18n::count(static_cast<long>(rows_.size()));
    games.pattern = pano::Pattern::lead;
    games.size = static_cast<int>(rows_.size()) + 1;
    games.fill = [this](int i, pano::Tile &tile)
    {
        const Snapshot &now = ctx_.store.state();
        if (i >= static_cast<int>(rows_.size()))
        {
            tile.key = "search";
            tile.has_icon = true;
            tile.icon = icons::Icon::search;
            tile.label = tr("Search your library");
            return;
        }
        const LibraryGame &g = now.library.games[static_cast<std::size_t>(rows_[static_cast<std::size_t>(i)])];
        tile.key = game_key(g);
        tile.game = art_of(now, g.title_id);
        tile.name_on_focus = tile.game != nullptr;
        tile.label = g.title;
        tile.sub = i18n::place(g.location);
        if (tile.game == nullptr)
        {
            // An item without catalogue art: a warm tile with its box.
            tile.has_bg = true;
            tile.bg = ui::Color::rgb(0x3a3326);
            tile.has_icon = true;
            tile.icon = icons::Icon::box;
        }
        if (i == 0)
            tile.label_size = 30.0f;
    };
    page.groups.push_back(std::move(games));

    // The selected game's own group.
    const LibraryGame *game = panorama_game();
    if (game != nullptr)
    {
        const std::vector<std::pair<char, std::string>> actions = panorama_actions(*game);
        pano::Group g;
        g.title = pano::lower(game->title);
        g.pattern = pano::Pattern::custom;
        g.places = {{0, 0, 2, 1}, {0, 1, 1, 1}, {1, 1, 1, 1}};
        int shown = static_cast<int>(actions.size());
        if (pn_details_)
            shown = static_cast<int>(std::count_if(actions.begin(), actions.end(), [](const auto &a) { return a.first != 'D'; }));
        g.size = std::max(1, std::min(shown, 2));
        const std::string status = (game->platform == "ps5" ? std::string("PS5") : game->platform == "ps4" ? std::string("PS4") : std::string(tr("Platform unknown"))) +
                                   " \xC2\xB7 " + game->title_id;
        const std::string line = i18n::place(game->location);
        const bool stale = library.stale;
        g.fill = [actions, status, line, blocked, stale](int i, pano::Tile &tile)
        {
            if (i >= static_cast<int>(actions.size()))
                return;
            const char kind = actions[static_cast<std::size_t>(i)].first;
            tile.key = std::string("act:") + kind;
            tile.has_icon = true;
            tile.label = actions[static_cast<std::size_t>(i)].second;
            tile.icon = kind == 'X' ? icons::Icon::trash : icons::Icon::info;
            if (i == 0)
            {
                tile.sub = stale ? std::string(tr("Showing the last successful result. Game status may have changed."))
                           : kind == 'D' ? status
                                         : line;
                tile.has_bg = !stale;
                tile.bg = look::accent_color();
            }
            tile.off = kind == 'X' && blocked;
        };
        page.groups.push_back(std::move(g));
    }

    if (pn_details_ && game != nullptr)
    {
        // The game's facts and its path.
        const LibraryGame copy = *game;
        pano::Group details;
        details.title = pano::lower(tr("Library game details"));
        details.cols = 4;
        details.below_rows = pano::kRows;
        details.below = [this, copy](hui::gfx::DrawList &list, float x, float top, float width)
        {
            const LibraryGame &gg = copy;
            const std::vector<std::pair<std::string, std::string>> status = {
                {tr("Format"), gg.format}};
            const std::vector<std::pair<std::string, std::string>> where = {
                {tr("Location"), i18n::place(gg.location)},
                {tr("Size"), gg.size >= 0.0 ? format_bytes(gg.size) : std::string(tr("Unknown"))}};
            float y = top - 10.0f;
            y += pano::draw_caps(ctx_, &list, x, y, tr("Status"));
            y += pano::draw_pairs(ctx_, &list, x, y - 16.0f, width, status, 4) - 16.0f + 26.0f;
            y += pano::draw_caps(ctx_, &list, x, y, tr("Where it lives"));
            y += pano::draw_pairs(ctx_, &list, x, y - 16.0f, width, where, 4) - 16.0f + 20.0f;
            y += pano::draw_text(ctx_, &list, x, y, width, tr("Path"), 15.0f, pano::kFaint);
            pano::draw_text(ctx_, &list, x, y + 4.0f, width, gg.path.empty() ? std::string(tr("Not reported")) : gg.path, 20.0f,
                            pano::kInk, pano::Face::medium, 1.6f, 2);
        };
        page.groups.push_back(std::move(details));
    }

    // Files' drives (Cross opens one), then the games' scan and sizes.
    files_drive_groups(page, true);
    return page;
}

void LibraryScreen::panorama_run(char action, const LibraryGame *game, Feedback &feedback, const InputFrame &input)
{
    // What a tile (or the app bar) does, as the other interfaces do it.
    const Snapshot &state = ctx_.store.state();
    const LibrarySnapshot &library = state.library;
    const bool blocked = library.working() || ctx_.store.library_action().busy || library.stale;
    switch (action)
    {
    case 'X':
        if (game == nullptr || blocked)
            refuse(feedback, input);
        else
        {
            show_game(game->title_id, game->source_key);
            mode_ = 4;
            xb_band_ = 1;
            feedback.play(hui::audio::Cue::modal_open);
        }
        break;
    case 'D':
        // The statuses open beside the game's own actions, the first one focused.
        pn_details_ = true;
        pano_.focus = {1, 0};
        feedback.play(hui::audio::Cue::open);
        break;
    case 'S':
        pn_picker_ = 0;
        feedback.play(hui::audio::Cue::modal_open);
        break;
    case 'o':
        // A drive's tile: Files, in that drive.
        if (files_pick_.empty())
            refuse(feedback, input);
        else
        {
            section_ = 1;
            ctx_.store.want_files(true);
            open_folder(files_pick_, {});
            feedback.play(hui::audio::Cue::open);
        }
        break;
    case 'a':
        show_activity(feedback);
        break;
    default:
        refuse(feedback, input);
        break;
    }
}

pano::AppBar LibraryScreen::panorama_bar(const pano::Page &page) const
{
    // Everything for the focused place: a game's actions, a drive's; then search.
    const Snapshot &state = ctx_.store.state();
    const std::string key = pano_.focused_key(page);
    pano::AppBar bar;
    const auto add = [&](char kind, std::string title, bool off = false, std::string sub = {})
    {
        pano::Item item;
        item.title = std::move(title);
        item.sub = std::move(sub);
        item.off = off;
        item.tag = kind;
        bar.items.push_back(std::move(item));
    };
    if (key.rfind("drive:", 0) == 0)
    {
        bar.head = tr("Files");
        add('o', tr("Open drive"));
    }
    else if (const LibraryGame *g = panorama_game())
    {
        bar.head = g->title;
        for (const auto &a : panorama_actions(*g))
            add(a.first, a.second);
    }
    add('U', state.game_updates > 0 ? std::string(tr("Updates")) + " (" + std::to_string(state.game_updates) + ")"
                                    : std::string(tr("Check for updates")),
        state.game_update_status.checking);
    add('S', tr("Search your library"), false, query_.empty() ? std::string() : "\xE2\x80\x9C" + query_ + "\xE2\x80\x9D");
    bar.focus = pn_bar_focus_;
    return bar;
}

Intent LibraryScreen::update_panorama(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    Intent intent;
    const Snapshot &state = ctx_.store.state();
    const LibrarySnapshot &library = state.library;
    pano::keyboard_look(keyboard_.style);
    keyboard_.set_azerty(ctx_.azerty);
    keyboard_.set_bounds(pano::keyboard_keys());
    // The page shows Files' drives too: keep them coming while it's here.
    ctx_.store.want_files(true);
    const bool band = !selected_.empty() && mode_ != 0;
    if (!band && !selected_.empty())
        selected_.clear();
    pano::Page page = panorama_page();
    pano_.clamp(page);
    const std::string key = pano_.focused_key(page);
    const LibraryGame *game = panorama_game();
    if (focused && keyboard_open_)
        update_keyboard(input, feedback);
    else if (focused && band)
    {
        InputFrame step = input;
        if (input.nav != Direction::none)
        {
            const int to = input.nav == Direction::left ? xb_band_ - 1 : input.nav == Direction::right ? xb_band_ + 1 : -1;
            if (to >= 0 && to < 2)
            {
                xb_band_ = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
            step.nav = Direction::none;
        }
        update_band(step, feedback);
    }
    else if (focused && (file_dialog_ != 0 || activity_open()))
        update_files_band(input, feedback);
    else if (focused && section_ == 1)
        update_files_panorama(input, feedback);
    else if (focused && pn_picker_ >= 0)
    {
        // Search your library: the field, then every location.
        std::vector<std::string> values;
        for (const LibraryGame &g : library.games)
            if (!g.location.empty() && std::find(values.begin(), values.end(), g.location) == values.end())
                values.push_back(g.location);
        std::sort(values.begin(), values.end());
        const int count = 2 + static_cast<int>(values.size());
        if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int to = pn_picker_ + (input.nav == Direction::down ? 1 : -1);
            if (to >= 0 && to < count)
            {
                pn_picker_ = to;
                feedback.play(hui::audio::Cue::focus);
            }
            else
                refuse(feedback, input);
        }
        else if (input.is_pressed(Action::back))
        {
            pn_picker_ = -1;
            feedback.play(hui::audio::Cue::modal_close);
        }
        else if (input.is_pressed(Action::confirm))
        {
            if (pn_picker_ == 0)
            {
                keyboard_open_ = true;
                keyboard_.enter();
                keyboard_.set_length(static_cast<int>(query_.size()));
                feedback.play(hui::audio::Cue::modal_open);
            }
            else
            {
                location_ = pn_picker_ > 1 ? values[static_cast<std::size_t>(pn_picker_ - 2)] : std::string();
                refilter();
                pano_.focus = {};
                pn_picker_ = -1;
                feedback.play(hui::audio::Cue::select);
            }
        }
    }
    else if (focused && pn_bar_open_)
    {
        pano::AppBar bar = panorama_bar(page);
        const int chosen = pano::update_appbar(bar, input, feedback);
        pn_bar_focus_ = bar.focus;
        if (chosen != -1)
            pn_bar_open_ = false;
        if (chosen >= 0)
        {
            const char kind = static_cast<char>(bar.items[static_cast<std::size_t>(chosen)].tag);
            if (kind == 'U' && state.game_updates > 0)
            {
                intent.kind = Intent::Kind::open_updates;
                intent.tab = 1;
                feedback.play(hui::audio::Cue::open);
            }
            else if (kind == 'U')
            {
                if (!state.game_update_status.checking && !ctx_.store.setting_result().busy)
                {
                    ctx_.store.check_game_updates();
                    intent.toast = tr("Checking\xE2\x80\xA6");
                }
                else
                    refuse(feedback, input);
            }
            else if (kind == 'P')
            {
                intent.kind = Intent::Kind::open_updates;
                intent.tab = 2;
                feedback.play(hui::audio::Cue::open);
            }
            else
                panorama_run(kind, game, feedback, input);
        }
    }
    else if (focused)
    {
        if (!state.have_library || !library.ready() || rows_.empty())
        {
            // Not answering: Cross tries again; nothing matches: Cross resets the
            // filters. Files, beside it (or alone), opens the drives.
            const bool only_files = !state.have_library || library.busy || (library.ready() && library.games.empty());
            if (input.nav == Direction::left || input.nav == Direction::right)
            {
                const int to = input.nav == Direction::right ? 1 : 0;
                if (to != pn_empty_ && !only_files)
                {
                    pn_empty_ = to;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                    refuse(feedback, input);
            }
            else if (input.is_pressed(Action::confirm) && (pn_empty_ == 1 || only_files))
            {
                section_ = 1;
                open_folder({}, {});
                feedback.play(hui::audio::Cue::open);
            }
            else if (input.is_pressed(Action::confirm))
            {
                if (state.have_library && library.ready() && !library.games.empty())
                {
                    query_.clear();
                    location_.clear();
                    format_.clear();
                    refilter();
                    feedback.play(hui::audio::Cue::toggle);
                }
                else if (library.busy || (state.have_library && library.ready()))
                    refuse(feedback, input);
                else
                {
                    ctx_.store.refresh_library();
                    feedback.play(hui::audio::Cue::select);
                }
            }
        }
        else if (input.nav != Direction::none)
        {
            pano_.move(page, input, feedback);
        }
        else if (input.is_pressed(Action::back) && pn_details_)
        {
            pn_details_ = false;
            feedback.play(hui::audio::Cue::back);
        }
        else if (input.is_pressed(Action::west))
            panorama_run('S', game, feedback, input);
        else if (input.is_pressed(Action::menu))
        {
            pn_bar_open_ = true;
            pn_bar_focus_ = 0;
            feedback.play(hui::audio::Cue::modal_open);
        }
        else if (input.is_pressed(Action::confirm))
        {
            if (key.rfind("drive:", 0) == 0)
                panorama_run('o', game, feedback, input);
            else if (key == "activity")
                panorama_run('a', game, feedback, input);
            else if (key.rfind("g:", 0) == 0)
            {
                // A game: Cross does its first action (delete, else Details).
                const std::vector<std::pair<char, std::string>> actions = game != nullptr ? panorama_actions(*game)
                                                                                          : std::vector<std::pair<char, std::string>>{};
                if (!actions.empty())
                    panorama_run(actions.front().first, game, feedback, input);
            }
            else if (key.rfind("act:", 0) == 0)
                panorama_run(key[4], game, feedback, input);
            else if (key == "search")
                panorama_run('S', game, feedback, input);
            else
                refuse(feedback, input);
        }
    }
    if (section_ == 1)
    {
        // Files keeps its own page.
        page = files_panorama_page();
        pano_.show_group(-1);
        pano_.animate(page, dt);
    }
    else
    {
        // The selected game follows the focus in the games group; details close
        // when the focus leaves the game's own group. A focused drive is the one Options opens.
        page = panorama_page();
        const std::string now_key = pano_.focused_key(page);
        if (now_key.rfind("g:", 0) == 0 && now_key != pn_game_)
        {
            pn_game_ = now_key;
            pn_details_ = false;
        }
        else if (pn_details_ && now_key.rfind("act:", 0) != 0 && !band && !pn_bar_open_)
            pn_details_ = false;
        if (now_key.rfind("drive:", 0) == 0)
            files_pick_ = now_key.substr(6);
        page = panorama_page();
        if (!now_key.empty() && pano_.focused_key(page) != now_key)
            pano_.focus_key(page, now_key);
        pano_.show_group(pn_details_ ? 2 : -1);
        pano_.animate(page, dt);
    }
    keyboard_.set_active(keyboard_open_);
    keyboard_.update(dt);
    keyboard_in_.target = keyboard_open_ ? 1.0f : 0.0f;
    keyboard_in_.update(dt, 14.0f);
    xb_band_in_.target = !keyboard_open_ && ((!selected_.empty() && mode_ != 0) || file_dialog_ != 0 || activity_open()) ? 1.0f : 0.0f;
    xb_band_in_.update(dt, 16.0f);
    pn_picker_in_.target = pn_picker_ >= 0 ? 1.0f : 0.0f;
    pn_picker_in_.update(dt, look::prefs().reduced_motion ? 40.0f : 16.0f);
    pn_bar_in_.target = pn_bar_open_ ? 1.0f : 0.0f;
    pn_bar_in_.update(dt, look::prefs().reduced_motion ? 40.0f : 16.0f);
    return intent;
}

void LibraryScreen::draw_panorama(Frame &frame) const
{
    hui::gfx::DrawList &list = frame.scene;
    const Snapshot &state = ctx_.store.state();
    const LibrarySnapshot &library = state.library;
    if (keyboard_open_ && keyboard_for_ == 2)
    {
        pano::draw_keyboard(ctx_, frame, keyboard_,
                            file_dialog_ == 1   ? tr("Rename {name}", {{"name", file_dialog_entry_}})
                            : file_dialog_ == 2 ? std::string(tr("New folder"))
                                                : std::string(tr("This archive needs a password")),
                            file_text_, file_dialog_ == 4 ? tr("Password") : tr("Name"), file_dialog_ == 4);
        return;
    }
    if (keyboard_open_)
    {
        if (keyboard_for_ == 1)
            pano::draw_keyboard(ctx_, frame, keyboard_, tr("Search this folder"), files_query_, tr("type a name"), false);
        else
            pano::draw_keyboard(ctx_, frame, keyboard_, tr("Search your library"), query_, tr("type a name"), false);
        return;
    }
    const pano::Page page = panorama_page();
    // Files keeps its own empty-state button: Try again (or Reset) then Files.
    const auto with_files = [&](std::vector<pano::Button> buttons)
    {
        for (std::size_t i = 0; i < buttons.size(); ++i)
            buttons[i].focus = pn_empty_ == 0 && i == 0;
        pano::Button files = pano::button(tr("Files"), icons::Icon::folder);
        files.focus = pn_empty_ == 1 || buttons.empty();
        buttons.push_back(files);
        return buttons;
    };
    if (section_ == 0)
        pano::draw_header(ctx_, list, pano::lower(tr("Library")), pano_.scroll() * 0.35f);
    if (section_ == 1)
        draw_files_panorama(frame);
    else if (!state.have_library || !library.ready())
    {
        const bool busy = !state.have_library || library.busy;
        if (busy)
            pano::draw_empty(ctx_, list, tr("Library"), tr("Finding your games"),
                             tr("Reading the PKG games installed on your PS5."), with_files({}), true);
        else
            pano::draw_empty(ctx_, list, tr("Library isn\xE2\x80\x99t answering"), tr("Connect your library"),
                             std::string(tr("Could not read your installed games. Select Try again.")),
                             with_files({pano::button(tr("Try again"), icons::Icon::refresh, true)}));
    }
    else if (rows_.empty())
    {
        if (library.games.empty())
            pano::draw_empty(ctx_, list, tr("Library"), tr("No games reported yet"),
                             tr("Orbit hasn't found any installed PKG games yet."), with_files({}));
        else
            pano::draw_empty(ctx_, list, query_.empty() ? std::string(tr("Library")) : "\xE2\x80\x9C" + query_ + "\xE2\x80\x9D",
                             tr("No matching games"), tr("Try a different title or location."),
                             with_files({pano::button(tr("Reset library filters"), icons::Icon::refresh, true)}));
    }
    else
    {
        // Under the title: the selected game's location, or the snapshot's age when it's old.
        const LibraryGame *game = panorama_game();
        std::string line;
        if (library.stale)
            line = last_refreshed(library) + " \xC2\xB7 " + tr("Saved snapshot. This status may have changed.");
        else if (game != nullptr)
            line = i18n::place(game->location);
        if (!line.empty())
            ui::text_fit(list, ctx_.type.regular, line, pano::kLeft, pano::baseline(256.0f, 22.0f), 22.0f, 1720.0f,
                         library.stale ? pano::kAmber : pano::kDim);
        pano_.draw(ctx_, list, page, pn_picker_ < 0 && !pn_bar_open_);
        std::vector<std::string> notes;
        if (!state.library_error.empty())
            notes.push_back(std::string(tr(std::string_view(state.library_error))));
        if (!library.message.empty())
            notes.push_back(std::string(tr(std::string_view(library.message))));
        if (!error_.empty() && mode_ == 0)
            notes.push_back(std::string(tr(std::string_view(error_))));
        if (!notes.empty())
            ui::text_fit(list, ctx_.type.regular, notes.front(), pano::kLeft, 1080.0f - 30.0f - 15.0f + 19.0f * 0.364f, 19.0f, 900.0f, pano::kAmber);
    }
    hui::gfx::DrawList &over = frame.overlay;
    if (pn_picker_in_.value > 0.01f)
    {
        // Search and Location as one list.
        pano::Picker picker;
        picker.head = tr("Search your library");
        picker.field = true;
        picker.field_value = query_;
        picker.field_placeholder = tr("Search your library");
        picker.field_focus = pn_picker_ == 0;
        picker.note_above = tr("Location");
        picker.size = 40.0f;
        std::vector<std::string> values;
        for (const LibraryGame &g : library.games)
            if (!g.location.empty() && std::find(values.begin(), values.end(), g.location) == values.end())
                values.push_back(g.location);
        std::sort(values.begin(), values.end());
        pano::Item all;
        all.title = tr("All locations");
        all.chosen = location_.empty();
        picker.items.push_back(all);
        for (const std::string &v : values)
        {
            pano::Item item;
            item.title = i18n::place(v);
            item.sub = trn(std::count_if(library.games.begin(), library.games.end(), [&](const LibraryGame &g) { return g.location == v; }),
                           "{count} game", "{count} games");
            item.chosen = v == location_;
            picker.items.push_back(std::move(item));
        }
        picker.focus = pn_picker_ - 1;
        pano::draw_picker(ctx_, over, picker, pn_picker_in_.value);
    }
    if (pn_bar_in_.value > 0.01f && section_ == 0)
        pano::draw_appbar(ctx_, over, panorama_bar(page), pn_bar_in_.value);
    if (xb_band_in_.value > 0.01f && (file_dialog_ != 0 || activity_open()))
    {
        // Files' question, or the operation with its progress as a tile.
        const xb::Band question = files_band();
        pano::Band band;
        band.kicker = question.kicker;
        band.title = question.title;
        band.body = question.body + (question.note.empty() ? std::string() : "\n" + question.note);
        band.error = question.error;
        band.busy = question.busy;
        int tiles = 0;
        const Snapshot &now = ctx_.store.state();
        if (activity_open() && file_dialog_ == 0 && !now.file_operation.ended() && now.file_operation.state != "password")
        {
            // Running: the amounts and speed on a tile with its bar; the body says where.
            const FileOperation &o = now.file_operation;
            pano::Tile tile;
            tile.has_icon = true;
            tile.icon = icons::Icon::clock;
            tile.number = i18n::whole_percent(o.total > 0.0 ? static_cast<float>(100.0 * o.processed / o.total) : 0.0f);
            tile.label = format_bytes(o.processed) + " / " + format_bytes(o.total);
            if (o.state == "running" && o.speed > 0.0)
                tile.sub = format_bytes(o.speed) + "/s";
            tile.bar = o.total > 0.0 ? static_cast<float>(std::clamp(o.processed / o.total, 0.0, 1.0)) : 0.0f;
            band.tiles.push_back(std::move(tile));
            band.body = question.note;
            tiles = 1;
        }
        for (const std::string &b : question.buttons)
            band.buttons.push_back(pano::button(b));
        band.focus = tiles + question.focus;
        pano::draw_band(ctx_, over, band, xb_band_in_.value);
    }
    else if (xb_band_in_.value > 0.01f)
    {
        // A question: Store's words in a message band.
        const xb::Band question = crossbar_band();
        pano::Band band;
        band.kicker = question.kicker;
        band.title = question.title;
        band.body = question.body + (question.note.empty() ? std::string() : " " + question.note);
        band.error = question.error;
        band.busy = question.busy;
        for (const std::string &b : question.buttons)
            band.buttons.push_back(pano::button(b));
        band.focus = xb_band_;
        pano::draw_band(ctx_, over, band, xb_band_in_.value);
    }
}

std::vector<hui::ui::Hint> LibraryScreen::panorama_hints() const
{
    const Snapshot &state = ctx_.store.state();
    const LibrarySnapshot &library = state.library;
    if (keyboard_open_)
        return {{hui::ui::Button::square, tr("Delete")}, {hui::ui::Button::triangle, tr("Space")}, {hui::ui::Button::circle, tr("Close")}};
    if (!selected_.empty() && mode_ != 0)
        return {};
    if (section_ == 1)
        return files_panorama_hints();
    if (file_dialog_ != 0 || activity_open())
        return {};
    if (pn_picker_ >= 0 || pn_bar_open_)
        return {{hui::ui::Button::cross, tr("Choose")}, {hui::ui::Button::circle, tr("Close")}};
    if (!state.have_library || !library.ready() || rows_.empty())
    {
        // Nothing to show: Cross presses the focused button (Files beside the first).
        const bool only_files = !state.have_library || library.busy || (library.ready() && library.games.empty());
        std::vector<hui::ui::Hint> hints;
        if (pn_empty_ == 1 || only_files)
            hints.push_back({hui::ui::Button::cross, tr("Files")});
        else if (!only_files)
            hints.push_back({hui::ui::Button::cross, library.ready() ? tr("Reset library filters") : tr("Try again")});
        hints.push_back({hui::ui::Button::l1, tr("Sections"), hui::ui::Button::r1});
        return hints;
    }
    std::vector<hui::ui::Hint> hints{{hui::ui::Button::cross, tr("Select")}, {hui::ui::Button::options, tr("Actions")}};
    if (pn_details_)
        hints.push_back({hui::ui::Button::circle, tr("Back")});
    else
        hints.push_back({hui::ui::Button::l1, tr("Sections"), hui::ui::Button::r1});
    return hints;
}

} // namespace orbit
