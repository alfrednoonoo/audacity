/*
* Audacity: A Digital Audio Editor
*/
#include "vstviewmodel.h"

#include <chrono>

#include "au3-components/EffectInterface.h"
#include "au3-vst3/VST3Instance.h"
#include "au3-vst3/VST3Wrapper.h"

#include "effects/effects_base/effectstypes.h"

#include "log.h"

using namespace au::effects;

// When playback is idle, no need for setting updates to be low-latency. Every 100ms is plenty.
static constexpr std::chrono::milliseconds IDLE_UPDATE_INTERVAL { 100 };
static constexpr std::chrono::milliseconds LIVE_PREVIEW_UPDATE_INTERVAL { 30 };

VstViewModel::VstViewModel(QObject* parent, int instanceId)
    : AbstractEffectViewModel(parent, instanceId)
{}

VstViewModel::~VstViewModel()
{
    m_settingUpdateTimer.stop();
    QObject::disconnect(&m_settingUpdateTimer, &QTimer::timeout, this, &VstViewModel::checkSettingChangesFromUiWhileIdle);

    // The wrapper is owned by the effect instance and outlives this view model
    // (e.g. when the vendor UI is swapped for the fallback UI). Clear the
    // handler so a later endEdit doesn't invoke a lambda capturing a freed this.
    if (m_auVst3Instance) {
        m_auVst3Instance->GetWrapper().EndParameterEdit();
        m_auVst3Instance->GetWrapper().ParamChangedHandler = nullptr;
    }

    checkSettingChangesFromUi(true);
}

void VstViewModel::doInit()
{
    EffectInstanceId id = this->instanceId();
    IF_ASSERT_FAILED(id != 0) {
        return;
    }

    std::shared_ptr<EffectInstance> instance = instancesRegister()->instanceById(this->instanceId());
    m_auVst3Instance = std::dynamic_pointer_cast<VST3Instance>(instance);
    IF_ASSERT_FAILED(m_auVst3Instance) {
        return;
    }

    m_settingsAccess = instancesRegister()->settingsAccessById(id);
    IF_ASSERT_FAILED(m_settingsAccess) {
        return;
    }

    m_auVst3Instance->GetWrapper().BeginParameterEdit(*m_settingsAccess);

    instancesRegister()->settingsChanged(id).onNotify(this, [this]() {
        settingsToView();
    });

    instancesRegister()->updateSettingsRequested(id).onNotify(this, [this]() {
        settingsFromView();
    });

    realtimeEffectService()->effectSettingsChanged().onNotify(this, [this]() {
        settingsToView();
    });

    m_auVst3Instance->GetWrapper().ParamChangedHandler = [this](Steinberg::Vst::ParamID) {
        projectHistory()->modifyState();
        projectHistory()->markUnsaved();
    };

    settingsToView();

    QObject::connect(&m_settingUpdateTimer, &QTimer::timeout, this, &VstViewModel::checkSettingChangesFromUiWhileIdle);

    m_settingUpdateTimer.start(IDLE_UPDATE_INTERVAL);
}

void VstViewModel::checkSettingChangesFromUiWhileIdle()
{
    if (m_auVst3Instance->GetWrapper().IsActive()) {
        // While playback is active, setting updates are taken care of by AU3 backend...
        if (isLivePreviewing()) {
            // ... except for the live preview, which doesn't share the settings of this view.
            updateLivePreview();
        }
        return;
    }
    m_settingUpdateTimer.setInterval(IDLE_UPDATE_INTERVAL);
    checkSettingChangesFromUi(false);
}

void VstViewModel::checkSettingChangesFromUi(bool forceCommitting)
{
    bool hasChanges { false };
    m_settingsAccess->ModifySettings([&](EffectSettings& settings)
    {
        auto& wrapper = m_auVst3Instance->GetWrapper();
        wrapper.FlushParameters(settings, &hasChanges);
        if (hasChanges || forceCommitting) {
            wrapper.StoreSettings(settings);
        }
        return nullptr;
    });

    if (hasChanges || forceCommitting) {
        m_settingsAccess->Flush();
    }
}

void VstViewModel::updateLivePreview()
{
    if (m_settingsAccess->modificationCounter() == m_livePreviewSettingsCounter) {
        return;
    }
    m_livePreviewSettingsCounter = m_settingsAccess->modificationCounter();

    // The component handler accumulates the parameter changes in our settings as long as the instance is active.
    const EffectSettings& settings = m_settingsAccess->Get();
    executionScenario()->modifyLivePreviewSettings([&settings](EffectSettings& previewSettings) {
        VST3Wrapper::AddParameterChanges(settings, previewSettings);
    });
}

void VstViewModel::settingsToView()
{
    IF_ASSERT_FAILED(m_auVst3Instance && m_settingsAccess) {
        return;
    }

    VST3Wrapper& w = m_auVst3Instance->GetWrapper();
    m_settingsAccess->ModifySettings([&w](EffectSettings& settings) {
        constexpr auto fallbackOnDefaults = true;
        w.FetchSettings(settings, fallbackOnDefaults);
        return nullptr;
    });
}

void VstViewModel::settingsFromView()
{
    IF_ASSERT_FAILED(m_auVst3Instance && m_settingsAccess) {
        return;
    }

    VST3Wrapper& w = m_auVst3Instance->GetWrapper();
    m_settingsAccess->ModifySettings([&w](EffectSettings& settings) {
        // `StoreSettings` discards the parameter changes that the processor hasn't received yet, e.g. the last ones of a live preview.
        w.FlushParameters(settings);
        w.StoreSettings(settings);
        return nullptr;
    });
}

void VstViewModel::doStartPreview()
{
    IF_ASSERT_FAILED(m_settingsAccess) {
        return;
    }

    settingsFromView();

    if (executionScenario()->supportsLivePreview(instanceId())) {
        // Plugins may display the audio they process, so the instance of this view must be the one that is heard.
        m_livePreviewSettingsCounter = m_settingsAccess->modificationCounter();
        if (executionScenario()->startLivePreview(instanceId(), m_settingsAccess->Get(), true /*useViewInstance*/)) {
            m_settingUpdateTimer.setInterval(LIVE_PREVIEW_UPDATE_INTERVAL);
        }
        return;
    }

    m_settingsAccess->ModifySettings([this](EffectSettings& settings) {
        executionScenario()->previewEffect(instanceId(), settings);
        return nullptr;
    });
}

bool VstViewModel::isLivePreviewing() const
{
    return executionScenario()->isLivePreviewing();
}

void VstViewModel::doStopPreview()
{
    const bool wasLive = isLivePreviewing();
    executionScenario()->stopPreview();
    if (wasLive) {
        checkSettingChangesFromUi(true);
    }
}
