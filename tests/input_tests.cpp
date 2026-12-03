#include "controller.h"
#include "movementLabView.h"
#include "runtimeAssets.h"
#include "view.h"
#include <cmath>
#include <iostream>
#include <tuple>

namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
SDL_Event click(SDL_Window *window, SDL_Renderer *renderer, int x, int y,
                Uint8 button = SDL_BUTTON_LEFT) {
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
    }
    event.type = SDL_MOUSEBUTTONDOWN;
    event.button.windowID = SDL_GetWindowID(window);
    event.button.button = button;
    event.button.state = SDL_PRESSED;
    // Feed window coordinates through SDL's real event filter, as native input would be.
    SDL_RenderLogicalToWindow(renderer, static_cast<float>(x), static_cast<float>(y),
                              &event.button.x, &event.button.y);
    check(SDL_PushEvent(&event) == 1, "Mouse event was not queued");
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_MOUSEBUTTONDOWN) {
            check(std::abs(event.button.x - x) <= 2 && std::abs(event.button.y - y) <= 2,
                  "SDL did not transform mouse input to logical coordinates");
            return event;
        }
    }
    throw std::runtime_error("Mouse event was not delivered");
}
SDL_Window *currentWindow() {
    SDL_Window *window = nullptr;
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_WINDOWEVENT)
            window = SDL_GetWindowFromID(event.window.windowID);
    }
    check(window != nullptr, "Created window did not emit a window event");
    return window;
}
void battleButtons() {
    skirmish::View view;
    SDL_Window *window = currentWindow();
    SDL_Event event{};
    auto *renderer = SDL_GetRenderer(window);
    check(renderer != nullptr, "Window has no renderer");
    const auto battleButton = [&](int x, int y, Uint8 button = SDL_BUTTON_LEFT) {
        return view.buttonAt(click(window, renderer, x, y, button).button);
    };
    for (const auto size :
         {SDL_Point{1080, 1230}, SDL_Point{540, 615}, SDL_Point{1000, 700}, SDL_Point{700, 1000}}) {
        SDL_SetWindowSize(window, size.x, size.y);
        SDL_PumpEvents();
        while (SDL_PollEvent(&event)) {
        }
        SDL_RenderClear(renderer);
        SDL_RenderPresent(renderer);
        for (int button = 0; button < 3; ++button)
            check(battleButton(WINDOW_WIDTH / 6 + button * WINDOW_WIDTH / 3,
                               WINDOW_HEIGHT - MENU_HEIGHT / 2) == button,
                  "Scaled button click selected the wrong action");
        check(battleButton(5, WINDOW_HEIGHT - MENU_HEIGHT / 2) == -1,
              "Menu margin activated a button");
        check(battleButton(WINDOW_WIDTH / 2, WINDOW_HEIGHT / 2) == -1,
              "Board click activated a button");
        check(battleButton(WINDOW_WIDTH / 6, WINDOW_HEIGHT - MENU_HEIGHT / 2, SDL_BUTTON_RIGHT) ==
                  -1,
              "Right click activated a button");
    }
}

void movementButtons() {
    using namespace skirmish;
    MovementLabView view;
    auto *window = currentWindow();
    auto *renderer = SDL_GetRenderer(window);
    for (auto size : {SDL_Point{1080, 686}, SDL_Point{690, 920}}) {
        SDL_SetWindowSize(window, size.x, size.y);
        SDL_PumpEvents();
        view.draw(MovementLab(MovementScene::Shared), MovementScene::Shared, true, false, 1);
        const auto control = [&](SDL_Event event) {
            return view.control(event, MovementScene::Shared);
        };
        for (size_t i = 0; i < LabPresets.size(); ++i) {
            const auto action =
                control(click(window, renderer, 70 + static_cast<int>(i) * 104, 95));
            check(action.action == LabAction::Scene && action.scene == LabPresets[i].scene,
                  "Scaled movement tab selected the wrong scene");
        }
        for (auto [x, action] : {std::pair{120, LabAction::Pause},
                                 {290, LabAction::Step},
                                 {450, LabAction::Restart},
                                 {640, LabAction::Speed}})
            check(control(click(window, renderer, x, 638)).action == action,
                  "Scaled movement playback button selected the wrong action");
        auto toggle = click(window, renderer, 900, 638);
        check(view.control(toggle, MovementScene::Routes).action == LabAction::NextTurn,
              "Route comparison next-turn button did not pause at a waypoint");
        SDL_Event key{};
        key.type = SDL_KEYDOWN;
        key.key.keysym.sym = SDLK_0;
        check(control(key).scene == MovementScene::Routes, "Route selection shortcut");
        key.key.keysym.sym = SDLK_t;
        check(view.control(key, MovementScene::Routes).action == LabAction::NextTurn,
              "Next turn shortcut");
        for (auto [keycode, expected, x, y] :
             {std::tuple{SDLK_c, LabAction::CycleRoutes, 980, 638},
              std::tuple{SDLK_z, LabAction::ToggleRouteZoom, 485, 37}}) {
            key.key.keysym.sym = keycode;
            auto button = click(window, renderer, x, y);
            check(view.control(key, MovementScene::Routes).action == expected &&
                      view.control(button, MovementScene::Routes).action == expected &&
                      control(button).action == LabAction::None,
                  "Route mode or zoom control selected the wrong action");
        }
        for (auto [sym, expected, x] : {std::tuple{SDLK_LEFT, LabAction::PreviousPortal, 695},
                                        std::tuple{SDLK_RIGHT, LabAction::NextPortal, 1018}}) {
            key.key.keysym.sym = sym;
            auto button = click(window, renderer, x, 571);
            check(view.control(key, MovementScene::Routes, RouteMode::Funnel).action == expected &&
                      view.control(button, MovementScene::Routes, RouteMode::Funnel).action ==
                          expected &&
                      view.control(button, MovementScene::Routes).action == LabAction::None,
                  "Portal inspector input escaped its route mode");
        }
        check(view.control(toggle, MovementScene::Clearance).action == LabAction::ToggleCentres &&
                  control(toggle).action == LabAction::None,
              "Centre-space button selected the wrong action");
        check(control(click(window, renderer, 530, 330)).action == LabAction::None,
              "A floor click activated a movement control");
    }
}
void replayControls(const std::filesystem::path &dir, bool startAtYield = false) {
    using namespace skirmish;
    const auto board = Chessboard::load(dir / "map.txt", dir / "base.txt");
    SimulationOptions options;
    options.seed = startAtYield ? 19 : 42;
    Model actual(board, options);
    View view;
    Controller controller(actual, view);
    for (auto key : {SDLK_SPACE, SDLK_SPACE, SDLK_n, SDLK_n, SDLK_TAB, SDLK_n, SDLK_ESCAPE}) {
        SDL_Event e{};
        e.type = SDL_KEYDOWN;
        e.key.keysym.sym = key;
        check(SDL_PushEvent(&e) == 1, "Cannot queue replay key");
    }
    controller.run(false, {}, 0, startAtYield ? 5000 : 0);
    options.anyAngle = false;
    Model expected(board, options);
    expected.start();
    expected.step();
    expected.stop();
    check(actual.fingerprint() == expected.fingerprint(),
          "Tab should replay the same seed with BFS; N advances one paused tick");
}
} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "Expected asset directory");
        SDL_SetMainReady();
        setAssetDirectory(std::filesystem::u8path(argv[1]));
        battleButtons();
        movementButtons();
        replayControls(std::filesystem::u8path(argv[1]));
        replayControls(std::filesystem::u8path(argv[1]), true);
        std::cout << "Battle and movement lab controls passed scaled-window hit tests.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Input regression: " << error.what() << '\n';
        return 1;
    }
}
