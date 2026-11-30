"""Local HTTP server for testing the launcher's update download (nsmbw_launcher_update.cpp).

    python -I projects/nsmbw/tools/update_test_server.py <port> <file>

Serves <file> on 127.0.0.1 only, in several ways chosen by the URL's first path part:
  /ok/<anything>     the file, normally
  /slow/<anything>   the file at about 4 MB/s (time to watch the progress bar, or to cancel)
  /short/<anything>  announces the full length but stops halfway and closes the connection
  /extra/<anything>  the file plus 1 MB more, with no length announced
  /missing/...       404
Used by test_launcher_update.cpp --server and test_update_prompt.ps1.
"""
import http.server
import os
import sys
import time


class Handler(http.server.BaseHTTPRequestHandler):
    data = b""

    def log_message(self, fmt, *args):  # keep the test output readable
        pass

    def do_GET(self):
        mode = self.path.strip("/").split("/", 1)[0]
        body = self.data
        if mode == "missing" or mode not in ("ok", "slow", "short", "extra"):
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", "application/zip")
        if mode == "extra":
            body = body + b"\0" * (1 << 20)
            self.send_header("Connection", "close")  # length is "until the connection closes"
        else:
            self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if mode == "short":
            self.wfile.write(body[: len(body) // 2])
            self.wfile.flush()
            self.close_connection = True
            return
        step = 256 * 1024
        try:
            for i in range(0, len(body), step):
                self.wfile.write(body[i : i + step])
                if mode == "slow":
                    time.sleep(step / (4 << 20))
        except (ConnectionResetError, ConnectionAbortedError, BrokenPipeError):
            pass  # the client cancelled
        if mode == "extra":
            self.close_connection = True


def main():
    port, path = int(sys.argv[1]), sys.argv[2]
    with open(path, "rb") as f:
        Handler.data = f.read()
    server = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
    print(f"serving {os.path.basename(path)} ({len(Handler.data)} bytes) on 127.0.0.1:{port}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
