find_package(Criterion REQUIRED)

if (NOT LPAC_BUILD_LIBEUICC_ONLY)
    add_executable(lpac-utils-tests utils_test.c)
    target_compile_options(lpac-utils-tests PRIVATE -Wall -Wextra -Wconversion)
    target_link_libraries(lpac-utils-tests PRIVATE lpac-utils Criterion::Criterion)

    add_executable(lpac-tests applet_test.c)
    target_compile_options(lpac-tests PRIVATE -Wall -Wextra -Wconversion)
    target_link_libraries(lpac-tests PRIVATE lpac-lib lpac-internal Criterion::Criterion)

    add_test(NAME lpac-utils-tests COMMAND lpac-utils-tests)
    add_test(NAME lpac-tests COMMAND lpac-tests)

    # Amperstrand/lpac#24: "+CME ERROR" and "+CMS ERROR" are final results.
    # at_process_line is static, so at_cmd_unix.c is compiled INTO the test.
    add_executable(at-final-result-tests at_final_result.c)
    target_compile_options(at-final-result-tests PRIVATE -Wall -Wextra -Wconversion)
    target_link_libraries(at-final-result-tests PRIVATE lpac-utils Criterion::Criterion)
    add_test(NAME at-final-result-tests COMMAND at-final-result-tests)
endif ()

add_executable(libeuicc-tests libeuicc_test.c)
target_compile_options(libeuicc-tests PRIVATE -Wall -Wextra -Wconversion)
target_link_libraries(libeuicc-tests PRIVATE euicc euicc-internal Criterion::Criterion)

add_test(NAME libeuicc-tests COMMAND libeuicc-tests)


add_executable(es10b-pir-tests es10b_pir_standalone.c)
target_compile_options(es10b-pir-tests PRIVATE -Wall -Wextra -Wconversion)
target_link_libraries(es10b-pir-tests PRIVATE euicc euicc-internal Criterion::Criterion)

add_test(NAME es10b-pir-tests COMMAND es10b-pir-tests)

add_executable(es10x-accumulated-tests es10x_accumulated_discriminator.c)
target_link_libraries(es10x-accumulated-tests PRIVATE euicc euicc-internal)
add_test(NAME es10x-accumulated-tests COMMAND es10x-accumulated-tests)

# Integration test for the recovery call in es10b_load_bound_profile_package_tx().
# That function is static, so es10b.c is compiled INTO the test (included as a
# translation unit) and the remaining euicc sources are compiled in alongside
# it: nothing is linked from libeuicc, in either the shared or the static build.
set(ES10B_PIR_INTEGRATION_SOURCES
    base64.c derutil.c es8p.c es9p.c es9p_errors.c es10a.c es10c.c es10c_ex.c
    euicc.c hexutil.c interface.c logger.c sha256.c tostr.c)
list(TRANSFORM ES10B_PIR_INTEGRATION_SOURCES PREPEND "${CMAKE_SOURCE_DIR}/euicc/")
add_executable(es10b-pir-integration-tests es10b_pir_integration.c ${ES10B_PIR_INTEGRATION_SOURCES})
target_compile_options(es10b-pir-integration-tests PRIVATE -Wall -Wextra)
target_include_directories(es10b-pir-integration-tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(es10b-pir-integration-tests PRIVATE ${CJSON_LIBRARY} cjson-ext)
add_test(NAME es10b-pir-integration-tests COMMAND es10b-pir-integration-tests)
