#!/usr/bin/env python3
#
# Copyright (c) 2026, the Ladybird developers.
#
# SPDX-License-Identifier: BSD-2-Clause
#
# Writes the logs of Certificate Transparency that Chrome trusts to src/main/res/raw/ct_logs.cnf, in OpenSSL's format.
# The app stops to require Certificate Transparency when the list is 70 days old, so release.sh runs this.

import json
import pathlib
import sys
import urllib.request
from datetime import datetime

URL = "https://www.gstatic.com/ct/log_list/v3/log_list.json"
# Chrome's list is made anew every day.
MAXIMUM_AGE_DAYS = 14


def seconds(timestamp):
    return int(datetime.fromisoformat(timestamp.replace("Z", "+00:00")).timestamp())


def main():
    with urllib.request.urlopen(URL, timeout=30) as response:
        log_list = json.load(response)

    logs = []
    for log_operator in log_list["operators"]:
        name = "".join(character for character in log_operator["name"] if character.isalnum() or character == " ")
        for log in log_operator.get("logs", []) + log_operator.get("tiled_logs", []):
            state = next(iter(log.get("state", {"pending": {}})))
            if state in ("usable", "qualified", "readonly"):
                retired_at = 0
            elif state == "retired":
                retired_at = seconds(log["state"][state]["timestamp"]) * 1000
            else:
                continue
            logs.append((f"{name}|{retired_at}", log["key"]))
    if len(logs) < 20:
        sys.exit("The list has too few logs")
    if datetime.now().timestamp() - seconds(log_list["log_list_timestamp"]) > MAXIMUM_AGE_DAYS * 24 * 60 * 60:
        sys.exit(f"The list is older than {MAXIMUM_AGE_DAYS} days")

    lines = [f"# timestamp {seconds(log_list['log_list_timestamp'])}", f"# Made by update-ct-logs.py from {URL}", ""]
    lines.append("enabled_logs = " + ",".join(f"log{i}" for i in range(len(logs))))
    for i, (description, key) in enumerate(logs):
        lines += ["", f"[log{i}]", f'description = "{description}"', f"key = {key}"]
    path = pathlib.Path(__file__).parent / "src/main/res/raw/ct_logs.cnf"
    path.write_text("\n".join(lines) + "\n")
    print(f"{path}: {len(logs)} logs")


if __name__ == "__main__":
    main()
