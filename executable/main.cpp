#include "emulation/emulator.hpp"

#include <exception>
#include <iostream>
#include <string_view>

#ifndef JUMBO64_VERSION
#define JUMBO64_VERSION "0.1.0"
#endif

namespace {

using jumbo64::emulation::EmulatorConfig;
using jumbo64::emulation::Region;

void print_usage(const char* executable) {
    std::cout
        << "Jumbo64 " << JUMBO64_VERSION << "\n"
        << "Nintendo 64 emulator\n\n"
        << "Usage: " << executable << " [options]\n\n"
        << "Options:\n"
        << "  --help       Show this help message\n"
        << "  --version    Show version information\n";
}

} // namespace

int main(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument{argv[i]};

        if (argument == "--help" || argument == "-h") {
            print_usage(argv[0]);
            return 0;
        }

        if (argument == "--version" || argument == "-v") {
            std::cout << "Jumbo64 " << JUMBO64_VERSION << '\n';
            return 0;
        }

        std::cerr << "Unknown option: " << argument << "\n\n";
        print_usage(argv[0]);
        return 2;
    }

    try {
        EmulatorConfig config{};
        config.region = Region::NTSC;

        jumbo64::emulation::Emulator emulator{config};
        emulator.initialize();

        std::cout << "Jumbo64 " << JUMBO64_VERSION << '\n'
                  << "Emulator core initialized successfully.\n"
                  << "Region: NTSC\n"
                  << "RDRAM: " << (emulator.console().rdram_size() / (1024 * 1024))
                  << " MiB\n"
                  << "\nThe application shell is running. CPU, RSP, RDP, "
                     "and the graphical frontend are not implemented yet.\n";

        emulator.shutdown();
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "Jumbo64 failed to start: " << exception.what() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "Jumbo64 failed to start due to an unknown error.\n";
        return 1;
    }
}
