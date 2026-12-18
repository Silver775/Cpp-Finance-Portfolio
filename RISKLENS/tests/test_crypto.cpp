#include <doctest.h>

#include <optional>
#include <string>
#include <vector>

#include "risklens/crypto.hpp"
#include "risklens/domain.hpp"
#include "risklens/errors.hpp"

using risklens::ApiException;
using risklens::EvaluationRequest;

namespace {

EvaluationRequest base() {
    return EvaluationRequest{"CUST-1", "MER-1", 60'000, "EUR", "DE", "FR"};
}

}  // namespace

TEST_CASE("SHA-256 matches standard reference vectors") {
    CHECK_EQ(risklens::sha256_hex(""),
             "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_EQ(risklens::sha256_hex("abc"),
             "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_EQ(risklens::sha256_hex("The quick brown fox jumps over the lazy dog"),
             "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592");
    // Multi-block message (1,000,000 'a' characters) exercises the loop and padding across blocks.
    CHECK_EQ(risklens::sha256_hex(std::string(1'000'000, 'a')),
             "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("payload hash is stable lowercase SHA-256 hex") {
    const std::string hash = risklens::payload_hash(base());
    CHECK_EQ(hash.size(), 64U);
    CHECK_EQ(hash, "0bcc296b250e28ea77da898a584dccfcda7b19713b411346d211e11c0dba86a3");
    CHECK_EQ(risklens::payload_hash(base()), hash);
}

TEST_CASE("payload hash changes when any field changes") {
    const std::string baseHash = risklens::payload_hash(base());
    const std::vector<EvaluationRequest> variants = {
            {"CUST-2", "MER-1", 60'000, "EUR", "DE", "FR"},
            {"CUST-1", "MER-2", 60'000, "EUR", "DE", "FR"},
            {"CUST-1", "MER-1", 60'001, "EUR", "DE", "FR"},
            {"CUST-1", "MER-1", 60'000, "USD", "DE", "FR"},
            {"CUST-1", "MER-1", 60'000, "EUR", "AT", "FR"},
            {"CUST-1", "MER-1", 60'000, "EUR", "DE", "US"}};
    for (const auto& variant : variants) {
        CHECK(risklens::payload_hash(variant) != baseHash);
    }
}

TEST_CASE("idempotency key validation accepts absent and well-formed keys") {
    CHECK_FALSE(risklens::validate_idempotency_key(std::nullopt).has_value());
    const std::vector<std::string> valid = {"a", "demo-cross-1", "Key_123:abc.def-9", "A1", "0",
                                            "k" + std::string(79, 'x')};
    for (const std::string& key : valid) {
        const auto validated = risklens::validate_idempotency_key(key);
        REQUIRE(validated.has_value());
        CHECK_EQ(*validated, key);
    }
}

TEST_CASE("idempotency key validation rejects malformed keys with 422") {
    const std::vector<std::string> invalid = {"", " ", "-leading-dash", "_leading_underscore", "has space",
                                              "abc\n", "acentuación", "abc/def", "k" + std::string(80, 'x')};
    for (const std::string& key : invalid) {
        CHECK_THROWS_WITH_AS(
                risklens::validate_idempotency_key(key),
                "Idempotency-Key must match ^[A-Za-z0-9][A-Za-z0-9_.:-]*$ with 1 to 80 characters.",
                ApiException);
        try {
            risklens::validate_idempotency_key(key);
        } catch (const ApiException& ex) {
            CHECK_EQ(ex.status(), 422);
            CHECK_EQ(ex.code(), "INVALID_IDEMPOTENCY_KEY");
        }
    }
}
