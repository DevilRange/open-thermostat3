"""First values and scenarios of the simulated thermostat.

A scenario is a set of changes on top of FIRST_VALUES. Names of JSON fields and default settings: specs 03a, 03c, 04b.
"""

FIRST_VALUES = {
    'live': {'room': '20.4', 'flow': '41.3', 'water': '48.0', 'action': 'idle', 'water_action': 'idle', 'error': '',
             'cooling_available': False},
    'room': {'mode': 'heat', 'target': 21.0, 'manual_target': 50.0},
    'water': {'mode': 'water', 'target': 60.0, 'range': None},  # range: (w_min, w_max), None = a firmware that does not send them
    'hold': {'mode': 'off', 'lasts_s': 0, 'before': 21.0, 'has_clock': True},  # lasts_s: remaining time, 0 = without end
    'status': {
        'fwVersion': '3.0.0', 'memFreeTotal': 112, 'memFreeLargest': 68, 'memFreeSmallest': 74, 'memFrag': '39%',
        'boilerUpper': 75, 'relModLevel': 0, 'flameOn': False, 'boilerMax': 80, 'nvsStatus': 'OK', 'otStatus': 'OK',
        'sensorType': 'BuiltIn', 'sensorState': 'OK', 'sensorLastSeen': 3, 'bleSensorRssi': 0, 'bleSensorBatt': '--',
        'bleSensorLoss': '--', 'uiError': '', 'time': '18:20:05', 'uptime': 273900, 'pidIntegralCurrent': 38.2,
        'memberIdBoiler': 8, 'chWaterPressure': 1.6, 'dhw2Temperature': 0, 'outsideTemperature': 4.2,
        'exhaustTemperature': 0, 'faultCode': 0, 'faultFlags': '', 'remoteOverride': 0, 'remoteOverrideFn': 0,
        'otErrStats': '0.0% 0.1% 0.2% 0.0%',
        'chipProgram': 1, 'chipBoard': 1, 'chipCpu': 1, 'chipUptimeRaw': 273902417,  # ours only (docs/features/F15-read-second-chip.md)
        'chipSilent': False, 'chipRestarts': 0, 'chipRestartedAgo': None,  # ours only (docs/features/F13-boiler-chip-restart.md)
    },
    'boiler_options': {'memberId': 255, 'maxRelModLevel': 100, 'loopMaxRelModLevel': True},
    'thermostat': {
        'chTarget': 10, 'chTemp': 41.3, 'outsideTemp': 4.2, 'outsideOtTemp': 4.2,
        'onewireTemp': None, 'onewireLastSeen': 0, 'onewireConnected': False, 'onewireWarning': False,
        'mqttOutTemp': None, 'mqttOutLastSeen': 0, 'mqttOutConnected': False,
        'diylessOutEnabled': False, 'diylessOutConnected': False, 'diylessOutTemp': None, 'diylessOutTempFeelsLike': None,
        'diylessOutLastSeen': 0,
        'weatherapiEnabled': False, 'weatherapiConnected': False, 'weatherapiTemp': None, 'weatherapiTempFeelsLike': None,
        'weatherapiLastSeen': 0,
        'openWeatherMapEnabled': False, 'openWeatherMapConnected': False, 'openWeatherMapTemp': None,
        'openWeatherMapTempFeelsLike': None, 'openWeatherMapLastSeen': 0,
    },
    'settings': {
        'chMax': 0, 'chMin': 0, 'roomSpStep': 0.5, 'roomSpMin': 5, 'roomSpMax': 30, 'intSensorOffset': 0,
        'extSensorOffset': 0, 'sensorFaultChangeThreshold': 1.5, 'sensorFaultCountIgnore': 3, 'heatOnSensorFail': False,
        'mqttAddress': '', 'mqttConnectionTimeout': 200, 'mqttHasPassword': False, 'mqttHaStatePeriod': 5,
        'mqttUseUniqueTopics': True, 'mqttPort': 1883, 'mqttUser': '', 'mqttUseTls': False, 'otSerialOut': False,
        'pidKi': 0.01, 'pidKp': 30, 'sensorFailureSp': 45, 'telemetryEn': True, 'otMqttPub': 0,
        'sensorFallback': False,  # ours only (docs/features/F01-sensor-fallback.md)
        'exhaustOther': False,  # ours only (docs/features/F02-exhaust-temperature-format.md)
        'pidFloor': 0,  # ours only (docs/features/F10-pid-floor.md)
        'burnerProt': 0, 'bpRest': 0, 'bpLimit': 0, 'boostDelta': 2.0, 'boostMinutes': 60,  # ours only (docs/features/F07-configurable-boost.md)
        'dispActBrightness': 255, 'dispDimBrightness': 150, 'dispDimTimeout': 30, 'dispOffTimeout': 60,
        'heatingAlgorithm': 0, 'hysteresisTop': 0.15, 'hysteresisBot': -0.15, 'curveOffset': 54, 'curveSlope': -1.2,
        'outsideSource': 6, 'locationLat': 0, 'locationLng': 0, 'weatherApiKey': '', 'openWeatherMapApiKey': '',
        'useFeelsLikeTemp': False,
        'mqttOutsideSensorTopic': 'diyless_thermostat_A0B1C2D3E4F5/cmnd/things/thermostat/properties/outside_temperature',
        'remoteBrokerUri': '', 'remoteTopicPrefix': '', 'remoteUser': '', 'remoteHasPassword': False,
        'sntpServer1': '', 'sntpServer2': '', 'sntpServer3': '', 'webAuthEn': False, 'webAuthHasPass': False,
    },
    'hybrid_settings': {
        'optStart': True, 'maxPreheatMin': 180, 'legionellaEn': False, 'legionellaDay': 0, 'applType': 0,
        'flowAtDesign': 55, 'emitExp': 1.25, 'trimAuth': 8, 'kpBase': 2.5, 'minBurnSec': 180, 'minOffSec': 300,
        'maxCyclesH': 6, 'dmRelease': 30, 'rampLimit': 1.5, 'condTarget': 52, 'heatLimitD': 3, 'quickSetback': True,
        'frostProt': True, 'frostTemp': 6, 'outFilterH': 2, 'bldTimeConstH': 25, 'emitterCap': 0, 'boilerFloor': 0,
        'pwmLowLoad': True, 'adaptCurve': True,
    },
    'algo': {
        'active': False, 'state': 'ff+trim | idle | ff=nan trim=0.00 tset=10.0 dm=0', 'roomTemp': 20.4,
        'roomSetpoint': 21, 'tset': 10, 'tsetFF': None, 'trim': 0, 'toutEff': None, 'toutAtt': None, 'dm': 0,
        'dutyPct': None, 'ffAbsent': False, 'heatLimited': False, 'coasting': False, 'condGuard': False,
        'openWindow': False, 'reachAssist': False, 'pwmId14Hold': False, 'capacityKw': 24, 'minModPct': 15,
        'capMap': '28:S 27:S 15:S 17:S 18:S 33:U 26:S 32:U 116:S 120:S 14:S 56:S 57:S 127:U 125:S 9:U 100:U 7:U ',
        'hpLikely': False, 'id14Honored': True, 'calibrating': False, 'dhwBoost': False, 'burnerStarts': 4210,
        'burnerHours': 1853, 'kpiStarts24h': 0, 'kpiBurnMin24h': 0, 'kpiMeanBurnSec': None, 'kpiRmsErrK': None,
        'kpiTretBelowPct': None,
    },
    'sensor': {'sensorMode': 'BuiltIn', 'bleAddr': '',
               'mqttSensorTopic': 'diyless_thermostat_A0B1C2D3E4F5/cmnd/things/thermostat/properties/temperature'},
    'schedule': {'enabled': 0, 'tz_id': 353, 'schedule': '{}'},
    'scan': {'started': False, 'polls_left': 0, 'length': 2, 'devices': []},
    'wifi': {'ssid': 'HomeNet', 'rssi': -58, 'ip': '192.0.2.23', 'host': 'diyless-thermostat-d3e4f5',
             'apSsid': 'diyless-thermostat-d3e4f5', 'setupMode': False, 'connected': True},
    'cloud': {'enabled': False, 'connected': False, 'tokenRejected': False, 'account': ''},
    'ota': 'idle:',
    # Update from a file, ours only (docs/features/F08-update-from-file.md), and what goes wrong in it.
    'update': {'slot': 3997696, 'built': '2026-12-01 12:00', 'build': '00' * 32, 'previous': None, 'trial': 0, 'passed': False, 'last': None, 'looking': False, 'rollback': True,
               'steps': [], 'found': None, 'removes_extras': False, 'busy': False, 'no_memory': False, 'too_slow': False, 'bad_flash': False, 'cuts_connection': False},
    'login': {'password': '', 'sessions': [], 'failures': 0, 'locked_until': 0, 'locked_for': 0},
    # The set-up page of the access point: networks found, then the answers to "are we connected" in turn.
    'setup': {'active': False, 'networks': [], 'progress': []},
    'reachable': True,   # False: no answer at all, like a thermostat without power
    'live_data': True,   # False: the pages load, but the WebSocket is refused
    'refuses': {},       # address -> status, for errors while saving
    # The settings that only ours has (docs/features/F11-moving-in-and-back.md, B2): cannot be read or saved; in use again after a visit to the original.
    # What /burner-protection answers while `burnerProt` is not 0, otherwise only the starts of `day`; `now` is in /system-status too.
    'burner': {
        'now': {'phase': 'ready'},
        'day': {'hours': 24, 'pauses': 5, 'paused_minutes': 96, 'heating_starts': 4, 'burn_average_minutes': 17},
        'events': [
            {'ago_s': 7200, 'held_minutes': 25, 'reason': 'last burn', 'burn_minutes': 6, 'burn_ended_by': 'boiler', 'end': 'rest over'},
            {'ago_s': 12600, 'held_minutes': 12, 'reason': 'low demand', 'asks_c': 38.2, 'starts_at_c': 39, 'end': 'enough demand'},
            {'ago_s': 80000, 'held_minutes': 8, 'reason': 'last burn', 'burn_minutes': 0, 'burn_ended_by': 'thermostat', 'end': 'stepped aside', 'case': 'boiler fault'},
        ],
    },
    'extras': {'closed': False, 'back': False},
    'not_saved': [],     # settings that could not be written: a full storage (F11, B2)
    'restored': 'OK',    # the answer to a restore; ours goes on behind the OK with what it skipped (decision 53)
    'not_taken': [],     # fields that /save-config leaves out and names, as ours does (decision 53)
    # Seconds before the answer to a data request. The pages ask for the status and for the name of the algorithm at the same time;
    # the name must be there first, or the picture depends on chance.
    'delays': {'/system-status': 0.05},
}

HYBRID_RUNNING = {
    'live': {'action': 'heating', 'flow': '46.8'},
    'status': {'flameOn': True, 'relModLevel': 38},
    'thermostat': {'chTarget': 47.5, 'chTemp': 46.8},
    'settings': {'heatingAlgorithm': 3},
    'algo': {
        'active': True, 'state': 'ff+trim | demand | ff=46.2 trim=1.30 tset=47.5 dm=-12', 'tset': 47.5, 'tsetFF': 46.2,
        'trim': 1.3, 'toutEff': 4.1, 'toutAtt': 3.6, 'dm': -12.4, 'dutyPct': 64, 'kpiStarts24h': 9, 'kpiBurnMin24h': 312,
        'kpiMeanBurnSec': 2080, 'kpiRmsErrK': 0.24, 'kpiTretBelowPct': 91.3,
    },
}

WEEK = ('{"mo":[{"t":"06:30","v":21},{"t":"09:00","v":17},{"t":"17:00","v":21.5},{"t":"22:30","v":16}],'
        '"tu":[{"t":"06:30","v":21},{"t":"22:30","v":16}],"we":[{"t":"06:30","v":21},{"t":"22:30","v":16}],'
        '"th":[],"fr":[{"t":"17:00","v":21.5}],"sa":[],"su":[{"t":"09:00","v":20}]}')

THERMOMETERS = [
    {'Address': 'A4:C1:38:12:34:56', 'Temperature': 20.7, 'Humid': 46, 'BatteryLevel': 77, 'BatteryMv': 2820, 'Rssi': -61},
    {'Address': 'A4:C1:38:AB:CD:EF', 'Temperature': 18.3, 'Humid': 52, 'BatteryLevel': 100, 'BatteryMv': 3050, 'Rssi': -84},
]

LONG_NAME = 'A very long network name 1234567'  # 32 characters, the longest a Wi-Fi name can be

SCENARIOS = {
    'normal': {},
    'heating': {
        'live': {'room': '19.6', 'action': 'heating', 'flow': '52.4'},
        'status': {'flameOn': True, 'relModLevel': 45.4, 'boilerUpper': 56},
        'thermostat': {'chTarget': 56, 'chTemp': 52.4},
    },
    'cooling available': {'live': {'cooling_available': True, 'action': 'cooling'}, 'room': {'mode': 'cool'}},
    'manual': {'room': {'mode': 'manual', 'manual_target': 48}, 'live': {'action': 'heating'},
               'status': {'flameOn': True, 'relModLevel': 22}, 'thermostat': {'chTarget': 48}},
    'off': {'room': {'mode': 'off'}, 'live': {'action': 'off'}},
    'schedule on': {'schedule': {'enabled': 1, 'schedule': WEEK}},
    'boost': {'hold': {'mode': 'boost', 'lasts_s': 42 * 60, 'before': 21.0}, 'room': {'target': 23.0}},
    'boost without the time': {  # B37: the end is not known, only how long it still lasts
        'hold': {'mode': 'boost', 'lasts_s': 42 * 60, 'before': 21.0, 'has_clock': False}, 'room': {'target': 23.0}, 'status': {'time': '--:--:--'}},
    'away': {'hold': {'mode': 'away', 'lasts_s': 0, 'before': 21.0}, 'room': {'target': 16.0}},
    'vacation': {'hold': {'mode': 'vacation', 'lasts_s': 6 * 86400, 'before': 21.0}, 'room': {'target': 10.0}},
    'sensor lost': {
        'live': {'error': 'Sensor error', 'action': 'idle'},
        'status': {'sensorState': 'FAILED', 'sensorLastSeen': 5400, 'uiError': 'Sensor error'},
    },
    'boiler lost': {
        'live': {'error': 'OT conn loss', 'action': '', 'water_action': ''},
        'status': {'otStatus': 'No connection', 'uiError': 'OT conn loss', 'otErrStats': '0.0% 0.0% 100.0% 0.0%'},
    },
    'boiler fault': {
        'live': {'error': 'Boiler error 133 (low water pressure)'},
        'status': {'otStatus': 'Fault', 'faultCode': 133, 'faultFlags': 'low water pressure', 'chWaterPressure': 0.4,
                   'uiError': 'Boiler error 133 (low water pressure)'},
    },
    'code 255 without fault': {'status': {'faultCode': 255}},
    'water heating': {'live': {'water': '52.0', 'water_action': 'heating'}, 'status': {'flameOn': True, 'relModLevel': 80}},
    'water off': {'water': {'mode': 'off'}, 'live': {'water_action': 'off'}},
    'unknown values': {
        'live': {'room': 'nan', 'flow': 'nan', 'water': 'nan'},
        'status': {'boilerUpper': 0, 'boilerMax': 0, 'relModLevel': None, 'chWaterPressure': None, 'outsideTemperature': None,
                   'memberIdBoiler': None, 'sensorState': 'Waiting...', 'sensorLastSeen': None, 'time': '--:--:--',
                   'faultCode': None, 'otErrStats': ''},
        'thermostat': {'chTarget': None, 'chTemp': None, 'outsideTemp': None, 'outsideOtTemp': None},
        'algo': {'roomTemp': None, 'tset': None, 'trim': None, 'dm': None, 'capacityKw': 0, 'capMap': ''},
        'wifi': {'ssid': '', 'rssi': 0, 'ip': '', 'host': '', 'connected': False},
    },
    'long names': {
        'live': {'error': 'Boiler error 65535 (service, lockout reset, low water pressure, gas/flame, air pressure, water overtemp)'},
        'status': {'otStatus': 'Fault', 'faultCode': 65535},
        'settings': {'heatingAlgorithm': 2, 'mqttAddress': 'homeassistant-in-the-meter-cupboard.example.internal',
                     'mqttUser': 'thermostat-living-room-ground-floor', 'mqttHasPassword': True,
                     'sntpServer1': 'time-server-in-the-meter-cupboard.example.internal'},
        'wifi': {'ssid': LONG_NAME, 'rssi': -84, 'ip': '192.0.2.123'},
        'cloud': {'enabled': True, 'connected': True, 'account': 'a.very.long.name.of.an.account@mail.example.org'},
        'sensor': {'sensorMode': 'Bluetooth', 'bleAddr': 'A4:C1:38:12:34:56'},
    },
    'outside by MQTT': {
        'settings': {'outsideSource': 2}, 'status': {'outsideTemperature': 0},
        'thermostat': {'outsideTemp': -3.4, 'outsideOtTemp': 0, 'mqttOutTemp': -3.4, 'mqttOutConnected': True},
    },
    'curve': {'settings': {'heatingAlgorithm': 1, 'chMin': 30, 'chMax': 65}, 'thermostat': {'chTarget': 49, 'chTemp': 44.1}},
    'curve without outside': {
        'settings': {'heatingAlgorithm': 1, 'outsideSource': 0},
        'thermostat': {'outsideTemp': None, 'outsideOtTemp': None}, 'status': {'outsideTemperature': None},
    },
    'curve with the source of the vendor': {  # ours only (decision 65)
        'settings': {'heatingAlgorithm': 1, 'outsideSource': 3}, 'status': {'outsideTemperature': None},
        'thermostat': {'outsideTemp': None, 'outsideOtTemp': None, 'onewireTemp': 7.1, 'onewireConnected': True, 'curveOutsideState': 'assumed', 'curveOutsideTemp': 0},
    },
    'constant': {'settings': {'heatingAlgorithm': 2}},
    # Ours only: the burner protection (docs/features/F05-burner-protection.md, "Web page").
    'burner resting': {'settings': {'burnerProt': 2, 'heatingAlgorithm': 0}, 'burner': {'now': {
        'phase': 'resting', 'since_s': 600, 'until_left_s': 3000, 'until_is': 'time limit', 'rest_left_s': 900, 'reason': 'last burn', 'burn_minutes': 6,
        'burn_ended_by': 'boiler', 'asks_c': 38.2, 'starts_at_c': 39, 'room_limit_c': 21.7}}},
    'burner ready': {'settings': {'burnerProt': 1}},
    'burner stepped aside': {'settings': {'burnerProt': 3}, 'burner': {'now': {'phase': 'stepped aside', 'since_s': 600, 'stepped_aside_because': 'boiler fault'}}},
    'burner too fast': {'settings': {'burnerProt': 2}, 'burner': {'now': {'phase': 'stepped aside', 'since_s': 3600, 'stepped_aside_because': 'room cools too fast', 'aside_left_s': 82800}}},
    'burner off after crashes': {'settings': {'burnerProt': 2}, 'status': {'reducedStart': True, 'reducedMin': 42}},
    'floor patch': {'settings': {'heatingAlgorithm': 0, 'chMin': 37, 'chMax': 56, 'pidFloor': None}},  # ours only: the floor was never stored (F11, A5)
    'weather service': {
        'settings': {'heatingAlgorithm': 1, 'outsideSource': 4, 'weatherApiKey': 'example-key', 'locationLat': 52.3702,
                     'locationLng': 4.8952, 'useFeelsLikeTemp': True},
        'thermostat': {'weatherapiEnabled': True, 'weatherapiConnected': True, 'weatherapiTemp': 5.1, 'outsideTemp': 5.1},
    },
    'hybrid': HYBRID_RUNNING,
    'hybrid without outside': {
        'settings': {'heatingAlgorithm': 3},
        'algo': {'active': True, 'ffAbsent': True, 'tset': 38, 'state': 'fb-pi | demand | ff=nan trim=0.00 tset=38.0 dm=-4', 'dm': -4,
                 'kpiMeanBurnSec': 420, 'kpiRmsErrK': 0.4, 'kpiTretBelowPct': 80},
    },
    'hybrid heat pump': {'settings': {'heatingAlgorithm': 3}, 'algo': dict(HYBRID_RUNNING['algo'], hpLikely=True)},
    'hybrid calibrating': {
        'settings': {'heatingAlgorithm': 3},
        'algo': dict(HYBRID_RUNNING['algo'], calibrating=True, condGuard=True, dhwBoost=True),
        'hybrid_settings': {'legionellaEn': True, 'legionellaDay': 3},
    },
    'hybrid manual override': {
        'room': {'mode': 'manual'}, 'settings': {'heatingAlgorithm': 3}, 'algo': {'active': False, 'id14Honored': False},
    },
    'bluetooth sensor': {
        'sensor': {'sensorMode': 'Bluetooth', 'bleAddr': 'A4:C1:38:12:34:56'},
        'status': {'sensorType': 'Bluetooth', 'sensorLastSeen': 47, 'bleSensorRssi': -61, 'bleSensorBatt': '2820mV; 77%',
                   'bleSensorLoss': '3.1% (2 / 64)', 'SensorInt': 23.38},  # SensorInt: ours only (docs/features/F04-report-built-in-sensor.md)
        'scan': {'devices': THERMOMETERS},
    },
    # Ours only (F01): the chosen sensor is silent and the built-in one stands in. Without a fallback `roomFallbackMin` is missing.
    'bluetooth sensor lost': {
        'sensor': {'sensorMode': 'Bluetooth', 'bleAddr': 'A4:C1:38:12:34:56'}, 'settings': {'sensorFallback': True},
        'status': {'sensorType': 'Bluetooth', 'sensorState': 'WARNING', 'sensorLastSeen': 1740, 'roomFallbackMin': 14},
    },
    'bluetooth none found': {'sensor': {'sensorMode': 'Bluetooth'}},
    'external sensor': {'sensor': {'sensorMode': 'External'}, 'status': {'sensorType': 'External', 'sensorState': 'WARNING'}},
    'mqtt sensor': {'sensor': {'sensorMode': 'MQTT'}, 'status': {'sensorType': 'MQTT', 'sensorLastSeen': 88},
                    'settings': {'heatOnSensorFail': True, 'mqttAddress': '192.0.2.10', 'mqttUser': 'home', 'mqttHasPassword': True}},
    'login on': {'settings': {'webAuthEn': True, 'webAuthHasPass': True}, 'login': {'password': 'secret'}},
    'login on, signed in': {'settings': {'webAuthEn': True, 'webAuthHasPass': True}},
    'low memory': {'status': {'memFreeTotal': 41, 'memFreeSmallest': 12, 'memFrag': '71%'}},
    'updating': {'ota': 'run:42:abc'},
    'update failed': {'ota': 'fail:0:abc'},
    'on trial': {'update': {'trial': 540, 'previous': {'version': '2.9.0', 'built': '2026-11-01 12:00', 'build': '33' * 32, 'vendor': False}}},
    'returned': {'update': {'last': {'from': '3.0.0', 'to': '3.1.0', 'build': '11' * 32, 'result': 'returned', 'reason': 'wifi', 'seen': False}}},
    'first start': {
        'setup': {'active': True,
                  'networks': [{'ssid': 'HomeNet', 'rssi': -48, 'auth': 3}, {'ssid': LONG_NAME, 'rssi': -71, 'auth': 3}],
                  'progress': [{'state': 'connecting'}, {'state': 'connected', 'ip': '192.0.2.23'}]},
    },
    # Ours only: joined, but the storage took no try.
    'first start, not saved': {
        'setup': {'active': True, 'networks': [], 'progress': [{'state': 'connecting'}, {'state': 'connected', 'ip': '192.0.2.23', 'notSaved': ['wifi']}]},
    },
    'first start, wrong password': {
        'setup': {'active': True, 'networks': [], 'progress': [{'state': 'failed', 'reason': 'Incorrect password'}]},
    },
    'first start, odd name': {
        'setup': {'active': True, 'networks': [{'ssid': '<b id=odd>Neighbour</b>', 'rssi': -70, 'auth': 3}], 'progress': []},
    },
    'no live data': {'live_data': False},
    'cannot load': {'refuses': {'/config-state': 500}},
}
