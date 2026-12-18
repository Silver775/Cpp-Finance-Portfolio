#include "risklens/crypto.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <regex>
#include <string>
#include <vector>

#include "risklens/errors.hpp"

namespace risklens {

namespace {

constexpr std::array<std::uint32_t, 64> kRoundConstants = {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U,
        0xab1c5ed5U, 0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU,
        0x9bdc06a7U, 0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU,
        0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
        0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
        0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U, 0xa2bfe8a1U, 0xa81a664bU,
        0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U,
        0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
        0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U,
        0xc67178f2U};

std::uint32_t rotateRight(std::uint32_t value, unsigned int count) {
    return (value >> count) | (value << (32U - count));
}

std::array<std::uint8_t, 32> sha256Bytes(const std::string& input) {
    std::array<std::uint32_t, 8> hash = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
                                         0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};

    std::vector<std::uint8_t> message(input.begin(), input.end());
    const std::uint64_t bitLength = static_cast<std::uint64_t>(input.size()) * 8ULL;
    message.push_back(0x80U);
    while (message.size() % 64U != 56U) {
        message.push_back(0U);
    }
    for (int shift = 56; shift >= 0; shift -= 8) {
        message.push_back(static_cast<std::uint8_t>((bitLength >> static_cast<unsigned int>(shift)) & 0xffU));
    }

    for (std::size_t chunk = 0; chunk < message.size(); chunk += 64U) {
        std::array<std::uint32_t, 64> w{};
        for (std::size_t i = 0; i < 16U; ++i) {
            const std::size_t offset = chunk + i * 4U;
            w[i] = (static_cast<std::uint32_t>(message[offset]) << 24U)
                    | (static_cast<std::uint32_t>(message[offset + 1]) << 16U)
                    | (static_cast<std::uint32_t>(message[offset + 2]) << 8U)
                    | static_cast<std::uint32_t>(message[offset + 3]);
        }
        for (std::size_t i = 16U; i < 64U; ++i) {
            const std::uint32_t s0 = rotateRight(w[i - 15U], 7U) ^ rotateRight(w[i - 15U], 18U)
                    ^ (w[i - 15U] >> 3U);
            const std::uint32_t s1 = rotateRight(w[i - 2U], 17U) ^ rotateRight(w[i - 2U], 19U)
                    ^ (w[i - 2U] >> 10U);
            w[i] = w[i - 16U] + s0 + w[i - 7U] + s1;
        }

        std::uint32_t a = hash[0];
        std::uint32_t b = hash[1];
        std::uint32_t c = hash[2];
        std::uint32_t d = hash[3];
        std::uint32_t e = hash[4];
        std::uint32_t f = hash[5];
        std::uint32_t g = hash[6];
        std::uint32_t h = hash[7];
        for (std::size_t i = 0; i < 64U; ++i) {
            const std::uint32_t sum1 = rotateRight(e, 6U) ^ rotateRight(e, 11U) ^ rotateRight(e, 25U);
            const std::uint32_t choose = (e & f) ^ (~e & g);
            const std::uint32_t temp1 = h + sum1 + choose + kRoundConstants[i] + w[i];
            const std::uint32_t sum0 = rotateRight(a, 2U) ^ rotateRight(a, 13U) ^ rotateRight(a, 22U);
            const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = sum0 + majority;
            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }
        hash[0] += a;
        hash[1] += b;
        hash[2] += c;
        hash[3] += d;
        hash[4] += e;
        hash[5] += f;
        hash[6] += g;
        hash[7] += h;
    }

    std::array<std::uint8_t, 32> digest{};
    for (std::size_t i = 0; i < 8U; ++i) {
        digest[i * 4U] = static_cast<std::uint8_t>((hash[i] >> 24U) & 0xffU);
        digest[i * 4U + 1U] = static_cast<std::uint8_t>((hash[i] >> 16U) & 0xffU);
        digest[i * 4U + 2U] = static_cast<std::uint8_t>((hash[i] >> 8U) & 0xffU);
        digest[i * 4U + 3U] = static_cast<std::uint8_t>(hash[i] & 0xffU);
    }
    return digest;
}

}  // namespace

std::string sha256_hex(const std::string& input) {
    static constexpr char kHex[] = "0123456789abcdef";
    const std::array<std::uint8_t, 32> digest = sha256Bytes(input);
    std::string result;
    result.reserve(64);
    for (const std::uint8_t byte : digest) {
        result += kHex[(byte >> 4U) & 0x0fU];
        result += kHex[byte & 0x0fU];
    }
    return result;
}

std::string payload_hash(const EvaluationRequest& request) {
    // Request fields cannot contain '|', so joining them gives a unique canonical form.
    const std::string canonical = request.customerId + "|" + request.merchantId + "|"
            + std::to_string(request.amountMinor) + "|" + request.currency + "|" + request.cardCountry + "|"
            + request.ipCountry;
    return sha256_hex(canonical);
}

std::optional<std::string> validate_idempotency_key(const std::optional<std::string>& rawKey) {
    static const std::regex pattern("^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}$");
    if (!rawKey.has_value()) {
        return std::nullopt;
    }
    if (!std::regex_match(*rawKey, pattern)) {
        throw ApiException::invalidIdempotencyKey("Idempotency-Key must match "
                                                  + std::string(kIdempotencyKeyDescription) + ".");
    }
    return rawKey;
}

}  // namespace risklens
