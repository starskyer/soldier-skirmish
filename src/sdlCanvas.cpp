#include "sdlCanvas.h"
#include <algorithm>
#include <stdexcept>
#include <string>

namespace skirmish {
namespace {
using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
void require(bool valid, const char *message) {
    if (!valid)
        throw std::runtime_error(std::string(message) + ": " + SDL_GetError());
}
} // namespace
SdlRuntime::SdlRuntime() {
    try {
#if defined(_WIN32) && defined(SDL_HINT_WINDOWS_DPI_AWARENESS)
        SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
#endif
#if defined(_WIN32) && defined(SDL_HINT_WINDOWS_DPI_SCALING)
        SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");
#endif
        require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) == 0, "SDL initialization failed");
        require((IMG_Init(IMG_INIT_PNG) & IMG_INIT_PNG) != 0, "PNG initialization failed");
        require(TTF_Init() == 0, "Font initialization failed");
    } catch (...) {
        TTF_Quit();
        IMG_Quit();
        SDL_Quit();
        throw;
    }
}
SdlRuntime::~SdlRuntime() {
    TTF_Quit();
    IMG_Quit();
    SDL_Quit();
}
SdlCanvas::SdlCanvas(const char *title, int width, int height) {
    int w = width, h = height;
    SDL_Rect available{};
    if (SDL_GetDisplayUsableBounds(0, &available) == 0 && available.w > 0 && available.h > 0) {
        const double scale =
            std::min({1.0, static_cast<double>(std::max(240, available.w - 60)) / width,
                      static_cast<double>(std::max(300, available.h - 80)) / height});
        w = static_cast<int>(width * scale);
        h = static_cast<int>(height * scale);
    }
    window_.reset(
        SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                         SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
    require(static_cast<bool>(window_), "Window creation failed");
    renderer_.reset(SDL_CreateRenderer(window_.get(), -1,
                                       SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC));
    if (!renderer_)
        renderer_.reset(SDL_CreateRenderer(window_.get(), -1, SDL_RENDERER_SOFTWARE));
    require(static_cast<bool>(renderer_), "Renderer creation failed");
    require(SDL_RenderSetLogicalSize(renderer_.get(), width, height) == 0,
            "Logical size setup failed");
}
void SdlCanvas::capture(const std::filesystem::path &path) {
    int w = 0, h = 0, logicalW = 0, logicalH = 0;
    SDL_RenderGetLogicalSize(renderer_.get(), &logicalW, &logicalH);
    require(SDL_GetRendererOutputSize(renderer_.get(), &w, &h) == 0, "Capture size failed");
    Surface surface(SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32),
                    SDL_FreeSurface);
    require(static_cast<bool>(surface), "Capture allocation failed");
    // sdl2-compat reads only the logical viewport. Disable presentation after flushing to
    // capture the complete physical backbuffer, including letterbox margins, then restore it.
    require(SDL_RenderFlush(renderer_.get()) == 0, "Capture flush failed");
    require(SDL_RenderSetLogicalSize(renderer_.get(), 0, 0) == 0, "Capture viewport setup failed");
    SDL_RenderSetViewport(renderer_.get(), nullptr);
    const int captured = SDL_RenderReadPixels(renderer_.get(), nullptr, surface->format->format,
                                              surface->pixels, surface->pitch);
    const int restored = SDL_RenderSetLogicalSize(renderer_.get(), logicalW, logicalH);
    require(captured == 0, "Capture failed");
    require(restored == 0, "Capture viewport restore failed");
    require(IMG_SavePNG(surface.get(), path.u8string().c_str()) == 0, "PNG save failed");
}
} // namespace skirmish
