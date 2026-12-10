#include "appOptions.h"
#include "controller.h"
#include "runtimeAssets.h"
#include <iostream>

int main(int argc, char **argv) {
    try {
        SDL_SetMainReady();
        std::unique_ptr<char, decltype(&SDL_free)> base(SDL_GetBasePath(), SDL_free);
        if (!base)
            throw std::runtime_error("Cannot locate executable directory");
        auto options =
            skirmish::parseOptions(argc, argv, std::filesystem::u8path(base.get()) / "assets");
        if (options.help) {
            skirmish::printHelp();
            return 0;
        }
        if (options.headless) {
            auto model = skirmish::makeAppModel(options);
            return skirmish::runHeadless(model, options.ticks, options.requireFinished);
        }
        setAssetDirectory(options.assets);
        validateAssets();
        if (options.check) {
            std::cout << "Assets and map/base configuration are valid.\n";
            return 0;
        }
        skirmish::randomizeInteractiveSeed(options);
        auto model = skirmish::makeAppModel(options);
        skirmish::View view(options.firingDemo ? "Soldier Skirmish | Firing Positions Demo" : "Soldier Skirmish");
        if (options.inspect)
            view.toggleInspection();
        skirmish::Controller controller(model, view);
        controller.run(options.smoke, options.screenshot, options.smokeTicks,
                       options.inspectYield ? options.ticks : 0, options.firingDemo,
                       options.inspectTick, options.inspectUnit);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Soldier Skirmish: " << error.what() << '\n';
#ifdef _WIN32
        if (argc == 1)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Soldier Skirmish", error.what(),
                                     nullptr);
#endif
        return 1;
    }
}
