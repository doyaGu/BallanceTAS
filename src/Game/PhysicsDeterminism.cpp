#include "PhysicsDeterminism.h"

#include <float.h>

#include "CKBaseManager.h"

#include "Hook.h"
#include "Logger.h"

namespace {
    constexpr unsigned int kFpuMask = _MCW_PC | _MCW_RC;
    constexpr uint32_t kMaxLoggedChanges = 20;

    bool g_SimulationActive = false;
    uint32_t g_Changes = 0;

    class IpionPostProcessHook : public CKBaseManager {
    public:
        using MethodType = decltype(&CKBaseManager::PostProcess);

        CKERROR Detour() {
            PhysicsDeterminism::EnsureSimulationPrecision();
            return s_Hook.InvokeMethodOriginal(this);
        }

        static Hook<MethodType> s_Hook;
    };

    Hook<IpionPostProcessHook::MethodType> IpionPostProcessHook::s_Hook;
}

namespace PhysicsDeterminism {
    bool EnableSimulationPrecisionHook(CKBaseManager *ipionManager) {
        if (!ipionManager) return false;
        if (IpionPostProcessHook::s_Hook.GetOriginal()) return true;

        // CKBaseManager vtable: PreProcess is slot 5, PostProcess slot 6
        // (verified against ??_7CKIpionManager@@6B@ in physics_RT.dll).
        void **vtable = *reinterpret_cast<void ***>(ipionManager);
        auto postProcess = *reinterpret_cast<IpionPostProcessHook::MethodType *>(&vtable[6]);
        return IpionPostProcessHook::s_Hook.Enable(postProcess, &IpionPostProcessHook::Detour);
    }

    void DisableSimulationPrecisionHook() {
        IpionPostProcessHook::s_Hook.Disable();
        g_SimulationActive = false;
    }

    void EnsureSimulationPrecision() {
        if (!g_SimulationActive) return;

        // Window and device events can leave the game thread in single precision.
        // Only change x87 precision and rounding, leaving SSE and exception masks intact.
        constexpr unsigned int simulationMode = _PC_64 | _RC_NEAR;
        unsigned int x87 = 0;
        __control87_2(0, 0, &x87, nullptr);
        if ((x87 & kFpuMask) == simulationMode) return;

        const unsigned int previous = x87 & kFpuMask;
        __control87_2(simulationMode, kFpuMask, &x87, nullptr);
        if (++g_Changes <= kMaxLoggedChanges) {
            Log::Warn("Restored TAS x87 precision and rounding from 0x%X.", previous);
        }
    }

    void SetSimulationPrecisionActive(bool enabled) {
        if (g_SimulationActive && !enabled) {
            if (g_Changes > 0) {
                Log::Info("Restored x87 precision and rounding %u time(s) during the TAS.", g_Changes);
            }
            g_Changes = 0;
        }
        g_SimulationActive = enabled;
    }
}
