"""Starts Home Assistant with only the parts that the test needs. By itself it always loads some more (analytics, marketplace, map tiles, brands),
and those search the network (zeroconf) or ask servers on the internet. In the box they could not reach anything; here they do not even start."""
import sys

from homeassistant import bootstrap
from homeassistant.__main__ import main

PLATFORMS = {'binary_sensor', 'button', 'climate', 'number', 'select', 'sensor', 'switch', 'text'}
bootstrap.DEFAULT_INTEGRATIONS = {'automation', 'frontend', 'logger', 'onboarding', 'person', 'script', 'system_log', 'zone'} | PLATFORMS
bootstrap.DEFAULT_INTEGRATIONS_RECOVERY_MODE = {'frontend'}  # instead of the cloud and others
sys.exit(main())
