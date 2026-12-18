#include <doctest.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "risklens/api.hpp"
#include "risklens/config.hpp"
#include "risklens/domain.hpp"
#include "risklens/errors.hpp"
#include "risklens/repository.hpp"
#include "risklens/service.hpp"
#include "test_support.hpp"

using json = nlohmann::json;
using risklens::ApiException;
using risklens::ApiRouter;
using risklens::Decision;
using risklens::EvaluationRequest;
using risklens::HttpRequest;
using risklens::HttpResponse;
using risklens::RiskConfig;

namespace {

const std::string kIdentifierMessage = "must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters)";

std::string valid_body(const std::string& customer = "CUST-1", std::int64_t amount = 2500,
                       const std::string& currency = "EUR", const std::string& card = "DE",
                       const std::string& ip = "DE") {
    return "{\"customerId\":\"" + customer + "\",\"merchantId\":\"MER-1\",\"amountMinor\":" + std::to_string(amount)
            + ",\"currency\":\"" + currency + "\",\"cardCountry\":\"" + card + "\",\"ipCountry\":\"" + ip + "\"}";
}

HttpRequest make_request(const std::string& method, const std::string& target, const std::string& body = "",
                         std::vector<std::pair<std::string, std::string>> headers = {}) {
    HttpRequest request;
    request.method = method;
    request.target = target;
    const std::size_t question = target.find('?');
    if (question == std::string::npos) {
        request.path = target;
    } else {
        request.path = target.substr(0, question);
        request.query = target.substr(question + 1);
    }
    for (auto& [name, value] : headers) {
        request.headers[name] = value;
    }
    request.body = body;
    return request;
}

HttpRequest post_json(const std::string& body, std::optional<std::string> idempotencyKey = std::nullopt) {
    std::vector<std::pair<std::string, std::string>> headers = {{"content-type", "application/json"}};
    if (idempotencyKey.has_value()) {
        headers.emplace_back("idempotency-key", *idempotencyKey);
    }
    return make_request("POST", "/evaluations", body, std::move(headers));
}

struct ApiFixture {
    risklens::EvaluationStore store;
    RiskConfig config;
    risklens::SequentialIdGenerator ids;
    std::int64_t now = testsupport::base_millis();
    risklens::EvaluationService service{store, config, [this] { return now; }, [this] { return ids.next(); }};
    ApiRouter router{service, store, config};

    json create(const std::string& body, std::optional<std::string> key = std::nullopt) {
        return json::parse(router.handle(post_json(body, std::move(key))).body);
    }
};

json parse_body(const HttpResponse& response) {
    return json::parse(response.body);
}

}  // namespace

TEST_CASE("request parsing accepts a valid evaluation payload") {
    const EvaluationRequest request = risklens::parse_evaluation_request(
            "{\n  \"customerId\": \"CUST-1\", \"merchantId\": \"MER-1\", \"amountMinor\": 60000,\n"
            "  \"currency\": \"EUR\", \"cardCountry\": \"DE\", \"ipCountry\": \"FR\"\n}");
    CHECK_EQ(request.customerId, "CUST-1");
    CHECK_EQ(request.merchantId, "MER-1");
    CHECK_EQ(request.amountMinor, 60'000);
    CHECK_EQ(request.currency, "EUR");
    CHECK_EQ(request.cardCountry, "DE");
    CHECK_EQ(request.ipCountry, "FR");

    const EvaluationRequest maxValue = risklens::parse_evaluation_request(valid_body("CUST-1", 9223372036854775807LL));
    CHECK_EQ(maxValue.amountMinor, 9223372036854775807LL);
}

TEST_CASE("request parsing rejects malformed, non-object, unknown-field and wrong-type bodies") {
    const std::vector<std::string> payloads = {
            "{\"customerId\":",
            "",
            "null",
            "[1,2]",
            "\"text\"",
            "42",
            "{\"customerId\":\"C1\",\"merchantId\":\"M1\",\"amountMinor\":100,\"currency\":\"EUR\","
            "\"cardCountry\":\"DE\",\"ipCountry\":\"DE\",\"extra\":true}",
            "{\"customerId\":\"C1\",\"merchantId\":\"M1\",\"amountMinor\":\"abc\",\"currency\":\"EUR\","
            "\"cardCountry\":\"DE\",\"ipCountry\":\"DE\"}",
            "{\"customerId\":1,\"merchantId\":\"M1\",\"amountMinor\":100,\"currency\":\"EUR\","
            "\"cardCountry\":\"DE\",\"ipCountry\":\"DE\"}",
            "{\"customerId\":\"C1\",\"merchantId\":\"M1\",\"amountMinor\":1.5,\"currency\":\"EUR\","
            "\"cardCountry\":\"DE\",\"ipCountry\":\"DE\"}",
            "{\"customerId\":\"C1\",\"merchantId\":\"M1\",\"amountMinor\":true,\"currency\":\"EUR\","
            "\"cardCountry\":\"DE\",\"ipCountry\":\"DE\"}",
            "{\"customerId\":\"C1\",\"merchantId\":\"M1\",\"amountMinor\":9223372036854775808,\"currency\":\"EUR\","
            "\"cardCountry\":\"DE\",\"ipCountry\":\"DE\"}",
            "{\"customerId\":\"C1\",\"merchantId\":\"M1\",\"amountMinor\":100,\"currency\":null,\"cardCountry\":[],"
            "\"ipCountry\":\"DE\"}"};
    for (const std::string& payload : payloads) {
        try {
            (void)risklens::parse_evaluation_request(payload);
            FAIL(("expected INVALID_REQUEST_BODY for payload: " + payload).c_str());
        } catch (const ApiException& ex) {
            CHECK_EQ(ex.status(), 422);
            CHECK_EQ(ex.code(), "INVALID_REQUEST_BODY");
            CHECK_EQ(std::string(ex.what()),
                     "Request body must be a valid JSON evaluation matching the schema without unknown fields.");
        }
    }
}

TEST_CASE("request parsing reports every invalid field sorted and joined with semicolons") {
    try {
        (void)risklens::parse_evaluation_request(valid_body("-bad", 0, "eur", "DEU", "f1"));
        FAIL("expected VALIDATION_FAILED");
    } catch (const ApiException& ex) {
        CHECK_EQ(ex.status(), 422);
        CHECK_EQ(ex.code(), "VALIDATION_FAILED");
        const std::string expected = "amountMinor: must be greater than or equal to 1; "
                                     "cardCountry: must match ^[A-Z]{2}$ (two uppercase letters); "
                                     "currency: must match ^[A-Z]{3}$ (three uppercase letters); "
                                     "customerId: " + kIdentifierMessage + "; "
                                     "ipCountry: must match ^[A-Z]{2}$ (two uppercase letters)";
        CHECK_EQ(std::string(ex.what()), expected);
    }
    try {
        (void)risklens::parse_evaluation_request(
                "{\"customerId\":\"CUST-1\",\"merchantId\":\"bad id\",\"amountMinor\":100,"
                "\"currency\":\"EUR\",\"cardCountry\":\"DE\",\"ipCountry\":\"DE\"}");
        FAIL("expected VALIDATION_FAILED");
    } catch (const ApiException& ex) {
        CHECK_EQ(std::string(ex.what()), "merchantId: " + kIdentifierMessage);
        CHECK_EQ(ex.code(), "VALIDATION_FAILED");
    }
    try {
        (void)risklens::parse_evaluation_request(
                "{\"customerId\":\"CUST-1\",\"merchantId\":\"MER-1\",\"amountMinor\":-5,"
                "\"currency\":\"EUR\",\"cardCountry\":\"DE\",\"ipCountry\":\"DE\"}");
        FAIL("expected VALIDATION_FAILED");
    } catch (const ApiException& ex) {
        CHECK_EQ(std::string(ex.what()), "amountMinor: must be greater than or equal to 1");
    }
}

TEST_CASE("request parsing reports missing and null fields as must not be null") {
    const std::string expected = "amountMinor: must not be null; cardCountry: must not be null; "
                                 "currency: must not be null; customerId: must not be null; "
                                 "ipCountry: must not be null; merchantId: must not be null";
    for (const std::string& payload : {std::string("{}"),
                                       std::string("{\"customerId\":\"C1\",\"merchantId\":\"M1\",\"amountMinor\":100,"
                                                   "\"currency\":\"EUR\",\"cardCountry\":\"DE\",\"ipCountry\":\"DE\","
                                                   "\"customerId\":null}")}) {
        std::string message;
        try {
            (void)risklens::parse_evaluation_request(payload);
        } catch (const ApiException& ex) {
            message = ex.what();
        }
        if (payload == "{}") {
            CHECK_EQ(message, expected);
        } else {
            // Duplicate keys: the last value wins, so customerId is null.
            CHECK(message.find("customerId: must not be null") != std::string::npos);
        }
    }
    try {
        (void)risklens::parse_evaluation_request(
                "{\"customerId\":\"C1\",\"merchantId\":\"M1\",\"amountMinor\":100,\"currency\":\"EUR\","
                "\"cardCountry\":\"DE\",\"ipCountry\":\"DE\",\"customerId\":null}");
        FAIL("expected VALIDATION_FAILED");
    } catch (const ApiException& ex) {
        CHECK_EQ(std::string(ex.what()), "customerId: must not be null");
        CHECK_EQ(ex.code(), "VALIDATION_FAILED");
    }
}

TEST_CASE("instant formatting produces ISO-8601 UTC timestamps") {
    CHECK_EQ(risklens::format_instant(0), "1970-01-01T00:00:00Z");
    CHECK_EQ(risklens::format_instant(testsupport::base_millis()), "2026-01-15T10:00:00Z");
    CHECK_EQ(risklens::format_instant(testsupport::base_millis() + 60'000), "2026-01-15T10:01:00Z");
    CHECK_EQ(risklens::format_instant(testsupport::epoch_millis(2024, 2, 29, 23, 59, 59)), "2024-02-29T23:59:59Z");
    CHECK_EQ(risklens::format_instant(testsupport::epoch_millis(2026, 12, 31, 23, 59, 59)), "2026-12-31T23:59:59Z");
    // Milliseconds are floored for display purposes.
    CHECK_EQ(risklens::format_instant(testsupport::base_millis() + 999), "2026-01-15T10:00:00Z");
}

TEST_CASE("JSON serializers emit the documented field order and envelope shapes") {
    ApiFixture f;
    const HttpResponse created = f.router.handle(post_json(valid_body("CUST-CROSS", 60'000, "EUR", "DE", "FR")));
    REQUIRE_EQ(created.status, 201);
    const std::string& body = created.body;
    const std::vector<std::string> keys = {"\"id\":\"evl_000000000000000000000001\"", "\"customerId\":\"CUST-CROSS\"",
                                           "\"merchantId\":\"MER-1\"", "\"amountMinor\":60000",
                                           "\"currency\":\"EUR\"", "\"cardCountry\":\"DE\"", "\"ipCountry\":\"FR\"",
                                           "\"score\":45", "\"decision\":\"REVIEW\"", "\"rulesVersion\":\"1\"",
                                           "\"createdAt\":\"2026-01-15T10:00:00Z\"", "\"ruleHits\":[",
                                           "\"code\":\"CROSS_BORDER\"", "\"points\":20",
                                           "\"description\":\"Card country DE differs from IP country FR.\"",
                                           "\"replayed\":false"};
    std::size_t previous = 0;
    for (const std::string& key : keys) {
        const std::size_t position = body.find(key);
        REQUIRE_MESSAGE(position != std::string::npos, key);
        CHECK(position >= previous);
        previous = position;
    }

    const HttpResponse list = f.router.handle(make_request("GET", "/evaluations"));
    REQUIRE_EQ(list.status, 200);
    const std::string& listBody = list.body;
    CHECK(listBody.rfind("{\"items\":[{\"id\":\"evl_000000000000000000000001\"", 0) == 0);
    CHECK(listBody.find("\"count\":1}") != std::string::npos);
    CHECK(listBody.find("\"replayed\":false") != std::string::npos);

    const HttpResponse empty = f.router.handle(make_request("GET", "/evaluations?decision=DECLINE"));
    CHECK_EQ(empty.body, "{\"items\":[],\"count\":0}");

    const HttpResponse health = f.router.handle(make_request("GET", "/health"));
    CHECK_EQ(health.body, "{\"status\":\"UP\",\"version\":\"1.0.0\",\"rulesVersion\":\"1\","
                          "\"counts\":{\"ALLOW\":0,\"REVIEW\":1,\"DECLINE\":0,\"total\":1}}");

    CHECK_EQ(risklens::error_to_json("SOME_CODE", "some message"),
             "{\"error\":{\"code\":\"SOME_CODE\",\"message\":\"some message\"}}");
}

TEST_CASE("router creates evaluations, returns Location and fetches them by id") {
    ApiFixture f;
    const HttpResponse created = f.router.handle(post_json(valid_body()));
    REQUIRE_EQ(created.status, 201);
    CHECK_EQ(created.headers.at("Content-Type"), "application/json");
    CHECK_EQ(created.headers.at("Location"), "/evaluations/evl_000000000000000000000001");
    const json body = parse_body(created);
    CHECK_EQ(body.at("id"), "evl_000000000000000000000001");
    CHECK_EQ(body.at("customerId"), "CUST-1");
    CHECK_EQ(body.at("merchantId"), "MER-1");
    CHECK_EQ(body.at("amountMinor"), 2500);
    CHECK_EQ(body.at("currency"), "EUR");
    CHECK_EQ(body.at("cardCountry"), "DE");
    CHECK_EQ(body.at("ipCountry"), "DE");
    CHECK_EQ(body.at("score"), 0);
    CHECK_EQ(body.at("decision"), "ALLOW");
    CHECK_EQ(body.at("rulesVersion"), "1");
    CHECK_EQ(body.at("createdAt"), "2026-01-15T10:00:00Z");
    CHECK(body.at("ruleHits").empty());
    CHECK_EQ(body.at("replayed"), false);

    const HttpResponse fetched = f.router.handle(make_request("GET", "/evaluations/evl_000000000000000000000001"));
    REQUIRE_EQ(fetched.status, 200);
    const json fetchedBody = parse_body(fetched);
    CHECK_EQ(fetchedBody.at("id"), "evl_000000000000000000000001");
    CHECK_EQ(fetchedBody.at("score"), 0);
    CHECK_EQ(fetchedBody.at("decision"), "ALLOW");
    CHECK_EQ(fetchedBody.at("replayed"), false);
    CHECK_FALSE(fetched.headers.count("Location") > 0);

    // Percent-encoded ids are decoded before lookup.
    const HttpResponse encoded = f.router.handle(make_request("GET", "/evaluations/evl%5F000000000000000000000001"));
    CHECK_EQ(encoded.status, 200);
    CHECK_EQ(parse_body(encoded).at("id"), "evl_000000000000000000000001");
}

TEST_CASE("router returns 404 EVALUATION_NOT_FOUND for unknown ids") {
    ApiFixture f;
    const HttpResponse response = f.router.handle(make_request("GET", "/evaluations/evl_missing"));
    CHECK_EQ(response.status, 404);
    CHECK_EQ(response.body,
             "{\"error\":{\"code\":\"EVALUATION_NOT_FOUND\",\"message\":\"Evaluation 'evl_missing' was not found.\"}}");
}

TEST_CASE("router handles idempotent replay, conflicts and content type rules") {
    ApiFixture f;
    const std::string payload = valid_body("CUST-I1", 60'000, "EUR", "DE", "FR");
    const HttpResponse first = f.router.handle(post_json(payload, std::string("idem-key-1")));
    REQUIRE_EQ(first.status, 201);
    CHECK_EQ(first.headers.at("Location"), "/evaluations/evl_000000000000000000000001");
    CHECK_EQ(parse_body(first).at("replayed"), false);

    const HttpResponse replay = f.router.handle(post_json(payload, std::string("idem-key-1")));
    CHECK_EQ(replay.status, 200);
    CHECK_FALSE(replay.headers.count("Location") > 0);
    CHECK_EQ(parse_body(replay).at("id"), "evl_000000000000000000000001");
    CHECK_EQ(parse_body(replay).at("replayed"), true);
    CHECK_EQ(parse_body(replay).at("score"), 45);

    const HttpResponse conflict =
            f.router.handle(post_json(valid_body("CUST-I1", 65'000, "EUR", "DE", "FR"), std::string("idem-key-1")));
    CHECK_EQ(conflict.status, 409);
    CHECK_EQ(conflict.body,
             "{\"error\":{\"code\":\"IDEMPOTENCY_KEY_REUSED\","
             "\"message\":\"Idempotency-Key was already used with a different payload.\"}}");
    CHECK_EQ(parse_body(f.router.handle(make_request("GET", "/health"))).at("counts").at("total"), 1);
    CHECK_EQ(parse_body(f.router.handle(post_json(payload, std::string("idem-key-1")))).at("replayed"), true);

    const HttpResponse invalidKey = f.router.handle(post_json(payload, std::string("has space")));
    CHECK_EQ(invalidKey.status, 422);
    const json invalidKeyBody = parse_body(invalidKey);
    CHECK_EQ(invalidKeyBody.at("error").at("code"), "INVALID_IDEMPOTENCY_KEY");
    CHECK_EQ(invalidKeyBody.at("error").at("message"),
             "Idempotency-Key must match ^[A-Za-z0-9][A-Za-z0-9_.:-]*$ with 1 to 80 characters.");
    CHECK_EQ(invalidKeyBody.at("error").size(), 2U);

    const HttpResponse noContentType = f.router.handle(make_request("POST", "/evaluations", payload));
    CHECK_EQ(noContentType.status, 415);
    CHECK_EQ(parse_body(noContentType).at("error").at("code"), "UNSUPPORTED_MEDIA_TYPE");
    CHECK_EQ(parse_body(noContentType).at("error").at("message"), "Content-Type must be application/json.");

    const HttpResponse plain =
            f.router.handle(make_request("POST", "/evaluations", "not json", {{"content-type", "text/plain"}}));
    CHECK_EQ(plain.status, 415);

    const HttpResponse charset = f.router.handle(make_request(
            "POST", "/evaluations", payload, {{"content-type", " Application/JSON ; charset=utf-8"}}));
    CHECK_EQ(charset.status, 201);

    const HttpResponse form = f.router.handle(make_request(
            "POST", "/evaluations", payload, {{"content-type", "application/x-www-form-urlencoded"}}));
    CHECK_EQ(form.status, 415);
}

TEST_CASE("router returns 405 METHOD_NOT_ALLOWED with Allow headers") {
    ApiFixture f;
    const HttpResponse healthPost = f.router.handle(make_request("POST", "/health"));
    CHECK_EQ(healthPost.status, 405);
    CHECK_EQ(healthPost.headers.at("Allow"), "GET");
    CHECK_EQ(parse_body(healthPost).at("error").at("code"), "METHOD_NOT_ALLOWED");
    CHECK_EQ(parse_body(healthPost).at("error").at("message"), "HTTP method is not supported for this resource.");

    const HttpResponse listPut = f.router.handle(make_request("PUT", "/evaluations", "{}"));
    CHECK_EQ(listPut.status, 405);
    CHECK_EQ(listPut.headers.at("Allow"), "GET, POST");

    const HttpResponse listDelete = f.router.handle(make_request("DELETE", "/evaluations"));
    CHECK_EQ(listDelete.status, 405);

    const HttpResponse deleteById = f.router.handle(make_request("DELETE", "/evaluations/evl_000000000000000000000001"));
    CHECK_EQ(deleteById.status, 405);
    CHECK_EQ(deleteById.headers.at("Allow"), "GET");

    const HttpResponse postById = f.router.handle(make_request("POST", "/evaluations/evl_1"));
    CHECK_EQ(postById.status, 405);
    CHECK_EQ(postById.headers.at("Allow"), "GET");
}

TEST_CASE("router returns 404 NOT_FOUND for unknown routes") {
    ApiFixture f;
    for (const std::string& target : {std::string("/does-not-exist"), std::string("/health/"), std::string("/healthz"),
                                      std::string("/evaluations/"), std::string("/evaluations/evl_1/extra"),
                                      std::string("/evaluationsX"), std::string("/")}) {
        const HttpResponse response = f.router.handle(make_request("GET", target));
        CHECK_EQ(response.status, 404);
        CHECK_EQ(response.body, "{\"error\":{\"code\":\"NOT_FOUND\",\"message\":\"Resource not found.\"}}");
    }
}

TEST_CASE("router lists with decision, customer and limit filters and rejects invalid parameters") {
    ApiFixture f;
    f.create(valid_body("CUST-A", 1000));
    f.now += 60'000;
    f.create(valid_body("CUST-B", 60'000, "EUR", "DE", "FR"));
    f.now += 60'000;
    f.create(valid_body("CUST-A", 150'000, "EUR", "DE", "FR"));
    f.now += 60'000;
    f.create(valid_body("CUST-C", 150'000, "USD", "US", "NG"));
    f.now += 60'000;
    f.create(valid_body("CUST-A", 1000));
    f.now += 60'000;
    f.create(valid_body("CUST-A", 1000));
    f.now += 60'000;
    f.create(valid_body("CUST-C", 1000));

    auto list_ids = [&f](const std::string& query) {
        const HttpResponse response = f.router.handle(make_request("GET", "/evaluations" + query));
        REQUIRE_EQ(response.status, 200);
        const json body = parse_body(response);
        CHECK_EQ(body.at("count"), static_cast<int>(body.at("items").size()));
        std::vector<std::string> ids;
        for (const json& item : body.at("items")) {
            ids.push_back(item.at("id").get<std::string>());
        }
        return ids;
    };
    const std::string id1 = "evl_000000000000000000000001";
    const std::string id2 = "evl_000000000000000000000002";
    const std::string id3 = "evl_000000000000000000000003";
    const std::string id4 = "evl_000000000000000000000004";
    const std::string id5 = "evl_000000000000000000000005";
    const std::string id6 = "evl_000000000000000000000006";
    const std::string id7 = "evl_000000000000000000000007";

    CHECK_EQ(list_ids(""), (std::vector<std::string>{id7, id6, id5, id4, id3, id2, id1}));
    CHECK_EQ(list_ids("?customerId=CUST-A"), (std::vector<std::string>{id6, id5, id3, id1}));
    CHECK_EQ(list_ids("?decision=REVIEW"), (std::vector<std::string>{id3, id2}));
    CHECK_EQ(list_ids("?decision=DECLINE"), (std::vector<std::string>{id4}));
    CHECK_EQ(list_ids("?decision=REVIEW&customerId=CUST-B"), (std::vector<std::string>{id2}));
    CHECK_EQ(list_ids("?decision=ALLOW&customerId=CUST-C"), (std::vector<std::string>{id7}));
    CHECK_EQ(list_ids("?limit=2"), (std::vector<std::string>{id7, id6}));
    CHECK_EQ(list_ids("?customerId=CUST-A&limit=1"), (std::vector<std::string>{id6}));
    CHECK_EQ(list_ids("?limit=200").size(), 7U);
    CHECK_EQ(list_ids("?limit=%2B5").size(), 5U);
    CHECK_EQ(list_ids("?decision=DECLINE&customerId=CUST-A"), std::vector<std::string>{});
    CHECK_EQ(list_ids("?unknown=value&decision=ALLOW&decision=REVIEW"), (std::vector<std::string>{id3, id2}));
    CHECK_EQ(list_ids("?customerId=CUST%2DA"), (std::vector<std::string>{id6, id5, id3, id1}));

    const json all = parse_body(f.router.handle(make_request("GET", "/evaluations")));
    CHECK_EQ(all.at("items").at(0).at("createdAt"), "2026-01-15T10:06:00Z");
    CHECK_EQ(all.at("items").at(4).at("createdAt"), "2026-01-15T10:02:00Z");
    CHECK_EQ(all.at("items").at(6).at("createdAt"), "2026-01-15T10:00:00Z");
    CHECK_EQ(all.at("items").at(3).at("decision"), "DECLINE");
    CHECK_EQ(all.at("items").at(3).at("ruleHits").size(), 3U);
    CHECK_EQ(all.at("items").at(5).at("ruleHits").at(0).at("code"), "CROSS_BORDER");

    auto expectBadQuery = [&f](const std::string& query, const std::string& message) {
        const HttpResponse response = f.router.handle(make_request("GET", "/evaluations?" + query));
        CHECK_EQ(response.status, 400);
        const json body = parse_body(response);
        CHECK_EQ(body.at("error").at("code"), "INVALID_QUERY_PARAMETER");
        CHECK_EQ(body.at("error").at("message"), message);
    };
    const std::string invalidDecision = "decision must be one of ALLOW, REVIEW, DECLINE.";
    const std::string invalidLimit = "limit must be between 1 and 200.";
    const std::string invalidCustomer = "customerId must match ^[A-Za-z0-9][A-Za-z0-9_-]{0,39}$ (1-40 characters).";
    expectBadQuery("decision=MAYBE", invalidDecision);
    expectBadQuery("decision=allow", invalidDecision);
    expectBadQuery("decision=", invalidDecision);
    expectBadQuery("limit=0", invalidLimit);
    expectBadQuery("limit=201", invalidLimit);
    expectBadQuery("limit=-1", invalidLimit);
    expectBadQuery("limit=abc", "Invalid value for query parameter 'limit'.");
    expectBadQuery("limit=", "Invalid value for query parameter 'limit'.");
    expectBadQuery("limit=+", "Invalid value for query parameter 'limit'.");
    expectBadQuery("limit=+5", "Invalid value for query parameter 'limit'.");  // '+' decodes to a space in a query
    expectBadQuery("limit=99999999999", "Invalid value for query parameter 'limit'.");
    expectBadQuery("customerId=-bad", invalidCustomer);
    expectBadQuery("customerId=" + std::string(41, 'a'), invalidCustomer);
    expectBadQuery("customerId=", invalidCustomer);
}

TEST_CASE("router health endpoint reports counts by decision and can use a custom version") {
    ApiFixture f;
    auto health = [&f] { return parse_body(f.router.handle(make_request("GET", "/health"))); };
    json initial = health();
    CHECK_EQ(initial.at("status"), "UP");
    CHECK_EQ(initial.at("version"), "1.0.0");
    CHECK_EQ(initial.at("rulesVersion"), "1");
    CHECK_EQ(initial.at("counts").at("ALLOW"), 0);
    CHECK_EQ(initial.at("counts").at("REVIEW"), 0);
    CHECK_EQ(initial.at("counts").at("DECLINE"), 0);
    CHECK_EQ(initial.at("counts").at("total"), 0);

    f.create(valid_body("CUST-H1", 2500));
    f.create(valid_body("CUST-H2", 60'000, "EUR", "DE", "FR"));
    f.create(valid_body("CUST-H3", 150'000, "USD", "US", "NG"));
    f.create(valid_body("CUST-H3", 150'000, "USD", "US", "NG"));
    json after = health();
    CHECK_EQ(after.at("counts").at("ALLOW"), 1);
    CHECK_EQ(after.at("counts").at("REVIEW"), 2);
    CHECK_EQ(after.at("counts").at("DECLINE"), 1);
    CHECK_EQ(after.at("counts").at("total"), 4);

    RiskConfig custom;
    custom.rulesVersion = "2026.1";
    ApiRouter customRouter(f.service, f.store, custom, "2.0.0");
    const json customHealth = parse_body(customRouter.handle(make_request("GET", "/health")));
    CHECK_EQ(customHealth.at("version"), "2.0.0");
    CHECK_EQ(customHealth.at("rulesVersion"), "2026.1");
    CHECK_EQ(customHealth.at("counts").at("total"), 4);

    ApiRouter blankVersion(f.service, f.store, f.config, "");
    CHECK_EQ(parse_body(blankVersion.handle(make_request("GET", "/health"))).at("version"), "unknown");
}

TEST_CASE("router converts unexpected failures into a 500 INTERNAL_ERROR envelope") {
    testsupport::TempDir dir;
    // A regular file where the snapshot parent directory should be makes persisting an insert fail.
    const auto blocker = dir.file("blocked");
    testsupport::TempDir::write_file(blocker, "not a directory");
    risklens::EvaluationStore store(blocker / "store.json");
    const RiskConfig config;
    risklens::SequentialIdGenerator ids;
    risklens::EvaluationService service(store, config, testsupport::base_millis, [&ids] { return ids.next(); });
    ApiRouter router(service, store, config);

    const HttpResponse response = router.handle(post_json(valid_body()));
    CHECK_EQ(response.status, 500);
    CHECK_EQ(response.body, "{\"error\":{\"code\":\"INTERNAL_ERROR\",\"message\":\"Unexpected server error.\"}}");
    CHECK_EQ(parse_body(router.handle(make_request("GET", "/health"))).at("counts").at("total"), 0);
    CHECK_EQ(router.handle(make_request("GET", "/evaluations")).body, "{\"items\":[],\"count\":0}");
}
