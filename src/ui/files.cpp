// SPDX-License-Identifier: GPL-3.0-or-later
// The Files tab: by place, for taking games from a USB drive to the hard drive, or two folders side by side.
#include <algorithm>

#include "core/navigation.h"
#include "core/text.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr uint32_t USB_TINT = 0x3D8BFF;
constexpr float TOP = 108, HEIGHT = 512, PLACES = 300, LIST = 384, ROW = 56, FOLDER_ROW = 48;
constexpr size_t ROWS = 6, FOLDER_ROWS = 8;

std::string parent_of(const std::string &folder)
{
	// Above a drive there's the list of them.
	if (folder.ends_with(":/"))
		return {};
	const size_t slash = folder.rfind('/');
	return folder.substr(0, slash) + (folder[slash - 1] == ':' ? "/" : "");
}

std::string last_name(const std::string &path) { return path.substr(path.rfind('/') + 1); }

bool is_usb(const Drive &drive) { return drive.kind == Drive::Usb || drive.kind == Drive::External; }

} // namespace

void Interface::set_drives(const std::vector<Drive> &drives)
{
	const bool same = std::equal(drives.begin(), drives.end(), drives_.begin(), drives_.end(),
		[](const Drive &a, const Drive &b) { return a.root == b.root && a.total_bytes == b.total_bytes; });
	const std::string root = place() ? place()->root : "";
	drives_ = drives;
	if (same)
		return;
	// A drive that was taken out and put back may hold other games.
	std::erase_if(found_, [&](const auto &found) {
		return std::none_of(drives_.begin(), drives_.end(), [&](const Drive &drive) { return drive.root == found.first; });
	});
	place_ = 0;
	for (size_t i = 0; i < drives_.size(); i++) {
		if (drives_[i].root == root)
			place_ = i;
	}
	if (!place() || place()->root != root) {
		in_place_ = false;
		place_line_ = 0;
	}
	for (Pane &pane : panes_) {
		if (std::none_of(drives_.begin(), drives_.end(), [&](const Drive &drive) { return pane.folder.starts_with(drive.root); }))
			pane = {};
	}
	list_place();
}

const Drive *Interface::hard_drive() const
{
	const auto drive = std::find_if(drives_.begin(), drives_.end(), [](const Drive &one) { return one.kind == Drive::HardDrive; });
	return drive == drives_.end() ? nullptr : &*drive;
}

const Drive *Interface::place() const { return place_ < drives_.size() ? &drives_[place_] : nullptr; }

void Interface::set_folder(int side, const std::string &folder, std::vector<FileEntry> entries)
{
	Pane &pane = panes_[side];
	if (pane.folder != folder)
		return;
	pane.loading = false;
	pane.entries = std::move(entries);
	// Half a copy, and what's only the console's to see.
	std::erase_if(pane.entries, [](const FileEntry &entry) { return entry.name.starts_with('.'); });
	for (size_t i = 0; i < pane.entries.size(); i++) {
		if (pane.entries[i].name == pane.select)
			pane.selected = i;
	}
	pane.select.clear();
	pane.selected = std::min(pane.selected, pane.entries.empty() ? 0 : pane.entries.size() - 1);
}

void Interface::set_found(const std::string &drive, std::vector<Game> games)
{
	finding_.clear();
	for (const Game &game : games) {
		if (!on_hard_drive(game))
			marks_.insert(game.path);
	}
	found_[drive] = std::move(games);
	list_place();
}

void Interface::set_progress(std::optional<FileProgress> progress)
{
	const bool ended = progress && progress->finished && progress_ && !progress_->finished;
	progress_ = std::move(progress);
	if (!ended)
		return;
	constexpr const char *ERRORS[] = { "files_done", "files_no_space", "files_exists", "files_protected", "files_read_error",
		"files_write_error", "files_damaged", "files_cancelled" };
	say(ERRORS[static_cast<int>(progress_->error)]);
	marks_.clear();
	found_.clear();
	list_place();
	for (Pane &pane : panes_) {
		pane.select = pane.selected < pane.entries.size() ? pane.entries[pane.selected].name : "";
		pane.wanted = !pane.folder.empty();
	}
}

// Asks for what the screen needs and doesn't have.
void Interface::want_files(Request &request)
{
	if (tab_ != Files)
		return;
	for (int side = 0; side < 2 && settings_.files_by_folder; side++) {
		Pane &pane = panes_[side];
		if (!std::exchange(pane.wanted, false))
			continue;
		pane.loading = true;
		request.list.emplace_back(side, pane.folder);
	}
	const Drive *const drive = place();
	const bool busy = progress_ && !progress_->finished;
	if (!settings_.files_by_folder && drive && is_usb(*drive) && !drive->unreadable && finding_.empty() && !found_.contains(drive->root) && !busy) {
		finding_ = drive->root;
		request.find = drive->root;
	}
}

bool Interface::on_hard_drive(const Game &game) const
{
	for (const Grid *const grid : { &games_, &apps_ }) {
		for (const Game &have : grid->games) {
			// Homebrew often shares one title ID, so the name has to agree too.
			if (have.path.starts_with("hdd:") && have.title_id == game.title_id && have.disc == game.disc && have.name == game.name)
				return true;
		}
	}
	return false;
}

void Interface::list_place()
{
	place_rows_.clear();
	const Drive *const drive = place();
	std::vector<Game> list;
	if (drive && is_usb(*drive)) {
		const auto found = found_.find(drive->root);
		if (found != found_.end())
			list = found->second;
	} else if (drive && drive->kind == Drive::HardDrive) {
		for (const Grid *const grid : { &games_, &apps_ })
			std::copy_if(grid->games.begin(), grid->games.end(), std::back_inserter(list), [](const Game &game) { return game.path.starts_with("hdd:"); });
	}
	sort_games(list, settings_.files_by_name ? SortOrder::Name : SortOrder::Size, false, false);
	for (Game &game : list) {
		const bool have = is_usb(*drive) && on_hard_drive(game);
		const PlaceRow::Group group = game.kind == GameKind::Rom ? PlaceRow::ARom : fold_text(game.path).contains("/emulators/") ? PlaceRow::AnEmulator
			: is_app(game) ? PlaceRow::AnApp : PlaceRow::AGame;
		place_rows_.push_back({ std::move(game), group, 0, have });
	}
	std::stable_sort(place_rows_.begin(), place_rows_.end(), [](const PlaceRow &a, const PlaceRow &b) { return a.group < b.group; });
	float line = 0;
	for (size_t i = 0; i < place_rows_.size(); i++) {
		line += i == 0 || place_rows_[i].group != place_rows_[i - 1].group ? 2.0f : 1.0f;
		place_rows_[i].line = line - 1;
	}
	place_line_ = std::min(place_line_, place_rows_.empty() ? 0 : place_rows_.size() - 1);
	in_place_ = in_place_ && !place_rows_.empty();
}

void Interface::update_files(uint16_t pressed, Request &request)
{
	if (progress_ && !progress_->finished && pressed & BUTTON_B && !in_place_ && !settings_.files_by_folder)
		return ask(texts_.get("files_stop"), texts_.get("files_stop_note"), texts_.get("files_stop"), [](Request &r) { r.cancel_job = true; });
	if (settings_.files_by_folder)
		update_folders(pressed, request);
	else
		update_places(pressed, request);
}

void Interface::update_places(uint16_t pressed, Request &request)
{
	const Drive *const drive = place();
	if (!drive || (pressed & BUTTON_B && !in_place_)) {
		if (pressed & BUTTON_B)
			go_to(Home);
		return;
	}
	if (is_usb(*drive) && pressed & BUTTON_X)
		return copy_marked(request);
	if (!in_place_) {
		const size_t before = place_;
		place_ = move_along(place_, drives_.size(), pressed);
		if (place_ != before) {
			place_line_ = 0;
			place_scroll_ = 0;
			list_place();
		} else if (pressed & (BUTTON_A | BUTTON_RIGHT) && !place_rows_.empty()) {
			in_place_ = true;
		}
		return;
	}
	place_line_ = move_along(place_line_, place_rows_.size(), pressed);
	if (pressed & (BUTTON_B | BUTTON_LEFT) || place_rows_.empty()) {
		in_place_ = false;
	} else if (pressed & BUTTON_A && is_usb(*drive)) {
		const auto &[game, group, line, have] = place_rows_[place_line_];
		if (have)
			say("files_already_there");
		else if (!marks_.erase(game.path))
			marks_.insert(game.path);
	} else if (pressed & (BUTTON_A | BUTTON_Y) && !is_usb(*drive)) {
		details_ = place_rows_[place_line_].game.path;
		details_line_ = 0;
	}
}

void Interface::copy_marked(Request &request)
{
	if (progress_ && !progress_->finished)
		return say("files_busy");
	const Drive *const target = hard_drive();
	if (!target)
		return say("files_no_hdd");
	FileJob job;
	for (const auto &[game, group, line, have] : place_rows_) {
		if (have || !marks_.contains(game.path))
			continue;
		const bool app = game.path.contains("/Apps/") || game.path.contains("/Emulators/");
		for (FileItem &item : game_items(game, target->root, app))
			job.items.push_back(std::move(item));
	}
	if (job.items.empty())
		return say("files_none_marked");
	request.job = std::move(job);
}

std::string Interface::drive_title(const std::string &folder) const
{
	for (const Drive &drive : drives_) {
		if (folder.starts_with(drive.root))
			return drive_name(drive) + (folder == drive.root ? "" : " / " + folder.substr(drive.root.size()));
	}
	return texts_.get("files_drives");
}

void Interface::update_folders(uint16_t pressed, Request &request)
{
	Pane &pane = panes_[side_];
	if (pressed & BUTTON_LEFT)
		side_ = 0;
	if (pressed & BUTTON_RIGHT)
		side_ = 1;
	if (pressed & (BUTTON_LEFT | BUTTON_RIGHT))
		return;
	const size_t count = pane.folder.empty() ? drives_.size() : pane.entries.size();
	pane.selected = move_along(pane.selected, count, pressed);
	const auto open = [&](const std::string &folder, const std::string &select) {
		pane = {};
		pane.folder = folder;
		pane.select = select;
		pane.wanted = !folder.empty();
	};
	if (pressed & BUTTON_B) {
		if (pane.folder.empty())
			return go_to(Home);
		const std::string folder = pane.folder;
		open(parent_of(folder), last_name(folder));
		for (size_t i = 0; pane.folder.empty() && i < drives_.size(); i++) {
			if (drives_[i].root == folder)
				pane.selected = i;
		}
	} else if (pressed & BUTTON_A && count && !pane.loading) {
		if (pane.folder.empty())
			drives_[pane.selected].unreadable ? say("drive_unreadable_note") : open(drives_[pane.selected].root, "");
		else if (pane.entries[pane.selected].folder)
			open(join_path(pane.folder, pane.entries[pane.selected].name), "");
		else
			open_file(request);
	} else if (pressed & BUTTON_X && !pane.folder.empty()) {
		transfer(FileAction::Copy, request);
	} else if (pressed & BUTTON_Y && !pane.folder.empty()) {
		open_file_sheet();
	}
}

// Copies or moves what's selected to the folder on the other side.
void Interface::transfer(FileAction action, Request &request)
{
	const Pane &from = panes_[side_], &to = panes_[1 - side_];
	if (progress_ && !progress_->finished)
		return say("files_busy");
	if (from.selected >= from.entries.size())
		return;
	if (to.folder.empty())
		return say("files_choose_other");
	const std::string &name = from.entries[from.selected].name;
	request.job = FileJob{ action, { { join_path(from.folder, name), join_path(to.folder, name) } }, to.folder.starts_with("xtmu:") };
}

// With the plug-in that opens those, or what else can be done with it.
void Interface::open_file(Request &request)
{
	const Pane &pane = panes_[side_];
	const std::string &name = pane.entries[pane.selected].name;
	const auto reader = std::find_if(plugins_.begin(), plugins_.end(), [&](const PluginRow &row) { return row.installed && is_on(row.plugin) && row.plugin.can_open(name); });
	// A plug-in sees no more than these.
	if (reader == plugins_.end() || !(pane.folder.starts_with("hdd:") || pane.folder.starts_with("usb")))
		return open_file_sheet();
	open_plugin(*reader, request, join_path(pane.folder, name));
}

void Interface::open_file_sheet()
{
	const Pane &pane = panes_[side_];
	Sheet sheet;
	const std::string folder = pane.folder;
	if (pane.selected < pane.entries.size()) {
		const std::string name = pane.entries[pane.selected].name, path = join_path(folder, name);
		sheet.title = name;
		sheet.items.push_back({ texts_.get("files_copy_across"), false, [this](Request &request) { transfer(FileAction::Copy, request); } });
		if (!is_protected(path)) {
			sheet.items.push_back({ texts_.get("files_move_across"), false, [this](Request &request) { transfer(FileAction::Move, request); } });
			sheet.items.push_back({ texts_.get("files_rename"), false, [this, folder, name, path](Request &) {
				ask_name(texts_.get("files_rename"), name, [folder, path](Request &request, const std::string &chosen) {
					request.job = FileJob{ FileAction::Rename, { { path, join_path(folder, chosen) } } };
				});
			} });
			sheet.items.push_back({ texts_.get("action_delete"), true, [this, name, path](Request &) {
				ask(texts_.get("action_delete"), texts_.get("game_delete_confirm", { name }), texts_.get("action_delete"),
					[path](Request &request) { request.job = FileJob{ FileAction::Delete, { { path, "" } } }; });
			} });
		}
	} else {
		sheet.title = drive_title(folder);
	}
	const bool writable = folder.starts_with("usb") || folder.starts_with("hdd:") || folder.starts_with("xtmu:");
	if (writable)
		sheet.items.push_back({ texts_.get("files_new_folder"), false, [this, folder](Request &) {
			ask_name(texts_.get("files_new_folder"), "", [folder](Request &request, const std::string &chosen) {
				request.job = FileJob{ FileAction::MakeFolder, { { "", join_path(folder, chosen) } } };
			});
		} });
	open_sheet(std::move(sheet));
}

void Interface::draw_files(Canvas &canvas, float seconds)
{
	if (drives_.empty())
		return;
	if (settings_.files_by_folder)
		draw_folders(canvas, seconds);
	else
		draw_places(canvas, seconds);
}

void Interface::draw_progress(Canvas &canvas, const Box &box) const
{
	const float middle = box.y + box.h / 2;
	const float share = progress_->total ? static_cast<float>(progress_->done) / static_cast<float>(progress_->total) : 0;
	const std::string name = texts_.get("files_copying_name", { progress_->name });
	canvas.text(Font::Text, 20, box.x, middle, INK, name, Align::Left, box.w * 0.42f - 16);
	meter(canvas, { box.x + box.w * 0.42f, middle - 5, box.w * 0.58f - 84, 10 }, share, theme_.accent);
	canvas.text(Font::TextSemiBold, 20, box.x + box.w, middle, INK, std::to_string(static_cast<int>(share * 100)) + "%", Align::Right);
}

void Interface::draw_places(Canvas &canvas, float seconds)
{
	const auto count = static_cast<float>(drives_.size());
	const float gap = 13, height = std::min(118.0f, (HEIGHT - gap * (count - 1)) / count);
	for (size_t i = 0; i < drives_.size(); i++) {
		const Drive &drive = drives_[i];
		const Box box = { LEFT, TOP + static_cast<float>(i) * (height + gap), PLACES, height };
		canvas.shadow(box, radius(), theme_.shadow);
		canvas.fill(box, theme_.surface, 1, radius());
		// What can be unplugged stands apart from what's the console's.
		if (is_usb(drive))
			canvas.fill(box, USB_TINT, 0.3f, radius());
		constexpr const char *ROLES[] = { "place_internal", "place_games", "place_copy", "place_copy", "place_system" };
		canvas.text(Font::DisplayBold, 22, box.x + 18, box.y + height * 0.22f, INK, drive_name(drive));
		canvas.text(Font::Text, 16, box.x + PLACES - 18, box.y + height * 0.23f, DIM, texts_.get(ROLES[drive.kind]), Align::Right);
		const float used = drive.total_bytes ? 1 - static_cast<float>(drive.free_bytes) / static_cast<float>(drive.total_bytes) : 0;
		meter(canvas, { box.x + 18, box.y + height * 0.52f, PLACES - 36, 6 }, used, used >= 0.9f ? STAR : theme_.accent);
		canvas.text(Font::Text, 17, box.x + 18, box.y + height * 0.8f, INK, free_text(drive));
	}
	const Box now = { LEFT, TOP + static_cast<float>(place_) * (height + gap), PLACES, height };
	if (in_place_) {
		halo(canvas, now, EDGE);
	} else {
		focus(canvas, line_ring(now));
	}

	const Drive &drive = *place();
	const Box pane = { LIST, TOP, RIGHT - LIST, HEIGHT };
	canvas.shadow(pane, radius(), theme_.shadow);
	canvas.fill(pane, theme_.surface, 1, radius());
	const std::vector<PlaceRow> &list = place_rows_;
	const bool usb = is_usb(drive), looking = usb && !drive.unreadable && !found_.contains(drive.root);
	std::string title, note, foot;
	size_t marked = 0, ready = 0;
	uint64_t bytes = 0, all = 0;
	for (const auto &[game, group, line, have] : list) {
		all += game.size_bytes;
		ready += !have;
		if (usb && !have && marks_.contains(game.path)) {
			marked++;
			bytes += game.size_bytes;
		}
	}
	const Drive *const target = hard_drive();
	if (drive.unreadable) {
		title = texts_.get("drive_unreadable_title");
		note = texts_.get("drive_unreadable_note");
	} else if (looking) {
		title = texts_.get("files_looking");
	} else if (usb) {
		title = texts_.get(ready ? "files_ready" : "files_none_new", { std::to_string(ready) });
		note = texts_.get("files_found_note");
		if (marked && target)
			foot = bytes <= target->free_bytes ? texts_.get("files_left_after", { bytes_text(bytes), bytes_text(target->free_bytes - bytes) })
											   : texts_.get("files_no_space");
	} else if (drive.kind == Drive::HardDrive) {
		title = texts_.get("files_hdd_title", { std::to_string(list.size()), bytes_text(all) });
		note = texts_.get("files_hdd_note");
	} else {
		title = texts_.get(drive.kind == Drive::Internal ? "files_internal_title" : "files_system_title");
		note = texts_.get(drive.kind == Drive::Internal ? "files_internal_note" : "files_system_note");
	}
	canvas.text(Font::DisplayExtraBold, 28, pane.x + 24, 146, INK, title, Align::Left, pane.w - 48);
	canvas.text(Font::Text, 18, pane.x + 24, 180, DIM, note, Align::Left, pane.w - 48);

	// Two before the one chosen stay in sight.
	const float last = list.empty() ? 0 : std::max(0.0f, list.back().line + 1 - static_cast<float>(ROWS));
	approach(place_scroll_, std::clamp(list.empty() ? 0 : list[place_line_].line - 2, 0.0f, last), seconds, 0.004f);
	const Box rows = { pane.x + 12, 206, pane.w - 24, ROW * static_cast<float>(ROWS) };
	canvas.clip(rows);
	for (size_t i = 0; i < list.size(); i++) {
		const auto &[game, group, line, have] = list[i];
		const Box row = { rows.x, rows.y + (line - place_scroll_) * ROW, rows.w, ROW - 4 };
		if (i == 0 || list[i - 1].group != group) {
			constexpr const char *TITLES[PlaceRow::GROUPS] = { "place_group_games", "place_group_apps", "place_group_emulators", "place_group_roms" };
			canvas.text(Font::DisplayBold, 20, row.x + 14, row.y - ROW / 2 + 4, theme_.accent, texts_.get(TITLES[group]));
		}
		if (row.y > rows.y + rows.h || row.y + row.h < rows.y)
			continue;
		const float middle = row.y + row.h / 2;
		const bool here = in_place_ && i == place_line_, lit = here && !covered();
		const uint32_t ink = lit ? text_color_on(theme_.accent) : have ? EDGE : INK;
		if (here)
			canvas.fill(row, lit ? theme_.accent : raised(), 1, small_radius());
		float name = row.x + 14;
		if (usb) {
			const Box check = { row.x + 14, middle - 13, 26, 26 };
			const bool on = marks_.contains(game.path) && !have;
			if (on && !lit)
				canvas.fill(check, theme_.accent, 1, 7);
			else
				canvas.outline(check, lit ? ink : KEY_EDGE, 7, 2);
			if (on)
				canvas.path_outline(ICON_CHECK, { check.x + 1, middle - 12, 1, 1 }, text_color_on(theme_.accent), 3);
			name += 44;
		}
		canvas.text(Font::Text, 20, name, middle, ink, game.name, Align::Left, row.x + 500 - name);
		canvas.text(Font::Text, 18, row.x + 520, middle, ink, have ? texts_.get("files_already_there") : kind_text(game), Align::Left, 160);
		canvas.text(Font::Text, 20, row.x + row.w - 16, middle, ink, size_text(game), Align::Right);
	}
	canvas.unclip();
	const Box bottom = { pane.x + 24, 556, pane.w - 48, 52 };
	if (progress_ && !progress_->finished) {
		draw_progress(canvas, bottom);
		return;
	}
	canvas.text(Font::Text, 20, bottom.x, bottom.y + 26, INK, foot, Align::Left, bottom.w - 280);
	if (marked) {
		const std::string text = texts_.get("files_copy_to_hdd", { std::to_string(marked) });
		const float width = Canvas::text_width(Font::TextSemiBold, 20, text) + 48;
		button(canvas, { bottom.x + bottom.w - width, bottom.y, width, 52 }, text, !covered());
	}
}

void Interface::draw_folders(Canvas &canvas, float seconds)
{
	const bool busy = progress_ && !progress_->finished;
	const auto rows = static_cast<float>(busy ? FOLDER_ROWS - 1 : FOLDER_ROWS + 1);
	for (int side = 0; side < 2; side++) {
		Pane &pane = panes_[side];
		const Box box = { LEFT + static_cast<float>(side) * 584, TOP + 4, 568, 62 + rows * FOLDER_ROW };
		canvas.shadow(box, radius(), theme_.shadow);
		canvas.fill(box, theme_.surface, 1, radius());
		const auto drive = std::find_if(drives_.begin(), drives_.end(), [&](const Drive &one) { return pane.folder.starts_with(one.root); });
		const bool inside = !pane.folder.empty() && drive != drives_.end();
		canvas.text(Font::DisplayBold, 23, box.x + 26, box.y + 32, INK, drive_title(pane.folder), Align::Left, inside ? 350 : 500);
		if (inside)
			canvas.text(Font::Text, 17, box.x + box.w - 26, box.y + 32, DIM, free_text(*drive), Align::Right);
		const size_t count = inside ? pane.entries.size() : drives_.size();
		const Box list = { box.x + 12, box.y + 56, box.w - 24, rows * FOLDER_ROW };
		if (!count)
			canvas.text(Font::Text, 19, box.x + 26, list.y + 24, DIM, texts_.get(pane.loading ? "files_loading" : "files_empty"));
		approach(pane.scroll, std::clamp(static_cast<float>(pane.selected) - 3, 0.0f, std::max(0.0f, static_cast<float>(count) - rows)), seconds, 0.004f);
		canvas.clip(list);
		const auto first = static_cast<size_t>(pane.scroll);
		for (size_t i = first; i < count && static_cast<float>(i) < pane.scroll + rows; i++) {
			const Box row = { list.x, list.y + (static_cast<float>(i) - pane.scroll) * FOLDER_ROW, list.w, FOLDER_ROW - 2 };
			const bool here = i == pane.selected, lit = here && side == side_ && !covered();
			const uint32_t ink = lit ? text_color_on(theme_.accent) : INK;
			if (here)
				canvas.fill(row, lit ? theme_.accent : raised(), 1, small_radius());
			const float middle = row.y + row.h / 2;
			const std::string name = inside ? pane.entries[i].name : drive_name(drives_[i]);
			const bool folder = !inside || pane.entries[i].folder;
			if (folder)
				canvas.path_outline(ICON_FILE, { row.x + 12, middle - 11, 0.95f, 0.95f }, ink, 1.8f);
			canvas.text(Font::Text, 19, row.x + 46, middle, ink, name, Align::Left, 330);
			const std::string text = !inside ? free_text(drives_[i])
				: is_protected(join_path(pane.folder, name)) ? texts_.get("files_locked")
				: folder								  ? ""
														  : bytes_text(pane.entries[i].bytes);
			canvas.text(Font::Text, 17, row.x + row.w - 14, middle, lit ? ink : DIM, text, Align::Right);
		}
		canvas.unclip();
		if (side == side_)
			focus(canvas, line_ring(box));
	}
	if (busy) {
		const Box box = { LEFT, 552, WIDTH, 68 };
		canvas.fill(box, theme_.surface, 1, radius());
		draw_progress(canvas, { box.x + 26, box.y, box.w - 52, box.h });
	}
}

} // namespace x360
