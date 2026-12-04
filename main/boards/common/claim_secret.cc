#include "claim_secret.h"

#include <esp_log.h>
#include <esp_random.h>

#include "settings.h"

#define TAG "ClaimSecret"

namespace {

// Crockford-ish alphabet: no I/L/O/U — unambiguous on a 240px round display
// and when typed by hand. 24 chars at 32^24 ≈ 2^120 space: unguessable.
constexpr char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr size_t kSecretLength = 24;
constexpr char kNvsNamespace[] = "claim";
constexpr char kNvsKey[] = "secret";

std::string GenerateSecret() {
    std::string out;
    out.reserve(kSecretLength);
    // Draw bytes in small batches; esp_random() is the hardware TRNG once
    // Wi-Fi/BT or the RNG subsystem is up, which is always true at board-init
    // time on this codebase.
    for (size_t i = 0; i < kSecretLength; ++i) {
        uint32_t r = esp_random();
        out += kAlphabet[r % (sizeof(kAlphabet) - 1)];
    }
    return out;
}

}  // namespace

std::string EnsureOpenAgentClaimSecret() {
    Settings settings(kNvsNamespace, true);
    std::string secret = settings.GetString(kNvsKey);
    if (!secret.empty()) {
        return secret;
    }

    secret = GenerateSecret();
    settings.SetString(kNvsKey, secret);
    ESP_LOGW(TAG, "==================================================");
    ESP_LOGW(TAG, "  CLAIM SECRET (device display): %s", secret.c_str());
    ESP_LOGW(TAG, "  Enter this code when claiming the robot in the app.");
    ESP_LOGW(TAG, "  It is never sent over any network protocol.");
    ESP_LOGW(TAG, "==================================================");

    // v1 single-credential bridge: the LAN Bearer token starts as the same
    // string so a device is LAN-controllable by exactly the people who could
    // have claimed it. Future cloud-issued tokens overwrite lan/token during
    // provisioning without touching the claim credential.
    Settings lan("lan", true);
    if (lan.GetString("token").empty()) {
        lan.SetString("token", secret);
        ESP_LOGI(TAG, "LAN pairing token initialized from claim secret");
    }
    return secret;
}

std::string GetOpenAgentClaimSecret() {
    Settings settings(kNvsNamespace);
    return settings.GetString(kNvsKey);
}

void EnsureAndPresentOpenAgentClaimSecret(Display* display) {
    const std::string claim = EnsureOpenAgentClaimSecret();
    if (display == nullptr || claim.empty()) {
        return;
    }
    const std::string notice = "Claim: " + claim.substr(0, 12) + "-" + claim.substr(12);
    display->ShowNotification(notice.c_str(), 30000);
}
