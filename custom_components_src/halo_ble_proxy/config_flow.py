"""Config flow for the HALO BLE proxy integration."""
from __future__ import annotations

import voluptuous as vol

from homeassistant.config_entries import ConfigFlow, ConfigFlowResult
from homeassistant.helpers import config_validation as cv


class HaloBleProxyConfigFlow(ConfigFlow, domain="halo_ble_proxy"):
    """Manual flow: one entry per HALO unit forwarding BLE over MQTT."""

    VERSION = 1

    async def async_step_user(self, user_input=None) -> ConfigFlowResult:
        if user_input is not None:
            device_id = user_input["device_id"]
            await self.async_set_unique_id(device_id)
            self._abort_if_unique_id_configured()
            return self.async_create_entry(title=f"HALO {device_id}", data=user_input)
        return self.async_show_form(
            step_id="user",
            data_schema=vol.Schema(
                {vol.Required("device_id", default="halo_ab2058"): cv.string}
            ),
        )