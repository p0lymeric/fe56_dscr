cmake_minimum_required(VERSION 3.19)
project(c13 LANGUAGES C CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets WebSockets OpenGLWidgets)

# enable use of qrc resource files
set(CMAKE_AUTORCC ON)

qt_standard_project_setup()

qt_add_executable(c13
    WIN32 MACOSX_BUNDLE
    main.cpp
    maincore.h maincore.cpp
    mainwindow.h mainwindow.cpp mainwindow.ui

    assets/assets.qrc

    network/dscrclient.h network/dscrclient.cpp

    protocol/dscrtypes.h protocol/dscrtypes.cpp
    protocol/dscrgoodies.h protocol/dscrgoodies.cpp

    database/database.h database/database.cpp
    database/dictionary.h database/dictionary.cpp
    database/peerinomicon.h database/peerinomicon.cpp
    database/settings.h database/settings.cpp
    database/sqlite3wrap.h database/sqlite3wrap.cpp
    database/transmissionprocessor.h database/transmissionprocessor.cpp
    database/wsmessagelog.h database/wsmessagelog.cpp

    models/dictionarytablemodel.h models/dictionarytablemodel.cpp
    models/dictionarytablefilterproxymodel.h models/dictionarytablefilterproxymodel.cpp
    models/chatmodel.h models/chatmodel.cpp
    models/messagecompleter.h models/messagecompleter.cpp
    models/messagesyntaxhighlighter.h models/messagesyntaxhighlighter.cpp
    models/peertablefilterproxymodel.h models/peertablefilterproxymodel.cpp
    models/peertablemodel.h models/peertablemodel.cpp

    widgets/chatmessageuserdata.h
    widgets/chatroomtab.h widgets/chatroomtab.cpp
    widgets/connectionpill.h widgets/connectionpill.cpp widgets/connectionpill.ui
    widgets/dictionarylongeditor.h widgets/dictionarylongeditor.cpp widgets/dictionarylongeditor.ui
    widgets/glorpviewer.h widgets/glorpviewer.cpp
    widgets/mamusicplayer.h widgets/mamusicplayer.cpp
    widgets/messagetextedit.h widgets/messagetextedit.cpp
    widgets/serverconnectdialog.h widgets/serverconnectdialog.cpp widgets/serverconnectdialog.ui

    third_party/miniaudio/miniaudio.c
    third_party/sqlite/sqlite3.c

)

target_link_libraries(c13
    PRIVATE
        Qt::Core
        Qt::Widgets
        Qt::WebSockets
        Qt::OpenGLWidgets
)

target_include_directories(c13
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniaudio
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/json
)

# TODO probably port symbolizer to C++
if(NOT DEFINED RUST_TARGET_PATH)
    target_link_libraries(c13 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../rust/target/$<IF:$<CONFIG:Debug>,debug,release>/${CMAKE_STATIC_LIBRARY_PREFIX}fe56${CMAKE_STATIC_LIBRARY_SUFFIX}")
else()
    target_link_libraries(c13 PRIVATE "${RUST_TARGET_PATH}/${CMAKE_STATIC_LIBRARY_PREFIX}fe56${CMAKE_STATIC_LIBRARY_SUFFIX}")
endif()

if(WIN32)
    # cargo rustc -p fe56_capi --release -- --print native-static-libs
    target_link_libraries(c13 PRIVATE kernel32 ntdll userenv ws2_32 dbghelp synchronization)
endif()
target_include_directories(c13 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../rust/crates/fe56_capi/include)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /permissive-)
else()
    target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra -Wpedantic)
    # target_compile_options(${PROJECT_NAME} PRIVATE -fsanitize=address,undefined)
    # target_link_options(${PROJECT_NAME} PRIVATE -fsanitize=address,undefined)
endif()

# Generate c13-portable-data so test runs do not clobber user profile state
if(APPLE)
    # BUNDLE DESTINATION
    set(C13_PORTABLE_DATA_DIR c13-portable-data)
else()
    # RUNTIME DESTINATION
    set(C13_PORTABLE_DATA_DIR ${CMAKE_INSTALL_BINDIR}/c13-portable-data)
endif()
install(DIRECTORY DESTINATION ${C13_PORTABLE_DATA_DIR})

install(TARGETS c13
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET c13
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
if(WIN32)
    install(SCRIPT ${deploy_script})
endif()
