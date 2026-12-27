"""Fake ESP32-CAM: serves GET /latest with a JPEG, following the group's interface contract.

Usage: python fake_latest_server.py [photo.jpg ...]   (with no arguments it serves every .jpg in this folder)
- 200 image/jpeg, header X-Frame-Id (switches to the next photo every 10 s, and the id goes up by one)
- For the first 3 s after start it returns 503, to test the App's "no photo yet" path
- Port 8080. The App connects to http://<this computer's IP>:8080/latest (later change it to 192.168.4.1)
"""
import sys, time, glob, os
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

here = os.path.dirname(os.path.abspath(__file__))
files = sys.argv[1:] or sorted(glob.glob(os.path.join(here, "*.jpg")))
if not files:
    sys.exit("No .jpg found: put a few leaf photos in this folder or pass them as arguments")
start = time.time()


class H(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != "/latest":
            self.send_error(404)
            return
        t = time.time() - start
        if t < 3:
            self.send_error(503, "no frame yet")
            return
        frame = int((t - 3) // 10)
        with open(files[frame % len(files)], "rb") as f:
            data = f.read()
        self.send_response(200)
        self.send_header("Content-Type", "image/jpeg")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("X-Frame-Id", str(frame + 1))
        self.end_headers()
        self.wfile.write(data)


print(f"Fake /latest serving {len(files)} photo(s) on port 8080", flush=True)
ThreadingHTTPServer(("0.0.0.0", 8080), H).serve_forever()
