#include <format>
#include <string>

#include "emit/generator.hpp"

namespace mosaic::cgen {

void Generator::emit_test_runner(std::string& out) {
    out += "\n#include <setjmp.h>\n\n";
    out += "static jmp_buf mo_test_jump;\n";
    out += "static mo_str mo_test_kind = { NULL, 0 };\n";
    out += "static mo_str mo_test_body = { NULL, 0 };\n";
    out += "static mo_str mo_test_file = { NULL, 0 };\n";
    out += "static uint32_t mo_test_line = 0;\n\n";
    out += "static void mo_test_trap(mo_str kind, mo_str body, mo_str file, uint32_t line) {\n";
    out += "    mo_test_kind = kind;\n";
    out += "    mo_test_body = body;\n";
    out += "    mo_test_file = file;\n";
    out += "    mo_test_line = line;\n";
    out += "    longjmp(mo_test_jump, 1);\n";
    out += "}\n\n";
    out += "static void mo_test_report(void) {\n";
    out += "    fputs(\"  trap[\", stderr);\n";
    out += "    fwrite(mo_test_kind.ptr, 1, (size_t)mo_test_kind.len, stderr);\n";
    out += "    fputs(\"]: \", stderr);\n";
    out += "    fwrite(mo_test_body.ptr, 1, (size_t)mo_test_body.len, stderr);\n";
    out += "    fprintf(stderr, \"\\n  --> %.*s:%u\\n\", (int)mo_test_file.len, "
           "(const char*)mo_test_file.ptr, (unsigned)mo_test_line);\n";
    out += "}\n\n";
    out += "static void mo_test_replay(FILE* file) {\n";
    out += "    char buffer[4096];\n";
    out += "    size_t count = 0;\n";
    out += "    rewind(file);\n";
    out += "    while ((count = fread(buffer, 1, sizeof buffer, file)) > 0) {\n";
    out += "        fwrite(buffer, 1, count, stderr);\n";
    out += "    }\n";
    out += "}\n\n";

    out +=
        std::format("int mosaic_test_count(void) {{\n    return {};\n}}\n\n", test_cases_.size());
    out += "static const char* const mo_test_modules[] = {";
    if (test_cases_.empty()) {
        out += " \"\" ";
    } else {
        for (const TestCase& test : test_cases_) {
            out += "\n    ";
            Buffer quoted;
            quoted.quoted(test.module);
            out += quoted.view();
            out += ",";
        }
        out += "\n";
    }
    out += "};\n";
    out += "static const char* const mo_test_names[] = {";
    if (test_cases_.empty()) {
        out += " \"\" ";
    } else {
        for (const TestCase& test : test_cases_) {
            out += "\n    ";
            Buffer quoted;
            quoted.quoted(test.name);
            out += quoted.view();
            out += ",";
        }
        out += "\n";
    }
    out += "};\n\n";
    out += "const char* mosaic_test_module(unsigned index) {\n";
    out += "    return index < "
           "mosaic_test_count() ? mo_test_modules[index] : \"\";\n";
    out += "}\n\n";
    out += "const char* mosaic_test_name(unsigned index) {\n";
    out += "    return index < mosaic_test_count() ? mo_test_names[index] : \"\";\n";
    out += "}\n\n";
    out += "int mosaic_test_run(unsigned index) {\n";
    out += "    void (*previous)(mo_str, mo_str, mo_str, uint32_t) = mo_trap_handler;\n";
    out += "    mo_trap_handler = mo_test_trap;\n";
    out += "    mo_trap_reset();\n";
    out += "    int trapped = setjmp(mo_test_jump);\n";
    out += "    if (trapped == 0) {\n";
    out += "        switch (index) {\n";
    for (std::size_t i = 0; i < test_cases_.size(); ++i) {
        out += std::format(
            "        case {}: {}(); break;\n",
            i,
            instance_name(test_cases_[i].instance)
        );
    }
    out += "        default: trapped = 2; break;\n";
    out += "        }\n";
    out += "    }\n";
    out += "    mo_trap_handler = previous;\n";
    out += "    mo_trap_reset();\n";
    out += "    return trapped;\n";
    out += "}\n\n";
    out += "static int mo_test_execute(unsigned index) {\n";
    out += "    if (index >= mosaic_test_count()) {\n";
    out += "        fprintf(stderr, \"no test case %u\\n\", index);\n";
    out += "        return 2;\n";
    out += "    }\n";
    out += "    FILE* captured = tmpfile();\n";
    out += "    FILE* previous = mo_stream;\n";
    out += "    if (captured != NULL) {\n";
    out += "        mo_stream = captured;\n";
    out += "    }\n";
    out += "    const int status = mosaic_test_run(index);\n";
    out += "    mo_stream = previous;\n";
    out += "    if (captured != NULL) {\n";
    out += "        fflush(captured);\n";
    out += "    }\n";
    out += "    if (status == 0) {\n";
    out += "        printf(\"test %s::%s ... ok\\n\", mosaic_test_module(index), "
           "mosaic_test_name(index));\n";
    out += "        if (captured != NULL) {\n";
    out += "            fclose(captured);\n";
    out += "        }\n";
    out += "        return 0;\n";
    out += "    }\n";
    out += "    printf(\"test %s::%s ... FAILED\\n\", mosaic_test_module(index), "
           "mosaic_test_name(index));\n";
    out += "    fflush(stdout);\n";
    out += "    if (captured != NULL) {\n";
    out += "        mo_test_replay(captured);\n";
    out += "        fclose(captured);\n";
    out += "    }\n";
    out += "    mo_test_report();\n";
    out += "    return 1;\n";
    out += "}\n\n";
    out += "int main(int argc, char** argv) {\n";
    out += "    if (argc == 3 && strcmp(argv[1], \"--list\") == 0) {\n";
    out += "        FILE* list = fopen(argv[2], \"wb\");\n";
    out += "        if (list == NULL) {\n";
    out += "            return 2;\n";
    out += "        }\n";
    out += "        for (unsigned i = 0; i < (unsigned)mosaic_test_count(); ++i) {\n";
    out += "            fprintf(list, \"%s\\t%s\\n\", mosaic_test_module(i), "
           "mosaic_test_name(i));\n";
    out += "        }\n";
    out += "        fclose(list);\n";
    out += "        return 0;\n";
    out += "    }\n";
    out += "    if (argc == 3 && strcmp(argv[1], \"--case\") == 0) {\n";
    out += "        char* end = NULL;\n";
    out += "        unsigned long index = strtoul(argv[2], &end, 10);\n";
    out += "        if (end == argv[2] || *end != '\\0') {\n";
    out += "            return 2;\n";
    out += "        }\n";
    out += "        return mo_test_execute((unsigned)index);\n";
    out += "    }\n";
    out += "    const unsigned total = mosaic_test_count();\n";
    out += "    if (total == 0) {\n";
    out += "        printf(\"no tests found\\n\");\n";
    out += "        return 0;\n";
    out += "    }\n";
    out += "    unsigned passed = 0;\n";
    out += "    unsigned failed = 0;\n";
    out += "    for (unsigned i = 0; i < total; ++i) {\n";
    out += "        if (mo_test_execute(i) == 0) {\n";
    out += "            ++passed;\n";
    out += "        } else {\n";
    out += "            ++failed;\n";
    out += "        }\n";
    out += "    }\n";
    out +=
        "    printf(\"\\n%u test%s: %u passed, %u failed\\n\", total, total == 1 ? \"\" : \"s\", "
        "passed, failed);\n";
    out += "    return failed == 0 ? 0 : 1;\n";
    out += "}\n";
}

}
