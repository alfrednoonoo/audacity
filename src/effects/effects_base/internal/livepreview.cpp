/*
* Audacity: A Digital Audio Editor
*/
#include "livepreview.h"

#include "au3-components/EffectInterface.h"
#include "au3-effects/EffectPlugin.h"
#include "au3-realtime-effects/RealtimeEffectList.h"
#include "au3-realtime-effects/RealtimeEffectState.h"
#include "au3-track/Track.h"
#include "au3-wave-track/WaveTrack.h"

#include "au3wrap/internal/wxtypes_convert.h"

namespace au::effects {
void LivePreview::modifySettings(const std::function<void(EffectSettings&)>& modify) const
{
    for (const RealtimeEffectStatePtr& state : states) {
        state->GetAccess()->ModifySettings([&](EffectSettings& settings) {
            modify(settings);
            // The state of the bypass button of a realtime effect is part of the settings, but it isn't relevant here.
            settings.extra.SetActive(true);
            return nullptr;
        });
    }
}

std::optional<LivePreview> makeLivePreview(::TrackList& source, const EffectId& effectId, const EffectSettings& settings, double t0,
                                           double t1, const std::shared_ptr<EffectInstance>& viewInstance)
{
    LivePreview preview;
    preview.tracks = ::TrackList::Create(source.GetOwner());

    for (const ::WaveTrack* src : source.Selected<const ::WaveTrack>()) {
        const auto dest = std::static_pointer_cast<::WaveTrack>(src->Copy(t0, t1));
        dest->ShiftBy(0, t0); // Not MoveTo: it could be that the first `Copy`d clip starts later than t0.
        dest->SetSelected(true);
        dest->SetMute(false);

        // The copy has its own list, but it shares the states with the source track: the list may be changed, not the states.
        RealtimeEffectList& effects = RealtimeEffectList::Get(*dest);
        if (!effects.IsActive()) {
            // The effects of the track are bypassed. Activating the list for the previewed effect mustn't make them audible.
            effects.Clear();
            effects.SetActive(true);
        }

        const RealtimeEffectStatePtr state = RealtimeEffectState::make_shared(au3::wxFromString(effectId));
        if (!effects.AddState(state)) {
            return std::nullopt;
        }
        if (viewInstance && preview.states.empty()) {
            state->SetInstance(viewInstance);
        }
        // Once applied, the effect is part of the audio, hence comes before the realtime effects of the track.
        effects.MoveEffect(effects.GetStatesCount() - 1, 0);

        preview.tracks->Add(dest);
        preview.states.push_back(state);
    }

    if (preview.states.empty()) {
        return std::nullopt;
    }

    preview.modifySettings([&](EffectSettings& s) { s = settings; });
    for (const RealtimeEffectStatePtr& state : preview.states) {
        // Not playing yet: make these the settings that the instances get initialized with.
        state->GetAccess()->Flush();
    }

    return preview;
}
}
