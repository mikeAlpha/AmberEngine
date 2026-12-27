#include "../src/ProtocolAI.h"
#include "../src/ProtocolFeedback.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

static void Require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

int main()
{
    try
    {
        Protocol::Obstacle wall;
        wall.bounds.min = {-1, 0, -3};
        wall.bounds.max = {1, 3, 3};
        const std::vector<Protocol::Obstacle> obstacles{wall};
        Require(!Protocol::HasLineOfSight({-4,1,0}, {4,1,0}, obstacles),
                "Wall did not block sight");
        Require(Protocol::HasLineOfSight({-4,1,5}, {4,1,5}, obstacles),
                "Clear sight incorrectly blocked");
        NavigationMesh navigation;

        std::vector<Protocol::Soldier> soldiers(2);
        soldiers[0].position = {-4,0,0};
        soldiers[1].position = {-13,0,0};
        for (auto& soldier : soldiers)
            soldier.patrol[0] = soldier.patrol[1] = soldier.position;
        Protocol::Noise noise{true, {-7.5f,0,0}, 4, "sprinting"};
        Protocol::UpdateSoldiers(soldiers, {25,0,25}, false, 0.1f, noise, obstacles, navigation);
        Require(soldiers[0].state == Protocol::State::Investigate, "Sound was not investigated");
        Require(glm::length(soldiers[0].clue - noise.position) > 0.5f,
                "Sound exposed the exact player position");
        Require(soldiers[1].state == Protocol::State::Investigate &&
                soldiers[1].source == "squad sound report", "Squad did not share the clue");
        for (int step = 0; step < 300; ++step)
            Protocol::UpdateSoldiers(soldiers, {30,0,30}, false, 0.1f, {}, obstacles, navigation);
        Require(soldiers[0].state == Protocol::State::Patrol &&
                soldiers[1].state == Protocol::State::Patrol, "Search did not terminate");

        std::vector<Protocol::Soldier> guard(1);
        guard[0].position = {-4,0,0};
        guard[0].facing = {1,0,0};
        guard[0].patrol[0] = guard[0].patrol[1] = guard[0].position;
        for (int step = 0; step < 10; ++step)
            Protocol::UpdateSoldiers(guard, {-2,0,0}, false, 0.1f, {}, obstacles, navigation);
        Require(guard[0].state == Protocol::State::Combat, "Visible player was not detected");
        const glm::vec3 lastSeen = guard[0].clue;
        for (int step = 0; step < 12; ++step)
            Protocol::UpdateSoldiers(guard, {4,0,0}, false, 0.1f, {}, obstacles, navigation);
        Require(guard[0].state == Protocol::State::Search, "Lost sight did not start search");
        Require(glm::length(guard[0].clue - lastSeen) < 0.01f,
                "Hidden player position leaked into enemy memory");
        for (int step = 0; step < 300; ++step)
            Protocol::UpdateSoldiers(guard, {30,0,30}, false, 0.1f, {}, obstacles, navigation);
        Require(guard[0].state == Protocol::State::Patrol, "Visual search did not terminate");

        Protocol::Soldier shooter;
        shooter.position = {-4, 0, 0};
        shooter.facing = {1, 0, 0};
        shooter.state = Protocol::State::Combat;
        shooter.suspicion = 1;
        shooter.shotCooldown = 0;
        std::vector<Protocol::Soldier> combatants{shooter};
        int damage = Protocol::UpdateSoldiers(combatants, {-2,0,0}, false, 0.01f, {}, obstacles, navigation);
        Require(damage == 10 && combatants[0].muzzleFlash > 0,
                "A successful enemy shot did not trigger a muzzle flash");
        damage = Protocol::UpdateSoldiers(combatants, {-2,0,0}, false, 0.2f, {}, obstacles, navigation);
        Require(damage == 0 && combatants[0].muzzleFlash == 0,
                "Muzzle flash did not expire or cooldown changed");
        combatants[0].shotCooldown = 0;
        damage = Protocol::UpdateSoldiers(combatants, {4,0,0}, false, 0.01f, {}, obstacles, navigation);
        Require(damage == 0 && combatants[0].muzzleFlash == 0,
                "Occluded enemy fired through a wall");

        Protocol::PlayerFeedback feedback;
        feedback.Hit(false, 1.6f);
        Require(feedback.hitTime == Protocol::PlayerFeedback::HitDuration && !feedback.dying,
                "Player hit feedback did not start");
        feedback.Update(0.3f);
        feedback.Hit(true, 0.95f);
        Require(feedback.dying && feedback.hitTime == Protocol::PlayerFeedback::HitDuration &&
                feedback.fallStartHeight == 0.95f && feedback.FallProgress() == 0,
                "Lethal hit did not restart feedback from the current eye height");
        feedback.Update(Protocol::PlayerFeedback::FallDuration / 2);
        Require(std::abs(feedback.FallProgress() - 0.5f) < 0.001f,
                "Death fall did not progress smoothly");
        feedback.Update(Protocol::PlayerFeedback::FallDuration);
        Require(feedback.hitTime == 0 && feedback.FallProgress() == 1,
                "Death fall or hit fade did not finish");
        feedback = {};
        Require(!feedback.dying && feedback.hitTime == 0 && feedback.FallProgress() == 0,
                "Restart did not reset player feedback");
        std::cout << "Protocol AI tests passed.\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "Protocol AI tests failed: " << error.what() << '\n';
        return 1;
    }
}
