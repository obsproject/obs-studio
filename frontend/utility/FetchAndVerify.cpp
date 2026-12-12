#include "FetchAndVerify.hpp"

#include <OBSApp.hpp>
#include <utility/RemoteTextThread.hpp>
#include <utility/crypto-helpers.hpp>
#include <utility/platform.hpp>
#include <utility/update-helpers.hpp>

#include <QByteArray>
#include <QRandomGenerator>
#include <QString>
#include <blake2.h>
#include <mldsa_native.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string_view>
#include <utility>

namespace {

constexpr size_t kHashReadBufferSize = 65536;
constexpr size_t kBlake2HashLength = 20;

bool QuickWriteFile(const char *file, const std::string &data)
try {
	std::ofstream fileStream(std::filesystem::u8path(file), std::ios::binary);
	if (fileStream.fail()) {
		throw strprintf("Failed to open file '%s': %s", file, strerror(errno));
	}

	fileStream.write(data.data(), data.size());
	if (fileStream.fail()) {
		throw strprintf("Failed to write file '%s': %s", file, strerror(errno));
	}

	return true;

} catch (std::string &text) {
	blog(LOG_WARNING, "%s: %s", __FUNCTION__, text.c_str());
	return false;
}

bool QuickReadFile(const char *file, std::string &data)
try {
	std::ifstream fileStream(std::filesystem::u8path(file), std::ios::binary);
	if (!fileStream.is_open() || fileStream.fail()) {
		throw strprintf("Failed to open file '%s': %s", file, strerror(errno));
	}

	fileStream.seekg(0, fileStream.end);
	size_t size = fileStream.tellg();
	fileStream.seekg(0);

	data.resize(size);
	fileStream.read(&data[0], size);

	if (fileStream.fail()) {
		throw strprintf("Failed to read file '%s': %s", file, strerror(errno));
	}

	return true;

} catch (std::string &text) {
	blog(LOG_WARNING, "%s: %s", __FUNCTION__, text.c_str());
	return false;
}

bool CalculateFileHash(const char *path, uint8_t *hash)
try {
	blake2b_state blake2{};

	if (blake2b_init(&blake2, kBlake2HashLength) != 0) {
		return false;
	}

	std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
	if (!file.is_open() || file.fail()) {
		return false;
	}

	char buf[kHashReadBufferSize] = {};

	for (;;) {
		file.read(buf, kHashReadBufferSize);
		size_t read = file.gcount();
		if (blake2b_update(&blake2, &buf, read) != 0) {
			return false;
		}
		if (file.eof()) {
			break;
		}
	}

	if (blake2b_final(&blake2, hash, kBlake2HashLength) != 0) {
		return false;
	}

	return true;

} catch (std::string &text) {
	blog(LOG_DEBUG, "%s: %s", __FUNCTION__, text.c_str());
	return false;
}

void GenerateGUID(std::string &guid)
{
	constexpr std::string_view kAlphabet = "0123456789abcdef";
	QRandomGenerator *rng = QRandomGenerator::system();

	guid.resize(40);

	for (char &character : guid) {
		character = kAlphabet[rng->bounded(0, 16)];
	}
}

std::string GetProgramGUID()
{
	static std::mutex guidMutex;
	std::lock_guard<std::mutex> lock(guidMutex);

	// NOTE: this is an arbitrary random number that we use to count the
	// number of unique OBS installations and is not associated with any
	// kind of identifiable information

	std::string guid;

	const char *existingGuid = config_get_string(App()->GetAppConfig(), "General", "InstallGUID");
	if (existingGuid) {
		guid = existingGuid;
	}

	if (guid.empty()) {
		GenerateGUID(guid);

		if (!guid.empty()) {
			config_set_string(App()->GetAppConfig(), "General", "InstallGUID", guid.c_str());
		}
	}

	return guid;
}

void LoadPublicKey(const char *fileName, std::string &pubkey)
{
	std::string pubkeyFilePath;

	if (!GetDataFilePath(fileName, pubkeyFilePath)) {
		throw std::string("Could not find OBS public key file!");
	}
	if (!QuickReadFile(pubkeyFilePath.c_str(), pubkey)) {
		throw std::string("Could not read OBS public key file!");
	}
}

bool CheckMLDSASignature(const char *name, const std::string &data, const std::string &signature)
try {
	static std::mutex pubkeyMutex;
	static std::string obsPubKey;

	if (signature.size() != MLDSA_BYTES(MLD_CONFIG_PARAMETER_SET)) {
		throw strprintf("Invalid ML-DSA signature size for %s: %zu", name, signature.size());
	}

	std::scoped_lock lock(pubkeyMutex);
	if (obsPubKey.empty()) {
		std::string loadedKey;

		LoadPublicKey("OBSPublicMLDSAKey.bin", loadedKey);

		if (loadedKey.size() != MLDSA_PUBLICKEYBYTES(MLD_CONFIG_PARAMETER_SET)) {
			throw strprintf("Invalid ML-DSA OBS public key size: %zu", loadedKey.size());
		}

		obsPubKey = std::move(loadedKey);
	}

	if (mldsa_verify(reinterpret_cast<const uint8_t *>(signature.data()),
			 reinterpret_cast<const uint8_t *>(data.data()), data.size(),
			 reinterpret_cast<const uint8_t *>(name), strlen(name),
			 reinterpret_cast<const uint8_t *>(obsPubKey.data())) != 0) {
		throw strprintf("ML-DSA Signature check failed for %s", name);
	}

	return true;

} catch (std::string &text) {
	blog(LOG_WARNING, "%s: %s", __FUNCTION__, text.c_str());
	return false;
}

bool CheckRSASignature(const char *name, const std::string &data, const std::string &hexSig)
try {
	static std::mutex pubkeyMutex;
	static std::string obsPubKey;

	if (hexSig.empty() || hexSig.length() > 0xFFFF || (hexSig.length() & 1) != 0) {
		throw strprintf("Missing or invalid RSA signature for %s: %s", name, hexSig.c_str());
	}

	std::scoped_lock lock(pubkeyMutex);
	if (obsPubKey.empty()) {
		LoadPublicKey("OBSPublicRSAKey.pem", obsPubKey);
	}

	// Convert hex string to bytes
	auto signature = QByteArray::fromHex(hexSig.data());

	if (!VerifySignature(reinterpret_cast<const uint8_t *>(obsPubKey.data()), obsPubKey.size(),
			     reinterpret_cast<const uint8_t *>(data.data()), data.size(),
			     reinterpret_cast<const uint8_t *>(signature.data()), signature.size())) {
		throw strprintf("RSA Signature check failed for %s", name);
	}

	return true;

} catch (std::string &text) {
	blog(LOG_WARNING, "%s: %s", __FUNCTION__, text.c_str());
	return false;
}

} // namespace

bool FetchAndVerifyFile(const char *name, const char *file, const char *url, std::string *out,
			const std::vector<std::string> &extraHeaders)
{
	long responseCode = 0;
	std::vector<std::string> headers;
	std::string error;
	std::string legacySignature;
	std::string mldsaSignature;
	std::string data;
	uint8_t fileHash[kBlake2HashLength] = {};
	bool success = false;

	BPtr<char> filePath = GetAppConfigPathPtr(file);

	if (!extraHeaders.empty()) {
		headers.insert(headers.end(), extraHeaders.begin(), extraHeaders.end());
	}

	// Get the hash of the file so we can do an If-None-Match request
	if (CalculateFileHash(filePath, fileHash)) {
		auto hash = QByteArray::fromRawData(reinterpret_cast<const char *>(fileHash), kBlake2HashLength);

		QString header = "If-None-Match: " + hash.toHex();
		headers.push_back(header.toStdString());
	}

	std::string guid = GetProgramGUID();

	if (!guid.empty()) {
		std::string header = "X-OBS2-GUID: " + guid;
		headers.push_back(std::move(header));
	}

	// Fetch the requested file and its signature from the header (if it exists).
	success = GetRemoteFile(url, data, error, &responseCode, nullptr, "", nullptr, headers, &legacySignature);

	if (!success || (responseCode != 200 && responseCode != 304)) {
		if (responseCode == 404) {
			return false;
		}

		throw strprintf("Failed to fetch %s file: %s", name, error.c_str());
	}

	// On a successful new download (not a 304), verify the signature of the new file.
	if (responseCode == 200) {
		// Fetch and verify ML-DSA signature if it exists
		std::string signatureUrl = std::string(url) + ".mldsa-sig";
		long signatureResponseCode = 0;
		if (GetRemoteFile(signatureUrl.c_str(), mldsaSignature, error, &signatureResponseCode) &&
		    signatureResponseCode == 200) {
			if (!CheckMLDSASignature(name, data, mldsaSignature)) {
				throw strprintf("Invalid %s ML-DSA signature", name);
			}

			// So we can verify it's working, can be removed in a future version
			blog(LOG_INFO, "Valid ML-DSA signature for %s", name);
		} else {
			// Verify legacy RSA signature (to be removed in a future version)
			blog(LOG_WARNING, "No ML-DSA signature found for %s, falling back to legacy RSA signature",
			     name);

			success = CheckRSASignature(name, data, legacySignature);
			if (!success) {
				throw strprintf("Invalid %s RSA signature", name);
			}
		}
	}

	// Write any new file and give the caller the data if they want it.
	if (responseCode == 200) {
		if (!QuickWriteFile(filePath, data)) {
			throw strprintf("Could not write file '%s'", filePath.Get());
		}
	} else if (out) {
		if (!QuickReadFile(filePath, data)) {
			throw strprintf("Could not read file '%s'", filePath.Get());
		}
	}

	if (out) {
		*out = data;
	}

	return true;
}
