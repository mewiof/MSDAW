cmake_minimum_required(VERSION 3.20)
project(MSDAW C CXX)

# editor passes Shalltear_ROOT, elsewhere set SHALLTEAR_SDK
find_package(Shalltear REQUIRED)

add_subdirectory(Core)

file(GLOB_RECURSE MSDAW_SOURCES CONFIGURE_DEPENDS "Source/*.cpp" "Source/*.h")
if(WIN32)
	list(FILTER MSDAW_SOURCES EXCLUDE REGEX "/Platform/Linux/")
	set(MSDAW_LIBRARIES psapi)
else()
	list(FILTER MSDAW_SOURCES EXCLUDE REGEX "/Platform/Windows/")
endif()

include(CMake/Notices.cmake)

shalltear_add_module(MSDAW SOURCES ${MSDAW_SOURCES} "${MSDAW_NOTICE_SOURCE}")
target_include_directories(MSDAW PRIVATE Source)
target_compile_options(MSDAW PRIVATE -Wall -Wextra -Werror)
target_link_libraries(MSDAW PRIVATE MSDAWCore ${MSDAW_LIBRARIES})
target_compile_definitions(MSDAW PRIVATE MSDAW_CONSOLE_NAME="MSDAWConsole${CMAKE_EXECUTABLE_SUFFIX}")

add_dependencies(MSDAW MSDAWConsole)
if(NOT WIN32)
	target_link_options(MSDAWConsole PRIVATE -static-libstdc++ $<$<CONFIG:Release>:-Wl,-s>)
	target_link_libraries(MSDAWConsole PRIVATE -l:libc++abi.a)
endif()
if(SHALLTEAR_PLAYER_OUTPUT_DIRECTORY)
	set_target_properties(MSDAWConsole PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${SHALLTEAR_PLAYER_OUTPUT_DIRECTORY}")
else()
	target_compile_definitions(MSDAW PRIVATE MSDAW_CONSOLE="$<TARGET_FILE:MSDAWConsole>")
endif()
