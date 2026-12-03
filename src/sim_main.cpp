#include "appOptions.h"
#include <iostream>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
std::filesystem::path executableDirectory([[maybe_unused]] const char *argument) {
#ifdef _WIN32
    // argv[0] uses the Windows code page; the executable path may contain Unicode.
    std::wstring executable(32768, L'\0');
    const auto size =
        GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (size == 0 || size >= executable.size())
        throw std::runtime_error("Cannot locate executable directory");
    executable.resize(size);
    return std::filesystem::path(executable).parent_path();
#else
    return std::filesystem::absolute(std::filesystem::u8path(argument)).parent_path();
#endif
}
} // namespace

int main(int argc, char **argv) {
    try {
        const auto assets = executableDirectory(argv[0]) / "assets";
        auto options = skirmish::parseOptions(argc, argv, assets);
        if (options.help) {
            skirmish::printHelp();
            return 0;
        }
        if (options.smoke || options.check || !options.screenshot.empty())
            throw std::invalid_argument("Use the graphical executable for SDL checks");
        auto model = skirmish::makeAppModel(options);
        return skirmish::runHeadless(model, options.ticks, options.requireFinished);
    } catch (const std::exception &error) {
        std::cerr << "Simulation: " << error.what() << '\n';
        return 1;
    }
}
