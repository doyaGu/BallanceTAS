#pragma once

#include <BML/Config.hpp>
#include <CKEnums.h>

#include <string>
#include <vector>

class EventBus;

/// OSD panel configuration snapshot, read by UIManager/InGameOSD.
struct OSDConfig {
    bool showStatus = true;
    bool showBall = true;
    bool showInput = true;
    bool showValidation = true;
    bool showWatches = true;
    float positionX = 0.02f;
    float positionY = 0.02f;
    float opacity = 0.9f;
    float scale = 1.0f;
};

/// Startup script configuration snapshot.
struct StartupConfig {
    bool enabled = true;
    std::string project;
    std::string level; // "" or "Level_01" ... "Level_13"
    bool autoLoad = true;
};

/// Tracks the Mod's BML configuration properties and provides typed accessors.
///
/// Publishes ConfigChangedEvent on the EventBus when any property is modified.
/// Created during OnLoad (before Initialize) since BML config registration
/// must happen early.
class ConfigService {
public:
    /// Register all config properties with BML. Call in OnLoad().
    void RegisterProperties(const BML::Config::View &config);

    /// Wire the EventBus for change notifications. Call during Initialize().
    void SetEventBus(EventBus *bus) { m_EventBus = bus; }

    /// Called from BallanceTAS::OnModifyConfig to dispatch typed change events.
    void OnPropertyChanged(const BML::Mod::ConfigEvent &event);

    // --- TAS Settings ---
    bool IsEnabled() const         { return m_Enabled.Get<bool>(); }
    bool IsValidation() const      { return m_Validation.Get<bool>(); }
    bool IsAutoRestart() const     { return m_AutoRestart.Get<bool>(); }
    bool PreserveLevelHistory() const { return m_PreserveLevelHistory.Get<bool>(); }
    bool IsStopOnFinish() const    { return m_StopOnFinish.Get<bool>(); }
    /// Playback frame up to which rendering is skipped; 0 when off.
    int GetSkipRenderUntilFrame() const {
        const int frame = m_SkipRenderUntilFrame.Get<int32_t>();
        return frame > 0 ? frame : 0;
    }
    CKKEYBOARD GetStopKey() const  { return static_cast<CKKEYBOARD>(m_StopKey.Get<uint32_t>(CKKEY_F3)); }

    // --- Recording ---
    int GetMaxFrames() const { return m_RecordingMaxFrames.Get<int32_t>(1000000); }

    // --- Startup Script ---
    StartupConfig GetStartupConfig() const;

    /// Offers these project names (plus "" for automatic selection) as the choices of
    /// Startup.Project. Call once the projects have been scanned.
    void SetStartupProjectChoices(const std::vector<std::string> &projectNames);

    // --- OSD ---
    bool IsOSDVisible() const { return m_ShowOSD.Get<bool>(); }
    OSDConfig GetOSDConfig() const;

private:
    EventBus *m_EventBus = nullptr;

    // TAS
    BML::Config::Property m_Enabled;
    BML::Config::Property m_Validation;
    BML::Config::Property m_AutoRestart;
    BML::Config::Property m_PreserveLevelHistory;
    BML::Config::Property m_StopOnFinish;
    BML::Config::Property m_SkipRenderUntilFrame;
    BML::Config::Property m_StopKey;

    // Recording
    BML::Config::Property m_RecordingMaxFrames;

    // Startup Script
    BML::Config::Property m_StartupScriptEnabled;
    BML::Config::Property m_StartupScriptProject;
    BML::Config::Property m_StartupLevel;
    BML::Config::Property m_AutoLoadStartupScript;

    // OSD
    BML::Config::Property m_ShowOSD;
    BML::Config::Property m_ShowOSDStatus;
    BML::Config::Property m_ShowOSDBall;
    BML::Config::Property m_ShowOSDInput;
    BML::Config::Property m_ShowOSDValidation;
    BML::Config::Property m_ShowOSDWatches;
    BML::Config::Property m_OSDPositionX;
    BML::Config::Property m_OSDPositionY;
    BML::Config::Property m_OSDOpacity;
    BML::Config::Property m_OSDScale;
};
