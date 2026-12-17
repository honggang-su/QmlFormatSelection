cmake_minimum_required(VERSION 3.16)

# Remove when sharing with others.
list(APPEND CMAKE_PREFIX_PATH "D:/Qt/Qt5.15.2/Tools/QtCreator/lib/cmake/QtCreator")

project(QmlFormatSelection)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(QtCreator REQUIRED COMPONENTS Core QmlJS)
find_package(Qt6 COMPONENTS Widgets QmlDomPrivate QmlFormatPrivate QmlToolingSettingsPrivate REQUIRED)

# Add a CMake option that enables building your plugin with tests.
# You don't want your released plugin binaries to contain tests,
# so make that default to 'NO'.
# Enable tests by passing -DWITH_TESTS=ON to CMake.
option(WITH_TESTS "Builds with tests" NO)

if(WITH_TESTS)
    # Look for QtTest
    find_package(Qt6 REQUIRED COMPONENTS Test)

    # Tell CMake functions like add_qtc_plugin about the QtTest component.
    set(IMPLICIT_DEPENDS Qt::Test)

    # Enable ctest for auto tests.
    enable_testing()
endif()

add_qtc_plugin(QmlFormatSelection
    PLUGIN_DEPENDS
        QtCreator::Core
        QtCreator::TextEditor
        QtCreator::QmlJSEditor
    DEPENDS
        Qt::Widgets
        Qt::QmlDomPrivate
        Qt::QmlFormatPrivate
        Qt::QmlToolingSettingsPrivate
        QtCreator::ExtensionSystem
        QtCreator::QmlJS
        QtCreator::Utils
    SOURCES
        .github/workflows/build_cmake.yml
        .github/workflows/README.md
        README.md
        src/qmlformatselection.cpp
        src/qmlformatselectionconstants.h
        src/qmlformatselectiontr.h
)

target_sources(QmlFormatSelection
    PRIVATE
        src/qmlformat/qmlformat.h src/qmlformat/qmlformat.cpp
        src/qmlformat/qmllexer.h src/qmlformat/qmllexer.cpp
        src/qmlformat/qmltokenparser.h
        src/qmlformat/qmltokenparser.cpp
        src/qmlformat/qmlunwrappedlinebuilder.h src/qmlformat/qmlunwrappedlinebuilder.cpp
        src/qmlformat/qmlformatengine.h src/qmlformat/qmlformatengine.cpp
        src/StressTest.qml
)

target_include_directories(QmlFormatSelection PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/qmlformat
)

# Enable the Run button in Qt Creator
get_target_property(QtCreatorCorePath QtCreator::Core LOCATION)
find_program(QtCreatorExecutable
    NAMES
        qtcreator "Qt Creator"
    PATHS
        "${QtCreatorCorePath}/../../../bin"
        "${QtCreatorCorePath}/../../../MacOS"
    NO_DEFAULT_PATH
)
if(QtCreatorExecutable)
    add_custom_target(RunQtCreator
        COMMAND ${QtCreatorExecutable} -pluginpath $<TARGET_FILE_DIR:QmlFormatSelection>
        DEPENDS QmlFormatSelection
    )
    set_target_properties(RunQtCreator PROPERTIES FOLDER "qtc_runnable")
endif()
