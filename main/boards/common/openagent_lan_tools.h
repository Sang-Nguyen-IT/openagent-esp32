#ifndef OPENAGENT_LAN_TOOLS_H
#define OPENAGENT_LAN_TOOLS_H

// OpenAgent LAN tool surface (docs/robot/LAN_PROTOCOL.md D3).
//
// Registers the dbRobot-compat wire contract the app already speaks, plus the
// native capability probe. Hardware-backed keys are populated from Board
// interfaces only when the subsystem actually exists — absent hardware means
// absent keys, and absent subsystems mean unregistered tools (the dispatch
// answers method-not-found, which the app treats as unsupported).
//
// Status frames never carry secrets (spec D7): no Wi-Fi credentials, no claim
// secret, no pairing token — only whitelisted operational state.
void RegisterOpenAgentLanTools();

#endif  // OPENAGENT_LAN_TOOLS_H
