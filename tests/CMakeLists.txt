# Тесты линкуются с тем же таргетом library, что и приложение.
# Qt Test уже входит в Qt6::Test — отдельная зависимость (Catch2) не нужна.
find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(tst_playlist test_playlist.cpp)
target_link_libraries(tst_playlist PRIVATE library Qt6::Test)
add_test(NAME playlist COMMAND tst_playlist)

add_executable(tst_musiclibrary test_musiclibrary.cpp)
target_link_libraries(tst_musiclibrary PRIVATE library Qt6::Test)
add_test(NAME musiclibrary COMMAND tst_musiclibrary)

add_executable(tst_playliststore test_playliststore.cpp)
target_link_libraries(tst_playliststore PRIVATE library Qt6::Test)
add_test(NAME playliststore COMMAND tst_playliststore)

add_executable(tst_gui test_gui.cpp)
target_link_libraries(tst_gui PRIVATE gui Qt6::Test)
add_test(NAME gui COMMAND tst_gui)
set_tests_properties(gui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
