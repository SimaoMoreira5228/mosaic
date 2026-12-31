set(MOSAIC_LLVM_VERSION "22.1.8")
set(MOSAIC_LLVM_SOURCE_SHA256 "922f1817a0df7b1489272d18134ee0087a8b068828f87ac63b9861b1a9965888")
set(MOSAIC_TOOLCHAIN_ID "llvm-22.1.8-static-${MOSAIC_LLVM_SOURCE_SHA256}")

if(NOT DEFINED MOSAIC_LLVM_PREFIX OR MOSAIC_LLVM_PREFIX STREQUAL "")
    if(DEFINED ENV{MOSAIC_LLVM_PREFIX} AND NOT "$ENV{MOSAIC_LLVM_PREFIX}" STREQUAL "")
        set(MOSAIC_LLVM_PREFIX "$ENV{MOSAIC_LLVM_PREFIX}")
    else()
        set(_mosaic_llvm_candidates
            "$ENV{XDG_CACHE_HOME}/mosaic/toolchains/llvm-${MOSAIC_LLVM_VERSION}"
            "$ENV{HOME}/.cache/mosaic/toolchains/llvm-${MOSAIC_LLVM_VERSION}"
        )
        if(DEFINED ENV{USERPROFILE})
            list(APPEND _mosaic_llvm_candidates
                "$ENV{USERPROFILE}/.cache/mosaic/toolchains/llvm-${MOSAIC_LLVM_VERSION}"
            )
        endif()
        foreach(candidate IN LISTS _mosaic_llvm_candidates)
            if(NOT candidate STREQUAL "" AND EXISTS "${candidate}/lib/cmake/llvm/LLVMConfig.cmake")
                set(MOSAIC_LLVM_PREFIX "${candidate}")
                break()
            endif()
        endforeach()
    endif()
endif()

if(NOT MOSAIC_LLVM_PREFIX OR NOT EXISTS "${MOSAIC_LLVM_PREFIX}/lib/cmake/llvm/LLVMConfig.cmake")
    message(FATAL_ERROR
        "Mosaic requires the pinned static LLVM/Clang ${MOSAIC_LLVM_VERSION} prefix. "
        "Set MOSAIC_LLVM_PREFIX to a verified prefix (see toolchain/llvm.json)."
    )
endif()

set(CMAKE_PREFIX_PATH "${MOSAIC_LLVM_PREFIX}" ${CMAKE_PREFIX_PATH})
if(WIN32 AND NOT TARGET LibXml2::LibXml2)
    add_library(LibXml2::LibXml2 INTERFACE IMPORTED)
endif()
find_package(LLVM CONFIG REQUIRED PATHS "${MOSAIC_LLVM_PREFIX}/lib/cmake/llvm" NO_DEFAULT_PATH)
if(WIN32 AND TARGET LLVMDebugInfoPDB)
    get_target_property(_mosaic_pdb_libs LLVMDebugInfoPDB INTERFACE_LINK_LIBRARIES)
    if(_mosaic_pdb_libs)
        list(FILTER _mosaic_pdb_libs EXCLUDE REGEX "diaguids\\.lib$")
        set_target_properties(LLVMDebugInfoPDB PROPERTIES
            INTERFACE_LINK_LIBRARIES "${_mosaic_pdb_libs}"
        )
    endif()
endif()
find_package(Clang CONFIG REQUIRED PATHS "${MOSAIC_LLVM_PREFIX}/lib/cmake/clang" NO_DEFAULT_PATH)
find_package(LLD CONFIG REQUIRED PATHS "${MOSAIC_LLVM_PREFIX}/lib/cmake/lld" NO_DEFAULT_PATH)
if(WIN32 AND TARGET lldCOFF)
    get_target_property(_mosaic_lld_coff_libs lldCOFF INTERFACE_LINK_LIBRARIES)
    if(_mosaic_lld_coff_libs)
        list(FILTER _mosaic_lld_coff_libs EXCLUDE REGEX "^LLVMWindowsManifest$")
        set_target_properties(lldCOFF PROPERTIES
            INTERFACE_LINK_LIBRARIES "${_mosaic_lld_coff_libs}"
        )
    endif()
endif()

if(NOT LLVM_PACKAGE_VERSION STREQUAL MOSAIC_LLVM_VERSION)
    message(FATAL_ERROR
        "Expected pinned LLVM ${MOSAIC_LLVM_VERSION}, found ${LLVM_PACKAGE_VERSION} at ${MOSAIC_LLVM_PREFIX}"
    )
endif()

set(LLD_INCLUDE_DIRS "${MOSAIC_LLVM_PREFIX}/include")
set(MOSAIC_CLANG_RESOURCE_DIR "${MOSAIC_LLVM_PREFIX}/lib/clang/${LLVM_VERSION_MAJOR}" CACHE PATH
    "Embedded Clang resource directory")
if(NOT EXISTS "${MOSAIC_CLANG_RESOURCE_DIR}/include/stddef.h")
    message(FATAL_ERROR
        "Embedded Clang resource headers are missing at ${MOSAIC_CLANG_RESOURCE_DIR}; "
        "the pinned prefix is incomplete"
    )
endif()

set(MOSAIC_CLANG_LIBRARIES
    clangTooling
    clangFrontend
    clangDriver
    clangCodeGen
    clangSerialization
    clangParse
    clangSema
    clangAnalysis
    clangAST
    clangEdit
    clangLex
    clangOptions
    clangBasic
    clangSupport
)
set(MOSAIC_LLD_LIBRARIES
    lldELF
    lldCOFF
    lldMachO
    lldMinGW
    lldWasm
    lldCommon
)
if(TARGET LLVM)
    set(MOSAIC_LLVM_LIBRARIES LLVM)
elseif(TARGET LLVMSupport)
    set(MOSAIC_LLVM_LIBRARIES
        LLVMTarget
        LLVMSupport
        LLVMCore
        LLVMCodeGen
        LLVMPasses
        LLVMipo
        LLVMIRReader
        LLVMAsmParser
        LLVMSelectionDAG
        LLVMMC
        LLVMObject
        LLVMBitReader
        LLVMBitWriter
        LLVMScalarOpts
        LLVMAnalysis
        LLVMTransformUtils
        LLVMInstCombine
        LLVMVectorize
        LLVMInstrumentation
        LLVMDemangle
        LLVMTargetParser
        LLVMX86CodeGen
        LLVMX86Desc
        LLVMX86Info
        LLVMX86AsmParser
        LLVMAArch64CodeGen
        LLVMAArch64Desc
        LLVMAArch64Info
        LLVMAArch64AsmParser
        LLVMARMCodeGen
        LLVMARMDesc
        LLVMARMInfo
        LLVMARMAsmParser
        LLVMRISCVCodeGen
        LLVMRISCVDesc
        LLVMRISCVInfo
        LLVMRISCVAsmParser
        LLVMWebAssemblyCodeGen
        LLVMWebAssemblyDesc
        LLVMWebAssemblyInfo
        LLVMWebAssemblyAsmParser
    )
else()
    llvm_map_components_to_libnames(MOSAIC_LLVM_LIBRARIES
        core support target codegen passes ipo irreader asmparser selectiondag
        mc object bitreader bitwriter scalaropts analysis transformutils instcombine
        vectorize instrumentation demangle targetparser
        x86codegen x86desc x86info x86asmparser
        aarch64codegen aarch64desc aarch64info aarch64asmparser
        armcodegen armdesc arminfo armasmparser
        riscvcodegen riscvdesc riscvinfo riscvasmparser
        webassemblycodegen webassemblydesc webassemblyinfo webassemblyasmparser
    )
endif()
