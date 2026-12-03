#pragma once
#include "movementLab.h"
#include "sdlCanvas.h"
#include <array>
#include <string>
#include <unordered_map>

namespace skirmish {
enum class LabAction {
    None,
    Pause,
    Step,
    Restart,
    Speed,
    Scene,
    ToggleCentres,
    NextTurn,
    CycleRoutes,
    PreviousPortal,
    NextPortal,
    ToggleRouteZoom
};

struct LabControl {
    LabAction action = LabAction::None;
    MovementScene scene = MovementScene::Shared;
};

struct LabPreset {
    MovementScene scene;
    const char *option, *label;
};
inline constexpr std::array<LabPreset, 10> LabPresets{{
    {MovementScene::Shared, "shared", "1 Shared"},
    {MovementScene::Swap, "swap", "2 Swap"},
    {MovementScene::HeadOn, "head-on", "3 Head-on"},
    {MovementScene::Crossing, "crossing", "4 Crossing"},
    {MovementScene::Overtake, "overtake", "5 Overtake"},
    {MovementScene::Stationary, "stationary", "6 Still"},
    {MovementScene::SiegeGate, "siege-gate", "7 Gate"},
    {MovementScene::SiegeFlank, "siege-flank", "8 Flank"},
    {MovementScene::Clearance, "clearance", "9 Clearance"},
    {MovementScene::Routes, "routes", "0 Routes"},
}};

class MovementLabView : private SdlCanvas {
  public:
    MovementLabView();
    LabControl control(const SDL_Event &event, MovementScene scene,
                       RouteMode mode = RouteMode::Grid) const;
    void toggleRouteZoom() { routeZoom_ = !routeZoom_; }
    void selectPortal(int offset, std::size_t count);
    void toggleCentres() { centres_ = !centres_; }
    void draw(const MovementLab &lab, MovementScene scene, bool paused, bool slow, double alpha,
              const std::filesystem::path &screenshot = {});

  private:
    using Font = std::unique_ptr<TTF_Font, FontDelete>;
    using Texture = std::unique_ptr<SDL_Texture, TextureDelete>;
    Font font_, titleFont_;
    std::unordered_map<std::string, Texture> labels_;
    Texture makeLabel(TTF_Font *font, const std::string &text);
    void label(const std::string &text, int x, int y, SDL_Color colour, bool centered = false);
    void place(SDL_Texture *texture, int x, int y, SDL_Color colour, bool centered = false);
    void drawWalkers(const MovementLab &lab, MovementScene scene, double alpha);
    void drawSiege(const SiegeLab &lab, double alpha);
    void drawClearance(const ClearanceLab &lab, double alpha);
    void drawRejoin(const RouteLab &lab, double alpha);
    void drawFunnel(const RouteLab &lab, double alpha);
    void drawRoutes(const RouteLab &lab, double alpha);
    Texture title_, siegeTitle_, clearanceTitle_, routeTitle_, rejoinTitle_, status_;
    std::array<Texture, 2> routeMeters_;
    std::array<std::string, 2> lastRouteMeters_;
    std::size_t selectedPortal_ = 0;
    bool centres_ = false, routeZoom_ = false;
    std::string lastStatus_;
};
} // namespace skirmish
