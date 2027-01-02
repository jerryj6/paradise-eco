#!/usr/bin/env python3
"""Tests TAMANKI .apkg / TSV importer & TAD1 binary packing."""
import json
import sqlite3
import struct
import sys
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "host"))
import tamanki_import as ti


def test_tsv_and_tad1_roundtrip():
    with tempfile.TemporaryDirectory() as td:
        p = Path(td) / "vocab.tsv"
        p.write_text("<b>konnichiwa</b>\tHello<br>there\nsayonara\tGoodbye\n")
        cards = ti.load_tsv_or_csv(p)
        assert cards == [("VOCAB", "konnichiwa", "Hello there"), ("VOCAB", "sayonara", "Goodbye")]
        blob = ti.pack_tad1(cards)
        magic, dcnt, ccnt, off_d, off_c, off_s = struct.unpack_from("<IHHIII", blob, 0)
        assert magic == ti.TAD1_MAGIC and dcnt == 1 and ccnt == 2
        assert len(blob) % 4 == 0
        f0, b0, did0, _ = struct.unpack_from("<IIHH", blob, off_c)
        assert did0 == 0
        assert blob[off_s + f0 :].split(b"\x00", 1)[0] == b"konnichiwa"
        assert blob[off_s + b0 :].split(b"\x00", 1)[0] == b"Hello there"


def test_real_apkg_zip_sqlite_import():
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        db = td / "collection.anki2"
        con = sqlite3.connect(db)
        con.execute("CREATE TABLE col (decks TEXT)")
        con.execute("CREATE TABLE notes (id INTEGER, flds TEXT)")
        con.execute("CREATE TABLE cards (id INTEGER, nid INTEGER, did INTEGER)")
        con.execute("INSERT INTO col VALUES (?)", (json.dumps({"7": {"name": "JLPT N5"}}),))
        con.execute("INSERT INTO notes VALUES (1, ?)", ("<div>neko</div>\x1fcat",))
        con.execute("INSERT INTO cards VALUES (10, 1, 7)")
        con.commit()
        con.close()
        apkg = td / "n5.apkg"
        with zipfile.ZipFile(apkg, "w") as zf:
            zf.write(db, arcname="collection.anki2")
        cards = ti.load_apkg(apkg)
        assert cards == [("JLPT N5", "neko", "cat")]
        blob = ti.pack_tad1(cards)
        assert struct.unpack_from("<I", blob, 0)[0] == ti.TAD1_MAGIC
