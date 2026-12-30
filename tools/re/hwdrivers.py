#!/usr/bin/env python3
"""The part of hwenv.py below the firmware: ESP-IDF driver functions of 3.0.0 as trace points, and simulated devices behind them.

Every hook writes one trace entry with the name ESP-IDF gives the function and its decoded arguments. Structures follow the headers of ESP-IDF 5.5.
Devices: ST7701 panel (commands are read from the pins), GT911 and FT6xxx touch, AHT20, STM32 with a boiler, Wi-Fi station, Bluetooth host.
"""
import struct
from xtsim import M, sx
FOREVER = 0xffffffff
GPIO, IOMUX, LCD, GDMA = 0x60004000, 0x60009000, 0x60041000, 0x6003f000
FUNC_IN, FUNC_OUT, U1 = GPIO + 0x154, GPIO + 0x554, 15    # GPIO matrix: input and output selection; signal number of UART 1 data
ROM_IN_SIGNAL = 0x40001a94
LCD_REG = {0x00: 'LCD_CLOCK', 0x14: 'LCD_USER', 0x18: 'LCD_MISC', 0x1c: 'LCD_CTRL', 0x20: 'LCD_CTRL1', 0x24: 'LCD_CTRL2', 0x64: 'LC_DMA_INT_ENA', 0x70: 'LC_DMA_INT_CLR'}
GDMA_REG = {0x60: 'OUT_CONF0', 0x64: 'OUT_CONF1', 0x80: 'OUT_LINK', 0xa4: 'OUT_PRI', 0xa8: 'OUT_PERI_SEL'}
MODE = {0: 'disable', 1: 'input', 2: 'output', 3: 'input_output', 6: 'output_od', 7: 'input_output_od'}
INTR = {0: 'disable', 1: 'posedge', 2: 'negedge', 3: 'anyedge', 4: 'low_level', 5: 'high_level'}
CAPS = ((1 << 2, '8bit'), (1 << 3, 'dma'), (1 << 10, 'spiram'), (1 << 11, 'internal'), (1 << 12, 'default'))
RESET = ('unknown', 'power on', 'external', 'restart', 'panic', 'interrupt watchdog', 'task watchdog', 'watchdog', 'deep sleep', 'brownout')      # esp_reset_reason_t
SPI_CS, SPI_CLK, SPI_MOSI, LCD_RESET, TOUCH_INT, TOUCH_RESET, STM_RESET, STM_BOOT = 1, 12, 11, 43, 10, 38, 13, 44
UART_WAIT = 10                                               # ms between two looks of a task that waits for bytes
def caps_text(c): return '|'.join(n for b, n in CAPS if c & b) or hex(c)
def crc8(d):
    c = 0xff
    for x in d:
        c ^= x
        for _ in range(8): c = (c << 1 ^ 0x31 if c & 128 else c << 1) & 255
    return c
def nib(b): return bytes(n for x in b for n in (x >> 4, x & 15))
def frame(typ, payload): return b'\xa0' + nib(bytes([typ]) + payload) + b'\0\0\0\0\x60'
class Drivers:
    # ---- pins and registers
    def level(b, pin, v, via):
        """A pin that the firmware drives changes. Clock and data of the panel's command interface are read here, bit by bit."""
        old = b.pins.get(pin, 1); b.pins[pin] = v; p = b.spi
        if pin == TOUCH_RESET and v and not old and b.touch == 'GT911': b.gt_address = 0x14 if b.pins.get(TOUCH_INT) else 0x5d  # the chip reads its address from this pin
        if pin == STM_RESET and v != old: b.stm['life'] = b.stm.get('life', 0) + 1                             # held in reset or started again: answers under way are gone
        if pin == STM_RESET and v and not old: b.stm.update(boot=bool(b.stm['present'] and b.pins.get(STM_BOOT)), want=None, part=b'')
        if via == 'driver, traced': return
        if pin == LCD_RESET or via != 'register': b.flush(); b.ev('gpio_set_level', gpio=pin, level=v); return
        if pin == SPI_CS and v and p.get('bits'): raise Exception('command interface: incomplete word')
        if pin == SPI_CLK and v and not old and b.pins.get(SPI_CS) == 0:
            p['bits'] = p.get('bits', '') + str(b.pins.get(SPI_MOSI, 0))
            if len(p['bits']) == 9:
                w = int(p.pop('bits'), 2)
                if w < 256: b.flush(); p['cmd'] = w; p['data'] = b''
                else: p['data'] += bytes([w & 255])
    def flush(b):
        p = b.spi
        if 'cmd' in p: c, d = p.pop('cmd'), p.pop('data'); b.ev('panel_command', cmd=f'{c:02x}', data=d.hex())
    def reg_read(b, a): return b.s.reg.get(a, 0x100 if FUNC_OUT <= a < FUNC_OUT + 4 * 49 else 0)               # after a reset no peripheral drives a pin
    def drives(b, pin):
        """What the ESP32 puts on a pin: the number of a peripheral signal, 'level', or None if the pin is only an input."""
        r = b.reg_read(GPIO + (0x20 if pin < 32 else 0x2c)) >> (pin & 31) & 1; f = b.reg_read(FUNC_OUT + 4 * pin) & 0x1ff
        return None if not r else 'level' if f == 0x100 else f
    def reg_write(b, a, v):
        r = b.s.reg; o = a - GPIO
        if o in (0x04, 0x10):                                                                                   # whole output word, as gpio_set_level never does
            raise Exception('write to GPIO_OUT')
        if o in (0x08, 0x0c, 0x14, 0x18):
            for i in range(32):
                if v >> i & 1: b.level(i + (32 if o > 0x10 else 0), int(o in (0x08, 0x14)), 'driver, traced' if b.driver else 'register')
            return
        if o in (0x24, 0x28, 0x30, 0x34): base = GPIO + (0x20 if o < 0x2c else 0x2c); r[base] = r.get(base, 0) | v if o in (0x24, 0x30) else r.get(base, 0) & ~v; return
        r[a] = v
        if LCD <= a < LCD + 0x100: b.ev('register', name='LCD_CAM.' + LCD_REG.get(a - LCD, hex(a - LCD)), value=f'{v:08x}')
        elif GDMA <= a < GDMA + 0x3c0:
            n, o = divmod(a - GDMA, 0xc0); name = GDMA_REG.get(o, hex(o))
            b.ev('register', name=f'GDMA{n}.{name}', value='descriptor|%x' % (v >> 20) if name == 'OUT_LINK' else f'{v:08x}')
    def interrupt_on(b, pin):
        i = b.isr.get(pin)
        if i and i.get('fn') and i.get('on'): b.interrupt(i['fn'], i['arg'])
    # ---- drivers
    def _drivers(b):
        s = b.s; h = s.hooks; b.spi = {}; i32 = lambda p, n: struct.unpack(f'<{n}i', s.rb(p, 4 * n)); ev = b.ev; I = lambda x: sx(x, 32)
        stk = lambda i: s.rd(s.cursp + 4 * (i - 6))
        def rec(addr, name, *args, ret=0):
            def f(s, a): ev(name, **{n: I(a[i]) for i, n in enumerate(args)}); return ret
            h[addr] = f
        # pins
        def config(s, a):
            lo, hi, mode, up, down, intr = struct.unpack('<6I', s.rb(a[0], 24)); mask = lo | hi << 32
            for i in range(64):
                if mask >> i & 1: ev('gpio_config', gpio=i, mode=MODE[mode], pull_up=up, pull_down=down, interrupt=INTR[intr])
        N = b.native; N(0x42099d64, config)
        N(0x42099bbc, lambda s, a: b.level(a[0], a[1], 'driver'))
        def digital_write(s, a):                                                                              # vendor helper that writes the set/clear register
            if b.spi.get('bits') is None: b.level(a[0] & 255, int(bool(a[1])), 'helper')
            return 0
        h[0x403774e8] = digital_write
        N(0x42099ce8, lambda s, a: ev('gpio_set_direction', gpio=a[0], mode=MODE[a[1]]))
        N(0x42099c54, lambda s, a: ev('gpio_set_pull_mode', gpio=a[0], pull={0: 'up', 1: 'down', 2: 'both', 3: 'none'}[a[1]]))
        N(0x4209a44c, lambda s, a: ev('gpio_sleep_sel_dis', gpio=a[0])); rec(0x420093fc, 'esp_sleep_enable_gpio_wakeup'); rec(0x42009414, 'esp_sleep_enable_uart_wakeup', 'uart')
        h[0x4209a0e8] = lambda s, a: ev('gpio_wakeup_enable', gpio=a[0], interrupt=INTR[a[1]]) or 0
        h[0x42099720] = lambda s, a: ev('gpio_set_intr_type', gpio=a[0], interrupt=INTR[a[1]]) or 0
        def isr_service(s, a): ev('gpio_install_isr_service', flags=hex(a[0]), core=b.core()); return 0
        h[0x4209a048] = isr_service
        def isr_add(s, a): ev('gpio_isr_handler_add', gpio=a[0]); b.isr.setdefault(a[0], {}).update(fn=a[1], arg=a[2]); return 0
        h[0x42099e90] = isr_add
        def isr_on(s, a): ev('gpio_intr_enable', gpio=a[0]); b.isr.setdefault(a[0], {})['on'] = True; return 0
        h[0x420997ec] = isr_on
        def out_signal(s, a):                                                                                # ROM: output matrix, output enable
            s.reg[FUNC_OUT + 4 * a[0]] = a[1] | a[2] << 9 | a[3] << 11; r = GPIO + (0x20 if a[0] < 32 else 0x2c); s.reg[r] = s.reg.get(r, 0) | 1 << (a[0] & 31)
            if not b.driver: ev('esp_rom_gpio_connect_out_signal', gpio=a[0], signal=a[1], out_inv=a[2], oen_inv=a[3])
        h[0x40001aa0] = out_signal
        def in_signal(s, a): s.reg[FUNC_IN + 4 * a[1]] = a[0] | a[2] << 6 | 1 << 7
        h[ROM_IN_SIGNAL] = in_signal
        def rom_delay(s, a): b.flush(); ev('esp_rom_delay_us', us=a[0]); b.us += a[0]
        h[0x40000600] = rom_delay
        # display
        def i80(s, a):
            c = i32(a[0], 24); ev('esp_lcd_new_i80_bus', dc=c[0], wr=c[1], clk_src=c[2], data=list(c[3:19]), bus_width=c[19], max_transfer_bytes=c[20], align=list(c[21:23]))
            s.wr(a[1], s.malloc(16)); s.reg[GDMA + 0xa8] = 5; return 0                                         # IDF attaches a DMA channel; the first one is taken here
        h[0x420989a0] = i80; rec(0x42099184, 'esp_lcd_del_i80_bus')
        def ial(s, a): ev('esp_intr_alloc_intrstatus', source=I(a[0]), flags=hex(a[1]), status_register=hex(a[2]), status_mask=a[3], core=b.core()); s.wr(stk(6), s.malloc(16)); return 0
        h[0x42006e08] = ial; h[0x40376664] = lambda s, a: ev('esp_intr_enable') or 0; h[0x42006f14] = lambda s, a: ev('esp_intr_free') or 0
        def msync(s, a): ev('esp_cache_msync', offset=a[0] - b.fb if b.fb else None, size=a[1], flags=hex(a[2])); return 0
        h[0x40381e3c] = msync
        def ledc_ch(s, a): c = i32(a[0], 8); ev('ledc_channel_config', gpio=c[0], speed_mode=c[1], channel=c[2], intr=c[3], timer=c[4], duty=c[5], hpoint=c[6], sleep_mode=c[7]); return 0
        def ledc_t(s, a): c = i32(a[0], 6); ev('ledc_timer_config', speed_mode=c[0], duty_resolution=c[1], timer=c[2], freq_hz=c[3], clk_cfg=c[4]); return 0
        h[0x420b9580] = ledc_ch; h[0x420b9228] = ledc_t
        rec(0x420b97ec, 'ledc_set_duty', 'speed_mode', 'channel', 'duty'); rec(0x420b93f0, 'ledc_update_duty', 'speed_mode', 'channel')
        # power, watchdog, restart
        def lock_new(s, a):
            n = s.cstr(a[2]); p = s.malloc(8); b.locks[p] = [n, 0]; s.wr(a[3], p); ev('esp_pm_lock_create', type={0: 'cpu_freq_max', 1: 'apb_freq_max', 2: 'no_light_sleep'}[a[0]], name=n); return 0
        def lock_on(s, a): b.locks[a[0]][1] += 1; ev('esp_pm_lock_acquire', name=b.locks[a[0]][0]); return 0
        def lock_off(s, a):
            if not b.locks[a[0]][1]: ev('esp_pm_lock_release', name=b.locks[a[0]][0], result='ESP_ERR_INVALID_STATE'); return 0x103
            b.locks[a[0]][1] -= 1; ev('esp_pm_lock_release', name=b.locks[a[0]][0]); return 0
        h[0x4209a830] = lock_new; h[0x4037d0a8] = lock_on; h[0x4037d0e0] = lock_off
        h[0x4209a8f8] = lambda s, a: ev('esp_pm_configure', max_freq_mhz=s.rd(a[0]), min_freq_mhz=s.rd(a[0] + 4), light_sleep_enable=s.rd(a[0] + 8, 1)) or 0
        h[0x4209e0b4] = lambda s, a: ev('esp_task_wdt_reconfigure', timeout_ms=s.rd(a[0]), idle_core_mask=s.rd(a[0] + 4), trigger_panic=s.rd(a[0] + 8, 1)) or 0
        def wdt(name):
            def f(s, a):
                t = b.task_by_handle[a[0]] if a and a[0] and name != 'esp_task_wdt_reset' else b.cur
                if name == 'esp_task_wdt_add': b.wdt[t.name] = b.us
                elif name == 'esp_task_wdt_delete': b.wdt.pop(t.name, None)
                else:
                    if t.name not in b.wdt: return 0x105
                    b.wdt[t.name] = b.us
                ev(name, watched=t.name); return 0
            return f
        h[0x4209ddd0] = wdt('esp_task_wdt_add'); h[0x4209e00c] = wdt('esp_task_wdt_delete'); h[0x4209df64] = wdt('esp_task_wdt_reset')
        def restart(s, a): ev('esp_restart'); b.end('restart')
        h[0x42004bdc] = restart
        h[0x42134cc4] = lambda s, a: ev('esp_reset_reason', result=b.reset_reason) or RESET.index(b.reset_reason)
        def deep(s, a): ev('esp_deep_sleep', us=a[1] << 32 | a[0]); b.end('deep sleep')
        h[0x420093ec] = deep
        h[0x4209f6b4] = lambda s, a: (s.wb(a[0], b.mac), 0)[1]; h[0x4209f724] = lambda s, a: (s.wb(a[0], b.mac), 0)[1]
        def rnd(s, a): s.wb(a[0], bytes((i * 37 + 1) & 255 for i in range(a[1]))); return None
        h[0x42006864] = rnd
        h[0x4200611c] = h[0x42006148] = h[0x420061e8] = lambda s, a: 100000
        def heap_info(s, a): s.wb(a[0], struct.pack('<7I', 100000, 100000, 50000, 90000, 100, 10, 110)); return None
        h[0x42006174] = heap_info
        # UART to the STM32
        def ucfg(s, a):
            c = i32(a[1], 7); ev('uart_param_config', uart=a[0], baud_rate=c[0], data_bits=c[1] + 5, parity={0: 'none', 2: 'even', 3: 'odd'}[c[2]], stop_bits={1: '1', 2: '1.5', 3: '2'}[c[3]], flow_ctrl=c[4], source_clk=c[6]); b.baud = c[0]; return 0
        h[0x420a1b08] = ucfg; N(0x420a173c, lambda s, a: ev('uart_set_pin', uart=I(a[0]), tx=I(a[1]), rx=I(a[2]), rts=I(a[3]), cts=I(a[4])))
        def uinst(s, a): ev('uart_driver_install', uart=a[0], rx_buffer=a[1], tx_buffer=a[2], queue=a[3], intr_flags=a[5]); b.uart_open = True; b.stm['rx'] = b''; return 0
        h[0x420a2514] = uinst
        def udel(s, a): ev('uart_driver_delete', uart=a[0]); b.uart_open = False; return 0
        h[0x420a2440] = udel; rec(0x420a2874, 'uart_set_wakeup_threshold', 'uart', 'edges'); rec(0x420a22c0, 'uart_flush_input', 'uart'); rec(0x420a1a70, 'uart_set_rts', 'uart', 'level')
        rec(0x420a1ec0, 'uart_wait_tx_done', 'uart', 'ticks')
        def uwrite(s, a):
            d = s.rb(a[1], a[2]); ev('uart_write_bytes', uart=a[0], data=d.hex())
            if b.drives(SPI_CLK) == U1: b.stm_receives(d)
            else: b.lost.append((b.now(), 'to the STM32', d.hex()))                                            # GPIO 12 is not connected to the UART now
            return a[2]
        h[0x420a208c] = uwrite
        def uread(s, a):                                                                                      # returns when all bytes are there or the time is up
            end = b.us + a[3] * 1000; q = b.stm
            while len(q['rx']) < a[2] and b.us < end: b.wait(min(UART_WAIT, (end - b.us) / 1000))
            d, q['rx'] = q['rx'][:a[2]], q['rx'][a[2]:]
            if d: s.wb(a[1], d)
            if d or a[3]: ev('uart_read_bytes', uart=a[0], **({'timeout_ms': a[3]} if a[3] else {}), data=d.hex())
            return len(d)
        h[0x420a2118] = uread; h[0x420a2248] = lambda s, a: (s.wr(a[1], len(b.stm['rx'])), 0)[1]
        # I2C master
        def bus(s, a):
            c = struct.unpack('<iiiiB3xiII', s.rb(a[0], 32)); ev('i2c_new_master_bus', port=c[0], sda=c[1], scl=c[2], clk_source=c[3], glitch_ignore=c[4], intr_priority=c[5], queue=c[6], pull_up=c[7] & 1, critical_section=b.critical)
            b.bus = s.malloc(0x100); s.wb(b.bus, bytes(0x100)); port = s.malloc(0x80); s.wb(port, bytes(0x80)); s.wr(b.bus, port); s.wr(b.bus + 4, b.qnew(1, 0, 1)); s.wr(b.bus + 12, 5); s.wr(a[1], b.bus); return 0  # master, own lock, idle
        h[0x42130ee0] = bus
        def dev(s, a): n, ad, _, hz, w, fl = struct.unpack('<iHHIII', s.rb(a[1], 20)); ev('i2c_master_bus_add_device', address=ad, address_bits=7 if n == 0 else 10, scl_hz=hz, scl_wait_us=w, flags=fl)
        N(0x42131508, dev); N(0x42131448, lambda s, a: ev('i2c_master_bus_rm_device', address=s.rd(a[0] + 4, 2))); rec(0x4213165c, 'i2c_master_bus_reset')
        def there(ad): return ad == 0x38 and b.aht or ad == {'GT911': b.gt_address, 'FT6xxx': 0x48}.get(b.touch)
        def result(ok): return {} if ok else {'result': 'no answer'}
        def probe(s, a): ok = there(a[1]); ev('i2c_master_probe', address=a[1], timeout_ms=I(a[2]), **result(ok)); return 0 if ok else 0x105
        h[0x42131a20] = probe
        def tx(s, a): ad = s.rd(a[0] + 4, 2); d = s.rb(a[1], a[2]); ok = there(ad); ev('i2c_master_transmit', address=ad, tx=d.hex(), timeout_ms=I(a[3]), **result(ok)); ok and b.i2c_write(ad, d); return 0 if ok else 0x103
        def rx(s, a):
            ad = s.rd(a[0] + 4, 2); ok = there(ad); d = b.i2c_read(ad, a[2]) if ok else b''; ev('i2c_master_receive', address=ad, length=a[2], timeout_ms=I(a[3]), **({'rx': d.hex()} if ok else result(ok)))
            if ok: s.wb(a[1], d)
            return 0 if ok else 0x103
        def txrx(s, a):
            ad = s.rd(a[0] + 4, 2); d = s.rb(a[1], a[2]); ok = there(ad)
            if ok: b.i2c_write(ad, d); r = b.i2c_read(ad, a[4]); s.wb(a[3], r)
            ev('i2c_master_transmit_receive', address=ad, tx=d.hex(), length=a[4], timeout_ms=I(a[5]), **({'rx': r.hex()} if ok else result(ok))); return 0 if ok else 0x103
        h[0x4213180c] = tx; h[0x42131978] = rx; h[0x42131880] = txrx
        # storage
        def opn(s, a):
            n = s.cstr(a[0])
            if a[1] == 0 and n not in b.nvs: return 0x1102
            b.nvs.setdefault(n, {}); b.handles.append(n); s.wr(a[2], len(b.handles)); return 0
        b.handles = []; ns = lambda a: b.nvs[b.handles[a[0] - 1]]
        rec(0x420a29dc, 'nvs_flash_init'); rec(0x420a2994, 'nvs_flash_init_partition'); h[0x420a2a6c] = opn; h[0x420a29ec] = lambda s, a: opn(s, [a[1], a[2], a[3]])
        h[0x420a2ea8] = lambda s, a: None
        h[0x420a2bfc] = lambda s, a: ev('nvs_commit', namespace=b.handles[a[0] - 1]) or 0
        def erase(s, a): k = s.cstr(a[1]); there = ns(a).pop(k, None); ev('nvs_erase_key', key=k); return 0 if there else 0x1102
        h[0x420a2a84] = erase
        def put(t, val):
            def f(s, a): k = s.cstr(a[1]); v = val(s, a); ns(a)[k] = (t, v); ev('nvs_set_' + t, key=k, value=v); return 0
            return f
        def get(t, n):
            def f(s, a):
                v = ns(a).get(s.cstr(a[1]))
                if v is None or v[0] != t: return 0x1102
                s.wb(a[2], (v[1] & (1 << 8 * n) - 1).to_bytes(n, 'little')); return 0
            return f
        for t, n, w, r in (('i8', 1, 0x420a2ab4, 0x420a2c8c), ('u8', 1, 0x420a2aec, 0x420a2cc0), ('i32', 4, 0x420a2b5c, 0x420a2d5c), ('u32', 4, 0x420a2b90, 0x420a2d90)):
            h[w] = put(t, lambda s, a, n=n, t=t: sx(a[2] & (1 << 8 * n) - 1, 8 * n) if t[0] == 'i' else a[2] & (1 << 8 * n) - 1); h[r] = get(t, n)
        h[0x420a2bc4] = put('i64', lambda s, a: sx(a[3] << 32 | a[2], 64)); h[0x420a2dc4] = get('i64', 8); h[0x420a2cf4] = get('i16', 2); h[0x420a2d28] = get('u16', 2); h[0x420a2df8] = get('u64', 8)
        h[0x420a2c28] = put('str', lambda s, a: s.cstr(a[2])); h[0x420a2c58] = put('blob', lambda s, a: s.rb(a[2], a[3]).hex())
        def gets(t, enc):
            def f(s, a):
                v = ns(a).get(s.cstr(a[1]))
                if v is None or v[0] != t: return 0x1102
                d = enc(v[1])
                if a[2]:
                    if s.rd(a[3]) < len(d): return 0x110c
                    s.wb(a[2], d)
                s.wr(a[3], len(d)); return 0
            return f
        h[0x420a2e2c] = gets('str', lambda v: v.encode('latin1') + b'\0'); h[0x420a2e40] = gets('blob', bytes.fromhex)
        # update slots
        h[0x4209b25c] = lambda s, a: 0x3c16a5ec
        def slot(s, a):
            if b.ota_state is None: return 0x105
            s.wr(a[1], {'new': 0, 'pending verify': 1, 'valid': 2, 'undefined': M}[b.ota_state]); return 0
        h[0x4209b954] = slot
        def confirm(s, a): ev('esp_ota_mark_app_valid_cancel_rollback'); b.ota_state = 'valid'; return 0
        h[0x4209b948] = confirm
        # port spinlocks: only noted, to see what runs with interrupts off
        def enter(s, a): b.critical += 1; return 1
        def leave(s, a): b.critical -= 1
        b.critical = 0; h[0x403847e0] = enter; h[0x40384928] = leave
    # ---- devices on the I2C bus
    def i2c_write(b, ad, d):
        if ad == 0x38:
            b.aht_cmd = d
            if d[:1] == b'\xac': b.aht_ready = b.us + 80000
        elif ad == 0x48: b.gt_reg = d[0]
        else:
            b.gt_reg = d[0] << 8 | d[1]
            for i, x in enumerate(d[2:]):
                if 0x8047 <= b.gt_reg + i < 0x8047 + 185: b.gt_config[b.gt_reg + i - 0x8047] = x
    def i2c_read(b, ad, n):
        if ad == 0x38:
            busy = 0x80 if b.us < b.aht_ready else 0; t = round((b.temperature + 50) / 200 * (1 << 20)); r = round(b.humidity / 100 * (1 << 20)); st = busy | (0x18 if b.aht_calibrated else 0)
            if n == 1: return bytes([st])
            d = bytes([st, r >> 12, r >> 4 & 255, (r & 15) << 4 | t >> 16, t >> 8 & 255, t & 255]); return (d + bytes([crc8(d)]))[:n]
        p = b.point
        if ad == 0x48: return bytes([1, p[0] >> 8, p[0] & 255, p[1] >> 8, p[1] & 255, 0])[:n] if p else bytes(n)
        r = b.gt_reg
        if r == 0x814e: return bytes([0x81 if p else 0x80])[:n]
        if 0x814f <= r < 0x8157: return (bytes([0]) + struct.pack('<HHH', *(p or (0, 0)), 20) + b'\0')[:n]
        if 0x8047 <= r < 0x8047 + 185: return bytes(b.gt_config[r - 0x8047:]).ljust(n, b'\0')[:n]
        return bytes(n)
    gt_address = 0x5d; aht_calibrated = True; fb = 0; baud = 0
    def i2c_devices(b):
        """Addresses in the driver's own list of devices on the bus."""
        p = b.s.rd(b.bus + 0xc8); out = []
        while p: out.append(b.s.rd(b.s.rd(p) + 4, 2)); p = b.s.rd(p + 4)
        return out
    def touch_at(b, x, y): b.point = (x, y)
    def touch_up(b): b.point = None
    # ---- STM32 and boiler
    BOILER = {0: 0x0000, 3: 0x0100, 5: 0, 15: 24 << 8 | 20, 17: 0, 18: 0x0180, 25: 45 << 8, 26: 48 << 8, 28: 38 << 8, 48: 60 << 8 | 35, 49: 80 << 8 | 30, 6: 0x0303, 56: 50 << 8, 57: 70 << 8, 125: 0x0202, 127: 0x0101}
    def stm_receives(b, d):
        q = b.stm
        if q['boot']: b.boot_loader(d); return
        if not q['present'] or not b.pins.get(STM_RESET, 1) or b.baud != 200000 or d[:1] != b'\xa0' or d[-1:] != b'\x60': return
        x = bytes(d[i] << 4 | d[i + 1] for i in range(1, len(d) - 1, 2)); q['seen'].append((b.now(), x[0]))
        life = q.get('life', 0)
        if x[0] == 1: b.after(5, lambda: b.stm_sends(frame(2, bytes([1, 1, 1]) + struct.pack('<I', b.us // 1000)), life))
        if x[0] == 4:
            w = struct.unpack('<I', x[1:5])[0]; i = w >> 16 & 255; typ = w >> 28 & 7
            if q.get('burner') and i == 0: on = w >> 8 & 1; b.BOILER = {**b.BOILER, 0: 0x000a if on else 0, 17: 40 << 8 if on else 0}      # burns while "heating on" is asked for: heating, flame, 40 %
            if q['boiler']: r = ((5 if typ else 4) if i in b.BOILER else 7) << 28 | i << 16 | (w & 0xffff if typ else b.BOILER.get(i, 0)); r |= (bin(r).count('1') & 1) << 31; st = 1; ms = q['answer_ms']
            else: r = 0; st = 3; ms = 1000
            b.after(ms, lambda: b.stm_sends(frame(5, struct.pack('<IB', r, st)), life))
    def boot_loader(b, d):
        """The UART boot loader in the STM32's ROM: only what the original uses (ST application note AN3155). Erase time 22 ms a page is an assumption."""
        q = b.stm; w = q['want']; A = b'\x79'; life = q.get('life', 0); say = lambda r, ms=0: b.after(ms, lambda: b.stm_sends(r, life)) if ms else b.stm_sends(r)
        if b.baud != 115200: return
        if w is None:
            c = d[0]
            if c == 0x7f: say(A)
            elif c == 0: say(A + bytes([11, 0x31, 0, 1, 2, 0x11, 0x21, 0x31, 0x44, 0x63, 0x73, 0x82, 0x92]) + A)
            elif c == 1: say(A + b'\x31\0\0' + A)
            elif c == 2: say(A + b'\x01\x04\x40' + A)
            elif c in (0x11, 0x31, 0x43, 0x44): q['want'] = ('address' if c < 0x40 else 'erase', c); say(A)
            else: b.lost.append((b.now(), 'boot loader does not know', d.hex())); say(b'\x1f')
        elif w[0] == 'address': q['at'] = int.from_bytes(d[:4], 'big'); q['want'] = ('data' if w[1] == 0x31 else 'length', w[1]); say(A)
        elif w[0] == 'data':
            q['part'] += d; n = q['part'][0] + 1
            if len(q['part']) < n + 2: return
            q['flash'][q['at']] = q['part'][1:1 + n]; q['part'] = b''; q['want'] = None; say(A, 5)
        elif w[0] == 'length': n = d[0] + 1; q['want'] = None; say(A + q['flash'].get(q['at'], b'\xff' * n)[:n])
        else: n = int.from_bytes(d[:2], 'big') + 1 if w[1] == 0x44 else d[0] + 1; q['want'] = None; say(A, 22 * n)
    def stm_sends(b, d, life=None):
        if not (b.uart_open and b.stm['present'] and b.pins.get(STM_RESET, 1)) or life not in (None, b.stm.get('life', 0)): return
        if b.drives(SPI_MOSI) is not None: b.lost.append((b.now(), 'from the STM32', d.hex())); return          # two outputs on one line
        b.interrupt_on(SPI_MOSI); b.stm['rx'] += d
    def stm_sensors(b):
        if not b.stm['boot']: b.stm_sends(frame(3, struct.pack('<IfH', 0, 4095.94, 120)))
        b.after(b.stm['sensors_ms'], b.stm_sensors)
