#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "risklens/api.hpp"
#include "risklens/config.hpp"
#include "risklens/demo.hpp"
#include "risklens/http.hpp"
#include "risklens/service.hpp"

namespace {

constexpr int kExitFatal = 12;

std::int64_t demo_clock_millis() {
    using namespace std::chrono;
    const sys_days day = year{2026} / 1 / 15;
    const sys_seconds instant = day + hours{10};
    return duration_cast<milliseconds>(instant.time_since_epoch()).count();
}

std::int64_t system_clock_millis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
            .count();
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args;
    args.reserve(argc > 1 ? static_cast<std::size_t>(argc - 1) : 0U);
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    for (const std::string& arg : args) {
        if (arg == "--help" || arg == "-h") {
            std::cout << risklens::usage_text();
            return 0;
        }
    }
    for (const std::string& arg : args) {
        if (arg == "--version" || arg == "-V") {
            std::cout << "risklens " << risklens::kVersion << '\n';
            return 0;
        }
    }

    risklens::CliOptions options;
    try {
        options = risklens::parse_cli(args);
    } catch (const risklens::ConfigError& ex) {
        std::cerr << "error: " << ex.what() << '\n';
        return kExitFatal;
    }

    try {
        if (options.mode == risklens::CliOptions::Mode::Demo) {
            risklens::EvaluationStore store;  // in-memory
            risklens::SequentialIdGenerator ids;
            risklens::EvaluationService service(store, options.config, demo_clock_millis,
                                                [&ids] { return ids.next(); });
            risklens::DemoRunner runner(service, store, options.config);
            runner.run(std::cout);
            return 0;
        }

        risklens::EvaluationStore store(options.storePath);
        risklens::RandomIdGenerator ids;
        risklens::EvaluationService service(store, options.config, system_clock_millis,
                                            [&ids] { return ids.next(); });
        risklens::ApiRouter router(service, store, options.config, risklens::kVersion);
        risklens::HttpServer server(options.host, options.port,
                                    [&router](const risklens::HttpRequest& request) { return router.handle(request); });
        std::cout << "RISKLENS API listening on http://" << options.host << ":" << server.port()
                  << " (store: " << options.storePath << ")" << std::endl;
        server.start();
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "error: " << ex.what() << '\n';
        return kExitFatal;
    }
}
