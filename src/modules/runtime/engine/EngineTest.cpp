// The Gadget engine loader against a runtime.
//   engine_test RUNTIME COUNT     loads RUNTIME and expects COUNT machines with unique ids
//   engine_test RUNTIME --reject  RUNTIME is another edition's library under this edition's
//                                 file name; every edition exports the same functions, so
//                                 only the identity check may refuse it
#include "Engine.h"
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <utility>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: engine_test RUNTIME (COUNT | --reject)\n";
        return 2;
    }
    const std::string mode = argv[2];
    kiki::engine::Engine host;
    std::string error;
    const bool loaded = host.load(std::filesystem::absolute(argv[1]), error);
    if (mode == "--reject") {
        if (!loaded && error == "Incompatible Kiki engine build") {
            std::cout << error << '\n';
            return 0;
        }
        std::cerr << (loaded ? std::string("accepted another edition's runtime") : error) << '\n';
        return 1;
    }
    if (!loaded) {
        std::cerr << error << '\n';
        return 1;
    }
    std::set<std::pair<std::string, std::string>> machines;
    for (const auto& machine : host.catalog()) {
        if (machine.id.empty() || !machines.emplace(machine.system, machine.id).second) {
            std::cerr << "invalid catalog entry " << machine.system << ' ' << machine.id << '\n';
            return 1;
        }
    }
    const auto expected = std::strtoul(argv[2], nullptr, 10);
    if (machines.size() != expected) {
        std::cerr << "expected " << expected << " machines, found " << machines.size() << '\n';
        return 1;
    }
    std::cout << machines.size() << " machines\n";
    return 0;
}
