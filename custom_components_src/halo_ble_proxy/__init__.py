"""HALO BLE proxy.

HALO (LVGL firmware) scans nearby Bluetooth and forwards every advertisement
over MQTT (halo/<id>/ble), and GATT-polls the characteristics of its proxy
targets (halo/<id>/ble/<mac>). This integration injects those advertisements
into HA's Bluetooth manager as their own scanner source - so parsers,
device trackers and presence work on HALO's radio - and turns the forwarded
characteristics into sensors (see sensor.py).
"""
from __future__ import annotations

import json
import logging

from bluetooth_data_tools import monotonic_time_coarse
from habluetooth import BaseHaScanner

from homeassistant.components import mqtt
from homeassistant.components.bluetooth import (
    BluetoothScanningMode,
    async_register_scanner,
)
from homeassistant.config_entries import ConfigEntry
from homeassistant.const import Platform
from homeassistant.core import HomeAssistant, callback

DOMAIN = "halo_ble_proxy"
PLATFORMS = [Platform.SENSOR]

_LOGGER = logging.getLogger(__name__)


class HaloScanner(BaseHaScanner):
    """Scanner source fed from HALO's MQTT advertisement snapshots."""

    def __init__(self, hass: HomeAssistant, source: str) -> None:
        super().__init__(
            source=source,
            adapter=source,
            connectable=True,
            requested_mode=BluetoothScanningMode.ACTIVE,
            current_mode=BluetoothScanningMode.ACTIVE,
        )
        self._hass = hass

    @callback
    def report(self, mac: str, rssi: int, raw: bytes) -> None:
        # HA's Bluetooth stack keys devices by uppercase MAC (BlueZ / ESPHome
        # proxies use that form). HALO's scan table reports lowercase, which
        # created a second address for the same device and duplicate
        # discovery flows for already-configured integrations (victron_ble).
        self._async_on_raw_advertisement(mac.upper(), rssi, raw, {}, monotonic_time_coarse())

    # BaseHaScanner leaves these to subclasses; _previous_service_info is
    # maintained by _async_on_raw_advertisement.
    @property
    def discovered_addresses(self):
        return list(self._previous_service_info.keys())

    @property
    def discovered_devices(self):
        return [i.device for i in self._previous_service_info.values()]

    @property
    def discovered_devices_and_advertisement_data(self):
        return {
            addr: (info.device, info.advertisement)
            for addr, info in self._previous_service_info.items()
        }

    def get_discovered_device_advertisement_data(self, address):
        info = self._previous_service_info.get(address)
        return (info.device, info.advertisement) if info else None


async def async_setup_entry(hass: HomeAssistant, entry: ConfigEntry) -> bool:
    """Set up a HALO BLE proxy entry."""
    device_id = entry.data["device_id"]
    # Scanner source = the entry title (set to a friendly name like
    # "Halo_BLE_Bedroom"), so HA's Bluetooth page shows a readable name.
    source = (entry.title or "").strip().replace(" ", "_") or f"halo_ble_{device_id}"
    scanner = HaloScanner(hass, source)
    scanner.async_setup()

    unreg = async_register_scanner(
        hass,
        scanner,
        source_domain=DOMAIN,
        source_model="Halo-v1",
        source_config_entry_id=entry.entry_id,
    )
    hass.data.setdefault(DOMAIN, {})[entry.entry_id] = {}

    @callback
    def on_adv(msg) -> None:
        try:
            payload = json.loads(msg.payload)
            devs = payload.get("devs", [])
            _LOGGER.info("halo adv snapshot: %d devices", len(devs))
            for dev in devs:
                raw = bytes.fromhex(dev.get("raw", ""))
                if raw:
                    scanner.report(dev["m"], int(dev.get("r", 0)), raw)
        except (ValueError, KeyError, TypeError) as err:
            _LOGGER.debug("bad HALO adv snapshot: %s", err)

    @callback
    def on_chars(msg) -> None:
        try:
            payload = json.loads(msg.payload)
        except ValueError:
            return
        slug = payload.get("slug") or payload.get("m", "").lower().replace(":", "")
        store = hass.data[DOMAIN][entry.entry_id].setdefault(slug, {})
        store["ts"] = monotonic_time_coarse()
        store["m"] = payload.get("m", "")
        for key, hexval in payload.get("chars", {}).items():
            store[key] = hexval
        _LOGGER.info("halo chars: %s %s", slug, sorted(payload.get("chars", {})))

    unsub_adv = await mqtt.async_subscribe(hass, f"halo/{device_id}/ble", on_adv, qos=0)
    unsub_chars = await mqtt.async_subscribe(hass, f"halo/{device_id}/ble/+", on_chars, qos=0)
    _LOGGER.info("halo_ble_proxy subscribed halo/%s/ble and halo/%s/ble/+", device_id, device_id)

    await hass.config_entries.async_forward_entry_setups(entry, PLATFORMS)

    # async_on_unload treats a non-None return as a coroutine to await;
    # these unsubscribe callables return True, so wrap them to return None.
    def _unload(fn):
        def _cb():
            fn()
            return None
        return _cb

    entry.async_on_unload(_unload(unreg))
    entry.async_on_unload(_unload(unsub_adv))
    entry.async_on_unload(_unload(unsub_chars))
    return True


async def async_unload_entry(hass: HomeAssistant, entry: ConfigEntry) -> bool:
    """Unload a HALO BLE proxy entry."""
    hass.data.get(DOMAIN, {}).pop(entry.entry_id, None)
    return await hass.config_entries.async_unload_platforms(entry, PLATFORMS)