// SPDX-License-Identifier: GPL-3.0-or-later
// The Plug-ins tab: what's installed, then what can be. Those that are on and have something to open do it from Apps.
#include <algorithm>
#include <utility>

#include "core/navigation.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr float TOP = 116, ROW = 92, GAP = 16;
constexpr size_t SHOWN = 4;
constexpr std::string_view ICON_PLUGIN = "M9 3V8M15 3V8M6 8H18V12C18 15.5 15.5 17 12 17C8.5 17 6 15.5 6 12ZM12 17V21";

} // namespace

void Interface::set_plugins(const std::vector<Plugin> &installed, const std::vector<Plugin> &available)
{
	const size_t before = before_plugins();
	const std::string selected = plugin_ >= before && plugin_ - before < plugins_.size() ? plugins_[plugin_ - before].plugin.id : "";
	plugins_.clear();
	const auto other = [](const std::vector<Plugin> &list, const Plugin &plugin) {
		const auto found = std::find_if(list.begin(), list.end(), [&](const Plugin &one) { return one.id == plugin.id; });
		return found == list.end() ? nullptr : &*found;
	};
	for (const Plugin &plugin : installed) {
		const Plugin *const newest = other(available, plugin);
		const bool update = newest && parse_version(newest->version) > parse_version(plugin.version);
		plugins_.push_back({ plugin, true, update ? newest->version : "" });
	}
	for (const Plugin &plugin : available) {
		if (!other(installed, plugin))
			plugins_.push_back({ plugin, false, "" });
	}
	const auto same = std::find_if(plugins_.begin(), plugins_.end(), [&](const PluginRow &row) { return row.plugin.id == selected; });
	plugin_ = same == plugins_.end() ? 0 : before + static_cast<size_t>(same - plugins_.begin());
	cards_placed_ = false;
	list_plugin_apps();
}

void Interface::turn_off_plugin(const std::string &id)
{
	std::erase(settings_.plugins_on, id);
	list_plugin_apps();
}

const Interface::PluginRow *Interface::plugin_of(const Game &app) const
{
	if (!app.path.starts_with(PLUGINS_FOLDER))
		return nullptr;
	const auto found = std::find_if(plugins_.begin(), plugins_.end(), [&](const PluginRow &row) { return plugin_face(row.plugin).path == app.path; });
	return found == plugins_.end() ? nullptr : &*found;
}

// Among the apps, as that's what they are to who uses them.
void Interface::list_plugin_apps()
{
	// They come after the library, and the first app stays chosen unless it was the user who chose it.
	const bool first = tab_ != Apps && !apps_.selected;
	const std::string selected = apps_.selected < apps_.shown.size() ? apps_.shown[apps_.selected]->path : "";
	std::erase_if(apps_.games, [](const Game &app) { return app.path.starts_with(PLUGINS_FOLDER); });
	for (const PluginRow &row : plugins_) {
		if (!row.installed || !is_on(row.plugin) || row.plugin.program.empty())
			continue;
		Game app = plugin_face(row.plugin);
		app.name = row.plugin.name(language());
		app.size_bytes = row.plugin.bytes();
		apps_.games.push_back(std::move(app));
	}
	arrange(apps_, selected);
	arrange_all();
	if (first)
		apps_.selected = 0;
	home_selected_ = std::min(home_selected_, home_tiles().size() - 1);
}

// Opening one ends the launcher, and with it what it's copying.
void Interface::open_plugin(const PluginRow &row, Request &request, const std::string &file)
{
	if (held_by_downloads(row.plugin.name(language())))
		return;
	if (!progress_ || progress_->finished) {
		request.open_plugin = row.plugin.id;
		request.open_file = file;
		return;
	}
	ask(row.plugin.name(language()), texts_.get("leave_while_copying"), texts_.get("action_open"),
		[id = row.plugin.id, file](Request &r) { r.open_plugin = id, r.open_file = file; });
}

void Interface::open_app_sheet(const PluginRow &row)
{
	Sheet sheet = about(row);
	sheet.items.push_back({ texts_.get("action_open"), false, [this, app = plugin_face(row.plugin)](Request &request) {
		if (const PluginRow *const plugin = plugin_of(app))
			open_plugin(*plugin, request);
	} });
	open_sheet(std::move(sheet));
}

// What its details tell.
Interface::Sheet Interface::about(const PluginRow &row) const
{
	Sheet sheet;
	sheet.title = row.plugin.name(language());
	sheet.facts = row.plugin.version + "  ·  " + row.plugin.author + "  ·  " + bytes_text(row.plugin.bytes()) + "\n" + row.plugin.license;
	sheet.note = row.plugin.note(language());
	sheet.steps = row.plugin.how_to_use(language());
	if (row.installed)
		sheet.face = plugin_face(row.plugin);
	return sheet;
}

void Interface::set_plugin_status(const PluginStatus &status)
{
	if (status == plugin_status_)
		return;
	const PluginStatus before = std::exchange(plugin_status_, status);
	if (status.state == PluginStatus::Installing && (before.state != status.state || before.id != status.id))
		plugin_was_there_ = std::any_of(plugins_.begin(), plugins_.end(), [&](const PluginRow &row) { return row.installed && row.plugin.id == status.id; });
	if (status.state != PluginStatus::Idle || before.state == PluginStatus::Idle || (tab_ != Plugins && before.state == PluginStatus::Looking))
		return;
	switch (status.error) {
	case UpdateStatus::None:
		if (before.state == PluginStatus::Installing && before.id.starts_with(FREE_GAME)) {
			const auto game = std::find_if(free_games_.begin(), free_games_.end(), [&](const FreeGame &one) { return FREE_GAME + one.id == before.id; });
			if (game != free_games_.end())
				say(plays(game->system) ? "free_here" : "free_needs", { game->name });
		} else if (before.state == PluginStatus::Installing)
			say(plugin_was_there_ ? "plugin_updated" : "plugin_installed");
		break;
	case UpdateStatus::Network: say("update_no_network"); break;
	case UpdateStatus::Clock: say("update_bad_clock"); break;
	case UpdateStatus::Untrusted: say(before.id.starts_with(FREE_GAME) ? "free_untrusted" : "plugin_untrusted"); break;
	case UpdateStatus::Storage: say(before.id.starts_with(FREE_GAME) ? "free_not_saved" : "plugin_not_saved"); break;
	}
}

std::vector<std::string> Interface::plugins_to_update() const
{
	std::vector<std::string> ids;
	for (const PluginRow &row : plugins_) {
		if (row.installed && !row.update.empty())
			ids.push_back(row.plugin.id);
	}
	return ids;
}

bool Interface::is_on(const Plugin &plugin) const
{
	const std::vector<std::string> &on = settings_.plugins_on;
	return std::find(on.begin(), on.end(), plugin.id) != on.end();
}

void Interface::open_plugin_sheet(const PluginRow &row)
{
	const std::string name = row.plugin.name(language()), id = row.plugin.id;
	Sheet sheet = about(row);
	if (!row.installed) {
		sheet.items.push_back({ texts_.get("plugin_install"), false, [id](Request &request) { request.install_plugin = id; } });
		return open_sheet(std::move(sheet));
	}
	const bool on = is_on(row.plugin);
	sheet.items.push_back({ texts_.get(on ? "plugin_turn_off" : "plugin_turn_on"), false, [this, name, id, on, opens = !row.plugin.program.empty()](Request &request) {
		std::erase(settings_.plugins_on, id);
		if (!on)
			settings_.plugins_on.push_back(id);
		if (!on && opens)
			say("plugin_in_apps", { name });
		list_plugin_apps();
		request.save_settings = true;
	} });
	if (!row.update.empty())
		sheet.items.push_back({ texts_.get("plugin_update", { row.update }), false, [id](Request &request) { request.install_plugin = id; } });
	sheet.items.push_back({ texts_.get("plugin_remove"), true, [this, name, id](Request &) {
		ask(texts_.get("plugin_remove"), texts_.get("plugin_remove_confirm", { name }), texts_.get("plugin_remove"),
			[id](Request &request) { request.remove_plugin = id; });
	} });
	open_sheet(std::move(sheet));
}

void Interface::update_plugins(uint16_t pressed, Request &request)
{
	if (in_free_games_)
		return update_free_games(pressed, request);
	if (pressed & BUTTON_B)
		return go_to(Home);
	plugin_ = move_along(plugin_, before_plugins() + plugins_.size(), pressed, BACKWARD, FORWARD);
	if (pressed & (BUTTON_A | BUTTON_Y) && plugin_ < before_plugins()) {
		in_free_games_ = request.check_free_games = true;
		cards_placed_ = false;
		return;
	}
	const bool idle = plugin_status_.state == PluginStatus::Idle;
	if (pressed & (BUTTON_A | BUTTON_Y) && idle && !plugins_.empty())
		return open_plugin_sheet(plugins_[plugin_ - before_plugins()]);
	if (pressed & BUTTON_X && idle)
		request.look_for_plugins = true;
}

void Interface::draw_plugins(Canvas &canvas, float seconds)
{
	const bool looking = plugin_status_.state == PluginStatus::Looking;
	if (in_free_games_)
		return draw_free_games(canvas, seconds);
	// The banner is as high as two of the others.
	const size_t before = before_plugins(), lines = before + plugins_.size();
	const auto line_of = [before](size_t i) { return static_cast<float>(i < before ? i : i + before); };
	if (!lines) {
		canvas.path_outline(ICON_PLUGIN, { 640 - 60, 220, 5, 5 }, TAB_DIM, 3);
		canvas.text(Font::Text, BODY, 640, 400, DIM, texts_.get(looking ? "plugins_looking" : "plugins_none"), Align::Center, WIDTH);
		return;
	}
	if (looking)
		canvas.text(Font::Text, BODY, LEFT, 580, DIM, texts_.get("plugins_looking"));
	const float last = std::max(0.0f, line_of(lines) - static_cast<float>(SHOWN));
	approach(plugin_scroll_, std::clamp(plugin_ < before ? 0.0f : line_of(plugin_) - 1, 0.0f, last), seconds, 0.004f);
	const float height = static_cast<float>(SHOWN) * (ROW + GAP);
	choose_card(cards_, plugin_, !std::exchange(cards_placed_, true));
	// With room for the chosen one, which is closer, and its shadow.
	canvas.clip({ 0, TOP - 16, 1280, height + 24 });
	cards_.each(0, lines, [&](size_t i) {
		const Box box = { LEFT, TOP + (line_of(i) - plugin_scroll_) * (ROW + GAP), WIDTH, i < before ? 2 * ROW + GAP : ROW };
		if (box.y > TOP + height || box.y + box.h < TOP - 12)
			return;
		if (i < before) {
			draw_free_banner(canvas, box, cards_.of(i));
			return;
		}
		const PluginRow &row = plugins_[i - before];
		const bool busy = plugin_status_.id == row.plugin.id && plugin_status_.state != PluginStatus::Idle;
		const bool on = row.installed && is_on(row.plugin);
		const float middle = box.y + ROW / 2;
		begin_surface(canvas, box, cards_.of(i));
		const Box icon = { box.x + 16, middle - 30, 60, 60 };
		if (const auto own = row.installed ? own_art(plugin_face(row.plugin), Art::Cover) : std::nullopt) {
			// The middle of the cover, as in Apps.
			canvas.image(icon, *own, small_radius(), 0, { 0.1f, 0.2f }, { 0.9f, 0.8f });
		} else {
			canvas.fill(icon, on ? theme_.accent : raised(), 1, small_radius());
			canvas.path_outline(ICON_PLUGIN, { box.x + 28, middle - 18, 1.5f, 1.5f }, on ? text_color_on(theme_.accent) : INK, 2);
		}
		canvas.text(Font::DisplayBold, HEAD, box.x + 96, box.y + 32, INK, row.plugin.name(language()), Align::Left, 560);
		const float right = box.x + WIDTH - 24;
		float taken = 250; // by what's on the right
		if (busy && plugin_status_.state == PluginStatus::Installing) {
			meter(canvas, { right - 250, middle - 5, 180, 10 }, static_cast<float>(plugin_status_.percent) / 100, theme_.accent, cards_.of(i));
			canvas.text(Font::TextSemiBold, NOTE, right, middle, INK, std::to_string(plugin_status_.percent) + "%", Align::Right);
		} else {
			const std::string state = busy ? texts_.get("plugin_removing") : !row.update.empty() ? texts_.get("plugin_update", { row.update })
																   : texts_.get(!row.installed ? "plugin_install" : on ? "plugin_on" : "plugin_off");
			taken = std::min(Canvas::text_width(Font::TextSemiBold, NOTE, state), 260.0f);
			canvas.text(Font::TextSemiBold, NOTE, right, middle, !row.update.empty() ? STAR : on ? theme_.accent : row.installed ? DIM : INK, state, Align::Right, 260);
		}
		canvas.text(Font::Text, NOTE, box.x + 96, box.y + 62, DIM, row.plugin.note(language()), Align::Left, right - taken - 24 - (box.x + 96));
		canvas.unzoom();
	});
	canvas.unclip();
}

} // namespace x360
