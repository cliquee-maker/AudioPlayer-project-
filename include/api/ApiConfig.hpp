#pragma once

// Единый User-Agent для бесплатных API (LRCLIB, MusicBrainz, ListenBrainz).
// MetaBrainz и LRCLIB требуют контакт в UA; без него лимиты жёстче или запросы
// блокируются. Токены и персональные данные сюда не попадают.
inline constexpr auto kUserAgent =
    "LocalAudioPlayer/0.1 (https://github.com/cliquee-maker/AudioPlayer-project-)";
