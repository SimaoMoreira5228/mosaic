cmake_minimum_required(VERSION 3.25)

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

file(WRITE "${WORK_DIR}/concurrency.mos" [=[
module concurrency_report;

import std.alloc.bump;
import std.alloc.tracking;
import std.core.alloc;
import std.core.option;
import std.core.result;
import std.sync.channel;
import std.testing;
import std.thread;

fn main() {
    var storage = [testing.ZERO_KILOBYTE];
    let alloc = tracking.Tracking.wrap(bump.new(&raw mut storage[0][0] as raw<u8>, 1024));
    let pair: Result<(channel.Sender<i32>, channel.Receiver<i32>), alloc.AllocError> =
        channel.Channel.new_in(alloc, 2);
    let (sender, receiver) = pair.unwrap();
    var tx = sender;
    var rx = receiver;
    var clone = tx.clone();
    let handle: thread.JoinHandle<i32> =
        thread.spawn() move {
            match tx.send(1) {
                Ok(_) => {}
                Err(_) => {}
            }
            1
        }.unwrap();
    print(rx.recv().unwrap());
    print(handle.join());
    print(clone.send(2).is_ok());
}
]=])

execute_process(
    COMMAND "${MOSAIC}" check --trust-report "${WORK_DIR}/concurrency.mos"
    OUTPUT_VARIABLE concurrency_out
    ERROR_VARIABLE concurrency_err
    RESULT_VARIABLE concurrency_code
)
if(NOT concurrency_code EQUAL 0)
    message(FATAL_ERROR "the concurrency trust report run failed: ${concurrency_err}")
endif()

foreach(needle
    "module std.thread [strict]"
    "  thread_join count=1 in JoinHandle.join x1"
    "  thread_spawn count=1 in spawn x1"
    "module std.sync.channel [strict]"
    "  channel_close_receiver count=1 in Receiver.drop x1"
    "  channel_close_sender count=1 in Sender.drop x1"
    "  channel_clone_sender count=1 in Sender.clone x1"
    "  channel_create count=1 in Channel.new_in x1"
    "  channel_recv count=1 in Receiver.recv x1"
    "  channel_send count=1 in Sender.send x1"
)
    string(FIND "${concurrency_out}" "${needle}" found_at)
    if(found_at EQUAL -1)
        message(FATAL_ERROR "the trust report lacks `${needle}`:\n${concurrency_out}")
    endif()
endforeach()

execute_process(
    COMMAND "${MOSAIC}" check --trust-report "${WORK_DIR}/concurrency.mos"
    OUTPUT_VARIABLE concurrency_repeat
)
if(NOT concurrency_repeat STREQUAL concurrency_out)
    message(FATAL_ERROR "the concurrency trust report is not deterministic")
endif()
