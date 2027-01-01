// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/cover.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sys/stat.h>

#include <cJSON.h>

#include "core/file.h"
#include "core/files.h"
#include "core/package.h"
#include "services/http.h"
#include "stb_image.h"

namespace x360 {
namespace {

constexpr size_t FILE_BYTES_MAX = 8 << 20;
constexpr int SIDE_MAX = 4096, PIXELS_MAX = 4'000'000; // 16 MB while it's read
constexpr size_t IMAGES_MAX = 200;
constexpr const char *EXTENSIONS[] = { ".png", ".jpg", ".jpeg" };

struct Color {
	float r = 0, g = 0, b = 0, a = 0; // 0 to 255, multiplied by the alpha
};

struct Source {
	const uint8_t *pixels; // red, green, blue, alpha
	int width, height;

	void add(Color &to, int x, int y, float weight) const
	{
		const uint8_t *const p = pixels + 4 * (static_cast<size_t>(std::clamp(y, 0, height - 1)) * static_cast<size_t>(width)
			+ static_cast<size_t>(std::clamp(x, 0, width - 1)));
		const float alpha = p[3] * weight / 255;
		to.r += p[0] * alpha, to.g += p[1] * alpha, to.b += p[2] * alpha, to.a += p[3] * weight;
	}
	// The average of a rectangle, or between the four nearest pixels where it's smaller than one.
	Color sample(float left, float top, float right, float bottom) const
	{
		Color sum;
		if (right - left <= 1.5f && bottom - top <= 1.5f) {
			const float x = (left + right) / 2 - 0.5f, y = (top + bottom) / 2 - 0.5f, fx = x - std::floor(x), fy = y - std::floor(y);
			const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
			add(sum, ix, iy, (1 - fx) * (1 - fy));
			add(sum, ix + 1, iy, fx * (1 - fy));
			add(sum, ix, iy + 1, (1 - fx) * fy);
			add(sum, ix + 1, iy + 1, fx * fy);
			return sum;
		}
		const int x0 = static_cast<int>(left), x1 = std::max(x0 + 1, static_cast<int>(std::ceil(right)));
		const int y0 = static_cast<int>(top), y1 = std::max(y0 + 1, static_cast<int>(std::ceil(bottom)));
		const float weight = 1.0f / static_cast<float>((x1 - x0) * (y1 - y0));
		for (int y = y0; y < y1; y++) {
			for (int x = x0; x < x1; x++)
				add(sum, x, y, weight);
		}
		return sum;
	}
};

uint32_t pack(float r, float g, float b)
{
	const auto byte = [](float value) { return static_cast<uint32_t>(std::clamp(value + 0.5f, 0.0f, 255.0f)); };
	return 0xFF000000 | byte(r) << 16 | byte(g) << 8 | byte(b);
}

// Draws a part of the source over the image, stretched to the box.
void draw(Image &to, const Source &from, float left, float top, float width, float height, int x, int y, int w, int h)
{
	const float across = width / static_cast<float>(w), down = height / static_cast<float>(h);
	// As it is where nothing changes size, which is the store's wide pictures.
	if (across == 1 && down == 1 && left == std::floor(left) && top == std::floor(top)) {
		for (int row = 0; row < h; row++) {
			const uint8_t *p = from.pixels + 4 * (static_cast<size_t>(static_cast<int>(top) + row) * static_cast<size_t>(from.width) + static_cast<size_t>(left));
			uint32_t *out = &to.pixels[static_cast<size_t>(y + row) * static_cast<size_t>(to.width) + static_cast<size_t>(x)];
			for (int column = 0; column < w; column++, p += 4)
				*out++ = 0xFF000000 | static_cast<uint32_t>(p[0] * p[3] / 255) << 16 | static_cast<uint32_t>(p[1] * p[3] / 255) << 8 | static_cast<uint32_t>(p[2] * p[3] / 255);
		}
		return;
	}
	for (int row = 0; row < h; row++) {
		for (int column = 0; column < w; column++) {
			const float sx = left + static_cast<float>(column) * across, sy = top + static_cast<float>(row) * down;
			const Color c = from.sample(sx, sy, sx + across, sy + down);
			uint32_t &pixel = to.pixels[static_cast<size_t>(y + row) * static_cast<size_t>(to.width) + static_cast<size_t>(x + column)];
			const float rest = 1 - c.a / 255;
			pixel = pack(c.r + static_cast<float>(pixel >> 16 & 255) * rest, c.g + static_cast<float>(pixel >> 8 & 255) * rest,
				c.b + static_cast<float>(pixel & 255) * rest);
		}
	}
}

uint16_t to_565(const std::array<float, 3> &c)
{
	const auto part = [](float value, int most) { return static_cast<unsigned>(std::clamp(value * static_cast<float>(most) / 255 + 0.5f, 0.0f, static_cast<float>(most))); };
	return static_cast<uint16_t>(part(c[0], 31) << 11 | part(c[1], 63) << 5 | part(c[2], 31));
}

std::array<float, 3> from_565(uint16_t c)
{
	return { static_cast<float>(c >> 11) * 255 / 31, static_cast<float>(c >> 5 & 63) * 255 / 63, static_cast<float>(c & 31) * 255 / 31 };
}

// The two ends are the block's farthest colors along the line that fits them best.
void compress_block(const std::array<std::array<float, 3>, 16> &pixels, uint16_t *out)
{
	std::array<float, 3> mean = {}, axis = { 1, 1, 1 };
	for (const auto &p : pixels) {
		for (size_t c = 0; c < 3; c++)
			mean[c] += p[c] / 16;
	}
	float spread[3][3] = {};
	for (const auto &p : pixels) {
		for (size_t i = 0; i < 3; i++) {
			for (size_t j = 0; j < 3; j++)
				spread[i][j] += (p[i] - mean[i]) * (p[j] - mean[j]);
		}
	}
	for (int step = 0; step < 4; step++) {
		std::array<float, 3> next = {};
		for (size_t i = 0; i < 3; i++)
			next[i] = spread[i][0] * axis[0] + spread[i][1] * axis[1] + spread[i][2] * axis[2];
		const float length = std::max({ std::abs(next[0]), std::abs(next[1]), std::abs(next[2]) });
		if (length < 1e-3f)
			break;
		for (size_t i = 0; i < 3; i++)
			axis[i] = next[i] / length;
	}
	const float squared = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
	std::array<float, 16> along;
	for (size_t i = 0; i < 16; i++)
		along[i] = ((pixels[i][0] - mean[0]) * axis[0] + (pixels[i][1] - mean[1]) * axis[1] + (pixels[i][2] - mean[2]) * axis[2]) / squared;
	const auto [least, most] = std::minmax_element(along.begin(), along.end());
	const float inset = (*most - *least) / 32;
	const auto end = [&](float at) { return to_565({ mean[0] + axis[0] * at, mean[1] + axis[1] * at, mean[2] + axis[2] * at }); };
	uint16_t first = end(*most - inset), second = end(*least + inset);
	// Four colors rather than three needs the first to be the larger.
	if (first < second)
		std::swap(first, second);
	uint32_t choices = 0;
	if (first != second) {
		const auto a = from_565(first), b = from_565(second);
		const std::array<float, 3> line = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
		const float whole = line[0] * line[0] + line[1] * line[1] + line[2] * line[2];
		constexpr uint32_t CODES[] = { 0, 2, 3, 1 };
		for (size_t i = 0; i < 16; i++) {
			const float at = ((pixels[i][0] - a[0]) * line[0] + (pixels[i][1] - a[1]) * line[1] + (pixels[i][2] - a[2]) * line[2]) / whole;
			choices |= CODES[static_cast<size_t>(std::clamp(at * 3 + 0.5f, 0.0f, 3.0f))] << (2 * i);
		}
	}
	out[0] = first, out[1] = second;
	out[2] = static_cast<uint16_t>(choices), out[3] = static_cast<uint16_t>(choices >> 16);
}

bool is_image(const std::string &name)
{
	std::string low = name;
	std::transform(low.begin(), low.end(), low.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
	return !low.starts_with('.') && std::any_of(std::begin(EXTENSIONS), std::end(EXTENSIONS), [&](const char *end) { return low.ends_with(end); });
}

std::string folder_of(const std::string &path) { return path.substr(0, path.rfind('/') + 1); }

// Without a word in the console's log about each place where there's none.
bool is_there(const std::string &path)
{
	struct stat info;
	return stat(path.c_str(), &info) == 0;
}

std::string load_image(const std::string &path) { return is_there(path) ? load_file(path, FILE_BYTES_MAX) : ""; }

Bytes bytes_of(const std::string &file) { return Bytes(reinterpret_cast<const uint8_t *>(file.data()), file.size()); }

struct Pixels {
	std::unique_ptr<uint8_t, void (*)(void *)> data = { nullptr, stbi_image_free };
	int width = 0, height = 0;
};

Pixels decode(Bytes file)
{
	Pixels pixels;
	int channels = 0;
	const int bytes = static_cast<int>(file.size());
	if (!stbi_info_from_memory(file.data(), bytes, &pixels.width, &pixels.height, &channels) || pixels.width < 8 || pixels.height < 8
		|| pixels.width > SIDE_MAX || pixels.height > SIDE_MAX || pixels.width * pixels.height > PIXELS_MAX)
		return {};
	pixels.data.reset(stbi_load_from_memory(file.data(), bytes, &pixels.width, &pixels.height, &channels, 4));
	return pixels;
}

Image blank(Art art)
{
	const ArtSize size = size_of(art);
	return { size.width, size.height, std::vector<uint32_t>(static_cast<size_t>(size.width) * static_cast<size_t>(size.height)) };
}

std::optional<Image> make(Art art, const std::string &file, float banner = 0)
{
	if (file.empty())
		return std::nullopt;
	return art == Art::Cover ? make_cover(bytes_of(file), banner) : make_wide(bytes_of(file));
}

// The network's, kept as it came. An empty file says that there's none, so it isn't asked for again.
std::string kept_name(const std::string &covers_folder, const Game &game, Art art)
{
	return join_path(covers_folder, cover_name(game)) + (art == Art::Cover ? ".web" : ".wide");
}
constexpr float BANNER = 0.13f; // of the store's covers, on all of them

std::optional<Image> find_art(const std::string &covers_folder, const Game &game, Art art)
{
	const std::string own = join_path(covers_folder, cover_name(game)) + (art == Art::Cover ? "" : "-wide");
	for (const char *const extension : EXTENSIONS) {
		if (auto image = make(art, load_image(own + extension)))
			return image;
	}
	if (game.kind == GameKind::Folder) {
		for (const char *const extension : EXTENSIONS) {
			if (auto beside = make(art, load_image(folder_of(game.path) + (art == Art::Cover ? "cover" : "background") + extension)))
				return beside;
		}
	}
	return make(art, load_image(kept_name(covers_folder, game, art)), BANNER);
}

// The last resort, as it's 64 pixels wide.
std::optional<Image> package_icon(const Game &game)
{
	if (game.kind != GameKind::GameOnDemand && game.kind != GameKind::Arcade)
		return std::nullopt;
	std::vector<uint8_t> header(PACKAGE_HEADER_BYTES);
	const std::unique_ptr<FILE, int (*)(FILE *)> file(fopen(game.path.c_str(), "rb"), fclose);
	if (!file)
		return std::nullopt;
	header.resize(fread(header.data(), 1, header.size(), file.get()));
	const auto package = read_package(header);
	return package && !package->thumbnail.empty() ? make_cover(package->thumbnail) : std::nullopt;
}

bool has_own_id(const Game &game)
{
	// Homebrew often has no title ID, or shares one of these with others.
	constexpr uint32_t SHARED = 0xF0000000;
	return game.title_id && game.title_id < SHARED;
}

} // namespace

std::optional<Image> make_wide(Bytes file)
{
	const Pixels pixels = decode(file);
	if (!pixels.data)
		return std::nullopt;
	Image image = blank(Art::Wide);
	const float shape = static_cast<float>(image.width) / static_cast<float>(image.height);
	const float width = static_cast<float>(pixels.width), height = static_cast<float>(pixels.height);
	const float w = std::min(width, height * shape), h = std::min(height, width / shape);
	draw(image, { pixels.data.get(), pixels.width, pixels.height }, (width - w) / 2, (height - h) / 2, w, h, 0, 0, image.width, image.height);
	return image;
}

std::optional<Image> make_cover(Bytes file, float banner)
{
	const Pixels pixels = decode(file);
	if (!pixels.data)
		return std::nullopt;
	const int width = pixels.width, height = pixels.height;
	const Source source = { pixels.data.get(), width, height };
	Image cover = blank(Art::Cover);
	const int across = cover.width, down = cover.height;
	const float form = static_cast<float>(across) / static_cast<float>(down);
	// By the whole file, as the network's are read back without knowing which site they came from.
	const float shape = static_cast<float>(width) / static_cast<float>(height);
	const bool box = shape > 1.4f && shape < 1.56f;
	const float top = box ? 0 : banner * static_cast<float>(height);
	float left = 0, wide = static_cast<float>(width), tall = static_cast<float>(height) - top;
	if (box) {
		// A box's back, spine and front, side by side.
		constexpr float FRONT = 0.47f;
		left = wide * (1 - FRONT);
		wide *= FRONT;
	}
	if (const float now = wide / tall; now > 0.6f && now < 0.9f) {
		const float w = std::min(wide, tall * form), h = std::min(tall, wide / form);
		draw(cover, source, left + (wide - w) / 2, top + (tall - h) / 2, w, h, 0, 0, across, down);
		return cover;
	}
	// Dark, so that the icon and any text over it stand out.
	Color mean = source.sample(0, 0, wide, tall);
	const float alpha = std::max(1.0f, mean.a) / 255, tone = 110 / std::max(110.0f, std::max({ mean.r, mean.g, mean.b }) / alpha) / alpha;
	for (int y = 0; y < down; y++) {
		const float light = tone * (1 - 0.55f * static_cast<float>(y) / static_cast<float>(down));
		std::fill_n(cover.pixels.begin() + static_cast<std::ptrdiff_t>(y) * across, across, pack(mean.r * light, mean.g * light, mean.b * light));
	}
	constexpr float ROOM = 288, ENLARGED = 3;
	const float scale = std::min(ENLARGED, ROOM / std::max(wide, tall));
	const int w = std::max(1, static_cast<int>(wide * scale)), h = std::max(1, static_cast<int>(tall * scale));
	draw(cover, source, left, top, wide, tall, (across - w) / 2, (down - h) * 45 / 100, w, h);
	return cover;
}

std::vector<std::vector<uint16_t>> compress(const Image &image, int levels)
{
	std::vector<std::vector<uint16_t>> out;
	Image now = image;
	for (int level = 0; level < levels; level++) {
		if (level) {
			Image half = { now.width / 2, now.height / 2, {} };
			half.pixels.reserve(static_cast<size_t>(half.width) * static_cast<size_t>(half.height));
			for (int y = 0; y < half.height; y++) {
				for (int x = 0; x < half.width; x++) {
					const uint32_t *const p = &now.pixels[static_cast<size_t>(2 * y) * static_cast<size_t>(now.width) + static_cast<size_t>(2 * x)];
					const uint32_t four[] = { p[0], p[1], p[now.width], p[now.width + 1] };
					uint32_t mean = 0;
					for (int shift = 0; shift < 32; shift += 8) {
						uint32_t sum = 2;
						for (const uint32_t pixel : four)
							sum += pixel >> shift & 255;
						mean |= sum / 4 << shift;
					}
					half.pixels.push_back(mean);
				}
			}
			now = std::move(half);
		}
		std::vector<uint16_t> &blocks = out.emplace_back(static_cast<size_t>(now.width / 4) * static_cast<size_t>(now.height / 4) * 4);
		uint16_t *to = blocks.data();
		for (int y = 0; y + 4 <= now.height; y += 4) {
			for (int x = 0; x + 4 <= now.width; x += 4, to += 4) {
				std::array<std::array<float, 3>, 16> block;
				for (int i = 0; i < 16; i++) {
					const uint32_t p = now.pixels[static_cast<size_t>(y + i / 4) * static_cast<size_t>(now.width) + static_cast<size_t>(x + i % 4)];
					block[static_cast<size_t>(i)] = { static_cast<float>(p >> 16 & 255), static_cast<float>(p >> 8 & 255), static_cast<float>(p & 255) };
				}
				compress_block(block, to);
			}
		}
	}
	return out;
}

std::string cover_name(const Game &game)
{
	char name[16];
	if (has_own_id(game)) {
		snprintf(name, sizeof name, "%08X", static_cast<unsigned>(game.title_id));
		return name;
	}
	uint32_t hash = 2166136261;
	for (const char c : game.path)
		hash = (hash ^ static_cast<uint8_t>(c)) * 16777619;
	snprintf(name, sizeof name, "app-%08X", static_cast<unsigned>(hash));
	return name;
}

std::vector<std::string> list_images(const std::vector<std::string> &folders)
{
	std::vector<std::string> images;
	for (const std::string &folder : folders) {
		for (const FileEntry &entry : list_entries(folder)) {
			if (!entry.folder && is_image(entry.name) && images.size() < IMAGES_MAX)
				images.push_back(join_path(folder, entry.name));
		}
	}
	return images;
}

bool set_cover(const std::string &covers_folder, const Game &game, const std::string &image)
{
	const std::string own = join_path(covers_folder, cover_name(game));
	std::string file;
	if (!image.empty()) {
		file = load_file(image, FILE_BYTES_MAX);
		if (!make(Art::Cover, file))
			return false;
	}
	for (const char *const extension : EXTENSIONS)
		(void)remove((own + extension).c_str());
	if (image.empty()) {
		// Worth asking the network again.
		for (const Art art : { Art::Cover, Art::Wide }) {
			if (const std::string kept = kept_name(covers_folder, game, art); load_file(kept, FILE_BYTES_MAX).empty())
				(void)remove(kept.c_str());
		}
	}
	// The content says what it is, not the extension.
	return image.empty() || save_file(own + ".png", file).saved;
}

CoverLoader::CoverLoader(std::string covers_folder, void (*on_start)(), ArtSource source)
	: folder_(std::move(covers_folder)), source_(std::move(source)), thread_([this, on_start] { run(on_start); })
{
}

CoverLoader::~CoverLoader()
{
	{
		const std::lock_guard lock(mutex_);
		stop_ = true;
	}
	wake_.notify_one();
	thread_.join();
}

void CoverLoader::go_online()
{
	{
		const std::lock_guard lock(mutex_);
		if (online_from_ != std::chrono::steady_clock::time_point::max())
			return;
		online_from_ = std::chrono::steady_clock::now();
	}
	wake_.notify_one();
}

void CoverLoader::want(const Game &game, Art art)
{
	{
		const std::lock_guard lock(mutex_);
		wanted_.push_back({ game, art, 0 });
	}
	wake_.notify_one();
}

std::optional<Cover> CoverLoader::take()
{
	if (!any_ready_.load(std::memory_order_acquire))
		return std::nullopt;
	const std::lock_guard lock(mutex_);
	Cover cover = std::move(ready_.back());
	ready_.pop_back();
	any_ready_.store(!ready_.empty(), std::memory_order_relaxed);
	return cover;
}

constexpr int OK = 200, NOT_FOUND = 404;
constexpr int TRIES = 3;
constexpr std::chrono::seconds RETRY(5);

std::string best_cover(std::string_view text)
{
	const std::unique_ptr<cJSON, decltype(&cJSON_Delete)> json(cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete);
	std::string best;
	std::pair<int, int> best_rank = { -1, -1 };
	const cJSON *one;
	cJSON_ArrayForEach(one, cJSON_GetObjectItemCaseSensitive(json.get(), "Covers")) {
		const auto get = [&](const char *name) {
			const cJSON *const value = cJSON_GetObjectItemCaseSensitive(one, name);
			return std::string(cJSON_IsString(value) ? value->valuestring : "");
		};
		const std::string id = get("CoverID");
		const std::pair<int, int> rank = { get("Official") == "1", atoi(get("Rating").c_str()) };
		if (!id.empty() && id.find_first_not_of("0123456789") == std::string::npos && rank > best_rank) {
			best = id;
			best_rank = rank;
		}
	}
	return best;
}

HttpAnswer CoverLoader::unity_cover(const std::string &id) const
{
	constexpr size_t LIST_BYTES_MAX = 512 * 1024;
	const HttpAnswer list = source_.fetch({ "https://xboxunity.net/Resources/Lib/CoverInfo.php?titleid=" + id, LIST_BYTES_MAX, &stop_ });
	if (list.status != OK)
		return { list.status, "" };
	const std::string best = best_cover(list.body);
	if (best.empty())
		return { NOT_FOUND, "" };
	std::string folder = id;
	std::transform(folder.begin(), folder.end(), folder.begin(), [](unsigned char c) { return static_cast<char>(toupper(c)); });
	return source_.fetch({ "https://assets.xboxunity.net/web/Covers/" + folder + "/" + best + "/Cover.jpg", FILE_BYTES_MAX, &stop_ });
}

Cover CoverLoader::prepare(const Wanted &wanted, bool online)
{
	constexpr const char *STORE = "/content/images/66acd000-77fe-1000-9115-d802";
	const auto &[game, art, tries] = wanted;
	std::optional<Image> image;
	if (online) {
		char id[9];
		snprintf(id, sizeof id, "%08x", static_cast<unsigned>(game.title_id));
		HttpAnswer answer;
		if (art == Art::Cover && source_.fetch) {
			answer = unity_cover(id);
			if (answer.status == OK)
				image = make(art, answer.body);
		}
		const bool unreachable = !image && art == Art::Cover && source_.fetch && answer.status == 0;
		if (!image) {
			answer = http_get(source_.host, source_.port, std::string(STORE) + id + (art == Art::Cover ? "/1033/boxartlg.jpg" : "/background.jpg"),
				FILE_BYTES_MAX, &stop_);
			if (answer.status == OK)
				image = make(art, answer.body, BANNER);
		}
		if (image || (answer.status == NOT_FOUND && !unreachable)) {
			(void)mkdir(folder_.c_str(), 0777);
			(void)save_file(kept_name(folder_, game, art), image ? answer.body : "");
		} else if ((answer.status == 0 || unreachable) && tries + 1 < TRIES) {
			wanted_online_.insert(wanted_online_.begin(), { game, art, tries + 1 });
			const std::lock_guard lock(mutex_);
			online_from_ = std::chrono::steady_clock::now() + RETRY;
		}
	} else {
		image = find_art(folder_, game, art);
	}
	const bool look_online = !online && !image && !source_.host.empty() && has_own_id(game) && !is_there(kept_name(folder_, game, art));
	if (!image && !look_online && art == Art::Cover)
		image = package_icon(game);
	Cover cover = { game.path, art, {}, 0 };
	if (image)
		cover.levels = compress(*image, size_of(art).levels);
	else if (look_online)
		wanted_online_.push_back(wanted);
	return cover;
}

void CoverLoader::run(void (*on_start)())
{
	if (on_start)
		on_start();
	std::unique_lock lock(mutex_);
	while (true) {
		const auto may_go = [this] { return !wanted_online_.empty() && std::chrono::steady_clock::now() >= online_from_; };
		while (!stop_ && wanted_.empty() && !may_go()) {
			if (wanted_online_.empty() || online_from_ == std::chrono::steady_clock::time_point::max())
				wake_.wait(lock);
			else
				wake_.wait_until(lock, online_from_);
		}
		if (stop_)
			return;
		// Only this thread touches the ones for the network.
		const bool online = wanted_.empty();
		std::vector<Wanted> &from = online ? wanted_online_ : wanted_;
		const Wanted wanted = std::move(from.back());
		from.pop_back();
		lock.unlock();
		const auto began = std::chrono::steady_clock::now();
		Cover cover = prepare(wanted, online);
		cover.milliseconds = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count());
		lock.lock();
		ready_.push_back(std::move(cover));
		any_ready_.store(true, std::memory_order_release);
	}
}

} // namespace x360
