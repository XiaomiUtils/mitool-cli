// Verify the linked libcurl, independently of any curl.exe on PATH.
#include <curl/curl.h>

#include <iostream>
#include <string_view>

int main() {
  if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
    return 1;

  const auto *info = curl_version_info(CURLVERSION_NOW);
  const std::string_view version = curl_version();
  std::cout << version << '\n';
  const bool native = info && info->ssl_version &&
                      std::string_view(info->ssl_version) == "Schannel" &&
                      (info->features & CURL_VERSION_IDN) &&
                      version.contains("WinIDN");

  CURLU *url = curl_url();
  char *ascii = nullptr;
  const bool idn =
      url &&
      curl_url_set(url, CURLUPART_URL, "https://пример.рф/", 0) == CURLUE_OK &&
      curl_url_get(url, CURLUPART_HOST, &ascii, CURLU_PUNYCODE) == CURLUE_OK &&
      std::string_view(ascii) == "xn--e1afmkfd.xn--p1ai";
  curl_free(ascii);
  curl_url_cleanup(url);
  curl_global_cleanup();

  if (!native || !idn) {
    std::cerr << "Expected Schannel and working WinIDN conversion\n";
    return 1;
  }
}
