cmake_minimum_required(VERSION 3.21)
project(VesselAdmin VERSION 0.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qt's WrapVulkanHeaders otherwise picks up a sibling MSYS2 prefix (mingw64)
# first, whose msvcrt headers break libstdc++ from ucrt64. Pin it to the
# compiler's own prefix.
if(MINGW AND NOT DEFINED Vulkan_INCLUDE_DIR)
  get_filename_component(_tc_prefix "${CMAKE_CXX_COMPILER}" DIRECTORY)
  get_filename_component(_tc_prefix "${_tc_prefix}" DIRECTORY)
  set(Vulkan_INCLUDE_DIR "${_tc_prefix}/include" CACHE PATH "")
  set(Vulkan_LIBRARY "${_tc_prefix}/lib/libvulkan-1.dll.a" CACHE FILEPATH "")
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2)
qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(vessel-admin WIN32
  src/main.cpp
  src/HostTransport.h
  src/HttpsTransport.h src/HttpsTransport.cpp
  src/HostClient.h src/HostClient.cpp
  app.rc
)

set(QML_SOURCES
  qml/Main.qml qml/Theme.qml qml/SmoothWheel.qml qml/Page.qml qml/Btn.qml qml/Field.qml
  qml/ClientsPage.qml qml/StatusPage.qml qml/KeyEditor.qml qml/CameraPage.qml
  qml/SettingsPage.qml qml/LogsPage.qml)

# Flatten into the module root. Left under qml/, each file's implicit
# directory import sees Theme.qml as a plain type and shadows the singleton.
foreach(f IN LISTS QML_SOURCES)
  get_filename_component(n "${f}" NAME)
  set_source_files_properties(${f} PROPERTIES QT_RESOURCE_ALIAS ${n})
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(vessel-admin
  URI VesselAdmin
  QML_FILES ${QML_SOURCES}
  RESOURCES
    assets/vessel-admin.ico
)

target_link_libraries(vessel-admin PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2)
