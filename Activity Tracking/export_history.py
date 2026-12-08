"""Export completed local calendar days from a bridged Discord channel in a SQLite archive."""
import argparse
from collections import Counter
from datetime import date, datetime, timedelta, timezone
import json
from pathlib import Path
import re
import sqlite3
import unicodedata

import regex

WORDS = regex.compile(r"[\p{L}\p{N}][\p{L}\p{M}\p{N}]*(?:['’-][\p{L}\p{N}][\p{L}\p{M}\p{N}]*)*")
TAGS = re.compile(r"\[/?(?:b|i|u|s|url|color|size)(?:=[^\]]*)?\]", re.I)


def export(database, destination, channel, bridges):
    end = date.today()
    start = end - timedelta(days=90)
    bounds = [datetime.combine(day, datetime.min.time()).astimezone(timezone.utc).isoformat() for day in (start, end)]
    db = sqlite3.connect(database.resolve().as_uri() + "?mode=ro", uri=True)
    totals = {}
    skipped = Counter()
    with db:
        for sent, author, username, body, raw in db.execute(
            "SELECT sent,author,username,content,raw FROM chat_messages WHERE channel=? AND deleted=0 AND sent>=? AND sent<? ORDER BY sent,id",
            (channel, *bounds),
        ):
            msg = json.loads(raw)
            if author in bridges:
                plate = re.match(r"^\*\*TG-(.+?)\*\*:\s*", body, re.I)
                if not plate:
                    plate = re.match(r"^\*\*(.+?) \(Telegram\)\*\*:\s*", body, re.I)
                if not plate:
                    skipped["unattributed bridge messages"] += 1
                    continue
                platform, name, body = "Telegram", plate[1], body[plate.end():]
            elif msg.get("author", {}).get("bot") or msg.get("webhook_id") or msg.get("type", 0) not in (0, 19):
                skipped["bot, webhook or system messages"] += 1
                continue
            else:
                platform = "Discord"
                name = (msg.get("member") or {}).get("nick") or msg["author"].get("global_name") or username
            name = name.strip()
            if not name or re.match(r"^\s*!(?:lb|lbvc|lbtxt|lbconn|lbtime|leaderboard|activity|stats)(?:\s|$)", body, re.I):
                skipped["commands or missing sender"] += 1
                continue
            day = datetime.fromisoformat(sent).astimezone().date().isoformat()
            key = day, platform, unicodedata.normalize("NFC", name).casefold()
            row = totals.setdefault(key, dict(day=day, platform=platform, messages=0, words=0))
            row["name"] = name
            row["messages"] += 1
            row["words"] += len(WORDS.findall(TAGS.sub("", body)))
    db.close()
    if not totals:
        raise SystemExit("No matching history.")
    packet = dict(format="xa-activity-text-v1", sourceChannel=channel, start=str(start), end=str(end - timedelta(days=1)), rows=list(totals.values()))
    destination.write_text(json.dumps(packet, ensure_ascii=False, indent=1), encoding="utf-8")
    print(start, packet["end"], len(totals), "daily rows", len({k[1:] for k in totals}), "sender names", sum(r["messages"] for r in totals.values()), "messages", dict(skipped))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--channel", required=True, help="Discord channel ID to export")
    parser.add_argument("--bridge", action="append", default=[], help="Relay account ID (repeat for each relay)")
    args = parser.parse_args()
    export(args.database, args.destination, args.channel, set(args.bridge))
