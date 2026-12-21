foreach(required STD_DIR OUTPUT)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "EmbedStd.cmake needs -D${required}=...")
    endif()
endforeach()

file(GLOB_RECURSE sources RELATIVE ${STD_DIR} ${STD_DIR}/*.mos)
list(SORT sources)

set(texts "")
set(entries "")
set(index 0)

foreach(source IN LISTS sources)
    file(READ ${STD_DIR}/${source} hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")

    string(REGEX REPLACE "\\.mos$" "" stem "${source}")
    string(REPLACE "/" "." module "std/${stem}")

    string(APPEND texts "constexpr char text_${index}[] = {${bytes}0};\n")
    string(APPEND entries
        "    Module{\"${module}\", \"std/${source}\", {text_${index}, sizeof(text_${index}) - 1}},\n"
    )
    math(EXPR index "${index} + 1")
endforeach()

file(GLOB_RECURSE support_files RELATIVE ${STD_DIR}/support ${STD_DIR}/support/*)
list(SORT support_files)

set(support_texts "")
set(support_entries "")
set(support_index 0)

foreach(support IN LISTS support_files)
    file(READ ${STD_DIR}/support/${support} hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")

    string(APPEND support_texts "constexpr char support_${support_index}[] = {${bytes}0};\n")
    string(APPEND support_entries
        "    SupportFile{\"${support}\", \"std/support/${support}\", {support_${support_index}, sizeof(support_${support_index}) - 1}},\n"
    )
    math(EXPR support_index "${support_index} + 1")
endforeach()

file(WRITE ${OUTPUT}.tmp
    "#include \"stdlib.hpp\"\n\n"
    "namespace mosaic::stdlib {\n\n"
    "namespace {\n\n"
    "${texts}\n"
    "constexpr Module table[] = {\n${entries}};\n\n"
    "${support_texts}\n"
    "constexpr SupportFile support_table[] = {\n${support_entries}};\n\n"
    "}\n\n"
    "std::span<const Module> modules() {\n    return table;\n}\n\n"
    "std::span<const SupportFile> support_files() {\n    return support_table;\n}\n\n"
    "}\n"
)
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different ${OUTPUT}.tmp ${OUTPUT})
file(REMOVE ${OUTPUT}.tmp)
