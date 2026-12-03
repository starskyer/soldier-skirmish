#pragma once
#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>
#include <filesystem>
#include <memory>

namespace skirmish {
class SdlRuntime {
  public:
    SdlRuntime();
    ~SdlRuntime();
    SdlRuntime(const SdlRuntime &) = delete;
    SdlRuntime &operator=(const SdlRuntime &) = delete;
};
struct WindowDelete {
    void operator()(SDL_Window *p) const { SDL_DestroyWindow(p); }
};
struct RendererDelete {
    void operator()(SDL_Renderer *p) const { SDL_DestroyRenderer(p); }
};
struct TextureDelete {
    void operator()(SDL_Texture *p) const { SDL_DestroyTexture(p); }
};
struct FontDelete {
    void operator()(TTF_Font *p) const { TTF_CloseFont(p); }
};
class SdlCanvas {
  public:
    SdlCanvas(const char *title, int width, int height);
    void capture(const std::filesystem::path &path);

  protected:
    SdlRuntime runtime_;
    std::unique_ptr<SDL_Window, WindowDelete> window_;
    std::unique_ptr<SDL_Renderer, RendererDelete> renderer_;
};
} // namespace skirmish
