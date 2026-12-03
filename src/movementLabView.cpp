#include "movementLabView.h"
#include "discGeometry.h"
#include "drawPrimitives.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace skirmish {
namespace {
constexpr int Width = 1080, Height = 686, FloorX = 20, FloorY = 136, Scale = 40;
constexpr SDL_Color Paper{243, 244, 236, 255}, Ink{23, 49, 51, 255}, Floor{24, 48, 51, 255};
constexpr SDL_Color Coral{244, 132, 110, 255}, Blue{113, 166, 252, 255};
constexpr SDL_Color Gold{255, 213, 97, 255}, Mint{105, 250, 221, 255};
constexpr SDL_Color Light{233, 241, 229, 255}, Dim{163, 188, 183, 255};
constexpr SDL_Rect tabRect(std::size_t i) {
    constexpr int pitch = 104;
    return {20 + static_cast<int>(i) * pitch, 75, pitch - 4, 44};
}
constexpr SDL_Rect ModeButton{914, 614, 146, 48}, TurnButton{756, 614, 152, 48},
    ZoomButton{390, 17, 190, 40};
constexpr SDL_Rect PreviousGate{665, 551, 61, 40}, NextGate{988, 551, 61, 40};
constexpr SDL_Rect CentreButton{756, 614, 304, 48};
constexpr std::array<SDL_Rect, 4> Buttons{
    {{20, 614, 190, 48}, {218, 614, 160, 48}, {386, 614, 170, 48}, {564, 614, 178, 48}}};
constexpr std::array<LabAction, 4> Actions{LabAction::Pause, LabAction::Step, LabAction::Restart,
                                           LabAction::Speed};

SDL_FPoint screen(Point p) {
    return {static_cast<float>(FloorX + Scale * p.x), static_cast<float>(FloorY + Scale * p.y)};
}
void fill(SDL_Renderer *r, SDL_Rect rect, SDL_Color colour) {
    SDL_SetRenderDrawColor(r, colour.r, colour.g, colour.b, colour.a);
    SDL_RenderFillRect(r, &rect);
}
SDL_Color teamColour(Team team) {
    return team == Team::Red ? Coral : Blue;
}
void diamond(const DrawPrimitives &d, SDL_FPoint at, SDL_Color colour) {
    const SDL_FPoint points[] = {
        {at.x, at.y - 6}, {at.x + 6, at.y}, {at.x, at.y + 6}, {at.x - 6, at.y}};
    for (int i = 0; i < 4; ++i)
        d.line(points[i], points[(i + 1) % 4], d.size(2, 1.8f), colour);
}

void arrow(const DrawPrimitives &d, SDL_FPoint at, Point displacement, bool preferred) {
    const float length = static_cast<float>(std::hypot(displacement.x, displacement.y));
    if (length < 2)
        return;
    const float ux = static_cast<float>(displacement.x) / length;
    const float uy = static_cast<float>(displacement.y) / length;
    // Parallel arrows use equal scales and sit on opposite sides of the centre line.
    const float offset = preferred ? -2.8f : 2.8f;
    const auto p = [&](float along, float side = 0.0f) {
        return SDL_FPoint{at.x + ux * along - uy * (side + offset),
                          at.y + uy * along + ux * (side + offset)};
    };
    const float head = std::min(length * 0.45f, 9.0f);
    const float shaft = length - head;
    const float width = d.size(2.6f, 2.1f);
    if (preferred) {
        for (float start = 0; start < shaft; start += 11)
            d.line(p(start), p(std::min(start + 6, shaft)), width, Gold);
        d.line(p(shaft, -head * 0.55f), p(length), width, Gold);
        d.line(p(shaft, head * 0.55f), p(length), width, Gold);
    } else {
        d.line(p(0), p(shaft + head * 0.25f), width, Mint);
        d.triangle(p(length), p(shaft, -head * 0.55f), p(shaft, head * 0.55f), Mint);
    }
}

void goalRegion(SDL_Renderer *renderer, const DrawPrimitives &d, const MovementLab &lab,
                Team team) {
    float left = Width, right = 0, top = Height, bottom = 0;
    for (const auto &w : lab.walkers()) {
        if (w.team != team)
            continue;
        const auto centre = screen(w.goal);
        left = std::min(left, centre.x);
        right = std::max(right, centre.x);
        top = std::min(top, centre.y);
        bottom = std::max(bottom, centre.y);
    }
    if (left > right)
        return;
    left -= 21;
    right += 21;
    top -= 21;
    bottom += 21;
    const auto c = teamColour(team);
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, 24);
    const SDL_FRect area{left, top, right - left, bottom - top};
    SDL_RenderFillRectF(renderer, &area);
    // Corner brackets mark the destination without looking like solid walls.
    for (float x : {left, right})
        for (float y : {top, bottom}) {
            d.line({x, y}, {x + (x == left ? 12 : -12), y}, d.size(2, 2), c);
            d.line({x, y}, {x, y + (y == top ? 12 : -12)}, d.size(2, 2), c);
        }
}

} // namespace

MovementLabView::MovementLabView() : SdlCanvas("Soldier Skirmish | Movement Lab", Width, Height) {
    std::unique_ptr<char, decltype(&SDL_free)> base(SDL_GetBasePath(), SDL_free);
    if (!base)
        throw std::runtime_error(SDL_GetError());
    const auto fontPath = std::filesystem::u8path(base.get()) / "assets" / "font" / "NotoSans.ttf";
    font_.reset(TTF_OpenFont(fontPath.u8string().c_str(), 18));
    titleFont_.reset(TTF_OpenFont(fontPath.u8string().c_str(), 36));
    if (!font_ || !titleFont_)
        throw std::runtime_error(std::string("Movement lab font: ") + TTF_GetError());
    title_ = makeLabel(titleFont_.get(), "Movement lab");
    siegeTitle_ = makeLabel(titleFont_.get(), "Base approach");
    rejoinTitle_ = makeLabel(titleFont_.get(), "Yield and rejoin");
    routeTitle_ = makeLabel(titleFont_.get(), "Route comparison");
    clearanceTitle_ = makeLabel(titleFont_.get(), "Passing room");
    SDL_SetRenderDrawBlendMode(renderer_.get(), SDL_BLENDMODE_BLEND);
}

MovementLabView::Texture MovementLabView::makeLabel(TTF_Font *font, const std::string &text) {
    std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> surface(
        TTF_RenderUTF8_Blended(font, text.c_str(), {255, 255, 255, 255}), SDL_FreeSurface);
    if (!surface)
        throw std::runtime_error(TTF_GetError());
    Texture result(SDL_CreateTextureFromSurface(renderer_.get(), surface.get()));
    if (!result)
        throw std::runtime_error(SDL_GetError());
    return result;
}

void MovementLabView::place(SDL_Texture *texture, int x, int y, SDL_Color c, bool centered) {
    int w, h;
    SDL_QueryTexture(texture, nullptr, nullptr, &w, &h);
    SDL_Rect rect{x - (centered ? w / 2 : 0), y - h / 2, w, h};
    SDL_SetTextureColorMod(texture, c.r, c.g, c.b);
    SDL_RenderCopy(renderer_.get(), texture, nullptr, &rect);
}
void MovementLabView::label(const std::string &text, int x, int y, SDL_Color c, bool centered) {
    auto &texture = labels_[text];
    if (!texture)
        texture = makeLabel(font_.get(), text);
    place(texture.get(), x, y, c, centered);
}

void MovementLabView::selectPortal(int offset, std::size_t count) {
    if (!count)
        return;
    selectedPortal_ =
        offset < 0 ? (selectedPortal_ + count - 1) % count : (selectedPortal_ + 1) % count;
}
LabControl MovementLabView::control(const SDL_Event &e, MovementScene scene, RouteMode mode) const {
    const bool funnel = scene == MovementScene::Routes && mode == RouteMode::Funnel;
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        const auto key = e.key.keysym.sym;
        if (funnel && key == SDLK_LEFT)
            return {LabAction::PreviousPortal};
        if (funnel && key == SDLK_RIGHT)
            return {LabAction::NextPortal};
        if (key == SDLK_0)
            return {LabAction::Scene, MovementScene::Routes};
        if (scene == MovementScene::Routes && key == SDLK_c)
            return {LabAction::CycleRoutes};
        if (scene == MovementScene::Routes && key == SDLK_z)
            return {LabAction::ToggleRouteZoom};
        if (scene == MovementScene::Routes && key == SDLK_t)
            return {LabAction::NextTurn};
        if (key >= SDLK_1 && key <= SDLK_9)
            return {LabAction::Scene, LabPresets.at(key - SDLK_1).scene};
        if (scene == MovementScene::Clearance && key == SDLK_c)
            return {LabAction::ToggleCentres};
        switch (key) {
        case SDLK_SPACE:
            return {LabAction::Pause};
        case SDLK_n:
            return {LabAction::Step};
        case SDLK_r:
            return {LabAction::Restart};
        case SDLK_s:
            return {LabAction::Speed};
        default:
            break;
        }
    }
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
        const SDL_Point p{e.button.x, e.button.y};
        if (funnel && SDL_PointInRect(&p, &PreviousGate))
            return {LabAction::PreviousPortal};
        if (funnel && SDL_PointInRect(&p, &NextGate))
            return {LabAction::NextPortal};
        if (scene == MovementScene::Clearance && SDL_PointInRect(&p, &CentreButton))
            return {LabAction::ToggleCentres};
        if (scene == MovementScene::Routes && SDL_PointInRect(&p, &ModeButton))
            return {LabAction::CycleRoutes};
        if (scene == MovementScene::Routes && SDL_PointInRect(&p, &ZoomButton))
            return {LabAction::ToggleRouteZoom};
        if (scene == MovementScene::Routes && SDL_PointInRect(&p, &TurnButton))
            return {LabAction::NextTurn};
        for (size_t i = 0; i < LabPresets.size(); ++i) {
            const auto rect = tabRect(i);
            if (SDL_PointInRect(&p, &rect))
                return {LabAction::Scene, LabPresets[i].scene};
        }
        for (size_t i = 0; i < Buttons.size(); ++i)
            if (SDL_PointInRect(&p, &Buttons[i]))
                return {Actions[i]};
    }
    return {};
}

void MovementLabView::draw(const MovementLab &lab, MovementScene scene, bool paused, bool slow,
                           double alpha, const std::filesystem::path &screenshot) {
    auto *r = renderer_.get();
    SDL_SetRenderDrawColor(r, Paper.r, Paper.g, Paper.b, 255);
    SDL_RenderClear(r);
    place(lab.routes() && lab.routes()->rejoin ? rejoinTitle_.get()
          : lab.routes()                       ? routeTitle_.get()
          : lab.clearance()                    ? clearanceTitle_.get()
          : lab.siege()                        ? siegeTitle_.get()
                                               : title_.get(),
          20, 37, Ink);
    std::ostringstream status;
    status << (lab.routes() && lab.routes()->left.blocked && lab.routes()->right.blocked ? "Blocked"
               : lab.finished() ? "Complete"
               : paused         ? "Paused"
                                : "Running")
           << "     /     " << std::fixed << std::setprecision(2)
           << static_cast<double>(lab.tick()) / TicksPerSecond << " s     /     ";
    if (lab.routes() && lab.routes()->rejoin)
        status << lab.routes()->rejoin->gate << " / " << lab.routes()->channel->guide.portals.size()
               << " gates";
    else if (lab.routes())
        status << (lab.routes()->left.arrived() + lab.routes()->right.arrived())
               << "/2 arrived   /   Diameter " << 2 * lab.routes()->left.radius;
    else if (lab.clearance())
        status << (centres_ ? "Centre space" : "Body view");
    else if (lab.siege())
        status << SiegeLab::Duration / TicksPerSecond << " s";
    else {
        const auto arrived = std::count_if(lab.walkers().begin(), lab.walkers().end(),
                                           [](const Walker &w) { return w.arrived(); });
        status << arrived << " of " << lab.walkers().size() << " arrived";
    }
    if (lastStatus_ != status.str()) {
        lastStatus_ = status.str();
        status_ = makeLabel(font_.get(), lastStatus_);
    }
    int sw = 0;
    SDL_QueryTexture(status_.get(), nullptr, nullptr, &sw, nullptr);
    place(status_.get(), Width - 20 - sw, 38, Ink);

    const auto button = [&](SDL_Rect rect, const std::string &name, bool selected) {
        fill(r, rect, selected ? Ink : SDL_Color{220, 227, 217, 255});
        label(name, rect.x + rect.w / 2, rect.y + rect.h / 2, selected ? Light : Ink, true);
    };
    if (lab.routes())
        button(ZoomButton,
               routeZoom_ ? (lab.routes()->channel ? "Wider view  [Z]" : "Full map  [Z]")
                          : "Zoom corner  [Z]",
               routeZoom_);
    for (size_t i = 0; i < LabPresets.size(); ++i)
        button(tabRect(i), LabPresets[i].label, scene == LabPresets[i].scene);

    if (lab.routes() && lab.routes()->rejoin)
        drawRejoin(*lab.routes(), alpha);
    else if (lab.routes() && lab.routes()->channel)
        drawFunnel(*lab.routes(), alpha);
    else if (lab.routes())
        drawRoutes(*lab.routes(), alpha);
    else if (lab.clearance())
        drawClearance(*lab.clearance(), alpha);
    else if (lab.siege())
        drawSiege(*lab.siege(), alpha);
    else
        drawWalkers(lab, scene, alpha);

    button(Buttons[0],
           lab.finished() ? "Replay  [Space]"
           : paused       ? "Resume  [Space]"
                          : "Pause  [Space]",
           true);
    button(Buttons[1], "Step  [N]", false);
    button(Buttons[2], "Restart  [R]", false);
    button(Buttons[3], slow ? "0.5x speed  [S]" : "1x speed  [S]", slow);
    if (lab.routes()) {
        button(TurnButton, lab.routes()->rejoin ? "Next event  [T]" : "Next turn  [T]", false);
        button(ModeButton, "Mode  [C]", false);
    } else if (lab.clearance())
        button(CentreButton, centres_ ? "Show bodies  [C]" : "Show centre space  [C]", centres_);
    else
        label("1 tick = 1/60 s", 915, 638, Ink, true);
    if (!screenshot.empty())
        capture(screenshot);
    SDL_RenderPresent(r);
}

void MovementLabView::drawWalkers(const MovementLab &lab, MovementScene scene, double alpha) {
    auto *r = renderer_.get();
    const DrawPrimitives d(r);
    fill(r, {FloorX, FloorY, 1040, 460}, Floor);
    for (int x = 1; x < 26; ++x)
        for (int y = 1; y < 10; ++y)
            fill(r, {FloorX + Scale * x - 1, FloorY + Scale * y - 1, 3, 3}, {55, 80, 81, 255});
    if (scene == MovementScene::Shared || scene == MovementScene::Swap) {
        goalRegion(r, d, lab, Team::Red);
        goalRegion(r, d, lab, Team::Blue);
    }
    for (const auto &walker : lab.walkers())
        diamond(d, screen(walker.goal), teamColour(walker.team));
    for (const auto &walker : lab.walkers()) {
        const auto at = screen(interpolate(walker.previous, walker.position, alpha));
        const float radius = static_cast<float>(Scale * walker.radius);
        const auto c = teamColour(walker.team);
        d.disk(at, radius, c);
        d.disk(at, radius - d.size(2.5f, 2.1f),
               {static_cast<Uint8>(c.r * 0.52), static_cast<Uint8>(c.g * 0.52),
                static_cast<Uint8>(c.b * 0.52), 255});
    }
    for (const auto &walker : lab.walkers()) {
        const auto at = screen(interpolate(walker.previous, walker.position, alpha));
        arrow(d, at, walker.preferred * (Scale * 0.55), true);
        arrow(d, at, walker.velocity * (Scale * 0.55), false);
    }

    fill(r, {FloorX, 537, 1040, 59}, {32, 60, 62, 255});
    d.ring({46, 567}, 9, d.size(2.5f, 2), Coral);
    label("Body radius", 64, 567, Light);
    diamond(d, {218, 567}, Dim);
    label("Stop point", 235, 567, Light);
    arrow(d, {388, 570}, {36, 0}, true);
    label("Preferred velocity", 437, 567, Light);
    arrow(d, {660, 564}, {36, 0}, false);
    label("Actual velocity", 710, 567, Light);
}
void MovementLabView::drawSiege(const SiegeLab &lab, double alpha) {
    auto *r = renderer_.get();
    const DrawPrimitives d(r);
    constexpr int tile = 49, top = 196;
    constexpr SDL_Color stone{44, 61, 62, 255}, ground{89, 109, 105, 255};
    constexpr SDL_Color bowBand{99, 90, 57, 255}, meleeBand{45, 107, 96, 255};
    const auto &board = lab.board();
    const auto panel = [&](int x, const SiegeTrial &trial, const char *name) {
        fill(r, {x, FloorY, 514, 399}, Floor);
        label(name, x + 18, 163, Light);
        const int left = x + 36;
        const auto at = [&](Point p) {
            return SDL_FPoint{static_cast<float>(left + (p.x - 3 + 0.5) * tile),
                              static_cast<float>(top + (p.y - 1 + 0.5) * tile)};
        };
        const auto &s = trial.state;
        const auto archerRange = s.units.at(SiegeLab::Archer).stats.attackRange;
        const auto meleeRange = SoldierFactory::stats(UnitKind::Infantry).attackRange;
        for (int row = 1; row <= 5; ++row) {
            for (int col = 3; col <= 11; ++col) {
                const Cell cell{col, row};
                SDL_Rect rect{left + (col - 3) * tile, top + (row - 1) * tile, tile - 1, tile - 1};
                if (board.baseAt(cell) >= 0)
                    continue;
                const double distance = board.distanceToBase(cell, Team::Blue);
                if (board.walkable(cell))
                    fill(r, rect,
                         distance <= meleeRange    ? meleeBand
                         : distance <= archerRange ? bowBand
                                                   : ground);
                else {
                    fill(r, rect, stone);
                    d.line({static_cast<float>(rect.x + 9), static_cast<float>(rect.y + tile - 9)},
                           {static_cast<float>(rect.x + tile - 9), static_cast<float>(rect.y + 9)},
                           d.size(2, 1.5f), {57, 78, 78, 255});
                }
            }
        }
        const auto base = at(cellPoint(s.bases[1].center));
        fill(r,
             {static_cast<int>(base.x - 1.5 * tile), static_cast<int>(base.y - 1.5 * tile),
              3 * tile - 1, 3 * tile - 1},
             {58, 79, 122, 255});
        label("BASE", static_cast<int>(base.x), static_cast<int>(base.y), Light, true);
        for (const auto &entry : s.units) {
            const auto &unit = entry.second;
            const auto centre = at(interpolate(unit.previousPosition, unit.worldPosition, alpha));
            const bool bow = unit.kind == UnitKind::Archer;
            const bool flash =
                bow ? !trial.arrowTicks.empty() && s.tick - trial.arrowTicks.back() < 9
                    : trial.lastMelee && s.tick - *trial.lastMelee < 9;
            if (flash)
                d.line(centre, {base.x - 1.45f * tile, base.y}, d.size(3, 2), bow ? Gold : Mint);
            d.disk(centre, 16, Ink);
            if (bow) {
                d.disk(centre, 13, Gold);
                d.line({centre.x - 5, centre.y + 6}, {centre.x + 6, centre.y - 5}, 2.5f, Ink);
                d.triangle({centre.x + 7, centre.y - 7}, {centre.x + 1, centre.y - 6},
                           {centre.x + 6, centre.y - 1}, Ink);
            } else {
                d.disk(centre, 13, Mint);
                d.triangle({centre.x - 6, centre.y - 5}, {centre.x + 6, centre.y - 5},
                           {centre.x, centre.y + 7}, Ink);
            }
        }
        std::ostringstream timing;
        timing << "Infantry in range   ";
        if (trial.firstMeleeRange)
            timing << std::fixed << std::setprecision(2)
                   << static_cast<double>(*trial.firstMeleeRange) / TicksPerSecond << " s";
        else if (s.tick == SiegeLab::Duration)
            timing << "not reached";
        else if (s.tick < SiegeLab::Reinforcement)
            timing << "joins at 2.50 s";
        else
            timing << (trial.blocked ? "blocked" : "pending");
        label(timing.str(), x + 18, 465, Light);
        label("Arrows   " + std::to_string(trial.arrowTicks.size()), x + 18, 503, Gold);
        label("Melee attacks   " + std::to_string(trial.meleeAttacks), x + 200, 503, Mint);
    };
    panel(20, lab.hold(), "Hold firing position");
    panel(546, lab.yield(), "Yield if the route is blocked");
    fill(r, {20, 544, 1040, 52}, Floor);
    fill(r, {38, 562, 18, 18}, bowBand);
    label("Archer range", 66, 570, Light);
    fill(r, {225, 562, 18, 18}, meleeBand);
    label("Melee + archer range", 253, 570, Light);
    const auto gap = static_cast<int>(lab.hold().arrowTicks.size()) -
                     static_cast<int>(lab.yield().arrowTicks.size());
    label("Arrow count gap   " + std::to_string(gap), 538, 570, Light);
    std::ostringstream delay;
    delay << "Max shot delay   " << std::fixed << std::setprecision(2)
          << static_cast<double>(lab.maxShotDelay()) / TicksPerSecond << " s";
    label(delay.str(), 817, 570, Light);
}
void MovementLabView::drawRejoin(const RouteLab &lab, double alpha) {
    const auto &s = *lab.rejoin;
    auto *r = renderer_.get();
    DrawPrimitives d(r);
    constexpr SDL_Color Repair{208, 159, 248, 255}, Reference{198, 211, 216, 255};
    const auto pose = [&](const std::vector<Point> &trail) {
        return trail.size() > 1 ? interpolate(trail[trail.size() - 2], trail.back(), alpha)
                                : trail.back();
    };
    const Point hero = pose(s.trail), ally = pose(s.allyTrail);
    fill(r, {20, 132, 610, 464}, Floor);
    fill(r, {646, 132, 414, 464}, Floor);
    label("Actual movement", 36, 155, Light);
    label("Corner A   /   yield and reconnect", 666, 155, Light);
    const auto panel = [&](SDL_Rect box, Point origin, float scale, bool detail) {
        const auto at = [&](Point p) {
            return SDL_FPoint{box.x + static_cast<float>(p.x - origin.x) * scale,
                              box.y + static_cast<float>(p.y - origin.y) * scale};
        };
        SDL_RenderSetClipRect(r, &box);
        fill(r, box, {121, 142, 138, 255});
        for (const auto &tri : lab.channel->mesh)
            d.triangle(at(tri[0]), at(tri[1]), at(tri[2]), {36, 65, 69, 255});
        for (const auto &p : lab.channel->guide.portals)
            d.line(at(p.left), at(p.right), d.size(1.1f, 1), {59, 85, 90, 255});
        auto dashed = [&](Point a, Point b, SDL_Color colour) {
            const auto u = at(a), v = at(b);
            const float dx = v.x - u.x, dy = v.y - u.y, len = std::hypot(dx, dy);
            for (float i = 0; i < len; i += 12) {
                const auto end = std::min(i + 7, len);
                d.line({u.x + dx * i / len, u.y + dy * i / len},
                       {u.x + dx * end / len, u.y + dy * end / len}, d.size(3, 2.2f), colour);
            }
        };
        for (std::size_t i = 1; i < lab.right.plan.points.size(); ++i)
            dashed(lab.right.plan.points[i - 1], lab.right.plan.points[i], Reference);
        for (std::size_t i = 1; i < s.repaired.points.size(); ++i)
            d.line(at(s.repaired.points[i - 1]), at(s.repaired.points[i]), d.size(4.7f, 3.5f),
                   Repair);
        if (!s.repaired.points.empty())
            d.ring(at(s.repaired.points.front()), 7, d.size(2.2f, 1.8f), Repair);
        for (std::size_t i = 1; i < s.trail.size(); ++i)
            d.line(at(s.trail[i - 1]), at(i + 1 == s.trail.size() ? hero : s.trail[i]),
                   d.size(2.8f, 2.2f), Mint);
        const auto ac = at({5.5, 6.5}), bc = at({9.5, 2.5});
        label("A", std::lround(ac.x) - 10, std::lround(ac.y) - 12, Ink, true);
        label("B", std::lround(bc.x) + 10, std::lround(bc.y) + 13, Ink, true);
        diamond(d, at(cellPoint(RouteLab::Goal)), Light);
        const auto body = [&](Point p, double radius, SDL_Color rim, bool heroBody) {
            auto c = at(p);
            auto rr = static_cast<float>(radius) * scale;
            d.disk(c, rr, {23, 47, 50, 255});
            d.ring(c, rr, d.size(2.5f, 2), rim);
            if (heroBody)
                d.triangle({c.x - 4, c.y + 3}, {c.x + 4, c.y + 3}, {c.x, c.y - 4}, rim);
            else
                d.disk(c, 3.5f, rim);
        };
        body(ally, s.ally.radius, Coral, false);
        body(hero, s.soldier.radius, Mint, true);
        if (detail) {
            arrow(d, at(hero), s.soldier.preferred * (scale * .39), true);
            arrow(d, at(hero), s.soldier.velocity * (scale * .39), false);
        }
        SDL_RenderSetClipRect(r, nullptr);
    };
    panel({36, 180, 576, 360}, {-.5, -.5}, 36, false);
    panel({666, 180, 378, 244}, routeZoom_ ? Point{4.55, 5.78} : Point{3.0, 4.96},
          routeZoom_ ? 97.f : 62.f, true);
    const auto eventName = [](RejoinEvent e) {
        switch (e) {
        case RejoinEvent::Start:
            return "Following the original route";
        case RejoinEvent::AllyStopped:
            return "Ally stopped at the exit";
        case RejoinEvent::Avoiding:
            return "Yielding to the ally";
        case RejoinEvent::Wide:
            return "Outside by one body radius";
        case RejoinEvent::AllyLeaving:
            return "Ally leaving the exit";
        case RejoinEvent::NewRoute:
            return "Remaining route recomputed";
        case RejoinEvent::Resumed:
            return "Following the route again";
        case RejoinEvent::Arrived:
            return "Arrived at the goal";
        }
        return "";
    };
    label(eventName(s.marks.back().event), 666, 453, Light);
    std::ostringstream gap;
    gap << std::fixed << std::setprecision(2) << "Offset   " << s.offset << "     Peak   "
        << s.maxOffset << "  cells";
    label(gap.str(), 666, 486, Dim);
    if (!s.repaired.points.empty())
        label("Rejoined with " + std::to_string(lab.channel->guide.portals.size() - s.repairGate) +
                  " gates left",
              666, 518, Repair);
    else
        label(s.allyPhase == AllyPhase::Hold ? "Ally holding position" : "Ally moving", 666, 518,
              Coral);
    label("Original   - -", 36, 568, Reference);
    label("Actual trail", 192, 568, Mint);
    label("New route", 380, 568, Repair);
    label("Desired velocity", 666, 568, Gold);
    label("Actual velocity", 859, 568, Mint);
}

void MovementLabView::drawFunnel(const RouteLab &lab, double alpha) {
    auto *r = renderer_.get();
    const DrawPrimitives d(r);
    const auto &channel = *lab.channel;
    constexpr SDL_Color MeshEdge{63, 95, 97, 255}, Gate{114, 161, 173, 255};
    const SDL_Rect map{36, 180, 576, 360}, detail{666, 225, 378, 202};
    const bool hasGate = !channel.guide.portals.empty();
    const auto selected = hasGate ? selectedPortal_ % channel.guide.portals.size() : 0;
    const auto coord = [](Point p) {
        std::ostringstream s;
        s << std::fixed << std::setprecision(2) << p.x << ", " << p.y;
        return s.str();
    };
    const auto lengthText = [](double n) {
        std::ostringstream s;
        s << std::fixed << std::setprecision(2) << n;
        return s.str();
    };
    fill(r, {20, 132, 610, 464}, Floor);
    fill(r, {646, 132, 414, 464}, Floor);
    label("Theta* channel", 36, 155, Light);
    label(std::to_string(channel.guide.triangles.size()) + " triangles   /   " +
              std::to_string(channel.guide.portals.size()) + " shared edges",
          265, 155, Dim);
    label("Upper corner", 666, 156, Light);
    label("Diameter 1.30", 916, 156, Dim);
    label("Theta*   " + lengthText(lab.left.plan.length), 666, 198, Gold);
    label("r-funnel   " + lengthText(lab.right.plan.length), 854, 198, Mint);
    const auto drawMap = [&](SDL_Rect clip, Point origin, float scale, bool overview) {
        const auto at = [&](Point p) {
            return SDL_FPoint{clip.x + static_cast<float>((p.x - origin.x) * scale),
                              clip.y + static_cast<float>((p.y - origin.y) * scale)};
        };
        SDL_RenderSetClipRect(r, &clip);
        fill(r, clip, {121, 142, 138, 255});
        for (const auto &t : channel.mesh)
            d.triangle(at(t[0]), at(t[1]), at(t[2]), {28, 52, 56, 255});
        for (std::size_t i = 0; i < channel.guide.triangles.size(); ++i) {
            const auto &t = channel.mesh[channel.guide.triangles[i]];
            const SDL_Color colour = overview && hasGate && (i == selected || i == selected + 1)
                                         ? SDL_Color{48, 97, 101, 255}
                                     : i % 2 ? SDL_Color{41, 69, 72, 255}
                                             : SDL_Color{36, 62, 67, 255};
            d.triangle(at(t[0]), at(t[1]), at(t[2]), colour);
        }
        for (const auto &t : channel.mesh)
            for (int j = 0; j < 3; ++j)
                d.line(at(t[j]), at(t[(j + 1) % 3]), d.size(1.2f, 1.1f), MeshEdge);
        if (overview) {
            for (const auto &door : channel.guide.portals)
                d.line(at(door.left), at(door.right), d.size(2.2f, 1.7f), Gate);
            for (std::size_t i = 0; i < channel.guide.triangles.size(); ++i) {
                const auto &t = channel.mesh[channel.guide.triangles[i]];
                auto pos = at((t[0] + t[1] + t[2]) * (1. / 3));
                label("T" + std::to_string(i + 1), std::lround(pos.x), std::lround(pos.y), Light,
                      true);
            }
            if (hasGate) {
                const auto &door = channel.guide.portals[selected];
                d.line(at(door.left), at(door.right), d.size(4.3f, 3.2f), Blue);
                d.disk(at(door.left), 4, Blue);
                d.disk(at(door.right), 4, Blue);
            }
        }
        const auto path = [&](const RoutePath &route, bool theta) {
            for (std::size_t i = 1; i < route.points.size(); ++i) {
                auto a = at(route.points[i - 1]), b = at(route.points[i]);
                if (!theta) {
                    d.line(a, b, d.size(3.0f, 2.3f), Mint);
                    continue;
                }
                const float dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy);
                for (float t = 0; t < len; t += 13) {
                    const float end = std::min(t + 8, len);
                    d.line({a.x + dx * t / len, a.y + dy * t / len},
                           {a.x + dx * end / len, a.y + dy * end / len}, d.size(3.2f, 2.4f), Gold);
                }
            }
        };
        path(lab.left.plan, true);
        path(lab.right.plan, false);
        for (auto k : lab.left.plan.stops)
            if (k + 1 < lab.left.plan.points.size())
                d.disk(at(lab.left.plan.points[k]), d.size(3, 2.5f), Gold);
        const Point waypoint{11, 1};
        const auto wp = at(waypoint);
        d.ring(wp, 6, d.size(2.5f, 2), Gold);
        if (!overview)
            label("(11, 1)", std::lround(wp.x + 4), std::lround(wp.y - 17), Gold, true);
        if (!overview && lab.right.plan.stops.size() >= 2) {
            const auto &p = lab.right.plan;
            const Point exit = p.points[p.stops[p.stops.size() - 2]];
            // Mark the physical contact on the wall, so the radius and the outgoing
            // tangent can be read even while both moving bodies are far away.
            double nearest = std::numeric_limits<double>::infinity();
            Point contact = exit;
            for (int id = 0; id < lab.board.size(); ++id) {
                const auto c = lab.board.cell(id);
                if (lab.board.walkable(c))
                    continue;
                const Point q{std::clamp(exit.x, c.x - .5, c.x + .5),
                              std::clamp(exit.y, c.y - .5, c.y + .5)};
                const double dist = dot(q - exit, q - exit);
                if (dist < nearest) {
                    nearest = dist;
                    contact = q;
                }
            }
            d.line(at(exit), at(contact), d.size(2, 1.6f), Dim);
            d.disk(at(contact), 3, Light);
            d.ring(at(exit), static_cast<float>(lab.right.radius) * scale, d.size(2.2f, 1.8f),
                   Mint);
            d.disk(at(exit), 3.3f, Mint);
        }
        diamond(d, at(cellPoint(RouteLab::Goal)), Light);
        const auto start = at(cellPoint(RouteLab::Start));
        if (overview)
            d.ring(start, 6, d.size(2, 2), Light);
        for (const auto *trial : {&lab.left, &lab.right}) {
            const auto frame = trial->frame(trial->finished() ? 1 : alpha);
            if (frame.distance < 1e-8)
                continue;
            const auto c = at(frame.position);
            const auto colour = trial == &lab.left ? Gold : Mint;
            d.ring(c, static_cast<float>(trial->radius) * scale, d.size(2, 1.7f), colour);
            d.disk(c, 3, colour);
        }
        if (hasGate) {
            const auto &edge = channel.guide.portals[selected];
            if (!overview)
                d.line(at(edge.left), at(edge.right), d.size(2.5f, 2), Blue);
            d.ring(at(edge.crossing), 6.2f, d.size(2.3f, 1.9f), Gold);
            if (selected < channel.pulled.portals.size()) {
                const auto crossing = at(channel.pulled.portals[selected].crossing);
                d.disk(crossing, 4.8f, Ink);
                d.disk(crossing, 3.1f, Mint);
            }
        }
        SDL_RenderSetClipRect(r, nullptr);
    };
    drawMap(map, {-0.5, -0.5}, 36, true);
    drawMap(detail, routeZoom_ ? Point{8.32, 0.5} : Point{8.05, -0.30}, routeZoom_ ? 113.f : 58.f,
            false);
    if (lab.right.plan.stops.size() >= 2) {
        const auto &p = lab.right.plan;
        label("Last tangent   (" + coord(p.points[p.stops[p.stops.size() - 2]]) + ")", 666, 456,
              Mint);
        label("Straight from tangent to goal (14, 1)", 666, 486, Light);
        label("Ring = body at exit", 666, 516, Dim);
    } else
        label("No clear funnel route", 666, 456, Light);
    d.line({38, 569}, {67, 569}, 3, Gold);
    label("Theta*", 76, 568, Gold);
    d.line({164, 569}, {193, 569}, 3, Mint);
    label("r-funnel", 201, 568, Mint);
    d.line({316, 569}, {345, 569}, 4, Blue);
    label("Selected shared edge", 354, 568, Light);
    if (hasGate) {
        fill(r, PreviousGate, {58, 82, 83, 255});
        fill(r, NextGate, {58, 82, 83, 255});
        label("<", PreviousGate.x + PreviousGate.w / 2, 571, Light, true);
        label(">", NextGate.x + NextGate.w / 2, 571, Light, true);
        label("Gate " + std::to_string(selected + 1) + " / " +
                  std::to_string(channel.guide.portals.size()) + "    T" +
                  std::to_string(selected + 1) + " to T" + std::to_string(selected + 2),
              857, 571, Light, true);
    }
}

void MovementLabView::drawRoutes(const RouteLab &lab, double alpha) {
    auto *r = renderer_.get();
    const DrawPrimitives d(r);
    const bool original = lab.mode == RouteMode::Grid;
    const int tile = routeZoom_ ? 110 : 30;
    constexpr int gridY = 205;
    const auto coord = [](Point p) {
        return "(" + std::to_string(std::lround(p.x)) + ", " + std::to_string(std::lround(p.y)) +
               ")";
    };
    const auto dashed = [&](SDL_FPoint a, SDL_FPoint b) {
        const float dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy);
        for (float start = 0; start < len; start += 13) {
            const float end = std::min(start + 8, len);
            d.line({a.x + dx * start / len, a.y + dy * start / len},
                   {a.x + dx * end / len, a.y + dy * end / len}, d.size(5, 3.7f), Gold);
        }
    };
    const SDL_Color otherColour{172, 165, 216, 255};
    const auto panel = [&](int index, const RouteTrial &trial, const char *name, Point outgoing,
                           const RouteTrial &other) {
        const int left = 20 + index * 526, gridX = left + 17;
        const Point origin = routeZoom_
                                 ? Point{9.55 - 240.0 / tile,
                                         (lab.mode == RouteMode::Narrow ? 0.0 : 2.5) - 150.0 / tile}
                                 : Point{-0.5, -0.5};
        const auto at = [&](Point p) {
            return SDL_FPoint{static_cast<float>(gridX + (p.x - origin.x) * tile),
                              static_cast<float>(gridY + (p.y - origin.y) * tile)};
        };
        fill(r, {left, 132, 514, 405}, Floor);
        label(name, left + 17, 151, Light);
        const auto &trail = trial.trail;
        const auto frame = trial.frame(trial.finished() ? 1 : alpha);
        const Point pose = frame.position;
        std::ostringstream meters;
        if (trial.blocked)
            meters << "No clear route for this body";
        else
            meters << std::fixed << std::setprecision(2) << "Plan  " << trial.plan.length
                   << "     Walked  " << frame.distance << "  cells";
        if (lastRouteMeters_[index] != meters.str()) {
            lastRouteMeters_[index] = meters.str();
            routeMeters_[index] = makeLabel(font_.get(), lastRouteMeters_[index]);
        }
        place(routeMeters_[index].get(), left + 17, 182, Dim);
        const SDL_Rect clip{gridX, gridY, 480, 300};
        SDL_RenderSetClipRect(r, &clip);
        for (int cell = 0; cell < lab.board.size(); ++cell) {
            const auto p = lab.board.cell(cell);
            const auto topLeft = at({p.x - 0.5, p.y - 0.5});
            const bool floor = lab.board.walkable(p);
            fill(r,
                 {static_cast<int>(std::lround(topLeft.x)),
                  static_cast<int>(std::lround(topLeft.y)), tile - (floor ? 1 : 0),
                  tile - (floor ? 1 : 0)},
                 floor ? SDL_Color{33, 62, 65, 255} : SDL_Color{126, 151, 148, 255});
        }
        for (std::size_t i = 1; i < other.plan.points.size(); ++i)
            d.line(at(other.plan.points[i - 1]), at(other.plan.points[i]), d.size(1.8f, 1.6f),
                   otherColour);
        for (std::size_t i = 1; i < trial.plan.points.size(); ++i)
            dashed(at(trial.plan.points[i - 1]), at(trial.plan.points[i]));
        // Keep the sample history independent of the plan. Batch collinear samples for display.
        Point begin = trail.front(), end = begin;
        for (std::size_t i = 1; i <= frame.last + 1; ++i) {
            const Point sample = i == frame.last + 1 ? pose : trail[i];
            if (std::abs(cross(end - begin, sample - end)) > 1e-9 ||
                dot(end - begin, sample - end) < 0) {
                d.line(at(begin), at(end), d.size(2.6f, 2.2f), Mint);
                begin = end;
            }
            end = sample;
        }
        if (dot(end - begin, end - begin) > 1e-12)
            d.line(at(begin), at(end), d.size(2.6f, 2.2f), Mint);
        for (auto stop : trial.plan.stops)
            if (stop + 1 < trial.plan.points.size())
                d.disk(at(trial.plan.points[stop]), d.size(3, 2.5f), Gold);
        diamond(d, at(cellPoint(RouteLab::Goal)), Light);
        d.ring(at(cellPoint(RouteLab::Start)), 5, d.size(1.5f, 1.5f), Light);
        if (original)
            d.ring(at(outgoing), 7, d.size(2, 1.8f), Coral);
        const auto centre = at(pose);
        d.disk(centre, static_cast<float>(trial.radius) * tile, Ink);
        d.disk(centre, static_cast<float>(trial.radius) * tile - 2, Light);
        d.triangle({centre.x - 4, centre.y - 3}, {centre.x + 4, centre.y - 3},
                   {centre.x, centre.y + 4}, Ink);
        if (original)
            d.ring(at(lab.split), 13, d.size(2.5f, 2), Coral);
        SDL_RenderSetClipRect(r, nullptr);
        label(original                        ? "First separate waypoint   " + coord(outgoing)
              : lab.mode == RouteMode::Narrow ? "Upper gate width   1.00 cell"
              : index == 0                    ? "Turns at cell centres"
                                              : "Gold dots mark tangent entry and exit",
              left + 17, 520, Light);
    };
    panel(0, lab.left, original ? "BFS + line simplification" : "Theta*   /   cell centres",
          lab.leftNext, lab.right);
    panel(1, lab.right, original ? "Theta*   /   cell centres" : "Theta*   /   tightened corners",
          lab.rightNext, lab.left);
    fill(r, {20, 544, 1040, 52}, Floor);
    dashed({36, 570}, {77, 570});
    label("Plan", 86, 570, Gold);
    d.line({167, 570}, {206, 570}, d.size(2.6f, 2.2f), Mint);
    label("Walked", 215, 570, Mint);
    d.line({325, 570}, {359, 570}, d.size(1.8f, 1.6f), otherColour);
    label("Other plan", 368, 570, Light);
    if (original) {
        d.ring({541, 570}, 10, d.size(2.5f, 2), Coral);
        label("Split at " + coord(lab.split), 559, 570, Light);
    } else
        label(lab.mode == RouteMode::Narrow  ? "Narrow gate"
              : lab.mode == RouteMode::Large ? "Large body"
                                             : "Standard body",
              533, 570, Light);
    diamond(d, {821, 570}, Light);
    label("Goal " + coord(cellPoint(RouteLab::Goal)), 840, 570, Light);
}

void MovementLabView::drawClearance(const ClearanceLab &lab, double alpha) {
    auto *r = renderer_.get();
    const DrawPrimitives d(r);
    constexpr int scale = 100, top = 276;
    constexpr SDL_Color stone{34, 54, 58, 255}, floorColour{78, 103, 103, 255};
    constexpr SDL_Color accessible{72, 150, 134, 255}, excluded{148, 79, 65, 255};
    constexpr double diameter = 2 * Passage::Radius;
    const auto panel = [&](int x, const PassageTrial &trial, const char *name) {
        const auto &p = trial.passage;
        const auto bow = interpolate(trial.previousArcher, trial.archer, alpha);
        const auto foot = interpolate(trial.previousInfantry, trial.infantry, alpha);
        const int left = x + 27;
        const auto at = [&](Point v) {
            return SDL_FPoint{static_cast<float>(left + v.x * scale),
                              static_cast<float>(top + v.y * scale)};
        };
        fill(r, {x, FloorY, 514, 398}, Floor);
        label(name, x + 20, 165, Light);
        std::ostringstream depth;
        depth << "Depth   " << std::fixed << std::setprecision(2) << p.depth;
        label(depth.str(), x + 367, 165, Dim);
        fill(r, {x + 12, 192, 490, 207}, stone);
        const auto floorRect = [&](double x1, double y1, double w, double h) {
            fill(r,
                 {left + static_cast<int>(std::lround(x1 * scale)),
                  top + static_cast<int>(std::lround(y1 * scale)),
                  static_cast<int>(std::lround(w * scale)),
                  static_cast<int>(std::lround(h * scale))},
                 floorColour);
        };
        floorRect(0, 0, Passage::Length, Passage::Width);
        floorRect(Passage::LeftLip, -p.depth, Passage::RightLip - Passage::LeftLip, p.depth);
        if (centres_) {
            // Join vertical slices into filled meshes. A one-logical-pixel rectangle can
            // round to zero width on a scaled software renderer.
            const auto band = [&](bool blocked) {
                std::vector<SDL_Vertex> vertices;
                std::vector<int> indices;
                const double radius = Passage::Radius;
                const double leftX = blocked ? std::max(radius, bow.x - diameter) : radius;
                const double rightX = blocked ? std::min(Passage::Length - radius, bow.x + diameter)
                                              : Passage::Length - radius;
                const int slices = static_cast<int>(std::ceil((rightX - leftX) * scale));
                const auto colour = blocked ? excluded : accessible;
                for (int i = 0; i <= slices; ++i) {
                    const double wx = leftX + (rightX - leftX) * i / slices;
                    double low = p.topAt(wx, radius), high = Passage::Width - radius;
                    if (blocked) {
                        const double dx = wx - bow.x;
                        const double dy = std::sqrt(std::max(0.0, diameter * diameter - dx * dx));
                        const double floorTop = low;
                        low = std::clamp(bow.y - dy, floorTop, high);
                        high = std::clamp(bow.y + dy, floorTop, high);
                    }
                    vertices.push_back({at({wx, low}), colour, {}});
                    vertices.push_back({at({wx, high}), colour, {}});
                    if (i > 0) {
                        const int n = 2 * i;
                        indices.insert(indices.end(), {n - 2, n - 1, n, n, n - 1, n + 1});
                    }
                }
                if (SDL_RenderGeometry(r, nullptr, vertices.data(),
                                       static_cast<int>(vertices.size()), indices.data(),
                                       static_cast<int>(indices.size())) != 0)
                    throw std::runtime_error(SDL_GetError());
            };
            band(false);
            band(true);
            d.ring(at(bow), static_cast<float>(diameter * scale), d.size(1.7f, 1.6f), Coral);
        }
        if (!centres_) {
            const auto upper = at({bow.x, bow.y + Passage::Radius});
            const auto lower = at({bow.x, Passage::Width});
            for (float y = upper.y; y < lower.y; y += 7)
                d.line({upper.x, y}, {upper.x, std::min(y + 4.0f, lower.y)}, d.size(1.7f, 1.6f),
                       Light);
            for (auto end : {upper, lower})
                d.line({end.x - 5, end.y}, {end.x + 5, end.y}, d.size(2.0f, 1.8f), Light);
        }
        if (trial.phase == PassagePhase::Pass) {
            Point prev = foot;
            for (std::size_t i = trial.nextWaypoint; i < trial.route.size(); ++i) {
                d.line(at(prev), at(trial.route[i]), d.size(2, 1.8f), Light);
                prev = trial.route[i];
            }
        }
        diamond(d, at(Passage::Exit), Light);
        if (centres_) {
            d.disk(at(bow), 5, Gold);
            d.disk(at(foot), 7, Ink);
            d.disk(at(foot), 4.5f, Mint);
        } else {
            const auto body = [&](Point centre, SDL_Color colour) {
                d.disk(at(centre), static_cast<float>(Passage::Radius * scale), colour);
                d.disk(at(centre), static_cast<float>(Passage::Radius * scale) - d.size(3, 2),
                       {static_cast<Uint8>(colour.r * 0.49), static_cast<Uint8>(colour.g * 0.49),
                        static_cast<Uint8>(colour.b * 0.49), 255});
                d.disk(at(centre), 3.5f, colour);
            };
            body(bow, Gold);
            body(foot, Mint);
        }
        const double gap = p.opening(bow);
        std::ostringstream measure;
        measure << "Opening   " << std::fixed << std::setprecision(2) << gap
                << "     /     Body width   0.68";
        label(measure.str(), x + 20, 426, Light);
        const int gauge = 320;
        fill(r, {x + 20, 450, gauge, 9}, {54, 81, 82, 255});
        fill(r, {x + 20, 450, static_cast<int>(std::lround(gap * gauge)), 9},
             gap > diameter ? Mint : Coral);
        const float mark = static_cast<float>(x + 20 + diameter * gauge);
        d.line({mark, 445}, {mark, 464}, d.size(2.4f, 2), Light);
        const char *state = "";
        switch (trial.phase) {
        case PassagePhase::Approach:
            state = "Infantry approaching";
            break;
        case PassagePhase::Yield:
            state = "Archer making room";
            break;
        case PassagePhase::Blocked:
            state = "Blocked at the narrowest point";
            break;
        case PassagePhase::Pass:
            state = "Infantry passing";
            break;
        case PassagePhase::Arrived:
            state = "Infantry reached the exit";
            break;
        }
        label(state, x + 20, 496, trial.phase == PassagePhase::Blocked ? Coral : Light);
    };
    panel(20, lab.shallow, "Shallow recess");
    panel(546, lab.deep, "Deep recess");
    fill(r, {20, 544, 1040, 52}, Floor);
    if (centres_) {
        fill(r, {38, 561, 20, 18}, accessible);
        label("Free for infantry centre", 68, 570, Light);
        fill(r, {335, 561, 20, 18}, excluded);
        label("Blocked by archer", 365, 570, Light);
        d.disk({626, 570}, 5, Mint);
        label("Infantry centre", 643, 570, Light);
    } else {
        d.disk({48, 570}, 9, Gold);
        label("Archer", 68, 570, Light);
        d.disk({207, 570}, 9, Mint);
        label("Infantry", 227, 570, Light);
        label("Corridor width   1.00", 437, 570, Dim);
    }
    diamond(d, {898, 570}, Light);
    label("Exit", 917, 570, Light);
}
} // namespace skirmish
