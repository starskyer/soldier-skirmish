#include "combat.h"
#include "drawPrimitives.h"
#include "movementLabView.h"
#include "runtimeAssets.h"
#include "view.h"
#include <cstring>
#include <iostream>

using namespace skirmish;
namespace {
using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
using Renderer = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>;
void check(bool valid, const char *message) {
    if (!valid)
        throw std::runtime_error(std::string(message) + ": " + SDL_GetError());
}
SDL_Color pixel(SDL_Surface *surface, int x, int y) {
    check(x >= 0 && y >= 0 && x < surface->w && y < surface->h, "Sample outside image");
    Uint32 packed = 0;
    std::memcpy(&packed, static_cast<Uint8 *>(surface->pixels) + y * surface->pitch + x * 4, 4);
    SDL_Color colour{};
    SDL_GetRGBA(packed, surface->format, &colour.r, &colour.g, &colour.b, &colour.a);
    return colour;
}
bool red(SDL_Color c) {
    return c.r > 170 && c.g < 120 && c.b < 140;
}
void strokeCoverage(int w, int h) {
    Surface surface(SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32),
                    SDL_FreeSurface);
    check(static_cast<bool>(surface), "Cannot allocate raster test");
    Renderer renderer(SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer);
    check(static_cast<bool>(renderer), "Cannot allocate software renderer");
    check(SDL_RenderSetLogicalSize(renderer.get(), WINDOW_WIDTH, WINDOW_HEIGHT) == 0,
          "Logical size");
    SDL_SetRenderDrawColor(renderer.get(), 255, 255, 255, 255);
    SDL_RenderClear(renderer.get());
    DrawPrimitives draw(renderer.get());
    const double scale =
        std::min(static_cast<double>(w) / WINDOW_WIDTH, static_cast<double>(h) / WINDOW_HEIGHT);
    const double left = (w - WINDOW_WIDTH * scale) / 2, top = (h - WINDOW_HEIGHT * scale) / 2;
    // Multiple fractional alignments expose loss of thin horizontal/vertical raster coverage.
    for (int i = 0; i < 5; ++i) {
        const float y = 100.13f + i * 27.19f, x = 320.17f + i * 29.23f;
        draw.line({50.3f, y}, {900.7f, y}, draw.size(1, 2), {230, 30, 30, 255});
        draw.line({x, 350.3f}, {x, 1100.7f}, draw.size(1, 2), {230, 30, 30, 255});
    }
    SDL_RenderFlush(renderer.get());
    for (int i = 0; i < 5; ++i) {
        const int y = static_cast<int>(top + (100.13 + i * 27.19) * scale);
        const int x = static_cast<int>(left + (320.17 + i * 29.23) * scale);
        int horizontal = 0, vertical = 0;
        for (int delta = -4; delta <= 4; ++delta) {
            horizontal +=
                red(pixel(surface.get(), static_cast<int>(left + 600 * scale), y + delta));
            vertical += red(pixel(surface.get(), x + delta, static_cast<int>(top + 700 * scale)));
        }
        check(horizontal >= 2 && vertical >= 2,
              "Scaled stroke lost its minimum two-pixel coverage");
    }
}
Model projectileScene(std::uint32_t seed, bool withRunner = false) {
    Chessboard board(12, 8, std::vector<int>(96),
                     {{{Team::Red, {1, 1}, {1, 3}}, {Team::Blue, {10, 6}, {10, 4}}}});
    SimulationOptions options;
    options.seed = seed;
    options.autoSpawn = false;
    options.baseAttacks = false;
    Model model(std::move(board), options);
    model.deploy(UnitKind::Archer, Team::Red, {4, 3});
    model.deploy(UnitKind::Archer, Team::Blue, {6, 3});
    if (withRunner)
        model.deploy(UnitKind::SiegeGun, Team::Red, {4, 5});
    model.start();
    for (int i = 0; i < 4; ++i)
        model.step();
    return model;
}
void projectileCoverage(View &view, SDL_Window *window, int w, int h,
                        const std::filesystem::path &directory) {
    SDL_SetWindowSize(window, w, h);
    SDL_PumpEvents();
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
    }
    // Exercise both short and maximum-width seed labels while resizing.
    auto model = projectileScene(w < 1000 ? 42u : 4294967295u);
    const auto path =
        directory / ("render-" + std::to_string(w) + "x" + std::to_string(h) + ".png");
    view.render(model, 0, 0.5, path);
    check(std::string(SDL_GetWindowTitle(window)) ==
              "Soldier Skirmish | Seed: " + std::to_string(model.seed()),
          "Window title does not identify the displayed battle seed");
    Surface loaded(IMG_Load(path.u8string().c_str()), SDL_FreeSurface);
    check(static_cast<bool>(loaded), "Cannot load captured frame");
    Surface image(SDL_ConvertSurfaceFormat(loaded.get(), SDL_PIXELFORMAT_RGBA32, 0),
                  SDL_FreeSurface);
    check(static_cast<bool>(image), "Cannot convert captured frame");
    const double scale = std::min(static_cast<double>(image->w) / WINDOW_WIDTH,
                                  static_cast<double>(image->h) / WINDOW_HEIGHT);
    const double left = (image->w - WINDOW_WIDTH * scale) / 2;
    const double top = (image->h - WINDOW_HEIGHT * scale) / 2;
    const auto &p = model.state().projectiles.front();
    const auto point = interpolate(p.previousPosition, p.position, 0.5);
    const int x = static_cast<int>(left + (point.x + 0.5) * WINDOW_WIDTH / 12 * scale);
    const int y = static_cast<int>(
        top +
        (BASEBAR_HEIGHT + (point.y + 0.5) * (WINDOW_HEIGHT - BASEBAR_HEIGHT - MENU_HEIGHT) / 8) *
            scale);
    int coloured = 0;
    for (int dy = -9; dy <= 9; ++dy)
        for (int dx = -24; dx <= 3; ++dx)
            coloured += red(pixel(image.get(), x + dx, y + dy));
    check(coloured >= 20, "Arrow collapsed into an indistinct thin line");
    std::cout << "PASS raster and projectile visibility at " << w << 'x' << h << '\n';
}
void pausedFrameCoverage(View &view, const std::filesystem::path &directory) {
    auto model = projectileScene(148, true);
    const auto path = directory / "pause-frame.png";
    const auto field = [&](double alpha) {
        view.render(model, 0, alpha, path);
        Surface input(IMG_Load(path.u8string().c_str()), SDL_FreeSurface);
        check(bool(input), "Missing pause capture");
        Surface frame(SDL_ConvertSurfaceFormat(input.get(), SDL_PIXELFORMAT_RGBA32, 0),
                      SDL_FreeSurface);
        check(bool(frame), "Cannot read pause capture");
        const double scale = std::min(double(frame->w) / WINDOW_WIDTH, double(frame->h) / WINDOW_HEIGHT);
        const double top = (frame->h - WINDOW_HEIGHT * scale) / 2;
        const int begin = int(std::ceil(top + BASEBAR_HEIGHT * scale));
        const int end = int(top + (WINDOW_HEIGHT - MENU_HEIGHT) * scale);
        std::vector<Uint8> result;
        for (int y = begin; y < end; ++y) {
            auto *row = static_cast<Uint8 *>(frame->pixels) + y * frame->pitch;
            result.insert(result.end(), row, row + frame->w * 4);
        }
        return result;
    };
    for (int tick = 0; tick < 2; ++tick) {
        check(!model.state().projectiles.empty(), "Pause scene needs an arrow in flight");
        const auto &runner = model.state().units.at(3);
        check(combatDistance(runner.previousPosition, runner.worldPosition) > .001,
              "Pause scene needs a moving body");
        const auto current = field(1);
        check(field(0) != current, "Running frames should interpolate motion");
        model.togglePause();
        check(field(0) == current && field(.5) == current, "Paused field differs from the completed tick");
        model.togglePause();
        check(model.step(), "Could not advance the pause test one tick");
    }
    std::filesystem::remove(path);
}
void velocityOverlayCoverage(View &view, const std::filesystem::path &directory) {
    Chessboard board(12, 8, std::vector<int>(96),
                     {{{Team::Red, {1, 1}, {1, 3}}, {Team::Blue, {10, 6}, {10, 4}}}});
    SimulationOptions options;
    options.autoSpawn = options.baseAttacks = false;
    Model model(std::move(board), options);
    model.deploy(UnitKind::Infantry, Team::Red, {4, 3});
    model.start();
    model.step();
    const auto path = directory / "velocities.png";
    for (bool enabled : {true, false}) {
        view.toggleVelocities();
        view.render(model, 0, 1, path);
        Surface input(IMG_Load(path.u8string().c_str()), SDL_FreeSurface);
        check(static_cast<bool>(input), "Missing velocity overlay capture");
        Surface image(SDL_ConvertSurfaceFormat(input.get(), SDL_PIXELFORMAT_RGBA32, 0),
                      SDL_FreeSurface);
        check(static_cast<bool>(image), "Cannot read velocity overlay");
        int yellow = 0, teal = 0;
        // Only inspect the playfield surrounding this soldier, excluding the menu legend.
        for (int y = image->h / 3; y < image->h * 2 / 3; ++y)
            for (int x = image->w / 3; x < image->w * 2 / 3; ++x) {
                const auto c = pixel(image.get(), x, y);
                yellow += c.r == 198 && c.g == 142 && c.b == 5;
                teal += c.r == 0 && c.g == 154 && c.b == 170;
            }
        check(enabled ? yellow > 3 && teal > 3 : yellow == 0 && teal == 0,
              "Velocity toggle did not show or hide both arrows");
    }
    std::filesystem::remove(path);
}
void fogCoverage(View &view, const std::filesystem::path &directory) {
    std::vector<int> terrain(16 * 12);
    terrain[6 * 16 + 6] = 1;
    Chessboard board(16, 12, std::move(terrain),
                     {{{Team::Red, {1, 1}, {1, 3}}, {Team::Blue, {14, 10}, {14, 8}}}});
    Model model(std::move(board));
    model.deploy(UnitKind::Archer, Team::Red, {6, 3});
    model.deploy(UnitKind::Infantry, Team::Blue, {12, 8});
    model.deploy(UnitKind::Archer, Team::Blue, {9, 2});
    const auto path = directory / "fog.png";
    for (int mode : {1, 2, 0}) {
        view.render(model, mode, 1, path);
        Surface input(IMG_Load(path.u8string().c_str()), SDL_FreeSurface);
        check(bool(input), "Missing fog frame");
        Surface frame(SDL_ConvertSurfaceFormat(input.get(), SDL_PIXELFORMAT_RGBA32, 0),
                      SDL_FreeSurface);
        check(bool(frame), "Could not read fog frame");
        const double k = std::min(double(frame->w) / WINDOW_WIDTH, double(frame->h) / WINDOW_HEIGHT);
        const auto shade = [&](Point p) {
            const double x = (p.x + .5) * WINDOW_WIDTH / 16;
            const double y = BASEBAR_HEIGHT + (p.y + .5) * (WINDOW_HEIGHT - BASEBAR_HEIGHT - MENU_HEIGHT) / 12;
            return pixel(frame.get(), int((frame->w - k * WINDOW_WIDTH) / 2 + k * x),
                         int((frame->h - k * WINDOW_HEIGHT) / 2 + k * y)).r;
        };
        const auto isFog = [](int shade) { return std::abs(shade - 145) <= 2; };
        // The red archer's circle bisects one wall tile. Red and blue both contribute to mode 0.
        check(isFog(shade({5.82, 6.18})), "Fog leaked outside the sight circle");
        const int wall = shade({5.82, 5.82}), blueScout = shade({9.25, 1.1});
        check(mode == 2 ? isFog(wall) : wall < 45, "Wrong red soldier sight in team view");
        check(mode == 1 ? isFog(blueScout) : blueScout > 240, "Wrong blue soldier sight in team view");
        // Both samples are in their base circle, outside every soldier's personal vision.
        const int redBase = shade({0.18, 4.12}), blueBase = shade({15.12, 7.85});
        check(mode == 2 ? isFog(redBase) : redBase > 240, "Red base revealed the wrong view");
        check(mode == 1 ? isFog(blueBase) : blueBase > 240, "Blue base revealed the wrong view");
        const int blueInfantry = shade({12.23, 8.06});
        check(mode == 1 ? isFog(blueInfantry) : blueInfantry < 75, "Enemy infantry leaked through fog");
    }
    std::filesystem::remove(path);
}
void centreSpaceCoverage() {
    MovementLabView view;
    SDL_Window *window = nullptr;
    SDL_Event event{};
    while (SDL_PollEvent(&event))
        if (event.type == SDL_WINDOWEVENT)
            window = SDL_GetWindowFromID(event.window.windowID);
    check(window != nullptr, "Missing clearance window");
    SDL_SetWindowSize(window, 800, 550);
    SDL_PumpEvents();
    MovementLab lab(MovementScene::Clearance);
    for (int i = 0; i < 400 && !lab.finished(); ++i)
        lab.step();
    view.toggleCentres();
    const auto path = std::filesystem::temp_directory_path() /
                      ("clearance-mask-" + std::to_string(SDL_GetPerformanceCounter()) + ".png");
    view.draw(lab, MovementScene::Clearance, true, false, 1, path);
    Surface loaded(IMG_Load(path.u8string().c_str()), SDL_FreeSurface);
    std::filesystem::remove(path);
    check(static_cast<bool>(loaded), "Cannot load centre-space frame");
    Surface frame(SDL_ConvertSurfaceFormat(loaded.get(), SDL_PIXELFORMAT_RGBA32, 0),
                  SDL_FreeSurface);
    check(static_cast<bool>(frame), "Cannot read centre-space colours");
    const double k = std::min(frame->w / 1080.0, frame->h / 686.0);
    const auto colourAt = [&](int x) {
        return pixel(frame.get(), static_cast<int>((frame->w - 1080 * k) / 2 + x * k),
                     static_cast<int>((frame->h - 686 * k) / 2 + 332 * k));
    };
    // Same point at each neck. It is inside the expanded archer on the left, free on the right.
    const auto blocked = colourAt(282), open = colourAt(808);
    check(blocked.r > blocked.g + 40 && open.g > open.r + 50,
          "Free or blocked centre-space band vanished at fractional scale");
}
} // namespace
int main(int argc, char **argv) {
    std::filesystem::path directory;
    const bool keep = argc == 3;
    try {
        check(argc == 2 || keep, "Expected assets and optional capture directory");
        SDL_SetMainReady();
        centreSpaceCoverage();
        setAssetDirectory(std::filesystem::u8path(argv[1]));
        View view;
        SDL_Window *window = nullptr;
        SDL_Event event{};
        while (SDL_PollEvent(&event))
            if (event.type == SDL_WINDOWEVENT)
                window = SDL_GetWindowFromID(event.window.windowID);
        check(window != nullptr, "Created window has no events");
        directory = keep ? std::filesystem::u8path(argv[2])
                         : std::filesystem::temp_directory_path() /
                               ("skirmish-render-" + std::to_string(SDL_GetPerformanceCounter()));
        std::filesystem::create_directories(directory);
        for (const auto size :
             {SDL_Point{540, 615}, SDL_Point{720, 820}, SDL_Point{1080, 1230},
              SDL_Point{1620, 1845}, SDL_Point{1000, 700}, SDL_Point{700, 1000}}) {
            strokeCoverage(size.x, size.y);
            projectileCoverage(view, window, size.x, size.y, directory);
            if (!keep)
                std::filesystem::remove(directory / ("render-" + std::to_string(size.x) + "x" +
                                                     std::to_string(size.y) + ".png"));
        }
        pausedFrameCoverage(view, directory);
        velocityOverlayCoverage(view, directory);
        fogCoverage(view, directory);
        if (!keep)
            std::filesystem::remove(directory);
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Render regression: " << e.what() << '\n';
        return 1;
    }
}
