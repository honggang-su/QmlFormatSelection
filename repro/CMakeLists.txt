cmake_minimum_required(VERSION 3.16)

project(QfsRepro)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(QtCreator REQUIRED COMPONENTS QmlJS)

add_executable(QfsRepro
    main.cpp
    ../qmlselectionformatter.cpp
    ../qmlselectionformatter.h
)

target_include_directories(QfsRepro PRIVATE ..)

target_link_libraries(QfsRepro PRIVATE
    Qt::Core
    QtCreator::QmlJS
)

add_executable(QfsTokens
    tokens.cpp
)

target_link_libraries(QfsTokens PRIVATE
    Qt::Core
    QtCreator::QmlJS
)
