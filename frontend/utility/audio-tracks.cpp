#include "audio-tracks.hpp"

#include <string_view>

namespace {

std::string makeTrackConfigKey(size_t trackIdx, std::string_view suffix)
{
	constexpr std::string_view prefix = "Track";
	const std::string number = std::to_string(trackIdx + 1);

	std::string key;
	key.reserve(prefix.size() + number.size() + suffix.size());
	key.append(prefix).append(number).append(suffix);

	return key;
}

} // namespace

std::string getTrackBitrateConfigKey(size_t trackIdx)
{
	return makeTrackConfigKey(trackIdx, "Bitrate");
}

std::string getTrackNameConfigKey(size_t trackIdx)
{
	return makeTrackConfigKey(trackIdx, "Name");
}
