#!/usr/bin/env python3
"""Prints 1 if every attached game controller is one macOS's own controller framework handles (Xbox, PlayStation,
Switch Pro: rumble works), 0 if there is a generic HID gamepad or wheel that only Unreal's plain-HID reader can see."""
import plistlib, subprocess, sys
KNOWN = {1356, 1118, 1406}   # Sony, Microsoft, Nintendo
try:
    devs = plistlib.loads(subprocess.run(['ioreg', '-r', '-c', 'IOHIDDevice', '-a'], capture_output=True, timeout=8).stdout or b'<plist><array/></plist>')
except Exception:
    devs = []
generic = [d for d in devs if d.get('PrimaryUsagePage') == 1 and d.get('PrimaryUsage') in (4, 5) and d.get('VendorID') not in KNOWN]
print(0 if generic else 1)
