#!/usr/bin/env python3
"""
Broadcasts a BTHome v2 button press advertisement via the BlueZ D-Bus API.
The Shelly BT proxy will forward it to HA's BTHome integration.

Requirements:
    sudo apt install python3-gi python3-dbus   (Ubuntu/Debian)
    sudo pacman -S python-gobject python-dbus   (Arch)

Usage:
    sudo python3 test_broadcast.py          # broadcast for 30s
    sudo python3 test_broadcast.py 60       # broadcast for 60s
    sudo python3 test_broadcast.py 120      # broadcast for 2 minutes
"""
import sys
import threading
import dbus
import dbus.mainloop.glib
import dbus.service
from gi.repository import GLib

BLUEZ_SERVICE    = 'org.bluez'
DBUS_OM_IFACE    = 'org.freedesktop.DBus.ObjectManager'
DBUS_PROP_IFACE  = 'org.freedesktop.DBus.Properties'
LE_ADV_IFACE     = 'org.bluez.LEAdvertisement1'
LE_ADV_MGR_IFACE = 'org.bluez.LEAdvertisingManager1'

# BTHome 16-bit UUID 0xFCD2 expressed as full 128-bit Bluetooth Base UUID.
# BlueZ D-Bus API requires this format.
BTHOME_UUID = '0000fcd2-0000-1000-8000-00805f9b34fb'

# BTHome v2 service data payload (the 2-byte UUID is prepended by BlueZ automatically):
#
#  0x44        Device info: version=2 (bits5-7=010), event-triggered (bit2=1), no encryption
#  0x00, 0x01  Object 0x00 (packet counter) = 1
#  0x01, 0x64  Object 0x01 (battery)        = 100%
#  0x3A, 0x01  Object 0x3A (button)         = 0x01 press
#              (0x02=double press, 0x04=long press)
#
# Objects must be in ascending order by ID: 0x00 < 0x01 < 0x3A  ✓
PAYLOAD = [0x44, 0x00, 0x01, 0x01, 0x64, 0x3A, 0x01]

ADV_PATH = '/org/bluez/bthome_test_adv0'


class BTHomeAdv(dbus.service.Object):
    def __init__(self, bus):
        super().__init__(bus, ADV_PATH)

    @dbus.service.method(DBUS_PROP_IFACE, in_signature='ss', out_signature='v')
    def Get(self, interface, prop):
        return self.GetAll(interface)[prop]

    @dbus.service.method(DBUS_PROP_IFACE, in_signature='s', out_signature='a{sv}')
    def GetAll(self, interface):
        if interface != LE_ADV_IFACE:
            raise dbus.exceptions.DBusException(
                'org.freedesktop.DBus.Error.InvalidArgs')
        return {
            'Type':         dbus.String('broadcast'),
            'LocalName':    dbus.String('SBBT-'),
            'ServiceUUIDs': dbus.Array([BTHOME_UUID], signature='s'),
            'ServiceData':  dbus.Dictionary(
                {BTHOME_UUID: dbus.Array(PAYLOAD, signature='y')},
                signature='sv'),
        }

    @dbus.service.method(LE_ADV_IFACE)
    def Release(self):
        pass


def find_adapter(bus):
    """Return the D-Bus path of the first LE-advertising-capable adapter."""
    om = dbus.Interface(bus.get_object(BLUEZ_SERVICE, '/'), DBUS_OM_IFACE)
    for path, ifaces in om.GetManagedObjects().items():
        if LE_ADV_MGR_IFACE in ifaces:
            return path
    return None


def main():
    duration = int(sys.argv[1]) if len(sys.argv) > 1 else 30

    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    bus = dbus.SystemBus()

    adapter = find_adapter(bus)
    if not adapter:
        print('ERROR: No Bluetooth LE adapter found. Is bluetoothd running?')
        sys.exit(1)

    print(f'Adapter : {adapter}')

    adv = BTHomeAdv(bus)
    adv_mgr = dbus.Interface(
        bus.get_object(BLUEZ_SERVICE, adapter), LE_ADV_MGR_IFACE)

    loop = GLib.MainLoop()

    def on_registered():
        print(f'Broadcasting BTHome button press (name: SBBT-, UUID: FCD2)')
        print(f'Duration: {duration}s\n')
        print('Check in nRF Connect: filter by name "SBBT-" — should appear now.')
        print()
        print('Check in HA:')
        print('  • Bell icon (top right) → "New device discovered: BTHome" → Add')
        print('  • Settings → Integrations → BTHome → new device listed')
        print('  • Developer Tools → Events → listen: bthome_event')

    def on_error(err):
        print(f'ERROR: {err}')
        print()
        print('If error is "NotPermitted": BlueZ adapter may not support broadcast mode.')
        print('Try running without sudo but with your user in the bluetooth group:')
        print('  sudo usermod -aG bluetooth $USER && newgrp bluetooth')
        loop.quit()

    def stop():
        import time
        for i in range(duration, 0, -1):
            print(f'\r  {i:3d}s remaining...', end='', flush=True)
            time.sleep(1)
        print('\nStopping...')
        try:
            adv_mgr.UnregisterAdvertisement(ADV_PATH)
        except Exception:
            pass
        loop.quit()

    adv_mgr.RegisterAdvertisement(
        ADV_PATH, {},
        reply_handler=on_registered,
        error_handler=on_error)

    threading.Thread(target=stop, daemon=True).start()

    try:
        loop.run()
    except KeyboardInterrupt:
        print('\nInterrupted.')
        try:
            adv_mgr.UnregisterAdvertisement(ADV_PATH)
        except Exception:
            pass

    print('Done.')


if __name__ == '__main__':
    main()
