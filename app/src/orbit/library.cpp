// Orbit Store TV app - Library: the games on the console and its drives.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The browser storefront's Library (src/Library.tsx, src/LibraryActions.tsx,
// docs/library.md) for a controller. Orbit finds installed PKGs itself; this
// screen shows what it reports, never infers games from downloads, and sends
// only one explicit action, delete, with the same confirmation as the browser.

#include "orbit/screens.hpp"
#include "orbit/i18n.hpp"
#include "orbit/look.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace orbit
{

namespace
{

constexpr int kColumns = 6;
constexpr float kTile = 268.333f;
constexpr float kColumnStep = (1920.0f - 2.0f * ui::kGutter - kTile) / (kColumns - 1);
constexpr float kCardStep = 346.0f;
constexpr float kKeyboardTop = 560.0f;
constexpr const char *kViews[] = {/* i18n */ "All games"};
constexpr int kViewCount = 1;
constexpr const char *kSections[] = {/* i18n */ "Games", /* i18n */ "Files"};
constexpr float kPanelWidth = 1000.0f;

void library_icon(hui::gfx::DrawList &list, float cx, float cy, bool scan, ui::Color ink)
{
    if (scan)
    {
        ui::icon_search(list, cx, cy, 20.0f, ink);
        for (float x : {-13.0f, 13.0f})
            for (float y : {-13.0f, 13.0f})
            {
                list.line(cx + x, cy + y, cx + x * 0.5f, cy + y, 1.5f, ink);
                list.line(cx + x, cy + y, cx + x, cy + y * 0.5f, 1.5f, ink);
            }
        return;
    }
    for (int i = 0; i < 3; ++i)
    {
        const float y = cy - 9.0f + static_cast<float>(i) * 7.0f;
        list.bordered_rect({cx - 10.0f, y, 20.0f, 6.0f}, 3.0f, ui::Color{0, 0, 0, 0}, 1.5f, ink);
    }
}

void header_action(hui::gfx::DrawList &list, const ui::Type &type, const ui::Rect &r,
                   std::string_view text, float focus, bool scan, bool enabled, bool folder = false)
{
    const ui::Color ink = enabled ? ui::state_ink(focus) : ui::color::text.with_alpha(0.4f);
    if (enabled)
        ui::state_fill(list, r, r.h * 0.5f, focus);
    else
    {
        ui::focus_ring(list, r, r.h * 0.5f, focus);
        list.bordered_rect(r, r.h * 0.5f, ui::Color::rgb(0xffffff, 0.04f), 1.0f, ui::Color::rgb(0xffffff, 0.08f));
    }
    const float width = type.medium.measure(text, 20.0f) + 40.0f;
    if (folder)
        icons::draw(list, icons::Icon::folder, r.cx() - width * 0.5f + 12.0f, r.cy(), 24.0f, ink, 1.8f);
    else
        library_icon(list, r.cx() - width * 0.5f + 12.0f, r.cy(), scan, ink);
    ui::text(list, type.medium, text, r.cx() - width * 0.5f + 40.0f, r.cy() + 7.0f, 20.0f, ink);
}

// The same pill as the other header actions, with a download arrow: looks for game updates.
void updates_action(hui::gfx::DrawList &list, const ui::Type &type, const ui::Rect &r, std::string_view text,
                    float focus, bool enabled)
{
    const ui::Color ink = enabled ? ui::state_ink(focus) : ui::color::text.with_alpha(0.4f);
    // Disabled (while it checks) it looks like the other disabled buttons: dim fill, dim text, never the white fill.
    if (enabled)
        ui::state_fill(list, r, r.h * 0.5f, focus);
    else
    {
        ui::focus_ring(list, r, r.h * 0.5f, focus);
        list.bordered_rect(r, r.h * 0.5f, ui::Color::rgb(0xffffff, 0.04f), 1.0f, ui::Color::rgb(0xffffff, 0.08f));
    }
    const float width = type.medium.measure(text, 20.0f) + 40.0f;
    ui::icon_download(list, r.cx() - width * 0.5f + 12.0f, r.cy(), 22.0f, ink);
    ui::text(list, type.medium, text, r.cx() - width * 0.5f + 40.0f, r.cy() + 7.0f, 20.0f, ink);
}

// "Check for updates", "Checking…", or the number of updates waiting; the same for DLC.
std::string updates_label(const Snapshot &state)
{
    if (state.game_update_status.checking)
        return tr("Checking\xE2\x80\xA6");
    if (state.game_updates > 0)
        return std::string(tr("Updates")) + " (" + std::to_string(state.game_updates) + ")";
    return tr("Check for updates");
}
std::string dlc_label(const Snapshot &state)
{
    return std::string(tr("DLC")) + " (" + std::to_string(state.game_dlc) + ")";
}

bool in_view(const LibraryGame &, int)
{
    return true;
}

bool folded_contains(std::string_view text, std::string_view query)
{
    if (query.empty())
        return true;
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    for (std::size_t i = 0; i + query.size() <= text.size(); ++i)
    {
        std::size_t j = 0;
        while (j < query.size() && lower(text[i + j]) == lower(query[j]))
            ++j;
        if (j == query.size())
            return true;
    }
    return false;
}

void pop_character(std::string &text)
{
    while (!text.empty())
    {
        const unsigned char c = static_cast<unsigned char>(text.back());
        text.pop_back();
        if ((c & 0xC0) != 0x80)
            break;
    }
}

// How long ago the Library was read.
std::string checked_time(double unix)
{
    return format_age(unix, unix_seconds());
}

// What draw_cover needs to ask Orbit for a library game's picture: its "local-" art ID.
Game local_cover(const LibraryGame &game)
{
    Game local;
    local.id = "local-" + game.title_id;
    local.title = game.title;
    return local;
}

} // namespace

LibraryScreen::LibraryScreen(Context &context) : Screen(context)
{
    xb::keyboard_look(keyboard_.style, false);
    keyboard_.set_azerty(ctx_.azerty);
    keyboard_.style.bindings = hui::ui::KeyboardBindings::standard();
    keyboard_.style.max_length = 40;
    keyboard_.style.done_label = tr("Done");
    keyboard_.set_bounds({ui::kGutter + 220.0f, kKeyboardTop + 40.0f, 1280.0f, 400.0f});
}

void LibraryScreen::focus()
{
    refilter();
    ctx_.store.want_files(section_ == 1);
}

void LibraryScreen::blur()
{
    ctx_.store.want_files(false);
}

void LibraryScreen::show_game(const std::string &title_id, const std::string &source_key)
{
    if (section_ == 1)
        leave_files();
    select_game(title_id, source_key);
}

// A game's details, over Games or Files.
void LibraryScreen::select_game(const std::string &title_id, const std::string &source_key)
{
    selected_ = title_id;
    selected_key_ = source_key;
    mode_ = 0;
    panel_kind_ = Kind::action;
    panel_index_ = 0;
    error_.clear();
    action_serial_ = ctx_.store.library_action().serial;
    panel_in_.snap(0.0f);
    xb_.index = 0;
    xb_.snap();
}

void LibraryScreen::refilter()
{
    const Snapshot &state = ctx_.store.state();
    serial_ = state.serial;
    rows_.clear();
    const std::vector<LibraryGame> &games =
        state.have_library ? state.library.games : std::vector<LibraryGame>{};
    for (int i = 0; i < static_cast<int>(games.size()); ++i)
    {
        const LibraryGame &game = games[static_cast<std::size_t>(i)];
        if (!in_view(game, view_))
            continue;
        if (!location_.empty() && game.location != location_)
            continue;
        if (!format_.empty() && game.format != format_)
            continue;
        if (!folded_contains(game.title, query_) && !folded_contains(game.title_id, query_) &&
            !folded_contains(game.path, query_))
            continue;
        rows_.push_back(i);
    }
    std::stable_sort(rows_.begin(), rows_.end(),
                     [&](int a, int b)
                     {
                         return games[static_cast<std::size_t>(a)].title <
                                games[static_cast<std::size_t>(b)].title;
                     });
}

const LibraryGame *LibraryScreen::selected_game() const
{
    if (selected_.empty())
        return nullptr;
    const LibrarySnapshot &library = ctx_.store.state().library;
    if (const LibraryGame *game = library.game(selected_, selected_key_))
        return game;
    for (const LibraryGame &game : library.games)
    {
        if (game.title_id == selected_)
            return &game;
    }
    return nullptr;
}

// Location and Format: every value the inventory reports, sorted. The picker
// shows locations translated, so a choice maps back through this list.
std::vector<std::string> LibraryScreen::filter_values() const
{
    std::vector<std::string> values;
    for (const LibraryGame &game : ctx_.store.state().library.games)
    {
        const std::string &value = picking_ == Kind::location ? game.location : game.format;
        if (!value.empty() && !contains(values, value))
            values.push_back(value);
    }
    std::sort(values.begin(), values.end());
    return values;
}

std::vector<std::string> LibraryScreen::picker_options(int *selected) const
{
    std::vector<std::string> options;
    *selected = 0;
    const std::vector<std::string> values = filter_values();
    options.push_back(picking_ == Kind::location ? tr("All locations") : tr("All formats"));
    const std::string &current = picking_ == Kind::location ? location_ : format_;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        options.push_back(picking_ == Kind::location ? i18n::place(values[i]) : values[i]);
        if (values[i] == current)
            *selected = static_cast<int>(i) + 1;
    }
    return options;
}

// ---- layout: the page's focusable controls, top to bottom ----

std::vector<LibraryScreen::Control> LibraryScreen::page_controls() const
{
    const Snapshot &state = ctx_.store.state();
    const ui::Type &type = ctx_.type;
    const LibrarySnapshot &library = state.library;
    std::vector<Control> out;
    int row = 0;
    // Header actions, then one compact row of status tabs, search and location.
    float right = 1920.0f - ui::kGutter;
    if (section_ == 0)
    {
        // As wide as its text, which changes to "Checking…" while it looks.
        const float w = ui::button_width(type, updates_label(state), 20.0f, ui::ButtonKind::secondary) + 40.0f;
        out.push_back({Kind::updates, 0, row, {right - w, 112.0f, w, 66.0f}});
        right -= w + 16.0f;
    }
    if (section_ == 0 && (!state.have_library || !library.ready()))
    {
        // The library isn't answering.
        const float w = ui::button_width(type, tr("Try again"), 18.0f, ui::ButtonKind::secondary);
        out.push_back({Kind::refresh, 0, row, {right - w, 112.0f, w, 66.0f}});
        right -= w + 16.0f;
    }
    // Games and Files: Files doesn't depend on the library read, so it's always here.
    out.push_back({Kind::section, 1 - section_, row, {right - 204.0f, 112.0f, 204.0f, 66.0f}});
    std::reverse(out.begin(), out.end());
    ++row;
    if (section_ == 1)
    {
        const std::vector<Control> files =
            files_controls(216.0f + (false ? 70.0f : 0.0f));
        out.insert(out.end(), files.begin(), files.end());
        return out;
    }
    if (!state.have_library || !library.ready())
        return out;
    float y = 216.0f + (library.message.empty() && state.library_error.empty() ? 0.0f : 96.0f);
    if (library.stale || false)
        y += 36.0f;
    if (false)
        y += 70.0f;
    for (int v = 0; v < kViewCount; ++v)
        out.push_back({Kind::view,
                       v,
                       row,
                       {ui::kGutter + static_cast<float>(v) * 185.0f, y, 185.0f, 58.0f}});
    out.push_back({Kind::search, 0, row, {930.0f, y, 580.0f, 58.0f}});
    out.push_back({Kind::location, 0, row, {1530.0f, y, 290.0f, 58.0f}});
    ++row;
    y += 78.0f;
    if (rows_.empty() && !library.games.empty())
    {
        const float rw =
            ui::button_width(type, tr("Reset library filters"), 18.0f, ui::ButtonKind::secondary);
        out.push_back({Kind::reset, 0, row, {960.0f - rw * 0.5f, y + 140.0f, rw, 44.0f}});
        return out;
    }
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
    {
        const int r = i / kColumns;
        out.push_back({Kind::card,
                       i,
                       row + r,
                       {ui::kGutter + static_cast<float>(i % kColumns) * kColumnStep,
                        y + static_cast<float>(r) * kCardStep, kTile, kTile}});
    }
    return out;
}

std::vector<LibraryScreen::Control> LibraryScreen::panel_controls() const
{
    // The details panel: actions, then (when confirming) the destination,
    // then Confirm and Back.
    std::vector<Control> out;
    const LibraryGame *game = selected_game();
    if (game == nullptr)
        return out;
    const ui::Type &type = ctx_.type;
    const float left = 960.0f - kPanelWidth * 0.5f + 56.0f;
    const float y = 400.0f;
    (void)y;
    if (mode_ == 0)
    {
        // Under the facts table, centred between its last line and the note at the bottom.
        const float w =
            ui::button_width(type, tr("Delete game"), 18.0f, ui::ButtonKind::secondary, ui::Glyph::trash);
        out.push_back({Kind::action, 3, 1, {960.0f - w * 0.5f, 821.0f, w, 48.0f}});
        return out;
    }
    // In the confirmation box: just the buttons.
    const float cy = y + 150.0f;
    const char *confirm = tr("Confirm deletion");
    const float cw = ui::button_width(type, confirm, 18.0f);
    out.push_back({Kind::confirm, 0, 1, {left, cy, cw, 48.0f}});
    out.push_back({Kind::back,
                   0,
                   1,
                   {left + cw + 12.0f, cy,
                    ui::button_width(type, tr("Back"), 18.0f, ui::ButtonKind::secondary), 48.0f}});
    return out;
}

float LibraryScreen::content_height() const
{
    const std::vector<Control> controls = page_controls();
    float bottom = 0.0f;
    for (const Control &c : controls)
        bottom = std::max(bottom, c.rect.y + c.rect.h + (c.kind == Kind::card ? 150.0f : 20.0f));
    return bottom;
}

// ---- input ----

void LibraryScreen::run_library(const char *action, bool confirmed, const LibraryGame *game, const std::string &,
                                int, Feedback &feedback)
{
    api::Client::LibraryRequest request;
    request.action = action;
    if (game != nullptr)
    {
        request.title_id = game->title_id;
        request.source_key = game->source_key;
    }
    request.confirmed = confirmed;
    error_.clear();
    ctx_.store.run_library_action(std::move(request));
    feedback.play(hui::audio::Cue::select);
}

void LibraryScreen::update_keyboard(const InputFrame &input, Feedback &feedback)
{
    // Library's search, the folder's search, or a name or password for Files.
    std::string &text = keyboard_for_ == 1 ? files_query_ : keyboard_for_ == 2 ? file_text_ : query_;
    const hui::ui::Event event = keyboard_.handle(input, feedback);
    bool changed = false;
    for (int i = 0; i < keyboard_.erased(); ++i)
    {
        pop_character(text);
        changed = true;
    }
    if (!keyboard_.typed().empty())
    {
        text += keyboard_.typed();
        changed = true;
    }
    if (changed && keyboard_for_ == 0)
        refilter();
    if (keyboard_for_ == 2 && event == hui::ui::Event::activated)
        submit_file_dialog(feedback, input);
    else if (keyboard_for_ == 2 && event == hui::ui::Event::cancelled)
        close_file_dialog(feedback);
    else if (event == hui::ui::Event::activated || event == hui::ui::Event::cancelled)
    {
        keyboard_open_ = false;
        keyboard_for_ = 0;
        feedback.play(hui::audio::Cue::modal_close);
    }
}

Intent LibraryScreen::update(const InputFrame &input, float dt, Feedback &feedback, bool focused)
{
    Intent intent;
    const Snapshot &state = ctx_.store.state();
    if (serial_ != state.serial)
        refilter();
    const LibrarySnapshot &library = state.library;
    if (ctx_.store.library_action().serial != action_serial_ && !ctx_.store.library_action().busy)
    {
        action_serial_ = ctx_.store.library_action().serial;
        error_ = ctx_.store.library_action().error;
        if (error_.empty())
        {
            // An accepted action closes its confirmation; progress follows in the snapshot.
            mode_ = 0;
            panel_kind_ = Kind::action;
        }
    }
    const auto run = [&](const char *action, bool confirmed, const LibraryGame *game,
                         const std::string &destination, int job)
    { run_library(action, confirmed, game, destination, job, feedback); };
    update_files();
    xb::keyboard_look(keyboard_.style, look::is(look::Interface::crossbar));
    keyboard_.set_azerty(ctx_.azerty);
    if (look::is(look::Interface::crossbar))
        return update_crossbar(input, dt, feedback, focused);
    if (look::is(look::Interface::panorama))
        return update_panorama(input, dt, feedback, focused);

    if (focused && keyboard_open_)
        update_keyboard(input, feedback);
    else if (focused && picker_.open)
    {
        int selected = 0;
        const std::vector<std::string> options = picker_options(&selected);
        const int chosen = picker_.update(input, static_cast<int>(options.size()), feedback);
        if (chosen >= 0)
        {
            const std::vector<std::string> values = filter_values();
            (picking_ == Kind::location ? location_ : format_) =
                chosen > 0 && chosen <= static_cast<int>(values.size())
                    ? values[static_cast<std::size_t>(chosen - 1)]
                    : std::string();
            refilter();
        }
    }
    else if (focused && files_modal())
        update_files_panel(input, feedback);
    else if (focused && !selected_.empty())
    {
        const LibraryGame *game = selected_game();
        std::vector<Control> controls = panel_controls();
        if (input.is_pressed(Action::back))
        {
            if (mode_ != 0)
                mode_ = 0;
            else
                selected_.clear();
            panel_kind_ = Kind::action;
            panel_index_ = 0;
            error_.clear();
            feedback.play(hui::audio::Cue::modal_close);
        }
        else if (!controls.empty())
        {
            int at = 0;
            for (int i = 0; i < static_cast<int>(controls.size()); ++i)
            {
                if (controls[static_cast<std::size_t>(i)].kind == panel_kind_ &&
                    controls[static_cast<std::size_t>(i)].index == panel_index_)
                    at = i;
            }
            int next = at;
            if (input.nav == Direction::left || input.nav == Direction::right)
            {
                next = at + (input.nav == Direction::right ? 1 : -1);
                if (next < 0 || next >= static_cast<int>(controls.size()) ||
                    controls[static_cast<std::size_t>(next)].row !=
                        controls[static_cast<std::size_t>(at)].row)
                    next = -1;
            }
            else if (input.nav == Direction::up || input.nav == Direction::down)
            {
                const int row = controls[static_cast<std::size_t>(at)].row +
                                (input.nav == Direction::down ? 1 : -1);
                next = -1;
                for (int i = 0; i < static_cast<int>(controls.size()); ++i)
                {
                    if (controls[static_cast<std::size_t>(i)].row == row)
                    {
                        next = i;
                        break;
                    }
                }
            }
            if (input.nav != Direction::none)
            {
                if (next >= 0)
                {
                    at = next;
                    feedback.play(hui::audio::Cue::focus);
                }
                else
                {
                    refuse(feedback, input);
                }
            }
            panel_kind_ = controls[static_cast<std::size_t>(at)].kind;
            panel_index_ = controls[static_cast<std::size_t>(at)].index;
            if (input.is_pressed(Action::confirm) && game != nullptr)
            {
                const bool blocked = library.working() || ctx_.store.library_action().busy ||
                                     library.stale;
                switch (panel_kind_)
                {
                case Kind::action:
                    if (blocked)
                    {
                        refuse(feedback, input);
                    }
                    else
                    {
                        mode_ = 4;
                        panel_kind_ = Kind::confirm;
                        panel_index_ = 0;
                        feedback.play(hui::audio::Cue::modal_open);
                    }
                    break;
                case Kind::confirm:
                    if (blocked)
                        refuse(feedback, input);
                    else
                        run("delete", true, game, {}, 0);
                    break;
                case Kind::back:
                    mode_ = 0;
                    panel_kind_ = Kind::action;
                    panel_index_ = 0;
                    feedback.play(hui::audio::Cue::back);
                    break;
                default:
                    break;
                }
            }
        }
        else if (input.is_pressed(Action::confirm))
        {
            refuse(feedback, input);
        }
    }
    else if (focused && section_ == 1 && input.is_pressed(Action::back))
    {
        if (!files_drive_.empty()) files_up();
        else leave_files();
        feedback.play(hui::audio::Cue::back);
    }
    else if (focused)
    {
        std::vector<Control> controls = page_controls();
        int at = -1;
        for (int i = 0; i < static_cast<int>(controls.size()); ++i)
        {
            if (controls[static_cast<std::size_t>(i)].kind == focus_kind_ &&
                controls[static_cast<std::size_t>(i)].index == focus_index_)
                at = i;
        }
        // Gone (a folder read again, a drive removed): the nearest of its kind, else the first.
        for (int i = static_cast<int>(controls.size()) - 1; at < 0 && i >= 0; --i)
        {
            if (controls[static_cast<std::size_t>(i)].kind == focus_kind_ &&
                controls[static_cast<std::size_t>(i)].index < focus_index_)
                at = i;
        }
        if (at < 0)
            at = 0;
        const Control current = controls[static_cast<std::size_t>(at)];
        int next = -2;
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            const int step = input.nav == Direction::right ? 1 : -1;
            next = at + step;
            if (next < 0 || next >= static_cast<int>(controls.size()) ||
                controls[static_cast<std::size_t>(next)].row != current.row)
                next = -1;
        }
        else if (input.nav == Direction::up || input.nav == Direction::down)
        {
            // The nearest control, by centre, on the neighbouring row.
            const int row = current.row + (input.nav == Direction::down ? 1 : -1);
            next = -1;
            float best = 1e9f;
            for (int i = 0; i < static_cast<int>(controls.size()); ++i)
            {
                const Control &c = controls[static_cast<std::size_t>(i)];
                if (c.row != row)
                    continue;
                const float d = std::fabs(c.rect.cx() - current.rect.cx());
                if (d < best)
                {
                    best = d;
                    next = i;
                }
            }
            if (next < 0 && input.nav == Direction::up && current.row == 0)
            {
                intent.kind = Intent::Kind::top_bar;
                return intent;
            }
        }
        if (next >= 0)
        {
            at = next;
            feedback.play(hui::audio::Cue::focus, 1.0f, 0.0f, 0.8f);
        }
        else if (next == -1)
        {
            refuse(feedback, input);
        }
        focus_kind_ = controls[static_cast<std::size_t>(at)].kind;
        focus_index_ = controls[static_cast<std::size_t>(at)].index;
        if (input.is_pressed(Action::confirm) && section_ == 1 && focus_kind_ != Kind::section)
            update_files_page(input, feedback, focus_kind_, focus_index_);
        else if (input.is_pressed(Action::confirm))
        {
            switch (focus_kind_)
            {
            case Kind::refresh:
                if (!state.have_library || library.busy)
                    refuse(feedback, input);
                else
                {
                    ctx_.store.refresh_library();
                    feedback.play(hui::audio::Cue::select);
                }
                break;
            case Kind::dlc:
                intent.kind = Intent::Kind::open_updates;
                intent.tab = 2;
                feedback.play(hui::audio::Cue::open);
                break;
            case Kind::updates:
                if (ctx_.store.state().game_updates > 0)
                {
                    intent.kind = Intent::Kind::open_updates;
                    intent.tab = 1;
                    feedback.play(hui::audio::Cue::open);
                }
                else if (!ctx_.store.state().game_update_status.checking && !ctx_.store.setting_result().busy)
                {
                    ctx_.store.check_game_updates();
                    intent.toast = tr("Checking\xE2\x80\xA6");
                    feedback.play(hui::audio::Cue::select);
                }
                else
                    refuse(feedback, input);
                break;
            case Kind::section:
                if (focus_index_ == 1)
                {
                    section_ = 1;
                    ctx_.store.want_files(true);
                    open_folder({}, {});
                }
                else
                    leave_files();
                feedback.play(hui::audio::Cue::tab);
                break;
            case Kind::view:
                view_ = focus_index_;
                refilter();
                feedback.play(hui::audio::Cue::toggle);
                break;
            case Kind::search:
                keyboard_open_ = true;
                keyboard_.enter();
                keyboard_.set_length(static_cast<int>(query_.size()));
                feedback.play(hui::audio::Cue::modal_open);
                break;
            case Kind::location:
            case Kind::format:
            {
                int selected = 0;
                picking_ = focus_kind_;
                picker_options(&selected);
                picker_.show(selected);
                feedback.play(hui::audio::Cue::modal_open);
                break;
            }
            case Kind::reset:
                view_ = 0;
                query_.clear();
                location_.clear();
                format_.clear();
                refilter();
                feedback.play(hui::audio::Cue::toggle);
                break;
            case Kind::card:
                if (focus_index_ < static_cast<int>(rows_.size()))
                {
                    const LibraryGame &game = library.games[static_cast<std::size_t>(
                        rows_[static_cast<std::size_t>(focus_index_)])];
                    show_game(game.title_id, game.source_key);
                    feedback.play(hui::audio::Cue::open);
                }
                break;
            default:
                break;
            }
        }
    }

    // Animation and scrolling.
    keyboard_.set_azerty(ctx_.azerty);
    keyboard_.style.space_label = tr("Space");
    keyboard_.style.done_label = tr("Done");
    keyboard_.set_active(keyboard_open_);
    keyboard_.update(dt);
    keyboard_in_.target = keyboard_open_ ? 1.0f : 0.0f;
    keyboard_in_.update(dt, 14.0f);
    picker_.animate(dt);
    panel_in_.target = selected_.empty() ? 0.0f : 1.0f;
    panel_in_.update(dt, 16.0f);
    const std::vector<Control> controls = page_controls();
    focus_amount_.resize(controls.size(), 0.0f);
    float target = scroll_.target;
    for (std::size_t i = 0; i < controls.size(); ++i)
    {
        const bool on = focused && selected_.empty() && !keyboard_open_ &&
                        !picker_.open && !files_modal() && controls[i].kind == focus_kind_ &&
                        controls[i].index == focus_index_;
        focus_amount_[i] += ((on ? 1.0f : 0.0f) - focus_amount_[i]) * std::min(1.0f, dt * 16.0f);
        if (on)
        {
            const float bottom = controls[i].rect.y + controls[i].rect.h +
                                 (controls[i].kind == Kind::card ? 72.0f : 30.0f);
            if (bottom - target > 1000.0f)
                target = bottom - 1000.0f;
            if (controls[i].rect.y - target < 150.0f)
                target = controls[i].rect.y - 150.0f;
            if (controls[i].row <= 1)
                target = 0.0f;
        }
    }
    scroll_.target = std::max(0.0f, target);
    scroll_.update(dt, 10.0f);
    return intent;
}

// ---- drawing ----

void LibraryScreen::draw(Frame &frame, bool focused) const
{
    (void)focused;
    if (look::is(look::Interface::crossbar))
    {
        draw_crossbar(frame);
        return;
    }
    if (look::is(look::Interface::panorama))
    {
        draw_panorama(frame);
        return;
    }
    hui::gfx::DrawList &list = frame.scene;
    const Snapshot &state = ctx_.store.state();
    const ui::Type &type = ctx_.type;
    const LibrarySnapshot &library = state.library;
    const bool ready = state.have_library && library.ready();
    const std::vector<Control> controls = page_controls();
    const auto amount = [&](Kind kind, int index)
    {
        for (std::size_t i = 0; i < controls.size() && i < focus_amount_.size(); ++i)
        {
            if (controls[i].kind == kind && controls[i].index == index)
                return focus_amount_[i];
        }
        return 0.0f;
    };
    const auto rect = [&](Kind kind, int index)
    {
        for (const Control &c : controls)
        {
            if (c.kind == kind && c.index == index)
                return c.rect;
        }
        return ui::Rect{};
    };

    list.push_clip({0.0f, 104.0f, 1920.0f, 976.0f});
    list.push_transform(1.0f, 0.0f, 0.0f, 0.0f, -scroll_.value);

    // ---- .library-heading ----
    const float title_w =
        ui::text(list, type.semibold, tr("Library"), ui::kGutter, 176.0f, 60.0f, ui::color::text);
    if (section_ == 1)
        ui::text(list, type.regular, tr("Files"), ui::kGutter + title_w + 26.0f, 172.0f, 20.0f, ui::color::text2);
    else if (ready)
        ui::text(list, type.regular,
                 trn(static_cast<long>(rows_.size()), "{count} game", "{count} games"),
                 ui::kGutter + title_w + 26.0f, 172.0f, 20.0f, ui::color::text2);
    const bool busy = !state.have_library || library.busy;
    if (rect(Kind::refresh, 0).w > 0.0f)
        ui::button(list, type, rect(Kind::refresh, 0), busy ? tr("Checking\xE2\x80\xA6") : tr("Try again"),
                   ui::ButtonKind::secondary, amount(Kind::refresh, 0), !busy, 18.0f);
    if (rect(Kind::scan, 0).w > 0.0f)
        header_action(list, type, rect(Kind::scan, 0), tr("Scan for games"), amount(Kind::scan, 0),
                      true, !library.working());
    if (rect(Kind::updates, 0).w > 0.0f)
        updates_action(list, type, rect(Kind::updates, 0), updates_label(state), amount(Kind::updates, 0),
                       !state.game_update_status.checking);
    if (rect(Kind::dlc, 0).w > 0.0f)
        updates_action(list, type, rect(Kind::dlc, 0), dlc_label(state), amount(Kind::dlc, 0), true);
    const int section_action = 1 - section_;
    header_action(list, type, rect(Kind::section, section_action), tr(kSections[section_action]),
                  amount(Kind::section, section_action), false, true, section_action == 1);
    if (false && section_ == 0)
        ui::text(list, type.regular, tr("Looking for new games\xE2\x80\xA6"), ui::kGutter, 214.0f, 16.0f,
                 ui::color::text3);
    else if (library.stale && section_ == 0)
        ui::text(list, type.regular,
                 library.updated_at > 0.0
                     ? tr("Saved snapshot \xC2\xB7 Last refreshed {time}",
                          {{"time", checked_time(library.updated_at)}})
                     : std::string(tr("Saved snapshot \xC2\xB7 Not refreshed yet")),
                 ui::kGutter, 214.0f, 16.0f, ui::color::text3);
    float y = 216.0f + ((library.stale || false) && section_ == 0 ? 36.0f : 0.0f);
    const std::string &message =
        !state.library_error.empty() ? state.library_error : library.message;
    if (!message.empty() && section_ == 0)
    {
        const ui::Rect box{ui::kGutter, y, 800.0f, 72.0f};
        list.rounded_rect(box, 12.0f, ui::Color::rgb(0xffffff, 0.16f));
        ui::text_fit(list, type.semibold, tr(message), box.x + 22.0f, box.y + 32.0f, 17.0f,
                     box.w - 44.0f, ui::Color::rgb(0xd0d0d0));
        y += 96.0f;
    }

    if (!ready && section_ == 0)
    {
        // .empty.compact
        ui::icon_layers(list, 960.0f, y + 170.0f, 52.0f, ui::color::text2);
        ui::text(list, type.light, busy ? tr("Finding your games") : tr("Connect your library"), 960.0f,
                 y + 270.0f, 32.0f, ui::color::text, ui::Align::center);
        ui::paragraph(list, type.regular,
                      busy ? tr("Reading the PKG games installed on your PS5.")
                           : tr("Could not read your installed games. Select Try again."),
                      960.0f, y + 316.0f, 20.0f, 600.0f, 30.0f, ui::color::text2, 3,
                      ui::Align::center);
        if (!busy)
            ui::paragraph(list, type.regular,
                          tr("Games are not inferred from download history. An unavailable library "
                          "does not mean your games are missing."),
                          960.0f, y + 410.0f, 15.0f, 600.0f, 23.0f, ui::color::text3, 2,
                          ui::Align::center);
        list.pop_transform();
        list.pop_clip();
        return;
    }

    if (section_ == 0)
    {
        // .library-tabs: one tonal track with the chosen view lit.
        const ui::Rect first_tab = rect(Kind::view, 0);
        ui::surface(list, {first_tab.x, first_tab.y, 740.0f, 58.0f}, 29.0f, ui::color::field);
        list.line(890.0f, first_tab.y, 890.0f, first_tab.y + 58.0f, 1.0f,
                  ui::Color::rgb(0xffffff, 0.1f));
        for (int v = 0; v < kViewCount; ++v)
        {
            const ui::Rect r = rect(Kind::view, v).inset(5.0f);
            const bool on = v == view_;
            // Chosen view = active (pale); solid white while the cursor is on it.
            ui::state_fill(list, r, r.h * 0.5f, amount(Kind::view, v), on, true);
            const ui::Color ink = ui::state_ink(amount(Kind::view, v), on, true);
            ui::text(list, type.medium, tr(kViews[v]), r.cx(), r.cy() + 7.0f, 20.0f, ink,
                     ui::Align::center);
        }
        // .library-filters
        const ui::Rect search = rect(Kind::search, 0);
        const float sf = amount(Kind::search, 0);
        ui::state_fill(list, search, search.h * 0.5f, sf, keyboard_open_);
        ui::icon_search(list, search.x + 34.0f, search.cy(), 24.0f, ui::state_ink_dim(sf));
        ui::text_fit(list, type.regular, query_.empty() ? tr("Search your library") : query_,
                     search.x + 60.0f, search.cy() + 7.0f, 20.0f, search.w - 90.0f,
                     query_.empty() ? ui::state_ink_dim(sf) : ui::state_ink(sf, keyboard_open_));
        const ui::Rect location = rect(Kind::location, 0);
        ui::select_field(list, type, location, location_.empty() ? std::string(tr("All locations")) : i18n::place(location_),
                         amount(Kind::location, 0), picker_.open && picking_ == Kind::location,
                         true, ui::FieldLook::pill);
        const float results_y = location.y + location.h + 20.0f;

        if (rows_.empty())
        {
            const float ey = results_y + 60.0f;
            ui::text(list, type.light,
                     library.games.empty() ? tr("No games reported yet") : tr("No matching games"), 960.0f,
                     ey + 40.0f, 32.0f, ui::color::text, ui::Align::center);
            ui::paragraph(list, type.regular,
                          library.games.empty()
                              ? tr("Orbit hasn't found any installed PKG games yet.")
                              : tr("Try a different title or location."),
                          960.0f, ey + 86.0f, 20.0f, 640.0f, 30.0f, ui::color::text2, 2,
                          ui::Align::center);
            if (!library.games.empty())
                ui::button(list, type, rect(Kind::reset, 0), tr("Reset library filters"),
                           ui::ButtonKind::secondary, amount(Kind::reset, 0), true, 18.0f);
        }
        // .library-grid: cards drawn back to front so the focused one sits on top.
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
            {
                const ui::Rect r = rect(Kind::card, i);
                if (r.y - scroll_.value > 1080.0f || r.y + kCardStep - scroll_.value < 0.0f)
                    continue;
                const float focus = amount(Kind::card, i);
                if ((pass == 0) == (focus > 0.5f))
                    continue;
                const LibraryGame &game =
                    library.games[static_cast<std::size_t>(rows_[static_cast<std::size_t>(i)])];
                const float scale = 1.0f;
                list.push_transform(scale, r.cx(), r.cy(), 0.0f, 0.0f);
                ui::focus_ring(list, r, ui::kArtRadius, focus);
                // The console's own icon for the game, else the catalogue's cover: Orbit decides
                // which (GET /api/v1/art/local-<title id>/cover), the same way for every client.
                draw_cover(ctx_, list, local_cover(game), r, ui::kArtRadius);
                list.pop_transform();
                ui::text_fit(list, type.medium, game.title, r.x, r.y + r.h + 30.0f, 20.0f, r.w,
                             ui::color::text);
                ui::text_fit(list, type.regular, i18n::place(game.location), r.x, r.y + r.h + 58.0f,
                             18.0f, r.w, ui::color::text2);
            }
        }
        if (!rows_.empty())
        {
            const ui::Rect last = rect(Kind::card, static_cast<int>(rows_.size()) - 1);
            const float footer_y = std::max(1028.0f, last.y + kCardStep + 30.0f);
            float x = ui::kGutter;
            for (const Drive &drive : state.drives)
            {
                const std::string text =
                    i18n::place(drive.label) + ": " +
                    tr("{size} free", {{"size", format_bytes(drive.free_bytes)}});
                const float width = type.regular.measure(text, 17.0f);
                if (x + width > 1100.0f)
                    break;
                ui::text(list, type.regular, text, x, footer_y, 17.0f, ui::color::text2);
                x += width + 36.0f;
            }
        }
    }
    else
    {
        draw_files(frame, list, y + (false ? 70.0f : 0.0f), controls);
    }
    list.pop_transform();

    // ---- floating status: the last message and a running copy, move or measurement ----
    // Drawn at fixed screen positions near the bottom, so they never move the content.
    {
        const std::string &note =
            !state.library_error.empty() ? state.library_error : library.message;
        const float bottom = 996.0f;
        if (!note.empty() && ready)
        {
            const ui::Rect box{ui::kGutter, bottom - 64.0f, 800.0f, 64.0f};
            list.rounded_rect(box, 12.0f, ui::color::night0.with_alpha(0.88f));
            list.rounded_rect(box, 12.0f, ui::Color::rgb(0xffffff, 0.16f));
            ui::text_fit(list, type.semibold, tr(note), box.x + 22.0f, box.y + 27.0f, 17.0f,
                         box.w - 44.0f, ui::Color::rgb(0xd0d0d0));
            ui::text(list, type.regular,
                     tr("Showing the last successful result. Game and drive status may have "
                        "changed."),
                     box.x + 22.0f, box.y + 50.0f, 15.0f, ui::Color::rgb(0xd0d0d0));
        }
    }
    list.pop_clip();

    // ---- the details panel, or the scan dialog ----
    if (panel_in_.value > 0.01f)
    {
        hui::gfx::DrawList &overlay = frame.overlay;
        const float in = panel_in_.value;
        overlay.push_opacity(in);
        overlay.rounded_rect({0.0f, 0.0f, 1920.0f, 1080.0f}, 0.0f,
                             ui::color::night0.with_alpha(0.55f));
        const LibraryGame *game = selected_game();
        const ui::Rect panel{960.0f - kPanelWidth * 0.5f, 150.0f - 16.0f * (1.0f - in), kPanelWidth, 820.0f};
        frame.glass = true;
        ui::glass_modal(overlay, panel, frame.glass_texture);
        const float left = panel.x + 56.0f;
        if (game == nullptr)
        {
            ui::text(overlay, type.light, tr("This game is no longer reported"), left, panel.y + 100.0f,
                     36.0f, ui::color::text);
            ui::text(overlay, type.regular, tr("Go back to see the current list."), left,
                     panel.y + 146.0f, 19.0f, ui::color::text2);
        }
        else
        {
            const std::string platform = game->platform == "unknown"
                                             ? std::string(tr("Platform unknown"))
                                             : (game->platform == "ps4" ? "PS4" : "PS5");
            ui::text(overlay, type.semibold, platform + " \xC2\xB7 " + game->title_id, left,
                     panel.y + 64.0f, 14.4f, ui::color::text3);
            ui::text_fit(overlay, type.light, game->title, left, panel.y + 112.0f, 36.0f,
                         panel.w - 112.0f, ui::color::text);
            const std::vector<Control> buttons = panel_controls();
            const auto panel_focus = [&](Kind kind, int index)
            { return kind == panel_kind_ && index == panel_index_ && !picker_.open ? 1.0f : 0.0f; };
            float note_y = panel.y + 200.0f;
            if (library.has_action && library.action.title_id == game->title_id &&
                !library.action.message.empty())
            {
                ui::text_fit(overlay, type.regular, tr(library.action.message), left, note_y + 20.0f,
                             17.0f, panel.w - 112.0f,
                             library.action.state == "error" ? ui::color::bad
                                                             : ui::Color::rgb(0xd0d0d0));
                note_y += 34.0f;
            }
            if (library.stale)
                ui::text(overlay, type.regular,
                         tr("Saved snapshot. These statuses may have changed."),
                         left, note_y + 20.0f, 17.0f, ui::Color::rgb(0xd0d0d0));
            if (mode_ == 0)
            {
                for (const Control &c : buttons)
                {
                    const float action_focus = panel_focus(Kind::action, c.index);
                    ui::button(overlay, type, {c.rect.x, c.rect.y, c.rect.w, c.rect.h}, tr("Delete game"),
                               action_focus > 0.5f ? ui::ButtonKind::primary : ui::ButtonKind::secondary,
                               action_focus, !library.working(), 18.0f, false, ui::Glyph::trash);
                }
                const float fy = 400.0f + 80.0f;
                // .library-facts
                struct Fact
                {
                    const char *label;
                    std::string value;
                };
                std::vector<Fact> facts = {
                    {tr("Format"), game->format},
                    {tr("Location"), i18n::place(game->location)},
                    {tr("Path"), game->path.empty() ? std::string(tr("Not reported")) : game->path},
                    {tr("Size"), game->size >= 0.0 ? format_bytes(game->size) : tr("Unknown")},
                };
                // The label column fits the longest label, which runs long in German.
                float label_w = 220.0f;
                for (const Fact &fact : facts)
                    label_w = std::max(label_w, type.regular.measure(fact.label, 17.0f) + 28.0f);
                label_w = std::min(label_w, 360.0f);
                for (std::size_t i = 0; i < facts.size(); ++i)
                {
                    const float ry = fy + 10.0f + static_cast<float>(i) * 36.0f;
                    ui::text_fit(overlay, type.regular, facts[i].label, left, ry + 20.0f, 17.0f,
                                 label_w - 16.0f, ui::color::text3);
                    ui::text_fit(overlay, type.regular, facts[i].value, left + label_w, ry + 20.0f,
                                 18.0f, panel.w - 112.0f - label_w, ui::color::text);
                    overlay.rounded_rect({left, ry + 34.0f, panel.w - 112.0f, 1.0f}, 0.0f,
                                         ui::color::line);
                }
            }
            else
            {
                // .library-action-confirm
                const ui::Rect box{left - 20.0f, 380.0f, panel.w - 72.0f, 260.0f};
                ui::text_fit(overlay, type.medium, tr("Delete {title}?", {{"title", game->title}}),
                             left, box.y + 44.0f, 22.0f, box.w - 40.0f, ui::color::text);
                ui::paragraph(
                    overlay, type.regular,
                    tr("This uninstalls the game from the console and deletes it. This cannot be undone."),
                    left, box.y + 80.0f, 18.0f, box.w - 40.0f, 28.0f, ui::color::text2, 2);
                for (const Control &c : buttons)
                {
                    if (c.kind == Kind::confirm)
                    {
                        const char *text = ctx_.store.library_action().busy ? tr("Starting\xE2\x80\xA6")
                                                                            : tr("Confirm deletion");
                        ui::button(overlay, type, c.rect, text, ui::ButtonKind::primary,
                                   panel_focus(Kind::confirm, 0), !library.working(), 18.0f);
                    }
                    else if (c.kind == Kind::back)
                    {
                        ui::button(overlay, type, c.rect, tr("Back"), ui::ButtonKind::secondary,
                                   panel_focus(Kind::back, 0), true, 18.0f);
                    }
                }
            }
            if (!error_.empty())
                ui::text_fit(overlay, type.regular, tr(error_), left, panel.y + panel.h - 70.0f, 17.0f,
                             panel.w - 112.0f, ui::color::bad);
            ui::paragraph(overlay, type.regular,
                          tr("Installed means registered on the console. Mounted means its source is "
                          "currently mounted. On drive means the source is available. These "
                          "statuses do not confirm that a game will launch."),
                          left, panel.y + panel.h - 40.0f, 14.0f, panel.w - 112.0f, 20.0f,
                          ui::color::text3, 2);
        }
        overlay.pop_opacity();
    }

    // ---- Files: an entry's details, a question or the operation ----
    draw_files_panel(frame);

    // ---- keyboard ----
    if (keyboard_in_.value > 0.01f)
    {
        hui::gfx::DrawList &overlay = frame.overlay;
        frame.glass = true;
        const float in = keyboard_in_.value;
        overlay.push_opacity(in);
        overlay.push_transform(1.0f, 0.0f, 0.0f, 0.0f, 60.0f * (1.0f - in));
        const ui::Rect panel{0.0f, kKeyboardTop, 1920.0f, 1080.0f - kKeyboardTop};
        overlay.glass(frame.glass_texture, panel, 0.0f, ui::Color::rgb(0xffffff));
        overlay.rounded_rect(panel, 0.0f, ui::color::night1.with_alpha(0.78f));
        hui::ui::Canvas canvas{overlay, ctx_.fonts, frame.glass_texture, ctx_.clock};
        keyboard_.draw(canvas);
        overlay.pop_transform();
        overlay.pop_opacity();
    }
}

std::vector<hui::ui::Hint> LibraryScreen::hints() const
{
    if (look::is(look::Interface::crossbar))
        return crossbar_hints();
    if (look::is(look::Interface::panorama))
        return panorama_hints();
    if (keyboard_open_)
        return {{hui::ui::Button::square, tr("Delete")},
                {hui::ui::Button::triangle, tr("Space")},
                {hui::ui::Button::circle, tr("Close")}};
    if (picker_.open)
        return {{hui::ui::Button::cross, tr("Choose")}, {hui::ui::Button::circle, tr("Close")}};
    if (!selected_.empty())
        return {{hui::ui::Button::cross, tr("Select")},
                {hui::ui::Button::circle, mode_ != 0 ? tr("Back") : tr("Close")}};
    if (section_ == 1)
        return files_hints();
    std::vector<hui::ui::Hint> items = {{hui::ui::Button::cross, tr("Select")}};
    items.push_back({hui::ui::Button::l1, tr("Tabs"), hui::ui::Button::r1});
    return items;
}

} // namespace orbit
