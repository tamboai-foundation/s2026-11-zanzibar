cmake_minimum_required(VERSION 3.16)

project(NGoma VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Quick QuickControls2 Sql)

qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(appNGoma
    src/main.cpp
)

# Singletons QML : Theme (charte rouge) et MockBridge (mock du pont UI <-> TModeler)
set_source_files_properties(qml/Theme.qml qml/MockBridge.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(appNGoma
    URI ai.tambo.foundation.ngoma
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        qml/MockBridge.qml
        qml/SplashScreen.qml
        qml/AuthScreen.qml
        qml/HomeScreen.qml
        qml/ConversationView.qml
        qml/Avatar.qml
        qml/AppShell.qml
        qml/VideosScreen.qml
        qml/PeopleScreen.qml
        qml/ProfileScreen.qml
        qml/PostMiniature.qml
        qml/CommentLine.qml
    SOURCES
        src/models.h
        src/models.cpp
        src/viewmodels.hpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/MessagingBridge.hpp
)

# TModeler C++ via FetchContent (même schéma que cpp/tests/qtcreator)
include(FetchContent)

FetchContent_Declare(
    TModeler
    GIT_REPOSITORY https://github.com/TTT-GH/TModeler.git
    GIT_TAG 9dd666abba67eddc68a253a97ce5ee4a063485b4
    SOURCE_SUBDIR cpp
)
FetchContent_MakeAvailable(TModeler)
FetchContent_GetProperties(TModeler SOURCE_DIR TMODELER_SOURCE_DIR)

set(NGOMA_TMODELER_COMPAT_PATCH
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/tmodeler-patches/legacy-compat.patch")

if(NOT EXISTS "${NGOMA_TMODELER_COMPAT_PATCH}")
    message(FATAL_ERROR "Patch de compatibilité TModeler introuvable.")
endif()

execute_process(
    COMMAND git apply --check "${NGOMA_TMODELER_COMPAT_PATCH}"
    WORKING_DIRECTORY "${TMODELER_SOURCE_DIR}"
    RESULT_VARIABLE TMODELER_PATCH_CHECK
    OUTPUT_QUIET
    ERROR_QUIET
)

if(TMODELER_PATCH_CHECK EQUAL 0)

    execute_process(
        COMMAND git apply "${NGOMA_TMODELER_COMPAT_PATCH}"
        WORKING_DIRECTORY "${TMODELER_SOURCE_DIR}"
        RESULT_VARIABLE TMODELER_PATCH_APPLY
    )

    if(NOT TMODELER_PATCH_APPLY EQUAL 0)
        message(FATAL_ERROR "Application du patch TModeler impossible.")
    endif()

else()

    execute_process(
        COMMAND git apply --reverse --check "${NGOMA_TMODELER_COMPAT_PATCH}"
        WORKING_DIRECTORY "${TMODELER_SOURCE_DIR}"
        RESULT_VARIABLE TMODELER_PATCH_REVERSE
        OUTPUT_QUIET
        ERROR_QUIET
    )

    if(NOT TMODELER_PATCH_REVERSE EQUAL 0)
        message(FATAL_ERROR "Patch TModeler incompatible avec cette version.")
    endif()

    message(STATUS "Patch de compatibilité déjà appliqué.")

endif()


FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.2
)
FetchContent_MakeAvailable(nlohmann_json)
add_library(ngoma_tmodeler_tmsdeep_patch OBJECT
    third_party/tmodeler-patches/TmsDeep.cpp
)

target_include_directories(ngoma_tmodeler_tmsdeep_patch
    PRIVATE "${TMODELER_SOURCE_DIR}/cpp/include"
)

target_link_libraries(ngoma_tmodeler_tmsdeep_patch
    PRIVATE nlohmann_json::nlohmann_json
)

target_compile_features(ngoma_tmodeler_tmsdeep_patch
    PRIVATE cxx_std_20
)

set_target_properties(ngoma_tmodeler_tmsdeep_patch
    PROPERTIES POSITION_INDEPENDENT_CODE ON
)

qt_add_resources(appNGoma "icon" PREFIX "/" FILES ngoma.png)

target_include_directories(appNGoma PRIVATE src)

set_target_properties(appNGoma PROPERTIES
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

target_link_libraries(appNGoma
    PRIVATE Qt6::Quick
    PRIVATE Qt6::QuickControls2
    PRIVATE Qt6::Sql
    PRIVATE TModeler
    PRIVATE TModelerQtAdapter
    PUBLIC nlohmann_json::nlohmann_json
)

include(GNUInstallDirs)
install(TARGETS appNGoma
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
target_sources(appNGoma PRIVATE
    src/publications/PublicationsBridge.hpp
    src/publications/PublicationsBridge.cpp
)

target_sources(appNGoma PRIVATE
    src/accounts/AccountBridge.hpp
    src/accounts/AccountBridge.cpp
)

target_sources(appNGoma PRIVATE
    $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
)
# ============================================================
# TESTS AUTOMATISES : PUBLICATIONS ET INTERACTIONS
# ============================================================

include(CTest)

if(BUILD_TESTING)

    qt_add_executable(publications_security_test
        tests/publications/PublicationsSecurityTest.cpp

        src/models.h
        src/models.cpp

        src/publications/publications_models.hpp
        src/publications/publications_models.cpp

        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(publications_security_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(publications_security_test
        PRIVATE src
    )

    target_link_libraries(publications_security_test
    PRIVATE
        Qt6::Core
        Qt6::Sql
        TModeler
        TModelerQtAdapter
        nlohmann_json::nlohmann_json
)

    add_test(
        NAME publications_security
        COMMAND publications_security_test
    )

endif()
