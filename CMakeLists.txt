cmake_minimum_required(VERSION 3.21)
project(PdfSplitter CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
add_compile_options(/utf-8)   # sources are UTF-8; needed for non-ASCII string literals in tests

set(PDFIUM_DIR ${CMAKE_SOURCE_DIR}/third_party/pdfium)

add_library(core STATIC
    core/src/PageRangeParser.cpp
    core/src/PdfSplitService.cpp
)
target_include_directories(core PUBLIC core/include ${PDFIUM_DIR}/include)
target_link_libraries(core PUBLIC ${PDFIUM_DIR}/lib/pdfium.dll.lib)

add_executable(pdfsplit cli/main.cpp)
target_link_libraries(pdfsplit PRIVATE core)

add_executable(tests
    tests/catch2/catch_amalgamated.cpp
    tests/test_sanity.cpp
    tests/test_PageRangeParser.cpp
    tests/TestPdf.cpp
    tests/test_PdfSplitService.cpp
)
target_include_directories(tests PRIVATE tests/catch2)
target_link_libraries(tests PRIVATE core)

foreach(t tests pdfsplit)
    add_custom_command(TARGET ${t} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${PDFIUM_DIR}/bin/pdfium.dll $<TARGET_FILE_DIR:${t}>)
endforeach()
