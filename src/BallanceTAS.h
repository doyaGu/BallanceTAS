#pragma once

#include <memory>

#include <BML/Engine.hpp>

#include "ConfigService.h"
#include "ExplosionPolicy.h"
#include "HookManager.h"

// Forward-declare the core engine to avoid including its full header here.
// This reduces compile times and keeps dependencies clean.
class EventBus;
class GameInterface;
class HookManager;
class TASEngine;
class UIManager;
class BMLLogSink;
class PlayerHostBridge;

/**
 * @class BallanceTAS
 * @brief The main BML Mod class for the BallanceTAS framework.
 *
 * This class serves as the entry point for the BML loader. It is responsible for:
 * 1. Initializing and shutting down the core TASEngine and UIManager.
 * 2. Handling BML configuration properties.
 * 3. Receiving game lifecycle events from BML (e.g., OnStartLevel) and
 *    forwarding them to the appropriate systems within the framework.
 * 4. Driving the core engine's Tick() and UI Render() methods every frame.
 * 5. Coordinating between TAS logic and UI systems.
 */
class BallanceTAS final : public BML::Mod::Instance {
public:
    BallanceTAS();
    ~BallanceTAS() override;
    static BML::Mod::Definition Define();

    // Core lifecycle methods
    void OnLoad(const BML::Mod::Context &) override;
    void OnUnload(const BML::Mod::Context &) override;

    // Per-frame processing
    void OnProcess(const BML::Mod::Context &) override;

    // Configuration handling
    void OnModifyConfig(const BML::Mod::Context &, const BML::Mod::ConfigEvent &event) override;
    void OnLoadObject(const BML::Mod::Context &, const BML::Mod::LoadObjectEvent &event) override;
    void OnLoadScript(const BML::Mod::Context &, const BML::Mod::LoadScriptEvent &event) override;

    //================================================================
    // Game Event Forwarding
    //================================================================

    void OnPreStartMenu(const BML::Mod::Context &) override;
    void OnPostStartMenu(const BML::Mod::Context &) override;

    void OnExitGame(const BML::Mod::Context &) override;

    void OnPreLoadLevel(const BML::Mod::Context &) override;
    void OnPostLoadLevel(const BML::Mod::Context &) override;

    void OnStartLevel(const BML::Mod::Context &) override;

    void OnPreResetLevel(const BML::Mod::Context &) override;
    void OnPostResetLevel(const BML::Mod::Context &) override;

    void OnPauseLevel(const BML::Mod::Context &) override;
    void OnUnpauseLevel(const BML::Mod::Context &) override;

    void OnPreExitLevel(const BML::Mod::Context &) override;
    void OnPostExitLevel(const BML::Mod::Context &) override;

    void OnPreNextLevel(const BML::Mod::Context &) override;
    void OnPostNextLevel(const BML::Mod::Context &) override;

    void OnDead(const BML::Mod::Context &) override;

    void OnPreEndLevel(const BML::Mod::Context &) override;
    void OnPostEndLevel(const BML::Mod::Context &) override;

    void OnCounterActive(const BML::Mod::Context &) override;
    void OnCounterInactive(const BML::Mod::Context &) override;

    void OnBallNavActive(const BML::Mod::Context &) override;
    void OnBallNavInactive(const BML::Mod::Context &) override;

    void OnCamNavActive(const BML::Mod::Context &) override;
    void OnCamNavInactive(const BML::Mod::Context &) override;

    void OnBallOff(const BML::Mod::Context &) override;

    void OnPreCheckpointReached(const BML::Mod::Context &) override;
    void OnPostCheckpointReached(const BML::Mod::Context &) override;

    void OnLevelFinish(const BML::Mod::Context &) override;

    void OnGameOver(const BML::Mod::Context &) override;

    void OnExtraPoint(const BML::Mod::Context &) override;

    void OnPreSubLife(const BML::Mod::Context &) override;
    void OnPostSubLife(const BML::Mod::Context &) override;

    void OnPreLifeUp(const BML::Mod::Context &) override;
    void OnPostLifeUp(const BML::Mod::Context &) override;

    //================================================================
    // Public Accessors
    //================================================================

    const BML::Mod::Context &GetModContext() const { return m_Context; }
    CKContext *GetCKContext() const { return m_CKContext; }
    UIManager *GetUIManager() const { return m_UIManager.get(); }
    TASEngine *GetEngine() const { return m_Engine.get(); }
    EventBus *GetEventBus() const { return m_EventBus.get(); }
    HookManager *GetHookManager() const { return m_HookManager.get(); }
    ConfigService &GetConfigService() { return m_ConfigService; }

    //================================================================
    // UI Coordination Methods
    //================================================================

    /**
     * @brief Sets OSD visibility (called via config changes).
     * @param visible Whether the OSD should be visible.
     */
    void SetOSDVisible(bool visible);

    /**
     * @brief Updates OSD panel configuration based on config changes.
     */
    void UpdateOSDPanelConfig();

    /**
     * @brief Skips rendering for a specified number of ticks.
     * @param ticks The number of ticks to skip rendering for.
     */
    void SkipRenderingForTicks(size_t ticks);

private:
    /**
     * @brief Initializes the game hooks for TAS functionality.
     * Called during framework initialization.
     * @return True if hooks were initialized successfully.
     */
    bool InitializeGameHooks();

    /**
     * @brief Disables the game hooks for TAS functionality.
     * Called during framework shutdown.
     */
    void DisableGameHooks();
    void ApplyIdleScriptInput(CKInputManager *inputManager);

    /**
     * @brief Initializes the TASEngine and UIManager and all their subsystems.
     * This is called from OnLoad or when the mod is enabled via config.
     */
    bool Initialize();

    /**
     * @brief Shuts down and cleans up the TASEngine and UIManager.
     * This is called from OnUnload or when the mod is disabled.
     */
    void Shutdown();

    void OnMenuStart();

    // Picks up projects added, removed or edited while the game runs.
    void PollProjects();
    // TAS.SkipRenderUntilFrame: no rendering until playback reaches that frame.
    void SkipRenderingToConfiguredFrame();

    std::unique_ptr<GameInterface> m_GameInterface;

    // Event bus for decoupled communication between components.
    std::unique_ptr<EventBus> m_EventBus;

    // Hook manager owns the shared callback dispatchers for the mod lifetime.
    std::unique_ptr<HookManager> m_HookManager;

    // The single, top-level instance of the TAS framework's core engine.
    std::unique_ptr<TASEngine> m_Engine;

    // Optional same-process bridge to the dedicated TAS Player host.
    std::unique_ptr<PlayerHostBridge> m_PlayerHostBridge;

    // UI Manager for all TAS-related user interface components.
    std::unique_ptr<UIManager> m_UIManager;

    bool m_Initialized = false;
    bool m_GameHooksEnabled = false;
    // Whether the game's ball and camera control are on (BallNav / CamNav messages).
    bool m_BallNavActive = false;
    bool m_CamNavActive = false;

    // Applies script keys outside TAS playback, so global scripts can drive menus.
    ScopedCallback m_IdleScriptInputGuard;
    size_t m_SkipRenderingCount = 0;
    size_t m_ProjectPollFrames = 0;
    size_t m_ProjectChoicesGeneration = 0;

    BML::Mod::Context m_Context;
    CKContext *m_CKContext = nullptr;

    // Owns the BML->ILogSink adapter so its lifetime exceeds Log::Shutdown
    std::unique_ptr<BMLLogSink> m_LogSink;

    BML_ObjectRef m_Level01{};
    BML_ObjectRef m_ExitStart{};

    // Holds BML configuration handles.
    ConfigService m_ConfigService;
    ExplosionPolicy m_ExplosionPolicy;
};
