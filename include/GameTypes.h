#pragma once

#include "Components.h"
#include <SFML/Graphics.hpp>
#include <string>
#include <vector>

enum class AimState { Idle, AimingHold, CommandedDodge };
enum class AimStatus { None, OutOfRange, Blocked, Ready };
enum class LifeState { Alive, Downed, Dying, Dead };

struct InputState {
    bool lmbDown = false;
    bool lmbPressed = false;
    bool lmbReleased = false;
    bool rDown = false;
    bool rPressed = false;
    bool shiftDown = false;
    bool oneDown = false;
    bool onePressed = false;
    bool twoDown = false;
    bool twoPressed = false;
    bool threeDown = false;
    bool threePressed = false;
    bool fourDown = false;
    bool fourPressed = false;
    bool fiveDown = false;
    bool fivePressed = false;
    bool sixDown = false;
    bool sixPressed = false;
    bool sevenDown = false;
    bool sevenPressed = false;
    bool nDown = false;
    bool nPressed = false;
    bool enterDown = false;
    bool enterPressed = false;
    bool spaceDown = false;
    bool spacePressed = false;
    sf::Vector2f mouseScreen;
    sf::Vector2f mouseWorld;
};

struct HoverInfo {
    bool valid = false;
    int enemyIndex = -1;
    Hitbox::Part part = Hitbox::Body;
    sf::Vector2f partCenterWorld;
    sf::FloatRect screenRect;
};

struct FirstHit {
    enum class Type { None, Player, Ally, Enemy };
    Type type = Type::None;
    int index = -1;
    float t = 1.0f;
    sf::Vector2f point;
};

struct ShotFeedback {
    enum class Kind { Muzzle, Tracer, Impact };
    Kind kind = Kind::Tracer;
    sf::Vector2f start;
    sf::Vector2f end;
    float ttl = 0.0f;
    float total = 0.0f;
    bool blocked = false;
    bool enemyShot = false;
    bool allyShot = false;
    FirstHit::Type ownerType = FirstHit::Type::None;
    int ownerIndex = -1;
};

struct FloatingText {
    sf::Vector2f pos;
    float ttl = 0.0f;
    std::string text;
    sf::Color color = sf::Color::White;
    bool followTarget = false;
    FirstHit::Type targetType = FirstHit::Type::None;
    int targetIndex = -1;
    sf::Vector2f offset;
};

struct DodgeState {
    bool active = false;
    sf::Vector2f start;
    sf::Vector2f end;
    float t = 0.0f;
    float duration = 0.35f;
    float cooldown = 0.0f;
};

struct AimLock {
    bool active = false;
    int enemyId = -1;
    int part = 0;
    sf::FloatRect partRectWorld;
    sf::Vector2f partCenterWorld;
};

struct AimRayInfo {
    bool valid = false;
    sf::Vector2f start;
    sf::Vector2f end;
    bool hasAllyHit = false;
    int allyIndex = -1;
    float tAlly = 1.0f;
    sf::Vector2f allyPoint;
    bool hasEnemyHit = false;
    int enemyIndex = -1;
    float tEnemy = 1.0f;
    sf::Vector2f enemyPoint;
    bool blockedByAlly = false;
    bool hasTargetIntersect = false;
    float tTarget = 1.0f;
    sf::Vector2f targetPoint;
};

struct Player {
    Transform transform;
    Stats stats;
    Weapon weapon;
    bool running = false;
    DodgeState evade;
    float evadeCooldown = 0.0f;
    float inputLockT = 0.0f;
};

struct Ally {
    Transform transform;
    Stats stats;
    LifeState life = LifeState::Alive;
    float downedBlockT = 0.0f;
    float fadeT = 0.0f;
    float followOffsetX = 0.0f;
    DodgeState dodge;
    enum class Mode { Follow, Hold, Seek, Attack } mode = Mode::Follow;
    bool frozen = false;
    float freezeHoldT = 0.0f;
    bool freezeArmed = false;
    float shootCd = 0.0f;
    float reacquireT = 0.0f;
    int currentTargetEnemy = -1;
    float attackLoseT = 0.0f;
    float wanderTimer = 0.0f;
    sf::Vector2f wanderTarget;
    float holdLockT = 0.0f;
    float outsideCommandT = 0.0f;
    sf::Vector2f holdAnchor;
    bool freezeAfterEvadeUntilMouseUp = false;
    float pendingShotT = 0.0f;
    int pendingTargetIndex = -1;
    FirstHit::Type pendingTargetType = FirstHit::Type::None;
    sf::Vector2f pendingStart;
    sf::Vector2f pendingEnd;
    float aimLineT = 0.0f;
    sf::Vector2f aimLineStart;
    sf::Vector2f aimLineEnd;
    Hitbox::Part aimLinePart = Hitbox::Body;
    bool aimLineInRange = false;
};

struct Enemy {
    Transform transform;
    Stats stats;
    Weapon weapon;
    LifeState life = LifeState::Alive;
    float fadeT = 0.0f;
    float depthTarget = 0.0f;
    float depthTimer = 0.0f;
    float slowT = 0.0f;
    bool slowed = false;
    DodgeState dodge;
    std::vector<Hitbox> hitboxes;
    float pendingShotT = 0.0f;
    FirstHit::Type pendingTargetType = FirstHit::Type::None;
    int pendingTargetIndex = -1;
    sf::Vector2f pendingStart;
    sf::Vector2f pendingEnd;
    float aimLineT = 0.0f;
    sf::Vector2f aimLineStart;
    sf::Vector2f aimLineEnd;
    Hitbox::Part aimLinePart = Hitbox::Body;
    bool aimLineInRange = false;
};

struct WorldState {
    float windowW = 1280.0f;
    float windowH = 720.0f;
    float yMin = 180.0f;
    float yMax = 540.0f;
    float alleyWidth = 3000.0f;
};

struct AimContext {
    AimState state = AimState::Idle;
    float holdBlockedT = 0.0f;
    int blockingAlly = -1;
    bool dodgeIssued = false;
    AimLock lock;
    float orderedTextT = 0.0f;
    HoverInfo hover;
    AimRayInfo aimRay;
    int lastLockEnemy = -1;
    int lastLockPart = -1;
    int lastBlockingAlly = -1;
    bool holdActive = false;
    bool pendingShot = false;
    float pendingShotT = 0.0f;
    int pendingEnemyId = -1;
    int pendingPart = 0;
    sf::Vector2f pendingStart;
    sf::Vector2f pendingEnd;
    AimStatus status = AimStatus::None;
    sf::Vector2f statusWorld;
    sf::Vector2f statusBlockWorld;
    bool statusHasBlock = false;
    bool statusOutOfRange = false;
};

struct GameState {
    Player player;
    std::vector<Ally> allies;
    std::vector<Enemy> enemies;
    std::vector<ShotFeedback> shots;
    std::vector<FloatingText> floatTexts;
    bool alliesShootingEnabled = true;
    bool enemiesCanShoot = true;
    bool enemiesFightEachOther = false;
    bool alliesFightEachOther = false;
    bool commanderInvincible = false;
    bool forceFollowAllies = false;
    bool enemiesFrozen = false;
    float enemyFreezeHoldT = 0.0f;
    bool enemyFreezeArmed = false;
    float friendlyFireT = 0.0f;
    int friendlyFireShooter = -1;
    sf::Vector2f friendlyFireStart;
    sf::Vector2f friendlyFireEnd;
    int shotsFired = 0;
    int shotsHit = 0;
    int shotsFallback = 0;
    bool gameOver = false;
    bool victory = false;
    bool isCompleted = false;
    bool checklistSpawnedAlly = false;
    bool checklistSpawnedEnemy = false;
    bool checklistAimReady = false;
    bool checklistAimBlocked = false;
    bool checklistAimOutOfRange = false;
    bool checklistHitEnemy = false;
    bool checklistHitBlocker = false;
    bool checklistSawPersonalZone = true;
    bool checklistEnemyShot = false;
    bool checklistEvade = false;
};
