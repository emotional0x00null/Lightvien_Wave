import http.server,ssl,sys,threading,os
os.chdir("www")
class H(http.server.SimpleHTTPRequestHandler):
    protocol_version="HTTP/1.1"
    def do_GET(self):
        if self.path=="/chunk":
            self.send_response(200); self.send_header("Content-Type","text/html"); self.send_header("Transfer-Encoding","chunked"); self.end_headers()
            for part in (b"<html>chunk-one ",b"chunk-two ",b"x"*5000,b"</html>"):
                self.wfile.write(b"%x\r\n"%len(part)+part+b"\r\n")
            self.wfile.write(b"0\r\n\r\n"); return
        return super().do_GET()
def serve(port,chain,key,ciphers,curve=None):
    srv=http.server.ThreadingHTTPServer(("0.0.0.0",port),H)
    ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.minimum_version=ssl.TLSVersion.TLSv1_2; ctx.maximum_version=ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain("../"+chain,"../"+key); ctx.set_ciphers(ciphers)
    if curve: ctx.set_ecdh_curve(curve)
    srv.socket=ctx.wrap_socket(srv.socket,server_side=True); srv.serve_forever()
for a in [(8443,"chainrsa.pem","leafrsa.key","ECDHE-RSA-AES128-GCM-SHA256"),(8445,"chainrsa.pem","leafrsa.key","ECDHE-RSA-AES128-GCM-SHA256","prime256v1"),(8446,"chainrsa.pem","leafrsa.key","ECDHE-RSA-AES128-GCM-SHA256","secp384r1")]:
    threading.Thread(target=serve,args=a,daemon=True).start()
serve(8444,"chainec.pem","leafec.key","ECDHE-ECDSA-AES128-GCM-SHA256")
