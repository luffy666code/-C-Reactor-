cmake_minimum_required(VERSION 3.16)

project(LiveReactorServer
    VERSION 0.1.0
    DESCRIPTION "C++17 Reactor based live room backend service skeleton"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

include_directories(${PROJECT_SOURCE_DIR}/include)
find_package(Threads REQUIRED)
option(BUILD_TESTING "Build unit tests" OFF)
include(CTest)

find_path(HIREDIS_INCLUDE_DIR hiredis/hiredis.h)
find_library(HIREDIS_LIBRARY hiredis)
if(NOT HIREDIS_INCLUDE_DIR OR NOT HIREDIS_LIBRARY)
    message(FATAL_ERROR "hiredis not found. Install hiredis development package, e.g. sudo apt install libhiredis-dev")
endif()

find_path(MYSQL_INCLUDE_DIR mysql/mysql.h)
find_library(MYSQL_LIBRARY mysqlclient)
if(NOT MYSQL_INCLUDE_DIR OR NOT MYSQL_LIBRARY)
    message(FATAL_ERROR "mysqlclient not found. Install MySQL development package, e.g. sudo apt install default-libmysqlclient-dev")
endif()

add_library(live_reactor
    src/base/ThreadPool.cpp
    src/base/TimerManager.cpp
    src/business/DanmuService.cpp
    src/business/Room.cpp
    src/business/RoomManager.cpp
    src/cache/RedisClient.cpp
    src/db/MySQLConnection.cpp
    src/db/MySQLConnectionPool.cpp
    src/log/AsyncLogger.cpp
    src/log/LogBuffer.cpp
    src/log/Logger.cpp
    src/log/LogLevel.cpp
    src/limit/IpConnectionLimiter.cpp
    src/limit/RateLimiter.cpp
    src/net/Channel.cpp
    src/net/EpollPoller.cpp
    src/net/EventLoop.cpp
    src/net/InetAddress.cpp
    src/net/Socket.cpp
    src/net/TcpConnection.cpp
    src/net/TcpServer.cpp
    src/protocol/JsonCodec.cpp
    src/repository/DanmuRepository.cpp
)

target_include_directories(live_reactor
    PUBLIC
        ${PROJECT_SOURCE_DIR}/include
        ${HIREDIS_INCLUDE_DIR}
        ${MYSQL_INCLUDE_DIR}
)
target_link_libraries(live_reactor PUBLIC Threads::Threads ${HIREDIS_LIBRARY} ${MYSQL_LIBRARY})

add_executable(echo_server examples/echo_server.cpp)
target_link_libraries(echo_server PRIVATE live_reactor)

add_executable(live_room_server examples/live_room_server.cpp)
target_link_libraries(live_room_server PRIVATE live_reactor)

add_executable(benchmark_client tools/benchmark_client.cpp)
target_link_libraries(benchmark_client PRIVATE Threads::Threads)

if(BUILD_TESTING)
    find_package(GTest QUIET)
    if(NOT GTest_FOUND)
        include(FetchContent)
        FetchContent_Declare(
            googletest
            URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
        )
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(googletest)
    endif()

    if(TARGET GTest::gtest_main)
        set(LIVE_ROOM_GTEST_MAIN GTest::gtest_main)
    elseif(TARGET GTest::Main)
        set(LIVE_ROOM_GTEST_MAIN GTest::Main)
    elseif(TARGET gtest_main)
        set(LIVE_ROOM_GTEST_MAIN gtest_main)
    else()
        message(FATAL_ERROR "gtest main target not found")
    endif()

    add_executable(live_room_tests
        tests/test_json_codec.cpp
        tests/test_room_manager.cpp
        tests/test_rate_limiter.cpp
        tests/test_ip_connection_limiter.cpp
        tests/test_timer_manager.cpp
        tests/test_object_pool.cpp
    )

    target_link_libraries(live_room_tests
        PRIVATE
            live_reactor
            ${LIVE_ROOM_GTEST_MAIN}
    )

    add_test(NAME live_room_tests COMMAND live_room_tests)
endif()
