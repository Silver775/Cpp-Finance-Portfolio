#include <iostream>
#include <string>
#include <vector>

#include "finroute/cli.hpp"

int main(int argc, char** argv) {
    std::vector<std::string> args;
    args.reserve(argc > 1 ? static_cast<std::size_t>(argc - 1) : 0U);
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    return finroute::execute(args, std::cout, std::cerr);
}
