#!/usr/bin/env python3
"""Fake playerctl backed by a JSON file (FAKE_PLAYERCTL_STATE)."""

import fcntl
import json
import os
import sys

FIELDS = {
    "{{status}}": "status",
    "{{title}}": "title",
    "{{artist}}": "artist",
    "{{album}}": "album",
    "{{mpris:length}}": "length",
    "{{mpris:artUrl}}": "artUrl",
    "{{position}}": "position",
}


def load_state(path):
    fh = open(path, "r+", encoding="utf-8")
    fcntl.flock(fh, fcntl.LOCK_EX)
    data = json.load(fh)
    return fh, data


def save_state(fh, data):
    fh.seek(0)
    json.dump(data, fh, ensure_ascii=False)
    fh.truncate()


def find_player(data, name):
    for p in data["players"]:
        if p["name"] == name:
            return p
    return None


def main():
    path = os.environ["FAKE_PLAYERCTL_STATE"]
    args = sys.argv[1:]

    if args == ["-l"]:
        with open(path, encoding="utf-8") as fh:
            fcntl.flock(fh, fcntl.LOCK_SH)
            data = json.load(fh)
        for p in data["players"]:
            print(p["name"])
        return 0

    if len(args) >= 3 and args[0] == "-p":
        name = args[1]
        command = args[2]

        if command == "metadata":
            fmt = args[args.index("--format") + 1] if "--format" in args else ""
            fh, data = load_state(path)
            p = find_player(data, name)
            fh.close()
            if p is None or p.get("silent"):
                return 1
            out = fmt
            for token, key in FIELDS.items():
                out = out.replace(token, str(p.get(key, "")))
            print(out)
            return 0

        if command in ("play-pause", "next", "previous"):
            fh, data = load_state(path)
            p = find_player(data, name)
            if p is None or p.get("silent"):
                fh.close()
                return 1
            data.setdefault("commands", []).append({"player": name, "action": command})
            if command == "play-pause":
                p["status"] = "Paused" if p.get("status") == "Playing" else "Playing"
            elif "queue" in p and p["queue"]:
                idx = p.get("index", 0) + (1 if command == "next" else -1)
                p["index"] = idx % len(p["queue"])
                p["title"] = p["queue"][p["index"]]
                p["position"] = 0
            save_state(fh, data)
            fh.close()
            return 0

    return 2


if __name__ == "__main__":
    sys.exit(main())
