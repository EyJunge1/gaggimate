#include "DownloadEnv.h"
#include "HttpTransport.h"
#include <Arduino.h>
#include <cassert>
// The metadata tests must never reach image download or flashing.
struct EspHttpTransport {};
struct EspDownloadEnv {};
#define RESUMABLE_DOWNLOADER_H
struct DownloadSink {
    std::function<bool(size_t)> prepare;
    std::function<bool(const uint8_t *, size_t)> write;
    std::function<bool()> restart;
};
struct ResumableDownloader {
    template <class... Args> explicit ResumableDownloader(Args &&...) { assert(false); }
    bool run() { return false; }
    size_t received() { return 0; }
};
#include "GitHubOTA.cpp"
EspClass ESP;
void delay(uint32_t) {}
const uint8_t gm_ca_bundle[] = {0};
void ControllerOTA::init(const ctr_progress_callback_t &) {}
bool ControllerOTA::update(OtaSender *, const String &) {
    assert(false);
    return false;
}
static String redirect, text;
String get_updated_base_url_via_redirect(WiFiClientSecure &, String &) { return redirect; }
String get_updated_version_via_txt_file(WiFiClientSecure &, String &) { return text; }
bool update_required(semver_t latest, semver_t installed) { return latest > installed; }
int main() {
    uint8_t phase = PHASE_IDLE;
    GitHubOTA ota("v1.2", "v1.0.0", "https://example/latest", [&](uint8_t p) { phase = p; }, nullptr);
    auto unavailable = [&] {
        assert(!ota.isUpdateAvailable() && !ota.isUpdateAvailable(true) && !ota.getCurrentVersion().length());
        phase = PHASE_IDLE;
        ota.update();
        assert(phase == PHASE_FAILED);
    };
    redirect = "https://example/download/v2.0.0/";
    ota.checkForUpdates();
    assert(ota.isUpdateAvailable() && ota.isUpdateAvailable(true));
    ota.setReleaseUrl("https://example/tag/nightly");
    unavailable();
    redirect = "";
    ota.checkForUpdates();
    unavailable();
    for (const char *invalid : {"", "v1.2", "v1.a.0", "v2147483648.0.0"}) {
        text = "v2.0.1-23-gabc";
        ota.checkForUpdates();
        assert(ota.getCurrentVersion() == "2.0.1-23-gabc");
        text = invalid;
        ota.checkForUpdates();
        unavailable();
        redirect = String("https://example/download/") + invalid + "/";
        ota.checkForUpdates();
        unavailable();
        redirect = "";
    }
}
