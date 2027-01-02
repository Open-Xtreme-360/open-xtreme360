// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "services/http.h"

// Over HTTPS, following redirects, with the site's certificate checked against Mozilla's list of authorities.
x360::HttpAnswer https_get(const x360::Get &get);
// The same, over plain HTTP too: for a server of the user's own, which may be at home.
x360::HttpAnswer web_get(const x360::Get &get);
// For one thread. It keeps the connection from one file to the next.
x360::Pull open_pull();
// The same, to send.
x360::Push open_push();
