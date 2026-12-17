#pragma once

#include <cstdint>

class CKBaseManager;

/**
 * @brief IVP physics determinism support for physics_RT.dll.
 *
 * - PhysicsLevelBaseline: state restored at every TAS level load (see TASEngine::Start).
 * - Keep level scripts and physics at the same x87 precision during TAS playback.
 */
namespace PhysicsDeterminism {
    /**
     * Physics state that survives leaving a level. The IVP environment is not
     * rebuilt between levels, so a later level load inherits the previous
     * level's time factor (the level script raises it from 1x to 2x during
     * loading), freeze-check countdown and seed. That shifts the PSI phase and
     * made re-entered levels replay one frame late.
     */
    struct PhysicsLevelBaseline {
        float timeFactor = 0.0f;       // CKIpionManager::m_PhysicsTimeFactor
        short nextMovementCheck = 0;   // IVP_Environment::next_movement_check
        int32_t randomSeed = 0;        // IVP_RAND_SEED
    };

    /// Hook CKIpionManager::PostProcess. Call once after MinHook is initialized.
    bool EnableSimulationPrecisionHook(CKBaseManager *ipionManager);
    void DisableSimulationPrecisionHook();

    /// Apply the simulation mode before level scripts and physics run.
    void EnsureSimulationPrecision();
    void SetSimulationPrecisionActive(bool enabled);
}
