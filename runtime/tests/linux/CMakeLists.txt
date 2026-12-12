cmake_minimum_required(VERSION 3.25)
project(nsmbw_linux_launcher_tests LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(runtime "${CMAKE_CURRENT_LIST_DIR}/../..")
include(CTest)
option(NSMBW_LINUX_CORE_TESTS_ONLY "Build tests without fetching SDL3 or ImGui" OFF)

add_library(libco STATIC "${runtime}/third_party/libco/libco.c")
target_include_directories(libco PUBLIC "${runtime}/third_party/libco")
add_executable(fiber_stack fiber_stack.cpp)
target_include_directories(fiber_stack PRIVATE "${runtime}/include")
target_link_libraries(fiber_stack PRIVATE libco)
add_executable(memory_fault memory_fault.cpp)
target_include_directories(memory_fault PRIVATE "${runtime}/include")

add_test(NAME fiber_stack COMMAND fiber_stack)
add_test(NAME memory_fault COMMAND memory_fault)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(config_paths config_paths.cpp)
target_include_directories(config_paths PRIVATE "${runtime}/include" "${runtime}/third_party/toml11")
target_compile_definitions(config_paths PRIVATE MKW_RUNTIME_PRODUCT_NSMBW)
add_test(NAME config_paths COMMAND Python3::Interpreter
    "${CMAKE_CURRENT_LIST_DIR}/test_config_paths.py" $<TARGET_FILE:config_paths>)
add_test(NAME build_driver COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_build_from_disc_linux.py")
add_test(NAME expand_embeds COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_expand_embeds.py")
set_tests_properties(expand_embeds PROPERTIES ENVIRONMENT "CXX=${CMAKE_CXX_COMPILER}")

add_test(NAME e2_code_audit COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_audit_e2_code.py")
add_test(NAME reference_revision_audit COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_audit_reference_revisions.py")
add_test(NAME k_audit COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_k_audit.py")
add_test(NAME w_audit COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_w_audit.py")
add_test(NAME j1_mapping COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_j1_mapping.py")
add_test(NAME j2_mapping COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_j2_mapping.py")
add_test(NAME p2_mapping COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_p2_mapping.py")
add_test(NAME version_mapping COMMAND Python3::Interpreter
    "${runtime}/../projects/nsmbw/tools/test_version_mapping.py")
foreach(version IN ITEMS P1 E1 E2 J1 J2 P2 K W)
    add_executable(disc_version_${version} disc_version.cpp)
    target_include_directories(disc_version_${version} PRIVATE "${runtime}/include" "${runtime}/../projects/nsmbw/linux")
    target_compile_definitions(disc_version_${version} PRIVATE NSMBW_VERSION_${version})
    add_test(NAME disc_version_${version} COMMAND disc_version_${version})
endforeach()

# Exercise the same dlopen/dlsym path as the production launcher without SDL.
add_executable(game_library game_library.cpp)
target_include_directories(game_library PRIVATE "${runtime}/include" "${runtime}/../projects/nsmbw/linux")
target_link_libraries(game_library PRIVATE ${CMAKE_DL_LIBS})
foreach(revision IN ITEMS E1 E2 missing)
    add_library(game_fixture_${revision} SHARED game_library_fixture.cpp)
endforeach()
target_compile_definitions(game_fixture_E1 PRIVATE NSMBW_TEST_RETURN=37)
target_compile_definitions(game_fixture_E2 PRIVATE NSMBW_TEST_RETURN=42)
target_compile_definitions(game_fixture_missing PRIVATE NSMBW_TEST_NO_ENTRY)
add_test(NAME game_library COMMAND game_library $<TARGET_FILE:game_fixture_E1>
    $<TARGET_FILE:game_fixture_E2> $<TARGET_FILE:game_fixture_missing>)

if(NSMBW_LINUX_CORE_TESTS_ONLY)
    return()
endif()

include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.4/SDL3-3.4.4.tar.gz
    URL_HASH SHA256=ee712dbe6a89bb140bbfc2ce72358fb5ee5cc2240abeabd54855012db30b3864
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(SDL3)
FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9b-docking.tar.gz
    URL_HASH SHA256=466fdef9b18de15f0bb6e288e3d00ffa3d82200ec458ce5e4f724a161d9528a5
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(imgui)
add_executable(NSMBWCompiled
    "${runtime}/src/product/nsmbw_launcher_linux.cpp"
    "${runtime}/src/host_cpu_baseline.cpp")
target_compile_definitions(NSMBWCompiled PRIVATE
    MKW_RUNTIME_PRODUCT_NSMBW MKW_CPU_BASELINE_NO_CTOR)
target_include_directories(NSMBWCompiled PRIVATE
    "${runtime}/include" "${runtime}/third_party/toml11")
include("${runtime}/../projects/nsmbw/linux/launcher.cmake")
nsmbw_configure_linux_launcher()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/test_game.cpp"
    "#include <cstdlib>\nextern \"C\" int NsmbwGameMain() { return std::getenv(\"MKW_FORCE_UNSUPPORTED_CPU\") ? 99 : 37; }\n")
add_library(test_game SHARED "${CMAKE_CURRENT_BINARY_DIR}/test_game.cpp")
set_target_properties(test_game PROPERTIES PREFIX "")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/test_no_entry.cpp" "extern \"C\" int OtherEntry() { return 0; }\n")
add_library(test_no_entry SHARED "${CMAKE_CURRENT_BINARY_DIR}/test_no_entry.cpp")
set_target_properties(test_no_entry PROPERTIES PREFIX "")

# Compile the actual product glue even when no disc is available for translation.
add_library(nsmbw_product_compile OBJECT "${runtime}/src/product/nsmbw_product.cpp")
target_include_directories(nsmbw_product_compile PRIVATE
    "${runtime}/include" "${runtime}/src" "${runtime}/../aurora-main/include"
    "${runtime}/third_party/toml11" "${imgui_SOURCE_DIR}")
target_compile_definitions(nsmbw_product_compile PRIVATE TARGET_PC MKW_RUNTIME_PRODUCT_NSMBW)
target_compile_options(nsmbw_product_compile PRIVATE -march=x86-64-v3 -fPIC)
target_link_libraries(nsmbw_product_compile PRIVATE SDL3::SDL3)
