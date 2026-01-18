#include "Systems.h"

#include <SFML/Graphics.hpp>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iomanip>
#include <sstream>
#include <utility>

namespace {
constexpr float kActorWidth = 40.0f;
constexpr float kActorHeight = 80.0f;
constexpr float kPlayerSpeed = 150.0f;
constexpr float kAllySpeed = 150.0f;
constexpr float kEnemySpeed = 150.0f;
constexpr float kDepthSpeed = 60.0f;
constexpr float kDashDuration = 0.2f;
constexpr float kDashCooldown = 2.0f;
constexpr float kDodgeDistance = 64.0f;
constexpr float kDodgeDuration = 0.55f;
constexpr float kDodgeCooldown = 1.2f;
constexpr float kHoldToDodge = 0.90f;
constexpr float kPlayerRadius = 22.0f;
constexpr float kAllyRadius = 20.0f;
constexpr float kEnemyRadius = 20.0f;
constexpr float kBaseShootRangeWorld = 520.0f;
constexpr float kAllyFireCooldown = 0.65f;
constexpr float kAllyReacquireInterval = 0.40f;
constexpr float kCommandRadius = 220.0f;
constexpr float kHoldWanderRadius = 32.0f;
constexpr float kEllipseSquash = 0.45f;
constexpr float kFollowDelay = 2.5f;
constexpr float kAttackLoseDelay = 1.0f;
constexpr float kShotRecheckDelay = 0.12f;
constexpr float kAimLineTtl = 0.18f;
constexpr float kEnemyLineAvoidRadius = 28.0f;
constexpr float kEnemyLineAvoidStrength = 45.0f;

enum class ShotResult { HitNone, HitAlly, HitEnemy, HitCommander };

struct ResolveShotResult {
    ShotResult result = ShotResult::HitNone;
    FirstHit hit;
    bool fallbackApplied = false;
};

struct ShotDamageProfile {
    int vsPlayer = 0;
    int vsAlly = 0;
    int vsEnemy = 0;
    int intended = 0;
};

ShotFeedback MakeShot(ShotFeedback::Kind kind, const sf::Vector2f& start, const sf::Vector2f& end, float ttl, float total,
                      bool blocked, bool enemyShot, bool allyShot, FirstHit::Type ownerType, int ownerIndex) {
    ShotFeedback shot;
    shot.kind = kind;
    shot.start = start;
    shot.end = end;
    shot.ttl = ttl;
    shot.total = total;
    shot.blocked = blocked;
    shot.enemyShot = enemyShot;
    shot.allyShot = allyShot;
    shot.ownerType = ownerType;
    shot.ownerIndex = ownerIndex;
    return shot;
}

float DepthScale(float yDepth, const WorldState& world) {
    float t = (yDepth - world.yMin) / (world.yMax - world.yMin);
    return Lerp(0.70f, 1.35f, Clamp(t, 0.0f, 1.0f));
}

float RenderYOffset(float yDepth, const WorldState& world) {
    float yMid = (world.yMin + world.yMax) * 0.5f;
    return (yDepth - yMid) * 0.08f;
}

float RenderY(float yDepth, const WorldState& world) {
    return yDepth + RenderYOffset(yDepth, world);
}

struct RangeEllipse {
    sf::Vector2f center;
    float rx = 0.0f;
    float ry = 0.0f;
};

constexpr float kRangeEps = 1e-4f;

RangeEllipse GetShootRangeEllipseWorld(const sf::Vector2f& center) {
    float rx = kBaseShootRangeWorld;
    float ry = rx * kEllipseSquash;
    return {center, rx, ry};
}

bool InShootRange(const sf::Vector2f& center, const sf::Vector2f& target, const WorldState& world) {
    (void)world;
    RangeEllipse ellipse = GetShootRangeEllipseWorld(center);
    float dx = target.x - ellipse.center.x;
    float dy = target.y - ellipse.center.y;
    float nx = dx / ellipse.rx;
    float ny = dy / ellipse.ry;
    return (nx * nx + ny * ny) <= 1.0f + kRangeEps;
}

void ResolvePersonalSpaceInternal(GameState& game, const WorldState& world, float dt) {
    (void)dt;
    (void)world;
    struct ActorRef {
        FirstHit::Type type;
        int index;
        Transform* transform;
    };
    std::vector<ActorRef> actors;
    actors.push_back({FirstHit::Type::Player, -1, &game.player.transform});
    for (size_t i = 0; i < game.allies.size(); ++i) {
        if (game.allies[i].life != LifeState::Alive) continue;
        actors.push_back({FirstHit::Type::Ally, static_cast<int>(i), &game.allies[i].transform});
    }
    for (size_t i = 0; i < game.enemies.size(); ++i) {
        if (game.enemies[i].life != LifeState::Alive) continue;
        actors.push_back({FirstHit::Type::Enemy, static_cast<int>(i), &game.enemies[i].transform});
    }

    const float basePersonalRadius = 18.0f;
    for (size_t i = 0; i < actors.size(); ++i) {
        for (size_t j = i + 1; j < actors.size(); ++j) {
            Transform& a = *actors[i].transform;
            Transform& b = *actors[j].transform;
            float rxA = basePersonalRadius;
            float ryA = rxA * kEllipseSquash;
            float rxB = basePersonalRadius;
            float ryB = rxB * kEllipseSquash;
            float rxSum = rxA + rxB;
            float rySum = ryA + ryB;
            sf::Vector2f delta(b.x - a.x, b.yDepth - a.yDepth);
            float nx = delta.x / rxSum;
            float ny = delta.y / rySum;
            float distNormSq = nx * nx + ny * ny;
            if (distNormSq >= 1.0f) continue;
            float dist = Len(delta);
            if (dist <= 0.001f) {
                delta = sf::Vector2f(1.0f, 0.0f);
                dist = 1.0f;
            }
            sf::Vector2f dir(delta.x / dist, delta.y / dist);
            float overlap = 1.0f - std::sqrt(distNormSq);
            float push = Clamp(overlap * 0.5f * basePersonalRadius, 0.0f, 2.5f);
            a.x -= dir.x * push;
            a.yDepth -= dir.y * push;
            b.x += dir.x * push;
            b.yDepth += dir.y * push;

            a.x = Clamp(a.x, 0.0f, world.alleyWidth);
            a.yDepth = Clamp(a.yDepth, world.yMin, world.yMax);
            b.x = Clamp(b.x, 0.0f, world.alleyWidth);
            b.yDepth = Clamp(b.yDepth, world.yMin, world.yMax);
        }
    }
}

bool InEllipseRange(const sf::Vector2f& center, const sf::Vector2f& point, float baseRadius, const WorldState& world) {
    float scale = DepthScale(center.y, world);
    float rx = baseRadius * scale;
    float ry = rx * kEllipseSquash;
    float dx = point.x - center.x;
    float dy = point.y - center.y;
    return (dx * dx) / (rx * rx) + (dy * dy) / (ry * ry) <= 1.0f;
}

bool InRangeDistance(const sf::Vector2f& center, const sf::Vector2f& point, float baseRadius) {
    float dx = point.x - center.x;
    float dy = point.y - center.y;
    return (dx * dx + dy * dy) <= baseRadius * baseRadius;
}

sf::FloatRect ActorRect(const Transform& t) {
    return sf::FloatRect(t.x - kActorWidth * 0.5f, t.yDepth - kActorHeight * 0.5f, kActorWidth, kActorHeight);
}

sf::Vector2f MuzzleWorld(const Player& player) {
    return sf::Vector2f(player.transform.x + 20.0f, player.transform.yDepth - 10.0f);
}

bool FindPartRect(const Enemy& enemy, Hitbox::Part part, sf::FloatRect& outLocal) {
    for (const Hitbox& hb : enemy.hitboxes) {
        if (hb.part == part) {
            outLocal = hb.localRect;
            return true;
        }
    }
    return false;
}

void UpdateWeapon(Weapon& weapon, float dt) {
    if (weapon.fireCd > 0.0f) {
        weapon.fireCd -= dt;
    }
    if (weapon.reloading) {
        weapon.reloadT -= dt;
        if (weapon.reloadT <= 0.0f) {
            int needed = 10 - weapon.mag;
            int toLoad = std::min(needed, weapon.reserve);
            weapon.mag += toLoad;
            weapon.reserve -= toLoad;
            weapon.reloading = false;
            weapon.reloadT = 0.0f;
        }
    }
}

sf::Color FadeColor(const sf::Color& base, float t) {
    sf::Color c = base;
    c.a = static_cast<sf::Uint8>(255.0f * Clamp(t, 0.0f, 1.0f));
    return c;
}

void StartDodge(Ally& ally, const sf::Vector2f& start, const sf::Vector2f& end, const WorldState& world) {
    sf::Vector2f pos(ally.transform.x, ally.transform.yDepth);
    sf::Vector2f dir = Norm(end - start);
    sf::Vector2f perp = Norm(Perp(dir));
    sf::Vector2f candA(pos.x + perp.x * kDodgeDistance, pos.y + perp.y * kDodgeDistance);
    sf::Vector2f candB(pos.x - perp.x * kDodgeDistance, pos.y - perp.y * kDodgeDistance);
    candA.y = Clamp(candA.y, world.yMin, world.yMax);
    candB.y = Clamp(candB.y, world.yMin, world.yMax);
    float tA = 0.0f;
    float tB = 0.0f;
    float distA = DistSqPointToSegment(candA, start, end, tA);
    float distB = DistSqPointToSegment(candB, start, end, tB);
    sf::Vector2f dodgeEnd = distA >= distB ? candA : candB;
    ally.dodge.active = true;
    ally.dodge.t = 0.0f;
    ally.dodge.duration = kDodgeDuration;
    ally.dodge.start = pos;
    ally.dodge.end = dodgeEnd;
}

void StartDodge(Enemy& enemy, const sf::Vector2f& start, const sf::Vector2f& end, const WorldState& world) {
    sf::Vector2f pos(enemy.transform.x, enemy.transform.yDepth);
    sf::Vector2f dir = Norm(end - start);
    sf::Vector2f perp = Norm(Perp(dir));
    sf::Vector2f candA(pos.x + perp.x * kDodgeDistance, pos.y + perp.y * kDodgeDistance);
    sf::Vector2f candB(pos.x - perp.x * kDodgeDistance, pos.y - perp.y * kDodgeDistance);
    candA.y = Clamp(candA.y, world.yMin, world.yMax);
    candB.y = Clamp(candB.y, world.yMin, world.yMax);
    float tA = 0.0f;
    float tB = 0.0f;
    float distA = DistSqPointToSegment(candA, start, end, tA);
    float distB = DistSqPointToSegment(candB, start, end, tB);
    sf::Vector2f dodgeEnd = distA >= distB ? candA : candB;
    enemy.dodge.active = true;
    enemy.dodge.t = 0.0f;
    enemy.dodge.duration = kDodgeDuration;
    enemy.dodge.start = pos;
    enemy.dodge.end = dodgeEnd;
}

void StartDodge(Player& player, const sf::Vector2f& start, const sf::Vector2f& end, const WorldState& world) {
    sf::Vector2f pos(player.transform.x, player.transform.yDepth);
    sf::Vector2f dir = Norm(end - start);
    sf::Vector2f perp = Norm(Perp(dir));
    sf::Vector2f candA(pos.x + perp.x * kDodgeDistance, pos.y + perp.y * kDodgeDistance);
    sf::Vector2f candB(pos.x - perp.x * kDodgeDistance, pos.y - perp.y * kDodgeDistance);
    candA.y = Clamp(candA.y, world.yMin, world.yMax);
    candB.y = Clamp(candB.y, world.yMin, world.yMax);
    float tA = 0.0f;
    float tB = 0.0f;
    float distA = DistSqPointToSegment(candA, start, end, tA);
    float distB = DistSqPointToSegment(candB, start, end, tB);
    sf::Vector2f dodgeEnd = distA >= distB ? candA : candB;
    player.evade.active = true;
    player.evade.t = 0.0f;
    player.evade.duration = kDodgeDuration;
    player.evade.start = pos;
    player.evade.end = dodgeEnd;
}

bool TryStartEvade(GameState& game, FirstHit::Type type, int index, const sf::Vector2f& start, const sf::Vector2f& end,
                   const WorldState& world) {
    if (type == FirstHit::Type::Player) {
        if (!game.player.evade.active && game.player.evade.cooldown <= 0.0f) {
            StartDodge(game.player, start, end, world);
            game.checklistEvade = true;
            return true;
        }
        return false;
    }
    if (type == FirstHit::Type::Ally) {
        if (index < 0 || index >= static_cast<int>(game.allies.size())) return false;
        Ally& ally = game.allies[index];
        if (!ally.dodge.active && ally.dodge.cooldown <= 0.0f) {
            StartDodge(ally, start, end, world);
            game.checklistEvade = true;
            return true;
        }
        return false;
    }
    if (type == FirstHit::Type::Enemy) {
        if (index < 0 || index >= static_cast<int>(game.enemies.size())) return false;
        Enemy& enemy = game.enemies[index];
        if (!enemy.dodge.active && enemy.dodge.cooldown <= 0.0f) {
            StartDodge(enemy, start, end, world);
            game.checklistEvade = true;
            return true;
        }
        return false;
    }
    return false;
}

sf::Vector2f EnemyPartCenter(const Enemy& enemy, Hitbox::Part part) {
    for (const Hitbox& hb : enemy.hitboxes) {
        if (hb.part == part) {
            sf::Vector2f localCenter(hb.localRect.left + hb.localRect.width * 0.5f,
                                     hb.localRect.top + hb.localRect.height * 0.5f);
            return sf::Vector2f(enemy.transform.x + localCenter.x, enemy.transform.yDepth + localCenter.y);
        }
    }
    return sf::Vector2f(enemy.transform.x, enemy.transform.yDepth);
}

sf::Vector2f GetFeetPosition(const GameState& game, FirstHit::Type type, int index) {
    if (type == FirstHit::Type::Player) {
        return sf::Vector2f(game.player.transform.x, game.player.transform.yDepth);
    }
    if (type == FirstHit::Type::Ally) {
        if (index >= 0 && index < static_cast<int>(game.allies.size())) {
            return sf::Vector2f(game.allies[index].transform.x, game.allies[index].transform.yDepth);
        }
    }
    if (type == FirstHit::Type::Enemy) {
        if (index >= 0 && index < static_cast<int>(game.enemies.size())) {
            return sf::Vector2f(game.enemies[index].transform.x, game.enemies[index].transform.yDepth);
        }
    }
    return sf::Vector2f();
}

// Unified damage resolution for all shot sources.
void ApplyDamage(GameState& game, FirstHit::Type type, int index, int damage) {
    if (type == FirstHit::Type::Player) {
        if (game.commanderInvincible) {
            return;
        }
        game.player.stats.hp -= damage;
        return;
    }
    if (type == FirstHit::Type::Ally) {
        if (index < 0 || index >= static_cast<int>(game.allies.size())) return;
        Ally& ally = game.allies[index];
        if (ally.life != LifeState::Alive) return;
        ally.stats.hp -= damage;
        if (ally.stats.hp <= 0) {
            ally.stats.hp = 0;
            ally.life = LifeState::Downed;
            ally.downedBlockT = 0.0f;
            ally.fadeT = 1.2f;
            ally.dodge.active = false;
            for (Ally& other : game.allies) {
                other.mode = Ally::Mode::Follow;
                other.frozen = false;
                other.currentTargetEnemy = -1;
                other.reacquireT = 0.0f;
            }
        }
        return;
    }
    if (type == FirstHit::Type::Enemy) {
        if (index < 0 || index >= static_cast<int>(game.enemies.size())) return;
        Enemy& enemy = game.enemies[index];
        if (enemy.life != LifeState::Alive) return;
        enemy.stats.hp -= damage;
        if (enemy.stats.hp <= 0) {
            enemy.life = LifeState::Dying;
            enemy.fadeT = 0.6f;
        }
    }
}
} // namespace

void ResolvePersonalSpace(GameState& game, const WorldState& world, float dt) {
    ResolvePersonalSpaceInternal(game, world, dt);
}

InputState BuildInputState(const sf::RenderWindow& window, const InputState& prev, float cameraX) {
    InputState input;
    input.lmbDown = sf::Mouse::isButtonPressed(sf::Mouse::Left);
    input.lmbPressed = input.lmbDown && !prev.lmbDown;
    input.lmbReleased = !input.lmbDown && prev.lmbDown;
    input.rDown = sf::Keyboard::isKeyPressed(sf::Keyboard::R);
    input.rPressed = input.rDown && !prev.rDown;
    input.shiftDown = sf::Keyboard::isKeyPressed(sf::Keyboard::LShift) || sf::Keyboard::isKeyPressed(sf::Keyboard::RShift);
    input.oneDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Num1);
    input.onePressed = input.oneDown && !prev.oneDown;
    input.twoDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Num2);
    input.twoPressed = input.twoDown && !prev.twoDown;
    input.threeDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Num3);
    input.threePressed = input.threeDown && !prev.threeDown;
    input.fourDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Num4);
    input.fourPressed = input.fourDown && !prev.fourDown;
    input.fiveDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Num5);
    input.fivePressed = input.fiveDown && !prev.fiveDown;
    input.sixDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Num6);
    input.sixPressed = input.sixDown && !prev.sixDown;
    input.sevenDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Num7);
    input.sevenPressed = input.sevenDown && !prev.sevenDown;
    input.nDown = sf::Keyboard::isKeyPressed(sf::Keyboard::N);
    input.nPressed = input.nDown && !prev.nDown;
    input.enterDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Enter);
    input.enterPressed = input.enterDown && !prev.enterDown;
    input.spaceDown = sf::Keyboard::isKeyPressed(sf::Keyboard::Space);
    input.spacePressed = input.spaceDown && !prev.spaceDown;

    sf::Vector2i mousePos = sf::Mouse::getPosition(window);
    input.mouseScreen = sf::Vector2f(static_cast<float>(mousePos.x), static_cast<float>(mousePos.y));
    input.mouseWorld = sf::Vector2f(input.mouseScreen.x + cameraX, input.mouseScreen.y);

    return input;
}

void UpdatePlayerMovement(Player& player, const InputState& input, const WorldState& world, float dt, bool frozen) {
    if (player.inputLockT > 0.0f) {
        player.inputLockT -= dt;
        if (player.inputLockT < 0.0f) player.inputLockT = 0.0f;
    }

    if (player.evade.cooldown > 0.0f) {
        player.evade.cooldown -= dt;
    }

    if (player.evade.active) {
        player.evade.t += dt;
        float u = Clamp(player.evade.t / player.evade.duration, 0.0f, 1.0f);
        float eased = EaseOutQuad(u);
        player.transform.x = Lerp(player.evade.start.x, player.evade.end.x, eased);
        player.transform.yDepth = Lerp(player.evade.start.y, player.evade.end.y, eased);
        if (u >= 1.0f) {
            player.evade.active = false;
            player.evade.cooldown = kDodgeCooldown;
        }
        return;
    }

    if (frozen) {
        player.running = false;
        return;
    }

    float moveX = 0.0f;
    float moveY = 0.0f;
    if (player.inputLockT <= 0.0f) {
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::A) || sf::Keyboard::isKeyPressed(sf::Keyboard::Left)) moveX -= 1.0f;
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::D) || sf::Keyboard::isKeyPressed(sf::Keyboard::Right)) moveX += 1.0f;
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::W) || sf::Keyboard::isKeyPressed(sf::Keyboard::Up)) moveY -= 1.0f;
        if (sf::Keyboard::isKeyPressed(sf::Keyboard::S) || sf::Keyboard::isKeyPressed(sf::Keyboard::Down)) moveY += 1.0f;
    }

    bool wantsRun = input.shiftDown;
    bool canRun = wantsRun;
    float speed = kPlayerSpeed;
    if (canRun) speed *= 1.45f;
    player.running = canRun;
    player.transform.x += moveX * speed * dt;
    player.transform.yDepth += moveY * speed * dt;

    player.transform.x = Clamp(player.transform.x, 0.0f, world.alleyWidth);
    player.transform.yDepth = Clamp(player.transform.yDepth, world.yMin, world.yMax);
}

HoverInfo AimSystem(const std::vector<Enemy>& enemies, const WorldState& world, const InputState& input, float cameraX) {
    // Aim target detection: purely cursor-based (no raycast, no depth tolerance).
    HoverInfo hover;
    float bestDist = 1e9f;

    for (size_t i = 0; i < enemies.size(); ++i) {
        const Enemy& enemy = enemies[i];
        if (enemy.life != LifeState::Alive) continue;

        float scale = DepthScale(enemy.transform.yDepth, world);
        float renderY = RenderY(enemy.transform.yDepth, world);
        for (const Hitbox& hb : enemy.hitboxes) {
            sf::FloatRect local = hb.localRect;
            sf::Vector2f localCenter(local.left + local.width * 0.5f, local.top + local.height * 0.5f);
            sf::Vector2f worldCenter(enemy.transform.x + localCenter.x, enemy.transform.yDepth + localCenter.y);

            sf::FloatRect screenRect(
                (enemy.transform.x - cameraX) + local.left * scale,
                renderY + local.top * scale,
                local.width * scale,
                local.height * scale);

            if (screenRect.contains(input.mouseScreen)) {
                float dist = std::hypot(input.mouseWorld.x - worldCenter.x, input.mouseWorld.y - worldCenter.y);
                if (dist < bestDist) {
                    bestDist = dist;
                    hover.valid = true;
                    hover.enemyIndex = static_cast<int>(i);
                    hover.part = hb.part;
                    hover.partCenterWorld = worldCenter;
                    hover.screenRect = screenRect;
                }
            }
        }
    }

    return hover;
}

AimRayInfo ComputeAimRay(const sf::Vector2f& start, const sf::Vector2f& end, const sf::FloatRect& lockedPartRectWorld,
                         const std::vector<Ally>& allies, const std::vector<Enemy>& enemies, int lockedEnemyIndex) {
    // AimRayInfo: compute ally hit for blocking only (no miss model).
    AimRayInfo info;
    info.valid = true;
    info.start = start;
    info.end = end;

    info.hasTargetIntersect = true;
    info.tTarget = 1.0f;
    info.targetPoint = end;

    for (size_t i = 0; i < allies.size(); ++i) {
        const Ally& ally = allies[i];
        if (ally.life == LifeState::Dead || ally.life == LifeState::Dying) continue;
        if (ally.life == LifeState::Downed && ally.downedBlockT <= 0.0f) continue;
        float t = 1.0f;
        if (SegmentHitsActorCircle(start, end, sf::Vector2f(ally.transform.x, ally.transform.yDepth), kAllyRadius, t)) {
            if (!info.hasAllyHit || t < info.tAlly) {
                info.hasAllyHit = true;
                info.allyIndex = static_cast<int>(i);
                info.tAlly = Clamp(t, 0.0f, 1.0f);
                info.allyPoint = Lerp(start, end, info.tAlly);
            }
        }
    }

    if (lockedEnemyIndex >= 0 && lockedEnemyIndex < static_cast<int>(enemies.size()) &&
        enemies[lockedEnemyIndex].life == LifeState::Alive) {
        info.hasEnemyHit = info.hasTargetIntersect;
        info.enemyIndex = lockedEnemyIndex;
        info.tEnemy = info.tTarget;
        info.enemyPoint = info.targetPoint;
    }

    info.blockedByAlly = info.hasAllyHit && info.tAlly < 1.0f;
    return info;
}

FirstHit RaycastFirstCircleHit(const sf::Vector2f& start, const sf::Vector2f& end, bool includePlayer, bool ignorePlayer,
                               const Player& player, const std::vector<Ally>& allies, const std::vector<Enemy>& enemies,
                               int ignoreAllyIndex, int ignoreEnemyIndex) {
    FirstHit hit;
    float bestT = 1.0f;

    if (includePlayer && !ignorePlayer) {
        float t = 1.0f;
        if (SegmentHitsActorCircle(start, end, sf::Vector2f(player.transform.x, player.transform.yDepth), kPlayerRadius, t)) {
            bestT = t;
            hit.type = FirstHit::Type::Player;
            hit.t = Clamp(t, 0.0f, 1.0f);
            hit.point = Lerp(start, end, hit.t);
        }
    }

    for (size_t i = 0; i < allies.size(); ++i) {
        if (static_cast<int>(i) == ignoreAllyIndex) continue;
        const Ally& ally = allies[i];
        if (ally.life == LifeState::Dead || ally.life == LifeState::Dying) continue;
        if (ally.life == LifeState::Downed && ally.downedBlockT <= 0.0f) continue;
        float t = 1.0f;
        if (SegmentHitsActorCircle(start, end, sf::Vector2f(ally.transform.x, ally.transform.yDepth), kAllyRadius, t)) {
            if (t < bestT) {
                bestT = t;
                hit.type = FirstHit::Type::Ally;
                hit.index = static_cast<int>(i);
                hit.t = Clamp(t, 0.0f, 1.0f);
                hit.point = Lerp(start, end, hit.t);
            }
        }
    }

    for (size_t i = 0; i < enemies.size(); ++i) {
        if (static_cast<int>(i) == ignoreEnemyIndex) continue;
        const Enemy& enemy = enemies[i];
        if (enemy.life != LifeState::Alive) continue;
        float t = 1.0f;
        if (SegmentHitsActorCircle(start, end, sf::Vector2f(enemy.transform.x, enemy.transform.yDepth), kEnemyRadius, t)) {
            if (t < bestT) {
                bestT = t;
                hit.type = FirstHit::Type::Enemy;
                hit.index = static_cast<int>(i);
                hit.t = Clamp(t, 0.0f, 1.0f);
                hit.point = Lerp(start, end, hit.t);
            }
        }
    }

    return hit;
}

ShotResult ToShotResult(FirstHit::Type type) {
    switch (type) {
        case FirstHit::Type::Player:
            return ShotResult::HitCommander;
        case FirstHit::Type::Ally:
            return ShotResult::HitAlly;
        case FirstHit::Type::Enemy:
            return ShotResult::HitEnemy;
        default:
            return ShotResult::HitNone;
    }
}

bool IsAliveTarget(const GameState& game, FirstHit::Type type, int index) {
    if (type == FirstHit::Type::Player) {
        return game.player.stats.hp > 0;
    }
    if (type == FirstHit::Type::Ally) {
        return index >= 0 && index < static_cast<int>(game.allies.size()) && game.allies[index].life == LifeState::Alive;
    }
    if (type == FirstHit::Type::Enemy) {
        return index >= 0 && index < static_cast<int>(game.enemies.size()) && game.enemies[index].life == LifeState::Alive;
    }
    return false;
}

int ResolveDamage(const ShotDamageProfile& profile, FirstHit::Type type, bool isIntended) {
    if (isIntended) return profile.intended;
    switch (type) {
        case FirstHit::Type::Player:
            return profile.vsPlayer;
        case FirstHit::Type::Ally:
            return profile.vsAlly;
        case FirstHit::Type::Enemy:
            return profile.vsEnemy;
        default:
            return 0;
    }
}

ResolveShotResult ResolveShot(GameState& game, const WorldState& world, FirstHit::Type shooterType, int shooterIndex,
                              const sf::Vector2f& start, const sf::Vector2f& end, const sf::Vector2f& shooterPos,
                              FirstHit::Type intendedType, int intendedIndex, const ShotDamageProfile& damageProfile,
                              bool allowFallback) {
    ResolveShotResult result;
    game.shotsFired += 1;

    const bool ignorePlayer = (shooterType == FirstHit::Type::Player);
    const int ignoreAllyIndex = (shooterType == FirstHit::Type::Ally) ? shooterIndex : -1;
    const int ignoreEnemyIndex = (shooterType == FirstHit::Type::Enemy) ? shooterIndex : -1;

    FirstHit blocker = RaycastFirstCircleHit(start, end, true, ignorePlayer, game.player, game.allies, game.enemies,
                                             ignoreAllyIndex, ignoreEnemyIndex);

    if (blocker.type != FirstHit::Type::None) {
        bool isIntended = blocker.type == intendedType && blocker.index == intendedIndex;
        int damage = ResolveDamage(damageProfile, blocker.type, isIntended);
        ApplyDamage(game, blocker.type, blocker.index, damage);
        result.hit = blocker;
        result.result = ToShotResult(blocker.type);
        game.shotsHit += 1;
        return result;
    }

    sf::Vector2f targetFeet = GetFeetPosition(game, intendedType, intendedIndex);
    if (allowFallback && InShootRange(shooterPos, targetFeet, world) &&
        IsAliveTarget(game, intendedType, intendedIndex)) {
        int damage = ResolveDamage(damageProfile, intendedType, true);
        ApplyDamage(game, intendedType, intendedIndex, damage);
        result.hit.type = intendedType;
        result.hit.index = intendedIndex;
        result.hit.point = end;
        result.result = ToShotResult(intendedType);
        result.fallbackApplied = true;
        game.shotsHit += 1;
        game.shotsFallback += 1;
    }

    return result;
}

struct TargetInfo {
    FirstHit::Type type = FirstHit::Type::None;
    int index = -1;
    sf::Vector2f point;
};

TargetInfo FindNearestEnemyTarget(const GameState& game, const WorldState& world, const Enemy& enemy, bool fightEachOther) {
    TargetInfo info;
    float bestDistSq = 1e9f;

    sf::Vector2f enemyPos(enemy.transform.x, enemy.transform.yDepth);
    if (fightEachOther) {
        for (size_t i = 0; i < game.enemies.size(); ++i) {
            const Enemy& other = game.enemies[i];
            if (&other == &enemy) continue;
            if (other.life != LifeState::Alive) continue;
            sf::Vector2f targetFeet(other.transform.x, other.transform.yDepth);
            if (!InShootRange(enemyPos, targetFeet, world)) continue;
            float dx = targetFeet.x - enemyPos.x;
            float dy = targetFeet.y - enemyPos.y;
            float distSq = dx * dx + dy * dy;
            if (distSq < bestDistSq) {
                bestDistSq = distSq;
                info.type = FirstHit::Type::Enemy;
                info.index = static_cast<int>(i);
                info.point = EnemyPartCenter(other, Hitbox::Body);
            }
        }
        return info;
    }

    if (game.player.stats.hp > 0) {
        sf::Vector2f playerPos(game.player.transform.x, game.player.transform.yDepth);
        if (InShootRange(enemyPos, playerPos, world)) {
            float dx = playerPos.x - enemyPos.x;
            float dy = playerPos.y - enemyPos.y;
            float distSq = dx * dx + dy * dy;
            if (distSq < bestDistSq) {
                bestDistSq = distSq;
                info.type = FirstHit::Type::Player;
                info.index = -1;
                info.point = playerPos;
            }
        }
    }

    for (size_t i = 0; i < game.allies.size(); ++i) {
        const Ally& ally = game.allies[i];
        if (ally.life != LifeState::Alive) continue;
        sf::Vector2f allyPos(ally.transform.x, ally.transform.yDepth);
        if (!InShootRange(enemyPos, allyPos, world)) continue;
        float dx = allyPos.x - enemyPos.x;
        float dy = allyPos.y - enemyPos.y;
        float distSq = dx * dx + dy * dy;
        if (distSq < bestDistSq) {
            bestDistSq = distSq;
            info.type = FirstHit::Type::Ally;
            info.index = static_cast<int>(i);
            info.point = allyPos;
        }
    }

    return info;
}

TargetInfo FindNearestAllyTarget(const GameState& game, const WorldState& world, const Ally& ally, int selfIndex) {
    TargetInfo info;
    float bestDistSq = 1e9f;
    sf::Vector2f allyPos(ally.transform.x, ally.transform.yDepth);

    if (game.player.stats.hp > 0) {
        sf::Vector2f playerPos(game.player.transform.x, game.player.transform.yDepth);
        if (InShootRange(allyPos, playerPos, world)) {
            float dx = playerPos.x - allyPos.x;
            float dy = playerPos.y - allyPos.y;
            float distSq = dx * dx + dy * dy;
            if (distSq < bestDistSq) {
                bestDistSq = distSq;
                info.type = FirstHit::Type::Player;
                info.index = -1;
                info.point = playerPos;
            }
        }
    }

    for (size_t i = 0; i < game.allies.size(); ++i) {
        if (static_cast<int>(i) == selfIndex) continue;
        const Ally& other = game.allies[i];
        if (other.life != LifeState::Alive) continue;
        sf::Vector2f otherPos(other.transform.x, other.transform.yDepth);
        if (!InShootRange(allyPos, otherPos, world)) continue;
        float dx = otherPos.x - allyPos.x;
        float dy = otherPos.y - allyPos.y;
        float distSq = dx * dx + dy * dy;
        if (distSq < bestDistSq) {
            bestDistSq = distSq;
            info.type = FirstHit::Type::Ally;
            info.index = static_cast<int>(i);
            info.point = otherPos;
        }
    }

    return info;
}

void UpdateAimState(AimContext& aim, const InputState& input, const AimRayInfo& rayInfo, const std::vector<Ally>& allies, float dt) {
    if (aim.orderedTextT > 0.0f) {
        aim.orderedTextT -= dt;
    }

    if (input.lmbReleased) {
        aim.holdBlockedT = 0.0f;
        aim.blockingAlly = -1;
    }

    if (aim.lock.active) {
        if (aim.lastLockEnemy != aim.lock.enemyId || aim.lastLockPart != aim.lock.part) {
            aim.holdBlockedT = 0.0f;
            aim.blockingAlly = -1;
            aim.lastBlockingAlly = -1;
        }
        aim.lastLockEnemy = aim.lock.enemyId;
        aim.lastLockPart = aim.lock.part;
    }

    if (aim.state == AimState::Idle) {
        return;
    }

    if (!input.lmbDown) {
        return;
    }

    if (rayInfo.blockedByAlly) {
        aim.blockingAlly = rayInfo.allyIndex;
    } else {
        aim.blockingAlly = -1;
    }

    if (aim.lastBlockingAlly != aim.blockingAlly) {
        aim.holdBlockedT = 0.0f;
        aim.lastBlockingAlly = aim.blockingAlly;
    }
}

void UpdateAimStatus(GameState& game, const WorldState& world, AimContext& aim) {
    aim.status = AimStatus::None;
    aim.statusHasBlock = false;
    aim.statusBlockWorld = sf::Vector2f();
    aim.statusOutOfRange = false;
    if (!aim.lock.active && !aim.hover.valid) {
        return;
    }

    int enemyIndex = aim.lock.active ? aim.lock.enemyId : aim.hover.enemyIndex;
    if (enemyIndex < 0 || enemyIndex >= static_cast<int>(game.enemies.size())) {
        return;
    }
    const Enemy& enemy = game.enemies[enemyIndex];
    if (enemy.life != LifeState::Alive) {
        return;
    }

    sf::Vector2f start = MuzzleWorld(game.player);
    sf::Vector2f end = aim.lock.active ? aim.lock.partCenterWorld : aim.hover.partCenterWorld;
    sf::Vector2f commanderFeet(game.player.transform.x, game.player.transform.yDepth);
    sf::Vector2f enemyFeet(enemy.transform.x, enemy.transform.yDepth);
    aim.statusWorld = end;

    FirstHit hit = RaycastFirstCircleHit(start, end, true, true, game.player, game.allies, game.enemies, -1, -1);
    bool intendedHit = hit.type == FirstHit::Type::Enemy && hit.index == enemyIndex;
    bool inRange = InShootRange(commanderFeet, enemyFeet, world);
    if (!inRange) {
        game.checklistAimOutOfRange = true;
    }
    if (hit.type != FirstHit::Type::None && !intendedHit) {
        aim.status = AimStatus::Blocked;
        aim.statusHasBlock = true;
        aim.statusBlockWorld = hit.point;
        aim.statusOutOfRange = !inRange;
        game.checklistAimBlocked = true;
        return;
    }

    if (!inRange) {
        aim.status = AimStatus::OutOfRange;
        return;
    }

    aim.status = AimStatus::Ready;
    game.checklistAimReady = true;
}

void HoldToEvadeAllies(GameState& game, const WorldState& world, const AimContext& aim, const InputState& input) {
    if (!input.lmbDown || !aim.lock.active || !aim.holdActive || !aim.aimRay.valid) {
        return;
    }

    const sf::Vector2f start = aim.aimRay.start;
    const sf::Vector2f end = aim.aimRay.end;

    for (Ally& ally : game.allies) {
        if (ally.life != LifeState::Alive) continue;
        float t = 1.0f;
        if (!SegmentHitsActorCircle(start, end, sf::Vector2f(ally.transform.x, ally.transform.yDepth), kAllyRadius, t)) {
            continue;
        }
        if (!ally.dodge.active && ally.dodge.cooldown <= 0.0f) {
            StartDodge(ally, start, end, world);
            ally.freezeAfterEvadeUntilMouseUp = true;
        }
    }
}

void CombatSystem(GameState& game, const WorldState& world, AimContext& aim, const InputState& input, const AimRayInfo& rayInfo, float dt, float depthTolerance) {
    (void)rayInfo;
    (void)depthTolerance;
    UpdateWeapon(game.player.weapon, dt);
    for (ShotFeedback& shot : game.shots) {
        shot.ttl -= dt;
    }
    game.shots.erase(
        std::remove_if(game.shots.begin(), game.shots.end(),
                       [&](const ShotFeedback& s) {
                           if (s.ttl <= 0.0f) return true;
                           if (s.ownerType == FirstHit::Type::None) return false;
                           return !IsAliveTarget(game, s.ownerType, s.ownerIndex);
                       }),
        game.shots.end());

    for (FloatingText& text : game.floatTexts) {
        text.ttl -= dt;
        if (text.followTarget) {
            text.offset.y -= 10.0f * dt;
        } else {
            text.pos.y -= 10.0f * dt;
        }
    }
    game.floatTexts.erase(
        std::remove_if(game.floatTexts.begin(), game.floatTexts.end(),
                       [](const FloatingText& t) { return t.ttl <= 0.0f; }),
        game.floatTexts.end());

    if (input.rPressed && !game.player.weapon.reloading && game.player.weapon.mag < 10 && game.player.weapon.reserve > 0) {
        game.player.weapon.reloading = true;
        game.player.weapon.reloadT = 1.2f;
    }

    if (aim.pendingShot) {
        aim.pendingShotT -= dt;
        if (aim.pendingShotT <= 0.0f) {
            int enemyId = aim.pendingEnemyId;
            if (enemyId >= 0 && enemyId < static_cast<int>(game.enemies.size()) &&
                game.enemies[enemyId].life == LifeState::Alive) {
                sf::Vector2f start = MuzzleWorld(game.player);
                sf::Vector2f end = EnemyPartCenter(game.enemies[enemyId], static_cast<Hitbox::Part>(aim.pendingPart));
                sf::Vector2f commander(game.player.transform.x, game.player.transform.yDepth);
                sf::Vector2f targetFeet(game.enemies[enemyId].transform.x, game.enemies[enemyId].transform.yDepth);
                if (InShootRange(commander, targetFeet, world)) {
                    int intendedDamage = 34;
                    if (aim.pendingPart == static_cast<int>(Hitbox::Head)) intendedDamage = 100;
                    if (aim.pendingPart == static_cast<int>(Hitbox::Legs)) intendedDamage = 20;
                    ShotDamageProfile profile{0, 20, 34, intendedDamage};
                    ResolveShotResult shot = ResolveShot(game, world, FirstHit::Type::Player, -1, start, end, commander,
                                                         FirstHit::Type::Enemy, enemyId, profile, true);
                    if (shot.result != ShotResult::HitNone) {
                        if (shot.hit.type == FirstHit::Type::Enemy) {
                            game.checklistHitEnemy = true;
                        } else if (shot.hit.type != FirstHit::Type::None) {
                            game.checklistHitBlocker = true;
                        }
                        if (shot.result == ShotResult::HitEnemy && shot.hit.index == enemyId &&
                            aim.pendingPart == static_cast<int>(Hitbox::Legs)) {
                            game.enemies[enemyId].slowT = 1.0f;
                            game.enemies[enemyId].slowed = true;
                        }
                        bool blocked = (shot.result == ShotResult::HitAlly);
                        game.shots.push_back(MakeShot(ShotFeedback::Kind::Muzzle, start, start, 0.06f, 0.06f, blocked, false, false,
                                                      FirstHit::Type::Player, -1));
                        game.shots.push_back(MakeShot(ShotFeedback::Kind::Tracer, start, shot.hit.point, 0.08f, 0.08f, blocked, false, false,
                                                      FirstHit::Type::Player, -1));
                        game.shots.push_back(MakeShot(ShotFeedback::Kind::Impact, shot.hit.point, shot.hit.point, 0.10f, 0.10f, blocked, false, false,
                                                      FirstHit::Type::Player, -1));
                        game.player.weapon.mag -= 1;
                        game.player.weapon.fireCd = game.player.weapon.rof;
                    }
                } else {
                    game.floatTexts.push_back({end, 0.25f, "MISS", sf::Color(220, 220, 220)});
                }
            }
            aim.pendingShot = false;
            aim.pendingShotT = 0.0f;
        }
    }

    if (game.player.evade.active) {
        if (input.lmbReleased) {
            aim.state = AimState::Idle;
            aim.lock.active = false;
        }
        return;
    }

    if (!input.lmbReleased) {
        return;
    }

    if (aim.state == AimState::Idle || !aim.lock.active) {
        return;
    }

    if (aim.lock.enemyId < 0 || aim.lock.enemyId >= static_cast<int>(game.enemies.size())) {
        aim.state = AimState::Idle;
        aim.lock.active = false;
        return;
    }

    Enemy& enemy = game.enemies[aim.lock.enemyId];
    if (enemy.life != LifeState::Alive) {
        aim.state = AimState::Idle;
        aim.lock.active = false;
        return;
    }

    if (game.player.weapon.fireCd > 0.0f || game.player.weapon.reloading || game.player.weapon.mag <= 0) {
        aim.state = AimState::Idle;
        aim.lock.active = false;
        return;
    }

    // Release-to-fire: resolve first-circle hit among all alive colliders.
    sf::Vector2f start = MuzzleWorld(game.player);
    sf::Vector2f end = aim.lock.partCenterWorld;
    sf::Vector2f commander(game.player.transform.x, game.player.transform.yDepth);
    sf::Vector2f targetFeet(enemy.transform.x, enemy.transform.yDepth);
    for (Ally& ally : game.allies) {
        if (ally.life != LifeState::Alive) continue;
        float t = 1.0f;
        if (SegmentHitsActorCircle(start, end, sf::Vector2f(ally.transform.x, ally.transform.yDepth), kAllyRadius, t)) {
            if (!ally.dodge.active && ally.dodge.cooldown <= 0.0f) {
                StartDodge(ally, start, end, world);
            }
        }
    }
    if (InShootRange(commander, targetFeet, world)) {
        FirstHit blocker = RaycastFirstCircleHit(start, end, true, true, game.player, game.allies, game.enemies, -1, -1);
        bool intendedHit = blocker.type == FirstHit::Type::Enemy && blocker.index == aim.lock.enemyId;
        if (blocker.type != FirstHit::Type::None && !intendedHit) {
            if (TryStartEvade(game, blocker.type, blocker.index, start, end, world)) {
                aim.pendingShot = true;
                aim.pendingShotT = kShotRecheckDelay;
                aim.pendingEnemyId = aim.lock.enemyId;
                aim.pendingPart = aim.lock.part;
                aim.pendingStart = start;
                aim.pendingEnd = end;
                aim.state = AimState::Idle;
                aim.holdBlockedT = 0.0f;
                aim.dodgeIssued = false;
                aim.blockingAlly = -1;
                aim.lock.active = false;
                return;
            }
        }

        int intendedDamage = 34;
        if (aim.lock.part == static_cast<int>(Hitbox::Head)) intendedDamage = 100;
        if (aim.lock.part == static_cast<int>(Hitbox::Legs)) intendedDamage = 20;
        ShotDamageProfile profile{0, 20, 34, intendedDamage};
        ResolveShotResult shot = ResolveShot(game, world, FirstHit::Type::Player, -1, start, end, commander,
                                             FirstHit::Type::Enemy, aim.lock.enemyId, profile, true);
        if (shot.result != ShotResult::HitNone && shot.hit.type == FirstHit::Type::Enemy &&
            shot.hit.index == aim.lock.enemyId && aim.lock.part == static_cast<int>(Hitbox::Legs)) {
            game.enemies[aim.lock.enemyId].slowT = 1.0f;
            game.enemies[aim.lock.enemyId].slowed = true;
        }
        if (shot.result != ShotResult::HitNone) {
            if (shot.hit.type == FirstHit::Type::Enemy) {
                game.checklistHitEnemy = true;
            } else if (shot.hit.type != FirstHit::Type::None) {
                game.checklistHitBlocker = true;
            }
        }

        if (shot.result != ShotResult::HitNone) {
            sf::Vector2f impact = shot.hit.point;
            bool blocked = (shot.result == ShotResult::HitAlly);
            game.shots.push_back(MakeShot(ShotFeedback::Kind::Muzzle, start, start, 0.06f, 0.06f, blocked, false, false,
                                          FirstHit::Type::Player, -1));
            game.shots.push_back(MakeShot(ShotFeedback::Kind::Tracer, start, impact, 0.08f, 0.08f, blocked, false, false,
                                          FirstHit::Type::Player, -1));
            game.shots.push_back(MakeShot(ShotFeedback::Kind::Impact, impact, impact, 0.10f, 0.10f, blocked, false, false,
                                          FirstHit::Type::Player, -1));
            game.player.weapon.mag -= 1;
            game.player.weapon.fireCd = game.player.weapon.rof;
        }
    } else {
        game.floatTexts.push_back({aim.lock.partCenterWorld, 0.25f, "MISS", sf::Color(220, 220, 220)});
    }

    aim.state = AimState::Idle;
    aim.holdBlockedT = 0.0f;
    aim.dodgeIssued = false;
    aim.blockingAlly = -1;
    aim.lock.active = false;
}

void AllySystem(GameState& game, const WorldState& world, const AimContext& aim, float dt) {
    bool allyFrozen = game.alliesFightEachOther;
    const Player& player = game.player;
    for (size_t i = 0; i < game.allies.size(); ++i) {
        Ally& ally = game.allies[i];
        const bool forceFollowOverride = game.forceFollowAllies;
        if (ally.life == LifeState::Dead) continue;

        if (ally.stats.hp <= 0 && ally.life == LifeState::Alive) {
            ally.life = LifeState::Downed;
            ally.downedBlockT = 0.0f;
            ally.fadeT = 1.2f;
        }

        if (ally.life == LifeState::Downed) {
            ally.downedBlockT -= dt;
            if (ally.downedBlockT <= 0.0f) {
                ally.life = LifeState::Dying;
                ally.fadeT = 1.0f;
            }
        }

        if (ally.life == LifeState::Dying) {
            ally.fadeT -= dt;
            if (ally.fadeT <= 0.0f) {
                ally.life = LifeState::Dead;
            }
            continue;
        }

        if (ally.dodge.cooldown > 0.0f) {
            ally.dodge.cooldown -= dt;
        }

        // No hold-to-fire dodge triggers.

        if (ally.dodge.active) {
            ally.dodge.t += dt;
            float u = Clamp(ally.dodge.t / ally.dodge.duration, 0.0f, 1.0f);
            float eased = EaseOutQuad(u);
            ally.transform.x = Lerp(ally.dodge.start.x, ally.dodge.end.x, eased);
            ally.transform.yDepth = Lerp(ally.dodge.start.y, ally.dodge.end.y, eased);
            if (u >= 1.0f) {
                ally.dodge.active = false;
                ally.dodge.cooldown = kDodgeCooldown;
            }
            continue;
        }

        if (allyFrozen) {
            continue;
        }

        if (ally.freezeAfterEvadeUntilMouseUp) {
            continue;
        }

        if (ally.frozen) {
            continue;
        }

        float targetX = ally.transform.x;
        float targetY = ally.transform.yDepth;

        sf::Vector2f playerPos(player.transform.x, player.transform.yDepth);
        sf::Vector2f allyPos(ally.transform.x, ally.transform.yDepth);
        const float settleDist = 18.0f;

        if (ally.holdLockT > 0.0f) {
            ally.holdLockT -= dt;
        }

        if (ally.mode != Ally::Mode::Attack && !InEllipseRange(playerPos, allyPos, kCommandRadius, world)) {
            ally.outsideCommandT += dt;
        } else {
            ally.outsideCommandT = 0.0f;
        }
        if (forceFollowOverride) {
            ally.mode = Ally::Mode::Follow;
            ally.currentTargetEnemy = -1;
            ally.reacquireT = 0.0f;
            ally.attackLoseT = 0.0f;
            ally.outsideCommandT = 0.0f;
        }
        bool forcedFollow = forceFollowOverride || (ally.outsideCommandT >= kFollowDelay && ally.mode != Ally::Mode::Attack);

        int nearestEnemy = -1;
        if (!forceFollowOverride) {
            float bestDistSq = 1e9f;
            for (size_t e = 0; e < game.enemies.size(); ++e) {
                const Enemy& enemy = game.enemies[e];
                if (enemy.life != LifeState::Alive) continue;
                sf::Vector2f enemyPos(enemy.transform.x, enemy.transform.yDepth);
                if (!InShootRange(playerPos, enemyPos, world) && !InShootRange(allyPos, enemyPos, world)) {
                    continue;
                }
                float dx = enemy.transform.x - ally.transform.x;
                float dy = enemy.transform.yDepth - ally.transform.yDepth;
                float distSq = dx * dx + dy * dy;
                if (distSq < bestDistSq) {
                    bestDistSq = distSq;
                    nearestEnemy = static_cast<int>(e);
                }
            }
            if (ally.currentTargetEnemy >= 0 && ally.currentTargetEnemy < static_cast<int>(game.enemies.size()) &&
                game.enemies[ally.currentTargetEnemy].life == LifeState::Alive) {
                nearestEnemy = ally.currentTargetEnemy;
            }

            if (ally.mode == Ally::Mode::Attack) {
                if (ally.currentTargetEnemy < 0 || ally.currentTargetEnemy >= static_cast<int>(game.enemies.size()) ||
                    game.enemies[ally.currentTargetEnemy].life != LifeState::Alive) {
                    ally.mode = Ally::Mode::Hold;
                    ally.currentTargetEnemy = -1;
                    ally.attackLoseT = 0.0f;
                } else {
                    sf::Vector2f enemyPos(game.enemies[ally.currentTargetEnemy].transform.x,
                                          game.enemies[ally.currentTargetEnemy].transform.yDepth);
                    if (!InShootRange(allyPos, enemyPos, world)) {
                        ally.attackLoseT += dt;
                        if (ally.attackLoseT >= kAttackLoseDelay) {
                            ally.mode = Ally::Mode::Seek;
                            ally.attackLoseT = 0.0f;
                        }
                    } else {
                        ally.attackLoseT = 0.0f;
                    }
                }
            } else if (nearestEnemy >= 0) {
                sf::Vector2f enemyPos(game.enemies[nearestEnemy].transform.x, game.enemies[nearestEnemy].transform.yDepth);
                if (InShootRange(allyPos, enemyPos, world)) {
                    ally.mode = Ally::Mode::Attack;
                    ally.currentTargetEnemy = nearestEnemy;
                    ally.attackLoseT = 0.0f;
                } else {
                    ally.mode = Ally::Mode::Seek;
                    ally.currentTargetEnemy = nearestEnemy;
                }
            } else if (ally.mode == Ally::Mode::Seek) {
                ally.mode = Ally::Mode::Hold;
                ally.currentTargetEnemy = -1;
                ally.attackLoseT = 0.0f;
            }
        }

        if (ally.mode == Ally::Mode::Hold && ally.outsideCommandT >= kFollowDelay) {
            ally.mode = Ally::Mode::Follow;
        }

        bool usingHold = (ally.mode == Ally::Mode::Hold);
        if (forcedFollow && ally.mode != Ally::Mode::Attack) {
            targetX = player.transform.x + ally.followOffsetX;
            targetY = player.transform.yDepth;
            float distToTarget = std::hypot(targetX - ally.transform.x, targetY - ally.transform.yDepth);
            if (distToTarget < settleDist) {
                if (ally.holdLockT <= 0.0f) {
                    ally.holdLockT = 1.0f;
                    ally.holdAnchor = sf::Vector2f(ally.transform.x, ally.transform.yDepth);
                }
                ally.mode = Ally::Mode::Hold;
                usingHold = true;
            }
        } else if (ally.mode == Ally::Mode::Follow) {
            targetX = player.transform.x + ally.followOffsetX;
            targetY = player.transform.yDepth;
            float distToTarget = std::hypot(targetX - ally.transform.x, targetY - ally.transform.yDepth);
            if (distToTarget < settleDist) {
                if (ally.holdLockT <= 0.0f) {
                    ally.holdLockT = 1.0f;
                    ally.holdAnchor = sf::Vector2f(ally.transform.x, ally.transform.yDepth);
                }
                ally.mode = Ally::Mode::Hold;
                usingHold = true;
            }
        } else if ((ally.mode == Ally::Mode::Seek || ally.mode == Ally::Mode::Attack) && nearestEnemy >= 0) {
            sf::Vector2f enemyPos(game.enemies[nearestEnemy].transform.x, game.enemies[nearestEnemy].transform.yDepth);
            sf::Vector2f toEnemy(enemyPos.x - ally.transform.x, enemyPos.y - ally.transform.yDepth);
            float dist = Len(toEnemy);
            sf::Vector2f dir = dist > 0.001f ? sf::Vector2f(toEnemy.x / dist, toEnemy.y / dist) : sf::Vector2f(1.0f, 0.0f);
            const float minRange = 120.0f;
            const float maxRange = 200.0f;
            if (dist < minRange) {
                targetX = ally.transform.x - dir.x * (minRange - dist);
                targetY = ally.transform.yDepth - dir.y * (minRange - dist);
            } else if (dist > maxRange) {
                targetX = ally.transform.x + dir.x * (dist - maxRange);
                targetY = ally.transform.yDepth + dir.y * (dist - maxRange);
            } else {
                targetX = ally.transform.x;
                targetY = ally.transform.yDepth;
            }
        }

        if (usingHold && ally.holdLockT <= 0.0f) {
            if (ally.wanderTimer <= 0.0f) {
                std::uniform_real_distribution<float> jitterT(1.5f, 2.8f);
                static std::mt19937 localRng(1234);
                ally.holdAnchor = sf::Vector2f(ally.transform.x, ally.transform.yDepth);
                float radius = 30.0f;
                std::uniform_real_distribution<float> jitterR(0.0f, radius);
                std::uniform_real_distribution<float> jitterA(0.0f, 6.28318f);
                float r = jitterR(localRng);
                float a = jitterA(localRng);
                float dx = r * std::cos(a);
                float dy = r * std::sin(a);
                ally.wanderTarget = sf::Vector2f(ally.holdAnchor.x + dx, ally.holdAnchor.y + dy);
                ally.wanderTimer = jitterT(localRng);
            } else {
                ally.wanderTimer -= dt;
            }
            targetX = ally.wanderTarget.x;
            targetY = ally.wanderTarget.y;
        }

        sf::Vector2f delta(targetX - ally.transform.x, targetY - ally.transform.yDepth);
        float dist = Len(delta);
        float speed = kAllySpeed;
        if (usingHold && ally.holdLockT > 0.0f) {
            speed = 0.0f;
        } else if (usingHold) {
            speed = 25.0f;
        }

        if (speed > 0.0f && dist > 0.001f) {
            sf::Vector2f dir(delta.x / dist, delta.y / dist);
            ally.transform.x += dir.x * speed * dt;
            ally.transform.yDepth += dir.y * speed * dt;
        }
        ally.transform.x = Clamp(ally.transform.x, 0.0f, world.alleyWidth);
        ally.transform.yDepth = Clamp(ally.transform.yDepth, world.yMin, world.yMax);
    }
}

void AllyCombatSystem(GameState& game, const WorldState& world, float dt) {
    for (size_t i = 0; i < game.allies.size(); ++i) {
        Ally& ally = game.allies[i];
        const bool forceFollowOverride = game.forceFollowAllies;
        if (ally.life != LifeState::Alive || ally.dodge.active || ally.frozen) {
            if (ally.life != LifeState::Alive) {
                ally.aimLineT = 0.0f;
            }
            continue;
        }

        if (ally.aimLineT > 0.0f) {
            ally.aimLineT -= dt;
        }

        if (ally.pendingShotT > 0.0f) {
            ally.pendingShotT -= dt;
            if (ally.pendingShotT <= 0.0f && ally.pendingTargetType != FirstHit::Type::None) {
                sf::Vector2f start(ally.transform.x + 15.0f, ally.transform.yDepth - 8.0f);
                sf::Vector2f allyPos(ally.transform.x, ally.transform.yDepth);
                sf::Vector2f end = ally.pendingEnd;
                sf::Vector2f targetFeet = GetFeetPosition(game, ally.pendingTargetType, ally.pendingTargetIndex);

                if (ally.pendingTargetType == FirstHit::Type::Enemy &&
                    ally.pendingTargetIndex >= 0 && ally.pendingTargetIndex < static_cast<int>(game.enemies.size()) &&
                    game.enemies[ally.pendingTargetIndex].life == LifeState::Alive) {
                    end = EnemyPartCenter(game.enemies[ally.pendingTargetIndex], Hitbox::Body);
                } else if (ally.pendingTargetType == FirstHit::Type::Ally &&
                           ally.pendingTargetIndex >= 0 && ally.pendingTargetIndex < static_cast<int>(game.allies.size()) &&
                           game.allies[ally.pendingTargetIndex].life == LifeState::Alive) {
                    end = sf::Vector2f(game.allies[ally.pendingTargetIndex].transform.x,
                                       game.allies[ally.pendingTargetIndex].transform.yDepth);
                } else if (ally.pendingTargetType == FirstHit::Type::Player) {
                    end = sf::Vector2f(game.player.transform.x, game.player.transform.yDepth);
                } else {
                    ally.pendingTargetType = FirstHit::Type::None;
                    continue;
                }

                if (InShootRange(allyPos, targetFeet, world)) {
                    ShotDamageProfile profile{10, 10, 34, 34};
                    ResolveShotResult shot = ResolveShot(game, world, FirstHit::Type::Ally, static_cast<int>(i), start, end, allyPos,
                                                         ally.pendingTargetType, ally.pendingTargetIndex, profile, true);
                    if (shot.result != ShotResult::HitNone) {
                        bool blocked = (shot.result == ShotResult::HitAlly || shot.result == ShotResult::HitCommander);
                        game.shots.push_back(MakeShot(ShotFeedback::Kind::Muzzle, start, start, 0.05f, 0.05f, blocked, false, true,
                                                      FirstHit::Type::Ally, static_cast<int>(i)));
                        game.shots.push_back(MakeShot(ShotFeedback::Kind::Tracer, start, shot.hit.point, 0.07f, 0.07f, blocked, false, true,
                                                      FirstHit::Type::Ally, static_cast<int>(i)));
                        game.shots.push_back(MakeShot(ShotFeedback::Kind::Impact, shot.hit.point, shot.hit.point, 0.10f, 0.10f, blocked, false, true,
                                                      FirstHit::Type::Ally, static_cast<int>(i)));
                        ally.shootCd = kAllyFireCooldown;
                    }
                }
            }
            continue;
        }

        if (forceFollowOverride ||
            !game.alliesShootingEnabled || (!game.alliesFightEachOther && ally.mode != Ally::Mode::Attack)) {
            if (ally.shootCd > 0.0f) {
                ally.shootCd -= dt;
            }
            continue;
        }

        if (ally.reacquireT > 0.0f) {
            ally.reacquireT -= dt;
        }

        if (ally.currentTargetEnemy >= 0) {
            if (ally.currentTargetEnemy >= static_cast<int>(game.enemies.size()) ||
                game.enemies[ally.currentTargetEnemy].life != LifeState::Alive) {
                ally.currentTargetEnemy = -1;
            }
        }

        TargetInfo allyTarget;
        if (game.alliesFightEachOther) {
            allyTarget = FindNearestAllyTarget(game, world, ally, static_cast<int>(i));
        } else {
            if (ally.currentTargetEnemy < 0 || ally.reacquireT <= 0.0f) {
                int targetIndex = -1;
                float bestDistSq = 1e9f;
                sf::Vector2f allyCenter(ally.transform.x, ally.transform.yDepth);
                sf::Vector2f commander(game.player.transform.x, game.player.transform.yDepth);
                for (size_t e = 0; e < game.enemies.size(); ++e) {
                    const Enemy& enemy = game.enemies[e];
                    if (enemy.life != LifeState::Alive) continue;
                    sf::Vector2f target(enemy.transform.x, enemy.transform.yDepth);
                    if (!InShootRange(commander, target, world) && !InShootRange(allyCenter, target, world)) {
                        continue;
                    }
                    float dx = target.x - allyCenter.x;
                    float dy = target.y - allyCenter.y;
                    float distSq = dx * dx + dy * dy;
                    if (distSq < bestDistSq) {
                        bestDistSq = distSq;
                        targetIndex = static_cast<int>(e);
                    }
                }
                ally.currentTargetEnemy = targetIndex;
                ally.reacquireT = kAllyReacquireInterval;
            }

            if (ally.currentTargetEnemy < 0) {
                continue;
            }
            allyTarget.type = FirstHit::Type::Enemy;
            allyTarget.index = ally.currentTargetEnemy;
            allyTarget.point = EnemyPartCenter(game.enemies[ally.currentTargetEnemy], Hitbox::Body);
        }

        if (allyTarget.type == FirstHit::Type::None) {
            continue;
        }

        if (ally.shootCd > 0.0f) {
            ally.shootCd -= dt;
            if (ally.shootCd > 0.0f) {
                continue;
            }
        }

        sf::Vector2f end = allyTarget.point;
        sf::Vector2f start(ally.transform.x + 15.0f, ally.transform.yDepth - 8.0f);
        sf::Vector2f allyPos(ally.transform.x, ally.transform.yDepth);

        ally.aimLineT = kAimLineTtl;
        ally.aimLineStart = start;
        ally.aimLineEnd = end;
        ally.aimLinePart = Hitbox::Body;
        ally.aimLineInRange =
            InShootRange(allyPos, GetFeetPosition(game, allyTarget.type, allyTarget.index), world);

        if (!ally.aimLineInRange) {
            continue;
        }

        FirstHit blocker = RaycastFirstCircleHit(start, end, true, false, game.player, game.allies, game.enemies,
                                                 static_cast<int>(i), allyTarget.type == FirstHit::Type::Enemy ? allyTarget.index : -1);
        bool intendedHit = blocker.type == allyTarget.type && blocker.index == allyTarget.index;
        if (blocker.type != FirstHit::Type::None && !intendedHit) {
            if (TryStartEvade(game, blocker.type, blocker.index, start, end, world)) {
                ally.pendingShotT = kShotRecheckDelay;
                ally.pendingTargetIndex = allyTarget.index;
                ally.pendingTargetType = allyTarget.type;
                ally.pendingStart = start;
                ally.pendingEnd = end;
                continue;
            }
        }

        ShotDamageProfile profile{10, 10, 34, 34};
        ResolveShotResult shot = ResolveShot(game, world, FirstHit::Type::Ally, static_cast<int>(i), start, end, allyPos,
                                             allyTarget.type, allyTarget.index, profile, true);
        if (shot.result != ShotResult::HitNone) {
            bool blocked = (shot.result == ShotResult::HitAlly || shot.result == ShotResult::HitCommander);
            game.shots.push_back(MakeShot(ShotFeedback::Kind::Muzzle, start, start, 0.05f, 0.05f, blocked, false, true,
                                          FirstHit::Type::Ally, static_cast<int>(i)));
            game.shots.push_back(MakeShot(ShotFeedback::Kind::Tracer, start, shot.hit.point, 0.07f, 0.07f, blocked, false, true,
                                          FirstHit::Type::Ally, static_cast<int>(i)));
            game.shots.push_back(MakeShot(ShotFeedback::Kind::Impact, shot.hit.point, shot.hit.point, 0.10f, 0.10f, blocked, false, true,
                                          FirstHit::Type::Ally, static_cast<int>(i)));
            ally.shootCd = kAllyFireCooldown;
        }
    }
}

void EnemySystem(GameState& game, const WorldState& world, float dt, float depthTolerance, std::mt19937& rng) {
    (void)depthTolerance;
    std::uniform_real_distribution<float> depthDist(world.yMin, world.yMax);
    std::uniform_real_distribution<float> depthNudge(-40.0f, 40.0f);
    bool enemyFrozen = game.enemiesFightEachOther;
    for (size_t ei = 0; ei < game.enemies.size(); ++ei) {
        Enemy& enemy = game.enemies[ei];
        if (enemy.dodge.cooldown > 0.0f) {
            enemy.dodge.cooldown -= dt;
        }
        if (enemy.dodge.active) {
            enemy.dodge.t += dt;
            float u = Clamp(enemy.dodge.t / enemy.dodge.duration, 0.0f, 1.0f);
            float eased = EaseOutQuad(u);
            enemy.transform.x = Lerp(enemy.dodge.start.x, enemy.dodge.end.x, eased);
            enemy.transform.yDepth = Lerp(enemy.dodge.start.y, enemy.dodge.end.y, eased);
            if (u >= 1.0f) {
                enemy.dodge.active = false;
                enemy.dodge.cooldown = kDodgeCooldown;
            }
        }

        if (enemy.life == LifeState::Dying) {
            enemy.fadeT -= dt;
            if (enemy.fadeT <= 0.0f) {
                enemy.life = LifeState::Dead;
            }
        }
        if (enemy.life != LifeState::Alive) continue;
        if (enemy.dodge.active) continue;
        if (game.enemiesFrozen) continue;

        UpdateWeapon(enemy.weapon, dt);
        if (enemy.slowT > 0.0f) {
            enemy.slowT -= dt;
            if (enemy.slowT <= 0.0f) {
                enemy.slowed = false;
            }
        }

        if (enemyFrozen) {
            continue;
        }

        if (enemy.depthTimer <= 0.0f) {
            enemy.depthTarget = Clamp(enemy.transform.yDepth + depthNudge(rng), world.yMin, world.yMax);
            enemy.depthTimer = 1.5f + depthDist(rng) * 0.01f;
        } else {
            enemy.depthTimer -= dt;
        }

        float distX = enemy.transform.x - game.player.transform.x;
        if (std::abs(distX) < 350.0f) {
            enemy.transform.x += (distX >= 0.0f ? 1.0f : -1.0f) * kEnemySpeed * dt;
        } else if (std::abs(distX) > 450.0f) {
            enemy.transform.x -= (distX >= 0.0f ? 1.0f : -1.0f) * kEnemySpeed * dt;
        }

        float speedMult = enemy.slowed ? 0.7f : 1.0f;
        float dy = enemy.depthTarget - enemy.transform.yDepth;
        enemy.transform.yDepth += Clamp(dy, -1.0f, 1.0f) * kDepthSpeed * speedMult * dt;

        sf::Vector2f avoid(0.0f, 0.0f);
        for (const Enemy& other : game.enemies) {
            if (&other == &enemy || other.life != LifeState::Alive) continue;
            TargetInfo target = FindNearestEnemyTarget(game, world, other, game.enemiesFightEachOther);
            if (target.type == FirstHit::Type::None) continue;
            sf::Vector2f start(other.transform.x - 20.0f, other.transform.yDepth - 10.0f);
            sf::Vector2f end = target.point;
            float t = 0.0f;
            float distSq = DistSqPointToSegment(sf::Vector2f(enemy.transform.x, enemy.transform.yDepth), start, end, t);
            if (distSq <= kEnemyLineAvoidRadius * kEnemyLineAvoidRadius) {
                sf::Vector2f dir = Norm(end - start);
                sf::Vector2f perp = Norm(Perp(dir));
                sf::Vector2f toSelf(enemy.transform.x - start.x, enemy.transform.yDepth - start.y);
                float side = Dot(perp, toSelf);
                float dist = std::sqrt(std::max(distSq, 0.0f));
                float push = (kEnemyLineAvoidRadius - dist) / kEnemyLineAvoidRadius;
                avoid += (side >= 0.0f ? perp : -perp) * (push * kEnemyLineAvoidStrength);
            }
        }
        enemy.transform.x += avoid.x * dt;
        enemy.transform.yDepth += avoid.y * dt;
        enemy.transform.x = Clamp(enemy.transform.x, 0.0f, world.alleyWidth);
        enemy.transform.yDepth = Clamp(enemy.transform.yDepth, world.yMin, world.yMax);

    }

    game.enemies.erase(
        std::remove_if(game.enemies.begin(), game.enemies.end(),
                       [](const Enemy& e) { return e.life == LifeState::Dead; }),
        game.enemies.end());

}

void EnemyCombatSystem(GameState& game, const WorldState& world, float dt) {
    for (size_t ei = 0; ei < game.enemies.size(); ++ei) {
        Enemy& enemy = game.enemies[ei];
        if (enemy.life != LifeState::Alive || enemy.dodge.active || game.enemiesFrozen) {
            if (enemy.life != LifeState::Alive) {
                enemy.aimLineT = 0.0f;
            }
            continue;
        }
        if (enemy.aimLineT > 0.0f) {
            enemy.aimLineT -= dt;
        }

        if (enemy.pendingShotT > 0.0f) {
            enemy.pendingShotT -= dt;
            if (enemy.pendingShotT <= 0.0f && enemy.pendingTargetType != FirstHit::Type::None) {
                sf::Vector2f start(enemy.transform.x - 20.0f, enemy.transform.yDepth - 10.0f);
                sf::Vector2f enemyPos(enemy.transform.x, enemy.transform.yDepth);
                sf::Vector2f end = enemy.pendingEnd;
                sf::Vector2f targetFeet = GetFeetPosition(game, enemy.pendingTargetType, enemy.pendingTargetIndex);
                if (enemy.pendingTargetType == FirstHit::Type::Enemy &&
                    enemy.pendingTargetIndex >= 0 && enemy.pendingTargetIndex < static_cast<int>(game.enemies.size()) &&
                    game.enemies[enemy.pendingTargetIndex].life == LifeState::Alive) {
                    end = EnemyPartCenter(game.enemies[enemy.pendingTargetIndex], Hitbox::Body);
                } else if (enemy.pendingTargetType == FirstHit::Type::Ally &&
                           enemy.pendingTargetIndex >= 0 && enemy.pendingTargetIndex < static_cast<int>(game.allies.size()) &&
                           game.allies[enemy.pendingTargetIndex].life == LifeState::Alive) {
                    end = sf::Vector2f(game.allies[enemy.pendingTargetIndex].transform.x,
                                       game.allies[enemy.pendingTargetIndex].transform.yDepth);
                } else if (enemy.pendingTargetType == FirstHit::Type::Player) {
                    end = sf::Vector2f(game.player.transform.x, game.player.transform.yDepth);
                } else {
                    enemy.pendingTargetType = FirstHit::Type::None;
                    continue;
                }

                if (InShootRange(enemyPos, targetFeet, world)) {
                    ShotDamageProfile profile{10, 10, 10, 10};
                    ResolveShotResult shot = ResolveShot(game, world, FirstHit::Type::Enemy, static_cast<int>(ei), start, end, enemyPos,
                                                         enemy.pendingTargetType, enemy.pendingTargetIndex, profile, true);
                    if (shot.result != ShotResult::HitNone) {
                        game.checklistEnemyShot = true;
                        if (shot.result == ShotResult::HitEnemy && shot.hit.index >= 0 &&
                            shot.hit.index < static_cast<int>(game.enemies.size())) {
                            game.floatTexts.push_back(
                                {sf::Vector2f(), 0.25f, "-10", sf::Color(240, 120, 120), true,
                                 FirstHit::Type::Enemy, shot.hit.index, sf::Vector2f(0.0f, -20.0f)});
                        }
                        game.shots.push_back(MakeShot(ShotFeedback::Kind::Tracer, start, shot.hit.point, 0.08f, 0.08f, false, true, false,
                                                      FirstHit::Type::Enemy, static_cast<int>(ei)));
                        game.shots.push_back(MakeShot(ShotFeedback::Kind::Impact, shot.hit.point, shot.hit.point, 0.10f, 0.10f, false, true, false,
                                                      FirstHit::Type::Enemy, static_cast<int>(ei)));
                        enemy.weapon.fireCd = enemy.weapon.rof;
                    }
                }
            }
            continue;
        }

        if (!game.enemiesCanShoot || enemy.weapon.fireCd > 0.0f || enemy.weapon.reloading) continue;

        TargetInfo target = FindNearestEnemyTarget(game, world, enemy, game.enemiesFightEachOther);
        if (target.type == FirstHit::Type::None) continue;

        sf::Vector2f start(enemy.transform.x - 20.0f, enemy.transform.yDepth - 10.0f);
        sf::Vector2f enemyPos(enemy.transform.x, enemy.transform.yDepth);
        sf::Vector2f end = target.point;
        sf::Vector2f targetFeet = GetFeetPosition(game, target.type, target.index);

        enemy.aimLineT = kAimLineTtl;
        enemy.aimLineStart = start;
        enemy.aimLineEnd = end;
        enemy.aimLinePart = Hitbox::Body;
        enemy.aimLineInRange = InShootRange(enemyPos, targetFeet, world);

        if (!enemy.aimLineInRange) {
            continue;
        }

        FirstHit blocker = RaycastFirstCircleHit(start, end, true, false, game.player, game.allies, game.enemies,
                                                 -1, static_cast<int>(ei));
        bool intendedHit = blocker.type == target.type && blocker.index == target.index;
        if (blocker.type != FirstHit::Type::None && !intendedHit) {
            if (TryStartEvade(game, blocker.type, blocker.index, start, end, world)) {
                enemy.pendingShotT = kShotRecheckDelay;
                enemy.pendingTargetType = target.type;
                enemy.pendingTargetIndex = target.index;
                enemy.pendingStart = start;
                enemy.pendingEnd = end;
                continue;
            }
        }

        ShotDamageProfile profile{10, 10, 10, 10};
        ResolveShotResult shot = ResolveShot(game, world, FirstHit::Type::Enemy, static_cast<int>(ei), start, end, enemyPos,
                                             target.type, target.index, profile, true);
        if (shot.result != ShotResult::HitNone) {
            game.checklistEnemyShot = true;
            if (shot.result == ShotResult::HitEnemy && shot.hit.index >= 0 &&
                shot.hit.index < static_cast<int>(game.enemies.size())) {
                game.floatTexts.push_back(
                    {sf::Vector2f(), 0.25f, "-10", sf::Color(240, 120, 120), true,
                     FirstHit::Type::Enemy, shot.hit.index, sf::Vector2f(0.0f, -20.0f)});
            }
            game.shots.push_back(MakeShot(ShotFeedback::Kind::Tracer, start, shot.hit.point, 0.08f, 0.08f, false, true, false,
                                          FirstHit::Type::Enemy, static_cast<int>(ei)));
            game.shots.push_back(MakeShot(ShotFeedback::Kind::Impact, shot.hit.point, shot.hit.point, 0.10f, 0.10f, false, true, false,
                                          FirstHit::Type::Enemy, static_cast<int>(ei)));
            enemy.weapon.fireCd = enemy.weapon.rof;
        }
    }
}

void RenderSystem(sf::RenderWindow& window, const GameState& game, const WorldState& world, const AimContext& aim, const Camera& camera, const RenderAssets& assets) {
    window.clear(sf::Color(20, 20, 24));

    sf::RectangleShape ground(sf::Vector2f(world.windowW, world.yMax - world.yMin));
    ground.setPosition(0.0f, world.yMin);
    ground.setFillColor(sf::Color(34, 34, 40));
    window.draw(ground);

    auto toScreen = [&](const sf::Vector2f& worldPos) {
        return sf::Vector2f(worldPos.x - camera.x, RenderY(worldPos.y, world));
    };
    const bool showDebug = true;
    auto clampLineEndEllipse = [&](const sf::Vector2f& center, const sf::Vector2f& end) {
        sf::Vector2f delta = end - center;
        float dist = Len(delta);
        if (dist <= 0.001f) {
            return end;
        }
        RangeEllipse ellipse = GetShootRangeEllipseWorld(center);
        float nx = delta.x / ellipse.rx;
        float ny = delta.y / ellipse.ry;
        float denom = std::sqrt(nx * nx + ny * ny);
        float t = denom > 0.0001f ? (1.0f / denom) : 1.0f;
        float clampedT = std::min(1.0f, t);
        return center + delta * clampedT;
    };
    auto worldEllipseToScreen = [&](const sf::Vector2f& center, float rxWorld, float ryWorld) {
        float rx = rxWorld;
        float ry = std::abs(RenderY(center.y + ryWorld, world) - RenderY(center.y, world));
        return std::pair<float, float>{rx, ry};
    };
    float playerScale = DepthScale(game.player.transform.yDepth, world);
    float commandScale = DepthScale(game.player.transform.yDepth, world);
    float commandRadius = kCommandRadius * commandScale;
    sf::Vector2f playerScreen(game.player.transform.x - camera.x, RenderY(game.player.transform.yDepth, world));
    sf::CircleShape commandCircle(commandRadius);
    commandCircle.setFillColor(sf::Color::Transparent);
    commandCircle.setOutlineColor(sf::Color(80, 140, 200, 120));
    commandCircle.setOutlineThickness(1.0f);
    commandCircle.setOrigin(commandRadius, commandRadius);
    commandCircle.setScale(1.0f, kEllipseSquash);
    commandCircle.setPosition(playerScreen);
    window.draw(commandCircle);

    RangeEllipse playerRange = GetShootRangeEllipseWorld(
        sf::Vector2f(game.player.transform.x, game.player.transform.yDepth));
    auto radii = worldEllipseToScreen(playerRange.center, playerRange.rx, playerRange.ry);
    float rangeRadius = radii.first;
    sf::CircleShape rangeCircle(rangeRadius);
    rangeCircle.setFillColor(sf::Color::Transparent);
    rangeCircle.setOutlineColor(sf::Color(120, 200, 140, 120));
    rangeCircle.setOutlineThickness(1.0f);
    rangeCircle.setOrigin(rangeRadius, rangeRadius);
    rangeCircle.setScale(1.0f, radii.second / rangeRadius);
    rangeCircle.setPosition(playerScreen);
    window.draw(rangeCircle);

    for (const Enemy& enemy : game.enemies) {
        if (enemy.life != LifeState::Alive) continue;
        RangeEllipse enemyRange =
            GetShootRangeEllipseWorld(sf::Vector2f(enemy.transform.x, enemy.transform.yDepth));
        auto enemyRadii = worldEllipseToScreen(enemyRange.center, enemyRange.rx, enemyRange.ry);
        float enemyRadius = enemyRadii.first;
        sf::CircleShape rangeCircle(enemyRadius);
        rangeCircle.setFillColor(sf::Color::Transparent);
        rangeCircle.setOutlineColor(sf::Color(200, 120, 80, 100));
        rangeCircle.setOutlineThickness(1.0f);
        rangeCircle.setOrigin(enemyRadius, enemyRadius);
        rangeCircle.setScale(1.0f, enemyRadii.second / enemyRadius);
        float enemyFootY = RenderY(enemy.transform.yDepth, world);
        rangeCircle.setPosition(sf::Vector2f(enemy.transform.x - camera.x, enemyFootY));
        window.draw(rangeCircle);
    }

    // Debug calibration: a target at exactly kBaseShootRangeWorld should sit on the rendered boundary.
    sf::Vector2f testPoint(game.player.transform.x + kBaseShootRangeWorld, game.player.transform.yDepth);
    float testDist = Len(testPoint - sf::Vector2f(game.player.transform.x, game.player.transform.yDepth));
    bool onBoundary = std::abs(testDist - kBaseShootRangeWorld) < 0.01f;
    (void)onBoundary;

    struct RenderItem {
        float yDepth;
        std::function<void()> draw;
    };
    std::vector<RenderItem> items;

    auto addActor = [&](const Transform& t, const sf::Color& color, float scale, bool outline = false, float alpha = 1.0f) {
        sf::RectangleShape rect(sf::Vector2f(kActorWidth * scale, kActorHeight * scale));
        rect.setOrigin(rect.getSize() * 0.5f);
        rect.setPosition(t.x - camera.x, RenderY(t.yDepth, world));
        rect.setFillColor(FadeColor(color, alpha));
        if (outline) {
            rect.setOutlineColor(sf::Color::White);
            rect.setOutlineThickness(1.0f);
        }
        items.push_back({t.yDepth, [rect, &window]() mutable { window.draw(rect); }});
    };

    for (const Enemy& enemy : game.enemies) {
        float scale = DepthScale(enemy.transform.yDepth, world);
        float alpha = enemy.life == LifeState::Dying ? enemy.fadeT / 0.6f : 1.0f;
        addActor(enemy.transform, sf::Color(200, 80, 80), scale, true, alpha);

        if (enemy.life == LifeState::Alive) {
            sf::RectangleShape barBack(sf::Vector2f(50.0f, 6.0f));
            barBack.setFillColor(sf::Color(20, 20, 20, 200));
            barBack.setPosition(enemy.transform.x - camera.x - 25.0f, RenderY(enemy.transform.yDepth, world) - 55.0f * scale);
            float hpRatio = enemy.stats.maxHp > 0 ? static_cast<float>(enemy.stats.hp) / enemy.stats.maxHp : 0.0f;
            sf::RectangleShape bar(sf::Vector2f(50.0f * Clamp(hpRatio, 0.0f, 1.0f), 6.0f));
            bar.setFillColor(sf::Color(200, 30, 30, 220));
            bar.setPosition(barBack.getPosition());
            items.push_back({enemy.transform.yDepth - 1.0f, [barBack, bar, &window]() mutable {
                                window.draw(barBack);
                                window.draw(bar);
                            }});
        }
    }

    for (const Ally& ally : game.allies) {
        if (ally.life == LifeState::Dead) continue;
        float scale = DepthScale(ally.transform.yDepth, world);
        sf::Color color = ally.life == LifeState::Downed ? sf::Color(100, 100, 100) : sf::Color(80, 150, 220);
        float alpha = ally.life == LifeState::Dying ? Clamp(ally.fadeT / 1.0f, 0.0f, 1.0f) : 1.0f;
        addActor(ally.transform, color, scale, true, alpha);

        if (ally.life == LifeState::Alive) {
            float barWidth = 42.0f;
            float barHeight = 6.0f;
            float barX = ally.transform.x - camera.x - barWidth * 0.5f;
            float barY = RenderY(ally.transform.yDepth, world) - (kActorHeight * scale) - 8.0f;
            sf::RectangleShape barBack(sf::Vector2f(barWidth, barHeight));
            barBack.setFillColor(sf::Color(20, 20, 20, 200));
            barBack.setPosition(barX, barY);
            float hpRatio = ally.stats.maxHp > 0 ? static_cast<float>(ally.stats.hp) / ally.stats.maxHp : 0.0f;
            sf::RectangleShape bar(sf::Vector2f(barWidth * Clamp(hpRatio, 0.0f, 1.0f), barHeight));
            bar.setFillColor(sf::Color(80, 180, 240, 220));
            bar.setPosition(barX, barY);

            std::string label;
            if (assets.fontLoaded) {
                if (&ally == &game.allies.front()) label = "A";
                if (game.allies.size() > 1 && &ally == &game.allies[1]) label = "B";
            }
            sf::Text allyLabel;
            if (!label.empty() && assets.fontLoaded) {
                allyLabel.setFont(assets.font);
                allyLabel.setCharacterSize(10);
                allyLabel.setFillColor(sf::Color(210, 220, 230));
                allyLabel.setString(label);
                allyLabel.setPosition(barX - 10.0f, barY - 2.0f);
            }

            items.push_back({ally.transform.yDepth - 1.0f, [barBack, bar, allyLabel, &window]() mutable {
                                window.draw(barBack);
                                window.draw(bar);
                                if (allyLabel.getString().getSize() > 0) {
                                    window.draw(allyLabel);
                                }
                            }});
        }

        if (assets.fontLoaded && ally.mode != Ally::Mode::Attack) {
            sf::Vector2f playerPos(game.player.transform.x, game.player.transform.yDepth);
            sf::Vector2f allyPos(ally.transform.x, ally.transform.yDepth);
            if (!InEllipseRange(playerPos, allyPos, kCommandRadius, world) && ally.outsideCommandT > 0.0f) {
                float remaining = std::max(0.0f, kFollowDelay - ally.outsideCommandT);
                sf::Text followText;
                followText.setFont(assets.font);
                followText.setCharacterSize(11);
                followText.setFillColor(sf::Color(220, 220, 200));
                std::ostringstream ss;
                ss << std::fixed << std::setprecision(1) << remaining;
                followText.setString("FOLLOW IN: " + ss.str());
                followText.setPosition(ally.transform.x - camera.x - 32.0f,
                                       RenderY(ally.transform.yDepth, world) - (kActorHeight * scale) - 20.0f);
                items.push_back({ally.transform.yDepth - 1.5f, [followText, &window]() mutable { window.draw(followText); }});
            }
        }

        if (showDebug) {
            RangeEllipse allyRangeWorld =
                GetShootRangeEllipseWorld(sf::Vector2f(ally.transform.x, ally.transform.yDepth));
            auto allyRadii = worldEllipseToScreen(allyRangeWorld.center, allyRangeWorld.rx, allyRangeWorld.ry);
            float rangeRadius = allyRadii.first;
            float allyFootY = RenderY(ally.transform.yDepth, world);
            sf::CircleShape allyRange(rangeRadius);
            allyRange.setFillColor(sf::Color::Transparent);
            allyRange.setOutlineColor(sf::Color(120, 180, 220, 80));
            allyRange.setOutlineThickness(1.0f);
            allyRange.setOrigin(rangeRadius, rangeRadius);
            allyRange.setScale(1.0f, allyRadii.second / rangeRadius);
            allyRange.setPosition(sf::Vector2f(ally.transform.x - camera.x, allyFootY));
            window.draw(allyRange);
        }

        if (assets.fontLoaded && ally.dodge.cooldown > 0.0f) {
            sf::Text cd;
            cd.setFont(assets.font);
            cd.setCharacterSize(12);
            cd.setFillColor(sf::Color(200, 200, 220));
            cd.setString("EVADE CD: " + std::to_string(static_cast<int>(ally.dodge.cooldown * 10.0f) / 10.0f));
            cd.setPosition(ally.transform.x - camera.x - 30.0f, RenderY(ally.transform.yDepth, world) - 70.0f * scale);
            items.push_back({ally.transform.yDepth - 2.0f, [cd, &window]() mutable { window.draw(cd); }});
        }
    }

    for (const Enemy& enemy : game.enemies) {
        if (enemy.life != LifeState::Alive) continue;
        float scale = DepthScale(enemy.transform.yDepth, world);
        if (assets.fontLoaded && enemy.dodge.cooldown > 0.0f) {
            sf::Text cd;
            cd.setFont(assets.font);
            cd.setCharacterSize(12);
            cd.setFillColor(sf::Color(200, 200, 220));
            cd.setString("EVADE CD: " + std::to_string(static_cast<int>(enemy.dodge.cooldown * 10.0f) / 10.0f));
            cd.setPosition(enemy.transform.x - camera.x - 30.0f, RenderY(enemy.transform.yDepth, world) - 70.0f * scale);
            items.push_back({enemy.transform.yDepth - 2.0f, [cd, &window]() mutable { window.draw(cd); }});
        }
    }

    addActor(game.player.transform, sf::Color(80, 220, 130), playerScale, true);

    std::sort(items.begin(), items.end(), [](const RenderItem& a, const RenderItem& b) { return a.yDepth < b.yDepth; });
    for (auto& item : items) {
        item.draw();
    }

    if ((aim.lock.active || aim.hover.valid) && aim.status != AimStatus::None) {
        sf::Vector2f startWorld = MuzzleWorld(game.player);
        sf::Vector2f endWorld = aim.statusWorld;
        sf::Vector2f commanderFeet(game.player.transform.x, game.player.transform.yDepth);
        sf::Vector2f clampedWorld = clampLineEndEllipse(commanderFeet, endWorld);
        sf::Vector2f start = toScreen(startWorld);
        sf::Vector2f target = toScreen(endWorld);
        sf::Vector2f end = toScreen(clampedWorld);

        sf::Color clearColor(80, 220, 220);
        sf::Color blockColor(220, 70, 70);
        sf::Color outColor(120, 120, 120);
        sf::VertexArray lineA(sf::Lines, 2);
        lineA[0].position = start;
        if (aim.status == AimStatus::OutOfRange) {
            lineA[1].position = end;
            lineA[0].color = outColor;
            lineA[1].color = outColor;
        } else if (aim.status == AimStatus::Blocked && aim.statusHasBlock) {
            lineA[1].position = toScreen(aim.statusBlockWorld);
            lineA[0].color = blockColor;
            lineA[1].color = blockColor;
        } else {
            lineA[1].position = target;
            lineA[0].color = clearColor;
            lineA[1].color = clearColor;
        }
        window.draw(lineA);
    }

    if (assets.fontLoaded) {
        for (const Ally& ally : game.allies) {
            if (ally.aimLineT <= 0.0f) continue;
            sf::Vector2f allyFeet(ally.transform.x, ally.transform.yDepth);
            sf::Vector2f clampedWorld = clampLineEndEllipse(allyFeet, ally.aimLineEnd);
            sf::Vector2f start = toScreen(ally.aimLineStart);
            sf::Vector2f end = toScreen(clampedWorld);
            sf::VertexArray line(sf::Lines, 2);
            line[0].position = start;
            line[1].position = end;
            sf::Color lineColor = ally.aimLineInRange ? sf::Color(120, 220, 200) : sf::Color(120, 120, 120);
            line[0].color = lineColor;
            line[1].color = lineColor;
            window.draw(line);

            sf::Text label;
            label.setFont(assets.font);
            label.setCharacterSize(10);
            label.setFillColor(sf::Color(200, 240, 230));
            label.setString("BODY");
            label.setPosition(end.x + 6.0f, end.y - 8.0f);
            window.draw(label);
        }

        for (const Enemy& enemy : game.enemies) {
            if (enemy.aimLineT <= 0.0f) continue;
            sf::Vector2f enemyFeet(enemy.transform.x, enemy.transform.yDepth);
            sf::Vector2f clampedWorld = clampLineEndEllipse(enemyFeet, enemy.aimLineEnd);
            sf::Vector2f start = toScreen(enemy.aimLineStart);
            sf::Vector2f end = toScreen(clampedWorld);
            sf::VertexArray line(sf::Lines, 2);
            line[0].position = start;
            line[1].position = end;
            sf::Color lineColor = enemy.aimLineInRange ? sf::Color(240, 160, 90) : sf::Color(120, 120, 120);
            line[0].color = lineColor;
            line[1].color = lineColor;
            window.draw(line);

            sf::Text label;
            label.setFont(assets.font);
            label.setCharacterSize(10);
            label.setFillColor(sf::Color(240, 200, 160));
            label.setString("BODY");
            label.setPosition(end.x + 6.0f, end.y - 8.0f);
            window.draw(label);
        }
    }

    for (const ShotFeedback& shot : game.shots) {
        sf::Vector2f start = toScreen(shot.start);
        sf::Vector2f end = toScreen(shot.end);
        if (shot.kind == ShotFeedback::Kind::Tracer && !showDebug) {
            continue;
        }
        if (shot.kind == ShotFeedback::Kind::Muzzle) {
            if (shot.allyShot) {
                continue;
            }
            sf::CircleShape flash(6.0f);
            flash.setFillColor(sf::Color(255, 240, 180));
            flash.setOrigin(6.0f, 6.0f);
            flash.setPosition(start);
            window.draw(flash);
        } else if (shot.kind == ShotFeedback::Kind::Tracer) {
            sf::VertexArray tracer(sf::Lines, 2);
            tracer[0].position = start;
            tracer[1].position = end;
            if (shot.enemyShot) {
                tracer[0].color = sf::Color(255, 160, 80);
                tracer[1].color = sf::Color(255, 120, 60);
            } else if (shot.allyShot) {
                tracer[0].color = sf::Color(120, 220, 160);
                tracer[1].color = sf::Color(90, 190, 130);
            } else {
                tracer[0].color = sf::Color(255, 230, 140);
                tracer[1].color = sf::Color(255, 200, 100);
            }
            window.draw(tracer);
        } else if (shot.kind == ShotFeedback::Kind::Impact) {
            sf::Color color = shot.enemyShot
                                 ? sf::Color(255, 160, 80)
                                 : (shot.allyShot ? sf::Color(120, 220, 160)
                                                  : (shot.blocked ? sf::Color(255, 120, 120) : sf::Color(220, 220, 220)));
            sf::VertexArray cross(sf::Lines, 4);
            cross[0].position = sf::Vector2f(end.x - 4.0f, end.y);
            cross[1].position = sf::Vector2f(end.x + 4.0f, end.y);
            cross[2].position = sf::Vector2f(end.x, end.y - 4.0f);
            cross[3].position = sf::Vector2f(end.x, end.y + 4.0f);
            for (size_t i = 0; i < 4; ++i) {
                cross[i].color = color;
            }
            window.draw(cross);
        }
    }

    if (assets.fontLoaded) {
        for (const FloatingText& text : game.floatTexts) {
            sf::Vector2f worldPos = text.pos;
            if (text.followTarget) {
                worldPos = GetFeetPosition(game, text.targetType, text.targetIndex) + text.offset;
            }
            sf::Text t;
            t.setFont(assets.font);
            t.setCharacterSize(12);
            t.setFillColor(text.color);
            t.setString(text.text);
            t.setPosition(worldPos.x - camera.x, RenderY(worldPos.y, world));
            window.draw(t);
        }
    }

    if (aim.hover.valid) {
        sf::RectangleShape outline(sf::Vector2f(aim.hover.screenRect.width, aim.hover.screenRect.height));
        outline.setPosition(aim.hover.screenRect.left, aim.hover.screenRect.top);
        outline.setFillColor(sf::Color::Transparent);
        outline.setOutlineColor(sf::Color(255, 230, 120));
        outline.setOutlineThickness(2.0f);
        window.draw(outline);
    }

    if (aim.lock.active) {
        const int enemyId = aim.lock.enemyId;
        if (enemyId >= 0 && enemyId < static_cast<int>(game.enemies.size())) {
            const Enemy& enemy = game.enemies[enemyId];
            sf::FloatRect localRect;
            if (FindPartRect(enemy, static_cast<Hitbox::Part>(aim.lock.part), localRect)) {
                float scale = DepthScale(enemy.transform.yDepth, world);
                float renderY = RenderY(enemy.transform.yDepth, world);
                sf::FloatRect lockScreenRect(
                    (enemy.transform.x - camera.x) + localRect.left * scale,
                    renderY + localRect.top * scale,
                    localRect.width * scale,
                    localRect.height * scale);
                sf::RectangleShape lockOutline(sf::Vector2f(lockScreenRect.width, lockScreenRect.height));
                // Lock outline uses screenRect scaled by yDepth (same as hover).
                lockOutline.setPosition(lockScreenRect.left, lockScreenRect.top);
                lockOutline.setFillColor(sf::Color::Transparent);
                lockOutline.setOutlineColor(sf::Color(120, 220, 255, 180));
                lockOutline.setOutlineThickness(1.0f);
                window.draw(lockOutline);

                sf::Vector2f screenCenter(lockScreenRect.left + lockScreenRect.width * 0.5f,
                                          lockScreenRect.top + lockScreenRect.height * 0.5f);
        if (aim.lock.part == static_cast<int>(Hitbox::Head)) {
            sf::CircleShape head(5.0f);
            head.setFillColor(sf::Color(120, 220, 255, 180));
            head.setOrigin(5.0f, 5.0f);
            head.setPosition(screenCenter);
            window.draw(head);
        } else if (aim.lock.part == static_cast<int>(Hitbox::Body)) {
            sf::RectangleShape body(sf::Vector2f(10.0f, 6.0f));
            body.setFillColor(sf::Color(120, 220, 255, 180));
            body.setOrigin(5.0f, 3.0f);
            body.setPosition(screenCenter);
            window.draw(body);
        } else {
            sf::CircleShape tri(6.0f, 3);
            tri.setFillColor(sf::Color(120, 220, 255, 180));
            tri.setOrigin(6.0f, 6.0f);
            tri.setPosition(screenCenter);
            window.draw(tri);
        }
            }
        }
    }

    sf::Vector2i mousePos = sf::Mouse::getPosition(window);
    sf::Vector2f mouse(static_cast<float>(mousePos.x), static_cast<float>(mousePos.y));
    sf::RectangleShape cross(sf::Vector2f(18.0f, 2.0f));
    cross.setFillColor(sf::Color(240, 240, 240));
    cross.setOrigin(9.0f, 1.0f);
    cross.setPosition(mouse);
    window.draw(cross);
    cross.setSize(sf::Vector2f(2.0f, 18.0f));
    cross.setOrigin(1.0f, 9.0f);
    window.draw(cross);

        if (assets.fontLoaded) {
            sf::Text hud;
        hud.setFont(assets.font);
        hud.setCharacterSize(18);
        hud.setFillColor(sf::Color::White);
        hud.setPosition(16.0f, 12.0f);
        hud.setString("HP: " + std::to_string(game.player.stats.hp) + "/" + std::to_string(game.player.stats.maxHp) + "   AMMO: " +
                      std::to_string(game.player.weapon.mag) + "/10");
            window.draw(hud);

            std::ostringstream moveLine;
        moveLine << "MODE: " << (game.player.running ? "RUN" : "WALK");

        sf::Text moveText;
        moveText.setFont(assets.font);
        moveText.setCharacterSize(16);
        moveText.setFillColor(sf::Color(200, 220, 240));
        moveText.setString(moveLine.str());
        moveText.setPosition(16.0f, 34.0f);
        window.draw(moveText);

        struct ChecklistRow {
            std::string label;
            bool checked;
        };
        std::vector<ChecklistRow> checklist;
        checklist.push_back({"TEST CHECKLIST", true});
        checklist.push_back({"Spawned an ally", game.checklistSpawnedAlly});
        checklist.push_back({"Spawned an enemy", game.checklistSpawnedEnemy});
        checklist.push_back({"Aim READY seen", game.checklistAimReady});
        checklist.push_back({"Aim BLOCKED seen", game.checklistAimBlocked});
        checklist.push_back({"Aim OUT OF RANGE seen", game.checklistAimOutOfRange});
        checklist.push_back({"Fired and hit enemy", game.checklistHitEnemy});
        checklist.push_back({"Fired and hit blocker", game.checklistHitBlocker});
        checklist.push_back({"Saw personal zone", game.checklistSawPersonalZone});
        checklist.push_back({"Enemy shot someone", game.checklistEnemyShot});
        checklist.push_back({"Evade occurred", game.checklistEvade});

        sf::View previousView = window.getView();
        window.setView(window.getDefaultView());

        float checkY = 12.0f;
        float checkH = 16.0f;
        float panelRightX = world.windowW - 12.0f;
        float panelLeftX = panelRightX - 260.0f;
        float tickRightX = panelRightX - 8.0f;
        float bracketGap = 10.0f;
        float rightBracketX = tickRightX;
        float midX = tickRightX - bracketGap;
        float leftBracketX = tickRightX - 2.0f * bracketGap;
        sf::Text checkText;
        checkText.setFont(assets.font);
        checkText.setCharacterSize(13);
        checkText.setFillColor(sf::Color(210, 210, 210));
        sf::Text leftBracket;
        leftBracket.setFont(assets.font);
        leftBracket.setCharacterSize(13);
        leftBracket.setFillColor(sf::Color(210, 210, 210));
        sf::Text midChar;
        midChar.setFont(assets.font);
        midChar.setCharacterSize(13);
        midChar.setFillColor(sf::Color(210, 210, 210));
        sf::Text rightBracket;
        rightBracket.setFont(assets.font);
        rightBracket.setCharacterSize(13);
        rightBracket.setFillColor(sf::Color(210, 210, 210));
        for (size_t i = 0; i < checklist.size(); ++i) {
            if (i == 0) {
                checkText.setFillColor(sf::Color(230, 230, 230));
            } else {
                checkText.setFillColor(sf::Color(210, 210, 210));
            }
            std::string label = checklist[i].label;
            checkText.setString(label);
            sf::FloatRect labelBounds = checkText.getLocalBounds();
            float maxLabelRight = leftBracketX - 12.0f;
            if (panelLeftX + labelBounds.width > maxLabelRight) {
                while (label.size() > 3) {
                    label.pop_back();
                    checkText.setString(label + "...");
                    labelBounds = checkText.getLocalBounds();
                    if (panelLeftX + labelBounds.width <= maxLabelRight) {
                        label += "...";
                        break;
                    }
                }
                checkText.setString(label);
            }
            checkText.setPosition(panelLeftX, checkY + checkH * static_cast<float>(i));
            window.draw(checkText);

            if (i == 0) {
                continue;
            }
            leftBracket.setString("[");
            midChar.setString(checklist[i].checked ? "x" : " ");
            rightBracket.setString("]");
            float rowY = checkY + checkH * static_cast<float>(i);
            leftBracket.setOrigin(0.0f, 0.0f);
            midChar.setOrigin(0.0f, 0.0f);
            rightBracket.setOrigin(0.0f, 0.0f);
            leftBracket.setPosition(leftBracketX, rowY);
            midChar.setPosition(midX, rowY);
            rightBracket.setPosition(rightBracketX, rowY);
            window.draw(leftBracket);
            window.draw(midChar);
            window.draw(rightBracket);
        }
        window.setView(previousView);

        bool checklistComplete = game.checklistSpawnedAlly &&
                                 game.checklistSpawnedEnemy &&
                                 game.checklistAimReady &&
                                 game.checklistAimBlocked &&
                                 game.checklistAimOutOfRange &&
                                 game.checklistHitEnemy &&
                                 game.checklistHitBlocker &&
                                 game.checklistSawPersonalZone &&
                                 game.checklistEnemyShot &&
                                 game.checklistEvade;
        if (checklistComplete) {
            const float centerX = world.windowW * 0.5f;
            const float centerY = world.windowH * 0.5f;

            sf::Text title;
            title.setFont(assets.font);
            title.setCharacterSize(28);
            title.setFillColor(sf::Color(240, 240, 240));
            title.setString("ALL TESTS COMPLETE");
            sf::FloatRect titleBounds = title.getLocalBounds();
            title.setOrigin(titleBounds.left + titleBounds.width * 0.5f,
                            titleBounds.top + titleBounds.height * 0.5f);
            title.setPosition(centerX, centerY);
            window.draw(title);

            sf::Text prompt;
            prompt.setFont(assets.font);
            prompt.setCharacterSize(16);
            prompt.setFillColor(sf::Color(210, 210, 210));
            prompt.setString("PRESS ENTER TO RETRY");
            sf::FloatRect promptBounds = prompt.getLocalBounds();
            prompt.setOrigin(promptBounds.left + promptBounds.width * 0.5f,
                             promptBounds.top + promptBounds.height * 0.5f);
            prompt.setPosition(centerX, centerY + 44.0f);
            window.draw(prompt);
        }

            if (game.player.weapon.reloading) {
            sf::Text reload;
            reload.setFont(assets.font);
            reload.setCharacterSize(16);
            reload.setFillColor(sf::Color(240, 220, 90));
            reload.setString("RELOADING...");
            reload.setPosition(16.0f, 54.0f);
            window.draw(reload);
            }

        auto modeLabel = [](const Ally& ally) {
            if (ally.freezeAfterEvadeUntilMouseUp) return "HOLD";
            if (ally.frozen) return "FREEZE";
            if (ally.mode == Ally::Mode::Follow) return "FOLLOW";
            if (ally.mode == Ally::Mode::Seek) return "SEEK";
            if (ally.mode == Ally::Mode::Attack) return "ATTACK";
            return "HOLD";
        };

        float baseX = 12.0f;
        float lineH = 16.0f;
        std::vector<std::string> lines;
        lines.push_back("[1] Allies: Toggle Follow/Hold");
        lines.push_back("[2] Spawn Ally (" + std::to_string(game.allies.size()) + ")");
        lines.push_back("[N] Spawn Enemy (" + std::to_string(game.enemies.size()) + ")");
        lines.push_back("[3] AllyShoot: " + std::string(game.alliesShootingEnabled ? "ON" : "OFF"));
        lines.push_back("[4] EnemyShoot: " + std::string(game.enemiesCanShoot ? "ON" : "OFF"));
        lines.push_back("[5] EnemyVsEnemy: " + std::string(game.enemiesFightEachOther ? "ON" : "OFF"));
        lines.push_back("[6] AllyVsAll: " + std::string(game.alliesFightEachOther ? "ON" : "OFF"));
        lines.push_back("[7] CommanderInvincible: " + std::string(game.commanderInvincible ? "ON" : "OFF"));

        float baseY = world.windowH - 12.0f - lineH * static_cast<float>(lines.size());
        sf::Text line;
        line.setFont(assets.font);
        line.setCharacterSize(13);
        line.setFillColor(sf::Color(210, 210, 210));
        for (size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].empty()) {
                continue;
            }
            line.setString(lines[i]);
            line.setPosition(baseX, baseY + lineH * static_cast<float>(i));
            line.setFillColor(sf::Color(210, 210, 210));
            window.draw(line);
        }

        if (game.player.evade.cooldown > 0.0f) {
            sf::Text evade;
            evade.setFont(assets.font);
            evade.setCharacterSize(12);
            evade.setFillColor(sf::Color(200, 200, 220));
            int displayMs = static_cast<int>(game.player.evade.cooldown * 100.0f);
            float display = displayMs / 100.0f;
            evade.setString("EVADE CD: " + std::to_string(display));
            float footY = RenderY(game.player.transform.yDepth, world) + kActorHeight * DepthScale(game.player.transform.yDepth, world) * 0.5f;
            evade.setPosition(game.player.transform.x - camera.x - 40.0f, footY - 60.0f);
            window.draw(evade);
        }

        if (aim.hover.valid) {
            std::string label = "BODY";
            if (aim.hover.part == Hitbox::Head) label = "HEAD";
            if (aim.hover.part == Hitbox::Legs) label = "LEGS";
            sf::Text partText;
            partText.setFont(assets.font);
            partText.setCharacterSize(16);
            partText.setFillColor(sf::Color(230, 230, 230));
            partText.setString(label);
            partText.setPosition(mouse.x + 14.0f, mouse.y + 10.0f);
            window.draw(partText);
        }

        if ((aim.lock.active || aim.hover.valid) && aim.status != AimStatus::None) {
            std::string statusText = "READY";
            sf::Color statusColor(140, 220, 140);
            if (aim.status == AimStatus::OutOfRange) {
                statusText = "OUT OF RANGE";
                statusColor = sf::Color(160, 160, 160);
            } else if (aim.status == AimStatus::Blocked) {
                statusText = aim.statusOutOfRange ? "BLOCKED + OUT OF RANGE" : "BLOCKED";
                statusColor = sf::Color(220, 80, 80);
            }
            sf::Text status;
            status.setFont(assets.font);
            status.setCharacterSize(14);
            status.setFillColor(statusColor);
            status.setString(statusText);
            status.setPosition(mouse.x + 14.0f, mouse.y - 18.0f);
            window.draw(status);
        }

        if (game.gameOver) {
            const float centerX = world.windowW * 0.5f;
            const float centerY = world.windowH * 0.5f;

            sf::Text over;
            over.setFont(assets.font);
            over.setCharacterSize(36);
            over.setFillColor(sf::Color(240, 240, 240));
            over.setString(game.victory ? "MISSION COMPLETE" : "GAME OVER");
            sf::FloatRect overBounds = over.getLocalBounds();
            over.setOrigin(overBounds.left + overBounds.width * 0.5f,
                           overBounds.top + overBounds.height * 0.5f);
            over.setPosition(centerX, centerY);
            window.draw(over);

            sf::Text retry;
            retry.setFont(assets.font);
            retry.setCharacterSize(20);
            retry.setFillColor(sf::Color(220, 220, 220));
            retry.setString("PRESS ENTER TO RETRY");
            sf::FloatRect retryBounds = retry.getLocalBounds();
            retry.setOrigin(retryBounds.left + retryBounds.width * 0.5f,
                            retryBounds.top + retryBounds.height * 0.5f);
            retry.setPosition(centerX, centerY + 44.0f);
            window.draw(retry);
        }

        }

    window.display();
}

void SpawnAlly(GameState& game, const WorldState& world) {
    const size_t kMaxAllies = 2;
    int aliveCount = 0;
    for (const Ally& ally : game.allies) {
        if (ally.life == LifeState::Alive) {
            aliveCount += 1;
        }
    }
    if (aliveCount >= static_cast<int>(kMaxAllies)) return;

    static const sf::Vector2f offsets[] = {sf::Vector2f(-120.0f, 0.0f), sf::Vector2f(120.0f, 20.0f)};
    int slot = -1;
    if (game.allies.size() < kMaxAllies) {
        slot = static_cast<int>(game.allies.size());
        game.allies.emplace_back();
    } else {
        for (size_t i = 0; i < game.allies.size(); ++i) {
            if (game.allies[i].life != LifeState::Alive) {
                slot = static_cast<int>(i);
                break;
            }
        }
    }
    if (slot < 0 || slot >= static_cast<int>(kMaxAllies)) return;

    Ally& ally = game.allies[slot];
    const sf::Vector2f offset = offsets[slot];
    ally = Ally{};
    ally.transform.x = Clamp(game.player.transform.x + offset.x, 0.0f, world.alleyWidth);
    ally.transform.yDepth = Clamp(game.player.transform.yDepth + offset.y, world.yMin, world.yMax);
    ally.stats.hp = 120;
    ally.stats.maxHp = 120;
    ally.followOffsetX = offset.x;
    ally.life = LifeState::Alive;
    ally.holdAnchor = sf::Vector2f(ally.transform.x, ally.transform.yDepth);
    ally.mode = Ally::Mode::Follow;
    ally.aimLineT = 0.0f;
    ally.shootCd = 0.0f;
    ally.reacquireT = 0.0f;
    ally.attackLoseT = 0.0f;
    ally.freezeAfterEvadeUntilMouseUp = false;
    game.checklistSpawnedAlly = true;
}

void SpawnEnemy(GameState& game, const WorldState& world) {
    const size_t kMaxEnemies = 6;
    if (game.enemies.size() >= kMaxEnemies) return;

    static const sf::Vector2f offsets[] = {
        sf::Vector2f(320.0f, 0.0f),
        sf::Vector2f(420.0f, 30.0f),
        sf::Vector2f(520.0f, -20.0f),
        sf::Vector2f(620.0f, 40.0f),
        sf::Vector2f(720.0f, -40.0f),
        sf::Vector2f(820.0f, 10.0f),
    };
    const sf::Vector2f offset = offsets[game.enemies.size() % 6];

    Enemy enemy;
    enemy.stats.hp = 60;
    enemy.stats.maxHp = 60;
    enemy.weapon.mag = 10;
    enemy.weapon.reserve = 999;
    enemy.weapon.rof = 0.6f;
    enemy.weapon.fireCd = 0.1f;
    enemy.life = LifeState::Alive;
    enemy.transform.x = Clamp(game.player.transform.x + offset.x, 0.0f, world.alleyWidth);
    enemy.transform.yDepth = Clamp(game.player.transform.yDepth + offset.y, world.yMin, world.yMax);
    enemy.depthTarget = enemy.transform.yDepth;
    enemy.depthTimer = 1.5f;
    enemy.hitboxes = {
        {sf::FloatRect(-20.0f, -40.0f, 40.0f, 20.0f), Hitbox::Head},
        {sf::FloatRect(-20.0f, -20.0f, 40.0f, 30.0f), Hitbox::Body},
        {sf::FloatRect(-20.0f, 10.0f, 40.0f, 30.0f), Hitbox::Legs},
    };
    game.enemies.push_back(enemy);
    game.checklistSpawnedEnemy = true;
}

