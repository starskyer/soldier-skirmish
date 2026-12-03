#pragma once
#include "model.h"
#include "sdlCanvas.h"
#include <array>
#include <filesystem>
#include <memory>
#include <string>

namespace skirmish {
class View : private SdlCanvas {
  public:
    explicit View(std::string title = "Soldier Skirmish");
    void render(const Model &model, int vision, double alpha = 0,
                const std::filesystem::path &screenshot = {});
    void toggleVelocities() { showVelocities_ = !showVelocities_; }
    void toggleInspection() { inspect_ = !inspect_; }
    void clearSelection() { selected_ = 0; }
    void followSoldier(UnitId id) { selected_ = id; }
    void selectSoldier(const Model &model, int vision, const SDL_MouseButtonEvent &event);
    int buttonAt(const SDL_MouseButtonEvent &event) const;

  private:
    using Texture = std::unique_ptr<SDL_Texture, TextureDelete>;

    std::unique_ptr<TTF_Font, FontDelete> font_;
    std::unique_ptr<TTF_Font, FontDelete> smallFont_;
    Texture baseTexture_;
    Texture fogTexture_;
    std::vector<SDL_FRect> fogDiscs_;
    bool showVelocities_ = false;
    bool inspect_ = false;
    UnitId selected_ = 0;
    std::optional<std::uint32_t> shownSeed_;
    std::string title_;
    Texture texture(const std::string &path);
    void drawFog(const Vision &vision, int mode, float cw, float ch, double alpha);
    void text(const std::string &value, int x, int y, bool centered = false,
              TTF_Font *font = nullptr);
};
} // namespace skirmish
