#!/usr/bin/env python3
"""A broker for a unit in the emulator that sends it commands as Home Assistant does, one every 15 s, until it is ended. Usage:
  python3 -I tests/network/emulated/commands_broker.py PORT
Start the unit with OT3_BROKER_PORT=PORT and 10.0.2.100 as the stored address of its broker (firmware/emulate.sh). Prints every login and every command."""
import itertools
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from broker import Broker  # noqa: E402

COMMANDS = ('targetTemperature', '21.2'), ('targetTemperature', '21.0'), ('DHWSetpoint', '49'), ('targetTemperature', '21.3')
AFTER_LOGIN_S, BETWEEN_S = 20, 15


def topic_of(messages, name):
    """From the unit's own announcements: they give the topics with "~" for the part that is the same in all of them."""
    for message in messages:
        if message.topic.startswith('homeassistant/') and message.payload:
            entity = json.loads(message.payload)
            for value in entity.values():
                if isinstance(value, str) and value.endswith(f'/{name}'):
                    return value.replace('~', entity.get('~', ''))
    return None


def main(port):
    broker = Broker(port)
    broker.open()
    logins, at = 0, 0
    for name, value in itertools.cycle(COMMANDS):
        while not broker.logins or time.monotonic() < at or len(broker.logins) != logins:
            if len(broker.logins) != logins:
                logins, at = len(broker.logins), time.monotonic() + AFTER_LOGIN_S
                print(f'login {logins}', flush=True)
            time.sleep(1)
        topic, at = topic_of(list(broker.messages), name), time.monotonic() + BETWEEN_S
        if topic:
            broker.publish(topic, value)
        print(f'sent {name} {value}' if topic else f'no topic for {name}', flush=True)


if __name__ == '__main__':
    if len(sys.argv) != 2 or not sys.argv[1].isdigit():
        sys.exit(__doc__)
    main(int(sys.argv[1]))
