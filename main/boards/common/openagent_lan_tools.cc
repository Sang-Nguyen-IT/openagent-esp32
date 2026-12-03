#include "openagent_lan_tools.h"

#include "board.h"
#include "mcp_server.h"

#include <esp_app_desc.h>
#include <esp_timer.h>
#include <cJSON.h>

namespace {

// self.oa.caps — the owned-firmware identity probe (R2_FIRMWARE.md §3).
// Unauthenticated callers may reach exactly this method, so the payload must
// stay free of anything sensitive: identity and capabilities only.
ReturnValue HandleCaps(const PropertyList&) {
    cJSON* caps = cJSON_CreateObject();
    cJSON_AddStringToObject(caps, "fw", "openagent");
    cJSON_AddNumberToObject(caps, "rev", 2);
    cJSON* features = cJSON_CreateArray();
    cJSON_AddItemToObject(caps, "features", features);
    return caps;
}

// self.db.get_status — operational snapshot in the dbRobot-compat shape the
// app's RobotSnapshot parser consumes. Keys are included only when truthful
// for the current hardware: the lite devkit has no motors, servos, distance
// or strip lighting yet, so those keys are simply absent.
ReturnValue HandleGetStatus(const PropertyList&) {
    cJSON* status = cJSON_CreateObject();
    cJSON_AddStringToObject(status, "firmware_version", esp_app_get_description()->version);
#ifdef BOARD_TYPE
    cJSON_AddStringToObject(status, "board_type", BOARD_TYPE);
#endif
#ifdef BOARD_NAME
    cJSON_AddStringToObject(status, "board", BOARD_NAME);
#endif
    cJSON_AddNumberToObject(status, "uptime_s",
                            static_cast<double>(esp_timer_get_time()) / 1000000.0);
    // Movement mode exists in the wire contract even before the motion pack:
    // a stationary robot is in manual mode, never in dance/spin.
    cJSON_AddStringToObject(status, "mode", "manual");
    return status;
}

}  // namespace

void RegisterOpenAgentLanTools() {
    auto& server = McpServer::GetInstance();
    server.AddTool("self.oa.caps", "OpenAgent owned-firmware capability probe", PropertyList(),
                   HandleCaps);
    server.AddTool("self.db.get_status", "Robot operational status snapshot", PropertyList(),
                   HandleGetStatus);
}
