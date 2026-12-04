#include "openagent_provisioning.h"

#include <esp_app_desc.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mdns.h>

#include "board.h"
#include "claim_secret.h"

#define TAG "OaProvisioning"

namespace {

constexpr char kServiceType[] = "_openagent-robot";
constexpr char kServiceProto[] = "_tcp";
constexpr char kWsPath[] = "/ws";

// Attest backoff: 30s -> 60s -> 120s, then capped at 10 minutes. The 409
// "owner has not claimed yet" state polls every 5 minutes — comfortably
// under the server rate limit (10/min) even when several devices share one
// home IP, and a owner who just claimed sees the robot flip active within
// a few minutes worst case.
constexpr uint32_t kRetryInitialMs = 30 * 1000;
constexpr uint32_t kRetryCapMs = 10 * 60 * 1000;
constexpr uint32_t kUnclaimedRetryMs = 5 * 60 * 1000;

#ifndef CONFIG_OPENAGENT_CLOUD_URL
#define CONFIG_OPENAGENT_CLOUD_URL "https://openagent.vn"
#endif

std::string GetCloudBaseUrl() {
    std::string base = CONFIG_OPENAGENT_CLOUD_URL;
    while (!base.empty() && base.back() == '/') {
        base.pop_back();
    }
    return base;
}

void AttestTask(void*) {
    const std::string uid = GetOpenAgentRobotUid();
    const std::string url = GetCloudBaseUrl() + "/api/robot/v1/robots/attest";
    uint32_t backoff = kRetryInitialMs;

    while (true) {
        const std::string secret = GetOpenAgentClaimSecret();
        if (secret.empty()) {
            // Should never happen — EnsureOpenAgentClaimSecret runs at LAN
            // control startup before this task is spawned — but if NVS was
            // corrupted there is nothing legitimate to send.
            ESP_LOGE(TAG, "no claim secret readable, attestation impossible");
            vTaskDelete(nullptr);
            return;
        }

        char body[128];
        snprintf(body, sizeof(body), "{\"robotUid\":\"%s\",\"claimSecret\":\"%s\"}", uid.c_str(),
                 secret.c_str());

        int status = -1;
        {
            auto network = Board::GetInstance().GetNetwork();
            auto http = network->CreateHttp(0);
            if (http == nullptr) {
                ESP_LOGW(TAG, "no network interface yet");
            } else {
                http->SetHeader("Content-Type", "application/json");
                http->SetContent(std::string(body));
                if (auto opened = http->Open("POST", url); !opened) {
                    ESP_LOGW(TAG, "attest connect failed: %s", opened.error().ToString().c_str());
                } else if (auto code = http->GetStatusCode(); code) {
                    status = *code;
                } else {
                    ESP_LOGW(TAG, "attest status unreadable: %s", code.error().ToString().c_str());
                }
                http->Close();
            }
        }

        if (status == 200) {
            // Identity confirmed by the cloud — owner has claimed and the
            // device is marked active. Done until next boot.
            ESP_LOGI(TAG, "attestation accepted for %s", uid.c_str());
            vTaskDelete(nullptr);
            return;
        }

        uint32_t wait = backoff;
        if (status == 404 || status == 409) {
            // 404 = no robot row yet, 409 = row exists but unbound — both
            // mean the owner has not typed the claim secret into the app.
            // Normal pre-claim state, not an error — keep a slow steady
            // poll so activation lands soon after claiming.
            wait = kUnclaimedRetryMs;
            ESP_LOGI(TAG, "not yet claimed (%d) — will retry attestation", status);
        } else if (status == 429) {
            wait = kRetryCapMs;
            ESP_LOGW(TAG, "attest rate-limited — backing off hard");
        } else if (status == 403) {
            // Secret mismatch (the owner typo'd the secret at claim time,
            // binding the wrong digest) or endpoint disabled. Retrying is
            // useless until the owner unclaims + reclaims — but that recovery
            // path rebinds the digest WITHOUT any device-side change, so keep
            // a slow poll rather than dying: recovery then lands on its own
            // instead of requiring a power cycle. One POST per 5 minutes is
            // far below the rate limit even in the permanent-mismatch case.
            wait = kUnclaimedRetryMs;
            ESP_LOGW(
                TAG,
                "attestation rejected (403) — secret mismatch or endpoint disabled; slow-polling");
        } else {
            backoff = backoff * 2 > kRetryCapMs ? kRetryCapMs : backoff * 2;
        }

        vTaskDelay(pdMS_TO_TICKS(wait));
    }
}

}  // namespace

std::string GetOpenAgentRobotUid() {
    static std::string cached;
    if (!cached.empty()) {
        return cached;
    }
    uint8_t mac[6] = {0};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) {
        ESP_LOGE(TAG, "cannot read STA MAC — robot uid unavailable");
        return "";
    }
    char buf[16];
    snprintf(buf, sizeof(buf), "oa-%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3],
             mac[4], mac[5]);
    cached = buf;
    return cached;
}

void StartOpenAgentMdnsAdvertisement(int lan_control_port, const char* caps) {
    static bool started = false;
    if (started) {
        return;
    }

    const std::string uid = GetOpenAgentRobotUid();
    if (uid.empty()) {
        return;
    }

    esp_err_t err = mdns_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "mdns_init failed: %s", esp_err_to_name(err));
        return;
    }

    // Hostname must be a valid DNS label — the uid already is one.
    mdns_hostname_set(uid.c_str());
    // Instance name is what the app shows in the scan list: friendly,
    // unique per device, well under the 48-rune parser cap.
    char instance[64];
    snprintf(instance, sizeof(instance), "%s %s",
#ifdef BOARD_NAME
             BOARD_NAME,
#else
             "OpenAgent",
#endif
             uid.c_str() + 10);  // last 5 hex chars of the MAC
    mdns_instance_name_set(instance);

    const std::string fw = esp_app_get_description()->version;
    mdns_txt_item_t txt[] = {
        {(char*)"proto", (char*)"1"},
#ifdef BOARD_NAME
        {(char*)"board", (char*)BOARD_NAME},
#endif
        {(char*)"fw", (char*)fw.c_str()},    {(char*)"path", (char*)kWsPath},
        {(char*)"caps", (char*)caps},        {(char*)"uid", (char*)uid.c_str()},
    };
    err = mdns_service_add(instance, kServiceType, kServiceProto, lan_control_port, txt,
                           sizeof(txt) / sizeof(txt[0]));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mdns_service_add failed: %s", esp_err_to_name(err));
        return;
    }
    started = true;
    ESP_LOGI(TAG, "advertising %s as %s on port %d", kServiceType, uid.c_str(), lan_control_port);
}

void StartOpenAgentAttestation() {
    static bool spawned = false;
    if (spawned) {
        return;
    }
    // TLS handshakes are stack-hungry; 8 KiB matches what other cloud-facing
    // tasks in this tree budget.
    if (xTaskCreate(AttestTask, "oa_attest", 8192, nullptr, tskIDLE_PRIORITY + 2, nullptr) ==
        pdPASS) {
        spawned = true;
    } else {
        ESP_LOGE(TAG, "failed to spawn attestation task");
    }
}
