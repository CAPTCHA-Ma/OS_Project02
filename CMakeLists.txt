cmake_minimum_required(VERSION 3.14)
project(MemoryManager VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W3 /utf-8)
else()
    add_compile_options(-Wall -Wextra -pedantic)
endif()

set(SOURCES
    main.cpp
    dynamic_partition/free_chain.cpp
    dynamic_partition/algorithms.cpp
    dynamic_partition/memory_manager.cpp
    dynamic_partition/process_generator.cpp
    demand_paging/paging_manager.cpp
    demand_paging/instruction_generator.cpp
)

set(INCLUDE_DIRS
    core/
    dynamic_partition/
    demand_paging/
    third_party/
    . 
)

add_executable(memory_manager ${SOURCES})
target_include_directories(memory_manager PRIVATE ${INCLUDE_DIRS})

if(WIN32)
    target_compile_definitions(memory_manager PRIVATE _WIN32_WINNT=0x0A00)
    target_link_libraries(memory_manager PRIVATE ws2_32)
endif()

add_custom_command(TARGET memory_manager POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E remove_directory "$<TARGET_FILE_DIR:memory_manager>/web"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_SOURCE_DIR}/web" "$<TARGET_FILE_DIR:memory_manager>/web"
    COMMENT "Copying web/ to build directory"
)
