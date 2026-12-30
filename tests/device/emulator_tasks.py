"""All tasks of the stopped unit with their stacks. Inside GDB: source this file. One line for each task: name, bytes of the stack, bytes never used, where.

FreeRTOS fills a new stack with 0xA5, so what still holds that from the lowest address on was never used."""
import gdb

FILLED = 0xA5
LISTS = ('pxReadyTasksLists', 'xDelayedTaskList1', 'xDelayedTaskList2', 'xPendingReadyList', 'xSuspendedTaskList')


def lists():
    for name in LISTS:
        value = gdb.parse_and_eval(name)
        if value.type.strip_typedefs().code == gdb.TYPE_CODE_ARRAY:
            first, last = value.type.strip_typedefs().range()
            yield from (value[number] for number in range(first, last + 1))
        else:
            yield value


def tasks():
    block = gdb.lookup_type('TCB_t').pointer()
    found = {}
    for one in lists():
        end = one['xListEnd'].address
        item = one['xListEnd']['pxNext']
        while int(item) != int(end):
            found[int(item['pvOwner'])] = item['pvOwner'].cast(block).dereference()
            item = item['pxNext']
    for core in range(2):
        running = gdb.parse_and_eval(f'pxCurrentTCBs[{core}]')
        found[int(running)] = running.cast(block).dereference()
    return found.values()


for task in tasks():
    lowest = int(task['pxStack'])
    size = int(task['pxEndOfStack']) - lowest + 1
    held = bytes(gdb.selected_inferior().read_memory(lowest, size))
    unused = next((place for place, byte in enumerate(held) if byte != FILLED), size)
    where = 'PSRAM' if 0x3C000000 <= lowest < 0x3E000000 else 'internal'
    print(f"task {task['pcTaskName'].string()!r} {(size + 15) // 16 * 16} {unused} {where}")
