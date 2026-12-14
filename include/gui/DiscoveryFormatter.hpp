#pragma once

#include "api/ExternalDiscoveryService.hpp"
#include "library/Track.hpp"

#include <QString>

#include <vector>

QString formatApiRecommendations(const ArtistDiscoveryResult& result,
                                 const std::vector<Track>& libraryTracks);
