// SPDX-License-Identifier: GPL-3.0-or-later
#include "pad/models.h"

#include <algorithm>

namespace x360 {

namespace {

struct Model {
	uint32_t model;
	std::string_view name;
};

constexpr Model MODELS[] = {
#include "pad/models.inc"
};
static_assert(std::ranges::is_sorted(MODELS, {}, &Model::model));

constexpr uint32_t ANY_PRODUCT = 0xFFFF;

} // namespace

std::string_view pad_name(uint32_t model)
{
	for (const uint32_t wanted : { model, model | ANY_PRODUCT }) {
		const auto *const found = std::ranges::lower_bound(MODELS, wanted, {}, &Model::model);
		if (found != std::end(MODELS) && found->model == wanted)
			return found->name;
	}
	return "USB";
}

} // namespace x360
