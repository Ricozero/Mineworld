#pragma once

#include <cstdint>
#include <deque>
#include <glm/glm.hpp>
#include <string>

using ActorId = uint64_t;

struct ActorComponent {
    ActorId id = 0;
};

struct ReplicationStateComponent {
    uint32_t lastSnapshotSequence = 0;
};

struct NameComponent {
    std::string name;
};

struct TransformComponent {
    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f};
};

struct PhysicsComponent {
    glm::vec3 velocity{0.0f};
    glm::vec3 acceleration{0.0f};

    float mass = 1.0f;
    float drag = 0.2f;
    bool useGravity = true;
    bool isGrounded = false;
};

struct BoxColliderComponent {
    glm::vec3 offset{0.0f};
    glm::vec3 size{1.0f};
};

enum class EntityType : uint8_t {
    Actor,
    Player,
    Robot,
    Count,
};

enum class PlayerMode : uint8_t {
    Survival,
    Spectator,
    Count,
};

struct ControllerInputComponent {
    glm::vec3 move{0.0f};
    bool jump = false;
    bool sprint = false;
    bool breakBlock = false;
    bool placeBlock = false;
    PlayerMode playerMode = PlayerMode::Survival;
};

struct PlayerComponent {
    PlayerMode mode = PlayerMode::Survival;
    float survivalMoveSpeed = 5.0f;
    float spectatorMoveSpeed = 10.0f;
    bool jumpRequested = false;
};

struct RobotComponent {
    float moveSpeed = 3.0f;
};

struct RandomMovementComponent {
    float changeDirectionTimer = 0.0f;
    float changeDirectionInterval = 2.0f;
    glm::vec3 targetDirection{0.0f};
    float jumpTimer = 0.0f;
    float jumpInterval = 0.0f;
};

struct MeshComponent {
    glm::vec4 color{1.0f};
    bool isVisible = true;
};

struct SessionComponent {
    uint32_t sessionId = 0;
};

struct InterpolationSample {
    glm::vec3 position{0.0f};
    glm::vec3 rotation{0.0f};
    glm::vec3 velocity{0.0f};
    double time = 0.0;
};

struct InterpolationComponent {
    std::deque<InterpolationSample> samples;
};
