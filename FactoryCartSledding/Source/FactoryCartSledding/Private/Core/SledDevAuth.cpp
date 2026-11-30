#include "Core/SledDevAuth.h"

#include <array>
#include <cstring>

namespace CupSled::Core
{

namespace
{

constexpr uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

constexpr uint32_t RotR(uint32_t V, uint32_t Bits)
{
	return (V >> Bits) | (V << (32u - Bits));
}

void CompressBlock(uint32_t State[8], const uint8_t Block[64])
{
	uint32_t W[64]{};
	for (size_t i = 0; i < 16; ++i)
	{
		const size_t Base = i * 4u;
		W[i] = (static_cast<uint32_t>(Block[Base]) << 24) | (static_cast<uint32_t>(Block[Base + 1u]) << 16) |
		       (static_cast<uint32_t>(Block[Base + 2u]) << 8) | static_cast<uint32_t>(Block[Base + 3u]);
	}
	for (size_t i = 16; i < 64; ++i)
	{
		const uint32_t S0 = RotR(W[i - 15], 7u) ^ RotR(W[i - 15], 18u) ^ (W[i - 15] >> 3u);
		const uint32_t S1 = RotR(W[i - 2], 17u) ^ RotR(W[i - 2], 19u) ^ (W[i - 2] >> 10u);
		W[i] = W[i - 16] + S0 + W[i - 7] + S1;
	}

	uint32_t A = State[0];
	uint32_t B = State[1];
	uint32_t C = State[2];
	uint32_t D = State[3];
	uint32_t E = State[4];
	uint32_t F = State[5];
	uint32_t G = State[6];
	uint32_t H = State[7];

	for (size_t i = 0; i < 64; ++i)
	{
		const uint32_t S1 = RotR(E, 6u) ^ RotR(E, 11u) ^ RotR(E, 25u);
		const uint32_t Ch = (E & F) ^ ((~E) & G);
		const uint32_t Temp1 = H + S1 + Ch + kSha256K[i] + W[i];
		const uint32_t S0 = RotR(A, 2u) ^ RotR(A, 13u) ^ RotR(A, 22u);
		const uint32_t Maj = (A & B) ^ (A & C) ^ (B & C);
		const uint32_t Temp2 = S0 + Maj;

		H = G;
		G = F;
		F = E;
		E = D + Temp1;
		D = C;
		C = B;
		B = A;
		A = Temp1 + Temp2;
	}

	State[0] += A;
	State[1] += B;
	State[2] += C;
	State[3] += D;
	State[4] += E;
	State[5] += F;
	State[6] += G;
	State[7] += H;
}

class FSha256Builder
{
  public:
	FSha256Builder()
	{
		State[0] = 0x6a09e667u;
		State[1] = 0xbb67ae85u;
		State[2] = 0x3c6ef372u;
		State[3] = 0xa54ff53au;
		State[4] = 0x510e527fu;
		State[5] = 0x9b05688cu;
		State[6] = 0x1f83d9abu;
		State[7] = 0x5be0cd19u;
	}

	void Update(const uint8_t* Data, size_t Len)
	{
		if (Data == nullptr || Len == 0)
		{
			return;
		}
		TotalBytes += static_cast<uint64_t>(Len);
		size_t Offset = 0;
		if (BufferLen > 0)
		{
			const size_t Space = 64u - BufferLen;
			const size_t CopyLen = (Len < Space) ? Len : Space;
			std::memcpy(Buffer + BufferLen, Data, CopyLen);
			BufferLen += CopyLen;
			Offset += CopyLen;
			if (BufferLen == 64u)
			{
				CompressBlock(State, Buffer);
				BufferLen = 0;
			}
		}
		while (Offset + 64u <= Len)
		{
			CompressBlock(State, Data + Offset);
			Offset += 64u;
		}
		if (Offset < Len)
		{
			BufferLen = Len - Offset;
			std::memcpy(Buffer, Data + Offset, BufferLen);
		}
	}

	void Finalize(uint8_t OutDigest[32])
	{
		const uint64_t TotalBits = TotalBytes * 8ull;
		const uint8_t PadStart = 0x80u;
		Update(&PadStart, 1u);
		const uint8_t Zero = 0x00u;
		while (BufferLen != 56u)
		{
			Update(&Zero, 1u);
		}
		uint8_t LenBytes[8]{};
		for (int i = 0; i < 8; ++i)
		{
			LenBytes[7 - i] = static_cast<uint8_t>((TotalBits >> (i * 8)) & 0xffu);
		}
		// TotalBytes no longer matters after encoding TotalBits; finish final 64-byte block.
		std::memcpy(Buffer + 56u, LenBytes, 8u);
		CompressBlock(State, Buffer);
		BufferLen = 0;

		for (size_t i = 0; i < 8; ++i)
		{
			OutDigest[i * 4u] = static_cast<uint8_t>((State[i] >> 24) & 0xffu);
			OutDigest[i * 4u + 1u] = static_cast<uint8_t>((State[i] >> 16) & 0xffu);
			OutDigest[i * 4u + 2u] = static_cast<uint8_t>((State[i] >> 8) & 0xffu);
			OutDigest[i * 4u + 3u] = static_cast<uint8_t>(State[i] & 0xffu);
		}
	}

  private:
	uint32_t State[8]{};
	uint8_t Buffer[64]{};
	size_t BufferLen = 0;
	uint64_t TotalBytes = 0;
};

constexpr uint32_t kDevHashRounds = 4096u;

constexpr uint8_t kDevSalt[16] = {0x87, 0x9a, 0xa0, 0x60, 0xf3, 0x83, 0x80, 0xd8,
                                  0x7d, 0xd3, 0x28, 0x01, 0xa0, 0xf3, 0xd2, 0x59};

constexpr uint8_t kDevExpectedDigest[32] = {0x5f, 0xdd, 0x36, 0x76, 0xb9, 0xaf, 0x14, 0x16, 0x7e, 0xa4, 0xb2,
                                            0x0e, 0xcf, 0xd4, 0xa2, 0x7e, 0x6f, 0xdf, 0x05, 0xcd, 0x5b, 0xc3,
                                            0x03, 0xee, 0x5e, 0x0a, 0xf1, 0x6b, 0x3d, 0x52, 0xd7, 0x87};

bool IsWhitespaceOnly(std::string_view Text)
{
	for (const char Ch : Text)
	{
		if (Ch != ' ' && Ch != '\t' && Ch != '\r' && Ch != '\n')
		{
			return false;
		}
	}
	return true;
}

} // namespace

void Sha256(const uint8_t* Data, size_t Len, uint8_t OutDigest[32])
{
	FSha256Builder Builder;
	Builder.Update(Data, Len);
	Builder.Finalize(OutDigest);
}

void DerivePasscodeHash(std::string_view Passcode, const uint8_t Salt[16], uint32_t Rounds, uint8_t OutDigest[32])
{
	const uint32_t SafeRounds = (Rounds == 0u) ? 1u : Rounds;
	std::array<uint8_t, 32> Cur{};
	{
		FSha256Builder Builder;
		Builder.Update(Salt, 16u);
		Builder.Update(reinterpret_cast<const uint8_t*>(Passcode.data()), Passcode.size());
		Builder.Finalize(Cur.data());
	}
	for (uint32_t Round = 1u; Round < SafeRounds; ++Round)
	{
		std::array<uint8_t, 32> Next{};
		FSha256Builder Builder;
		Builder.Update(Cur.data(), Cur.size());
		Builder.Update(Salt, 16u);
		Builder.Finalize(Next.data());
		Cur = Next;
	}
	std::memcpy(OutDigest, Cur.data(), 32u);
}

bool ConstantTimeEquals32(const uint8_t A[32], const uint8_t B[32])
{
	uint8_t Diff = 0u;
	for (size_t i = 0; i < 32u; ++i)
	{
		Diff |= static_cast<uint8_t>(A[i] ^ B[i]);
	}
	return Diff == 0u;
}

bool VerifyDevPasscode(std::string_view Candidate)
{
	if (Candidate.empty() || IsWhitespaceOnly(Candidate))
	{
		return false;
	}
	uint8_t Derived[32]{};
	DerivePasscodeHash(Candidate, kDevSalt, kDevHashRounds, Derived);
	return ConstantTimeEquals32(Derived, kDevExpectedDigest);
}

} // namespace CupSled::Core
