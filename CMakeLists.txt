cmake_minimum_required(VERSION 3.20)
project(deckard_recover LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(DR_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

set(DR_CORE_SOURCES
    src/aac_parser.cpp
    src/bmff.cpp
    src/scanners.cpp
    src/recovery_engine.cpp
    src/c_api.cpp
)

add_library(deckard_recover_static STATIC ${DR_CORE_SOURCES})
target_include_directories(deckard_recover_static PUBLIC include PRIVATE src)

add_library(deckard_recover SHARED ${DR_CORE_SOURCES})
target_compile_definitions(deckard_recover PRIVATE DECKARD_RECOVER_BUILD_DLL)
target_include_directories(deckard_recover PUBLIC include PRIVATE src)
set_target_properties(deckard_recover PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)

add_executable(deckard-recover src/cli.cpp)
target_link_libraries(deckard-recover PRIVATE deckard_recover_static)
target_include_directories(deckard-recover PRIVATE include src)

add_executable(corrupt_gen tests/corrupt_gen.cpp)
target_link_libraries(corrupt_gen PRIVATE deckard_recover_static)
target_include_directories(corrupt_gen PRIVATE include src)

add_executable(c_abi_test tests/c_abi_test.c)
target_link_libraries(c_abi_test PRIVATE deckard_recover)
target_compile_definitions(c_abi_test PRIVATE DECKARD_RECOVER_USE_DLL)

add_executable(test_security tests/test_security.cpp)
target_link_libraries(test_security PRIVATE deckard_recover_static)
target_include_directories(test_security PRIVATE include src)

set(DR_ALL_TARGETS
    deckard_recover_static
    deckard_recover
    deckard-recover
    corrupt_gen
    c_abi_test
    test_security
)

set(DR_LINK_TARGETS
    deckard_recover
    deckard-recover
    corrupt_gen
    c_abi_test
    test_security
)

set(DR_EXE_TARGETS
    deckard-recover
    corrupt_gen
    c_abi_test
    test_security
)

if(MSVC)
    foreach(tgt ${DR_ALL_TARGETS})
        target_compile_options(${tgt} PRIVATE
            /W4
            $<$<NOT:$<CONFIG:Debug>>:/O2>
            $<$<COMPILE_LANGUAGE:CXX>:/EHsc>
            /utf-8
            /GS
            /sdl
            /guard:cf
        )
        if(DR_WARNINGS_AS_ERRORS)
            target_compile_options(${tgt} PRIVATE /WX)
        endif()
        target_compile_definitions(${tgt} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    endforeach()
    foreach(tgt ${DR_LINK_TARGETS})
        target_link_options(${tgt} PRIVATE /GUARD:CF /CETCOMPAT /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT)
    endforeach()
    foreach(tgt deckard_recover deckard-recover corrupt_gen test_security)
        target_link_options(${tgt} PRIVATE /DEPENDENTLOADFLAG:0x800)
    endforeach()
    # c_abi_test dynamically imports deckard_recover.dll from app dir (0x200 | 0x800 = 0xA00)
    target_link_options(c_abi_test PRIVATE /DEPENDENTLOADFLAG:0xA00)
else()
    foreach(tgt ${DR_ALL_TARGETS})
        target_compile_options(${tgt} PRIVATE
            -Wall -Wextra -Wpedantic
            $<$<NOT:$<CONFIG:Debug>>:-O3>
            -fvisibility=hidden
            -fstack-protector-strong
            $<$<NOT:$<CONFIG:Debug>>:-U_FORTIFY_SOURCE>
            $<$<NOT:$<CONFIG:Debug>>:-D_FORTIFY_SOURCE=2>
        )
        if(DR_WARNINGS_AS_ERRORS)
            target_compile_options(${tgt} PRIVATE -Werror)
        endif()
    endforeach()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        foreach(tgt ${DR_LINK_TARGETS})
            target_link_options(${tgt} PRIVATE -Wl,-z,relro,-z,now -Wl,-z,noexecstack)
        endforeach()
    endif()
endif()
