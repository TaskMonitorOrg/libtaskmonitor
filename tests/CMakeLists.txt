# GTest
find_package(GTest REQUIRED)
find_package(Threads REQUIRED)

# Add a test using the source file with the same name
function(add_module_test name)
    add_executable(${name} ${name}.cpp)
    target_include_directories(${name}
        PRIVATE
            ${CMAKE_SOURCE_DIR}/tests/dummy
            ${GTEST_INCLUDE_DIRS}
    )
    target_link_libraries(${name}
        PRIVATE
            ${TARGET_NAME}
            ${GTEST_LIBRARIES}
            Threads::Threads
    )
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

add_module_test(GTestEnvelopeReader)
add_module_test(GTestEnvelopeWriter)
add_module_test(GTestLogger)
