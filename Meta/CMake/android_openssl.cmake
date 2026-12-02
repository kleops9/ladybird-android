include_guard()

# vcpkg builds OpenSSL as static libraries, which put a copy into each library and helper that uses it, five on Android.
# One shared library holds it instead, and OpenSSL::Crypto and OpenSSL::SSL, which curl uses too, now link that one.
# It can't be called libcrypto.so, as the system's libraries load Android's own BoringSSL under that name.

file(WRITE "${CMAKE_BINARY_DIR}/lagom-openssl.c" "/* OpenSSL's code comes from its static libraries. */\n")
add_library(lagom-openssl SHARED "${CMAKE_BINARY_DIR}/lagom-openssl.c")
get_target_property(openssl_interface_libraries OpenSSL::Crypto INTERFACE_LINK_LIBRARIES)
if (NOT openssl_interface_libraries)
    set(openssl_interface_libraries "")
endif()
target_link_libraries(lagom-openssl PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,${OPENSSL_SSL_LIBRARY},${OPENSSL_CRYPTO_LIBRARY}>"
    ${openssl_interface_libraries})

set(lagom_openssl_file "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/liblagom-openssl.so")
foreach (openssl_target IN ITEMS OpenSSL::Crypto OpenSSL::SSL)
    set_target_properties(${openssl_target} PROPERTIES
        IMPORTED_CONFIGURATIONS ""
        IMPORTED_LOCATION "${lagom_openssl_file}"
        IMPORTED_LOCATION_RELEASE "${lagom_openssl_file}"
        IMPORTED_LOCATION_DEBUG "${lagom_openssl_file}"
        IMPORTED_SONAME "liblagom-openssl.so"
        INTERFACE_LINK_LIBRARIES "")
    add_dependencies(${openssl_target} lagom-openssl)
endforeach()
