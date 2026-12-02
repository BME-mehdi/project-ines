cmake_minimum_required(VERSION 3.22)
project(InesContrastCDSS VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Widgets PrintSupport)
find_package(SQLite3 REQUIRED)
find_package(GTest REQUIRED)

add_library(ines_core STATIC
    src/core/math/clinical_math.cpp
    src/core/rules/rules_engine.cpp
    src/core/storage/database.cpp
    src/core/interop/fhir_exporter.cpp
    src/core/renal/renal_assessment.cpp
    src/core/vignette/vignette.cpp
)

# Embed data/rules.json as the engine's built-in default (re-configures when any data file changes).
file(GLOB INES_DATA_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/*.json)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${INES_DATA_FILES})
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/data/rules.json INES_RULES_JSON)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_rules.hpp
    "#pragma once\nnamespace ines::rules {\ninline constexpr const char kEmbeddedRulesJson[] = R\"INESRULES(${INES_RULES_JSON})INESRULES\";\n}\n")

target_include_directories(ines_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/../ai_modules/cpp/include
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)

target_link_libraries(ines_core PUBLIC
    Qt6::Core
    SQLite3::SQLite3
)

target_compile_options(ines_core PRIVATE -Wall -Wextra)

# Copy runtime data & trained ML weights alongside binary
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/data)
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/data/ DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/data)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../ai_modules/models/allergy_model_weights.json)
    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/../ai_modules/models/allergy_model_weights.json
        ${CMAKE_CURRENT_BINARY_DIR}/data/allergy_model_weights.json
        COPYONLY
    )
endif()

set(UI_SOURCES
    src/main.cpp
    src/ui/login_dialog.cpp
    src/ui/step1_patient_widget.cpp
    src/ui/step2_product_widget.cpp
    src/ui/step3_protocol_widget.cpp
    src/ui/step4_verification_widget.cpp
    src/ui/tac_chart_widget.cpp
    src/ui/step5_traceability_widget.cpp
    src/ui/admin_panel_widget.cpp
    src/ui/main_window.cpp
    src/ui/provenance_dialog.cpp
)
set(UI_READY TRUE)
foreach(source IN LISTS UI_SOURCES)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        set(UI_READY FALSE)
    endif()
endforeach()

if(UI_READY)
    add_executable(ines_contrast_app ${UI_SOURCES})
    target_link_libraries(ines_contrast_app PRIVATE
        ines_core
        Qt6::Widgets
        Qt6::PrintSupport
    )
    target_compile_options(ines_contrast_app PRIVATE -Wall -Wextra)
endif()

enable_testing()
add_executable(ines_tests tests/test_core_suite.cpp tests/test_renal.cpp tests/test_vignettes.cpp)
target_link_libraries(ines_tests PRIVATE ines_core GTest::gtest_main)
target_compile_definitions(ines_tests PRIVATE
    INES_DATA_DIR="${CMAKE_CURRENT_BINARY_DIR}/data"
    INES_VIGNETTE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/vignettes"
)
target_compile_options(ines_tests PRIVATE -Wall -Wextra)
include(GoogleTest)
gtest_discover_tests(ines_tests WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

# AI module self-checks (assert-based main), previously not run by ctest.
add_executable(ai_module_tests ${CMAKE_CURRENT_SOURCE_DIR}/../ai_modules/cpp/tests/test_ai_modules.cpp)
target_compile_options(ai_module_tests PRIVATE -UNDEBUG)
add_test(NAME AiModules.SelfChecks COMMAND ai_module_tests)
