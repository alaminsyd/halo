"""Sensors for characteristics HALO GATT-polls and forwards over MQTT."""
from __future__ import annotations

import asyncio
import logging
import struct

from bluetooth_data_tools import monotonic_time_coarse

from homeassistant.components.sensor import (
    SensorDeviceClass,
    SensorEntity,
    SensorStateClass,
)
from homeassistant.config_entries import ConfigEntry
from homeassistant.core import HomeAssistant
from homeassistant.helpers.entity import DeviceInfo

DOMAIN = "halo_ble_proxy"

_LOGGER = logging.getLogger(__name__)

CHAR_LABELS = {
    "ff01": ("Inkbird temperature", SensorDeviceClass.TEMPERATURE, "\u00b0F"),
    "2a19": ("Battery", SensorDeviceClass.BATTERY, "%"),
}


def decode(key: str, hexval: str):
    """Decode a forwarded characteristic. ff01 = LE signed degF hundredths."""
    try:
        raw = bytes.fromhex(hexval)
    except ValueError:
        return None
    if key == "ff01" and len(raw) >= 2:
        return struct.unpack("<h", raw[:2])[0] / 100.0
    if key == "2a19" and len(raw) >= 1:
        return raw[0]
    return None


class HaloCharSensor(SensorEntity):
    """One GATT-poll characteristic forwarded by HALO."""

    _attr_has_entity_name = True

    def __init__(self, store: dict, device_id: str, slug: str, mac: str, key: str) -> None:
        self._store = store
        self._slug = slug
        self._key = key
        self._mac = mac
        label, device_class, unit = CHAR_LABELS.get(key, (key, None, None))
        self._attr_name = f"HALO {':'.join(mac.split(':')[-2:])} {label}"
        self._attr_unique_id = f"halo_ble_{device_id}_{slug}_{key}"
        self._attr_device_class = device_class
        self._attr_state_class = (
            SensorStateClass.MEASUREMENT if device_class is not None else None
        )
        self._attr_native_unit_of_measurement = unit
        self._attr_device_info = DeviceInfo(
            identifiers={(DOMAIN, device_id)},
            name=f"HALO BLE proxy {device_id}",
            manufacturer="LilyGO",
            model="Halo-v1",
            configuration_url=f"http://{device_id.replace('_', '-')}.local/",
        )

    @property
    def native_value(self):
        return decode(self._key, self._store.get(self._key, ""))

    @property
    def available(self) -> bool:
        # HALO re-polls every ~20 s; go unavailable after 3 missed cycles.
        return monotonic_time_coarse() - self._store.get("ts", 0.0) < 120.0


async def async_setup_entry(hass: HomeAssistant, entry: ConfigEntry, async_add_entities) -> bool:
    """Set up HALO characteristic sensors from the forwarded store."""
    store_root = hass.data.setdefault(DOMAIN, {})
    device_id = entry.data["device_id"]

    async def watch() -> None:
        known: set[str] = set()
        while True:
            await asyncio.sleep(5)
            try:
                new = []
                for slug, store in store_root.get(entry.entry_id, {}).items():
                    if not isinstance(store, dict):
                        continue
                    mac = store.get("m", slug)
                    for key in store:
                        if key == "ts" or key not in CHAR_LABELS:
                            continue
                        uid = f"{slug}_{key}"
                        if uid in known:
                            continue
                        known.add(uid)
                        new.append(HaloCharSensor(store, device_id, slug, mac, key))
                if new:
                    _LOGGER.info("halo_ble_proxy adding %d sensor(s)", len(new))
                    async_add_entities(new)
            except Exception:  # noqa: BLE001 - never let the watcher die silently
                _LOGGER.exception("HALO BLE proxy watcher failed")

    task = hass.async_create_background_task(watch(), f"{DOMAIN}_watch")
    entry.async_on_unload(task.cancel)
    return True