"""Stateless Streamable HTTP MCP pro RidenLink (Python 3.9)."""
import hmac
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
import re
import socket
import sys

from riden_tools import Backend, TOOLS, ToolError, call


VERSIONS = ("2025-11-25", "2025-06-18", "2025-03-26")
MAX_BODY = 64 * 1024
MAX_BATCH = 16
SOCKET_TIMEOUT = 5


def _error(request_id, code, message):
    return {
        "jsonrpc": "2.0",
        "id": request_id,
        "error": {"code": code, "message": message},
    }


def _result(request_id, result):
    return {"jsonrpc": "2.0", "id": request_id, "result": result}


def _reject_json_constant(value):
    raise ValueError("Invalid JSON number")


class Server(ThreadingHTTPServer):
    daemon_threads = False

    def __init__(self, address, key, backend):
        if (not isinstance(key, str) or not key
                or any(not 33 <= ord(char) <= 126 for char in key)):
            raise ValueError("RIDEN_MCP_KEY musí být neprázdný tisknutelný ASCII klíč bez mezer")
        self.key = key
        self.token = key.encode("ascii")
        self.backend = backend
        super().__init__(address, Handler)

    def handle_error(self, request, client_address):
        # Standardní traceback může obsahovat citlivá data požadavku.
        print("RidenLink MCP: chyba při obsluze HTTP spojení", file=sys.stderr)


class Handler(BaseHTTPRequestHandler):
    timeout = SOCKET_TIMEOUT

    def log_message(self, format, *args):
        # Nezapisovat hlavičky, těla požadavků ani adresy s parametry.
        pass

    def _send(self, status, payload=None, headers=()):
        body = b"" if payload is None else json.dumps(
            payload, ensure_ascii=True, allow_nan=False,
        ).encode("utf-8")
        self.send_response(status)
        if payload is not None:
            self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Connection", "close")
        for name, value in headers:
            self.send_header(name, value)
        self.end_headers()
        self.close_connection = True
        if self.command != "HEAD" and body:
            self.wfile.write(body)

    def _transport_error(self, status, message, headers=()):
        self._send(status, {"error": message}, headers)

    def _authorize(self):
        if self.headers.get_all("Origin"):
            self._transport_error(403, "forbidden_origin")
            return False
        authorization = self.headers.get_all("Authorization", [])
        if len(authorization) == 1:
            scheme, separator, token = authorization[0].partition(" ")
            if (separator and scheme.lower() == "bearer"
                    and hmac.compare_digest(token.encode("latin-1"), self.server.token)):
                return True
        self._transport_error(401, "unauthorized", [("WWW-Authenticate", "Bearer")])
        return False

    def _path_ok(self):
        return self.requestline.split()[1] == "/mcp"

    def _version(self):
        versions = self.headers.get_all("MCP-Protocol-Version", [])
        if not versions:
            return VERSIONS[-1]
        if len(versions) != 1 or versions[0] not in VERSIONS:
            self._transport_error(400, "unsupported_protocol_version")
            return None
        return versions[0]

    def do_POST(self):
        if not self._authorize():
            return
        if not self._path_ok():
            self._transport_error(404, "unknown_endpoint")
            return
        version = self._version()
        if version is None:
            return
        if self.headers.get_all("Transfer-Encoding"):
            self._transport_error(400, "unsupported_transfer_encoding")
            return
        lengths = self.headers.get_all("Content-Length", [])
        if not lengths:
            self._transport_error(411, "content_length_required")
            return
        if len(lengths) != 1 or not re.fullmatch(r"[0-9]+", lengths[0]):
            self._transport_error(400, "invalid_content_length")
            return
        # Omezení délky ještě před převodem neomezeně dlouhého čísla.
        digits = lengths[0].lstrip("0") or "0"
        if len(digits) > len(str(MAX_BODY)) or int(digits) > MAX_BODY:
            self._transport_error(413, "body_too_large")
            return
        length = int(digits)
        types = self.headers.get_all("Content-Type", [])
        if len(types) != 1 or types[0].split(";", 1)[0].strip().lower() != "application/json":
            self._transport_error(415, "expected_application_json")
            return
        try:
            raw = self.rfile.read(length)
        except (socket.timeout, TimeoutError):
            self._transport_error(408, "request_timeout")
            return
        if len(raw) != length:
            self._transport_error(400, "incomplete_body")
            return
        try:
            message = json.loads(raw.decode("utf-8"), parse_constant=_reject_json_constant)
        except (ValueError, UnicodeError, RecursionError):
            self._send(400, _error(None, -32700, "Parse error"))
            return

        if isinstance(message, list):
            if version != VERSIONS[-1] or not message or len(message) > MAX_BATCH:
                self._send(400, _error(None, -32600, "Invalid request"))
                return
            responses = [self._dispatch(item, version) for item in message]
            remaining = [payload for _, payload in responses if payload is not None]
            if remaining:
                self._send(200, remaining)
            else:
                self._send(202)
        else:
            status, response = self._dispatch(message, version)
            self._send(status, response)

    def _dispatch(self, message, version):
        if not isinstance(message, dict) or message.get("jsonrpc") != "2.0":
            return 400, _error(None, -32600, "Invalid request")
        method = message.get("method")
        request_id = message.get("id")
        notification = "id" not in message
        id_valid = type(request_id) in (str, int)
        if not notification and not id_valid:
            return 400, _error(None, -32600, "Invalid request id")
        if not isinstance(method, str) or not method:
            # Server neposílá vlastní RPC dotazy, příchozí RPC odpověď
            # proto nemá odpovídající požadavek.
            return 400, _error(request_id, -32600, "Invalid request")
        params = message.get("params", {})
        if not isinstance(params, dict):
            if notification:
                return 400, None
            return 200, _error(request_id, -32602, "Invalid params")
        if notification:
            # Stateless server nemusí evidovat initialized ani cancellation.
            # Žádná metoda bez ID nesmí spustit volání nástroje.
            return 202, None

        if method == "initialize":
            requested = params.get("protocolVersion")
            if not isinstance(requested, str):
                return 200, _error(request_id, -32602, "Missing protocolVersion")
            return 200, _result(request_id, {
                "protocolVersion": requested if requested in VERSIONS else VERSIONS[0],
                "capabilities": {"tools": {"listChanged": False}},
                "serverInfo": {"name": "riden-link", "version": "0.8.4-rc1"},
            })
        if method == "ping":
            return 200, _result(request_id, {})
        if method == "tools/list":
            if params.get("cursor") is not None:
                return 200, _error(request_id, -32602, "Invalid cursor")
            return 200, _result(request_id, {"tools": TOOLS})
        if method == "tools/call":
            return 200, self._call_tool(request_id, params, version)
        return 200, _error(request_id, -32601, "Method not found")

    def _call_tool(self, request_id, params, version):
        name = params.get("name")
        arguments = params.get("arguments", {})
        if not isinstance(name, str) or not isinstance(arguments, dict):
            return _error(request_id, -32602, "Invalid tool params")
        if not any(tool["name"] == name for tool in TOOLS):
            return _error(request_id, -32602, "Unknown tool")
        try:
            result = call(self.server.backend, name, arguments)
            text = json.dumps(result, ensure_ascii=True, allow_nan=False)
        except ToolError as error:
            # Backend zprávy jsou určeny klientovi, přesto skryj případný klíč.
            message = str(error).replace(self.server.key, "[redacted]")
            return _result(request_id, {
                "content": [{"type": "text", "text": message}],
                "isError": True,
            })
        except ValueError:
            return _error(request_id, -32602, "Invalid tool arguments")
        except Exception:
            return _error(request_id, -32603, "Internal error")
        response = {"content": [{"type": "text", "text": text}], "isError": False}
        if version != VERSIONS[-1]:
            response["structuredContent"] = result
        return _result(request_id, response)

    def _unsupported_method(self):
        if not self._authorize():
            return
        if not self._path_ok():
            self._transport_error(404, "unknown_endpoint")
            return
        if self._version() is None:
            return
        self._transport_error(405, "method_not_allowed", [("Allow", "POST")])

    do_GET = do_HEAD = do_PUT = do_PATCH = do_DELETE = do_OPTIONS = do_TRACE = do_CONNECT = _unsupported_method


def main():
    key = os.environ.get("RIDEN_MCP_KEY", "")
    bind = os.environ.get("RIDEN_MCP_BIND", "127.0.0.1")
    url = os.environ.get("RIDEN_API_URL", "")
    try:
        port = int(os.environ.get("RIDEN_MCP_PORT", "8768"))
        with Server((bind, port), key, Backend(url, os.environ.get("RIDEN_API_PASSWORD") or None,
                                           api_key=os.environ.get("RIDEN_API_KEY") or None,
                                           username=os.environ.get("RIDEN_API_USER") or "riden")) as server:
            print(f"RidenLink MCP naslouchá na portu {server.server_port}", flush=True)
            server.serve_forever()
    except KeyboardInterrupt:
        return 130
    except (ValueError, OSError):
        print("RidenLink MCP: neplatná konfigurace nebo nedostupný port", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
