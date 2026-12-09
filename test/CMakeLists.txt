include(FetchContent)
if(NOT TARGET GTest::gtest_main)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.17.0
        GIT_SHALLOW TRUE
        SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../libs/googletest)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

include(GoogleTest)
foreach(name BAM Crypto GMCAN UDS LZ4)
    add_executable(ECUService_${name}Tests src/${name}Tests.cpp)
    target_link_libraries(ECUService_${name}Tests PRIVATE ECUService GTest::gtest_main)
    gtest_discover_tests(ECUService_${name}Tests PROPERTIES TIMEOUT 10)
endforeach()
