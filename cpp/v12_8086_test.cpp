#include "mooreader.h"
#include <iostream>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected MOO 1.2 fixture path");
        Moo::Reader reader;
        reader.AddFromFile(argv[1]);
        if (reader.GetHeader().GetVersionU16() != 0x0102 || reader.size() != 1)
            throw std::runtime_error("Wrong version or test count");
        const auto& test = *reader.begin();
        if (test.init_state.queue.bytes != std::vector<uint8_t>({0xFB, 0x90}) ||
            test.final_state.queue.bytes != std::vector<uint8_t>({0x90}))
            throw std::runtime_error("Queue contents changed");
        if (test.GetFinalRegister(Moo::REG16::FLAGS, true) != (0x0202 & 0x0FD5))
            throw std::runtime_error("Per-test flags mask was not applied");
        if (test.cycles.size() != 128) throw std::runtime_error("Wrong cycle count");
        const char* names[] = {"INTA", "IOR", "IOW", "HALT", "CODE", "MEMR", "MEMW", "PASV"};
        for (size_t index = 0; index < test.cycles.size(); ++index) {
            const auto& cycle = test.cycles[index];
            if (cycle.pin_bitfield0.intr != ((index & 0x10) != 0) ||
                cycle.pin_bitfield0.nmi != ((index & 0x20) != 0) ||
                cycle.pin_bitfield0.busy != ((index & 0x40) != 0) ||
                cycle.bus_status != index % 8)
                throw std::runtime_error("Cycle status changed");
            const std::string name = reader.GetBusStatusName(cycle.bus_status);
            if (name != names[index % 8])
                throw std::runtime_error("Wrong bus status name for " + std::to_string(cycle.bus_status) +
                    ": expected " + names[index % 8] + ", got " + name);
        }
        std::cout << "MOO 1.2 8086 compatibility passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
