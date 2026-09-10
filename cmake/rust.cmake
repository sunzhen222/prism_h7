find_program(CARGO_EXECUTABLE cargo REQUIRED)
if(CMAKE_BUILD_TYPE STREQUAL "simulator")
    if(MINGW)
        set(RUST_TARGET x86_64-pc-windows-gnu)
    else()
        find_program(RUSTC_EXECUTABLE rustc REQUIRED)
        execute_process(COMMAND ${RUSTC_EXECUTABLE} -vV OUTPUT_VARIABLE RUST_VERSION_INFO COMMAND_ERROR_IS_FATAL ANY)
        string(REGEX MATCH "host: ([^\r\n]+)" RUST_HOST_MATCH "${RUST_VERSION_INFO}")
        set(RUST_TARGET "${CMAKE_MATCH_1}")
    endif()
    set(RUST_BUILD_FLAGS "")
else()
    set(RUST_TARGET thumbv7em-none-eabihf)
    set(RUST_BUILD_FLAGS "-C target-cpu=cortex-m7")
endif()
set(RUST_DIR "${CMAKE_SOURCE_DIR}/rust")
set(RUST_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/rust")
set(RUST_LIBRARY "${RUST_TARGET_DIR}/${RUST_TARGET}/release/libprism_rust.a")

# Always let Cargo check its inputs; unchanged builds reuse the cached archive.
add_custom_target(prism_rust_build
    COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${RUST_TARGET_DIR}"
        "RUSTFLAGS=${RUST_BUILD_FLAGS}"
        ${CARGO_EXECUTABLE} build --manifest-path "${RUST_DIR}/Cargo.toml"
        --target ${RUST_TARGET} --release --locked
    BYPRODUCTS "${RUST_LIBRARY}"
    WORKING_DIRECTORY "${RUST_DIR}"
    COMMENT "Building Rust base64 library"
    VERBATIM
)
add_library(prism_rust STATIC IMPORTED)
set_target_properties(prism_rust PROPERTIES IMPORTED_LOCATION "${RUST_LIBRARY}")
add_dependencies(prism_rust prism_rust_build)
target_link_libraries(${PROJECT_NAME} PRIVATE prism_rust)
if(CMAKE_BUILD_TYPE STREQUAL "simulator" AND MINGW)
    target_link_libraries(${PROJECT_NAME} PRIVATE ws2_32 userenv bcrypt ntdll)
endif()
