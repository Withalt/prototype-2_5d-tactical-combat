#pragma once

#include "GameTypes.h"
#include "MathUtil.h"
#include <SFML/Graphics.hpp>
#include <random>

struct RenderAssets {
    sf::Font font;
    bool fontLoaded = false;
};

struct Camera {
    float x = 0.0f;
};

InputState BuildInputState(const sf::RenderWindow& window, const InputState& prev, float cameraX);
void UpdatePlayerMovement(Player& player, const InputState& input, const WorldState& world, float dt, bool frozen);
HoverInfo AimSystem(const std::vector<Enemy>& enemies, const WorldState& world, const InputState& input, float cameraX);
AimRayInfo ComputeAimRay(const sf::Vector2f& start, const sf::Vector2f& end, const sf::FloatRect& lockedPartRectWorld,
                         const std::vector<Ally>& allies, const std::vector<Enemy>& enemies, int lockedEnemyIndex);
FirstHit RaycastFirstCircleHit(const sf::Vector2f& start, const sf::Vector2f& end, bool includePlayer, bool ignorePlayer,
                               const Player& player, const std::vector<Ally>& allies, const std::vector<Enemy>& enemies,
                               int ignoreAllyIndex, int ignoreEnemyIndex);
void UpdateAimState(AimContext& aim, const InputState& input, const AimRayInfo& rayInfo, const std::vector<Ally>& allies, float dt);
void HoldToEvadeAllies(GameState& game, const WorldState& world, const AimContext& aim, const InputState& input);
void ResolvePersonalSpace(GameState& game, const WorldState& world, float dt);
void CombatSystem(GameState& game, const WorldState& world, AimContext& aim, const InputState& input, const AimRayInfo& rayInfo, float dt, float depthTolerance);
void AllySystem(GameState& game, const WorldState& world, const AimContext& aim, float dt);
void AllyCombatSystem(GameState& game, const WorldState& world, float dt);
void EnemySystem(GameState& game, const WorldState& world, float dt, float depthTolerance, std::mt19937& rng);
void EnemyCombatSystem(GameState& game, const WorldState& world, float dt);
void RenderSystem(sf::RenderWindow& window, const GameState& game, const WorldState& world, const AimContext& aim, const Camera& camera, const RenderAssets& assets);
void SpawnAlly(GameState& game, const WorldState& world);
void SpawnEnemy(GameState& game, const WorldState& world);
void UpdateAimStatus(GameState& game, const WorldState& world, AimContext& aim);
