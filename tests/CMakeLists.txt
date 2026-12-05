find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(test_database
    test_database.cpp
)
target_link_libraries(test_database PRIVATE
    persistence
    Qt6::Test
)

add_executable(test_music_library
    test_music_library.cpp
)
target_link_libraries(test_music_library PRIVATE
    persistence
    Qt6::Test
)

add_executable(test_stats_database
    test_stats_database.cpp
)
target_link_libraries(test_stats_database PRIVATE
    persistence
    Qt6::Test
)

add_executable(test_stats
    test_stats.cpp
)
target_link_libraries(test_stats PRIVATE
    persistence
    Qt6::Test
)

add_executable(test_playback_tracker
    test_playback_tracker.cpp
)
target_link_libraries(test_playback_tracker PRIVATE
    persistence
    Qt6::Test
)

add_executable(test_recommendations
    test_recommendations.cpp
)
target_link_libraries(test_recommendations PRIVATE
    persistence
    Qt6::Test
)

add_executable(test_lyrics
    test_lyrics.cpp
)
target_link_libraries(test_lyrics PRIVATE
    services
    Qt6::Test
)

add_executable(test_http
    test_http.cpp
)
target_link_libraries(test_http PRIVATE
    services
    Qt6::Test
)

add_executable(test_musicbrainz
    test_musicbrainz.cpp
)
target_link_libraries(test_musicbrainz PRIVATE
    services
    Qt6::Test
)

add_test(NAME test_database COMMAND test_database)
add_test(NAME test_music_library COMMAND test_music_library)
add_test(NAME test_stats_database COMMAND test_stats_database)
add_test(NAME test_stats COMMAND test_stats)
add_test(NAME test_playback_tracker COMMAND test_playback_tracker)
add_test(NAME test_recommendations COMMAND test_recommendations)
add_test(NAME test_lyrics COMMAND test_lyrics)
add_test(NAME test_http COMMAND test_http)
add_test(NAME test_musicbrainz COMMAND test_musicbrainz)
