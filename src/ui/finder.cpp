// SPDX-License-Identifier: GPL-3.0-or-later
// The Search tab: finds games, apps, settings and each screen's options as the letters go in.
#include "core/navigation.h"
#include "ui/interface.h"
#include "ui/style.h"

namespace x360 {
namespace {

constexpr float RESULTS = 482, RESULT_ROW = 72;
constexpr size_t SHOWN = 6;

} // namespace

// From what's in memory; nothing's read from a disk.
void Interface::build_index()
{
	index_.clear();
	entries_.clear();
	const auto add = [&](Result result, const std::string &tags) {
		index_.add(result.name, result.where + " " + tags);
		entries_.push_back(std::move(result));
	};
	for (const Grid *const grid : { &games_, &apps_ }) {
		const bool app = grid == &apps_;
		for (const Game &game : grid->games) {
			add({ .kind = app ? Result::AnApp : Result::AGame, .name = game.name,
					.where = texts_.get(app ? "search_app" : "search_game", { kind_text(game) }), .path = game.path },
				game.favorite ? texts_.get("home_favorites") : "");
		}
	}
	struct Place {
		const char *name, *tags;
		Section section;
	};
	constexpr Place PLACES[] = {
		{ "settings_controllers", "gamesir xbox usb gamepad joystick manete", Controllers },
		{ "look_accent", "cor tema color theme", Look },
		{ "look_background", "cor tema color theme wallpaper", Look },
		{ "look_corners", "tema theme", Look },
		{ "look_shadow", "tema theme", Look },
		{ "look_themes", "tema theme cor color aparencia json ubuntu zorin", Look },
		{ "access_large", "acessibilidade accesibilidad accessibility letra fonte font tamanho", Access },
		{ "access_contrast", "acessibilidade accesibilidad accessibility visao vision", Access },
		{ "access_still", "acessibilidade accesibilidad accessibility animacao transicao enjoo animation", Access },
		{ "access_colors", "acessibilidade accesibilidad accessibility daltonismo daltonico deuteranopia protanopia tritanopia", Access },
		{ "settings_kids", "crianca infantil filhos pais senha pin bloquear ninos children parental lock", Kids },
		{ "settings_language", "espanol english portugues idioma language", Tongue },
		{ "option_update_check", "atualizacao atualizar update version", General },
		{ "option_auto_update", "atualizacao atualizar automatico update automatic", General },
		{ "option_set_clock", "relogio data hora fuso clock date", General },
		{ "option_hide_private", "privacidade gravar video tutorial endereco senha ip privacy record streamer address password", General },
		{ "option_sounds", "som audio efeitos volume sound effects", General },
		{ "option_time_zone", "relogio data hora clock", General },
		{ "option_covers", "capa imagem servidor endereco cover art image server address", General },
		{ "option_servers", "jogos downloads baixar endereco games address", General },
		{ "ftp_server", "rede wifi network computador computer pc", Network },
		{ "ftp_password", "ftp", Network },
		{ "assistants", "mcp ia ai claude assistente assistant", Network },
		{ "system_heat", "cpu gpu", System },
		{ "fan", "cooler ventilador velocidade barulho temperatura speed noise cooling", General },
		{ "system_check", "defeito saves interna internal", System },
		{ "events_save", "erro problema defeito relatar bug issue log registro report usb pendrive", System },
		{ "system_storage", "hd disco disk memoria memory", System },
		{ "settings_credits", "creditos credits doar doacao apoiar bitcoin pix autor donate donation support author", Credits },
		{ "settings_news", "changelog recursos versao ajuda guia manual docs github features help guide", News },
	};
	for (const auto &[name, tags, section] : PLACES)
		add({ .kind = Result::ASection, .name = texts_.get(name), .where = texts_.get("tab_settings"), .path = {}, .section = section }, tags);
	const std::pair<Tab, const char *> TABS[] = { { Home, "tab_home" }, { Games, "tab_games" }, { Apps, "tab_apps" }, { Files, "tab_files" } };
	for (const auto &[tab, name] : TABS) {
		const std::vector<Option> lines = options(tab);
		for (size_t i = 0; i < lines.size(); i++) {
			std::string tags;
			for (const char *const value : lines[i].values)
				tags += texts_.get(value) + " ";
			add({ .kind = Result::AnOption, .name = texts_.get(lines[i].name), .where = texts_.get("search_option", { texts_.get(name) }), .path = {},
					.tab = tab, .line = i },
				tags);
		}
	}
}

void Interface::search()
{
	results_ = index_.find(query_);
	leads_.assign(Keyboard::SPACE, false);
	for (size_t key = 0; key < Keyboard::SPACE; key++)
		leads_[key] = index_.leads(query_, Keyboard::letter(key));
	if (query_.empty()) {
		// Somewhere to start: what was played last, and a few things people look for.
		const auto suggest = [&](auto matches, size_t most) {
			for (size_t i = 0; i < entries_.size() && most; i++) {
				if (matches(entries_[i]) && std::find(results_.begin(), results_.end(), i) == results_.end()) {
					results_.push_back(i);
					most--;
				}
			}
		};
		for (const Game &game : recent_)
			suggest([&](const Result &result) { return result.path == game.path; }, 1);
		results_.resize(std::min<size_t>(results_.size(), 2));
		suggest([](const Result &result) { return result.kind == Result::AnApp; }, 1);
		suggest([](const Result &result) { return result.kind == Result::ASection && (result.section == Look || result.section == Network); }, 2);
		suggest([](const Result &result) { return result.kind == Result::AnOption; }, 1);
	}
	result_ = std::min(result_, results_.empty() ? 0 : results_.size() - 1);
	in_results_ = in_results_ && !results_.empty();
}

void Interface::update_search(uint16_t pressed, Request &request)
{
	constexpr size_t BYTES_MAX = 18;
	if (in_results_) {
		result_ = move_along(result_, std::min(results_.size(), SHOWN), pressed);
		if (pressed & (BUTTON_LEFT | BUTTON_B)) {
			in_results_ = false;
		} else if (pressed & BUTTON_A) {
			open_result(Result(entries_[results_[result_]]), request);
		} else if (pressed & BUTTON_Y && entries_[results_[result_]].kind <= Result::AnApp) {
			const Game *const game = find(entries_[results_[result_]].path);
			if (const PluginRow *const plugin = game ? plugin_of(*game) : nullptr)
				return open_app_sheet(*plugin);
			details_ = entries_[results_[result_]].path;
			details_line_ = 0;
		}
		return;
	}
	if (pressed & BUTTON_B)
		return go_to(Home);
	for (const uint16_t direction : { BUTTON_UP, BUTTON_DOWN, BUTTON_LEFT, BUTTON_RIGHT }) {
		if (!(pressed & direction))
			continue;
		// The results are beside the keys.
		if (direction == BUTTON_RIGHT && keyboard_.at_right_edge() && !results_.empty()) {
			in_results_ = true;
			return;
		}
		keyboard_.step(direction);
	}
	const std::string before = query_;
	if (pressed & BUTTON_A)
		keyboard_.press(query_, BYTES_MAX);
	if (pressed & BUTTON_X)
		Keyboard::erase(query_);
	if (query_ != before) {
		result_ = 0;
		search();
	}
}

void Interface::open_result(const Result &result, Request &request)
{
	switch (result.kind) {
	case Result::AGame:
	case Result::AnApp:
		if (const Game *const game = find(result.path))
			play(*game, request);
		break;
	case Result::ASection:
		go_to(Setup);
		section_ = result.section;
		break;
	case Result::AnOption:
		go_to(result.tab);
		panel_open_ = true;
		panel_line_ = result.line;
		break;
	}
}

// lit says which letters lead somewhere; empty is all of them.
void Interface::draw_keys(Canvas &canvas, float x, float y, const Keyboard &keyboard, bool focused, const std::vector<bool> &lit) const
{
	constexpr float PITCH_X = 66.6f, PITCH_Y = 61.8f, W = 59, H = 54;
	for (size_t key = 0; key < Keyboard::COUNT; key++) {
		const size_t row = key < Keyboard::SPACE ? key / 6 : 6;
		const size_t column = key < Keyboard::SPACE ? key % 6 : key == Keyboard::SPACE ? 0 : key == Keyboard::ERASE ? 3 : 5;
		const float span = key == Keyboard::SPACE ? 3 : key == Keyboard::ERASE ? 2 : 1;
		const Box box = { x + static_cast<float>(column) * PITCH_X, y + static_cast<float>(row) * PITCH_Y, W + (span - 1) * PITCH_X, H };
		const bool here = focused && key == keyboard.at;
		const bool strong = here || lit.empty() || (key < Keyboard::SPACE ? lit[key] : !query_.empty());
		canvas.fill(box, here ? theme_.accent : theme_.surface, strong ? 1 : 0.35f, small_radius());
		std::string name = key < Keyboard::SPACE ? std::string(1, keyboard.key(key))
			: key == Keyboard::SPACE			 ? texts_.get("search_space")
			: key == Keyboard::ERASE			 ? texts_.get("search_erase")
												 : "×";
		// An address is typed as it's shown.
		if (key < 26 && !(name_ && name_->address))
			name[0] = static_cast<char>(name[0] - 32);
		canvas.text(Font::DisplayBold, key < Keyboard::SPACE ? HEAD : key == Keyboard::CLEAR ? TITLE : NOTE, box.x + box.w / 2, box.y + H / 2,
			here ? text_color_on(theme_.accent) : strong ? INK : KEY_EDGE, name, Align::Center);
	}
}

void Interface::draw_search(Canvas &canvas)
{
	const Box field = { LEFT, 116, 392, 62 };
	canvas.fill(field, theme_.surface, 1, radius());
	float x = field.x + 22;
	x += canvas.text(Font::DisplayBold, HEAD, x, field.y + 31, INK, query_, Align::Left, field.w - 60);
	canvas.fill({ x + 1, field.y + 15, 3, 32 }, theme_.accent);
	// The rest of the first result, if it starts with what's typed.
	const std::string first = !query_.empty() && !results_.empty() ? entries_[results_[0]].name : "";
	const bool ascii = first.size() > query_.size() && std::none_of(first.begin(), first.begin() + static_cast<ptrdiff_t>(query_.size()), [](char c) { return c & 0x80; });
	if (query_.empty())
		canvas.text(Font::Text, HEAD, x + 6, field.y + 31, TAB_DIM, texts_.get("search_placeholder"));
	else if (ascii && std::equal(query_.begin(), query_.end(), first.begin(), [](char a, char b) { return a == (b >= 'A' && b <= 'Z' ? b + 32 : b); }))
		canvas.text(Font::Text, HEAD, x + 6, field.y + 31, TAB_DIM, first.substr(query_.size()), Align::Left, field.x + field.w - x - 24);
	draw_keys(canvas, LEFT, 196, keyboard_, !in_results_ && !covered(), leads_);

	const size_t count = std::min(results_.size(), SHOWN);
	const std::string title = query_.empty() ? texts_.get("search_suggestions")
		: results_.empty()					 ? texts_.get("search_none", { query_ })
		: results_.size() > SHOWN			 ? texts_.get("search_many", { std::to_string(SHOWN), std::to_string(results_.size()) })
											 : texts_.get("search_count", { std::to_string(results_.size()) });
	canvas.text(Font::Text, BODY, RESULTS + 6, 148, DIM, title, Align::Left, RIGHT - RESULTS);
	for (size_t i = 0; i < count; i++) {
		const Result &result = entries_[results_[i]];
		const Box row = { RESULTS, 194 + static_cast<float>(i) * RESULT_ROW, RIGHT - RESULTS, 66 };
		const float middle = row.y + row.h / 2;
		const bool here = in_results_ && i == result_, lit = here && !covered();
		const uint32_t ink = lit ? text_color_on(theme_.accent) : INK;
		if (here)
			canvas.fill(row, lit ? theme_.accent : raised(), 1, small_radius());
		const Box icon = { row.x + 12, middle - 24, 48, 48 };
		const Game *const game = result.kind <= Result::AnApp ? find(result.path) : nullptr;
		if (game) {
			cover(canvas, icon, *game, small_radius(), 0, false);
		} else {
			canvas.fill(icon, raised(), 1, small_radius());
			canvas.path_outline(ICON_SETTING, { icon.x + 11, icon.y + 11, 1.08f, 1.08f }, INK, 2);
		}
		canvas.text(Font::TextSemiBold, BODY, row.x + 78, middle, ink, result.name, Align::Left, 400);
		canvas.text(Font::Text, NOTE, row.x + row.w - 18, middle, lit ? ink : DIM, result.where, Align::Right, 230);
	}
}

} // namespace x360
