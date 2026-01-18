#include "Systems.h"

#include <SFML/Graphics.hpp>
#include <random>

namespace {
constexpr float kDepthTolerance = 60.0f;

void ResetGame(GameState& game, const WorldState& world) {
    game = GameState{};
    game.player.transform = {200.0f, (world.yMin + world.yMax) * 0.5f};
    game.player.stats.hp = 250;
    game.player.stats.maxHp = 250;
    game.player.weapon.mag = 10;
    game.player.weapon.reserve = 999;

    game.allies.clear();
    game.enemies.clear();
    game.forceFollowAllies = false;
    game.isCompleted = false;
    game.checklistSpawnedAlly = false;
    game.checklistSpawnedEnemy = false;
    game.checklistAimReady = false;
    game.checklistAimBlocked = false;
    game.checklistAimOutOfRange = false;
    game.checklistHitEnemy = false;
    game.checklistHitBlocker = false;
    game.checklistSawPersonalZone = true;
    game.checklistEnemyShot = false;
    game.checklistEvade = false;
}
} // namespace

int main() {
    WorldState world;
    world.windowW = 1280.0f;
    world.windowH = 720.0f;
    world.yMin = world.windowH * 0.25f;
    world.yMax = world.windowH * 0.75f;
    world.alleyWidth = 3000.0f;

    sf::RenderWindow window(sf::VideoMode(static_cast<unsigned int>(world.windowW), static_cast<unsigned int>(world.windowH)),
                            "BeltProto");
    window.setVerticalSyncEnabled(true);

    RenderAssets assets;
    assets.fontLoaded = assets.font.loadFromFile("assets/fonts/DejaVuSans.ttf");

    GameState game;
    ResetGame(game, world);

    AimContext aim;
    Camera camera;
    InputState prevInput;

    std::mt19937 rng(42);

    const float fixedDt = 1.0f / 60.0f;
    float accumulator = 0.0f;
    sf::Clock clock;

    while (window.isOpen()) {
        sf::Event event;
        while (window.pollEvent(event)) {
            if (event.type == sf::Event::Closed) {
                window.close();
            }
        }

        float frameDt = clock.restart().asSeconds();
        accumulator += frameDt;

        while (accumulator >= fixedDt) {
            if (game.gameOver) {
                if (sf::Keyboard::isKeyPressed(sf::Keyboard::Enter)) {
                    ResetGame(game, world);
                    aim = AimContext{};
                    prevInput = InputState{};
                }
                accumulator -= fixedDt;
                continue;
            }

            InputState input = BuildInputState(window, prevInput, camera.x);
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
                game.isCompleted = true;
            }
            if (input.enterPressed && game.isCompleted) {
                ResetGame(game, world);
                aim = AimContext{};
                prevInput = InputState{};
                accumulator -= fixedDt;
                continue;
            }

            if (game.isCompleted || game.gameOver) {
                accumulator -= fixedDt;
                continue;
            }
            if (input.onePressed) {
                game.forceFollowAllies = !game.forceFollowAllies;
            }
            if (input.twoPressed) {
                SpawnAlly(game, world);
            }
            if (input.nPressed) {
                SpawnEnemy(game, world);
            }
            if (input.threePressed) {
                game.alliesShootingEnabled = !game.alliesShootingEnabled;
            }

            if (input.fourPressed) {
                game.enemiesCanShoot = !game.enemiesCanShoot;
            }

            if (input.fivePressed) {
                game.enemiesFightEachOther = !game.enemiesFightEachOther;
            }

            if (input.sixPressed) {
                game.alliesFightEachOther = !game.alliesFightEachOther;
            }

            if (input.sevenPressed) {
                game.commanderInvincible = !game.commanderInvincible;
            }

            UpdatePlayerMovement(game.player, input, world, fixedDt, false);

            camera.x = Clamp(game.player.transform.x - world.windowW * 0.5f, 0.0f, world.alleyWidth - world.windowW);
            input.mouseWorld = sf::Vector2f(input.mouseScreen.x + camera.x, input.mouseScreen.y);

            aim.hover = AimSystem(game.enemies, world, input, camera.x);


            if (input.lmbPressed && aim.hover.valid) {
                aim.state = AimState::AimingHold;
                aim.lock.active = true;
                aim.lock.enemyId = aim.hover.enemyIndex;
                aim.lock.part = static_cast<int>(aim.hover.part);
                aim.holdBlockedT = 0.0f;
                aim.dodgeIssued = false;
                aim.blockingAlly = -1;
            }

            if (input.lmbDown && aim.hover.valid && aim.lock.active) {
                if (aim.lock.enemyId != aim.hover.enemyIndex || aim.lock.part != static_cast<int>(aim.hover.part)) {
                    aim.lock.enemyId = aim.hover.enemyIndex;
                    aim.lock.part = static_cast<int>(aim.hover.part);
                    aim.holdBlockedT = 0.0f;
                    aim.blockingAlly = -1;
                }
            }

            if (aim.lock.active) {
                if (aim.lock.enemyId < 0 || aim.lock.enemyId >= static_cast<int>(game.enemies.size()) ||
                    game.enemies[aim.lock.enemyId].life != LifeState::Alive) {
                    aim.state = AimState::Idle;
                    aim.lock.active = false;
                } else {
                    const Enemy& enemy = game.enemies[aim.lock.enemyId];
                    bool foundPart = false;
                    for (const Hitbox& hb : enemy.hitboxes) {
                        if (hb.part == static_cast<Hitbox::Part>(aim.lock.part)) {
                            aim.lock.partRectWorld = sf::FloatRect(enemy.transform.x + hb.localRect.left,
                                                                   enemy.transform.yDepth + hb.localRect.top,
                                                                   hb.localRect.width, hb.localRect.height);
                            aim.lock.partCenterWorld = sf::Vector2f(aim.lock.partRectWorld.left + aim.lock.partRectWorld.width * 0.5f,
                                                                    aim.lock.partRectWorld.top + aim.lock.partRectWorld.height * 0.5f);
                            foundPart = true;
                            break;
                        }
                    }
                    if (!foundPart) {
                        aim.state = AimState::Idle;
                        aim.lock.active = false;
                    }
                }
            }

            if (aim.lock.active && input.lmbDown) {
                sf::Vector2f start(game.player.transform.x + 20.0f, game.player.transform.yDepth - 10.0f);
                sf::Vector2f end = aim.lock.partCenterWorld;
                aim.aimRay = ComputeAimRay(start, end, aim.lock.partRectWorld, game.allies, game.enemies, aim.lock.enemyId);
                aim.holdActive = true;
            } else if (aim.hover.valid) {
                sf::Vector2f start(game.player.transform.x + 20.0f, game.player.transform.yDepth - 10.0f);
                const Enemy& enemy = game.enemies[aim.hover.enemyIndex];
                sf::FloatRect partLocal;
                bool foundPart = false;
                for (const Hitbox& hb : enemy.hitboxes) {
                    if (hb.part == aim.hover.part) {
                        partLocal = hb.localRect;
                        foundPart = true;
                        break;
                    }
                }
                if (!foundPart) {
                    aim.aimRay = AimRayInfo{};
                    aim.holdActive = false;
                } else {
                sf::FloatRect partWorld(enemy.transform.x + partLocal.left, enemy.transform.yDepth + partLocal.top,
                                        partLocal.width, partLocal.height);
                sf::Vector2f end(partWorld.left + partWorld.width * 0.5f, partWorld.top + partWorld.height * 0.5f);
                aim.aimRay = ComputeAimRay(start, end, partWorld, game.allies, game.enemies, aim.hover.enemyIndex);
                aim.holdActive = false;
                }
            } else {
                aim.aimRay = AimRayInfo{};
                aim.holdActive = false;
            }

            UpdateAimStatus(game, world, aim);
            UpdateAimState(aim, input, aim.aimRay, game.allies, fixedDt);
            if (input.lmbReleased) {
                for (Ally& ally : game.allies) {
                    ally.freezeAfterEvadeUntilMouseUp = false;
                }
            }
            AllySystem(game, world, aim, fixedDt);
            if (aim.dodgeIssued) {
                aim.dodgeIssued = false;
            }
            EnemySystem(game, world, fixedDt, kDepthTolerance, rng);
            ResolvePersonalSpace(game, world, fixedDt);
            AllyCombatSystem(game, world, fixedDt);
            EnemyCombatSystem(game, world, fixedDt);
            CombatSystem(game, world, aim, input, aim.aimRay, fixedDt, kDepthTolerance);

            if (!game.commanderInvincible && game.player.stats.hp <= 0) {
                game.gameOver = true;
                game.victory = false;
            }

            prevInput = input;
            accumulator -= fixedDt;
        }

        RenderSystem(window, game, world, aim, camera, assets);
    }

    return 0;
}
