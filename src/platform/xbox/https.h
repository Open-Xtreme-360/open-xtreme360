// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "services/http.h"

// Over HTTPS, following redirects, with the site's certificate checked against Mozilla's list of authorities.
x360::HttpAnswer https_get(const x360::Get &get);
