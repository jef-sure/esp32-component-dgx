#!/usr/bin/env python3
"""Every example gives the task that draws 8 KB of stack, in its own sdkconfig.defaults.

The deepest calls of DGX change from version to version, and a program built
on an example keeps the example's stack: so the stack is set in every example,
not only where it has run out. Arduino draws in its own task, whose stack is
CONFIG_ARDUINO_LOOP_STACK_SIZE. On the computer (the linux target) a word of a
stack is 8 bytes and the window needs 48 KB of it, so an example that is built
there as well keeps 16384 in sdkconfig.defaults.linux, read after
sdkconfig.defaults. Any other sdkconfig.defaults.* that sets the stack sets no
less than 8 KB.
"""
import os
import re
import sys

LEAST = 8192
LEAST_LINUX = 16384


def settings(path):
    found = {}
    with open(path) as f:
        for line in f:
            m = re.match(r"(CONFIG_[A-Z0-9_]+)=(.*)$", line.strip())
            if m:
                found[m.group(1)] = m.group(2)
    return found


def main(examples):
    failed = []
    names = sorted(d for d in os.listdir(examples) if os.path.isdir(os.path.join(examples, d, "main")))
    for name in names:
        here = os.path.join(examples, name)
        files = sorted(f for f in os.listdir(here) if f.startswith("sdkconfig.defaults"))
        own = settings(os.path.join(here, "sdkconfig.defaults")) if "sdkconfig.defaults" in files else {}
        arduino = own.get("CONFIG_AUTOSTART_ARDUINO") == "y"
        key = "CONFIG_ARDUINO_LOOP_STACK_SIZE" if arduino else "CONFIG_ESP_MAIN_TASK_STACK_SIZE"
        if key not in own:
            failed.append(f"{name}: sdkconfig.defaults does not set {key}={LEAST}")
        for f in files:
            value = settings(os.path.join(here, f)).get(key)
            least = LEAST_LINUX if f == "sdkconfig.defaults.linux" else LEAST
            if value is not None and int(value) < least:
                failed.append(f"{name}: {f} sets {key}={value}, less than {least}")
        if any(f.startswith("sdkconfig.defaults.host_") for f in files):
            linux = "sdkconfig.defaults.linux"
            if linux not in files or settings(os.path.join(here, linux)).get(key) is None:
                failed.append(f"{name}: built on the computer as well, and {linux} does not set {key}={LEAST_LINUX}")
    for line in failed:
        print(line)
    print(f"{os.path.basename(__file__)}: {'FAILED' if failed else 'ok'} ({len(names)} examples)")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", "examples")))
