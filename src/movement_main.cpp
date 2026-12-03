#include "frameClock.h"
#include "movementLabView.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <iostream>
#include <optional>
#include <string_view>

namespace {
using namespace skirmish;
struct Options {
    MovementScene scene = MovementScene::Shared;
    std::optional<unsigned> smokeTicks;
    std::filesystem::path screenshot;
    bool centres = false;
    bool zoomCorner = false;
    RouteMode mode = RouteMode::Grid;
};
Options options(int argc, char **argv) {
    Options result;
    for (int i = 1; i < argc; ++i) {
        const std::string_view flag(argv[i]);
        if (flag == "--zoom-corner") {
            result.zoomCorner = true;
            continue;
        }
        if (flag == "--centres") {
            result.centres = true;
            continue;
        }
        if (++i == argc)
            throw std::invalid_argument("Missing argument for " + std::string(flag));
        const std::string_view value(argv[i]);
        if (flag == "--scene") {
            const auto preset = std::find_if(LabPresets.begin(), LabPresets.end(),
                                             [&](const LabPreset &p) { return p.option == value; });
            if (preset == LabPresets.end())
                throw std::invalid_argument("Unknown movement scene: " + std::string(value));
            result.scene = preset->scene;
        } else if (flag == "--route-mode") {
            if (value == "corners")
                result.mode = RouteMode::Corners;
            else if (value == "large")
                result.mode = RouteMode::Large;
            else if (value == "narrow")
                result.mode = RouteMode::Narrow;
            else if (value == "rejoin")
                result.mode = RouteMode::Rejoin;
            else if (value == "funnel")
                result.mode = RouteMode::Funnel;
            else if (value == "grid")
                result.mode = RouteMode::Grid;
            else
                throw std::invalid_argument("Unknown route mode");
        } else if (flag == "--smoke-ticks") {
            unsigned ticks = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), ticks);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
                ticks > 18000)
                throw std::invalid_argument("Expected 0..18000 ticks");
            result.smokeTicks = ticks;
        } else if (flag == "--screenshot")
            result.screenshot = std::filesystem::u8path(value);
        else
            throw std::invalid_argument("Unknown option: " + std::string(flag));
    }
    if (!result.screenshot.empty() && !result.smokeTicks)
        throw std::invalid_argument("--screenshot requires --smoke-ticks");
    return result;
}

void run(const Options &opts) {
    using Clock = std::chrono::steady_clock;
    MovementScene scene = opts.scene;
    auto mode = opts.mode;
    MovementLab lab(scene, mode);
    MovementLabView view;
    if (opts.zoomCorner)
        view.toggleRouteZoom();
    if (opts.centres)
        view.toggleCentres();
    if (opts.smokeTicks) {
        for (unsigned i = 0; i < *opts.smokeTicks && !lab.finished(); ++i)
            lab.step();
        view.draw(lab, scene, true, false, 1, opts.screenshot);
        return;
    }
    FixedStepClock clock;
    auto previous = Clock::now();
    bool paused = scene == MovementScene::Routes, slow = false, interpolateFrame = false;
    while (true) {
        const auto frameStart = Clock::now();
        SDL_Event e{};
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE))
                return;
            const LabControl action = view.control(e, scene, mode);
            if (action.action == LabAction::None)
                continue;
            switch (action.action) {
            case LabAction::PreviousPortal:
            case LabAction::NextPortal:
                view.selectPortal(action.action == LabAction::PreviousPortal ? -1 : 1,
                                  lab.routes()->channel->guide.portals.size());
                continue;
            case LabAction::ToggleCentres:
                view.toggleCentres();
                continue;
            case LabAction::Pause:
                if (lab.finished()) {
                    lab = MovementLab(scene, mode);
                    paused = false;
                } else
                    paused = !paused;
                break;
            case LabAction::ToggleRouteZoom:
                view.toggleRouteZoom();
                continue;
            case LabAction::CycleRoutes:
                switch (mode) {
                case RouteMode::Grid:
                    mode = RouteMode::Corners;
                    break;
                case RouteMode::Corners:
                    mode = RouteMode::Large;
                    break;
                case RouteMode::Large:
                    mode = RouteMode::Narrow;
                    break;
                case RouteMode::Narrow:
                    mode = RouteMode::Funnel;
                    break;
                case RouteMode::Funnel:
                    mode = RouteMode::Rejoin;
                    break;
                case RouteMode::Rejoin:
                    mode = RouteMode::Grid;
                    break;
                }
                lab = MovementLab(scene, mode);
                paused = true;
                break;
            case LabAction::NextTurn:
                paused = true;
                lab.stepToNextTurn();
                break;
            case LabAction::Step:
                paused = true;
                lab.step();
                break;
            case LabAction::Scene:
                scene = action.scene;
                lab = MovementLab(scene, mode);
                paused = scene == MovementScene::Routes;
                break;
            case LabAction::Restart:
                lab = MovementLab(scene, mode);
                paused = false;
                break;
            case LabAction::Speed:
                slow = !slow;
                break;
            case LabAction::None:
                break;
            }
            clock.reset();
            interpolateFrame = false;
            previous = Clock::now();
        }
        const auto now = Clock::now();
        const double elapsed = std::chrono::duration<double>(now - previous).count();
        previous = now;
        const int ticks = clock.consume(elapsed * (slow ? 0.5 : 1.0), !paused && !lab.finished());
        for (int i = 0; i < ticks; ++i)
            lab.step();
        if (ticks > 0)
            interpolateFrame = true;
        const double alpha = interpolateFrame && !paused && !lab.finished() ? clock.alpha() : 1.0;
        view.draw(lab, scene, paused, slow, alpha);
        const auto spent =
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - frameStart);
        if (spent.count() < 16)
            SDL_Delay(static_cast<Uint32>(16 - spent.count()));
    }
}
} // namespace

int main(int argc, char **argv) {
    SDL_SetMainReady();
    try {
        run(options(argc, argv));
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Movement Lab: " << error.what() << '\n';
        if (argc == 1)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Movement Lab", error.what(), nullptr);
        return 1;
    }
}
