// Hoptics Radio: MIT licence, see LICENSE.
#include "shim/Arduino.h"
// The Crypto library's RNG object (its Ed25519 and Curve25519 code refers to it), served from the kernel instead of
// the library's own EEPROM-seeded generator. MeshCore makes its keys with lib/ed25519 and hr::KernelRNG, not this.
#include <RNG.h>
RNGClass RNG;
RNGClass::RNGClass() : credits(0), firstSave(0), initialized(1), trngPending(0), timer(0), timeout(0), count(0), trngPosn(0) {}
RNGClass::~RNGClass() {}
void RNGClass::rand(uint8_t *data, size_t len) { hr_random_bytes(data, len); }
