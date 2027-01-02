#!/usr/bin/env python3
"""
TAMANKI Deck Importer — converts real Anki `.apkg` (ZIP+SQLite) or TSV/CSV files
into compact `TAD1` binary deck banks for Tamagotchi Paradise (`c->anki_bank_va`).
"""
from __future__ import annotations

import argparse
import csv
import html
import io
import re
import sqlite3
import struct
import tempfile
import zipfile
from pathlib import Path

TAD1_MAGIC = 0x31444154
TAG_RE = re.compile(r"<[^>]+>")
WS_RE = re.compile(r"\s+")


def strip_anki_html(s: str) -> str:
    s = s.replace("<br>", " ").replace("<br/>", " ").replace("<br />", " ")
    s = TAG_RE.sub("", s)
    s = html.unescape(s)
    s = WS_RE.sub(" ", s).strip()
    return s.encode("ascii", "replace").decode("ascii")


def load_tsv_or_csv(path: Path) -> list[tuple[str, str, str]]:
    """Returns list of (deck_name, front, back)."""
    delim = "\t" if path.suffix.lower() in (".tsv", ".txt") else ","
    deck = path.stem[:11].upper()
    cards = []
    with path.open("r", encoding="utf-8", errors="replace") as f:
        for row in csv.reader(f, delimiter=delim):
            if len(row) >= 2 and row[0].strip():
                cards.append((deck, strip_anki_html(row[0]), strip_anki_html(row[1])))
    return cards


def load_apkg(path: Path) -> list[tuple[str, str, str]]:
    """Reads real Anki `.apkg` (collection.anki2 / collection.anki21)."""
    import json
    cards = []
    with zipfile.ZipFile(path, "r") as zf:
        db_name = "collection.anki21" if "collection.anki21" in zf.namelist() else "collection.anki2"
        with tempfile.NamedTemporaryFile(suffix=".sqlite") as tf:
            tf.write(zf.read(db_name))
            tf.flush()
            con = sqlite3.connect(tf.name)
            col_row = con.execute("SELECT decks FROM col").fetchone()
            decks_map = {str(k): v.get("name", "DECK")[:11].upper() for k, v in json.loads(col_row[0]).items()}
            for flds, did in con.execute("SELECT n.flds, c.did FROM notes n JOIN cards c ON c.nid = n.id ORDER BY c.did, c.id"):
                parts = flds.split("\x1f")
                if len(parts) >= 2:
                    dname = decks_map.get(str(did), "DECK")
                    cards.append((dname, strip_anki_html(parts[0]), strip_anki_html(parts[1])))
            con.close()
    return cards


def pack_tad1(cards: list[tuple[str, str, str]], max_cards: int = 128) -> bytes:
    """Packs (deck, front, back) tuples into binary TAD1 format matching eco_anki.h."""
    cards = cards[:min(max_cards, 128)]
    by_deck: dict[str, list[tuple[str, str]]] = {}
    for d, fr, bk in cards:
        by_deck.setdefault(d[:11], []).append((fr[:80], bk[:100]))
    decks_raw = bytearray()
    cards_raw = bytearray()
    strs_raw = bytearray()
    str_cache: dict[str, int] = {}

    def add_str(s: str) -> int:
        if s in str_cache:
            return str_cache[s]
        off = len(strs_raw)
        strs_raw.extend(s.encode("ascii", "replace") + b"\x00")
        str_cache[s] = off
        return off

    card_idx = 0
    for d_id, (dname, clist) in enumerate(list(by_deck.items())[:8]):
        nm = dname.encode("ascii", "replace")[:11].ljust(12, b"\x00")
        decks_raw.extend(struct.pack("<12sHH", nm, card_idx, len(clist)))
        for fr, bk in clist:
            cards_raw.extend(struct.pack("<IIHH", add_str(fr), add_str(bk), d_id, 0))
            card_idx += 1

    off_decks = 20
    off_cards = off_decks + len(decks_raw)
    off_strs = off_cards + len(cards_raw)
    hdr = struct.pack("<IHHIII", TAD1_MAGIC, min(8, len(by_deck)), card_idx, off_decks, off_cards, off_strs)
    out = hdr + bytes(decks_raw) + bytes(cards_raw) + bytes(strs_raw)
    while len(out) % 4:
        out += b"\x00"
    return out


def load_ankiconnect(deck: str, url: str = "http://127.0.0.1:8765") -> list[tuple[str, str, str]]:
    """Pulls cards directly from a running desktop Anki + AnkiConnect v6 instance."""
    import json
    import urllib.request

    def invoke(action: str, **params):
        req = urllib.request.Request(
            url,
            data=json.dumps({"action": action, "version": 6, "params": params}).encode("utf-8"),
            headers={"Content-Type": "application/json"},
        )
        with urllib.request.urlopen(req, timeout=5) as resp:
            body = json.loads(resp.read().decode("utf-8"))
        if body.get("error"):
            raise RuntimeError(f"AnkiConnect error: {body['error']}")
        return body["result"]

    cids = invoke("findCards", query=f'deck:"{deck}"')
    if not cids:
        return []
    infos = invoke("cardsInfo", cards=cids[:128])
    cards = []
    for info in infos:
        q = strip_anki_html(info.get("question", ""))
        a = strip_anki_html(info.get("answer", ""))
        dname = str(info.get("deckName", deck))[:11].upper()
        if q:
            cards.append((dname, q, a))
    return cards


def main():
    ap = argparse.ArgumentParser(description="Convert .apkg / .tsv / .csv / AnkiConnect into TAD1 deck bank for TAMANKI")
    ap.add_argument("input", type=Path, nargs="?", help=".apkg, .tsv, or .csv file")
    ap.add_argument("--ankiconnect", metavar="DECK", help="Pull live deck from local AnkiConnect (127.0.0.1:8765)")
    ap.add_argument("-o", "--output", type=Path, required=True)
    args = ap.parse_args()
    if args.ankiconnect:
        cards = load_ankiconnect(args.ankiconnect)
    elif args.input is not None:
        cards = load_apkg(args.input) if args.input.suffix.lower() == ".apkg" else load_tsv_or_csv(args.input)
    else:
        ap.error("provide either an input file or --ankiconnect DECK")
    blob = pack_tad1(cards)
    args.output.write_bytes(blob)
    print(f"Packed {min(len(cards), 128)} cards into {args.output} ({len(blob)} B)")


if __name__ == "__main__":
    main()
