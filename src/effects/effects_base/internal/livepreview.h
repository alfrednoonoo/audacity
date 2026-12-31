/*
* Audacity: A Digital Audio Editor
*/
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "../effectstypes.h"

class TrackList;

namespace au::effects {
//! Unprocessed copies of the selected tracks, on which the previewed effect runs as a realtime effect.
//! This way, changes of the settings are heard while the preview is playing.
struct LivePreview {
    std::shared_ptr<::TrackList> tracks;
    std::vector<RealtimeEffectStatePtr> states; // one per track

    //! Main thread only. May be called during playback.
    void modifySettings(const std::function<void(EffectSettings&)>& modify) const;
};

//! @param viewInstance if given, processes the first track, so that its view shows what is being played (e.g. a spectrum)
//! @return nullopt if there is nothing to preview, or if the effect could not be loaded
std::optional<LivePreview> makeLivePreview(::TrackList& source, const EffectId& effectId, const EffectSettings& settings, double t0,
                                           double t1, const std::shared_ptr<EffectInstance>& viewInstance = nullptr);
}
