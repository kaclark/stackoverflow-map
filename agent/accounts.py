"""Local reader identities. Only an operator with shell access can provision accounts."""

import argparse
import asyncio
import getpass
import hashlib
import json
import os
import re
import secrets
import sqlite3
import time
from contextlib import contextmanager

from cryptography.exceptions import InvalidKey
from cryptography.fernet import Fernet
from cryptography.hazmat.primitives.kdf.argon2 import Argon2id

SESSION_TTL = 30 * 86400
PASSWORD_SLOTS = asyncio.Semaphore(2)


def password_hash(password):
    kdf = Argon2id(salt=secrets.token_bytes(16), length=32, iterations=3, lanes=2, memory_cost=65536)
    return kdf.derive_phc_encoded(password.encode())


def digest(sid):
    return hashlib.sha256(sid.encode()).digest()


class Store:
    def __init__(self, path, key):
        self.path = path
        self.box = Fernet(key)
        self.dummy = password_hash(secrets.token_urlsafe(32))
        with self.db() as db:
            db.executescript("""
              CREATE TABLE IF NOT EXISTS accounts (
                name TEXT PRIMARY KEY, password_hash TEXT NOT NULL,
                github_id TEXT UNIQUE, github_login TEXT, credentials BLOB
              );
              CREATE TABLE IF NOT EXISTS reports (
                name TEXT PRIMARY KEY REFERENCES accounts(name), sealed BLOB NOT NULL
              );
              CREATE TABLE IF NOT EXISTS sessions (
                digest BLOB PRIMARY KEY, name TEXT NOT NULL REFERENCES accounts(name),
                expires INTEGER NOT NULL
              );
              CREATE INDEX IF NOT EXISTS session_expiry ON sessions(expires);
            """)

    @contextmanager
    def db(self):
        db = sqlite3.connect(self.path, timeout=5)
        db.row_factory = sqlite3.Row
        try:
            with db:
                yield db
        finally:
            db.close()

    def provision(self, name, password, reset=False):
        if not re.fullmatch("[a-z0-9_][a-z0-9_.-]{1,39}", name):
            raise ValueError("Use 2–40 lowercase letters, digits, underscores, dots or dashes.")
        if not 10 <= len(password) <= 256:
            raise ValueError("Use a password of 10–256 characters.")
        encoded = password_hash(password)
        with self.db() as db:
            if reset:
                if not db.execute(
                    "UPDATE accounts SET password_hash=? WHERE name=?", (encoded, name)
                ).rowcount:
                    raise ValueError("No such account.")
                db.execute("DELETE FROM sessions WHERE name=?", (name,))
            else:
                db.execute("INSERT INTO accounts(name,password_hash) VALUES(?,?)", (name, encoded))

    async def authenticate(self, name, password):
        async with PASSWORD_SLOTS:
            with self.db() as db:
                row = db.execute("SELECT password_hash FROM accounts WHERE name=?", (name,)).fetchone()
            encoded = row[0] if row else self.dummy
            try:
                await asyncio.to_thread(Argon2id.verify_phc_encoded, password.encode(), encoded)
            except InvalidKey:
                return None
            if not row:
                return None
            sid = secrets.token_urlsafe(32)
            now = int(time.time())
            with self.db() as db:
                db.execute("DELETE FROM sessions WHERE expires<=?", (now,))
                inserted = db.execute(
                    """INSERT INTO sessions(digest,name,expires)
                  SELECT ?,name,? FROM accounts WHERE name=? AND password_hash=?""",
                    (digest(sid), now + SESSION_TTL, name, encoded),
                )
                return sid if inserted.rowcount else None

    def reader(self, sid):
        if not sid:
            return None
        with self.db() as db:
            row = db.execute(
                """SELECT a.name,a.github_id,a.github_login
                      FROM sessions s JOIN accounts a ON a.name=s.name
                      WHERE s.digest=? AND s.expires>?""",
                (digest(sid), time.time()),
            ).fetchone()
            return dict(row) if row else None

    def signout(self, sid):
        if sid:
            with self.db() as db:
                db.execute("DELETE FROM sessions WHERE digest=?", (digest(sid),))

    def link(self, sid, github_id, login, credentials):
        reader = self.reader(sid)
        if not reader:
            return False
        name = reader["name"]
        sealed = self.box.encrypt(json.dumps([name, github_id, credentials]).encode())
        try:
            with self.db() as db:
                return bool(
                    db.execute(
                        """UPDATE accounts
                         SET github_id=?,github_login=?,credentials=?
                         WHERE name=? AND (github_id IS NULL OR github_id=?)""",
                        (github_id, login, sealed, name, github_id),
                    ).rowcount
                )
        except sqlite3.IntegrityError:
            return False

    def unlink(self, name):
        with self.db() as db:
            db.execute("DELETE FROM reports WHERE name=?", (name,))
            db.execute(
                "UPDATE accounts SET github_id=NULL,github_login=NULL,credentials=NULL WHERE name=?",
                (name,),
            )

    def reports(self, reader, updates=None, allowed=None):
        """Merge per-project results with the latest account snapshot in one transaction."""
        name, uid = reader["name"], reader["github_id"]
        with self.db() as db:
            if updates is not None:
                db.execute("BEGIN IMMEDIATE")
            row = db.execute(
                """SELECT sealed FROM accounts LEFT JOIN reports USING(name)
                                  WHERE name=? AND github_id=?""",
                (name, uid),
            ).fetchone()
            if not row:
                return {}
            data = {}
            if row[0]:
                owner, ident, data = json.loads(self.box.decrypt(row[0]))
                if (owner, ident) != (name, uid):
                    raise ValueError("Account mismatch")
            if updates is not None:
                data.update(updates)
                if allowed is not None:
                    data = {k: v for k, v in data.items() if k in allowed}
                sealed = self.box.encrypt(json.dumps([name, uid, data], separators=(",", ":")).encode())
                db.execute("INSERT OR REPLACE INTO reports VALUES(?,?)", (name, sealed))
            return data

    def credentials(self, reader):
        with self.db() as db:
            row = db.execute(
                "SELECT credentials FROM accounts WHERE name=? AND github_id=?",
                (reader["name"], reader["github_id"]),
            ).fetchone()
        if not row:
            return None
        name, uid, credentials = json.loads(self.box.decrypt(row[0]))
        if name != reader["name"] or uid != reader["github_id"]:
            raise ValueError("Account mismatch")
        return credentials


def configured():
    key = os.environ.get("READER_ENCRYPTION_KEY")
    if not key:
        return None
    return Store(os.environ.get("READER_DATABASE", "/state/readers.sqlite3"), key)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=["create", "reset"])
    parser.add_argument("username")
    args = parser.parse_args()
    db = configured()
    if not db:
        raise SystemExit("Configure READER_ENCRYPTION_KEY first.")
    password = getpass.getpass("New reader password > ")
    if password != getpass.getpass("Confirm password > "):
        raise SystemExit("Passwords did not match.")
    try:
        db.provision(args.username, password, args.action == "reset")
    except sqlite3.IntegrityError:
        raise SystemExit("Account already exists. Use reset to change its password.") from None
    except ValueError as exc:
        raise SystemExit(str(exc)) from None
    print("Reader account saved.")
