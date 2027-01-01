// SPDX-License-Identifier: GPL-3.0-or-later
// Serves two folders for tests/test_ftp.py until its input closes.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "services/ftp.h"

int main(int argc, char **argv)
{
	if (argc != 4)
		return 2;
	x360::FtpServer server({
		.account = { "xtreme", "secret-1" },
		.drives = { { "Hdd1", std::string(argv[2]) + "/" }, { "OnBoardMU", std::string(argv[3]) + "/" }, { "Usb0", "/nowhere/" } },
		.port = static_cast<uint16_t>(atoi(argv[1])),
		.site = [](std::string_view command) { return command == "RESTART" ? std::optional<std::string>("OK") : std::nullopt; },
	});
	while (getchar() != EOF)
		;
	return 0;
}
