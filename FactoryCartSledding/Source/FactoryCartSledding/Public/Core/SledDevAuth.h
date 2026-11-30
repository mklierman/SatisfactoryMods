// Contract:
// Owns: Pure ISO C++20 salted SHA-256 passcode verification for the hidden developer menu.
// Inputs: Candidate passcode string_view, 16-byte salt, round count, and raw byte buffers.
// Outputs: SHA-256 digests and constant-time equality / verification results.
// Invariants: Zero UE/Win headers; zero plaintext passcode stored in source or binary.
// Dependencies: <cstddef>, <cstdint>, <string_view>.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace CupSled::Core
{

void Sha256(const uint8_t* Data, size_t Len, uint8_t OutDigest[32]);

void DerivePasscodeHash(std::string_view Passcode, const uint8_t Salt[16], uint32_t Rounds, uint8_t OutDigest[32]);

bool ConstantTimeEquals32(const uint8_t A[32], const uint8_t B[32]);

bool VerifyDevPasscode(std::string_view Candidate);

} // namespace CupSled::Core
