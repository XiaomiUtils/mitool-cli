module;

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <openssl/bio.h>
#include <openssl/buffer.h>
#include <openssl/evp.h>

#ifdef _WIN32
#undef min
#undef max
#endif

module mitool.services.firmware;

import mitool.core.error;
import mitool.core.types;
import mitool.utils.version_parser;
import mitool.utils.hash_verifier;

using Json = nlohmann::json;

namespace {

constexpr const char *kMiuiOtaUrl =
    "https://update.miui.com/updates/miotaV3.php";
constexpr std::size_t kMaxResponseSize = 8 * 1024 * 1024;
constexpr int kAesBlockSize = 16;

constexpr std::array<unsigned char, 16> kMiuiCryptoKey = {
    0x6D, 0x69, 0x75, 0x69, 0x6F, 0x74, 0x61, 0x76,
    0x61, 0x6C, 0x69, 0x64, 0x65, 0x64, 0x31, 0x31};
constexpr std::array<unsigned char, 16> kMiuiCryptoIv = {
    0x30, 0x31, 0x30, 0x32, 0x30, 0x33, 0x30, 0x34,
    0x30, 0x35, 0x30, 0x36, 0x30, 0x37, 0x30, 0x38};

const Json kRequestTemplate = {
    {"a", 0},
    {"c", ""},
    {"b", "F"},
    {"d", ""},
    {"g", "00000000000000000000000000000000"},
    {"i", "0000000000000000000000000000000000000000000000000000000000000000"},
    {"isR", "0"},
    {"f", "1"},
    {"l", "en_US"},
    {"n", ""},
    {"sys", "0"},
    {"unlock", "0"},
    {"r", "CN"},
    {"sn", "0x00000000"},
    {"v", ""},
    {"bv", ""},
    {"id", ""}};

using mitool::core::Error;
using mitool::core::ErrorCode;
using mitool::core::Result;

std::unexpected<Error> makeError(ErrorCode code, std::string message) {
  return std::unexpected(Error{code, std::move(message)});
}

// ---------------------------------------------------------------------------
// Crypto: base64 + AES-128-CBC
// ---------------------------------------------------------------------------

using BioChain = std::unique_ptr<BIO, decltype(&BIO_free_all)>;
using CipherContext =
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;

Result<std::vector<unsigned char>> base64Decode(std::string_view text) {
  if (text.empty()) {
    return makeError(ErrorCode::CryptoError, "base64Decode: empty input");
  }

  BIO *mem = BIO_new_mem_buf(text.data(), static_cast<int>(text.size()));
  BIO *b64 = BIO_new(BIO_f_base64());
  if (!mem || !b64) {
    BIO_free(mem);
    BIO_free(b64);
    return makeError(ErrorCode::CryptoError,
                     "base64Decode: failed to create BIO");
  }

  BIO_set_flags(b64, BIO_FLAGS_BASE64_NO_NL);
  BIO_push(b64, mem);
  const BioChain chain(b64, &BIO_free_all);

  std::vector<unsigned char> buffer(text.size());
  int totalLen = 0;
  while (true) {
    const int len = BIO_read(b64, buffer.data() + totalLen,
                             static_cast<int>(buffer.size()) - totalLen);
    if (len <= 0) {
      break;
    }
    totalLen += len;
  }

  buffer.resize(static_cast<std::size_t>(totalLen));
  return buffer;
}

Result<std::string> base64Encode(const std::vector<unsigned char> &data) {
  BIO *b64 = BIO_new(BIO_f_base64());
  BIO *mem = BIO_new(BIO_s_mem());
  if (!mem || !b64) {
    BIO_free(mem);
    BIO_free(b64);
    return makeError(ErrorCode::CryptoError,
                     "base64Encode: failed to create BIO");
  }

  BIO_set_flags(b64, BIO_FLAGS_BASE64_NO_NL);
  BIO_push(b64, mem);
  const BioChain chain(b64, &BIO_free_all);

  if (BIO_write(b64, data.data(), static_cast<int>(data.size())) <= 0 ||
      BIO_flush(b64) != 1) {
    return makeError(ErrorCode::CryptoError, "base64Encode: write failed");
  }

  BUF_MEM *bufferPtr = nullptr;
  BIO_get_mem_ptr(mem, &bufferPtr);
  if (!bufferPtr) {
    return makeError(ErrorCode::CryptoError,
                     "base64Encode: failed to read BIO buffer");
  }
  return std::string(bufferPtr->data, bufferPtr->length);
}

Result<std::vector<unsigned char>> aes128cbcEncrypt(std::string_view data) {
  const CipherContext ctx(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
  if (!ctx) {
    return makeError(ErrorCode::CryptoError,
                     "aes128cbcEncrypt: failed to create context");
  }

  if (EVP_EncryptInit_ex(ctx.get(), EVP_aes_128_cbc(), nullptr,
                         kMiuiCryptoKey.data(), kMiuiCryptoIv.data()) != 1) {
    return makeError(ErrorCode::CryptoError,
                     "aes128cbcEncrypt: initialization error");
  }

  std::vector<unsigned char> ciphertext(data.size() + kAesBlockSize);
  int outLen1 = 0;
  int outLen2 = 0;

  if (EVP_EncryptUpdate(ctx.get(), ciphertext.data(), &outLen1,
                        reinterpret_cast<const unsigned char *>(data.data()),
                        static_cast<int>(data.size())) != 1) {
    return makeError(ErrorCode::CryptoError,
                     "aes128cbcEncrypt: encryption error (Update)");
  }

  if (EVP_EncryptFinal_ex(ctx.get(), ciphertext.data() + outLen1, &outLen2) !=
      1) {
    return makeError(ErrorCode::CryptoError,
                     "aes128cbcEncrypt: encryption error (Final)");
  }

  ciphertext.resize(static_cast<std::size_t>(outLen1 + outLen2));
  return ciphertext;
}

Result<std::string> aes128cbcDecrypt(const std::vector<unsigned char> &data) {
  const CipherContext ctx(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
  if (!ctx) {
    return makeError(ErrorCode::CryptoError,
                     "aes128cbcDecrypt: failed to create context");
  }

  if (EVP_DecryptInit_ex(ctx.get(), EVP_aes_128_cbc(), nullptr,
                         kMiuiCryptoKey.data(), kMiuiCryptoIv.data()) != 1) {
    return makeError(ErrorCode::CryptoError,
                     "aes128cbcDecrypt: initialization error");
  }

  std::vector<unsigned char> plaintext(data.size() + kAesBlockSize);
  int outLen1 = 0;
  int outLen2 = 0;

  if (EVP_DecryptUpdate(ctx.get(), plaintext.data(), &outLen1, data.data(),
                        static_cast<int>(data.size())) != 1) {
    return makeError(ErrorCode::CryptoError,
                     "aes128cbcDecrypt: decryption error (Update)");
  }

  if (EVP_DecryptFinal_ex(ctx.get(), plaintext.data() + outLen1, &outLen2) !=
      1) {
    return makeError(
        ErrorCode::CryptoError,
        "aes128cbcDecrypt: decryption error (Final) - invalid key/IV?");
  }

  return std::string(plaintext.begin(), plaintext.begin() + outLen1 + outLen2);
}

// ---------------------------------------------------------------------------
// HTTP (libcurl)
// ---------------------------------------------------------------------------

using CurlHandle = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;
using CurlString = std::unique_ptr<char, decltype(&curl_free)>;

class CurlHeaders {
public:
  CurlHeaders() = default;
  CurlHeaders(const CurlHeaders &) = delete;
  CurlHeaders &operator=(const CurlHeaders &) = delete;

  ~CurlHeaders() {
    if (list_) {
      curl_slist_free_all(list_);
    }
  }

  void append(const char *value) {
    if (curl_slist *next = curl_slist_append(list_, value)) {
      list_ = next;
    }
  }

  curl_slist *get() const { return list_; }

private:
  curl_slist *list_ = nullptr;
};

void configureHttp(CURL *curl) {
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 12L);
  curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  const char *bundle = std::getenv("CURL_CA_BUNDLE");
  if (!bundle || !*bundle) {
    bundle = std::getenv("SSL_CERT_FILE");
  }
  if (bundle && *bundle) {
    curl_easy_setopt(curl, CURLOPT_CAINFO, bundle);
  }
#ifdef _WIN32
  else {
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS,
                     static_cast<long>(CURLSSLOPT_NATIVE_CA));
  }
#endif
}

Result<void> perform(CURL *curl) {
  const auto status = curl_easy_perform(curl);
  long http = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http);
  if (status != CURLE_OK && http == 0) {
    return makeError(ErrorCode::NetworkError, curl_easy_strerror(status));
  }
  if (status != CURLE_OK || http != 200) {
    return makeError(ErrorCode::NetworkError,
                     std::format("HTTP {}: {}", http,
                                 status == CURLE_OK
                                     ? "unexpected status"
                                     : curl_easy_strerror(status)));
  }
  return {};
}

std::size_t writeToString(char *contents, std::size_t size, std::size_t nmemb,
                          void *userp) {
  auto &response = *static_cast<std::string *>(userp);
  const auto bytes = size * nmemb;
  if (bytes > kMaxResponseSize - response.size()) {
    return 0;
  }
  try {
    response.append(contents, bytes);
    return bytes;
  } catch (...) {
    return 0;
  }
}

std::size_t writeToStream(char *contents, std::size_t size, std::size_t nmemb,
                          void *userp) {
  auto *stream = static_cast<std::ofstream *>(userp);
  const std::size_t writeSize = size * nmemb;
  stream->write(static_cast<const char *>(contents),
                static_cast<std::streamsize>(writeSize));
  return stream->good() ? writeSize : 0;
}

int reportProgress(void *clientp, curl_off_t dlTotal, curl_off_t dlNow,
                   curl_off_t /*ulTotal*/, curl_off_t /*ulNow*/) {
  const auto *callback =
      static_cast<const mitool::services::ProgressCallback *>(clientp);
  if (callback && *callback) {
    try {
      (*callback)(dlNow, dlTotal);
    } catch (...) {
      return 1;
    }
  }
  return 0;
}

Result<std::string> requestForUpdate(const std::string &requestData,
                                     bool validation = false) {
  auto encrypted = aes128cbcEncrypt(requestData);
  if (!encrypted) {
    return std::unexpected(encrypted.error());
  }
  auto encoded = base64Encode(*encrypted);
  if (!encoded) {
    return std::unexpected(encoded.error());
  }

  const CurlHandle curl(curl_easy_init(), &curl_easy_cleanup);
  if (!curl) {
    return makeError(ErrorCode::NetworkError,
                     "Failed to initialise curl handle");
  }

  const CurlString escaped(
      curl_easy_escape(curl.get(), encoded->c_str(),
                       static_cast<int>(encoded->length())),
      &curl_free);
  if (!escaped) {
    return makeError(ErrorCode::NetworkError, "curl_easy_escape failed");
  }
  const std::string postData = std::format("q={}&t=&s=1", escaped.get());

  CurlHeaders headers;
  headers.append("clientId: MITUNES");
  headers.append("Connection: Keep-Alive");
  headers.append("Accept-Encoding: identity");
  headers.append("Content-Type: application/x-www-form-urlencoded");

  std::string response;
  configureHttp(curl.get());
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, 35L);
  curl_easy_setopt(curl.get(), CURLOPT_URL, kMiuiOtaUrl);
  curl_easy_setopt(curl.get(), CURLOPT_USERAGENT,
                   validation ? "MiTunes_UserAgent_v3.0"
                              : "MiTunes_UserAgent_v3");
  curl_easy_setopt(curl.get(), CURLOPT_POST, 1L);
  curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, postData.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE,
                   static_cast<long>(postData.size()));
  curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers.get());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, writeToString);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);

  if (auto result = perform(curl.get()); !result) {
    return std::unexpected(result.error());
  }

  if (response.empty()) {
    return makeError(ErrorCode::NoResponse,
                     "The OTA server returned an empty response");
  }

  while (!response.empty() &&
         std::string_view(" \t\r\n").contains(response.back())) {
    response.pop_back();
  }
  if (response.contains('%')) {
    int length = 0;
    CurlString raw(curl_easy_unescape(curl.get(), response.data(),
                                      static_cast<int>(response.size()),
                                      &length),
                   &curl_free);
    if (!raw)
      return makeError(ErrorCode::ParseError, "Invalid OTA encoding");
    response.assign(raw.get(), length);
  }
  const auto decoded = base64Decode(response);
  if (!decoded) {
    return std::unexpected(decoded.error());
  }
  if (decoded->empty() || decoded->size() % kAesBlockSize != 0) {
    return makeError(ErrorCode::ParseError, "Invalid OTA response");
  }
  return aes128cbcDecrypt(*decoded);
}

bool isComponent(std::string_view value) {
  constexpr std::string_view allowed =
      "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._-";
  return !value.empty() && value.size() <= 255 && !value.starts_with('.') &&
         value.find_first_not_of(allowed) == std::string_view::npos;
}

Result<void>
downloadToFile(const std::string &url, const std::filesystem::path &target,
               std::string_view md5,
               const mitool::services::ProgressCallback &progress) {
  const CurlHandle curl(curl_easy_init(), &curl_easy_cleanup);
  if (!curl) {
    return makeError(ErrorCode::NetworkError,
                     "Failed to initialise curl handle");
  }
  auto partial = target;
  partial += ".part";
  struct Cleanup {
    std::filesystem::path path;
    ~Cleanup() {
      if (!path.empty()) {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
      }
    }
  } cleanup;
  // Exclusive creation keeps concurrent downloads and stale files intact.
  std::ofstream output(partial, std::ios::binary | std::ios::noreplace);
  if (!output) {
    return makeError(
        ErrorCode::IoError,
        "Cannot create .part file. Check permissions and existing downloads.");
  }
  cleanup.path = partial;
  configureHttp(curl.get());
  curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, writeToStream);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &output);
  curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, reportProgress);
  curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, &progress);
  curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_LIMIT, 1L);
  curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_TIME, 45L);
  const auto result = perform(curl.get());
  output.close();
  if (output.fail()) {
    return makeError(ErrorCode::IoError, "Cannot write firmware file");
  }
  if (!result) {
    return result;
  }
  if (!md5.empty()) {
    if (auto verified = mitool::utils::verifyMd5(partial, md5); !verified) {
      return verified;
    }
  }
  std::error_code ec;
  if (std::filesystem::exists(target, ec) || ec) {
    return makeError(ErrorCode::IoError,
                     "Cannot replace existing firmware file");
  }
  std::filesystem::rename(partial, target, ec);
  if (ec) {
    return makeError(ErrorCode::IoError,
                     "Cannot finalize download: " + ec.message());
  }
  cleanup.path.clear();
  return {};
}

// ---------------------------------------------------------------------------
// Parsing server response
// ---------------------------------------------------------------------------

const Json *findChild(const Json *parent, const char *key) {
  if (parent == nullptr || !parent->is_object()) {
    return nullptr;
  }
  const auto it = parent->find(key);
  return it != parent->end() ? &*it : nullptr;
}

std::string safeGet(const Json *object, const char *key) {
  const Json *value = findChild(object, key);
  if (value != nullptr && value->is_string()) {
    return value->get<std::string>();
  }
  if (value && value->is_number()) {
    return value->dump();
  }
  return "N/A";
}

std::vector<std::string> collectStrings(const Json *array) {
  std::vector<std::string> result;
  if (array == nullptr || !array->is_array()) {
    return result;
  }
  for (const auto &entry : *array) {
    if (entry.is_string()) {
      result.push_back(entry.get<std::string>());
    }
  }
  return result;
}

Result<mitool::core::UpdateInfo> parseUpdateInfo(const std::string &text) {
  const Json data = Json::parse(text, nullptr, false);
  if (data.is_discarded()) {
    return makeError(ErrorCode::ParseError,
                     "The OTA server returned malformed JSON");
  }

  const Json *latestRom = findChild(&data, "LatestRom");
  if (latestRom == nullptr || !latestRom->is_object()) {
    return makeError(ErrorCode::NoUpdateFound,
                     "No update found: the server response has no LatestRom");
  }
  const Json *currentRom = findChild(&data, "CurrentRom");
  const Json *incrementRom = findChild(&data, "IncrementRom");

  std::vector<std::string> changelog = collectStrings(
      findChild(findChild(findChild(latestRom, "changelog"), "System"), "txt"));
  if (changelog.empty()) {
    changelog.push_back("N/A");
  }

  return mitool::core::UpdateInfo{
      .device = safeGet(latestRom, "device"),
      .current_rom = safeGet(currentRom, "version"),
      .latest_rom = safeGet(latestRom, "version"),
      .android_ver = safeGet(latestRom, "codebase"),
      .file_size = safeGet(latestRom, "filesize"),
      .applicable_from = safeGet(incrementRom, "versionForApply"),
      .md5 = safeGet(latestRom, "md5"),
      .file_name = safeGet(latestRom, "filename"),
      .changelog = std::move(changelog),
      .mirror_list = collectStrings(findChild(&data, "MirrorList")),
  };
}

// "bv" field: MIUI version (V12, V13), otherwise empty
std::string detectRequestBv(const mitool::core::VersionData &version) {
  if (version.os_name.starts_with('V') && version.os_ver <= 13) {
    return std::to_string(version.os_ver);
  }
  return "";
}

} // namespace

namespace mitool::services {

core::Result<core::UpdateInfo> findLatestUpdate(std::string_view device,
                                                std::string_view osVersion) {
  if (!isComponent(device) || device.size() > 64) {
    return makeError(ErrorCode::InvalidArgument, "Invalid device codename");
  }

  const auto version = utils::parseVersion(osVersion);
  if (!version) {
    return std::unexpected(version.error());
  }

  Json request = kRequestTemplate;
  request["d"] = device.ends_with(version->region_full)
                     ? std::string(device)
                     : std::string(device) + version->region_full;
  request["c"] = version->android_v;
  request["bv"] = detectRequestBv(*version);
  request["v"] = version->full_ver;

  const auto response = requestForUpdate(
      request.dump(-1, ' ', false, Json::error_handler_t::replace));
  if (!response) {
    return std::unexpected(response.error());
  }
  return parseUpdateInfo(*response);
}

std::vector<std::string> downloadUrls(const core::UpdateInfo &info) {
  std::vector<std::string> urls;
  // Xiaomi puts expiring query parameters in LatestRom.filename. Preserve
  // those bytes on the wire, but validate the path independently.
  const std::string_view remote(info.file_name);
  const auto name = remote.substr(0, remote.find('?'));
  const auto query = remote.substr(name.size());
  if (!isComponent(info.latest_rom) || !isComponent(name) ||
      query.size() > 4096 ||
      query.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                              "abcdefghijklmnopqrstuvwxyz?&=._~%+-/") !=
          std::string_view::npos) {
    return urls;
  }
  for (auto mirror : info.mirror_list) {
    if (mirror.starts_with("http://")) {
      mirror.insert(4, "s");
    }
    while (mirror.ends_with('/')) {
      mirror.pop_back();
    }
    if (!mirror.starts_with("https://") || mirror.size() > 2048 ||
        mirror.find_first_of("?#@\\ \t\n\r") != std::string::npos ||
        mirror.contains('\0')) {
      continue;
    }
    auto url = std::format("{}/{}/{}", mirror, info.latest_rom, info.file_name);
    if (std::ranges::find(urls, url) == urls.end()) {
      urls.push_back(std::move(url));
      if (urls.size() == 16) {
        break;
      }
    }
  }
  return urls;
}

core::Result<std::filesystem::path>
downloadFirmware(const core::UpdateInfo &info,
                 const std::filesystem::path &directory,
                 const ProgressCallback &onProgress) {
  if (!isComponent(info.device) || !isComponent(info.latest_rom) ||
      !utils::isMd5(info.md5)) {
    return makeError(ErrorCode::ParseError,
                     "Invalid OTA device, version or MD5");
  }
  const auto target =
      directory / std::format("{}_{}.zip", info.device, info.latest_rom);
  std::error_code ec;
  if (std::filesystem::exists(target, ec)) {
    if (!std::filesystem::is_regular_file(target, ec)) {
      return makeError(ErrorCode::IoError,
                       "Download target is not a regular file");
    }
    if (auto check = utils::verifyMd5(target, info.md5); !check) {
      return std::unexpected(check.error());
    }
    return target;
  }
  if (ec) {
    return makeError(ErrorCode::IoError, ec.message());
  }
  const auto urls = downloadUrls(info);
  if (urls.empty()) {
    return makeError(ErrorCode::NoUpdateFound,
                     "No usable HTTPS download mirrors");
  }
  std::filesystem::create_directories(directory, ec);
  if (ec) {
    return makeError(ErrorCode::IoError,
                     "Cannot create output directory: " + ec.message());
  }

  core::Error lastError{};
  for (const auto &url : urls) {
    const auto result = downloadToFile(url, target, info.md5, onProgress);
    if (result) {
      return target;
    }
    lastError = result.error();
    if (lastError.code != ErrorCode::NetworkError &&
        lastError.code != ErrorCode::HashMismatch) {
      return std::unexpected(lastError);
    }
  }
  return makeError(lastError.code,
                   std::format("All {} mirror(s) failed. Last error: {}",
                               urls.size(), lastError.message));
}

core::Result<void> downloadAsset(const std::string &url,
                                 const std::filesystem::path &target,
                                 const ProgressCallback &onProgress) {
  std::error_code ec;
  std::filesystem::create_directories(target.parent_path(), ec);
  if (ec)
    return makeError(ErrorCode::IoError,
                     "Cannot create download directory: " + ec.message());
  if (std::filesystem::exists(target, ec) || ec) {
    return makeError(ErrorCode::IoError,
                     "Download target already exists. Use the local file or "
                     "choose another output directory.");
  }
  return downloadToFile(url, target, {}, onProgress);
}

core::Result<std::vector<FastbootRom>> fastbootCatalog() {
  const CurlHandle curl(curl_easy_init(), &curl_easy_cleanup);
  if (!curl)
    return makeError(ErrorCode::NetworkError, "Cannot initialize HTTPS");
  std::string response;
  configureHttp(curl.get());
  curl_easy_setopt(
      curl.get(), CURLOPT_URL,
      "https://sgp-api.buy.mi.com/bbs/api/global/phone/getlinepackagelist");
  curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, 35L);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, writeToString);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
  if (auto result = perform(curl.get()); !result)
    return std::unexpected(result.error());

  const auto data = Json::parse(response, nullptr, false);
  const auto *items = findChild(&data, "data");
  if (!items || !items->is_array() || safeGet(&data, "code") != "0") {
    return makeError(ErrorCode::ParseError,
                     "Invalid Xiaomi Fastboot catalogue");
  }
  std::vector<FastbootRom> roms;
  for (const auto &row : *items) {
    auto url = safeGet(&row, "package_url");
    if (url.starts_with("http://"))
      url.insert(4, "s");
    if (!url.starts_with("https://") || url.contains('\0') ||
        url.find_first_of("\r\n\t #@\\") != std::string::npos)
      continue;
    const auto host = url.substr(8, url.find('/', 8) - 8);
    if (!host.ends_with(".miui.com") && !host.ends_with(".mi.com"))
      continue;
    const auto path = url.substr(0, url.find('?'));
    auto file = path.substr(path.rfind('/') + 1);
    auto id = safeGet(&row, "id");
    if (!isComponent(file) ||
        (!file.ends_with(".tgz") && !file.ends_with(".tar.gz")) || id.empty() ||
        id.find_first_not_of("0123456789") != std::string::npos)
      continue;
    auto name = safeGet(&row, "package_name");
    if (name.starts_with("★"))
      name.erase(0, std::string_view("★").size());
    if (auto end = name.find("Fastboot File Download");
        end != std::string::npos)
      name.resize(end);
    name.erase(0, name.find_first_not_of(" "));
    name.erase(name.find_last_not_of(" ") + 1);
    roms.push_back({id, name, safeGet(&row, "key"), file, url});
  }
  if (roms.empty())
    return makeError(ErrorCode::NoUpdateFound,
                     "No usable Xiaomi Fastboot packages");
  return roms;
}

core::Result<std::string> requestValidation(const RecoveryIdentity &phone,
                                            const std::string &md5) {
  const Json request = {{"d", phone.device},
                        {"v", phone.version},
                        {"c", phone.codebase},
                        {"b", phone.branch},
                        {"sn", phone.sn},
                        {"r", phone.region},
                        {"l", phone.language},
                        {"f", "1"},
                        {"id", ""},
                        {"options", {{"zone", phone.zone}}},
                        {"pkg", md5}};
  auto response = requestForUpdate(request.dump(), true);
  if (!response)
    return std::unexpected(response.error());
  const auto data = Json::parse(*response, nullptr, false);
  const auto *rom = findChild(&data, "PkgRom");
  const auto *field = findChild(rom, "Validate");
  if (!field || !field->is_string()) {
    return makeError(
        ErrorCode::NoResponse,
        "Xiaomi did not authorize this ROM (missing PkgRom.Validate)");
  }
  const auto value = field->get<std::string>();
  if (value.empty() || value == "0" || value.size() > 4000 ||
      !std::ranges::all_of(value, [](unsigned char ch) {
        return ch > 32 && ch < 127 && ch != ':';
      })) {
    return makeError(ErrorCode::ParseError,
                     "Xiaomi returned invalid package authorization");
  }
  return value;
}

} // namespace mitool::services
