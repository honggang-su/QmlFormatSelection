cmake_minimum_required(VERSION 3.16)

project(QfsTernaryTest)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core)

add_executable(QfsTernaryTest
    main.cpp
    ../../qmlformat/qmllexer.cpp
    ../../qmlformat/qmltokenparser.cpp
    ../../qmlformat/qmlunwrappedlinebuilder.cpp
    ../../qmlformat/qmlformatengine.cpp
    ../../qmlformat/qmlformat.cpp
)

target_include_directories(QfsTernaryTest PRIVATE ../../qmlformat)

target_link_libraries(QfsTernaryTest PRIVATE Qt::Core)
