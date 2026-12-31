/*
* Audacity: A Digital Audio Editor
*/
#include <gtest/gtest.h>

#include "effects/effects_base/internal/livepreview.h"

#include "project/tests/mocks/dummyeffectinstancefactory.h"

#include "au3-components/EffectInterface.h"
#include "au3-effects/EffectPlugin.h"
#include "au3-project/Project.h"
#include "au3-realtime-effects/RealtimeEffectList.h"
#include "au3-realtime-effects/RealtimeEffectState.h"
#include "au3-track/Track.h"
#include "au3-wave-track/WaveTrack.h"

namespace au::effects {
namespace {
class DummyInstance : public EffectInstanceEx, public EffectInstanceWithBlockSize
{
public:
    unsigned GetAudioInCount() const override { return 1; }
    unsigned GetAudioOutCount() const override { return 1; }
    bool ProcessInitialize(::EffectSettings&, double, ChannelNames) override { return true; }
    bool ProcessFinalize() noexcept override { return true; }
    size_t ProcessBlock(::EffectSettings&, const float* const*, float* const*, size_t blockLen) override { return blockLen; }
    bool Process(::EffectSettings&) override { return true; }
};
}

class Effects_LivePreviewTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_project = ::AudacityProject::Create();
    }

    std::shared_ptr<::WaveTrack> addTrack(bool selected)
    {
        const auto track = ::WaveTrackFactory::Get(*m_project).Create();
        track->SetSelected(selected);
        trackList().Add(track);
        return track;
    }

    ::TrackList& trackList() { return ::TrackList::Get(*m_project); }

    std::optional<LivePreview> makePreview(const EffectSettings& settings = {})
    {
        return makeLivePreview(trackList(), u"au-test:previewed", settings, 0.0, 1.0);
    }

    static RealtimeEffectList& effectsOfPreview(const LivePreview& preview)
    {
        return RealtimeEffectList::Get(**preview.tracks->Any<::WaveTrack>().begin());
    }

    RealtimeEffectState::EffectFactory::Scope m_factoryScope {
        [](const PluginID&) -> const EffectInstanceFactory* { return &project::dummyFactory(); }
    };
    std::shared_ptr<::AudacityProject> m_project;
};

TEST_F(Effects_LivePreviewTests, NoPreviewWithoutSelectedTrack)
{
    addTrack(false);
    EXPECT_FALSE(makePreview());
}

TEST_F(Effects_LivePreviewTests, OnlySelectedTracksAreCopiedAndUnmuted)
{
    addTrack(false);
    const auto track = addTrack(true);
    track->SetMute(true);

    const auto preview = makePreview();
    ASSERT_TRUE(preview);
    EXPECT_EQ(preview->tracks->Size(), 1u);
    EXPECT_EQ(preview->states.size(), 1u);

    const ::WaveTrack* copy = *preview->tracks->Any<::WaveTrack>().begin();
    EXPECT_NE(copy, track.get());
    EXPECT_TRUE(copy->GetSelected());
    EXPECT_FALSE(copy->GetMute());

    EXPECT_TRUE(track->GetMute());
    EXPECT_EQ(trackList().Size(), 2u);
}

TEST_F(Effects_LivePreviewTests, PreviewedEffectComesBeforeEffectsOfTrack)
{
    const auto track = addTrack(true);
    const auto trackEffect = RealtimeEffectState::make_shared(wxString::FromUTF8("au-test:track-effect"));
    ASSERT_TRUE(RealtimeEffectList::Get(*track).AddState(trackEffect));

    const auto preview = makePreview();
    ASSERT_TRUE(preview);

    RealtimeEffectList& effects = effectsOfPreview(*preview);
    ASSERT_EQ(effects.GetStatesCount(), 2u);
    EXPECT_EQ(effects.GetStateAt(0), preview->states.front());
    EXPECT_EQ(effects.GetStateAt(1)->GetID(), trackEffect->GetID());

    // The project isn't affected
    ASSERT_EQ(RealtimeEffectList::Get(*track).GetStatesCount(), 1u);
    EXPECT_EQ(RealtimeEffectList::Get(*track).GetStateAt(0), trackEffect);
}

TEST_F(Effects_LivePreviewTests, BypassedEffectsOfTrackStaySilent)
{
    const auto track = addTrack(true);
    ASSERT_TRUE(RealtimeEffectList::Get(*track).AddState(RealtimeEffectState::make_shared(wxString::FromUTF8("au-test:track-effect"))));
    RealtimeEffectList::Get(*track).SetActive(false);

    const auto preview = makePreview();
    ASSERT_TRUE(preview);

    RealtimeEffectList& effects = effectsOfPreview(*preview);
    EXPECT_TRUE(effects.IsActive());
    ASSERT_EQ(effects.GetStatesCount(), 1u);
    EXPECT_EQ(effects.GetStateAt(0), preview->states.front());

    EXPECT_FALSE(RealtimeEffectList::Get(*track).IsActive());
    EXPECT_EQ(RealtimeEffectList::Get(*track).GetStatesCount(), 1u);
}

TEST_F(Effects_LivePreviewTests, InstanceOfViewProcessesFirstTrackOnly)
{
    addTrack(true);
    addTrack(true);

    const auto instance = std::make_shared<DummyInstance>();
    const auto preview = makeLivePreview(trackList(), u"au-test:previewed", {}, 0.0, 1.0, instance);
    ASSERT_TRUE(preview);
    ASSERT_EQ(preview->states.size(), 2u);
    EXPECT_EQ(preview->states[0]->PeekInstance(), instance);
    EXPECT_EQ(preview->states[1]->PeekInstance(), nullptr);
}

TEST_F(Effects_LivePreviewTests, SettingsReachTheEffectOfEachTrack)
{
    addTrack(true);
    addTrack(true);

    EffectSettings settings;
    settings.extra.SetDuration(1.0);
    settings.extra.SetActive(false);

    const auto preview = makePreview(settings);
    ASSERT_TRUE(preview);
    ASSERT_EQ(preview->states.size(), 2u);
    for (const auto& state : preview->states) {
        // What the instance is going to be initialized with
        EXPECT_DOUBLE_EQ(state->GetSettings().extra.GetDuration(), 1.0);
        EXPECT_TRUE(state->GetSettings().extra.GetActive());
    }

    preview->modifySettings([](EffectSettings& s) { s.extra.SetDuration(2.0); });
    for (const auto& state : preview->states) {
        EXPECT_DOUBLE_EQ(state->GetAccess()->Get().extra.GetDuration(), 2.0);
        EXPECT_TRUE(state->GetAccess()->Get().extra.GetActive());
    }
}
}
