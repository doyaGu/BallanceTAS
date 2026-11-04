#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "ContextIdentity.h"
#include "TASProject.h"

class TASEngine;

/**
 * @class StartupProjectManager
 * @brief Manages startup script loading and execution for whole-process gameplay.
 *
 * Global script projects run in the global context when their trigger is "startup".
 * A configured record or level-script project is armed for playback instead, and the
 * configured level (or the project's own level) is then entered from the menu.
 */
class StartupProjectManager {
public:
    explicit StartupProjectManager(TASEngine *engine);
    ~StartupProjectManager();

    // Non-copyable, non-movable
    StartupProjectManager(const StartupProjectManager &) = delete;
    StartupProjectManager &operator=(const StartupProjectManager &) = delete;

    /**
     * @brief Initializes the startup project manager.
     * @return True if initialization succeeded, false otherwise.
     */
    bool Initialize();

    /**
     * @brief Shuts down the startup project manager.
     */
    void Shutdown();

    /**
     * @brief Sets the startup project by name.
     * @param projectName The name of the project to set as startup.
     * @return True if the project was found and set, false otherwise.
     */
    bool SetStartupProject(const std::string &projectName);

    /**
     * @brief Gets the current startup project.
     * @return Pointer to the current startup project, or nullptr if none is set.
     */
    TASProject *GetStartupProject() const { return m_StartupProject.get(); }

    /**
     * @brief Checks if a startup project is configured and ready.
     * @return True if a startup project is available and ready to execute.
     */
    bool HasStartupProject() const { return m_StartupProject && m_StartupProject->IsReadyForExecution(); }

    /**
     * @brief Checks if startup script execution is enabled.
     * @return True if startup scripts are enabled.
     */
    bool IsStartupEnabled() const { return m_StartupEnabled; }

    /**
     * @brief Enables or disables startup script functionality.
     * @param enabled True to enable startup scripts, false to disable.
     */
    void SetStartupEnabled(bool enabled) { m_StartupEnabled = enabled; }

    /**
     * @brief Gets the configured startup project name.
     * @return The configured startup project name.
     */
    const std::string &GetStartupProjectName() const { return m_StartupProjectName; }

    /**
     * @brief Checks if auto-loading is enabled.
     * @return True if auto-loading startup scripts is enabled.
     */
    bool IsAutoLoadEnabled() const { return m_AutoLoadEnabled; }

    /**
     * @brief Enables or disables auto-loading of startup scripts.
     * @param enabled True to enable auto-loading, false to disable.
     */
    void SetAutoLoadEnabled(bool enabled) { m_AutoLoadEnabled = enabled; }

    /**
     * @brief Sets the level to enter once the startup project is running or armed.
     * @param level "" for none, or a level name LevelNames::Parse accepts.
     */
    void SetStartupLevel(const std::string &level) { m_StartupLevelName = level; }

    /**
     * @brief Drives the deferred startup steps (arming a replay, entering the level).
     * Call once per frame.
     */
    void Tick();

    /**
     * @brief Attempts to load and execute the startup script.
     * @return True if the startup script was successfully loaded and started, false otherwise.
     */
    bool LoadAndExecuteStartupScript();

    /**
     * @brief Should be called when game starts to trigger startup script execution.
     */
    void OnGameStart();

    /**
     * @brief Should be called when entering main menu.
     */
    void OnEnterMainMenu();

    /**
     * @brief Should be called when entering a level.
     * @param levelName The name of the level being entered.
     */
    void OnEnterLevel(const std::string &levelName);

    /**
     * @brief Refreshes the startup project from the configured name.
     * Call this when the project list might have changed.
     * @return True if the startup project was successfully refreshed.
     */
    bool RefreshStartupProject();

    /**
     * @brief Gets a list of all available global projects.
     * @return Vector of global project names.
     */
    std::vector<std::string> GetAvailableGlobalProjects() const;

    /**
     * @brief Checks whether a project can execute in a startup manager context.
     */
    static bool IsProjectEligibleForContext(const TASProject &project,
                                            const std::string &context,
                                            const std::string &levelName = "");

    /**
     * @brief Selects the project to execute for a context.
     *
     * If configuredName is empty, the first eligible project in the discovered project
     * order is selected. If configuredName is set, only that named project may run.
     */
    static TASProject *SelectProjectForContext(const std::vector<std::unique_ptr<TASProject>> &projects,
                                               const std::string &configuredName,
                                               const std::string &context,
                                               const std::string &levelName = "");

private:
    /**
     * @brief Loads the startup project from the configured name.
     * @return True if the project was successfully loaded, false otherwise.
     */
    bool LoadStartupProject();

    bool LoadProjectForContext(const std::string &context, const std::string &levelName = "");

    /**
     * @brief Executes the current startup project if it's appropriate for the current context.
     * @param context The current execution context ("startup", "menu", or "level").
     * @param levelName The current level name (only used for "level" context).
     * @return True if the startup project was executed, false otherwise.
     */
    bool ExecuteStartupProjectIfAppropriate(const std::string &context, const std::string &levelName = "");

    void WarnUnusableStartupProject(const std::vector<std::unique_ptr<TASProject>> &projects) const;

    /// The configured project when it should be replayed (a record or a level script).
    TASProject *FindReplayProject() const;
    void ScheduleLevel(int projectLevel);
    void TickArm();
    void TickLoadLevel();
    void BeginLevelLoad();

    enum class PendingStep { None, Arm, WaitArmed, LoadLevel };
    PendingStep m_PendingStep = PendingStep::None;
    std::string m_StartupLevelName;
    std::string m_ReplayProjectName;
    int m_LevelToLoad = 0;
    int m_PendingFrames = 0;
    std::chrono::steady_clock::time_point m_LoadDeadline;

    TASEngine *m_Engine;
    std::unique_ptr<TASProject> m_StartupProject;
    std::string m_StartupProjectName;
    bool m_StartupEnabled = false;
    bool m_AutoLoadEnabled = false;
    bool m_Initialized = false;
    bool m_HasExecutedStartup = false; // Prevent multiple executions
};

inline bool StartupProjectManager::IsProjectEligibleForContext(const TASProject &project,
                                                               const std::string &context,
                                                               const std::string &levelName) {
    if (!project.IsValid() || !project.IsScriptProject() || !project.IsGlobalProject()) {
        return false;
    }

    if (project.GetExecutionTrigger() != context) {
        return false;
    }

    if (context == "level" && !project.GetTargetLevel().empty()) {
        const std::string expectedLevel = tas::context::ResolveLevelKey(
            project.GetTargetLevel(), "", 0);
        const std::string actualLevel = tas::context::ResolveLevelKey("", levelName, 0);
        if (!expectedLevel.empty() && expectedLevel != actualLevel) {
            return false;
        }
    }

    return true;
}

inline TASProject *StartupProjectManager::SelectProjectForContext(
    const std::vector<std::unique_ptr<TASProject>> &projects,
    const std::string &configuredName,
    const std::string &context,
    const std::string &levelName) {
    for (const auto &project : projects) {
        if (!project) {
            continue;
        }
        if (!configuredName.empty() && project->GetName() != configuredName) {
            continue;
        }
        if (IsProjectEligibleForContext(*project, context, levelName)) {
            return project.get();
        }
        if (!configuredName.empty()) {
            return nullptr;
        }
    }

    return nullptr;
}
