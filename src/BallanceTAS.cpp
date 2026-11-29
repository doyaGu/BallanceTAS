#include "BallanceTAS.h"

#include <algorithm>
#include <cstring>

#include <BML/Bui/ImGui.hpp>
#include <BML/UI.h>
#include <BML/ScriptHelper.h>

#include "physics_RT.h"
#include "TASHook.h"
#include "PhysicsDeterminism.h"
#include "TASEngine.h"
#include "InGameOSD.h"
#include "Recorder.h"
#include "GameInterface.h"
#include "ServiceContainer.h"
#include "ScriptContextManager.h"
#include "StartupProjectManager.h"
#include "ProjectManager.h"
#include "PlaybackService.h"
#include "TASProject.h"
#include "UIManager.h"
#include "Logger.h"
#include "BMLLogSink.h"
#include "EventBus.h"
#include "GameEvents.h"
#include "HookManager.h"
#include "InputSystem.h"
#include "ScriptContext.h"
#include "HarnessRuntime.h"
#include "PlayerHostBridge.h"

template <typename Event>
static void PublishEngineEvent(BallanceTAS *mod, const Event &event) {
    if (!mod) {
        return;
    }

    auto *engine = mod->GetEngine();
    auto *eventBus = mod->GetEventBus();
    if (engine && eventBus && !engine->IsShuttingDown()) {
        eventBus->Publish(event);
    }
}

BML_DEFINE_MOD(BallanceTAS, BallanceTAS::Define)

BML::Mod::Definition BallanceTAS::Define() {
    return {"BallanceTAS", "Ballance TAS", "2.0.0-beta.1", "Ballance TAS Community",
            "A tool-assisted speedrun framework for Ballance.", BML_VERSION, {}};
}

BallanceTAS::BallanceTAS() = default;

BallanceTAS::~BallanceTAS() {
    // Ensure shutdown is called even if OnUnload isn't (e.g., forceful exit)
    if (m_Initialized) {
        Shutdown();
    }

    // Shutdown global logger system (safe to call multiple times)
    Log::Shutdown();

}

void BallanceTAS::OnLoad(const BML::Mod::Context &context) {
    m_Context = context;
    m_CKContext = BML::Engine::BorrowContext(context).Take();
    // Initialize global logger system via the BML adapter
    m_LogSink = std::make_unique<BMLLogSink>(context);
    Log::Initialize(m_LogSink.get());

    // --- 1. Initialize Configuration ---
    m_ConfigService.RegisterProperties(context.Config());

    InitPhysicsAddresses();

    // Initialize MinHook
    MH_STATUS status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        Log::Error("MinHook failed to initialize: %s", MH_StatusToString(status));
    }

    m_EventBus = std::make_unique<EventBus>();
    m_HookManager = std::make_unique<HookManager>();

    if (!InitializeGameHooks()) {
        Log::Error("Failed to initialize shared game hooks.");
    }

    // --- 2. Initialize TAS Framework if enabled ---
    if (m_ConfigService.IsEnabled() || HarnessRuntime::IsRequested() || PlayerHostBridge::IsRequested()) {
        if (!Initialize()) {
            Log::Error("Failed to initialize BallanceTAS framework.");
            // Framework is disabled due to initialization failure
        }
    }
}

void BallanceTAS::OnUnload(const BML::Mod::Context &) {
    Shutdown();
    m_ExplosionPolicy.Forget();

    DisableGameHooks();
    m_HookManager.reset();
    m_EventBus.reset();

    MH_Uninitialize();

    // Shutdown global logger system
    Log::Shutdown();
}

void BallanceTAS::OnModifyConfig(const BML::Mod::Context &, const BML::Mod::ConfigEvent &event) {
    if (event.ModId != "BallanceTAS") return;
    const auto category = event.Category;
    const auto key = event.Key;
    // Notify ConfigService (publishes ConfigChangedEvent on the EventBus).
    m_ConfigService.OnPropertyChanged(event);

    // Handle enable/disable toggle directly since it controls initialization lifecycle.
    if (std::string_view(category) == "TAS" && std::string_view(key) == "Enable") {
        if (m_ConfigService.IsEnabled() && !m_Initialized) {
            Log::Info("BallanceTAS framework enabled.");
            if (!Initialize()) {
                Log::Error("Failed to enable BallanceTAS framework.");
            }
        } else if (!m_ConfigService.IsEnabled() && m_Initialized) {
            Log::Info("BallanceTAS framework disabled.");
            Shutdown();
        }
        return;
    }

    if (!m_Initialized) return;

    // Sync settings that need direct forwarding to subsystems.
    if (std::string_view(category) == "TAS") {
        if (m_Engine) {
            m_Engine->SetValidationEnabled(m_ConfigService.IsValidation());
            m_Engine->SetAutoRestartEnabled(m_ConfigService.IsAutoRestart());
            m_Engine->SetPreserveLevelHistory(m_ConfigService.PreserveLevelHistory());
        }
    } else if (std::string_view(category) == "Recording") {
        if (auto *recorder = m_Engine ? m_Engine->GetServiceProvider().Resolve<Recorder>() : nullptr) {
            recorder->SetMaxFrames(m_ConfigService.GetMaxFrames());
        }
    } else if (std::string_view(category) == "Hotkeys") {
        if (m_UIManager) {
            m_UIManager->SetStopHotkey(m_ConfigService.GetStopKey());
        }
    } else if (std::string_view(category) == "OSD") {
        SetOSDVisible(m_ConfigService.IsOSDVisible());
        UpdateOSDPanelConfig();
    }
}

void BallanceTAS::OnLoadObject(const BML::Mod::Context &context, const BML::Mod::LoadObjectEvent &event) {
    std::string filename(event.Filename);
    std::replace(filename.begin(), filename.end(), '\\', '/');
    if (m_Initialized && m_Engine) {
        if (filename.ends_with("3D Entities/Gameplay.nmo")) {
            m_Engine->GetGameInterface()->AcquireGameplayInfo();
        }

        if (event.IsMap) {
            std::string mapName = filename;
            mapName = mapName.substr(mapName.find_last_of('/') + 1);
            mapName = mapName.substr(0, mapName.find_last_of('.'));
            m_Engine->GetGameInterface()->SetMapName(mapName);
        }
    }

    if (filename.ends_with("3D Entities/Menu.nmo")) {
        m_Level01 = {};
        m_ExitStart = {};
        auto *button = BML::Engine::FindObjectByName<CK2dEntity>(*m_CKContext, "M_Start_But_01");
        auto *menu = BML::Engine::FindObjectByName<CKBehavior>(*m_CKContext, "Menu_Start");
        if (auto ref = BML::Engine::ReferenceObject(context, button))
            m_Level01 = ref.Value();
        if (auto ref = BML::Engine::ReferenceObject(context, ScriptHelper::FindFirstBB(menu, "Exit")))
            m_ExitStart = ref.Value();
    }
}

void BallanceTAS::OnLoadScript(const BML::Mod::Context &context, const BML::Mod::LoadScriptEvent &event) {
    auto borrowed = BML::Engine::BorrowObject<CKBehavior>(context, event.Script);
    if (!borrowed) return;
    auto *script = borrowed.Value();
    m_ExplosionPolicy.Register(script);
    if (m_Initialized && m_Engine) {
        if (!strcmp(script->GetName(), "Gameplay_Ingame")) {
            for (int i = 0; i < script->GetLocalParameterCount(); ++i) {
                CKParameter *param = script->GetLocalParameter(i);
                if (!strcmp(param->GetName(), "ActiveBall")) {
                    m_Engine->GetGameInterface()->SetActiveBall(param);
                    break;
                }
            }
        }
    }
}

bool BallanceTAS::InitializeGameHooks() {
    if (m_GameHooksEnabled) {
        Log::Warn("Game hooks already enabled.");
        return true;
    }

    Log::Info("Enabling game hooks...");

    CKContext *context = m_CKContext;
    if (!context) {
        Log::Error("Could not get CKContext to find managers.");
        return false;
    }

    if (!m_HookManager) {
        Log::Error("HookManager is not available.");
        return false;
    }

    bool success = true;

    try {
        auto *timeManager = (CKTimeManager *) context->GetManagerByGuid(TIME_MANAGER_GUID);
        if (!timeManager || !m_HookManager->EnableTimeManagerHook(timeManager)) {
            Log::Error("Failed to enable TimeManager hook.");
            success = false;
        } else {
            Log::Info("TimeManager hook enabled.");
        }

        auto *inputManager = (CKInputManager *) context->GetManagerByGuid(INPUT_MANAGER_GUID);
        if (!inputManager || !m_HookManager->EnableInputManagerHook(inputManager)) {
            Log::Error("Failed to enable InputManager hook.");
            success = false;
        } else {
            Log::Info("InputManager hook enabled.");
            m_IdleScriptInputGuard = m_HookManager->RegisterPostInputCallback(
                [this](CKInputManager *im) { ApplyIdleScriptInput(im); });
        }

        auto *ipionManager = context->GetManagerByGuid(CKGUID(0x6bed328b, 0x141f5148));
        if (!ipionManager || !PhysicsDeterminism::EnableFpuMonitor(ipionManager)) {
            // Not fatal: only diagnostics are lost.
            Log::Warn("Failed to enable physics FPU monitor.");
        } else {
            Log::Info("Physics FPU monitor enabled.");
        }
    } catch (const std::exception &e) {
        Log::Error("Exception enabling hooks: %s", e.what());
        success = false;
    }

    if (success) {
        m_GameHooksEnabled = true;
        Log::Info("Game hooks enabled successfully.");
    } else {
        // Cleanup partial success
        DisableGameHooks();
    }

    return success;
}

void BallanceTAS::ApplyIdleScriptInput(CKInputManager *inputManager) {
    // Only when no TAS is armed or running: PlaybackService owns the keyboard (and the played
    // script's key timing) from the moment a playback is armed, and recordings must stay pure.
    if (!inputManager || !m_Engine || !m_Engine->IsIdle()) {
        return;
    }
    auto *contexts = m_Engine->GetServiceProvider().Resolve<ScriptContextManager>();
    if (!contexts) {
        return;
    }

    std::vector<InputSystem *> inputs;
    for (const auto &context : contexts->GetContextsByPriority()) {
        if (context && context->IsExecuting()) {
            InputSystem *input = context->GetInputSystem();
            if (input && input->IsEnabled()) {
                inputs.push_back(input);
            }
        }
    }
    if (!inputs.empty()) {
        InputSystem::OverlayMergedOnKeyboardState(m_Engine->GetCurrentTick(), inputs,
                                                  inputManager->GetKeyboardState());
    }
}

void BallanceTAS::DisableGameHooks() {
    if (!m_GameHooksEnabled) return;

    Log::Info("Disabling game hooks...");

    try {
        m_IdleScriptInputGuard.Reset();
        if (m_HookManager) {
            m_HookManager->DisableAll();
        }
        PhysicsDeterminism::DisableFpuMonitor();

        Log::Info("Game hooks disabled.");
    } catch (const std::exception &e) {
        Log::Error("Exception disabling hooks: %s", e.what());
    }

    m_GameHooksEnabled = false;
}

bool BallanceTAS::Initialize() {
    if (m_Initialized) {
        Log::Warn("BallanceTAS framework already initialized.");
        return true;
    }

    Log::Info("Initializing BallanceTAS framework...");

    try {
        if (!m_GameHooksEnabled || !m_EventBus || !m_HookManager) {
            throw std::runtime_error("Shared runtime infrastructure is not available.");
        }

        m_GameInterface = std::make_unique<GameInterface>(this);

        // Initialize TAS Engine
        m_Engine = std::make_unique<TASEngine>(m_GameInterface.get(), m_EventBus.get(), m_HookManager.get());
        if (!m_Engine->Initialize()) {
            throw std::runtime_error("Engine failed to initialize.");
        }

        m_ConfigService.SetEventBus(m_Engine->GetEventBus());
        m_ProjectChoicesGeneration = 0;
        PollProjects();
        m_Engine->SetValidationEnabled(m_ConfigService.IsValidation());
        m_Engine->SetAutoRestartEnabled(m_ConfigService.IsAutoRestart());
        m_Engine->SetPreserveLevelHistory(m_ConfigService.PreserveLevelHistory());
        const bool hostRequested = PlayerHostBridge::IsRequested();
        const bool harnessRequested = !hostRequested && HarnessRuntime::IsRequested();
        if (!hostRequested && !harnessRequested) {
            if (auto *startup = m_Engine->GetServiceProvider().Resolve<StartupProjectManager>()) {
                StartupConfig startupConfig = m_ConfigService.GetStartupConfig();
                startup->SetStartupEnabled(startupConfig.enabled);
                startup->SetAutoLoadEnabled(startupConfig.autoLoad);
                if (!startupConfig.project.empty()) {
                    startup->SetStartupProject(startupConfig.project);
                }
                startup->SetStartupLevel(startupConfig.level);
                if (startupConfig.enabled && startupConfig.autoLoad) {
                    startup->LoadAndExecuteStartupScript();
                }
            }
        }

        if (hostRequested) {
            m_PlayerHostBridge = std::make_unique<PlayerHostBridge>(m_Engine.get());
            if (!m_PlayerHostBridge->Initialize()) {
                throw std::runtime_error("TAS Player host bridge failed to initialize.");
            }
        } else if (auto *harness = m_Engine->GetServiceProvider().Resolve<HarnessRuntime>()) {
            if (!harness->Initialize()) {
                throw std::runtime_error("Harness runtime failed to initialize.");
            }
        }

        // Initialize UI Manager
        m_UIManager = std::make_unique<UIManager>(m_Engine.get());
        if (!m_UIManager->Initialize()) {
            throw std::runtime_error("UIManager failed to initialize.");
        }
        m_UIManager->SetStopHotkey(m_ConfigService.GetStopKey());

        m_Initialized = true;
        Log::Info("BallanceTAS framework initialized successfully.");

        // Sync initial config states
        SetOSDVisible(m_ConfigService.IsOSDVisible());
        UpdateOSDPanelConfig();

        // Configure recording settings
        if (auto *recorder = m_Engine->GetServiceProvider().Resolve<Recorder>()) {
            recorder->SetMaxFrames(m_ConfigService.GetMaxFrames());
            recorder->SetAutoGenerate(true); // Always auto-generate
        }

        return true;
    } catch (const std::exception &e) {
        Log::Error("Exception during initialization: %s", e.what());

        // Clean up partial initialization
        if (m_UIManager) {
            m_UIManager->Shutdown();
            m_UIManager.reset();
        }
        if (m_PlayerHostBridge) {
            m_PlayerHostBridge->Shutdown();
            m_PlayerHostBridge.reset();
        }
        if (m_Engine) {
            m_Engine->Shutdown();
            m_Engine.reset();
        }
        if (m_GameInterface) {
            m_GameInterface.reset();
        }
        m_ConfigService.SetEventBus(nullptr);
        return false;
    }
}

void BallanceTAS::Shutdown() {
    m_ExplosionPolicy.Apply(m_CKContext, false);
    if (!m_Initialized) return;

    Log::Info("Shutting down BallanceTAS framework...");

    try {
        m_ConfigService.SetEventBus(nullptr);

        // Unregister from Player before any runtime service can be destroyed.
        if (m_PlayerHostBridge) {
            m_PlayerHostBridge->Shutdown();
            m_PlayerHostBridge.reset();
        }

        // Shutdown UI first
        if (m_UIManager) {
            m_UIManager->Shutdown();
            m_UIManager.reset();
        }

        // Then shutdown engine
        if (m_Engine) {
            m_Engine->Shutdown();
            m_Engine.reset();
        }

        Log::Info("BallanceTAS framework shutdown complete.");
    } catch (const std::exception &e) {
        Log::Error("Exception during shutdown: %s", e.what());
    }

    m_Initialized = false;
    // NOTE: Determinism hooks remain active for fair gameplay
}

void BallanceTAS::OnMenuStart() {
    auto button = BML::Engine::BorrowObject<CK2dEntity>(m_Context, m_Level01);
    auto exit = BML::Engine::BorrowObject<CKBehavior>(m_Context, m_ExitStart);
    if (button && exit && button.Value()->IsVisible() && !m_GameInterface->IsIngame()) {
        const ImVec2 &vpSize = ImGui::GetMainViewport()->Size;
        ImGui::SetNextWindowPos(ImVec2(vpSize.x * 0.61f, vpSize.y * 0.88f));

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

        constexpr ImGuiWindowFlags ButtonFlags = ImGuiWindowFlags_NoDecoration |
                                                 ImGuiWindowFlags_NoBackground |
                                                 ImGuiWindowFlags_NoMove |
                                                 ImGuiWindowFlags_NoNav |
                                                 ImGuiWindowFlags_AlwaysAutoResize |
                                                 ImGuiWindowFlags_NoBringToFrontOnFocus |
                                                 ImGuiWindowFlags_NoFocusOnAppearing |
                                                 ImGuiWindowFlags_NoSavedSettings;

        if (ImGui::Begin("Button_TAS", nullptr, ButtonFlags)) {
            if (Bui::SmallButton(m_Context, "TAS")) {
                exit.Value()->ActivateInput(0);
                exit.Value()->Activate();
                if (m_UIManager) {
                    m_UIManager->ToggleTASMenu();
                }
            }
        }

        ImGui::End();

        ImGui::PopStyleVar(2);
    }
}

void BallanceTAS::OnProcess(const BML::Mod::Context &context) {
    Bui::ImGuiContextScope imguiScope(context);
    if (m_Initialized && m_Engine && m_UIManager) {
        const bool tasActive = m_Engine->IsPlaying() || m_Engine->IsPendingPlay() ||
            m_Engine->IsRecording() || m_Engine->IsPendingRecord() ||
            m_Engine->IsTranslating() || m_Engine->IsPendingTranslate() ||
            (m_Engine->IsPaused() && m_Engine->GetPlaybackType() != PlaybackType::None);
        m_ExplosionPolicy.Apply(m_CKContext, tasActive);
        OnMenuStart();
        m_Engine->TickLevelReload();

        m_Engine->IncrementCurrentTick();
        PhysicsDeterminism::SetFpuMonitoring(tasActive);
        if (!m_Engine->DrivesScriptContexts()) {
            if (auto *contexts = m_Engine->GetServiceProvider().Resolve<ScriptContextManager>()) {
                contexts->TickAll();
            }
        }
        if (auto *startup = m_Engine->GetServiceProvider().Resolve<StartupProjectManager>()) {
            startup->Tick();
        }
        PollProjects();
        SkipRenderingToConfiguredFrame();
        if (auto *harness = m_Engine->GetServiceProvider().Resolve<HarnessRuntime>()) {
            harness->Tick();
        }
        if (m_PlayerHostBridge) {
            m_PlayerHostBridge->Tick();
        }

        // Process and render UI
        m_UIManager->Process();
        m_UIManager->Render();
    }

    if (m_SkipRenderingCount != 0) {
        (void)BML::UI::SkipNextRender(m_Context);
        --m_SkipRenderingCount;
    }
}

void BallanceTAS::SkipRenderingToConfiguredFrame() {
    const int target = m_ConfigService.GetSkipRenderUntilFrame();
    if (target <= 0 || !m_Engine->IsPlaying()) {
        return;
    }
    auto *playback = m_Engine->GetServiceProvider().Resolve<PlaybackService>();
    if (playback && playback->GetCurrentTick() < static_cast<size_t>(target)) {
        (void)BML::UI::SkipNextRender(m_Context);
    }
}

void BallanceTAS::PollProjects() {
    constexpr size_t kPollIntervalFrames = 120;
    auto *projects = m_Engine->GetServiceProvider().Resolve<ProjectManager>();
    if (!projects) {
        return;
    }
    // Only between runs: a rescan reads new project files, which must not stall playback.
    if (++m_ProjectPollFrames >= kPollIntervalFrames && m_Engine->IsIdle()) {
        m_ProjectPollFrames = 0;
        projects->RefreshIfChanged();
    }
    // Any rescan counts, including the TAS menu's own refreshes.
    if (projects->GetGeneration() != m_ProjectChoicesGeneration) {
        m_ProjectChoicesGeneration = projects->GetGeneration();
        std::vector<std::string> names;
        for (const auto &project : projects->GetProjects()) {
            if (project && project->IsValid()) {
                names.push_back(project->GetName());
            }
        }
        m_ConfigService.SetStartupProjectChoices(names);
    }
}

void BallanceTAS::SetOSDVisible(bool visible) {
    if (m_Initialized && m_UIManager) {
        m_UIManager->SetOSDVisible(visible);
    }
}

void BallanceTAS::UpdateOSDPanelConfig() {
    if (!m_Initialized || !m_UIManager) return;

    auto *osd = m_UIManager->GetOSD();
    if (!osd) return;

    OSDConfig cfg = m_ConfigService.GetOSDConfig();

    osd->SetPanelVisible(OSDPanel::Status, cfg.showStatus);
    osd->SetPanelVisible(OSDPanel::Ball, cfg.showBall);
    osd->SetPanelVisible(OSDPanel::Input, cfg.showInput);
    osd->SetPanelVisible(OSDPanel::Validation, cfg.showValidation);
    osd->SetPanelVisible(OSDPanel::Watches, cfg.showWatches);

    osd->SetPosition(cfg.positionX, cfg.positionY);

    osd->SetOpacity(cfg.opacity);
    osd->SetScale(cfg.scale);

    Log::Info("OSD panel configuration updated.");
}

void BallanceTAS::SkipRenderingForTicks(size_t ticks) {
    m_SkipRenderingCount = ticks;
}

// --- Event Forwarding Implementations ---

void BallanceTAS::OnPreStartMenu(const BML::Mod::Context &) {
    PublishEngineEvent(this, PreStartMenuEvent{});
}

void BallanceTAS::OnPostStartMenu(const BML::Mod::Context &) {
    PublishEngineEvent(this, PostStartMenuEvent{});
}

void BallanceTAS::OnExitGame(const BML::Mod::Context &) {
    m_Level01 = {};
    m_ExitStart = {};
    if (m_EventBus) {
        m_EventBus->Publish(ExitGameEvent{});
    }
}

void BallanceTAS::OnPreLoadLevel(const BML::Mod::Context &) {
    if (m_GameInterface) {
        m_GameInterface->StopLeftoverBallNavigation();
    }
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        m_ExplosionPolicy.Apply(m_CKContext, m_Engine->LevelLoadRunsTAS());
        m_Engine->GetGameInterface()->SetLevelCompleted(false);
        if (m_Engine->LevelLoadRunsTAS()) {
            // Before the level's own loading scripts start, so a TAS level load takes the
            // same number of frames every time.
            m_Engine->GetGameInterface()->NormalizeBehaviorOrder();
        }
        m_Engine->Start();
    }
    PublishEngineEvent(this, PreLoadLevelEvent{});
}

// Macro for trivial BML callback -> EventBus forwarding
#define FORWARD_SIMPLE_EVENT(BmlCallback, EventType) \
    void BallanceTAS::BmlCallback(const BML::Mod::Context &) { PublishEngineEvent(this, EventType{}); }

FORWARD_SIMPLE_EVENT(OnPostLoadLevel,   PostLoadLevelEvent)
void BallanceTAS::OnStartLevel(const BML::Mod::Context &) {
    PublishEngineEvent(this, StartLevelEvent{});
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        m_Engine->OnLevelStartedForReload();
    }
}

void BallanceTAS::OnPreResetLevel(const BML::Mod::Context &) {
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        m_Engine->GetGameInterface()->SetLevelCompleted(false);
        PublishEngineEvent(this, PreResetLevelEvent{});
        m_Engine->Stop();
        m_Engine->ReloadInsteadOfRestart();
    }
}

FORWARD_SIMPLE_EVENT(OnPostResetLevel,  PostResetLevelEvent)
FORWARD_SIMPLE_EVENT(OnPauseLevel,      PauseLevelEvent)
FORWARD_SIMPLE_EVENT(OnUnpauseLevel,    UnpauseLevelEvent)

void BallanceTAS::OnPreExitLevel(const BML::Mod::Context &) {
    if (m_GameInterface) {
        m_GameInterface->TurnOffNavigation(m_BallNavActive, m_CamNavActive);
    }
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        PublishEngineEvent(this, PreExitLevelEvent{});
        m_Engine->Stop();
    }
}

FORWARD_SIMPLE_EVENT(OnPostExitLevel,   PostExitLevelEvent)
FORWARD_SIMPLE_EVENT(OnPreNextLevel,    PreNextLevelEvent)
FORWARD_SIMPLE_EVENT(OnPostNextLevel,   PostNextLevelEvent)
FORWARD_SIMPLE_EVENT(OnDead,            DeadEvent)
FORWARD_SIMPLE_EVENT(OnPreEndLevel,     PreEndLevelEvent)
FORWARD_SIMPLE_EVENT(OnPostEndLevel,    PostEndLevelEvent)
FORWARD_SIMPLE_EVENT(OnCounterActive,   CounterActiveEvent)
FORWARD_SIMPLE_EVENT(OnCounterInactive, CounterInactiveEvent)
void BallanceTAS::OnBallNavActive(const BML::Mod::Context &) {
    m_BallNavActive = true;
    PublishEngineEvent(this, BallNavActiveEvent{});
}

void BallanceTAS::OnBallNavInactive(const BML::Mod::Context &) {
    m_BallNavActive = false;
    PublishEngineEvent(this, BallNavInactiveEvent{});
}

void BallanceTAS::OnCamNavActive(const BML::Mod::Context &) {
    m_CamNavActive = true;
    PublishEngineEvent(this, CamNavActiveEvent{});
}

void BallanceTAS::OnCamNavInactive(const BML::Mod::Context &) {
    m_CamNavActive = false;
    PublishEngineEvent(this, CamNavInactiveEvent{});
}

FORWARD_SIMPLE_EVENT(OnBallOff,         BallOffEvent)
FORWARD_SIMPLE_EVENT(OnGameOver,        GameOverEvent)

#undef FORWARD_SIMPLE_EVENT

void BallanceTAS::OnPreCheckpointReached(const BML::Mod::Context &) {
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        int sector = -1;
        if (m_Engine->GetGameInterface()) {
            sector = m_Engine->GetGameInterface()->GetCurrentSector();
        }
        PublishEngineEvent(this, PreCheckpointReachedEvent{sector});
    }
}

void BallanceTAS::OnPostCheckpointReached(const BML::Mod::Context &) {
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        int sector = -1;
        if (m_Engine->GetGameInterface()) {
            sector = m_Engine->GetGameInterface()->GetCurrentSector();
        }
        PublishEngineEvent(this, PostCheckpointReachedEvent{sector});
    }
}

void BallanceTAS::OnLevelFinish(const BML::Mod::Context &) {
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        m_Engine->GetGameInterface()->SetLevelCompleted(true);
        PublishEngineEvent(this, LevelFinishEvent{});
        if (m_ConfigService.IsStopOnFinish()) {
            m_Engine->Stop();
        }
    }
}

void BallanceTAS::OnExtraPoint(const BML::Mod::Context &) {
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        int points = 0;
        if (m_Engine->GetGameInterface()) {
            points = m_Engine->GetGameInterface()->GetPoints();
        }
        PublishEngineEvent(this, ExtraPointEvent{points});
    }
}

void BallanceTAS::OnPreSubLife(const BML::Mod::Context &) {
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        int lifeCount = 0;
        if (m_Engine->GetGameInterface()) {
            lifeCount = m_Engine->GetGameInterface()->GetLifeCount();
        }
        PublishEngineEvent(this, PreSubLifeEvent{lifeCount});
    }
}

void BallanceTAS::OnPostSubLife(const BML::Mod::Context &) {
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        int lifeCount = 0;
        if (m_Engine->GetGameInterface()) {
            lifeCount = m_Engine->GetGameInterface()->GetLifeCount();
        }
        PublishEngineEvent(this, PostSubLifeEvent{lifeCount});
    }
}

void BallanceTAS::OnPreLifeUp(const BML::Mod::Context &) {
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        int lifeCount = 0;
        if (m_Engine->GetGameInterface()) {
            lifeCount = m_Engine->GetGameInterface()->GetLifeCount();
        }
        PublishEngineEvent(this, PreLifeUpEvent{lifeCount});
    }
}

void BallanceTAS::OnPostLifeUp(const BML::Mod::Context &) {
    if (m_Initialized && m_Engine && !m_Engine->IsShuttingDown()) {
        int lifeCount = 0;
        if (m_Engine->GetGameInterface()) {
            lifeCount = m_Engine->GetGameInterface()->GetLifeCount();
        }
        PublishEngineEvent(this, PostLifeUpEvent{lifeCount});
    }
}
