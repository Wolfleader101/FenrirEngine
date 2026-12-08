// Character (C++): a character body (ADR-0014) walked from the keyboard through a small level, built in C++.
//
// The character is a capsule Collider with a CharacterBody on its own entity; its look is a child box with no collider,
// so not part of it. Game code in Tick does what the spec asks of it: steers the horizontal velocity physics wrote back
// towards the keys' walk by at most its acceleration, adds gravity, and jumps only from walkable ground. Physics moves
// it in PostTick before the step and writes velocity back trimmed by what it touched, and its state beside it.
//
// The level is built one function per piece, each with its own leg of the autopilot route, so later pieces add a
// function, a leg and their keys without touching the others': flat ground with a white start pad, a wall to the
// south-east to walk into (onWall), a low ceiling to the south-west to jump into (onCeiling), a crouch tunnel to the
// north with a loose box over a gap in its roof and a trigger at its far end, a ledge to the north-west only a
// crouch-jump clears, and to the north-east a lift (up and down 3 m at 1.5 m/s) and a shuttle (to and fro along z at
// 2 m/s).
//
// The platforms are kinematic bodies game code moves in Tick, and physics alone makes the character ride them: the
// readings name the platform ("on ground: Lift"), and jumping or walking off one keeps its velocity as carried velocity
// until landing. The lift turns at once at the bottom, where the character, which trails a descending lift by a tick of
// its travel, is in the air for a few ticks (the spec's stated limit). 3 pauses and resumes the platforms.
//
// Crouching is game code editing the character's Collider once: X toggles it, and G scales the character by 1.5 and
// back. Physics applies a shape edit only once it fits, keeping the feet in place on the ground and tucking them up in
// the air; until then the character keeps its old shape and its state says shapeBlocked. The character's look shows the
// shape in use.
//
// The camera is a CharacterCamera: C++ game code that follows the character and writes the Transform of the scene's
// Camera entity. C frees the camera (it stays where it is, and the arrows still walk; F3 is the free-fly camera) and
// snaps it back.
//
// The character's name shows its readings every frame, shown as readouts in the demo panel: ground state and what it
// stands on, velocity, moved velocity, carried velocity while it has some, onWall, onCeiling and shapeBlocked while
// set, how many times it has landed, and how often its ground state changed in the last second. Each ground change is
// logged with its tick; L logs the whole state.
//
// T teleports the character to just above the start by writing its Transform's position, and the autopilot does so at
// the end of each route. 2 toggles its interpolation, which a 60 Hz display with vsync barely shows.
//
// 4 toggles the CharacterBody's enabled: disabled, nothing sees it (the loose box falls through it), game code stops
// driving it, and its state reads as the defaults; enabled again, it carries on where it stands. M swaps its Collider
// to a mesh and back: a character cannot use a mesh, so it goes inactive with one warning, and is a character again
// once the capsule is back.
//
// Other bodies: east of the wall, boxes of 1, 20 and 100 kg to walk into (the 1 kg one keeps pace, the 20 kg one on
// slippery feet speeds up slowly, the 100 kg one does not move), each named with its mass and speed; to the west, a
// seesaw hinged at its middle that the character's weight tips, named with its angle; to the south, a kinematic paddle
// sweeping a lane that shoves the character at its own speed, which 3 pauses with the platforms. B throws a ball at the
// character, which bounces off without moving it (the ball has ContactEvents, so each ContactBegin it is in is logged,
// the bounce's naming the character), and H drops a 1 kg box on its head, which it does not carry. The autopilot resets
// the boxes each time round.
//
// Walking: far west, a ledge 3 m high is reached by a 30° ramp and by ten stairs 0.3 m high, which the character walks
// up and down on the ground every tick, with no game code; beside them a 55° slope cannot be walked up, and jumped
// onto it reads on steep ground and slides back down. Standing on the ramp it stays put; 1 turns stopOnSlope off, and
// it slides down at full speed, since game code steers the written-back velocity rather than setting it. 5 turns
// stairs and ground snapping off: the first step blocks it, and walking down it leaves the ground.
//
// Another character: south of the paddle's lane, a second character, a box 0.9 m high and 1.2 m square, walks a square
// loop driven by C++ game code as the player is. It blocks the player and neither pushes the other; 6 stops it, so the
// player can jump onto it, and starts it again, and standing on it the player rides it ("on ground: Character 2").
// Its name shows its own ground state.
//
// Character (C#), its twin in the scene list, is built and driven by scripts/Character.cs; C++ gives it only its entry
// here.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "FenrirApp/App.hpp"
#include "FenrirECS/DefaultComponents.hpp"
#include "FenrirECS/EntityList.hpp"
#include "FenrirECS/WorldTransform.hpp"
#include "FenrirInput/Input.hpp"
#include "FenrirPhysics/Characters.hpp"
#include "FenrirPhysics/Components.hpp"
#include "FenrirPhysics/Events.hpp"
#include "FenrirPhysics/Joints.hpp"
#include "FenrirPhysics/Physics.hpp"
#include "FenrirPhysics/PhysicsWorld.hpp"
#include "FenrirRenderer/Components.hpp"
#include "FenrirScene/Scene.hpp"
#include "PhysicsScenes.hpp"
#include "SceneLooks.hpp"

namespace PhysicsDemo
{
    namespace
    {
        using Fenrir::Math::Vec3;

        constexpr const char* SceneName = "Character (C++)";

        /**
         * @brief A follow camera, as game code writes one: it orbits the character at a fixed distance and pitch, Q
         * and E turn it, and it writes where it is into its Camera entity's Transform. Switched off, it leaves the
         * camera where it is.
         */
        class CharacterCamera
        {
          public:
            /** @brief Degrees about world +Y, as LookRotation's: the way the camera looks, and so what "forward"
             * walks. */
            [[nodiscard]] float Yaw() const
            {
                return m_yaw;
            }

            [[nodiscard]] bool Following() const
            {
                return m_following;
            }

            void Toggle()
            {
                m_following = !m_following;
            }

            /** @brief Each frame: turns by Q and E held, and writes the camera looking at `target` into `camera`. */
            void Update(Fenrir::Transform& camera, const Vec3& target, bool turnLeft, bool turnRight, float dt)
            {
                if (!m_following)
                {
                    return;
                }
                m_yaw += (turnRight ? turnSpeed * dt : 0.0f) - (turnLeft ? turnSpeed * dt : 0.0f);
                const float yaw = m_yaw * std::numbers::pi_v<float> / 180.0f;
                const float pitch = pitchDegrees * std::numbers::pi_v<float> / 180.0f;
                const Vec3 front(std::cos(pitch) * std::cos(yaw), std::sin(pitch), std::cos(pitch) * std::sin(yaw));
                camera.pos = target - front * distance;
                camera.rot = LookRotation(m_yaw, pitchDegrees);
            }

          private:
            static constexpr float distance = 9.0f;
            static constexpr float pitchDegrees = -25.0f;
            static constexpr float turnSpeed = 90.0f; // Degrees per second.

            float m_yaw = -90.0f;
            bool m_following = true;
        };

        class CharacterScene
        {
          public:
            explicit CharacterScene(std::optional<Fenrir::Physics>& physics) : m_physics(&physics)
            {
            }

            void Spawn(Fenrir::App& app, Fenrir::Scene& scene)
            {
                // A new entry starts the scene afresh. The reader keeps its place, so nothing older is read again, and
                // the collision mesh M uses is kept.
                std::optional<Fenrir::Physics>* physics = m_physics;
                const auto contacts = m_contacts;
                const Fenrir::CollisionMesh meshCollider = m_meshCollider;
                *this = CharacterScene(*physics);
                m_contacts = contacts;
                m_meshCollider = meshCollider;

                m_entities = &scene.GetEntityList();
                m_looks.emplace(app, scene);
                BuildGround();
                BuildWall();
                BuildLowCeiling();
                BuildCrouchTunnel();
                BuildCrouchJumpLedge();
                BuildPlatforms();
                BuildPushBoxes();
                BuildSeesaw();
                BuildPaddleLane();
                BuildSlopesAndStairs();
                MakeCharacter();
                MakeSecondCharacter();

                m_camera = m_entities->CreateEntity();
                m_camera.GetComponent<Fenrir::Name>().Set("Character camera");
                m_camera.AddComponent<Fenrir::Camera>();
                m_followCamera.Update(m_camera.GetComponent<Fenrir::Transform>(),
                                      Fenrir::GetWorldTransform(m_character).pos + Vec3(0.0f, 0.6f, 0.0f), false, false,
                                      0.0f);
            }

            // Update, every frame: keys, the camera, and the character's readings while the scene is active; the
            // ball's contacts are read every frame, active or not, so a scene coming back does not log old ones.
            void Update(Fenrir::App& app)
            {
                const bool active = IsActive(app);
                for (const Fenrir::ContactBegin& event : m_contacts.Read(app))
                {
                    if (active && m_ball.IsValid() && (event.bodyA == m_ball || event.bodyB == m_ball))
                    {
                        const Fenrir::Entity& other = event.bodyA == m_ball ? event.bodyB : event.bodyA;
                        // The characters' Names hold their live readouts.
                        const std::string touched = other == m_character ? "the character"
                                                    : other == m_second  ? "the second character"
                                                                         : NameOf(other);
                        app.Logger()->Info("B: the ball began touching {} at {:.1f} m/s", touched, event.relativeSpeed);
                    }
                }
                if (!active)
                {
                    return;
                }
                const auto& keyboard = app.GetResource<Fenrir::Keyboard>();
                OnKeys(app, keyboard);
                m_followCamera.Update(m_camera.GetComponent<Fenrir::Transform>(),
                                      Fenrir::GetWorldTransform(m_character).pos + Vec3(0.0f, 0.6f, 0.0f),
                                      keyboard.IsDown(Fenrir::Key::Q), keyboard.IsDown(Fenrir::Key::E),
                                      static_cast<float>(app.GetTime().deltaTime));
                ShowLook();
                ShowReadings(app);
            }

            // Tick, while the scene is active: game code reads the last move's state and drives the character.
            void Tick(Fenrir::App& app)
            {
                if (!IsActive(app))
                {
                    return;
                }
                const Fenrir::PhysicsWorld* world = Fenrir::PhysicsWorld::Of(app.GetActiveScene());
                if (world == nullptr)
                {
                    return;
                }
                const float dt = static_cast<float>(app.GetTime().tickRate);
                ++m_tick;
                MovePlatforms(dt);
                MovePaddle(dt);
                WalkSecondCharacter(*world, dt);
                Fenrir::CharacterBody& body = m_character.GetComponent<Fenrir::CharacterBody>();
                if (!body.enabled || m_mesh)
                {
                    return; // switched off or inactive: physics ignores it, so game code leaves it be too
                }
                NoteGroundChange(app, body.state.ground);
                // A crouch-jump crouches as soon as the jump has left the ground: the feet tuck up 0.6 m.
                if (m_crouchJump && body.state.ground == Fenrir::GroundState::InAir)
                {
                    SetCrouched(app, true);
                    m_crouchJump = false;
                }

                // Steered from the velocity physics wrote back, never set outright, so what physics trimmed stays
                // trimmed and a slide keeps its speed.
                const Vec3 walk =
                    m_autopilot ? AutopilotWalk(app, dt) : KeyboardWalk(app.GetResource<Fenrir::Keyboard>());
                Vec3 horizontal(body.velocity.x, 0.0f, body.velocity.z);
                const Vec3 change = walk - horizontal;
                const float most = acceleration * dt;
                const float length = Fenrir::Math::Magnitude(change);
                horizontal += length > most ? change * (most / length) : change;
                body.velocity.x = horizontal.x;
                body.velocity.z = horizontal.z;

                // Gravity is game code's: physics adds none.
                body.velocity.y += world->Gravity().y * dt;
                if (m_jump && body.state.ground == Fenrir::GroundState::OnGround)
                {
                    body.velocity.y = jumpSpeed;
                }
                m_jump = false;
            }

          private:
            [[nodiscard]] bool IsActive(Fenrir::App& app) const
            {
                return m_entities != nullptr && app.GetActiveScene().GetName() == SceneName;
            }

            static std::string Describe(const Vec3& v)
            {
                std::array<char, 64> text{};
                std::snprintf(text.data(), text.size(), "(%.2f, %.2f, %.2f)", static_cast<double>(v.x),
                              static_cast<double>(v.y), static_cast<double>(v.z));
                return text.data();
            }

            static const char* NameOf(Fenrir::GroundState ground)
            {
                static constexpr std::array<const char*, 4> names = {"in air", "on ground", "on steep ground",
                                                                     "touching"};
                return names.at(static_cast<std::size_t>(ground));
            }

            static std::string NameOf(const Fenrir::Entity& entity)
            {
                return entity.IsValid() ? std::string(entity.GetComponent<Fenrir::Name>().Get()) : "nothing";
            }

            void OnKeys(Fenrir::App& app, const Fenrir::Keyboard& keyboard)
            {
                using Fenrir::Key;
                for (const Key key : {Key::Space, Key::C, Key::X, Key::G, Key::L, Key::T, Key::Num1, Key::Num5,
                                      Key::Num2, Key::Num3, Key::Num4, Key::Num6, Key::M, Key::B, Key::H, Key::P})
                {
                    if (keyboard.JustPressed(key))
                    {
                        OnKey(app, key);
                    }
                }
            }

            void OnKey(Fenrir::App& app, Fenrir::Key key)
            {
                using Fenrir::Key;
                if (key == Key::Space)
                {
                    m_jump = true;
                }
                else if (key == Key::C)
                {
                    m_followCamera.Toggle();
                    app.Logger()->Info(m_followCamera.Following()
                                           ? "Camera follows the character"
                                           : "Camera free: it stays where it is (F3 flies the free-fly camera), the "
                                             "arrows walk");
                }
                else if (key == Key::X)
                {
                    SetCrouched(app, !m_crouched);
                }
                else if (key == Key::G)
                {
                    m_grown = !m_grown;
                    m_character.GetComponent<Fenrir::Transform>().scale = Vec3(m_grown ? grownScale : 1.0f);
                    app.Logger()->Info(m_grown ? "Grow by 1.5 (once there is room)" : "Back to size");
                }
                else if (key == Key::L)
                {
                    LogState(app);
                }
                else if (key == Key::T)
                {
                    TeleportToStart(app);
                }
                else if (key == Key::Num1)
                {
                    bool& stopOnSlope = m_character.GetComponent<Fenrir::CharacterBody>().stopOnSlope;
                    stopOnSlope = !stopOnSlope;
                    app.Logger()->Info(stopOnSlope ? "1: stopOnSlope on: stands still on the ramp"
                                                   : "1: stopOnSlope off: slides down the ramp");
                }
                else if (key == Key::Num5)
                {
                    Fenrir::CharacterBody& body = m_character.GetComponent<Fenrir::CharacterBody>();
                    const bool on = body.stepHeight == 0.0f;
                    body.stepHeight = on ? Fenrir::CharacterBody{}.stepHeight : 0.0f;
                    body.floorSnap = on ? Fenrir::CharacterBody{}.floorSnap : 0.0f;
                    app.Logger()->Info(on ? "5: stairs and ground snapping on" : "5: stairs and ground snapping off");
                }
                else if (key == Key::Num2)
                {
                    bool& interpolate = m_character.GetComponent<Fenrir::CharacterBody>().interpolate;
                    interpolate = !interpolate;
                    app.Logger()->Info(interpolate ? "2: interpolation on" : "2: interpolation off");
                }
                else if (key == Key::Num3)
                {
                    m_platformsPaused = !m_platformsPaused;
                    app.Logger()->Info(m_platformsPaused ? "3: platforms and paddle paused"
                                                         : "3: platforms and paddle moving");
                }
                else if (key == Key::Num4)
                {
                    bool& enabled = m_character.GetComponent<Fenrir::CharacterBody>().enabled;
                    enabled = !enabled;
                    app.Logger()->Info(enabled ? "4: character enabled" : "4: character disabled: nothing sees it");
                }
                else if (key == Key::Num6)
                {
                    m_secondWalking = !m_secondWalking;
                    app.Logger()->Info(m_secondWalking ? "6: second character walking" : "6: second character stopped");
                }
                else if (key == Key::M)
                {
                    SwapToMesh(app, !m_mesh);
                }
                else if (key == Key::B)
                {
                    ThrowBall(app);
                }
                else if (key == Key::H)
                {
                    DropBoxOnHead(app);
                }
                else if (key == Key::P)
                {
                    m_autopilot = !m_autopilot;
                    m_waypoint = 0;
                    m_onWaypoint = 0.0f;
                    app.Logger()->Info(m_autopilot ? "Autopilot: walking the route" : "Autopilot off");
                }
            }

            // A teleport: only the position is written, so physics puts it there with no sweep and finds its ground
            // anew. Half a metre up, so it is seen to drop onto the pad.
            void TeleportToStart(Fenrir::App& app)
            {
                m_character.GetComponent<Fenrir::Transform>().pos = start + Vec3(0.0f, footToCentre + 0.5f, 0.0f);
                app.Logger()->Info("T: teleported to the start");
            }

            // The keys' walk on the ground plane, relative to where the camera looks. While the camera is free, only
            // the arrows walk.
            [[nodiscard]] Vec3 KeyboardWalk(const Fenrir::Keyboard& keyboard) const
            {
                using Fenrir::Key;
                const bool wasd = m_followCamera.Following();
                const auto held = [&keyboard](Key key) { return keyboard.IsDown(key); };
                float forward = 0.0f;
                float right = 0.0f;
                forward += (held(Key::Up) || (wasd && held(Key::W))) ? 1.0f : 0.0f;
                forward -= (held(Key::Down) || (wasd && held(Key::S))) ? 1.0f : 0.0f;
                right += (held(Key::Right) || (wasd && held(Key::D))) ? 1.0f : 0.0f;
                right -= (held(Key::Left) || (wasd && held(Key::A))) ? 1.0f : 0.0f;
                if (forward == 0.0f && right == 0.0f)
                {
                    return Vec3(0.0f);
                }
                const float yaw = m_followCamera.Yaw() * std::numbers::pi_v<float> / 180.0f;
                const Vec3 ahead(std::cos(yaw), 0.0f, std::sin(yaw));
                const Vec3 side(-ahead.z, 0.0f, ahead.x);
                const float speed = held(Key::LeftShift) ? runSpeed : walkSpeed;
                return Fenrir::Math::Normalized(ahead * forward + side * right) * speed;
            }

            // Level pieces, each with its leg of the autopilot route.

            enum class Crouch : std::uint8_t
            {
                Keep,
                Down,
                Up
            };

            struct Waypoint
            {
                Vec3 at;
                bool jump = false;            // Jump on arriving.
                bool boardLift = false;       // Wait on arriving until the lift is at the bottom.
                bool boardShuttle = false;    // Wait on arriving until the shuttle is at its south end.
                bool ride = false;            // Once there, stand for the wait wherever the ground carries it.
                bool crouchJump = false;      // Jump on arriving, and crouch once in the air.
                Crouch crouch = Crouch::Keep; // Crouch or stand on arriving.
                float wait = 0.0f;            // Seconds to stand once there.
                float giveUp = 10.0f; // Seconds to try for it: a waypoint behind a wall is walked into until then.
            };

            void BuildGround()
            {
                Box("Ground", Vec3(0.0f, -0.5f, 0.0f), Vec3(40.0f, 1.0f, 40.0f), Vec3(0.45f))
                    .AddComponent<Fenrir::Collider>();
                Box("Start", Vec3(start.x, 0.005f, start.z), Vec3(1.2f, 0.01f, 1.2f), Vec3(0.95f));
            }

            // South-east: a wall 6 m long and 3 m high, its west face at x = 6.
            void BuildWall()
            {
                Box("Wall", Vec3(6.5f, 1.5f, 5.0f), Vec3(1.0f, 3.0f, 6.0f), Vec3(0.55f, 0.4f, 0.3f))
                    .AddComponent<Fenrir::Collider>();
            }

            // Walks into the wall and along it, then back to the start.
            static std::vector<Waypoint> WallLeg()
            {
                return {Waypoint{.at = Vec3(4.0f, 0.0f, 3.0f)}, Waypoint{.at = Vec3(8.0f, 0.0f, 4.0f), .giveUp = 1.5f},
                        Waypoint{.at = Vec3(8.0f, 0.0f, 7.0f), .giveUp = 1.5f}, Waypoint{.at = start, .wait = 0.5f}};
            }

            // South-west: a ceiling 2.3 m up on a post, 0.7 m over the character's head: a jump under it hits it.
            void BuildLowCeiling()
            {
                Box("Low ceiling", Vec3(-5.0f, 2.5f, 5.0f), Vec3(3.0f, 0.4f, 3.0f), Vec3(0.5f, 0.5f, 0.6f))
                    .AddComponent<Fenrir::Collider>();
                Box("Ceiling post", Vec3(-6.6f, 1.15f, 6.6f), Vec3(0.2f, 2.3f, 0.2f), Vec3(0.5f))
                    .AddComponent<Fenrir::Collider>();
            }

            // Walks under the ceiling and jumps into it twice, then back to the start.
            static std::vector<Waypoint> LowCeilingLeg()
            {
                return {Waypoint{.at = Vec3(-5.0f, 0.0f, 5.0f), .jump = true, .wait = 1.0f},
                        Waypoint{.at = Vec3(-4.5f, 0.0f, 4.5f), .jump = true, .wait = 1.0f},
                        Waypoint{.at = start, .wait = 0.5f}};
            }

            // North: a tunnel 8 m long, 1.6 m wide and 1.3 m high, between a crouched head (1.0 m) and a standing one
            // (1.6 m). Halfway along, its roof has a 1 m gap with a loose box lying over it, which still blocks
            // standing up. A trigger fills the space just past its far end, clear of the ground and the tunnel, where a
            // stand-up waiting since inside fits: triggers never block.
            void BuildCrouchTunnel()
            {
                const Vec3 colour(0.35f, 0.5f, 0.65f);
                for (const float x : {-1.0f, 1.0f})
                {
                    Box("Tunnel wall", Vec3(x, 0.75f, -7.0f), Vec3(0.4f, 1.5f, 8.0f), colour)
                        .AddComponent<Fenrir::Collider>();
                }
                // The roof either side of the gap from z = -6.5 to -7.5: its underside 1.3 m up, its top 1.5 m.
                for (const float z : {-4.75f, -9.25f})
                {
                    Box("Tunnel roof", Vec3(0.0f, 1.4f, z), Vec3(2.4f, 0.2f, 3.5f), colour)
                        .AddComponent<Fenrir::Collider>();
                }
                Fenrir::Entity box =
                    Box("Roof-gap box", Vec3(0.0f, 1.65f, -7.0f), Vec3(1.6f, 0.3f, 1.6f), Vec3(0.8f, 0.55f, 0.3f));
                box.AddComponent<Fenrir::RigidBody>();
                box.AddComponent<Fenrir::Collider>();
                Fenrir::Entity trigger =
                    Box("Tunnel trigger", Vec3(0.0f, 1.35f, -12.1f), Vec3(2.0f, 2.5f, 2.0f), Vec3(0.3f, 0.7f, 0.35f));
                trigger.AddComponent<Fenrir::Collider>();
                trigger.AddComponent<Fenrir::Trigger>();
            }

            // Crouches into the tunnel and stands inside it, so shapeBlocked shows until the exit, then walks back
            // around it.
            static std::vector<Waypoint> CrouchTunnelLeg()
            {
                return {Waypoint{.at = Vec3(0.0f, 0.0f, -1.5f), .crouch = Crouch::Down},
                        Waypoint{.at = Vec3(0.0f, 0.0f, -5.0f), .crouch = Crouch::Up},
                        Waypoint{.at = Vec3(0.0f, 0.0f, -12.5f), .wait = 0.5f},
                        Waypoint{.at = Vec3(3.0f, 0.0f, -12.5f)},
                        Waypoint{.at = Vec3(3.0f, 0.0f, -1.5f)},
                        Waypoint{.at = start, .wait = 0.5f}};
            }

            // North-west: a ledge 1.6 m high, its east face at x = -6.5. A standing jump lifts the feet 1.3 m;
            // crouching in the air tucks them up 0.6 m more.
            void BuildCrouchJumpLedge()
            {
                Box("Crouch-jump ledge", Vec3(-8.0f, 0.8f, -6.0f), Vec3(3.0f, 1.6f, 3.0f), Vec3(0.6f, 0.45f, 0.55f))
                    .AddComponent<Fenrir::Collider>();
            }

            // Crouch-jumps onto the ledge, stands up on it, and walks off its far side back to the start.
            static std::vector<Waypoint> CrouchJumpLeg()
            {
                return {Waypoint{.at = Vec3(-5.0f, 0.0f, -6.0f), .crouchJump = true},
                        Waypoint{.at = Vec3(-8.0f, 0.0f, -6.0f), .crouch = Crouch::Up, .wait = 1.0f},
                        Waypoint{.at = Vec3(-8.0f, 0.0f, -9.0f)}, Waypoint{.at = start, .wait = 0.5f}};
            }

            // East of the wall, clear of the platforms: boxes of 1, 20 and 100 kg, a metre on a side, each in its own
            // row, pushed east. The 20 kg one has slippery feet (friction 0.2 against the ground's 0.5), so the push's
            // 100 N beats its friction and it speeds up slowly; the 100 kg one's friction is far more than 100 N, so it
            // does not move.
            void BuildPushBoxes()
            {
                const std::array<float, 3> masses = {1.0f, 20.0f, 100.0f};
                for (std::size_t i = 0; i < m_pushBoxes.size(); ++i)
                {
                    Fenrir::Entity box = Box("Push box", PushBoxHome(i), Vec3(1.0f),
                                             Vec3(0.8f, 0.6f - 0.2f * static_cast<float>(i), 0.35f));
                    box.AddComponent<Fenrir::RigidBody>(Fenrir::RigidBody{.mass = masses.at(i)});
                    box.AddComponent<Fenrir::Collider>();
                    if (masses.at(i) == 20.0f)
                    {
                        box.AddComponent<Fenrir::PhysicsMaterial>(Fenrir::PhysicsMaterial{.friction = 0.2f});
                    }
                    m_pushBoxes.at(i) = box;
                    m_pushMasses.at(i) = masses.at(i);
                }
            }

            static Vec3 PushBoxHome(std::size_t i)
            {
                return Vec3(10.0f, 0.5f, 3.5f + 2.0f * static_cast<float>(i));
            }

            // Puts the boxes back where they started, at rest.
            void ResetPushBoxes()
            {
                for (std::size_t i = 0; i < m_pushBoxes.size(); ++i)
                {
                    m_pushBoxes.at(i).GetComponent<Fenrir::Transform>().pos = PushBoxHome(i);
                    m_pushBoxes.at(i).GetComponent<Fenrir::Transform>().rot = identity;
                    Fenrir::RigidBody& body = m_pushBoxes.at(i).GetComponent<Fenrir::RigidBody>();
                    body.linearVelocity = Vec3(0.0f);
                    body.angularVelocity = Vec3(0.0f);
                }
            }

            // Goes round the wall's north end and walks into each box in turn for a few seconds, then back.
            static std::vector<Waypoint> PushBoxesLeg()
            {
                std::vector<Waypoint> leg = {Waypoint{.at = Vec3(5.0f, 0.0f, 1.0f)},
                                             Waypoint{.at = Vec3(8.5f, 0.0f, 1.0f)}};
                for (std::size_t i = 0; i < 3; ++i)
                {
                    const float z = PushBoxHome(i).z;
                    leg.push_back(Waypoint{.at = Vec3(8.5f, 0.0f, z)});
                    leg.push_back(Waypoint{.at = Vec3(16.0f, 0.0f, z), .giveUp = 3.0f});
                    leg.push_back(Waypoint{.at = Vec3(8.5f, 0.0f, z)});
                }
                leg.push_back(Waypoint{.at = Vec3(8.5f, 0.0f, 1.0f)});
                leg.push_back(Waypoint{.at = Vec3(5.0f, 0.0f, 1.0f)});
                leg.push_back(Waypoint{.at = start, .wait = 0.5f});
                return leg;
            }

            // West: a 4 m plank, 20 kg, hinged at its middle 0.6 m up to the world about Z, lying with its east end on
            // the ground. Walked up from the east, it tips west once the character is past the hinge.
            void BuildSeesaw()
            {
                const Vec3 hinge(-6.0f, 0.6f, 0.0f);
                // Its east end down: 0.55 m over 2 m.
                const float tilt = std::asin(0.55f / 2.0f);
                m_seesaw = Box("Seesaw", hinge, Vec3(4.0f, 0.1f, 1.2f), Vec3(0.7f, 0.5f, 0.3f));
                m_seesaw.GetComponent<Fenrir::Transform>().rot = Fenrir::Math::AngleAxis(-tilt, Vec3(0.0f, 0.0f, 1.0f));
                m_seesaw.AddComponent<Fenrir::RigidBody>(Fenrir::RigidBody{.mass = 20.0f});
                m_seesaw.AddComponent<Fenrir::Collider>();
                // A hinge turns about its frame's X axis: here the world's Z.
                const Fenrir::Math::Quat alongZ =
                    Fenrir::Math::AngleAxis(std::numbers::pi_v<float> / 2.0f, Vec3(0.0f, 1.0f, 0.0f));
                const Fenrir::JointFrames frames =
                    Fenrir::FrameFromWorld(m_seesaw, Fenrir::Entity(), Fenrir::JointFrame{hinge, alongZ});
                m_seesaw.AddComponent<Fenrir::Joint>(Fenrir::Joint{.bodyA = m_seesaw,
                                                                   .bodyB = Fenrir::Entity(),
                                                                   .frameA = frames.frameA,
                                                                   .frameB = frames.frameB,
                                                                   .kind = Fenrir::HingeJoint{}});
                // Its stand, a look only, under the hinge.
                Box("Seesaw stand", Vec3(hinge.x, 0.25f, 0.0f), Vec3(0.2f, 0.5f, 1.4f), Vec3(0.4f));
            }

            // Walks up the low end past the hinge, tipping it, and back down the other way.
            static std::vector<Waypoint> SeesawLeg()
            {
                return {Waypoint{.at = Vec3(-2.5f, 0.0f, 0.0f)},
                        Waypoint{.at = Vec3(-7.5f, 0.0f, 0.0f), .wait = 1.5f, .giveUp = 4.0f},
                        Waypoint{.at = Vec3(-2.5f, 0.0f, 0.0f), .wait = 1.0f, .giveUp = 4.0f},
                        Waypoint{.at = start, .wait = 0.5f}};
            }

            // South: a lane past the wall and the low ceiling, swept east and west by a kinematic paddle.
            void BuildPaddleLane()
            {
                Box("Paddle lane", Vec3(0.0f, 0.005f, paddleLaneZ), Vec3(10.0f, 0.01f, 2.4f), Vec3(0.6f, 0.6f, 0.65f));
                m_paddle = Box("Paddle", Vec3(-paddleReach, 0.6f, paddleLaneZ), Vec3(0.3f, 1.2f, 2.0f),
                               Vec3(0.3f, 0.45f, 0.75f));
                m_paddle.AddComponent<Fenrir::RigidBody>(
                    Fenrir::RigidBody{.motionType = Fenrir::MotionType::Kinematic});
                m_paddle.AddComponent<Fenrir::Collider>();
            }

            // Game code moves a kinematic body by writing its Transform in Tick: back and forth across the lane.
            void MovePaddle(float dt)
            {
                if (m_platformsPaused)
                {
                    return;
                }
                Vec3& at = m_paddle.GetComponent<Fenrir::Transform>().pos;
                at.x += m_paddleHeading * paddleSpeed * dt;
                if (std::abs(at.x) >= paddleReach)
                {
                    at.x = std::clamp(at.x, -paddleReach, paddleReach);
                    m_paddleHeading = -m_paddleHeading;
                }
            }

            // Stands in the lane while the paddle shoves it (walking to it for 4 s at most, so it does not walk back
            // against the paddle once shoved), then walks back.
            static std::vector<Waypoint> PaddleLaneLeg()
            {
                return {Waypoint{.at = Vec3(0.0f, 0.0f, paddleLaneZ), .wait = 6.0f, .giveUp = 4.0f},
                        Waypoint{.at = Vec3(0.0f, 0.0f, 1.5f)}, Waypoint{.at = start, .wait = 0.5f}};
            }

            // South of the paddle's lane: a second character, a box with a flat top to stand on, low enough to jump
            // onto.
            void MakeSecondCharacter()
            {
                m_second = Box("Character 2", SecondCorner(0) + Vec3(0.0f, 0.45f, 0.0f), Vec3(1.2f, 0.9f, 1.2f),
                               Vec3(0.3f, 0.75f, 0.85f));
                m_second.AddComponent<Fenrir::Collider>();
                m_second.AddComponent<Fenrir::CharacterBody>();
            }

            // The corners of its loop, a 6 m square, walked anticlockwise seen from above.
            static Vec3 SecondCorner(std::size_t i)
            {
                static constexpr std::array<std::array<float, 2>, 4> corners = {
                    std::array{-3.0f, 14.0f}, std::array{3.0f, 14.0f}, std::array{3.0f, 18.0f},
                    std::array{-3.0f, 18.0f}};
                const std::array<float, 2>& corner = corners.at(i % corners.size());
                return Vec3(corner[0], 0.0f, corner[1]);
            }

            // Game code for the second character, as for the player: horizontal speed towards the next corner (none
            // while 6 has stopped it) and gravity, both added to the velocity physics wrote back.
            void WalkSecondCharacter(const Fenrir::PhysicsWorld& world, float dt)
            {
                Fenrir::CharacterBody& body = m_second.GetComponent<Fenrir::CharacterBody>();
                Vec3 to = SecondCorner(m_secondCorner) - Fenrir::GetWorldTransform(m_second).pos;
                to.y = 0.0f;
                if (Fenrir::Math::Magnitude(to) < 0.1f)
                {
                    ++m_secondCorner;
                }
                const Vec3 walk = m_secondWalking && Fenrir::Math::Magnitude(to) > 0.0f
                                      ? Fenrir::Math::Normalized(to) * secondSpeed
                                      : Vec3(0.0f);
                body.velocity.x = walk.x;
                body.velocity.z = walk.z;
                body.velocity.y += world.Gravity().y * dt;
            }

            // Far west: a ledge 3 m high from x = -16 to -20, reached from the east by a 30° ramp (z = -1.5) and by ten
            // steps 0.3 m high and 0.5 m deep (z = -6), with a 55° slope leaning on it (z = 5) that cannot be walked
            // up.
            void BuildSlopesAndStairs()
            {
                const Vec3 colour(0.55f, 0.5f, 0.4f);
                Box("Ledge", Vec3(-18.0f, 0.5f * ledgeTop, 0.0f), Vec3(4.0f, ledgeTop, 16.0f), colour)
                    .AddComponent<Fenrir::Collider>();
                SlopeUpToLedge("Ramp", rampAngle, -1.5f);
                SlopeUpToLedge("Steep slope", steepAngle, 5.0f);
                for (int i = 0; i < stepCount; ++i)
                {
                    const float top = static_cast<float>(i + 1) * stepRise;
                    Box("Step", Vec3(stairsFootX - (static_cast<float>(i) + 0.5f) * stepDepth, 0.5f * top, stairsZ),
                        Vec3(stepDepth, top, 2.0f), colour * (i % 2 == 0 ? 1.0f : 0.85f))
                        .AddComponent<Fenrir::Collider>();
                }
            }

            // A slab 2 m wide and 0.4 m thick rising west at `angle` from the ground to the ledge's top at its east
            // face.
            void SlopeUpToLedge(const char* slopeName, float angle, float z)
            {
                const float length = ledgeTop / std::sin(angle);
                // Turned about Z so its east end is down; the top face's middle is halfway up, half its run east of the
                // ledge.
                const Fenrir::Math::Quat turn = Fenrir::Math::AngleAxis(-angle, Vec3(0.0f, 0.0f, 1.0f));
                const Vec3 middle(ledgeEastX + 0.5f * length * std::cos(angle), 0.5f * ledgeTop, z);
                Fenrir::Entity slope = Box(slopeName, middle - turn * Vec3(0.0f, 0.2f, 0.0f), Vec3(length, 0.4f, 2.0f),
                                           Vec3(0.5f, 0.55f, 0.45f));
                slope.GetComponent<Fenrir::Transform>().rot = turn;
                slope.AddComponent<Fenrir::Collider>();
            }

            // Up the ramp (standing still halfway up), along the ledge and down the stairs, up them again and down the
            // ramp; then a running jump onto the steep slope, so it reads on steep ground and slides back down.
            static std::vector<Waypoint> SlopesAndStairsLeg()
            {
                const float rampZ = -1.5f;
                const float ledgeX = -17.5f;
                const float footX = -10.5f;
                const float halfwayUpRamp = ledgeEastX + 0.5f * ledgeTop / std::tan(rampAngle);
                return {Waypoint{.at = Vec3(-3.0f, 0.0f, rampZ)}, Waypoint{.at = Vec3(footX, 0.0f, rampZ)},
                        Waypoint{.at = Vec3(halfwayUpRamp, 0.0f, rampZ), .wait = 1.0f},
                        Waypoint{.at = Vec3(ledgeX, 0.0f, rampZ)}, Waypoint{.at = Vec3(ledgeX, 0.0f, stairsZ)},
                        Waypoint{.at = Vec3(footX, 0.0f, stairsZ), .wait = 0.5f},
                        Waypoint{.at = Vec3(ledgeX, 0.0f, stairsZ)}, Waypoint{.at = Vec3(ledgeX, 0.0f, rampZ)},
                        Waypoint{.at = Vec3(footX, 0.0f, rampZ)}, Waypoint{.at = Vec3(footX, 0.0f, 5.0f)},
                        // A running jump onto the slope, walking on into it as it slides back down.
                        Waypoint{.at = Vec3(-12.6f, 0.0f, 5.0f), .jump = true},
                        Waypoint{.at = Vec3(-15.5f, 0.0f, 5.0f), .giveUp = 2.0f},
                        Waypoint{.at = Vec3(footX, 0.0f, 5.0f)}, Waypoint{.at = start, .wait = 0.5f}};
            }

            // B: a ball thrown at the character from 4 m ahead of it, the way the camera looks, at chest height.
            void ThrowBall(Fenrir::App& app)
            {
                if (!m_ball.IsValid())
                {
                    m_ball = m_entities->CreateEntity();
                    m_ball.GetComponent<Fenrir::Name>().Set("Ball");
                    m_ball.GetComponent<Fenrir::Transform>().scale = Vec3(0.3f);
                    m_looks->Sphere(m_ball, Vec3(0.9f, 0.2f, 0.2f));
                    m_ball.AddComponent<Fenrir::RigidBody>();
                    m_ball.AddComponent<Fenrir::Collider>(Fenrir::Collider{Fenrir::SphereShape{.radius = 0.5f}});
                    m_ball.AddComponent<Fenrir::PhysicsMaterial>(Fenrir::PhysicsMaterial{.restitution = 0.6f});
                    m_ball.AddComponent<Fenrir::ContactEvents>();
                }
                const float yaw = m_followCamera.Yaw() * std::numbers::pi_v<float> / 180.0f;
                const Vec3 ahead(std::cos(yaw), 0.0f, std::sin(yaw));
                m_ball.GetComponent<Fenrir::Transform>().pos =
                    Fenrir::GetWorldTransform(m_character).pos + ahead * 4.0f + Vec3(0.0f, 0.3f, 0.0f);
                // 10 m/s at it, and a little up against the drop on the way.
                m_ball.GetComponent<Fenrir::RigidBody>().linearVelocity = -ahead * 10.0f + Vec3(0.0f, 2.0f, 0.0f);
                app.Logger()->Info("B: ball thrown");
            }

            // H: a 1 kg box dropped onto the character's head.
            void DropBoxOnHead(Fenrir::App& app)
            {
                if (!m_headBox.IsValid())
                {
                    m_headBox = Box("Head box", Vec3(0.0f), Vec3(0.4f), Vec3(0.3f, 0.75f, 0.4f));
                    m_headBox.AddComponent<Fenrir::RigidBody>();
                    m_headBox.AddComponent<Fenrir::Collider>();
                }
                m_headBox.GetComponent<Fenrir::Transform>().pos =
                    Fenrir::GetWorldTransform(m_character).pos + Vec3(0.0f, 1.6f, 0.0f);
                m_headBox.GetComponent<Fenrir::Transform>().rot = identity;
                m_headBox.GetComponent<Fenrir::RigidBody>().linearVelocity = Vec3(0.0f);
                app.Logger()->Info("H: box dropped on the head");
            }

            // North-east: a lift 2 m square at 1.5 m/s, its top flush with the ground at the bottom, and a shuttle 2 m
            // square and 0.3 m high (a step up) going to and fro along z at 2 m/s, from z = -1 to -9. Each waits at its
            // south end, or the bottom, for boarding. The lift goes up 3 m, down to 1.5 m, at once up again (the turn
            // where the character is off it for a few ticks), and back down.
            void BuildPlatforms()
            {
                m_lift = Box("Lift", LiftCentre(0.0f), Vec3(2.0f, 0.2f, 2.0f), Vec3(0.3f, 0.6f, 0.4f));
                m_lift.AddComponent<Fenrir::RigidBody>(Fenrir::RigidBody{.motionType = Fenrir::MotionType::Kinematic});
                m_lift.AddComponent<Fenrir::Collider>();
                m_shuttle = Box("Shuttle", ShuttleCentre(0.0f), Vec3(2.0f, 0.3f, 2.0f), Vec3(0.65f, 0.4f, 0.6f));
                m_shuttle.AddComponent<Fenrir::RigidBody>(
                    Fenrir::RigidBody{.motionType = Fenrir::MotionType::Kinematic});
                m_shuttle.AddComponent<Fenrir::Collider>();
            }

            // A platform's path: how far along it is at each second of its cycle, straight between them.
            struct Stop
            {
                float second;
                float along;
            };

            template <std::size_t N>
            static float Along(const std::array<Stop, N>& path, float seconds)
            {
                const float into = std::fmod(seconds, path.back().second);
                std::size_t i = 1;
                while (path.at(i).second < into)
                {
                    ++i;
                }
                const Stop& from = path.at(i - 1);
                const Stop& to = path.at(i);
                return from.along + (to.along - from.along) * (into - from.second) / (to.second - from.second);
            }

            // The lift's height (its top's) at 1.5 m/s: waits, up 3 m, down 1.5 m, up again, down to the bottom.
            static constexpr std::array<Stop, 6> liftPath = {Stop{0.0f, 0.0f}, Stop{1.5f, 0.0f}, Stop{3.5f, 3.0f},
                                                             Stop{4.5f, 1.5f}, Stop{5.5f, 3.0f}, Stop{7.5f, 0.0f}};
            // The shuttle's way north at 2 m/s: waits at the south end, north 8 m, waits, and back.
            static constexpr std::array<Stop, 5> shuttlePath = {Stop{0.0f, 0.0f}, Stop{1.5f, 0.0f}, Stop{5.5f, 8.0f},
                                                                Stop{6.5f, 8.0f}, Stop{10.5f, 0.0f}};

            static Vec3 LiftCentre(float seconds)
            {
                return Vec3(8.0f, Along(liftPath, seconds) - 0.1f, -3.0f);
            }

            static Vec3 ShuttleCentre(float seconds)
            {
                return Vec3(11.0f, 0.15f, -1.0f - Along(shuttlePath, seconds));
            }

            // Game code moving the platforms: their Transforms written each tick, so physics moves them kinematically.
            void MovePlatforms(float dt)
            {
                if (m_platformsPaused)
                {
                    return;
                }
                m_platformSeconds += dt;
                m_lift.GetComponent<Fenrir::Transform>().pos = LiftCentre(m_platformSeconds);
                m_shuttle.GetComponent<Fenrir::Transform>().pos = ShuttleCentre(m_platformSeconds);
            }

            // Whether the autopilot, arrived at `waypoint`, may walk on: a platform it waits for has just begun its
            // wait, so there is time to walk on.
            [[nodiscard]] bool Boardable(const Waypoint& waypoint) const
            {
                if (waypoint.boardLift)
                {
                    return std::fmod(m_platformSeconds, liftPath.back().second) < 0.5f;
                }
                if (waypoint.boardShuttle)
                {
                    return std::fmod(m_platformSeconds, shuttlePath.back().second) < 0.5f;
                }
                return true;
            }

            // Boards the lift, rides it up, down and up again, and jumps off its north edge while it rises, carrying
            // its speed; then boards the shuttle, rides it north, and walks off its west side (stuck to the floor below
            // by floorSnap, so still on the ground, with nothing carried).
            static std::vector<Waypoint> PlatformsLeg()
            {
                return {Waypoint{.at = Vec3(8.0f, 0.0f, -0.5f), .boardLift = true, .giveUp = 15.0f},
                        Waypoint{.at = Vec3(8.0f, 0.0f, -3.0f), .ride = true, .wait = 3.8f},
                        Waypoint{.at = Vec3(8.0f, 0.0f, -3.7f), .jump = true},
                        Waypoint{.at = Vec3(8.0f, 0.0f, -6.5f), .wait = 0.5f},
                        // Between the lift and the shuttle's lane, round to the shuttle's south end.
                        Waypoint{.at = Vec3(9.5f, 0.0f, -6.5f)}, Waypoint{.at = Vec3(9.5f, 0.0f, 1.0f)},
                        Waypoint{.at = Vec3(11.0f, 0.0f, 0.8f), .boardShuttle = true, .giveUp = 15.0f},
                        Waypoint{.at = Vec3(11.0f, 0.0f, -1.0f), .ride = true, .wait = 2.5f},
                        Waypoint{.at = Vec3(8.5f, 0.0f, -5.5f), .wait = 0.5f}, Waypoint{.at = start, .wait = 0.5f}};
            }

            // The route: each piece's leg in turn, over and over, each time ending with a teleport to the start.
            static const std::vector<Waypoint>& Route()
            {
                static const std::vector<Waypoint> route = [] {
                    std::vector<Waypoint> legs;
                    // The slopes and stairs first, so a smoke run's autopilot walks them.
                    for (const std::vector<Waypoint>& leg :
                         {SlopesAndStairsLeg(), WallLeg(), LowCeilingLeg(), CrouchTunnelLeg(), CrouchJumpLeg(),
                          PlatformsLeg(), PushBoxesLeg(), SeesawLeg(), PaddleLaneLeg()})
                    {
                        legs.insert(legs.end(), leg.begin(), leg.end());
                    }
                    return legs;
                }();
                return route;
            }

            // The autopilot's walk towards its next waypoint, jumping and waiting where it says.
            Vec3 AutopilotWalk(Fenrir::App& app, float dt)
            {
                const std::vector<Waypoint>& route = Route();
                const Waypoint& next = route.at(m_waypoint % route.size());
                m_onWaypoint += dt;
                Vec3 to = next.at - Fenrir::GetWorldTransform(m_character).pos;
                to.y = 0.0f;
                const bool there = Fenrir::Math::Magnitude(to) < 0.3f || (next.ride && m_waited > 0.0f);
                if (there && !Boardable(next) && m_onWaypoint < next.giveUp)
                {
                    return Vec3(0.0f);
                }
                if (!there && m_onWaypoint < next.giveUp)
                {
                    m_waited = 0.0f;
                    return Fenrir::Math::Normalized(to) * walkSpeed;
                }
                if (m_waited == 0.0f)
                {
                    m_jump = m_jump || next.jump || next.crouchJump;
                    m_crouchJump = m_crouchJump || next.crouchJump;
                    if (next.crouch != Crouch::Keep)
                    {
                        SetCrouched(app, next.crouch == Crouch::Down);
                    }
                }
                m_waited += dt;
                if (m_waited >= next.wait)
                {
                    ++m_waypoint;
                    m_waited = 0.0f;
                    m_onWaypoint = 0.0f;
                    if (m_waypoint % route.size() == 0)
                    {
                        TeleportToStart(app);
                        ResetPushBoxes();
                    }
                }
                return Vec3(0.0f);
            }

            // Game code's crouch: the Collider written once. Physics stands the character up once there is room.
            void SetCrouched(Fenrir::App& app, bool crouched)
            {
                if (crouched == m_crouched)
                {
                    return;
                }
                m_crouched = crouched;
                if (!m_mesh)
                {
                    m_character.GetComponent<Fenrir::Collider>().shape = crouched ? crouchedShape : standingShape;
                }
                app.Logger()->Info(crouched ? "Crouch" : "Stand up (once there is room)");
            }

            // A mesh Collider makes the character inactive, with one warning from physics; the capsule makes it one
            // again.
            void SwapToMesh(Fenrir::App& app, bool mesh)
            {
                m_mesh = mesh;
                Fenrir::CollisionShape& shape = m_character.GetComponent<Fenrir::Collider>().shape;
                if (mesh)
                {
                    shape = Fenrir::MeshShape{m_meshCollider};
                }
                else
                {
                    shape = m_crouched ? crouchedShape : standingShape;
                }
                app.Logger()->Info(mesh ? "M: mesh collider, the character is inactive" : "M: capsule collider again");
            }

            // The look follows the shape in use: the one asked for, or the other while the change waits for room.
            void ShowLook() const
            {
                const bool blocked = m_character.GetComponent<Fenrir::CharacterBody>().state.shapeBlocked;
                const bool crouched = blocked ? !m_crouched : m_crouched;
                const Fenrir::CapsuleShape& shape = crouched ? crouchedShape : standingShape;
                m_look.GetComponent<Fenrir::Transform>().scale =
                    Vec3(0.6f, 2.0f * (shape.halfHeight + shape.radius), 0.6f);
            }

            // Each ground change, logged with its tick, and counted for the readings.
            void NoteGroundChange(Fenrir::App& app, Fenrir::GroundState ground)
            {
                m_changes.erase(m_changes.begin(),
                                std::lower_bound(m_changes.begin(), m_changes.end(), m_tick > 60 ? m_tick - 60 : 0));
                if (ground == m_lastGround)
                {
                    return;
                }
                if (ground == Fenrir::GroundState::OnGround)
                {
                    ++m_landings;
                }
                m_changes.push_back(m_tick);
                app.Logger()->Info("Tick {}: character {} -> {}", m_tick, NameOf(m_lastGround), NameOf(ground));
                m_lastGround = ground;
            }

            // The readings in the names, shown as readouts in the demo panel.
            void ShowReadings(Fenrir::App& app) const
            {
                const Fenrir::CharacterBody& body = m_character.GetComponent<Fenrir::CharacterBody>();
                const Fenrir::CharacterState& state = body.state;
                std::string reading = std::string(NameOf(state.ground));
                if (state.groundBody.IsValid())
                {
                    reading += ": " + NameOf(state.groundBody);
                }
                reading += ", v " + Describe(body.velocity) + ", moved " + Describe(state.movedVelocity);
                if (state.carriedVelocity != Vec3(0.0f))
                {
                    reading += ", carried " + Describe(state.carriedVelocity);
                }
                reading += state.onWall ? ", on wall" : "";
                reading += state.onCeiling ? ", on ceiling" : "";
                reading += state.shapeBlocked ? ", shape blocked" : "";
                reading += body.enabled ? "" : ", disabled";
                reading += m_mesh ? ", inactive (mesh)" : "";
                reading += ", " + std::to_string(m_landings) + " landings, " + std::to_string(m_changes.size()) +
                           " ground changes/s";
                m_character.GetComponent<Fenrir::Name>().Set(reading.c_str());

                std::array<char, 64> text{};
                for (std::size_t i = 0; i < m_pushBoxes.size(); ++i)
                {
                    const Vec3 v = m_pushBoxes.at(i).GetComponent<Fenrir::RigidBody>().linearVelocity;
                    std::snprintf(text.data(), text.size(), "Push box %.0f kg: %.2f m/s",
                                  static_cast<double>(m_pushMasses.at(i)),
                                  static_cast<double>(Fenrir::Math::Magnitude(Vec3(v.x, 0.0f, v.z))));
                    m_pushBoxes.at(i).GetComponent<Fenrir::Name>().Set(text.data());
                }
                // The plank's turn about the hinge, positive with its west end down.
                const Vec3 along = Fenrir::GetWorldTransform(m_seesaw).rot * Vec3(1.0f, 0.0f, 0.0f);
                std::snprintf(text.data(), text.size(), "Seesaw: %.1f deg",
                              static_cast<double>(std::asin(along.y) * 180.0f / std::numbers::pi_v<float>));
                m_seesaw.GetComponent<Fenrir::Name>().Set(text.data());

                const Fenrir::CharacterState& second = m_second.GetComponent<Fenrir::CharacterBody>().state;
                std::string secondReading = std::string("Character 2 (") + NameOf(second.ground);
                // Not the player's name, which is its readings, and names this character while it stands on it.
                if (second.groundBody.IsValid() && second.groundBody != m_character)
                {
                    secondReading += ": " + NameOf(second.groundBody);
                }
                secondReading += m_secondWalking ? ")" : ", stopped)";
                m_second.GetComponent<Fenrir::Name>().Set(secondReading.c_str());

                std::array<std::string, 3> pushLabels;
                for (std::size_t i = 0; i < pushLabels.size(); ++i)
                {
                    pushLabels.at(i) = std::format("Push box {:.0f} kg", static_cast<double>(m_pushMasses.at(i)));
                }
                const std::array<Reading, 6> shown = {Reading{"Character", m_character},
                                                      Reading{pushLabels.at(0), m_pushBoxes.at(0)},
                                                      Reading{pushLabels.at(1), m_pushBoxes.at(1)},
                                                      Reading{pushLabels.at(2), m_pushBoxes.at(2)},
                                                      Reading{"Seesaw", m_seesaw},
                                                      Reading{"Character 2", m_second}};
                ShowReadouts(app, shown);
            }

            void LogState(Fenrir::App& app) const
            {
                const Fenrir::CharacterBody& body = m_character.GetComponent<Fenrir::CharacterBody>();
                const Fenrir::CharacterState& state = body.state;
                app.Logger()->Info(
                    "Tick {}: at {}, {} on {} ({}, at {}, normal {}, moving at {}, turning at {}), velocity {}, "
                    "moved at {}, carried {}, onWall {}, onCeiling {}, shapeBlocked {}",
                    m_tick, Describe(Fenrir::GetWorldTransform(m_character).pos), NameOf(state.ground),
                    NameOf(state.groundBody), NameOf(state.groundCollider), Describe(state.groundPoint),
                    Describe(state.groundNormal), Describe(state.groundVelocity), Describe(state.groundAngularVelocity),
                    Describe(body.velocity), Describe(state.movedVelocity), Describe(state.carriedVelocity),
                    state.onWall, state.onCeiling, state.shapeBlocked);
            }

            // A unit cube scaled to `size`, in a flat colour. Its collider, if any, is the default unit box, scaled
            // too.
            Fenrir::Entity Box(const char* boxName, const Vec3& position, const Vec3& size, const Vec3& colour)
            {
                Fenrir::Entity box = m_entities->CreateEntity();
                box.GetComponent<Fenrir::Name>().Set(boxName);
                box.GetComponent<Fenrir::Transform>() = Fenrir::Transform(position, identity, size);
                m_looks->Cube(box, colour);
                return box;
            }

            void MakeCharacter()
            {
                m_character = m_entities->CreateEntity();
                m_character.GetComponent<Fenrir::Name>().Set("Character");
                m_character.GetComponent<Fenrir::Transform>().pos = start + Vec3(0.0f, footToCentre + 0.5f, 0.0f);
                m_character.AddComponent<Fenrir::Collider>(Fenrir::Collider{standingShape});
                m_character.AddComponent<Fenrir::CharacterBody>();

                // For M: a box the character's size as triangles, which a character cannot use. Made once: physics
                // shares a collision mesh across scenes.
                if (m_meshCollider == Fenrir::CollisionMesh{})
                {
                    std::array<Vec3, 8> corners{};
                    for (std::size_t i = 0; i < corners.size(); ++i)
                    {
                        corners.at(i) = Vec3((i & 1u) ? 0.3f : -0.3f, (i & 2u) ? footToCentre : -footToCentre,
                                             (i & 4u) ? 0.3f : -0.3f);
                    }
                    static constexpr std::array<std::uint32_t, 36> triangles = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6,
                                                                                0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7,
                                                                                0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
                    m_meshCollider = m_physics->value().CreateCollisionMesh(corners, triangles);
                }

                // Its look: a child with no collider, so not part of it (ADR-0014: no compound characters).
                m_look = Box("Character look", Vec3(0.0f), Vec3(0.6f, 1.6f, 0.6f), Vec3(0.95f, 0.85f, 0.3f));
                m_character.AddChild(m_look);
            }

            static constexpr float footToCentre = 0.8f;
            static constexpr float walkSpeed = 4.0f;
            static constexpr float runSpeed = 8.0f;
            static constexpr float acceleration = 30.0f; // m/s², the most the walk changes the velocity by.
            static constexpr float jumpSpeed = 5.0f;
            static constexpr float grownScale = 1.5f;
            static constexpr Fenrir::CapsuleShape standingShape{.halfHeight = 0.5f, .radius = 0.3f};
            static constexpr Fenrir::CapsuleShape crouchedShape{.halfHeight = 0.2f, .radius = 0.3f};
            inline static const Fenrir::Math::Quat identity = Fenrir::Math::Quat(1.0f, 0.0f, 0.0f, 0.0f);
            inline static const Vec3 start = Vec3(0.0f, 0.0f, 0.0f);
            static constexpr float paddleLaneZ = 11.0f;
            static constexpr float paddleReach = 4.5f; // The paddle sweeps from x = -4.5 to 4.5.
            static constexpr float paddleSpeed = 1.5f;
            static constexpr float secondSpeed = 1.5f;
            static constexpr float ledgeTop = 3.0f;
            static constexpr float ledgeEastX = -16.0f;
            static constexpr float rampAngle = std::numbers::pi_v<float> / 6.0f;            // 30°
            static constexpr float steepAngle = 55.0f * std::numbers::pi_v<float> / 180.0f; // 55°
            static constexpr int stepCount = 10;
            static constexpr float stepRise = 0.3f;
            static constexpr float stepDepth = 0.5f;
            static constexpr float stairsFootX = -11.0f;
            static constexpr float stairsZ = -6.0f;

            std::optional<Fenrir::Physics>* m_physics;
            // Made once, for every entry: see MakeCharacter.
            Fenrir::CollisionMesh m_meshCollider;
            bool m_mesh = false;
            Fenrir::EntityList* m_entities = nullptr;
            std::optional<SceneLooks> m_looks;
            Fenrir::Entity m_character;
            Fenrir::Entity m_look;
            Fenrir::Entity m_camera;
            Fenrir::Entity m_lift;
            Fenrir::Entity m_shuttle;
            float m_platformSeconds = 0.0f;
            bool m_platformsPaused = false;
            std::array<Fenrir::Entity, 3> m_pushBoxes;
            std::array<float, 3> m_pushMasses{};
            Fenrir::Entity m_seesaw;
            Fenrir::Entity m_paddle;
            float m_paddleHeading = 1.0f;
            Fenrir::Entity m_ball;
            Fenrir::Entity m_headBox;
            Fenrir::Entity m_second;
            std::size_t m_secondCorner = 1;
            bool m_secondWalking = true;
            CharacterCamera m_followCamera;
            bool m_jump = false;
            bool m_crouchJump = false;
            bool m_crouched = false;
            bool m_grown = false;
            bool m_autopilot = false;
            std::size_t m_waypoint = 0;
            float m_onWaypoint = 0.0f;
            float m_waited = 0.0f;
            std::size_t m_tick = 0;
            Fenrir::GroundState m_lastGround = Fenrir::GroundState::InAir;
            std::size_t m_landings = 0;
            std::vector<std::size_t> m_changes;
            Fenrir::EventReader<Fenrir::ContactBegin> m_contacts;
        };
    } // namespace

    FenrirDemo::DemoScene Character(Fenrir::App& app, std::optional<Fenrir::Physics>& physics)
    {
        auto character = std::make_shared<CharacterScene>(physics);
        app.AddSequentialSystem(Fenrir::SchedulePriority::Tick,
                                [character](Fenrir::App& running) { character->Tick(running); });
        app.AddSequentialSystem(Fenrir::SchedulePriority::Update,
                                [character](Fenrir::App& running) { character->Update(running); });

        FenrirDemo::DemoScene scene;
        scene.name = SceneName;
        // A wall to the south-east, a low ceiling to the south-west, a crouch tunnel to the north, a ledge only a
        // crouch-jump clears to the north-west, a lift and a shuttle to the north-east; boxes of 1, 20 and 100 kg east
        // of the wall, a seesaw to the west, a paddle's lane to the south and past it a second character walking a
        // loop. Far west, a ledge 3 m up with a 30 degree ramp and ten 0.3 m stairs to it, and a 55 degree slope that
        // cannot be walked up.
        scene.keyRows = {{"WASD/arrows", "walk, relative to the camera"},
                         {"Shift", "run"},
                         {"Space", "jump"},
                         {"Q/E", "turn the camera"},
                         {"C", "free the camera, and snap it back"},
                         {"X", "crouch on/off"},
                         {"G", "scale the character by 1.5, and back"},
                         {"B", "throw a ball at the character (its contacts logged)"},
                         {"H", "drop a box on its head"},
                         {"T", "teleport to the start"},
                         {"1", "stopOnSlope on/off"},
                         {"2", "interpolation on/off"},
                         {"3", "pause the platforms and the paddle"},
                         {"4", "the character on/off"},
                         {"5", "stairs and ground snapping on/off"},
                         {"6", "stop or start the second character"},
                         {"M", "swap to a mesh collider (inactive), and back"},
                         {"L", "log the state"},
                         {"P", "walk the route by itself"}};
        scene.tutorial = FenrirDemo::DemoTutorial{
            .title = "Character",
            .steps = {
                {.title = "Walking",
                 .text = "WASD or the arrows walk the character, relative to the camera, and Shift runs. Q and E "
                         "turn the camera round it. Walk a step.",
                 .keys = {{"WASD/arrows", "walk"}, {"Shift", "run"}, {"Q/E", "turn the camera"}},
                 .done =
                     [](Fenrir::App& app) {
                         return AnyJustPressed(app, {Fenrir::Key::W, Fenrir::Key::A, Fenrir::Key::S, Fenrir::Key::D,
                                                     Fenrir::Key::Up, Fenrir::Key::Down, Fenrir::Key::Left,
                                                     Fenrir::Key::Right});
                     }},
                {.title = "Jumping",
                 .text = "Space jumps. The lift and the shuttle to the north-east carry the character, and a jump "
                         "off one keeps their speed. Jump.",
                 .keys = {{"Space", "jump"}},
                 .done = [](Fenrir::App& app) { return AnyJustPressed(app, {Fenrir::Key::Space}); }},
                {.title = "Crouching",
                 .text = "X crouches, and again stands up where there is room. The tunnel to the north needs a "
                         "crouch, and the ledge to the north-west a crouch in mid-jump. Crouch.",
                 .keys = {{"X", "crouch on/off"}},
                 .done = [](Fenrir::App& app) { return AnyJustPressed(app, {Fenrir::Key::X}); }},
                {.title = "Pushing",
                 .text = "East of the wall are boxes of 1, 20 and 100 kg: walk into them. The light two move, the "
                         "heavy one doesn't, and their speeds are in the Readings section. The seesaw to the west "
                         "tips under the character.",
                 .keys = {{"WASD/arrows", "walk into a box"}}}}};
        using Fenrir::Key;
        // The autopilot walks every piece while L logs the state, then stops, each key is tapped twice, and T ends it.
        scene.keys = {Key::P};
        scene.keys.insert(scene.keys.end(), 75, Key::L);
        scene.keys.push_back(Key::P);
        for (const Key key : {Key::C, Key::Space, Key::Q, Key::E, Key::LeftShift, Key::X, Key::G, Key::T, Key::Num1,
                              Key::Num2, Key::Num3, Key::Num4, Key::M, Key::B, Key::H, Key::Num5, Key::Num6})
        {
            scene.keys.insert(scene.keys.end(), {key, key});
        }
        scene.keys.push_back(Key::L);
        scene.keys.push_back(Key::T);
        scene.spawn = [character](Fenrir::App& running, Fenrir::Scene& spawned) { character->Spawn(running, spawned); };
        return scene;
    }

    FenrirDemo::DemoScene CharacterCSharp()
    {
        FenrirDemo::DemoScene scene;
        scene.name = "Character (C#)";
        // A character body built and driven by C#: a slide ramp to the west, ice to the east, a crouch tunnel to the
        // south, a trigger pad to the south-west, a lift to the north-east, and to the north a ghost pane the character
        // passes through and a test wall. Its readings are a Razor panel (scripts/ReadingsPanel.razor).
        scene.keyRows = {{"WASD/arrows", "walk, relative to the camera"},
                         {"Shift", "run"},
                         {"Space", "jump"},
                         {"Q/E", "turn the camera"},
                         {"C", "free the camera, and snap it back"},
                         {"X", "crouch on/off"},
                         {"F", "dash 8 m ahead (MoveCast)"},
                         {"K", "put the character half into the test wall and push it out"},
                         {"T", "teleport to the start"},
                         {"1", "StopOnSlope on/off (off at the start)"},
                         {"L", "log the state"},
                         {"P", "walk the route by itself"}};
        scene.razorPanel = "character-csharp-readings";
        using Fenrir::Key;
        // The autopilot walks the whole route while L logs the state, then stops, each key is tapped twice (T last, so
        // F dashes from the start, through the ghost pane to the test wall), F and K once, and T ends it.
        scene.keys = {Key::P};
        scene.keys.insert(scene.keys.end(), 40, Key::L);
        scene.keys.push_back(Key::P);
        for (const Key key : {Key::C, Key::Space, Key::Q, Key::E, Key::LeftShift, Key::X, Key::Num1, Key::T})
        {
            scene.keys.insert(scene.keys.end(), {key, key});
        }
        scene.keys.insert(scene.keys.end(), {Key::F, Key::K, Key::L, Key::T});
        scene.csharpScene = CharacterCSharpScene;
        return scene;
    }
} // namespace PhysicsDemo
