#!/usr/bin/env python3
"""The part of hwenv.py for network and Bluetooth: ESP-IDF functions of 3.0.0 as trace points, with a simulated station, web server and update.

Traced are set-up calls with their configuration. Data that only passes through (pages, MQTT messages) is not: specs 03c and 03d cover it.
"""
import struct
from xtsim import M, sx
from hwdrivers import caps_text
FOREVER = 0xffffffff
HTTP_IN_PROGRESS = 0x9001                                    # ESP_ERR_HTTPS_OTA_IN_PROGRESS
WIFI_MODE = {0: 'null', 1: 'sta', 2: 'ap', 3: 'apsta'}
class Network:
    connect_ms, address_ms, scan_ms, host_sync_ms = 1500, 500, 2000, 50      # simulated radio, chosen freely
    wifi_init_ms = 0                                         # time the radio start keeps setup() busy; unknown on the board
    ota_blocks, ota_block_ms = 20, 500
    def _network(b):
        s = b.s; h = s.hooks; ev = b.ev; I = lambda x: sx(x, 32); stk = lambda i: s.rd(s.cursp + 4 * (i - 6))
        text = lambda p: s.cstr(p) if p else None
        def rec(addr, name, *args, ret=0):
            def f(s, a): ev(name, **{n: I(a[i]) for i, n in enumerate(args)}); return ret
            h[addr] = f
        h[0x42005e3c] = lambda s, a: 0x3c16a5ed                                                               # esp_err_to_name
        # ---- event loop and Wi-Fi
        rec(0x420b4a18, 'esp_netif_init')
        def loop_new(s, a): ev('esp_event_loop_create_default'); b.evq = []; b.spawn('sys_evt', 20, 2512, 0, b.event_task, 0); return 0
        h[0x42131cc0] = loop_new
        rec(0x420b7db8, 'esp_netif_create_default_wifi_sta', ret=1); rec(0x420b7d60, 'esp_netif_create_default_wifi_ap', ret=2)
        h[0x420b4c50] = lambda s, a: ev('esp_netif_set_hostname', name=text(a[1])) or 0
        h[0x420b4b0c] = lambda s, a: {'WIFI_STA_DEF': 1, 'WIFI_AP_DEF': 2}[s.cstr(a[0])]
        def ip(s, a): s.wb(a[1], (bytes([10, 0, 0, 5, 255, 255, 255, 0, 10, 0, 0, 1]) if a[0] == 1 and b.net['connected'] else bytes(12))); return 0
        h[0x420b4d90] = ip
        def winit(s, a):
            c = struct.unpack('<17I', s.rb(a[0] + 0x30, 68)); n = ('static_rx_buf_num dynamic_rx_buf_num tx_buf_type static_tx_buf_num dynamic_tx_buf_num rx_mgmt_buf_type rx_mgmt_buf_num cache_tx_buf_num csi_enable '
                'ampdu_rx_enable ampdu_tx_enable amsdu_tx_enable nvs_enable nano_enable rx_ba_win wifi_task_core_id beacon_max_len').split()
            t = struct.unpack('<IQB3xiB3xB3xI', s.rb(a[0] + 0x74, 32)); ev('esp_wifi_init', **dict(zip(n, c)), mgmt_sbuf_num=t[0], feature_caps=hex(t[1]), sta_disconnected_pm=t[2], espnow_max_encrypt_num=t[3], tx_hetb_queue_num=t[4], dump_hesigb_enable=t[5], magic=hex(t[6]))
            if b.wifi_init_ms: b.wait(b.wifi_init_ms)
            return 0
        h[0x420b786c] = winit; rec(0x420ed9f4, 'esp_wifi_set_ps', 'type')
        h[0x420ed31c] = lambda s, a: ev('esp_wifi_set_mode', mode=WIFI_MODE[a[0]]) or 0
        def wstart(s, a): ev('esp_wifi_start'); b.net['started'] = True; b.after(20, lambda: b.post('WIFI_EVENT', 2)); return 0
        h[0x420ed35c] = wstart
        def wconnect(s, a):
            ev('esp_wifi_connect')
            if b.net['present']: b.after(b.connect_ms, b.wifi_up)
            else: b.after(b.connect_ms, lambda: b.post('WIFI_EVENT', 5, bytes(39) + bytes([201, 0])))
            return 0
        h[0x420b79b0] = wconnect; rec(0x420b79bc, 'esp_wifi_disconnect')
        def reg(s, a): n = text(s.rd(a[0]) if a[0] >> 24 == 0x3f else a[0]); b.evh.append((a[0], I(a[1]), a[2], a[3])); ev('esp_event_handler_instance_register', base=n, id=I(a[1])); return 0
        h[0x42131c58] = reg
        h[0x420ed948] = lambda s, a: ev('esp_wifi_set_config', interface=a[0], ssid=text(a[1]), password_length=len(s.cstr(a[1] + 32))) or 0
        def getcfg(s, a): s.wb(a[1], (b'home' if b.net['provisioned'] else b'').ljust(0xb8, b'\0')); return 0
        h[0x420ed9b0] = getcfg; b.net.setdefault('provisioned', b.net['present'])
        def scan(s, a): ev('esp_wifi_scan_start', block=a[1], config=s.rb(a[0], 0x2c).hex()); b.after(b.scan_ms, lambda: b.post('WIFI_EVENT', 1, bytes(8))); return 0
        h[0x420ed6b4] = scan; h[0x420ed820] = lambda s, a: (s.wr(a[0], 0, 2), 0)[1]; h[0x420ed874] = lambda s, a: 0; h[0x420eda70] = lambda s, a: M
        # provisioning
        rec(0x4204ad54, 'wifi_prov_mgr_init'); rec(0x4204afc8, 'wifi_prov_mgr_deinit'); rec(0x4204a414, 'wifi_prov_mgr_disable_auto_stop', 'cleanup_delay'); rec(0x4204c18c, 'wifi_prov_scheme_softap_set_httpd_handle'); rec(0x4204b908, 'wifi_prov_mgr_stop_provisioning')
        h[0x4204aa40] = lambda s, a: (ev('wifi_prov_mgr_is_provisioned', result=bool(b.net['provisioned'])), s.wr(a[0], int(b.net['provisioned']), 1), 0)[2]
        h[0x4204b124] = lambda s, a: ev('wifi_prov_mgr_start_provisioning', security=a[0], name=text(a[2])) or 0
        # names and time
        rec(0x4206ecac, 'mdns_init'); h[0x4206b6dc] = lambda s, a: ev('mdns_hostname_set', name=text(a[0])) or 0; h[0x4206b77c] = lambda s, a: ev('mdns_instance_name_set', name=text(a[0])) or 0
        h[0x4206b838] = lambda s, a: ev('mdns_service_add', type=text(a[1]), proto=text(a[2]), port=a[3]) or 0
        h[0x420a6728] = lambda s, a: int(b.net.get('sntp', False)); rec(0x420a66d0, 'esp_sntp_setoperatingmode', 'mode'); rec(0x420a6718, 'esp_sntp_servermode_dhcp', 'enable')
        h[0x420a6700] = lambda s, a: ev('esp_sntp_setservername', index=a[0], server=text(a[1])) or 0
        def sinit(s, a): ev('esp_sntp_init'); b.net['sntp'] = True; return 0
        def sstop(s, a): ev('esp_sntp_stop'); b.net['sntp'] = False; return 0
        h[0x420a66e0] = sinit; h[0x420a66f0] = sstop
        # ---- web server: configuration traced, handlers kept for request()
        b.routes = {}; b.req = None
        def hstart(s, a):
            c = struct.unpack('<IIiIIIHHHHHHB1xHH', s.rb(a[1], 42)); n = 'task_priority stack_size core task_caps max_req_hdr_len max_uri_len server_port ctrl_port max_open_sockets max_uri_handlers max_resp_headers backlog lru_purge recv_timeout_s send_timeout_s'.split()
            d = dict(zip(n, c)); d.update(core=None if c[2] == 0x7fffffff else c[2], task_caps=caps_text(c[3])); ev('httpd_start', **d)
            s.wr(a[0], 0x3fcaff00); return 0
        h[0x420c15d8] = hstart; rec(0x420c1974, 'httpd_stop')
        def route(s, a): u, m, f, c = struct.unpack('<4I', s.rb(a[1], 16)); b.routes[(s.cstr(u), {1: 'GET', 3: 'POST'}.get(m, m))] = (f, c); return 0
        h[0x420c31b4] = route
        for x in (0x420c2cbc, 0x420c2d08, 0x420c2c44): h[x] = lambda s, a: 0                                  # status, type and header of an answer
        def header(s, a):
            v = b.req['headers'].get(s.cstr(a[1]).lower())
            if v is None: return 0x105
            s.wb(a[2], v.encode() + b'\0'); return 0
        h[0x420c2318] = header; h[0x420c253c] = lambda s, a: 0x105                                              # no cookie
        def body(s, a): d = b.req['body'][:a[2]]; b.req['body'] = b.req['body'][a[2]:]; s.wb(a[1], d); return len(d)
        h[0x420c3080] = body
        def answer(s, a): b.answers.append((s.cstr(a[1]) if a[2] == M else s.rb(a[1], a[2]).decode('latin1')) if a[1] else ''); return 0
        h[0x420c2d54] = answer; h[0x420c2eb8] = lambda s, a: b.answers.append(f'error {a[1]}') or 0; b.answers = []
        h[0x420c1540] = lambda s, a: 0x103                                    # no open WebSocket
        def silent(s, a): b.wait(FOREVER); return M
        h[0x420a7e34] = lambda s, a: 3; h[0x420a7928] = h[0x42009e7c] = lambda s, a: 0; h[0x420a7b50] = silent    # socket of the set-up mode's DNS task: nobody asks
        # ---- MQTT and HTTP clients: no server answers
        h[0x42048ecc] = lambda s, a: ev('esp_mqtt_client_init') or b.alloc(8)
        rec(0x42048c40, 'esp_mqtt_client_start'); rec(0x42048d90, 'esp_mqtt_client_stop'); rec(0x42048e68, 'esp_mqtt_client_destroy'); rec(0x42048d40, 'esp_mqtt_client_reconnect')
        for x in (0x42048d08, 0x42049118, 0x4204912c, 0x4204928c): h[x] = lambda s, a: 0
        h[0x420bfb40] = lambda s, a: ev('esp_http_client_init', url=text(s.rd(a[0]))) or b.alloc(8)
        def perform(s, a): b.wait(200); return 0x7002                                                         # ESP_ERR_HTTP_CONNECT
        h[0x420c0580] = perform; h[0x420bf888] = h[0x420bf34c] = h[0x420c03f4] = h[0x421274b8] = lambda s, a: 0
        # ---- update by download
        def obegin(s, a):
            c = s.rd(a[0]); f = struct.unpack('<8I', s.rb(a[0], 32)); ev('esp_https_ota_begin', url=text(s.rd(c)), timeout_ms=s.rd(c + 0x4c), buffer_size=s.rd(c + 0x64), keep_alive=s.rd(c + 0x7c, 1), bulk_flash_erase=f[2] & 255, partial_http_download=f[2] >> 8 & 255, max_http_request_size=f[3])
            b.wait(1000); s.wr(a[1], s.malloc(8)); b.ota_left = b.ota_blocks; return 0
        h[0x420c429c] = obegin; h[0x4212761c] = lambda s, a: 2000000; h[0x42127608] = lambda s, a: 2000000 * (b.ota_blocks - b.ota_left) // b.ota_blocks
        def operform(s, a):
            ev('esp_https_ota_perform'); b.wait(b.ota_block_ms)
            if b.ota_left == 0: return b.ota_result
            b.ota_left -= 1; return HTTP_IN_PROGRESS
        h[0x420c468c] = operform; b.ota_result = 0; h[0x420c494c] = lambda s, a: 1; rec(0x420c4970, 'esp_https_ota_finish'); rec(0x420c4a38, 'esp_https_ota_abort')
        # ---- Bluetooth host (NimBLE)
        h[0x42135e6c] = lambda s, a: ev('esp_log_level_set', tag=text(a[0]), level=a[1])
        rec(0x420549b0, 'nimble_port_init'); rec(0x42054a88, 'nimble_port_deinit')
        def nstop(s, a): ev('nimble_port_stop'); b.host_stop = True; return 0
        h[0x42054af0] = nstop
        def nrun(s, a): ev('nimble_port_freertos_init'); b.host_stop = False; b.host_work = []; b.spawn('nimble_host', 21, 4096, 0, a[0], 0); b.yield_()
        h[0x42054bcc] = nrun
        def nloop(s, a):
            ev('nimble_port_run'); b.wait(b.host_sync_ms); f = s.rd(0x3fca1128 + 0x14); s.call(f, sp=b.new_stack())  # ble_hs_cfg.sync_cb
            while not b.host_stop:
                while b.host_work: b.host_work.pop(0)()
                b.wait(10)
        h[0x40377614] = nloop
        def ndone(s, a): ev('nimble_port_freertos_deinit'); b.cur.state = 'dead'; b._switch(b.cur)
        h[0x42054bd8] = ndone
        def disc(s, a):
            itvl, win, pol, fl = struct.unpack('<HHBB', s.rb(a[2], 6)); ev('ble_gap_disc', own_addr_type=a[0], duration_ms=I(a[1]), interval=itvl, window=win, filter_policy=pol, limited=fl & 1, passive=fl >> 1 & 1, filter_duplicates=fl >> 2 & 1)
            if 0 < I(a[1]) < 1 << 30:                                                                         # the scan ends by itself: event 8, reason 0
                cb, arg = a[3], a[4]
                def ended():
                    def work():
                        p = b.alloc(64); s.wb(p, bytes([8]) + bytes(63)); s.call(cb, p, arg, sp=b.new_stack()); b.release(p)
                    b.host_work.append(work)
                b.after(a[1], ended)
            return 0
        h[0x42052bcc] = disc; rec(0x42052ba0, 'ble_gap_disc_cancel')
    # ---- helpers
    def wifi_up(b): b.net['connected'] = True; b.post('WIFI_EVENT', 4, bytes(48)); b.after(b.address_ms, lambda: b.post('IP_EVENT', 0, struct.pack('<I', 1) + bytes([10, 0, 0, 5, 255, 255, 255, 0, 10, 0, 0, 1, 1, 0, 0, 0])))
    def post(b, base, i, data=b'\0' * 8):
        b.evq.append((base, i, data)); t = next(t for t in b.tasks if t.name == 'sys_evt')
        if t.state == 'wait': b.ready(t, 1)
    def event_task(b, s):
        while True:
            while b.evq:
                base, i, data = b.evq.pop(0); p = b.alloc(len(data)); s.wb(p, data)
                for bp, want, f, arg in list(b.evh):
                    name = s.cstr(s.rd(bp) if bp >> 24 == 0x3f else bp)
                    if name == base and want in (-1, i): s.call(f, arg, bp, i, p, sp=b.cur.sp)
                b.release(p)
            b.wait(FOREVER)
    def request(b, url, method='GET', body=b'', headers=None):
        """One request to the original's web server, in a task like the one of ESP-IDF's server."""
        f, ctx = b.routes[(url, method)]; b.req = dict(body=body, headers={'content-type': 'application/json', **(headers or {})})
        def task(s):
            r = b.alloc(0x240); s.wb(r, bytes(0x240)); s.wr(r + 0x214, ctx); s.wb(r + 8, url.encode() + b'\0'); s.wr(r + 0x20c, len(body)); s.call(f, r, sp=b.cur.sp); b.cur.state = 'dead'; b._switch(b.cur)
        b.spawn('httpd', 5, 6144, None, task, 0)
