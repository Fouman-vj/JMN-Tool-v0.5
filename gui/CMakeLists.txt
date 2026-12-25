cmake_minimum_required(VERSION 3.16)
project(jmn_gui CXX)
# ohne Angabe optimiert bauen, sonst kommt die Audioberechnung nicht nach
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(imgui URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.5.tar.gz)
FetchContent_MakeAvailable(imgui)
find_package(SDL2 REQUIRED)
find_package(OpenGL REQUIRED)
find_package(X11 REQUIRED)
add_executable(jmn_gui gui.cpp XEmbed.cpp
  ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(jmn_gui PRIVATE ../src ../third_party ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends ${SDL2_INCLUDE_DIRS})
target_link_libraries(jmn_gui PRIVATE ${SDL2_LIBRARIES} OpenGL::GL X11::X11 pthread dl m)

# Hardware-MIDI fuer den Synth (Paket libasound2-dev)
find_package(ALSA)
if(ALSA_FOUND)
  target_compile_definitions(jmn_gui PRIVATE JMN_ALSA)
  target_link_libraries(jmn_gui PRIVATE ALSA::ALSA)
else()
  message(WARNING "ALSA nicht gefunden: Synth ohne Hardware-MIDI")
endif()
