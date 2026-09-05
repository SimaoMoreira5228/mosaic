foreach(required MOSAIC WORK_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "trust_report.cmake needs -D${required}=...")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

file(WRITE "${WORK_DIR}/memory.mos" [=[
module memory;

import c "stdlib.h" as libc;

struct Slot {
    value: i32;

    pub fn load(&self) -> i32 {
        let pointer = unsafe { libc.malloc(4 as c_ulong) } as raw<i32>;
        unsafe { ptr_write(pointer, self.value); }
        let loaded = unsafe { ptr_read(pointer) };
        unsafe { libc.free(pointer as raw<void>); }
        return loaded;
    }
}

fn shift(from: raw<i32>, to: raw<i32>) {
    unsafe { ptr_copy(to, from, 2); }
    unsafe { ptr_drop_in_place(to); }
}

fn first(pointer: raw<i32>) -> i32 {
    return unsafe { *pointer };
}

fn second(pointer: raw<i32>) -> i32 {
    return unsafe { *pointer } + unsafe { *pointer };
}

fn main() {
    let slot = Slot { value: 7 };
    print(slot.load());
}
]=])

execute_process(
    COMMAND "${MOSAIC}" check --trust-report "${WORK_DIR}/memory.mos"
    OUTPUT_VARIABLE report_out
    ERROR_VARIABLE report_err
    RESULT_VARIABLE report_code
)
if(NOT report_code EQUAL 0)
    message(FATAL_ERROR "the trust report run failed: ${report_err}")
endif()

set(expected_lines
    "module memory [strict] unsafe-blocks=9\n"
    "  c-call:free count=1 in Slot.load x1\n"
    "  c-call:malloc count=1 in Slot.load x1\n"
    "  ptr_copy count=1 in shift x1\n"
    "  ptr_drop_in_place count=1 in shift x1\n"
    "  ptr_read count=1 in Slot.load x1\n"
    "  ptr_write count=1 in Slot.load x1\n"
    "  raw-deref count=3 in first x1, second x2\n"
)

set(ordered "")
foreach(line IN LISTS expected_lines)
    string(APPEND ordered "${line}")
endforeach()
string(FIND "${report_out}" "${ordered}" ordered_at)
if(ordered_at EQUAL -1)
    message(FATAL_ERROR "the trust report lines are not grouped and sorted:\n${report_out}")
endif()

execute_process(
    COMMAND "${MOSAIC}" check --trust-report "${WORK_DIR}/memory.mos"
    OUTPUT_VARIABLE repeat_out
)
if(NOT repeat_out STREQUAL report_out)
    message(FATAL_ERROR "the trust report is not deterministic")
endif()

file(WRITE "${WORK_DIR}/exchange.mos" [=[
module exchange;

import std.core.mem;

@linear
struct Token {
    id: i32;
}

fn main() {
    var first = Token { id: 1 };
    var second = Token { id: 2 };
    mem.swap(&mut first, &mut second);
    let old = mem.replace(&mut first, Token { id: 3 });
    let Token { id: first_id } = old;
    let Token { id: second_id } = first;
    let Token { id: third_id } = second;
}
]=])

execute_process(
    COMMAND "${MOSAIC}" check --trust-report "${WORK_DIR}/exchange.mos"
    OUTPUT_VARIABLE exchange_out
    ERROR_VARIABLE exchange_err
    RESULT_VARIABLE exchange_code
)
if(NOT exchange_code EQUAL 0)
    message(FATAL_ERROR "the exchange trust report run failed: ${exchange_err}")
endif()

set(exchange_lines
    "module std.core.mem [strict] unsafe-blocks=2\n"
    "  ptr_copy count=1 in swap x1\n"
    "  ptr_read count=2 in replace x1, swap x1\n"
    "  ptr_write count=2 in replace x1, swap x1\n"
)

set(exchange_ordered "")
foreach(line IN LISTS exchange_lines)
    string(APPEND exchange_ordered "${line}")
endforeach()
string(FIND "${exchange_out}" "${exchange_ordered}" exchange_at)
if(exchange_at EQUAL -1)
    message(FATAL_ERROR "the trust report does not list the exchange primitives:\n${exchange_out}")
endif()
