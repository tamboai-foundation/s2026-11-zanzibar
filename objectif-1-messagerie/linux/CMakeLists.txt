cmake_minimum_required(VERSION 3.16)

project(NGoma VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Quick QuickControls2 Sql Multimedia)

qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(appNGoma
    src/main.cpp
)

# Singletons QML : Theme (charte rouge) et AppBridge (façade entre QML et les bridges C++)
set_source_files_properties(qml/Theme.qml qml/AppBridge.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(appNGoma
    URI ai.tambo.foundation.ngoma
    VERSION 1.0
    QML_FILES
        qml/CallsScreen.qml
        qml/CommunitiesScreen.qml
        qml/Main.qml
        qml/Theme.qml
        qml/AppBridge.qml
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
    )

# TModeler C++ via FetchContent (même schéma que cpp/tests/qtcreator)
include(FetchContent)

FetchContent_Declare(
    TModeler
    GIT_REPOSITORY https://github.com/eclipse-tmodeler/tmodeler-cpp.git
    GIT_TAG v1.0.0
)
FetchContent_MakeAvailable(TModeler)
FetchContent_GetProperties(TModeler SOURCE_DIR TMODELER_SOURCE_DIR)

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
    PRIVATE "${TMODELER_SOURCE_DIR}/include"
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
target_sources(appNGoma PRIVATE
    src/MessagingBridge.cpp
)

target_sources(appNGoma PRIVATE
    src/media/MediaStorage.hpp
    src/media/MediaStorage.cpp
)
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
    PRIVATE Qt6::Multimedia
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
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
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

    qt_add_executable(account_bridge_test
        tests/accounts/AccountBridgeTest.cpp

        src/models.h
        src/models.cpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(account_bridge_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(account_bridge_test
        PRIVATE src
    )

    target_link_libraries(account_bridge_test
        PRIVATE
            Qt6::Core
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME accounts_reliability
        COMMAND account_bridge_test
    )

    qt_add_executable(direct_conversation_test
        tests/messaging/DirectConversationTest.cpp

        src/models.h
        src/models.cpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(direct_conversation_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(direct_conversation_test
        PRIVATE src
    )

    target_compile_definitions(direct_conversation_test
        PRIVATE QML_APPBRIDGE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/AppBridge.qml"
    )

    target_link_libraries(direct_conversation_test
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Qml
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME direct_conversation_by_id
        COMMAND direct_conversation_test
    )

    qt_add_executable(messaging_signals_test
        tests/messaging/MessagingSignalsTest.cpp

        src/models.h
        src/models.cpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(messaging_signals_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(messaging_signals_test
        PRIVATE src
    )

    target_compile_definitions(messaging_signals_test
        PRIVATE
            QML_APPBRIDGE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/AppBridge.qml"
            QML_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
    )

    target_link_libraries(messaging_signals_test
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Quick
            Qt6::Qml
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME messaging_signals_refresh
        COMMAND messaging_signals_test
    )

    qt_add_executable(messaging_reliability_test
        tests/messaging/MessagingReliabilityTest.cpp

        src/models.h
        src/models.cpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(messaging_reliability_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(messaging_reliability_test
        PRIVATE src
    )

    target_compile_definitions(messaging_reliability_test
        PRIVATE QML_APPBRIDGE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/AppBridge.qml"
    )

    target_link_libraries(messaging_reliability_test
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Qml
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME messaging_reliability
        COMMAND messaging_reliability_test
    )

    qt_add_executable(messaging_atomicity_test
        tests/messaging/MessagingAtomicityTest.cpp

        src/models.h
        src/models.cpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(messaging_atomicity_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(messaging_atomicity_test
        PRIVATE src
    )

    target_link_libraries(messaging_atomicity_test
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Qml
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME messaging_atomicity
        COMMAND messaging_atomicity_test
    )

    qt_add_executable(atomicity_cross_domain_test
        tests/core/AtomicityCrossDomainTest.cpp

        src/models.h
        src/models.cpp
        src/core/SqliteTransaction.hpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(atomicity_cross_domain_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(atomicity_cross_domain_test
        PRIVATE src
    )

    target_link_libraries(atomicity_cross_domain_test
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME atomicity_cross_domain
        COMMAND atomicity_cross_domain_test
    )

    qt_add_executable(conversation_management_test
        tests/messaging/ConversationManagementTest.cpp

        src/models.h
        src/models.cpp
        src/core/SqliteTransaction.hpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(conversation_management_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(conversation_management_test
        PRIVATE src
    )

    target_compile_definitions(conversation_management_test
        PRIVATE
            QML_APPBRIDGE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/AppBridge.qml"
            QML_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
    )

    target_link_libraries(conversation_management_test
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Quick
            Qt6::Qml
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME conversation_management
        COMMAND conversation_management_test
    )

    qt_add_executable(message_search_read_test
        tests/messaging/MessageSearchAndReadTest.cpp

        src/models.h
        src/models.cpp
        src/core/SqliteTransaction.hpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(message_search_read_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(message_search_read_test
        PRIVATE src
    )

    target_compile_definitions(message_search_read_test
        PRIVATE
            QML_APPBRIDGE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/AppBridge.qml"
            QML_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
    )

    target_link_libraries(message_search_read_test
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Quick
            Qt6::Qml
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME message_search_read
        COMMAND message_search_read_test
    )

    qt_add_executable(attachment_messaging_test
        tests/messaging/AttachmentMessagingTest.cpp

        src/models.h
        src/models.cpp
        src/core/SqliteTransaction.hpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(attachment_messaging_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(attachment_messaging_test
        PRIVATE src
    )

    target_compile_definitions(attachment_messaging_test
        PRIVATE
            QML_APPBRIDGE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/qml/AppBridge.qml"
            QML_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
    )

    target_link_libraries(attachment_messaging_test
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Quick
            Qt6::Qml
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME attachment_messaging
        COMMAND attachment_messaging_test
    )

    qt_add_executable(media_lifecycle_test
        tests/media/MediaLifecycleTest.cpp

        src/models.h
        src/models.cpp
        src/core/SqliteTransaction.hpp
        src/media/MediaStorage.hpp
        src/media/MediaStorage.cpp
        src/accounts/AccountBridge.hpp
        src/accounts/AccountBridge.cpp
        src/MessagingBridge.hpp
        src/MessagingBridge.cpp
        src/publications/publications_models.hpp
        src/publications/publications_models.cpp
        src/publications/PublicationsBridge.hpp
        src/publications/PublicationsBridge.cpp
    )

    target_sources(media_lifecycle_test PRIVATE
        $<TARGET_OBJECTS:ngoma_tmodeler_tmsdeep_patch>
    )

    target_include_directories(media_lifecycle_test
        PRIVATE src
    )

    target_compile_definitions(media_lifecycle_test
        PRIVATE
            QML_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
    )

    target_link_libraries(media_lifecycle_test
        PRIVATE
            Qt6::Core
            Qt6::Gui
            Qt6::Qml
            Qt6::Sql
            TModeler
            TModelerQtAdapter
            nlohmann_json::nlohmann_json
    )

    add_test(
        NAME media_lifecycle
        COMMAND media_lifecycle_test
    )

endif()
