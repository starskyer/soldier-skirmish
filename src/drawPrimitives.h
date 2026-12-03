#pragma once
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

namespace skirmish {
// Filled geometry avoids backend-dependent one-pixel lines shrinking below a raster pixel.
// Query again each frame: resizing or moving between DPI scales can change the renderer scale.
class DrawPrimitives {
  public:
    explicit DrawPrimitives(SDL_Renderer *renderer) : renderer_(renderer) {
        float x = 1, y = 1;
        SDL_RenderGetScale(renderer, &x, &y);
        scale_ = std::max(0.001f, std::min(x, y));
    }
    float size(float logical, float minimumPixels) const {
        return std::max(logical, minimumPixels / scale_);
    }
    void triangle(SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_Color colour) const {
        const SDL_Vertex vertices[] = {{a, colour, {}}, {b, colour, {}}, {c, colour, {}}};
        draw(vertices, 3);
    }
    void line(SDL_FPoint a, SDL_FPoint b, float width, SDL_Color colour) const {
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float length = std::hypot(dx, dy);
        if (length < 1e-6f) {
            disk(a, width / 2, colour);
            return;
        }
        if (dx == 0 || dy == 0) {
            // Give SDL the thickness directly. Reconstructing it from two rounded
            // vertices can turn a two-pixel stroke into 1.999 pixels before rasterization.
            const SDL_FRect rect = dx == 0
                ? SDL_FRect{a.x - width / 2, std::min(a.y, b.y), width, std::abs(dy)}
                : SDL_FRect{std::min(a.x, b.x), a.y - width / 2, std::abs(dx), width};
            fillRect(rect, colour);
            return;
        }
        const float nx = -dy / length * width / 2, ny = dx / length * width / 2;
        const SDL_Vertex vertices[] = {
            {{a.x + nx, a.y + ny}, colour, {}}, {{a.x - nx, a.y - ny}, colour, {}},
            {{b.x - nx, b.y - ny}, colour, {}}, {{a.x + nx, a.y + ny}, colour, {}},
            {{b.x - nx, b.y - ny}, colour, {}}, {{b.x + nx, b.y + ny}, colour, {}}};
        draw(vertices, 6);
    }
    void disk(SDL_FPoint centre, float radius, SDL_Color colour) const {
        ellipse(centre, radius, radius, colour);
    }
    void ellipse(SDL_FPoint centre, float rx, float ry, SDL_Color colour) const {
        constexpr int segments = 24;
        std::array<SDL_Vertex, segments * 3> vertices{};
        for (int i = 0; i < segments; ++i) {
            const float a = static_cast<float>(i * 6.283185307179586 / segments);
            const float b = static_cast<float>((i + 1) * 6.283185307179586 / segments);
            vertices[i * 3] = {centre, colour, {}};
            vertices[i * 3 + 1] = {
                {centre.x + rx * std::cos(a), centre.y + ry * std::sin(a)}, colour, {}};
            vertices[i * 3 + 2] = {
                {centre.x + rx * std::cos(b), centre.y + ry * std::sin(b)}, colour, {}};
        }
        draw(vertices.data(), static_cast<int>(vertices.size()));
    }
    void ring(SDL_FPoint centre, float radius, float width, SDL_Color colour) const {
        constexpr int segments = 24;
        for (int i = 0; i < segments; ++i) {
            const double a = i * 6.283185307179586 / segments;
            const double b = (i + 1) * 6.283185307179586 / segments;
            line({centre.x + radius * static_cast<float>(std::cos(a)),
                  centre.y + radius * static_cast<float>(std::sin(a))},
                 {centre.x + radius * static_cast<float>(std::cos(b)),
                  centre.y + radius * static_cast<float>(std::sin(b))},
                 width, colour);
        }
    }

  private:
    SDL_Renderer *renderer_;
    float scale_ = 1;
    void fillRect(const SDL_FRect &rect, SDL_Color colour) const {
        SDL_Color previous{};
        SDL_BlendMode blend;
        SDL_GetRenderDrawColor(renderer_, &previous.r, &previous.g, &previous.b, &previous.a);
        SDL_GetRenderDrawBlendMode(renderer_, &blend);
        SDL_SetRenderDrawColor(renderer_, colour.r, colour.g, colour.b, colour.a);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        const int result = SDL_RenderFillRectF(renderer_, &rect);
        SDL_SetRenderDrawBlendMode(renderer_, blend);
        SDL_SetRenderDrawColor(renderer_, previous.r, previous.g, previous.b, previous.a);
        if (result != 0)
            throw std::runtime_error(std::string("Rectangle drawing failed: ") + SDL_GetError());
    }
    void draw(const SDL_Vertex *vertices, int count) const {
        if (SDL_RenderGeometry(renderer_, nullptr, vertices, count, nullptr, 0) != 0)
            throw std::runtime_error(std::string("Geometry drawing failed: ") + SDL_GetError());
    }
};
} // namespace skirmish
