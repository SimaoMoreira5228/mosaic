add_library(mosaic_audit
    src/audit.cpp
    src/elf.cpp
    src/macho.cpp
    src/pe.cpp
)
add_library(mosaic::audit ALIAS mosaic_audit)
target_include_directories(mosaic_audit PUBLIC src)
mosaic_target_warnings(mosaic_audit)

if(MOSAIC_BUILD_TESTS)
    mosaic_add_unit_tests(mosaic_audit_tests
        tests/audit.cpp
    )
    target_link_libraries(mosaic_audit_tests PRIVATE mosaic::audit)
endif()
