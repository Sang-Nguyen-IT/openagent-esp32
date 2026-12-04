#ifndef OPENAGENT_PROVISIONING_H
#define OPENAGENT_PROVISIONING_H

#include <string>

// Device side of the OpenAgent pairing contract (docs/robot/PAIRING.md in the
// OpenAgent repo — read the "Firmware implementation status" section first).
//
// Three small pieces sharing one lifecycle:
//  1. robotUid derivation — stable hardware identity for cloud claiming.
//  2. mDNS advertisement — how the app discovers the robot on the LAN.
//  3. Attestation client — how the device tells the cloud it is alive once
//     the owner has claimed it.
//
// All functions are idempotent and safe to call once per boot from board
// network-start code. Everything is guarded by CONFIG_LAN_CONTROL_SERVER at
// the CMake level, same as the LAN control server itself.

// `oa-<mac12>` — lowercase hex of the WiFi STA MAC. Deterministic per device,
// survives NVS erase and reflash, matches the cloud contract
// `^[a-z0-9][a-z0-9._-]{0,47}$`. Public identifier, never a credential.
std::string GetOpenAgentRobotUid();

// Advertise `_openagent-robot._tcp` on the LAN control port with exactly the
// TXT keys the app parser whitelists: proto=1, board, fw, path=/ws, caps,
// uid. `caps` is a comma-separated subset of read,display,sound,move matching
// what the board actually serves — unknown values fail the app-side parse.
// The claim secret is NEVER part of the advertisement.
void StartOpenAgentMdnsAdvertisement(int lan_control_port, const char* caps);

// Spawn the attestation task if not already running. The task POSTs
// `{robotUid, claimSecret}` to `<cloud>/api/robot/v1/robots/attest` with
// backoff: unbound-409 means the owner has not claimed yet — retry later,
// it is not an error. Success exits the task until next boot. Rate limit is
// 10/min per ip+uid server-side; the schedule stays far below that.
void StartOpenAgentAttestation();

#endif  // OPENAGENT_PROVISIONING_H
