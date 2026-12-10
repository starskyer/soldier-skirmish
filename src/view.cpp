#include "view.h"
#include "combat.h"
#include "drawPrimitives.h"
#include "runtimeAssets.h"
#include "steering.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace skirmish {
namespace {
constexpr int Width = WINDOW_WIDTH, Height = WINDOW_HEIGHT, BaseBar = BASEBAR_HEIGHT,
              Menu = MENU_HEIGHT;
using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
bool viewerSees(const Vision &vision, int mode, const Soldier &unit) {
    return mode == 0 || mode == static_cast<int>(unit.team) ||
           vision.visible(mode, unit.worldPosition);
}
void require(bool valid, const char *message) {
    if (!valid)
        throw std::runtime_error(std::string(message) + ": " + SDL_GetError());
}
constexpr Uint32 FogGrey = 0x00919191u, OpaqueFog = 0xff000000u | FogGrey;
constexpr int FieldHeight = Height - BaseBar - Menu;

// Clear the interior of each scanline and keep partial coverage at its two edges.
// Taking the lighter alpha at the edges makes overlapping sight discs a single opening.
void revealDisc(Uint8 *pixels, int pitch, const SDL_FRect &disc) {
    const double rx = disc.w / 2., ry = disc.h / 2.;
    if (rx <= 0 || ry <= 0)
        return;
    const double cx = disc.x + rx, cy = disc.y + ry;
    const int y0 = std::max(0, int(std::ceil(disc.y - .5)));
    const int y1 = std::min(FieldHeight, int(std::ceil(cy + ry - .5)));
    for (int y = y0; y < y1; ++y) {
        const double dy = (y + .5 - cy) / ry;
        const double span = rx * std::sqrt(std::max(0., 1 - dy * dy));
        const double left = std::max(0., cx - span), right = std::min(double(Width), cx + span);
        if (left >= right)
            continue;
        auto *row = reinterpret_cast<Uint32 *>(pixels + y * pitch);
        const int first = int(std::floor(left)), last = int(std::ceil(right)) - 1;
        const auto edge = [&](int x, double coverage) {
            const auto alpha = static_cast<Uint32>(std::lround(255 * (1 - coverage)));
            row[x] = std::min(row[x], (alpha << 24) | FogGrey);
        };
        if (first == last) {
            edge(first, right - left);
        } else {
            edge(first, first + 1 - left);
            std::fill(row + first + 1, row + last, FogGrey);
            edge(last, right - last);
        }
    }
}
void soldierDisc(const DrawPrimitives &draw, SDL_FPoint p, float rx, float ry, Team team,
                 UnitKind kind, Uint8 alpha = 255) {
    const SDL_Color ink{34, 37, 43, alpha}, mark{255, 251, 240, alpha};
    const SDL_Color fill =
        team == Team::Red ? SDL_Color{182, 60, 59, alpha} : SDL_Color{48, 99, 174, alpha};
    const auto at = [&](float x, float y) { return SDL_FPoint{p.x + x * rx, p.y + y * ry}; };
    draw.ellipse(p, rx, ry, ink);
    draw.ellipse(p, rx * 0.85f, ry * 0.85f, fill);
    if (kind == UnitKind::Infantry)
        draw.triangle(at(-0.45f, -0.28f), at(0.45f, -0.28f), at(0, 0.52f), mark);
    else if (kind == UnitKind::Archer) {
        draw.line(at(-0.43f, 0.43f), at(0.31f, -0.31f), std::min(rx, ry) * 0.17f, mark);
        draw.triangle(at(0.51f, -0.51f), at(0.06f, -0.44f), at(0.44f, -0.06f), mark);
    } else {
        draw.ellipse(p, rx * 0.45f, ry * 0.45f, mark);
        draw.ellipse(p, rx * 0.21f, ry * 0.21f, ink);
    }
}
void velocityArrow(const DrawPrimitives &draw, SDL_FPoint p, Point velocity, float cw, float ch,
                   SDL_Color colour, float width) {
    const float dx = static_cast<float>(velocity.x) * cw * 0.42f;
    const float dy = static_cast<float>(velocity.y) * ch * 0.42f;
    const float len = std::hypot(dx, dy);
    if (len < 0.5f)
        return;
    const SDL_FPoint end{p.x + dx, p.y + dy};
    const float head = std::min(len * 0.5f, 3 * width);
    const float x = dx / len * head, y = dy / len * head;
    draw.line(p, end, width, colour);
    draw.triangle(end, {end.x - x - y * 0.55f, end.y - y + x * 0.55f},
                  {end.x - x + y * 0.55f, end.y - y - x * 0.55f}, colour);
}
} // namespace
View::View(std::string title) : SdlCanvas(title.c_str(), Width, Height), title_(std::move(title)) {
    font_.reset(TTF_OpenFont(assetPath("font/NotoSans.ttf").c_str(), 28));
    require(static_cast<bool>(font_), "Font loading failed");
    smallFont_.reset(TTF_OpenFont(assetPath("font/NotoSans.ttf").c_str(), 18));
    require(static_cast<bool>(smallFont_), "Small font loading failed");
    baseTexture_ = texture(assetPath("texture/Base.png"));
}
View::Texture View::texture(const std::string &path) {
    Surface surface(IMG_Load(path.c_str()), SDL_FreeSurface);
    require(static_cast<bool>(surface), "Image loading failed");
    Texture result(SDL_CreateTextureFromSurface(renderer_.get(), surface.get()));
    require(static_cast<bool>(result), "Texture creation failed");
    return result;
}
void View::drawFog(const Vision &vision, int mode, float cw, float ch, double alpha) {
    std::vector<SDL_FRect> discs;
    for (const auto &source : vision.circlesForView(mode)) {
        const Point p = interpolate(source.previous, source.centre, alpha);
        discs.push_back({float(p.x + .5 - source.radius) * cw, float(p.y + .5 - source.radius) * ch,
                         2 * source.radius * cw, 2 * source.radius * ch});
    }
    const auto same = [](const SDL_FRect &a, const SDL_FRect &b) {
        return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
    };
    if (!fogTexture_ || !std::equal(discs.begin(), discs.end(), fogDiscs_.begin(), fogDiscs_.end(), same)) {
        if (!fogTexture_) {
            fogTexture_.reset(SDL_CreateTexture(renderer_.get(), SDL_PIXELFORMAT_ARGB8888,
                                                SDL_TEXTUREACCESS_STREAMING, Width, FieldHeight));
            require(bool(fogTexture_), "Fog texture creation failed");
            require(SDL_SetTextureBlendMode(fogTexture_.get(), SDL_BLENDMODE_BLEND) == 0, "Fog blend mode");
            require(SDL_SetTextureScaleMode(fogTexture_.get(), SDL_ScaleModeLinear) == 0, "Fog sampling mode");
        }
        void *pixels = nullptr;
        int pitch = 0;
        require(SDL_LockTexture(fogTexture_.get(), nullptr, &pixels, &pitch) == 0, "Fog texture lock");
        auto *bytes = static_cast<Uint8 *>(pixels);
        for (int y = 0; y < FieldHeight; ++y)
            std::fill_n(reinterpret_cast<Uint32 *>(bytes + y * pitch), Width, OpaqueFog);
        for (const auto &disc : discs)
            revealDisc(bytes, pitch, disc);
        SDL_UnlockTexture(fogTexture_.get());
        fogDiscs_ = std::move(discs);
    }
    const SDL_Rect field{0, BaseBar, Width, FieldHeight};
    require(SDL_RenderCopy(renderer_.get(), fogTexture_.get(), nullptr, &field) == 0, "Fog draw failed");
}
void View::text(const std::string &value, int x, int y, bool centered, TTF_Font *font) {
    Surface surface(TTF_RenderUTF8_Blended(font ? font : font_.get(), value.c_str(),
                                           SDL_Color{15, 15, 15, 255}),
                    SDL_FreeSurface);
    require(static_cast<bool>(surface), "Text rendering failed");
    Texture label(SDL_CreateTextureFromSurface(renderer_.get(), surface.get()));
    require(static_cast<bool>(label), "Text texture creation failed");
    SDL_Rect rect{x - (centered ? surface->w / 2 : 0), y, surface->w, surface->h};
    require(SDL_RenderCopy(renderer_.get(), label.get(), nullptr, &rect) == 0, "Text copy failed");
}
int View::buttonAt(const SDL_MouseButtonEvent &event) const {
    if (event.button != SDL_BUTTON_LEFT)
        return -1;
    // SDL_RenderSetLogicalSize already scales mouse events to logical coordinates.
    const int x = event.x, y = event.y;
    if (y < Height - 3 * Menu / 4 || y > Height - Menu / 4)
        return -1;
    for (int i = 0; i < 3; ++i) {
        const int left = Width / 12 + i * Width / 3;
        if (x >= left && x <= left + Width / 6)
            return i;
    }
    return -1;
}
void View::selectSoldier(const Model &model, int vision, const SDL_MouseButtonEvent &event) {
    if (event.button != SDL_BUTTON_LEFT || event.y < BaseBar || event.y >= Height - Menu)
        return;
    const auto &board = model.board();
    const Point p{double(event.x) * board.columns() / Width - .5,
                  double(event.y - BaseBar) * board.rows() / (Height - Menu - BaseBar) - .5};
    double best = SoldierRadius + .15;
    for (const auto &[id, u] : model.state().units) {
        const double d = std::hypot(u.worldPosition.x - p.x, u.worldPosition.y - p.y);
        if (d <= best && viewerSees(model.vision(), vision, u)) {
            best = d;
            selected_ = id;
            inspect_ = true;
        }
    }
}
void View::render(const Model &model, int vision, double alpha,
                  const std::filesystem::path &screenshot) {
    auto *renderer = renderer_.get();
    const auto &board = model.board();
    const auto &state = model.state();
    if (!shownSeed_ || *shownSeed_ != model.seed()) {
        SDL_SetWindowTitle(window_.get(),
                           (title_ + " | Seed: " + std::to_string(model.seed())).c_str());
        shownSeed_ = model.seed();
    }
    const float cw = static_cast<float>(Width) / board.columns(),
                ch = static_cast<float>(Height - BaseBar - Menu) / board.rows();
    const float rx = static_cast<float>(SoldierRadius) * cw,
                ry = static_cast<float>(SoldierRadius) * ch;
    // A paused or completed frame shows exactly the tick used by the inspector and hit tests.
    alpha = state.status == MatchStatus::Running ? std::clamp(alpha, 0.0, 1.0) : 1.0;
    const DrawPrimitives draw(renderer);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    const auto screen = [&](Point p) {
        return SDL_FPoint{static_cast<float>((p.x + 0.5) * cw),
                          static_cast<float>(BaseBar + (p.y + 0.5) * ch)};
    };
    const auto visiblePoint = [&](Point p) {
        return model.vision().visible(vision, p);
    };
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    SDL_RenderClear(renderer);
    for (int i = 0; i < board.size(); ++i) {
        const auto p = board.cell(i);
        if (!board.terrain(p))
            continue;
        SDL_SetRenderDrawColor(renderer, 35, 35, 35, 255);
        SDL_FRect tile{p.x * cw, BaseBar + p.y * ch, cw, ch};
        SDL_RenderFillRectF(renderer, &tile);
    }
    const float gridWidth = draw.size(1.2f, 1.5f);
    for (int x = 0; x <= board.columns(); ++x)
        draw.line({x * cw, static_cast<float>(BaseBar)},
                  {x * cw, static_cast<float>(Height - Menu)}, gridWidth, {185, 185, 185, 255});
    for (int y = 0; y <= board.rows(); ++y)
        draw.line({0, BaseBar + y * ch}, {static_cast<float>(Width), BaseBar + y * ch}, gridWidth,
                  {185, 185, 185, 255});
    for (const auto &base : state.bases) {
        SDL_FRect rect{(base.center.x - BaseRadius) * cw + 1,
                       BaseBar + (base.center.y - BaseRadius) * ch + 1, BASE_SIZE * cw - 2,
                       BASE_SIZE * ch - 2};
        SDL_RenderCopyF(renderer, baseTexture_.get(), nullptr, &rect);
    }
    drawFog(model.vision(), vision, cw, ch, alpha);
    const Soldier *selected = nullptr;
    const Soldier *trafficOwner = nullptr;
    const Soldier *frontlineOwner = nullptr;
    if (inspect_) {
        const auto it = state.units.find(selected_);
        if (it != state.units.end() && viewerSees(model.vision(), vision, it->second))
            selected = &it->second;
        if (!selected)
            for (const auto &[id, u] : state.units)
                if (viewerSees(model.vision(), vision, u)) {
                    selected = &u;
                    selected_ = id;
                    break;
                }
        for (const auto &tri : model.navigationMesh())
            for (int i = 0; i < 3; ++i)
                draw.line(screen(tri[i]), screen(tri[(i + 1) % 3]), draw.size(1, 1.1f),
                          {80, 105, 127, 85});
        if (selected) {
            const Point centre = interpolate(selected->previousPosition, selected->worldPosition, alpha);
            const auto rangeRing = [&](int radius, SDL_Color colour, bool dashed) {
                constexpr int segments = 72;
                const auto at = [&](int i) {
                    const double a = i * 6.283185307179586 / segments;
                    return screen(centre + Point{radius * std::cos(a), radius * std::sin(a)});
                };
                for (int i = 0; i < segments; ++i)
                    if (!dashed || i % 4 < 2)
                        draw.line(at(i), at(i + 1), draw.size(2, 1.5f), colour);
            };
            rangeRing(selected->stats.attackRange, {190, 86, 18, 205}, false);
            rangeRing(selected->stats.visionRange, {18, 119, 106, 210}, true);
            for (const auto &[id, u] : state.units)
                if (u.passage && (id == selected->id || u.passage->helper == selected->id) &&
                    viewerSees(model.vision(), vision, u)) {
                    trafficOwner = &u;
                    break;
                }
            if (selected->frontline)
                frontlineOwner = selected;
            else
                for (const auto &[id, ally] : state.units)
                    if (ally.frontline && ally.frontline->choice == FrontlineChoice::Yield &&
                        ally.frontline->front == selected->id && viewerSees(model.vision(), vision, ally)) {
                        frontlineOwner = &ally;
                        break;
                    }
            const auto &n = selected->nav;
            const auto &corridor = selected->corridor;
            if ((corridor.waiting || corridor.detour) && visiblePoint(cellPoint(corridor.gate))) {
                const Point gate = cellPoint(corridor.gate);
                for (auto sign : {-1, 1})
                    draw.line(screen(gate + Point{-.25, sign * .25}),
                              screen(gate + Point{.25, -sign * .25}), draw.size(3, 2),
                              {205, 111, 20, 235});
            }
            for (std::size_t i = n.gate; !frontlineOwner && i < n.channel.portals.size(); ++i) {
                const auto &edge = n.channel.portals[i];
                draw.line(screen(edge.left), screen(edge.right), draw.size(2, 2),
                          {33, 135, 160, 155});
            }
            Point from = selected->worldPosition;
            if (model.anyAngle()) {
                for (const auto &[id, ally] : state.units) {
                    if (!ally.nav.firingClaim || ally.team != selected->team ||
                        !(ally.target == selected->target) || !viewerSees(model.vision(), vision, ally))
                        continue;
                    const Point goal = ally.nav.route.points.back();
                    if (!visiblePoint(goal))
                        continue;
                    const auto mark = screen(goal);
                    draw.ring(mark, rx, draw.size(3, 2.5f), {23, 109, 154, 235});
                    text("#" + std::to_string(id), static_cast<int>(mark.x + rx + 2),
                         static_cast<int>(mark.y - ry), false, smallFont_.get());
                }
                for (std::size_t i = n.next; !frontlineOwner && i < n.route.points.size(); ++i) {
                    const Point to = n.route.points[i];
                    draw.line(screen(from), screen(to), draw.size(3, 2), {136, 52, 175, 240});
                    from = to;
                }
                if (!frontlineOwner && !n.route.points.empty())
                    draw.ellipse(screen(n.route.points.back()), draw.size(5, 3), draw.size(5, 3),
                                 {136, 52, 175, 255});
            } else if (selected->waypoint)
                draw.line(screen(from), screen(cellPoint(*selected->waypoint)), draw.size(3, 2),
                          {136, 52, 175, 240});
        }
        if (frontlineOwner) {
            const auto &p = *frontlineOwner->frontline;
            const auto path = [&](Point from, const std::vector<Point> &route, std::size_t next, SDL_Color colour) {
                for (auto i = next; i < route.size(); ++i) {
                    if (visiblePoint(from) && visiblePoint(route[i]))
                        draw.line(screen(from), screen(route[i]), draw.size(4, 2.5f), colour);
                    from = route[i];
                }
                if (!route.empty() && visiblePoint(route.back()))
                    draw.ring(screen(route.back()), rx, draw.size(3, 2.5f), colour);
            };
            if (p.choice != FrontlineChoice::Wait)
                path(frontlineOwner->worldPosition, p.rear, p.rearNext, {17, 138, 76, 250});
            const auto front = state.units.find(p.front);
            if (front != state.units.end() && viewerSees(model.vision(), vision, front->second))
                path(front->second.worldPosition, p.helper, p.helperNext, {217, 105, 13, 255});
        }
        if (trafficOwner) {
            const auto &p = *trafficOwner->passage;
            const SDL_Color passageColour{17, 138, 76, 250}, parkingColour{217, 105, 13, 255};
            Point from = trafficOwner->worldPosition;
            for (std::size_t i = p.next; i < p.path.size(); ++i) {
                if (visiblePoint(from) && visiblePoint(p.path[i]))
                    draw.line(screen(from), screen(p.path[i]), draw.size(4, 2.5f), passageColour);
                from = p.path[i];
            }
            draw.ring(screen(trafficOwner->worldPosition), rx + draw.size(4, 3), draw.size(3, 2),
                      passageColour);
            const auto helper = state.units.find(p.helper);
            if (helper != state.units.end() && visiblePoint(helper->second.worldPosition) &&
                visiblePoint(p.parking)) {
                draw.ring(screen(helper->second.worldPosition), rx + draw.size(4, 3),
                          draw.size(3, 2), parkingColour);
            }
        }
    }
    for (const auto &entry : state.corpses) {
        const auto &corpse = entry.second;
        if (!visiblePoint(corpse.position))
            continue;
        const double fade = std::clamp(
            1.0 - (static_cast<double>(state.tick) - corpse.fadeAt) / CorpseFadeTicks, 0.0, 1.0);
        const auto centre = screen(corpse.position);
        soldierDisc(draw, centre, rx, ry, corpse.team, corpse.kind, static_cast<Uint8>(100 * fade));
        draw.line({centre.x - rx, centre.y + ry * 0.5f}, {centre.x + rx, centre.y - ry * 0.5f},
                  draw.size(2, 1.5f), {42, 42, 42, static_cast<Uint8>(170 * fade)});
    }
    const auto drawLock = [&](Point source, EntityRef target, Team team, int range,
                              bool baseTarget) {
        const auto position = entityPosition(state, target);
        if (!position || (target.kind == EntityKind::Unit && !state.units.count(target.id)))
            return;
        const double distance = baseTarget ? distanceToBase(source, state.bases.at(target.id - 1))
                                           : combatDistance(source, *position);
        if (distance > range + 1e-9 || !visiblePoint(source) || !visiblePoint(*position))
            return;
        const auto a = screen(source), b = screen(*position);
        draw.line(a, b, draw.size(1.5f, 1.5f),
                  {static_cast<Uint8>(team == Team::Red ? 225 : 40), 55,
                   static_cast<Uint8>(team == Team::Blue ? 235 : 45), 75});
    };
    for (const auto &base : state.bases)
        if (base.target)
            drawLock(cellPoint(base.center), *base.target, base.team, base.range, false);
    for (const auto &entry : state.units) {
        const auto &unit = entry.second;
        if (unit.kind != UnitKind::Infantry && unit.target && viewerSees(model.vision(), vision, unit))
            drawLock(interpolate(unit.previousPosition, unit.worldPosition, alpha), *unit.target,
                     unit.team, unit.stats.attackRange, unit.target->kind == EntityKind::Base);
    }
    for (const auto &entry : state.units) {
        const auto &unit = entry.second;
        const auto point = interpolate(unit.previousPosition, unit.worldPosition, alpha);
        if (!viewerSees(model.vision(), vision, unit))
            continue;
        const auto centre = screen(point);
        soldierDisc(draw, centre, rx, ry, unit.team, unit.kind);
        if (inspect_ && state.status == MatchStatus::Paused)
            text("#" + std::to_string(unit.id), static_cast<int>(centre.x + rx),
                 static_cast<int>(centre.y), false, smallFont_.get());
        if (selected == &unit) {
            const auto edge = rx * 1.24f;
            draw.line({centre.x - edge, centre.y + ry * 1.2f},
                      {centre.x + edge, centre.y + ry * 1.2f}, draw.size(3, 2),
                      {120, 45, 167, 255});
        }
        if (showVelocities_ || selected == &unit) {
            velocityArrow(draw, centre, unit.preferred, cw, ch, {198, 142, 5, 255},
                          draw.size(4, 3));
            velocityArrow(draw, centre, unit.velocity, cw, ch, {0, 154, 170, 255},
                          draw.size(2, 1.5f));
        }
        SDL_SetRenderDrawColor(renderer, unit.team == Team::Red ? 195 : 35, 55,
                               unit.team == Team::Blue ? 195 : 55, 255);
        SDL_FRect health{centre.x - rx, centre.y - ry - draw.size(4, 3),
                         2 * rx * unit.hp / unit.stats.maxHP, draw.size(2.5f, 2)};
        SDL_RenderFillRectF(renderer, &health);
    }
    for (const auto &p : state.projectiles) {
        const auto point = interpolate(p.previousPosition, p.position, alpha);
        if (!visiblePoint(point))
            continue;
        const auto centre = screen(point);
        Point direction = p.position - p.previousPosition;
        if (std::hypot(direction.x, direction.y) < 1e-9) {
            const auto target = entityPosition(state, p.shot.target);
            if (target)
                direction = *target - point;
        }
        double dx = direction.x * cw, dy = direction.y * ch;
        const double length = std::hypot(dx, dy);
        if (length > 1e-9) {
            dx /= length;
            dy /= length;
        }
        const SDL_Color colour =
            p.shot.team == Team::Red ? SDL_Color{235, 45, 40, 255} : SDL_Color{35, 85, 245, 255};
        const SDL_Color outline{25, 25, 35, 255};
        const float border = draw.size(1.5f, 1.25f);
        const auto along = [&](float distance, float perpendicular = 0.0f) {
            return SDL_FPoint{static_cast<float>(centre.x + dx * distance - dy * perpendicular),
                              static_cast<float>(centre.y + dy * distance + dx * perpendicular)};
        };
        if (p.shot.kind == ProjectileKind::Arrow) {
            const float length = draw.size(cw * 0.4f, 14);
            const float head = draw.size(10, 7), halfWidth = draw.size(5.5f, 4);
            const float shaft = draw.size(3, 2.5f);
            draw.line(along(-length), along(-head * 0.7f), shaft + border * 2, outline);
            draw.triangle(along(border), along(-head - border, halfWidth + border),
                          along(-head - border, -halfWidth - border), outline);
            draw.line(along(-length), along(-head * 0.7f), shaft, colour);
            draw.triangle(centre, along(-head, halfWidth), along(-head, -halfWidth), colour);
        } else {
            const bool shell = p.shot.kind == ProjectileKind::Shell;
            const float radius = draw.size(cw * (shell ? 0.11f : 0.09f), shell ? 4.5f : 3.5f);
            auto tailColour = colour;
            tailColour.a = 140;
            draw.line(centre, along(-draw.size(cw * 0.35f, 11)), draw.size(2.5f, 2), tailColour);
            if (shell) {
                draw.disk(centre, radius + border, outline);
                draw.disk(centre, radius, colour);
            } else {
                const auto diamond = [&](float r, SDL_Color tint) {
                    draw.triangle({centre.x, centre.y - r}, {centre.x - r, centre.y},
                                  {centre.x, centre.y + r}, tint);
                    draw.triangle({centre.x, centre.y - r}, {centre.x, centre.y + r},
                                  {centre.x + r, centre.y}, tint);
                };
                diamond(radius + border, outline);
                diamond(radius, colour);
            }
            draw.disk(centre, draw.size(1.5f, 1.2f), {255, 245, 220, 255});
        }
    }
    for (const auto &impact : state.impacts) {
        if (!visiblePoint(impact.position))
            continue;
        const double age = std::max(0.0, static_cast<double>(state.tick - impact.tick) - 1.0 + alpha);
        const auto centre = screen(impact.position);
        const float radius = draw.size(cw * static_cast<float>(0.07 + 0.2 * age / ImpactTicks), 4);
        const auto opacity =
            static_cast<Uint8>(std::clamp(1.0 - age / ImpactTicks, 0.0, 1.0) * 255);
        const SDL_Color colour =
            impact.corpse
                ? SDL_Color{90, 90, 90, opacity}
                : SDL_Color{static_cast<Uint8>(impact.team == Team::Red ? 235 : 35),
                            static_cast<Uint8>(impact.team == Team::Red ? 45 : 85),
                            static_cast<Uint8>(impact.team == Team::Blue ? 245 : 40), opacity};
        draw.ring(centre, radius, draw.size(2.5f, 2), colour);
    }
    if (trafficOwner && trafficOwner->passage->helper && !trafficOwner->passage->parked) {
        const auto &p = *trafficOwner->passage;
        const auto helper = state.units.find(p.helper);
        if (helper != state.units.end() && visiblePoint(helper->second.worldPosition) &&
            visiblePoint(p.parking)) {
            const auto at = screen(p.parking);
            const float r = draw.size(7, 4);
            for (int sign : {-1, 1}) {
                SDL_FPoint a{at.x - r, at.y - sign * r}, b{at.x + r, at.y + sign * r};
                draw.line(a, b, draw.size(5, 3.5f), {52, 39, 27, 255});
                draw.line(a, b, draw.size(2.5f, 2), {255, 185, 57, 255});
            }
        }
    }
    SDL_SetRenderDrawColor(renderer, 248, 248, 248, 255);
    SDL_Rect header{0, 0, Width, BaseBar};
    SDL_RenderFillRect(renderer, &header);
    for (int i = 0; i < 2; ++i) {
        SDL_SetRenderDrawColor(renderer, i ? 50 : 220, 50, i ? 220 : 50, 255);
        SDL_Rect bar{i * Width / 2, 0, (Width / 2) * state.bases[i].hp / state.bases[i].maxHP,
                     BaseBar};
        SDL_RenderFillRect(renderer, &bar);
    }
    text("Red: " + std::to_string(state.bases[0].hp), 15, 7);
    text("Blue: " + std::to_string(state.bases[1].hp), Width / 2 + 15, 7);
    SDL_SetRenderDrawColor(renderer, 248, 248, 248, 255);
    SDL_Rect menu{0, Height - Menu, Width, Menu};
    SDL_RenderFillRect(renderer, &menu);
    std::string summary = (model.anyAngle() ? (model.predictsCorridors() ? "Theta + ETA" : "Theta static") : "BFS") + std::string("   Seed ") +
                          std::to_string(model.seed());
    if (selected) {
        summary += "   Tick " + std::to_string(state.tick) + "   #" + std::to_string(selected->id);
        if (selected->target)
            summary += (selected->target->kind == EntityKind::Base ? " -> base " : " -> unit ") +
                       std::to_string(selected->target->id);
        if (frontlineOwner) {
            const auto &p = *frontlineOwner->frontline;
            std::ostringstream info;
            info << "   ";
            switch (p.choice) {
            case FrontlineChoice::Yield: {
                const auto &front = state.units.at(p.front);
                info << "#" << frontlineOwner->id << " asks #" << p.front << " to yield | ";
                info << (p.parked ? "rear entering" : state.tick < front.nextMove ? "attack cooldown" : "stepping aside");
                break;
            }
            case FrontlineChoice::Flank:
            case FrontlineChoice::Wait:
                info << (p.choice == FrontlineChoice::Wait ? "WAIT" : "FLANK") << std::fixed << std::setprecision(1);
                if (std::isfinite(p.clearIn)) info << "  clear " << p.clearIn << "s";
                if (p.flankIn >= 0) info << "  side " << p.flankIn << "s";
                else info << "  no side route";
                break;
            default:
                info << "moving to attack position";
                break;
            }
            summary += info.str();
        } else if (trafficOwner) {
            const auto &p = *trafficOwner->passage;
            const auto helper = state.units.find(p.helper);
            if (helper != state.units.end() && visiblePoint(helper->second.worldPosition)) {
                summary += "   #" + std::to_string(trafficOwner->id) + " asks #" +
                           std::to_string(p.helper) + " to yield  |  ";
                summary += p.parked                               ? "parked / passing"
                           : state.tick < helper->second.nextMove ? "waiting for cooldown"
                                                                  : "stepping aside";
            } else
                summary += "   local detour";
        } else if (selected->corridor.detour || selected->corridor.waiting) {
            const auto &c = selected->corridor;
            std::ostringstream info;
            info << std::fixed << std::setprecision(1)
                 << (c.detour ? "   DETOUR" : "   WAIT") << " @" << c.decided << "   #"
                 << c.blocker << "   direct " << c.direct << "s + ";
            if (std::isfinite(c.delay)) info << c.delay << "s";
            else info << "?";
            if (std::isfinite(c.side)) info << "   side " << c.side << "s";
            else info << "   no side route";
            summary += info.str();
        } else if (model.anyAngle()) {
            const auto &n = selected->nav;
            if (n.firingClaim)
                summary += "   firing position";
            else if (!n.route.points.empty())
                summary += n.pulled ? "   funnel" : "   Theta guide";
            summary += "   " + std::string(n.status) + "   |   " + n.reason;
            if (n.plannedAt)
                summary += " @" + std::to_string(n.plannedAt);
        } else
            summary += selected->waypoint ? "   BFS waypoint" : "   holding";
    }
    text(summary, Width / 2, Height - Menu, true, smallFont_.get());
    const std::array<std::string, 3> labels = {
        state.status == MatchStatus::Ready ? "Start" : "Started",
        state.status == MatchStatus::Paused ? "Resume" : "Pause",
        "Vision: " + std::to_string(vision)};
    for (int i = 0; i < 3; ++i) {
        SDL_Rect button{Width / 12 + i * Width / 3, Height - 3 * Menu / 4, Width / 6, Menu / 2};
        const float left = static_cast<float>(button.x),
                    right = static_cast<float>(button.x + button.w);
        const float top = static_cast<float>(button.y),
                    bottom = static_cast<float>(button.y + button.h);
        const auto width = draw.size(1.5f, 1.5f);
        draw.line({left, top}, {right, top}, width, {65, 65, 65, 255});
        draw.line({left, bottom}, {right, bottom}, width, {65, 65, 65, 255});
        draw.line({left, top}, {left, bottom}, width, {65, 65, 65, 255});
        draw.line({right, top}, {right, bottom}, width, {65, 65, 65, 255});
        text(labels[i], Width / 6 + i * Width / 3, Height - Menu / 2 - 18, true);
    }
    text("Click unit: route   |   M: mesh   V: velocities   Space: play/pause   N: step   Tab: "
         "replay other planner",
         Width / 2, Height - 24, true, smallFont_.get());
    if (finished(state.status)) {
        SDL_SetRenderDrawColor(renderer, 250, 250, 250, 255);
        SDL_Rect panel{Width / 8, Height / 2 - 40, 3 * Width / 4, 85};
        SDL_RenderFillRect(renderer, &panel);
        text(state.status == MatchStatus::Draw     ? "Draw - both bases destroyed"
             : state.status == MatchStatus::RedWon ? "Red wins"
                                                   : "Blue wins",
             Width / 2, Height / 2 - 20, true);
    }
    if (!screenshot.empty())
        capture(screenshot);
    SDL_RenderPresent(renderer);
}
} // namespace skirmish
