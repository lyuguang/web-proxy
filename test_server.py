from http.server import HTTPServer, BaseHTTPRequestHandler
import time
from datetime import datetime
import hashlib

class TestHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        current_time = datetime.now()
        
        # Generate response content with timestamp
        content = f"""<!DOCTYPE html>
            <html>
            <head><title>Test Page</title></head>
            <body>
                <h1>Test Page</h1>
                <p>This content was generated at: {current_time.isoformat()}</p>
            </body>
            </html>"""
        content = content.encode('utf-8')
        
        # Generate ETag from content
        etag = f'"{hashlib.md5(content).hexdigest()}"'
        
        # Check If-None-Match
        if_none_match = self.headers.get('If-None-Match')
        if if_none_match and if_none_match == etag:
            # Content hasn't changed, return 304
            self.send_response(304)
            self.send_header('ETag', etag)
            self.send_header('Cache-Control', 'max-age=10')
            self.end_headers()
        else:
            # Content is new or changed, return 200 with content
            self.send_response(200)
            self.send_header('Content-Type', 'text/html')
            self.send_header('Content-Length', len(content))
            self.send_header('Cache-Control', 'max-age=10')  # Content expires after 10 seconds
            self.send_header('ETag', etag)
            self.send_header('Last-Modified', self.date_time_string())
            self.end_headers()
            self.wfile.write(content)
        
        # Log request to console
        print(f"\nReceived request at {time.strftime('%Y-%m-%d %H:%M:%S')}:")
        print(f"Path: {self.path}")
        for header, value in self.headers.items():
            print(f"{header}: {value}")
        print(f"Response status: {self.responses[int(self.command == 'GET' and if_none_match == etag) * 304 or 200][0]}")
        print("\n")

if __name__ == '__main__':
    server_address = ('', 80)  # Listen on port 80
    httpd = HTTPServer(server_address, TestHandler)
    print("Test server running on port 80...")
    httpd.serve_forever()