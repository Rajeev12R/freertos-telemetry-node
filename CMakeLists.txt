cmake_minimum_required(VERSION 3.16)

if(DEFINED ENV{IDF_PATH})
    include($ENV{IDF_PATH}/tools/cmake/project.cmake)
    project(freertos_telemetry_node)
else()
    project(freertos_telemetry_node C)
    set(CMAKE_C_STANDARD 11)
    find_package(Threads REQUIRED)
    add_executable(telemetry_demo
        main/src/freertos_posix_sim.c
        main/src/telemetry_tasks.c
        main/src/main.c
    )
    target_include_directories(telemetry_demo PRIVATE main/include)
    target_link_libraries(telemetry_demo PRIVATE Threads::Threads)
endif()
