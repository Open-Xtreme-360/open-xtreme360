// SPDX-License-Identifier: GPL-3.0-or-later
// The Plug-ins tab: what's installed, then what can be. Those that are on and have something to open do it from Apps.
#include <algorithm>

#include "core/navigation.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr float TOP = 166, ROW = 92, GAP = 10;
constexpr size_t SHOWN = 4;
constexpr std::string_view ICON_PLUGIN = "M9 3V8M15 3V8M6 8H18V12C18 15.5 15.5 17 12 17C8.5 17 6 15.5 6 12ZM12 17V21";

} // namespace

void Interface::set_plugins(const std::vector<Plugin> &installed, const std::vector<Plugin> &available)
{
	const std::string selected = plugin_ < plugins_.size() ? plugins_[plugin_].plugin.id : "";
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
	plugin_ = same == plugins_.end() ? 0 : static_cast<size_t>(same - plugins_.begin());
	ring_placed_ = false;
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
		if (before.state == PluginStatus::Installing)
			say(plugin_was_there_ ? "plugin_updated" : "plugin_installed");
		break;
	case UpdateStatus::Network: say("update_no_network"); break;
	case UpdateStatus::Clock: say("update_bad_clock"); break;
	case UpdateStatus::Untrusted: say("plugin_untrusted"); break;
	case UpdateStatus::Storage: say("plugin_not_saved"); break;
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

void Interface::open_plugin_sheet(const PluginRow &row, bool details)
{
	const std::string name = row.plugin.name(language()), id = row.plugin.id;
	Sheet sheet;
	if (details)
		sheet = about(row);
	else
		sheet.title = name;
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
	if (pressed & BUTTON_B)
		return go_to(Home);
	plugin_ = move_along(plugin_, plugins_.size(), pressed, BACKWARD, FORWARD);
	const bool idle = plugin_status_.state == PluginStatus::Idle;
	if (pressed & BUTTON_Y && idle && !plugins_.empty())
		return open_plugin_sheet(plugins_[plugin_], true);
	if (pressed & BUTTON_X && idle)
		request.look_for_plugins = true;
	if (!(pressed & BUTTON_A) || !idle || plugins_.empty())
		return;
	const PluginRow &row = plugins_[plugin_];
	if (row.installed)
		return open_plugin_sheet(row, false);
	ask(texts_.get("plugin_install_title", { row.plugin.name(language()) }),
		texts_.get("plugin_install_note", { row.plugin.author, row.plugin.license, bytes_text(row.plugin.bytes()) }), texts_.get("plugin_install"),
		[id = row.plugin.id](Request &r) { r.install_plugin = id; });
}

void Interface::draw_plugins(Canvas &canvas, float seconds)
{
	const bool looking = plugin_status_.state == PluginStatus::Looking;
	canvas.text(Font::Text, 20, LEFT, 132, DIM, texts_.get(looking ? "plugins_looking" : plugins_.empty() ? "plugins_none" : "plugins_note"), Align::Left, WIDTH);
	if (plugins_.empty()) {
		canvas.path_outline(ICON_PLUGIN, { 640 - 60, 300, 5, 5 }, TAB_DIM, 3);
		return;
	}
	const float last = std::max(0.0f, static_cast<float>(plugins_.size()) - static_cast<float>(SHOWN));
	approach(plugin_scroll_, std::clamp(static_cast<float>(plugin_) - 1, 0.0f, last), seconds, 0.004f);
	const float height = static_cast<float>(SHOWN) * (ROW + GAP);
	// With room for the ring around the first and the last.
	canvas.clip({ LEFT - 16, TOP - 12, WIDTH + 32, height + 14 });
	for (size_t i = 0; i < plugins_.size(); i++) {
		const PluginRow &row = plugins_[i];
		const Box box = { LEFT, TOP + (static_cast<float>(i) - plugin_scroll_) * (ROW + GAP), WIDTH, ROW };
		if (box.y > TOP + height || box.y + ROW < TOP - 12)
			continue;
		const bool busy = plugin_status_.id == row.plugin.id && plugin_status_.state != PluginStatus::Idle;
		const bool on = row.installed && is_on(row.plugin);
		const float middle = box.y + ROW / 2;
		canvas.fill(box, theme_.surface, 1, radius());
		const Box icon = { box.x + 16, middle - 30, 60, 60 };
		if (const auto own = row.installed ? own_art(plugin_face(row.plugin), Art::Cover) : std::nullopt) {
			// The middle of the cover, as in Apps.
			canvas.image(icon, *own, small_radius(), 0, { 0.1f, 0.2f }, { 0.9f, 0.8f });
		} else {
			canvas.fill(icon, on ? theme_.accent : raised(), 1, small_radius());
			canvas.path_outline(ICON_PLUGIN, { box.x + 28, middle - 18, 1.5f, 1.5f }, on ? text_color_on(theme_.accent) : INK, 2);
		}
		const float width = canvas.text(Font::DisplayBold, 24, box.x + 96, box.y + 32, INK, row.plugin.name(language()), Align::Left, 560);
		canvas.text(Font::Text, 16, box.x + 96 + width + 12, box.y + 34, TAB_DIM, row.plugin.version);
		canvas.text(Font::Text, 18, box.x + 96, box.y + 62, DIM, row.plugin.note(language()), Align::Left, 740);
		const float right = box.x + WIDTH - 24;
		if (busy && plugin_status_.state == PluginStatus::Installing) {
			meter(canvas, { right - 250, middle - 5, 180, 10 }, static_cast<float>(plugin_status_.percent) / 100, theme_.accent);
			canvas.text(Font::TextSemiBold, 18, right, middle, INK, std::to_string(plugin_status_.percent) + "%", Align::Right);
		} else {
			canvas.text(Font::TextSemiBold, 18, right, middle, !row.update.empty() ? STAR : on ? theme_.accent : row.installed ? DIM : INK,
				busy ? texts_.get("plugin_removing") : !row.update.empty() ? texts_.get("plugin_update", { row.update })
											  : texts_.get(!row.installed ? "plugin_install" : on ? "plugin_on" : "plugin_off"), Align::Right, 260);
		}
	}
	focus(canvas, line_ring({ LEFT, TOP + (static_cast<float>(plugin_) - plugin_scroll_) * (ROW + GAP), WIDTH, ROW }));
	canvas.unclip();
}

} // namespace x360
