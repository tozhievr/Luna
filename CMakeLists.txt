cmake_minimum_required(VERSION 4.5)
project(LunaLanguageServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Threads REQUIRED)

# Clang 24 ships a placeholder <meta> without reflection enabled. libstdc++ 16
# includes it unconditionally when building std in C++26 mode. The analysis
# frontend implements source-level reflection itself.
add_compile_options(-D__CLANG_META -fconstexpr-steps=10000000 -Wno-reserved-module-identifier)
add_link_options(-fuse-ld=lld)

add_library(luna_host STATIC)
target_link_libraries(luna_host PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

function(luna_host_component dir)
  file(GLOB_RECURSE interfaces CONFIGURE_DEPENDS "${dir}/*.cppm")
  file(GLOB_RECURSE implementation CONFIGURE_DEPENDS "${dir}/*.cpp")
  if(interfaces)
    target_sources(luna_host PUBLIC FILE_SET CXX_MODULES FILES ${interfaces})
  endif()
  if(implementation)
    target_sources(luna_host PRIVATE ${implementation})
  endif()
endfunction()

foreach(component
    Host/abi
    Host/abi_emit
    Host/frontend
    Host/backend
    Host/driver
    Host/lunalint/modules
    Host/lunalint/src)
  luna_host_component(${component})
endforeach()

file(GLOB cppls_modules CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cppls/*.cppm")
add_library(cppls_modules STATIC)
target_sources(cppls_modules PUBLIC FILE_SET CXX_MODULES FILES ${cppls_modules})
target_link_libraries(cppls_modules PUBLIC luna_host)

add_executable(luna_ls_server cppls/server_main.cpp)
target_link_libraries(luna_ls_server PRIVATE cppls_modules)
set_target_properties(luna_ls_server PROPERTIES OUTPUT_NAME luna-ls)

add_executable(luna_ls_worker cppls/worker_main.cpp)
target_link_libraries(luna_ls_worker PRIVATE cppls_modules)
set_target_properties(luna_ls_worker PROPERTIES OUTPUT_NAME luna-ls-worker)

include(CTest)
if(BUILD_TESTING)
  foreach(name test_core test_nav test_skeleton test_server)
    add_executable(${name} Tests/cppls/${name}.cpp)
    target_link_libraries(${name} PRIVATE cppls_modules)
    if(name STREQUAL "test_server")
      add_test(NAME ${name} COMMAND ${name}
        $<TARGET_FILE:luna_ls_server> $<TARGET_FILE:luna_ls_worker>)
    else()
      add_test(NAME ${name} COMMAND ${name})
    endif()
  endforeach()
endif()
