cmake_minimum_required(VERSION 3.30)
project(ECUService LANGUAGES C CXX)

option(ECUService_build_tests "Build ECUService tests" OFF)
include(FetchContent)

if(NOT TARGET EmbeddedIOServices)
    FetchContent_Declare(EmbeddedIOServices
        GIT_REPOSITORY https://github.com/FL0WL0W/EmbeddedIOServices.git
        GIT_TAG main
        GIT_SHALLOW TRUE
        SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/EmbeddedIOServices)
    FetchContent_MakeAvailable(EmbeddedIOServices)
endif()

FetchContent_Declare(ECUService_sha2
    GIT_REPOSITORY https://github.com/amosnier/sha-2.git
    GIT_TAG 565f65009bdd98267361b17d50cddd7c9beb3e6c
    SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/sha-2
    SOURCE_SUBDIR source-only)
FetchContent_Declare(ECUService_tiny_aes
    GIT_REPOSITORY https://github.com/kokke/tiny-AES-c.git
    GIT_TAG 23856752fbd139da0b8ca6e471a13d5bcc99a08d
    SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/tiny-AES-c
    SOURCE_SUBDIR source-only)
FetchContent_MakeAvailable(ECUService_sha2 ECUService_tiny_aes)

add_library(ECUService_sha256 STATIC ${ecuservice_sha2_SOURCE_DIR}/sha-256.c)
target_include_directories(ECUService_sha256 PUBLIC ${ecuservice_sha2_SOURCE_DIR})
add_library(ECUService_aes STATIC ${ecuservice_tiny_aes_SOURCE_DIR}/aes.c)
target_include_directories(ECUService_aes PUBLIC ${ecuservice_tiny_aes_SOURCE_DIR})
target_compile_definitions(ECUService_aes PUBLIC AES128=1 AES192=0 AES256=0 ECB=1 CBC=0 CTR=0)

add_library(ECUService STATIC
    src/IECUService.cpp
    src/ECUService_BAM.cpp
    src/ECUService_GMCAN.cpp
    src/ECUService_E38.cpp
    src/ECUService_E67.cpp
    src/ECUService_E78.cpp
    src/ECUService_E92.cpp
    src/ECUService_E39.cpp
    src/UDS.cpp
    src/LZ4.cpp
    src/SHA256.cpp)
target_compile_features(ECUService PUBLIC cxx_std_17)
target_include_directories(ECUService PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(ECUService PUBLIC EmbeddedIOServices PRIVATE ECUService_sha256 ECUService_aes)

if(ECUService_build_tests)
    enable_testing()
    add_subdirectory(test)
endif()
