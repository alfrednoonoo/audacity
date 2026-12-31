/*
* Audacity: A Digital Audio Editor
*/
#include "builtineffectmodel.h"

#include <chrono>

#include "framework/global/log.h"

using namespace au::effects;

static constexpr std::chrono::milliseconds LIVE_PREVIEW_UPDATE_INTERVAL { 30 };

BuiltinEffectModel::BuiltinEffectModel(QObject* parent, int instanceId)
    : AbstractEffectViewModel(parent, instanceId), BuiltinEffectInstanceAccess(instanceId)
{
    assert(m_instanceId != -1);

    m_livePreviewTimer.setInterval(LIVE_PREVIEW_UPDATE_INTERVAL);
    connect(&m_livePreviewTimer, &QTimer::timeout, this, &BuiltinEffectModel::updateLivePreview);
}

void BuiltinEffectModel::doInit()
{
    instancesRegister()->settingsChanged(m_instanceId).onNotify(this, [this]() {
        doReload();
    });

    realtimeEffectService()->effectSettingsChanged().onNotify(this, [this]() {
        doUpdateSettings();
    });

    doReload();
}

void BuiltinEffectModel::doStartPreview()
{
    if (const EffectSettingsAccessPtr access = this->settingsAccess()) {
        if (executionScenario()->supportsLivePreview(m_instanceId)) {
            m_livePreviewSettingsCounter = access->modificationCounter();
            if (executionScenario()->startLivePreview(m_instanceId, access->Get(), false /*useViewInstance*/)) {
                m_livePreviewTimer.start();
            }
            return;
        }

        access->ModifySettings([this](EffectSettings& settings) {
            executionScenario()->previewEffect(m_instanceId, settings);
            return nullptr;
        });
    }
}

void BuiltinEffectModel::doStopPreview()
{
    m_livePreviewTimer.stop();
    executionScenario()->stopPreview();
}

bool BuiltinEffectModel::isLivePreviewing() const
{
    return executionScenario()->isLivePreviewing();
}

void BuiltinEffectModel::updateLivePreview()
{
    if (!isLivePreviewing()) {
        m_livePreviewTimer.stop();
        return;
    }

    // Polling, because the settings may be changed by any of the setting models as well as by the presets bar.
    const EffectSettingsAccessPtr access = this->settingsAccess();
    if (!access || access->modificationCounter() == m_livePreviewSettingsCounter) {
        return;
    }
    m_livePreviewSettingsCounter = access->modificationCounter();

    const EffectSettings& newSettings = access->Get();
    executionScenario()->modifyLivePreviewSettings([&newSettings](EffectSettings& settings) { settings = newSettings; });
}

void BuiltinEffectModel::commitSettings()
{
    const EffectSettingsAccessPtr access = this->settingsAccess();
    IF_ASSERT_FAILED(access) {
        return;
    }
    access->Flush();
    projectHistory()->modifyState();
    projectHistory()->markUnsaved();
}

QString BuiltinEffectModel::effectId() const
{
    return instancesRegister()->effectIdByInstanceId(m_instanceId);
}
