"""A minimal Language Server Protocol client over a child process's standard input and output, for the tests of
`godot --headless --html-language-server`. Standard library only."""

import json
import os
import queue
import subprocess
import threading
import time


class LspError(Exception):
    def __init__(self, error):
        super().__init__("%s: %s" % (error.get("code"), error.get("message")))
        self.code = error.get("code")
        self.message = error.get("message")


class LspClient:
    def __init__(self, argv, env=None, cwd=None):
        self.proc = subprocess.Popen(argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                     env=env, cwd=cwd)
        self.next_id = 1
        self.messages = queue.Queue()  # Everything the server sent, decoded, in order.
        self.pending = []  # Notifications and server requests nobody has asked for yet.
        self.raw_garbage = bytearray()  # Bytes that were not part of a framed message.
        self.stderr_text = bytearray()
        self.reader = threading.Thread(target=self._read_loop, daemon=True)
        self.reader.start()
        self.err_reader = threading.Thread(target=self._read_stderr, daemon=True)
        self.err_reader.start()

    # ---- Transport ----

    def _read_stderr(self):
        for chunk in iter(lambda: self.proc.stderr.read(4096), b""):
            self.stderr_text.extend(chunk)

    def _read_loop(self):
        out = self.proc.stdout
        while True:
            header = b""
            while not header.endswith(b"\r\n\r\n"):
                byte = out.read(1)
                if not byte:
                    self.messages.put(None)
                    return
                header += byte
                if len(header) > 4096:
                    self.raw_garbage.extend(header)
                    header = b""
            length = None
            for line in header.split(b"\r\n"):
                if line.lower().startswith(b"content-length:"):
                    length = int(line.split(b":")[1])
            if length is None:
                self.raw_garbage.extend(header)
                continue
            body = b""
            while len(body) < length:
                chunk = out.read(length - len(body))
                if not chunk:
                    self.messages.put(None)
                    return
                body += chunk
            self.messages.put(json.loads(body.decode("utf-8")))

    def send_raw(self, data):
        self.proc.stdin.write(data)
        self.proc.stdin.flush()

    def send(self, message):
        body = json.dumps(message, ensure_ascii=False).encode("utf-8")
        self.send_raw(b"Content-Length: %d\r\n\r\n" % len(body) + body)

    def send_many(self, messages):
        """Several messages in one write, so the server sees them as one burst."""
        blob = b""
        for m in messages:
            body = json.dumps(m, ensure_ascii=False).encode("utf-8")
            blob += b"Content-Length: %d\r\n\r\n" % len(body) + body
        self.send_raw(blob)

    # ---- Requests ----

    def _next(self, timeout):
        """The next message from the server, None when it closed its output."""
        try:
            return self.messages.get(timeout=timeout)
        except queue.Empty:
            raise TimeoutError("the server sent nothing for %.1f s" % timeout)

    def request(self, method, params=None, timeout=20.0, raw_result=False):
        rid = self.next_id
        self.next_id += 1
        message = {"jsonrpc": "2.0", "id": rid, "method": method}
        if params is not None:
            message["params"] = params
        self.send(message)
        return self.wait_response(rid, timeout, raw_result)

    def wait_response(self, rid, timeout=20.0, raw_result=False):
        end = time.time() + timeout
        while True:
            m = self._next(max(0.01, end - time.time()))
            if m is None:
                raise EOFError("the server closed its output")
            if m.get("id") == rid and "method" not in m:
                if raw_result:
                    return m
                if "error" in m:
                    raise LspError(m["error"])
                return m.get("result")
            self.pending.append(m)

    def notify(self, method, params=None):
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        self.send(message)

    # ---- Notifications from the server ----

    def wait_notification(self, method, predicate=None, timeout=20.0):
        """The first notification of that method (that satisfies the predicate), looking at what arrived earlier first."""
        end = time.time() + timeout
        while True:
            for i, m in enumerate(self.pending):
                if m.get("method") == method and (predicate is None or predicate(m.get("params", {}))):
                    del self.pending[i]
                    return m.get("params", {})
            m = self._next(max(0.01, end - time.time()))
            if m is None:
                raise EOFError("the server closed its output")
            self.pending.append(m)

    def drain(self, quiet=0.3):
        """Collects every message until the server has been quiet for `quiet` seconds."""
        while True:
            try:
                m = self.messages.get(timeout=quiet)
            except queue.Empty:
                break
            if m is None:
                break
            self.pending.append(m)
        out, self.pending = self.pending, []
        return out

    def take(self, method):
        """All pending notifications of one method (removed from the pending list)."""
        taken = [m.get("params", {}) for m in self.pending if m.get("method") == method]
        self.pending = [m for m in self.pending if m.get("method") != method]
        return taken

    def diagnostics(self, uri, timeout=20.0, predicate=None):
        def match(p):
            return p.get("uri") == uri and (predicate is None or predicate(p))
        return self.wait_notification("textDocument/publishDiagnostics", match, timeout)

    # ---- Process ----

    def close(self, wait=5.0):
        try:
            self.proc.stdin.close()
        except Exception:
            pass
        try:
            return self.proc.wait(wait)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            return self.proc.wait()


def uri_of(path):
    from urllib.parse import quote
    return "file://" + quote(path)


def apply_edits(text, edits):
    """Applies LSP TextEdits (UTF-16 columns) to a text, the way a client does: from the end to the start."""
    lines = text.split("\n")

    def offset(pos):
        line = min(pos["line"], len(lines) - 1)
        base = sum(len(l) + 1 for l in lines[:line])
        col = 0
        units = 0
        s = lines[line]
        while col < len(s) and units < pos["character"]:
            units += 2 if ord(s[col]) > 0xFFFF else 1
            col += 1
        return base + col

    ordered = sorted(edits, key=lambda e: (offset(e["range"]["start"]), offset(e["range"]["end"])), reverse=True)
    for e in ordered:
        a, b = offset(e["range"]["start"]), offset(e["range"]["end"])
        text = text[:a] + e["newText"] + text[b:]
    return text


def env_without_user_state(scratch):
    env = dict(os.environ)
    env["HOME"] = os.path.join(scratch, "home")
    env["XDG_DATA_HOME"] = os.path.join(scratch, "xdg", "data")
    env["XDG_CONFIG_HOME"] = os.path.join(scratch, "xdg", "config")
    env["XDG_CACHE_HOME"] = os.path.join(scratch, "xdg", "cache")
    os.makedirs(env["HOME"], exist_ok=True)
    return env
