#pragma once

#include <string>
#include <vector>

bool FetchAndVerifyFile(const char *name, const char *file, const char *url, std::string *out,
			const std::vector<std::string> &extraHeaders = std::vector<std::string>());
