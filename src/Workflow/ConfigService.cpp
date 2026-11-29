#include "ConfigService.h"

#include <algorithm>

#include "EventBus.h"
#include "GameEvents.h"
#include "LevelNames.h"

void ConfigService::RegisterProperties(const BML::Config::View &config) {
    const auto declare = [&](const char *category, const char *key, BML::Config::Value initial,
                             const char *comment, std::vector<std::string> choices = {}) {
        const uint32_t editor = choices.empty() ? BML_CONFIG_EDITOR_DEFAULT : BML_CONFIG_EDITOR_CHOICE;
        return config.DeclareProperty({category, key, std::move(initial), comment, editor, std::move(choices)}).Take();
    };
    // --- TAS ---
    m_Enabled = declare("TAS", "Enable", true, "Enables TAS features.");

    m_Validation = declare("TAS", "Validation", false, "Enables validation recording for script playback. "
        "Records actual input during playback for verification.");

    m_AutoRestart = declare("TAS", "AutoRestart", true, "Keep a record or level script armed after its playback ends, however it ends, "
                              "so it plays again the next time a level loads.");

    m_PreserveLevelHistory = declare("TAS", "PreserveLevelHistory", false, "Keep the previous level's physics state on future TAS loads. Enable for recordings made "
        "after earlier play in the same process; disable to restore the first-load baseline. "
        "This does not recover initialization state absent from a recording.");

    m_SkipRenderUntilFrame = declare("TAS", "SkipRenderUntilFrame", int32_t(0), "During playback, skip rendering until this playback frame to get there "
                                       "faster (0 renders every frame).");

    m_StopOnFinish = declare("TAS", "StopOnFinish", true, "Automatically stops TAS playback/recording when the level ends.");

    // --- Hotkeys ---
    m_StopKey = declare("Hotkeys", "StopKey", uint32_t(CKKEY_F3), "Key for stopping TAS playback or recording");

    // --- Recording ---
    m_RecordingMaxFrames = declare("Recording", "MaxFrames", int32_t(1000000), "Maximum frames to record (prevents memory issues)");

    // --- Startup Script ---
    m_StartupScriptEnabled = declare("Startup", "Enabled", true, "Run a TAS project when the game starts");

    m_StartupScriptProject = declare("Startup", "Project", std::string(""), "Project to run at startup: a record or level script is armed and plays in its level; "
                                       "a global script runs when its trigger is startup. None picks a global script "
                                       "with trigger = startup");

    std::vector<std::string> levels{""};
    for (int level = LevelNames::kFirstLevel; level <= LevelNames::kLastLevel; ++level) {
        levels.push_back(LevelNames::ToKey(level));
    }
    m_StartupLevel = declare("Startup", "Level", std::string(""), "Level to enter after the startup project starts; None waits for you "
                               "(level scripts default to their manifest level)", std::move(levels));

    m_AutoLoadStartupScript = declare("Startup", "AutoLoad", true, "Start the startup project automatically when the game launches");

    // --- OSD ---
    m_ShowOSD = declare("OSD", "ShowOSD", true, "Controls the visibility of the in-game On-Screen Display.");

    m_ShowOSDStatus = declare("OSD", "ShowStatusPanel", true, "Show the status panel (TAS mode, playback frame, frame time, SR time, level)");

    m_ShowOSDBall = declare("OSD", "ShowBallPanel", true, "Show the ball panel (position, velocity, per-frame velocity change)");

    m_ShowOSDInput = declare("OSD", "ShowInputPanel", true, "Show the input timeline (keys of the last and, during record playback, next frames)");

    m_ShowOSDValidation = declare("OSD", "ShowValidationPanel", true, "Show the live comparison against the reference run while a playback validates");

    m_ShowOSDWatches = declare("OSD", "ShowWatchPanel", true, "Show the values scripts set with tas.hud.set");

    m_OSDPositionX = declare("OSD", "PositionX", 0.02f, "OSD horizontal position (0.0 = left, 1.0 = right)");

    m_OSDPositionY = declare("OSD", "PositionY", 0.02f, "OSD vertical position (0.0 = top, 1.0 = bottom)");

    m_OSDOpacity = declare("OSD", "Opacity", 0.9f, "OSD transparency (0.0 = transparent, 1.0 = opaque)");

    m_OSDScale = declare("OSD", "Scale", 1.0f, "OSD scale factor (1.0 = normal size)");
}

void ConfigService::OnPropertyChanged(const BML::Mod::ConfigEvent &event) {
    if (m_EventBus) {
        m_EventBus->Publish(ConfigChangedEvent{std::string(event.Category), std::string(event.Key)});
    }
}

StartupConfig ConfigService::GetStartupConfig() const {
    StartupConfig cfg;
    cfg.enabled = m_StartupScriptEnabled.Get<bool>(cfg.enabled);
    cfg.project = m_StartupScriptProject.Get<std::string>(cfg.project);
    cfg.level = m_StartupLevel.Get<std::string>(cfg.level);
    cfg.autoLoad = m_AutoLoadStartupScript.Get<bool>(cfg.autoLoad);
    return cfg;
}

void ConfigService::SetStartupProjectChoices(const std::vector<std::string> &projectNames) {
    std::vector<std::string> choices{""};
    for (const std::string &name : projectNames) {
        if (!name.empty() && std::find(choices.begin(), choices.end(), name) == choices.end()) {
            choices.push_back(name);
        }
    }
    (void)m_StartupScriptProject.SetChoices(choices);
    (void)m_StartupScriptProject.SetEditor(BML_CONFIG_EDITOR_CHOICE);
}

OSDConfig ConfigService::GetOSDConfig() const {
    OSDConfig cfg;
    cfg.showStatus = m_ShowOSDStatus.Get<bool>(cfg.showStatus);
    cfg.showBall = m_ShowOSDBall.Get<bool>(cfg.showBall);
    cfg.showInput = m_ShowOSDInput.Get<bool>(cfg.showInput);
    cfg.showValidation = m_ShowOSDValidation.Get<bool>(cfg.showValidation);
    cfg.showWatches = m_ShowOSDWatches.Get<bool>(cfg.showWatches);
    cfg.positionX = m_OSDPositionX.Get<float>(cfg.positionX);
    cfg.positionY = m_OSDPositionY.Get<float>(cfg.positionY);
    cfg.opacity = m_OSDOpacity.Get<float>(cfg.opacity);
    cfg.scale = m_OSDScale.Get<float>(cfg.scale);
    return cfg;
}
