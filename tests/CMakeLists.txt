# Тесты линкуются с тем же таргетом library, что и приложение.
# Qt Test уже входит в Qt6::Test — отдельная зависимость (Catch2) не нужна.
find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(test_database test_database.cpp)
target_link_libraries(test_database PRIVATE library Qt6::Test)
add_test(NAME test_database COMMAND test_database)

add_executable(test_music_library test_music_library.cpp)
target_link_libraries(test_music_library PRIVATE library Qt6::Test)
add_test(NAME test_music_library COMMAND test_music_library)

add_executable(test_stats_database test_stats_database.cpp)
target_link_libraries(test_stats_database PRIVATE library Qt6::Test)
add_test(NAME test_stats_database COMMAND test_stats_database)

add_executable(test_stats test_stats.cpp)
target_link_libraries(test_stats PRIVATE library Qt6::Test)
add_test(NAME test_stats COMMAND test_stats)

add_executable(test_playback_tracker test_playback_tracker.cpp)
target_link_libraries(test_playback_tracker PRIVATE library Qt6::Test)
add_test(NAME test_playback_tracker COMMAND test_playback_tracker)

add_executable(test_recommendations test_recommendations.cpp)
target_link_libraries(test_recommendations PRIVATE library Qt6::Test)
add_test(NAME test_recommendations COMMAND test_recommendations)

add_executable(test_lyrics test_lyrics.cpp)
target_link_libraries(test_lyrics PRIVATE services Qt6::Test)
add_test(NAME test_lyrics COMMAND test_lyrics)

add_executable(test_http test_http.cpp)
target_link_libraries(test_http PRIVATE services Qt6::Test)
add_test(NAME test_http COMMAND test_http)

add_executable(test_musicbrainz test_musicbrainz.cpp)
target_link_libraries(test_musicbrainz PRIVATE services Qt6::Test)
add_test(NAME test_musicbrainz COMMAND test_musicbrainz)

add_executable(test_listenbrainz test_listenbrainz.cpp)
target_link_libraries(test_listenbrainz PRIVATE services Qt6::Test)
add_test(NAME test_listenbrainz COMMAND test_listenbrainz)

add_executable(tst_playlist test_playlist.cpp)
target_link_libraries(tst_playlist PRIVATE library Qt6::Test)
add_test(NAME playlist COMMAND tst_playlist)

add_executable(tst_musiclibrary test_musiclibrary.cpp)
target_link_libraries(tst_musiclibrary PRIVATE library Qt6::Test)
add_test(NAME musiclibrary COMMAND tst_musiclibrary)

add_executable(tst_playliststore test_playliststore.cpp)
target_link_libraries(tst_playliststore PRIVATE library Qt6::Test)
add_test(NAME playliststore COMMAND tst_playliststore)

add_executable(test_equalizer test_equalizer.cpp)
target_link_libraries(test_equalizer PRIVATE gui Qt6::Test)
add_test(NAME equalizer COMMAND test_equalizer)
set_tests_properties(equalizer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(tst_gui test_gui.cpp)
target_link_libraries(tst_gui PRIVATE gui Qt6::Test)
add_test(NAME gui COMMAND tst_gui)
set_tests_properties(gui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

if(TARGET Qt6::DBus)
    add_executable(test_mpris test_mpris.cpp)
    target_link_libraries(test_mpris PRIVATE gui Qt6::Test Qt6::DBus)
    add_test(NAME test_mpris COMMAND test_mpris)
    set_tests_properties(test_mpris PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
