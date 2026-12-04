#ifndef CLAIM_SECRET_H
#define CLAIM_SECRET_H

#include <string>

#include "display/display.h"

// OpenAgent device claim credential (docs/robot/PAIRING.md v1 in the
// OpenAgent repo):
//
//  - Generated once on first boot, persisted in NVS. 24 chars over the
//    Crockford alphabet (no I/L/O/U — unambiguous when read off a small
//    round display or typed by hand).
//  - Presented out-of-band only: boot serial banner + display notification.
//    NEVER inside mDNS TXT, LAN status frames, or any wire payload — the
//    whole point is that only someone looking at the physical device can
//    know it.
//  - v1 single-credential simplification: on first generation the secret is
//    also mirrored into the `lan`/`token` NVS key, which is what the LAN
//    control server authenticates Bearer tokens against. When cloud-issued
//    LAN tokens land (attest-endpoint delivery), provisioning overwrites
//    `lan`/`token` and the two credentials diverge — the claim secret
//    itself never rotates except through unclaim + re-claim with a new
//    device-generated value (flash erase counts, since NVS is wiped).
//
// Rotation/revocation semantics live in PAIRING.md; this module only owns
// generation, persistence, and read access.

// Returns the device claim secret, generating and persisting it on first
// boot. Also mirrors into `lan`/`token` when that key is still empty.
// Never returns an empty string — generation is unconditional on success.
std::string EnsureOpenAgentClaimSecret();

// Returns the persisted secret, or an empty string when called before
// EnsureOpenAgentClaimSecret() (e.g. on a device where generation failed).
std::string GetOpenAgentClaimSecret();

// Ensures the secret exists and presents it briefly on the display when one
// is available, formatted in two hyphen-separated halves so it fits small
// round faces. Boards with LAN control call this once when networking comes
// up; pass nullptr on displayless builds.
void EnsureAndPresentOpenAgentClaimSecret(Display* display);

#endif  // CLAIM_SECRET_H
