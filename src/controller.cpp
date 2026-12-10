#include "controller.h"
#include <algorithm>
#include <chrono>
#include <iostream>

namespace skirmish {
void Controller::run(bool smokeTest, const std::filesystem::path &screenshot, int smokeTicks,
                     Tick seekYieldLimit, bool pauseAfterFirstTick, Tick inspectTick, UnitId inspectUnit) {
    const Model initial = model_;
    if (inspectUnit) {
        model_.start();
        while (model_.state().tick < inspectTick && model_.state().status == MatchStatus::Running)
            model_.step();
        model_.togglePause();
        view_.followSoldier(inspectUnit);
    }
    if (seekYieldLimit && model_.anyAngle()) {
        model_.start();
        UnitId requester = 0;
        while (!requester && model_.state().tick < seekYieldLimit && model_.step()) {
            for (const auto &[id, u] : model_.state().units)
                if (u.passage && u.passage->helper) {
                    requester = id;
                    break;
                }
        }
        if (requester) {
            model_.togglePause();
            view_.followSoldier(requester);
        } else
            model_ = initial;
    }
    if (pauseAfterFirstTick && model_.state().status == MatchStatus::Ready) {
        model_.start();
        model_.step();
        model_.togglePause();
    }
    view_.render(model_, vision_);
    if (smokeTest) {
        if (model_.state().status == MatchStatus::Paused)
            model_.togglePause();
        model_.start();
        for (int i = 0; i < smokeTicks && !finished(model_.state().status); ++i)
            model_.step();
        model_.togglePause();
        view_.render(model_, vision_, 0, screenshot);
        model_.stop();
        std::cout << "SDL startup, active/paused rendering and shutdown passed.\n";
        return;
    }
    using Clock = std::chrono::steady_clock;
    auto previous = Clock::now();
    std::optional<Clock::time_point> ended;
    FixedStepClock timer;
    SDL_Event event{};
    bool pending = false, quit = false;
    bool showCurrentUntilStep = false;
    while (!quit) {
        const auto frameStart = Clock::now();
        bool resetClock = false;
        const auto handle = [&](const SDL_Event &e) {
            if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) {
                quit = true;
                return;
            }
            if (e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_v)
                view_.toggleVelocities();
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                const auto key = e.key.keysym.sym;
                if (key == SDLK_m)
                    view_.toggleInspection();
                if (key == SDLK_TAB) {
                    const bool anyAngle = !model_.anyAngle();
                    const auto status = model_.state().status;
                    model_ = initial;
                    model_.setNavigationBeforeStart(anyAngle);
                    if (status != MatchStatus::Ready)
                        model_.start();
                    if (status == MatchStatus::Paused)
                        model_.togglePause();
                    view_.clearSelection();
                    ended.reset();
                    timer.reset();
                    resetClock = true;
                }
                if (key == SDLK_SPACE) {
                    if (model_.state().status == MatchStatus::Ready)
                        model_.start();
                    else
                        model_.togglePause();
                    resetClock = true;
                }
                if (key == SDLK_n && model_.state().status == MatchStatus::Paused) {
                    model_.togglePause();
                    model_.step();
                    model_.togglePause();
                    resetClock = true;
                }
            }
            if (e.type == SDL_MOUSEBUTTONDOWN) {
                switch (view_.buttonAt(e.button)) {
                case 0:
                    if (model_.state().status == MatchStatus::Ready) {
                        model_.start();
                        timer.reset();
                        resetClock = true;
                    }
                    break;
                case 1:
                    if (model_.state().status == MatchStatus::Running ||
                        model_.state().status == MatchStatus::Paused) {
                        model_.togglePause();
                        resetClock = true;
                    }
                    break;
                case 2:
                    vision_ = (vision_ + 1) % 3;
                    break;
                default:
                    view_.selectSoldier(model_, vision_, e.button);
                    break;
                }
            }
        };
        if (pending) {
            handle(event);
            pending = false;
        }
        while (SDL_PollEvent(&event))
            handle(event);
        if (quit)
            break;
        const auto now = Clock::now();
        if (resetClock) {
            previous = now;
            timer.reset();
            showCurrentUntilStep = true;
        }
        const double elapsed = std::chrono::duration<double>(now - previous).count();
        previous = now;
        const int steps = timer.consume(elapsed, model_.state().status == MatchStatus::Running);
        for (int i = 0; i < steps; ++i)
            model_.step();
        if (steps > 0)
            showCurrentUntilStep = false;
        view_.render(model_, vision_, showCurrentUntilStep ? 1.0 : timer.alpha());
        if (finished(model_.state().status)) {
            if (!ended)
                ended = Clock::now();
            if (Clock::now() - *ended >= std::chrono::seconds(3))
                quit = true;
        }
        const auto spent =
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - frameStart)
                .count();
        if (!quit)
            pending = SDL_WaitEventTimeout(
                          &event, static_cast<int>(std::max<std::int64_t>(1, 16 - spent))) == 1;
    }
    model_.stop();
}
} // namespace skirmish
